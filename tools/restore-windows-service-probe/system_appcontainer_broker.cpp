#define UNICODE
#define _UNICODE
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#include <windows.h>
#include "../restore-native-bridge/include/midsunday_restore_native_bridge.h"
#include <winsvc.h>
#include <aclapi.h>
#include <authz.h>
#include <userenv.h>
#include <objbase.h>
#include <sddl.h>
#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <algorithm>
#include <climits>
#include <limits>
#include <cstring>

namespace {
std::wstring g_service_name;
std::wstring g_source_service_name;
std::wstring g_bootstrap_token_service_name;
std::wstring g_report_path;
std::wofstream g_report_stream;
std::wstring g_package_sid;
std::wstring g_service_sid;
std::wstring g_fixture_path;
std::wstring g_worker_path;
std::wstring g_staging_root;
std::wstring g_marker_path;
std::wstring g_desktop_path;
SERVICE_STATUS_HANDLE g_status_handle = nullptr;

struct ScHandle {
    SC_HANDLE value = nullptr;
    ~ScHandle() { if (value) CloseServiceHandle(value); }
    ScHandle() = default;
    ScHandle(const ScHandle&) = delete;
    ScHandle& operator=(const ScHandle&) = delete;
};
struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
struct ChildProcess {
    HANDLE value = nullptr;
    bool completed = false;
    ~ChildProcess() {
        if (!value) return;
        if (!completed) {
            (void)TerminateProcess(value, ERROR_PROCESS_ABORTED);
            (void)WaitForSingleObject(value, 5000);
        }
        CloseHandle(value);
    }
};
struct BrokerWorkerOwnership {
    // The Job handle closes before the process wrapper is destroyed.
    ChildProcess process;
    Handle job;
};

struct LocalSid {
    PSID value = nullptr;
    ~LocalSid() { if (value) LocalFree(value); }
    LocalSid() = default;
    LocalSid(const LocalSid&) = delete;
    LocalSid& operator=(const LocalSid&) = delete;
    LocalSid(LocalSid&& other) noexcept : value(other.value) { other.value = nullptr; }
    LocalSid& operator=(LocalSid&& other) noexcept {
        if (this != &other) {
            if (value) LocalFree(value);
            value = other.value;
            other.value = nullptr;
        }
        return *this;
    }
};
struct LocalDescriptor {
    PSECURITY_DESCRIPTOR value = nullptr;
    ~LocalDescriptor() { if (value) LocalFree(value); }
    LocalDescriptor() = default;
    LocalDescriptor(const LocalDescriptor&) = delete;
    LocalDescriptor& operator=(const LocalDescriptor&) = delete;
    LocalDescriptor(LocalDescriptor&& other) noexcept : value(other.value) { other.value = nullptr; }
    LocalDescriptor& operator=(LocalDescriptor&& other) noexcept {
        if (this != &other) {
            if (value) LocalFree(value);
            value = other.value;
            other.value = nullptr;
        }
        return *this;
    }
};
struct AttributeList {
    LPPROC_THREAD_ATTRIBUTE_LIST value = nullptr;
    ~AttributeList() {
        if (value) {
            DeleteProcThreadAttributeList(value);
            HeapFree(GetProcessHeap(), 0, value);
        }
    }
    AttributeList() = default;
    AttributeList(const AttributeList&) = delete;
    AttributeList& operator=(const AttributeList&) = delete;
};

void AppendReport(const std::wstring& line) {
    // Open the report once under the broker's SYSTEM process identity.
    // Re-opening the path for every line performs a fresh filesystem access
    // check and can fail while the service thread is impersonating a
    // restricted LocalService caller. Reuse the already-authorized handle.
    if (!g_report_stream.is_open())
        throw std::runtime_error("SYSTEM broker report stream is not initialized");
    g_report_stream << line << L"\n";
    g_report_stream.flush();
    if (!g_report_stream)
        throw std::runtime_error("cannot flush SYSTEM broker report stream");
}
std::wstring Widen(const std::string& value) {
    return std::wstring(value.begin(), value.end());
}
void Check(BOOL ok, const char* operation) {
    if (!ok) throw std::runtime_error(std::string(operation) + ";win32=" + std::to_string(GetLastError()));
}
std::vector<BYTE> TokenBuffer(HANDLE token, TOKEN_INFORMATION_CLASS information_class) {
    DWORD required = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL sizing_succeeded =
        GetTokenInformation(token, information_class, nullptr, 0, &required);
    const DWORD sizing_error = GetLastError();
    if (sizing_succeeded || sizing_error != ERROR_INSUFFICIENT_BUFFER || required == 0)
        throw std::runtime_error("GetTokenInformation sizing failed;class=" +
            std::to_string(static_cast<unsigned long>(information_class)) +
            ";required=" + std::to_string(required) +
            ";win32=" + std::to_string(sizing_error));
    std::vector<BYTE> buffer(required);
    Check(GetTokenInformation(token, information_class, buffer.data(), required, &required),
        "GetTokenInformation");
    buffer.resize(required);
    return buffer;
}
std::wstring SidText(PSID sid) {
    if (!sid || !IsValidSid(sid)) throw std::runtime_error("token contains an invalid SID");
    LPWSTR text = nullptr;
    Check(ConvertSidToStringSidW(sid, &text), "ConvertSidToStringSidW");
    std::wstring result(text);
    LocalFree(text);
    return result;
}
LUID TokenId(HANDLE token) {
    const auto buffer = TokenBuffer(token, TokenStatistics);
    if (buffer.size() < sizeof(TOKEN_STATISTICS))
        throw std::runtime_error("TokenStatistics buffer is truncated");
    const auto* statistics = reinterpret_cast<const TOKEN_STATISTICS*>(buffer.data());
    return statistics->TokenId;
}
bool SameLuid(const LUID& left, const LUID& right) {
    return left.LowPart == right.LowPart && left.HighPart == right.HighPart;
}

std::wstring TokenUserSid(HANDLE token) {
    const auto buffer = TokenBuffer(token, TokenUser);
    if (buffer.size() < sizeof(TOKEN_USER)) throw std::runtime_error("TokenUser buffer is truncated");
    const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());
    return SidText(user->User.Sid);
}
std::vector<std::wstring> TokenSidList(HANDLE token, TOKEN_INFORMATION_CLASS information_class) {
    const auto buffer = TokenBuffer(token, information_class);
    // Empty token SID lists may contain only GroupCount; sizeof(TOKEN_GROUPS) includes one entry.
    if (buffer.size() < offsetof(TOKEN_GROUPS, Groups)) throw std::runtime_error("token SID-list buffer is truncated");
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data());
    const size_t count = groups->GroupCount;
    if (count > (buffer.size() - offsetof(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES))
        throw std::runtime_error("token SID-list count exceeds its buffer");
    std::vector<std::wstring> result;
    result.reserve(count);
    for (DWORD i = 0; i < groups->GroupCount; ++i)
        result.push_back(SidText(groups->Groups[i].Sid));
    return result;
}
bool HasEnabledSid(HANDLE token, TOKEN_INFORMATION_CLASS information_class,
    const std::wstring& wanted) {
    const auto buffer = TokenBuffer(token, information_class);
    if (buffer.size() < offsetof(TOKEN_GROUPS, Groups))
        throw std::runtime_error("token SID-list buffer is truncated while checking enabled attributes");
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data());
    const size_t count = groups->GroupCount;
    if (count > (buffer.size() - offsetof(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES))
        throw std::runtime_error("token SID-list count exceeds its buffer while checking enabled attributes");
    for (DWORD i = 0; i < groups->GroupCount; ++i) {
        if (_wcsicmp(SidText(groups->Groups[i].Sid).c_str(), wanted.c_str()) == 0)
            return (groups->Groups[i].Attributes & SE_GROUP_ENABLED) != 0 &&
                (groups->Groups[i].Attributes & SE_GROUP_USE_FOR_DENY_ONLY) == 0;
    }
    return false;
}

bool HasDenyOnlySid(HANDLE token, TOKEN_INFORMATION_CLASS information_class,
    const std::wstring& wanted) {
    const auto buffer = TokenBuffer(token, information_class);
    if (buffer.size() < offsetof(TOKEN_GROUPS, Groups))
        throw std::runtime_error("token SID-list buffer is truncated while checking deny-only attributes");
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data());
    const size_t count = groups->GroupCount;
    if (count > (buffer.size() - offsetof(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES))
        throw std::runtime_error("token SID-list count exceeds its buffer while checking deny-only attributes");
    for (DWORD i = 0; i < groups->GroupCount; ++i) {
        if (_wcsicmp(SidText(groups->Groups[i].Sid).c_str(), wanted.c_str()) == 0)
            return (groups->Groups[i].Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0 &&
                (groups->Groups[i].Attributes & SE_GROUP_ENABLED) == 0;
    }
    return false;
}
bool Contains(const std::vector<std::wstring>& values, const std::wstring& wanted) {
    return std::any_of(values.begin(), values.end(), [&](const std::wstring& value) {
        return _wcsicmp(value.c_str(), wanted.c_str()) == 0;
    });
}

std::wstring FormatSidAttributes(HANDLE token, TOKEN_INFORMATION_CLASS information_class) {
    const auto buffer = TokenBuffer(token, information_class);
    if (buffer.size() < offsetof(TOKEN_GROUPS, Groups))
        throw std::runtime_error("token SID-list buffer is truncated while reporting");
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data());
    const size_t count = groups->GroupCount;
    if (count > (buffer.size() - offsetof(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES))
        throw std::runtime_error("token SID-list count exceeds its buffer while reporting");
    std::wstringstream out;
    for (DWORD i = 0; i < groups->GroupCount; ++i) {
        if (i) out << L",";
        out << SidText(groups->Groups[i].Sid) << L":0x" << std::hex
            << groups->Groups[i].Attributes << std::dec;
    }
    return out.str();
}

void ReportTokenSnapshot(const wchar_t* label, HANDLE token) {
    const auto user = TokenUserSid(token);
    DWORD session_id = 0, returned = 0;
    Check(GetTokenInformation(token, TokenSessionId, &session_id, sizeof(session_id), &returned),
        "GetTokenInformation(snapshot TokenSessionId)");
    if (returned != sizeof(session_id))
        throw std::runtime_error("token session ID snapshot has an unexpected size");

    TOKEN_TYPE type = TokenImpersonation;
    Check(GetTokenInformation(token, TokenType, &type, sizeof(type), &returned),
        "GetTokenInformation(snapshot TokenType)");
    if (returned != sizeof(type))
        throw std::runtime_error("token type snapshot has an unexpected size");

    const auto integrity_buffer = TokenBuffer(token, TokenIntegrityLevel);
    if (integrity_buffer.size() < sizeof(TOKEN_MANDATORY_LABEL))
        throw std::runtime_error("token integrity snapshot is truncated");
    const auto* integrity = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(integrity_buffer.data());
    if (!integrity->Label.Sid || !IsValidSid(integrity->Label.Sid))
        throw std::runtime_error("token integrity SID is invalid");
    const UCHAR* integrity_count = GetSidSubAuthorityCount(integrity->Label.Sid);
    if (!integrity_count || *integrity_count == 0)
        throw std::runtime_error("token integrity SID has no RID");
    const DWORD integrity_rid = *GetSidSubAuthority(integrity->Label.Sid, *integrity_count - 1);

    DWORD is_appcontainer = 0;
    Check(GetTokenInformation(token, TokenIsAppContainer, &is_appcontainer,
        sizeof(is_appcontainer), &returned), "GetTokenInformation(snapshot TokenIsAppContainer)");
    if (returned != sizeof(is_appcontainer))
        throw std::runtime_error("token AppContainer snapshot has an unexpected size");

    std::wstring appcontainer_sid = L"none";
    if (is_appcontainer) {
        const auto app_buffer = TokenBuffer(token, TokenAppContainerSid);
        if (app_buffer.size() < sizeof(TOKEN_APPCONTAINER_INFORMATION))
            throw std::runtime_error("token AppContainer SID snapshot is truncated");
        const auto* app = reinterpret_cast<const TOKEN_APPCONTAINER_INFORMATION*>(app_buffer.data());
        appcontainer_sid = SidText(app->TokenAppContainer);
    }

    const auto privilege_buffer = TokenBuffer(token, TokenPrivileges);
    if (privilege_buffer.size() < sizeof(DWORD))
        throw std::runtime_error("token privilege snapshot is truncated");
    const auto* privileges = reinterpret_cast<const TOKEN_PRIVILEGES*>(privilege_buffer.data());
    if (privileges->PrivilegeCount >
        (privilege_buffer.size() - sizeof(DWORD)) / sizeof(LUID_AND_ATTRIBUTES))
        throw std::runtime_error("token privilege count exceeds its snapshot buffer");
    std::wstringstream privilege_list;
    for (DWORD i = 0; i < privileges->PrivilegeCount; ++i) {
        if (i) privilege_list << L",";
        privilege_list << privileges->Privileges[i].Luid.HighPart << L":"
            << privileges->Privileges[i].Luid.LowPart << L":0x" << std::hex
            << privileges->Privileges[i].Attributes << std::dec;
    }

    std::wstringstream named_privileges;
    DWORD create_token_attributes = 0;
    bool create_token_privilege_present = false;
    LUID create_token_luid{};
    const BOOL create_token_luid_found =
        LookupPrivilegeValueW(nullptr, SE_CREATE_TOKEN_NAME, &create_token_luid);
    for (DWORD i = 0; i < privileges->PrivilegeCount; ++i) {
        if (i) named_privileges << L",";
        LUID luid = privileges->Privileges[i].Luid;
        DWORD name_capacity = 128;
        std::vector<wchar_t> name_buffer(name_capacity);
        if (LookupPrivilegeNameW(nullptr, &luid, name_buffer.data(), &name_capacity)) {
            named_privileges << name_buffer.data() << L":0x" << std::hex
                << privileges->Privileges[i].Attributes << std::dec;
        } else {
            named_privileges << privileges->Privileges[i].Luid.HighPart << L":"
                << privileges->Privileges[i].Luid.LowPart << L":0x" << std::hex
                << privileges->Privileges[i].Attributes << std::dec;
        }
        if (create_token_luid_found &&
            privileges->Privileges[i].Luid.LowPart == create_token_luid.LowPart &&
            privileges->Privileges[i].Luid.HighPart == create_token_luid.HighPart) {
            create_token_privilege_present = true;
            create_token_attributes = privileges->Privileges[i].Attributes;
        }
    }

    std::wstringstream line;
    line << L"token-snapshot-" << label
         << L"=user:" << user
         << L";type:" << (type == TokenPrimary ? L"primary" : L"impersonation")
         << L";session:" << session_id
         << L";integrity-rid:" << integrity_rid
         << L";appcontainer:" << is_appcontainer
         << L";appcontainer-sid:" << appcontainer_sid
         << L";groups:[" << FormatSidAttributes(token, TokenGroups) << L"]"
         << L";restricting-sids:[" << FormatSidAttributes(token, TokenRestrictedSids) << L"]"
         << L";privileges:[" << privilege_list.str() << L"]"
         << L";privilege-names:[" << named_privileges.str() << L"]"
         << L";se-create-token-privilege="
         << (!create_token_luid_found ? L"lookup-failed" :
             (!create_token_privilege_present ? L"absent" :
              ((create_token_attributes & SE_PRIVILEGE_ENABLED) ? L"enabled" : L"disabled")))
         << L";se-create-token-attributes=0x" << std::hex << create_token_attributes << std::dec;
    AppendReport(line.str());
}

std::wstring FormatTokenSidAttributesForComparison(
        HANDLE token, TOKEN_INFORMATION_CLASS information_class) {
    const auto buffer = TokenBuffer(token, information_class);
    const size_t offset = offsetof(TOKEN_GROUPS, Groups);
    if (buffer.size() < offset)
        throw std::runtime_error("token comparison SID-list header is truncated");
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data());
    if (groups->GroupCount > (buffer.size() - offset) / sizeof(SID_AND_ATTRIBUTES))
        throw std::runtime_error("token comparison SID-list count exceeds buffer");
    std::vector<std::wstring> entries;
    entries.reserve(groups->GroupCount);
    for (DWORD i = 0; i < groups->GroupCount; ++i) {
        std::wstringstream entry;
        entry << SidText(groups->Groups[i].Sid) << L":0x" << std::hex
              << groups->Groups[i].Attributes << std::dec;
        entries.push_back(entry.str());
    }
    std::sort(entries.begin(), entries.end());
    std::wstring result = L"[";
    for (size_t i = 0; i < entries.size(); ++i) {
        if (i) result += L",";
        result += entries[i];
    }
    return result + L"]";
}
static std::wstring FormatTokenDefaultDacl(HANDLE token) {
    const auto buffer = TokenBuffer(token, TokenDefaultDacl);
    if (buffer.size() < sizeof(TOKEN_DEFAULT_DACL))
        throw std::runtime_error("token default-DACL structure is truncated");
    const auto* info = reinterpret_cast<const TOKEN_DEFAULT_DACL*>(buffer.data());
    if (!info->DefaultDacl) return L"null";
    const uintptr_t begin = reinterpret_cast<uintptr_t>(buffer.data());
    if (buffer.size() > UINTPTR_MAX - begin)
        throw std::runtime_error("token default-DACL buffer address range overflowed");
    const uintptr_t end = begin + buffer.size();
    const uintptr_t address = reinterpret_cast<uintptr_t>(info->DefaultDacl);
    if (address < begin || address > end || end - address < sizeof(ACL))
        throw std::runtime_error("token default-DACL pointer is outside its returned buffer");
    const ACL* acl = info->DefaultDacl;
    if (acl->AclSize < sizeof(ACL) || acl->AclSize > end - address || !IsValidAcl(const_cast<ACL*>(acl)))
        throw std::runtime_error("token default-DACL ACL is malformed or truncated");
    static constexpr wchar_t digits[] = L"0123456789abcdef";
    std::wstring result;
    result.reserve(static_cast<size_t>(acl->AclSize) * 2);
    const auto* bytes = reinterpret_cast<const BYTE*>(acl);
    for (WORD i = 0; i < acl->AclSize; ++i) {
        result.push_back(digits[(bytes[i] >> 4) & 0x0f]);
        result.push_back(digits[bytes[i] & 0x0f]);
    }
    return result;
}
template <typename T>
static T ReadTokenComparisonValue(HANDLE token, TOKEN_INFORMATION_CLASS kind, const char* label) {
    T value{};
    DWORD returned = 0;
    if (!GetTokenInformation(token, kind, &value, sizeof(value), &returned)) {
        const DWORD error = GetLastError();
        throw std::runtime_error(std::string("token comparison ") + label +
            " query failed;class=" +
            std::to_string(static_cast<unsigned long>(kind)) +
            ";win32=" + std::to_string(error));
    }
    if (returned != sizeof(value))
        throw std::runtime_error(std::string("token comparison ") + label +
            " has an unexpected size;expected=" + std::to_string(sizeof(value)) +
            ";returned=" + std::to_string(returned));
    return value;
}
static std::wstring FormatTokenExtendedMetadata(HANDLE token) {
    const TOKEN_ORIGIN origin = ReadTokenComparisonValue<TOKEN_ORIGIN>(
        token, TokenOrigin, "origin");
    const TOKEN_ELEVATION_TYPE elevation_type = ReadTokenComparisonValue<TOKEN_ELEVATION_TYPE>(
        token, TokenElevationType, "elevation type");
    const TOKEN_ELEVATION elevation = ReadTokenComparisonValue<TOKEN_ELEVATION>(
        token, TokenElevation, "elevation");
    const DWORD ui_access = ReadTokenComparisonValue<DWORD>(token, TokenUIAccess, "UI access");
    const TOKEN_MANDATORY_POLICY mandatory_policy =
        ReadTokenComparisonValue<TOKEN_MANDATORY_POLICY>(token, TokenMandatoryPolicy, "mandatory policy");
    const DWORD virtualization_allowed =
        ReadTokenComparisonValue<DWORD>(token, TokenVirtualizationAllowed, "virtualization allowed");
    const DWORD virtualization_enabled =
        ReadTokenComparisonValue<DWORD>(token, TokenVirtualizationEnabled, "virtualization enabled");
    const bool has_restrictions = IsTokenRestricted(token) != FALSE;
    std::wstringstream result;
    result << L"origin=" << origin.OriginatingLogonSession.HighPart << L":"
           << origin.OriginatingLogonSession.LowPart
           << L";default-dacl=" << FormatTokenDefaultDacl(token)
           << L";elevation-type=" << static_cast<DWORD>(elevation_type)
           << L";elevation=" << elevation.TokenIsElevated
           << L";ui-access=" << ui_access
           << L";mandatory-policy=" << mandatory_policy.Policy
           << L";virtualization-allowed=" << virtualization_allowed
           << L";virtualization-enabled=" << virtualization_enabled
           << L";has-restrictions=" << has_restrictions;
    return result.str();
}
std::wstring FormatTokenComparison(HANDLE token, const wchar_t* label) {
    const auto owner_buffer = TokenBuffer(token, TokenOwner);
    if (owner_buffer.size() < sizeof(TOKEN_OWNER))
        throw std::runtime_error("token comparison owner structure is truncated");
    const auto* owner = reinterpret_cast<const TOKEN_OWNER*>(owner_buffer.data());
    const auto owner_sid = SidText(owner->Owner);
    const auto primary_buffer = TokenBuffer(token, TokenPrimaryGroup);
    if (primary_buffer.size() < sizeof(TOKEN_PRIMARY_GROUP))
        throw std::runtime_error("token comparison primary-group structure is truncated");
    const auto* primary = reinterpret_cast<const TOKEN_PRIMARY_GROUP*>(primary_buffer.data());
    const auto primary_sid = SidText(primary->PrimaryGroup);
    const auto statistics_buffer = TokenBuffer(token, TokenStatistics);
    if (statistics_buffer.size() < sizeof(TOKEN_STATISTICS))
        throw std::runtime_error("token comparison statistics structure is truncated");
    const auto* statistics = reinterpret_cast<const TOKEN_STATISTICS*>(statistics_buffer.data());
    const auto auth = statistics->AuthenticationId;
    const auto capabilities = FormatTokenSidAttributesForComparison(token, TokenCapabilities);
    DWORD is_appcontainer = 0, returned = 0;
    Check(GetTokenInformation(token, TokenIsAppContainer, &is_appcontainer,
        sizeof(is_appcontainer), &returned), "GetTokenInformation(token comparison AppContainer)");
    if (returned != sizeof(is_appcontainer))
        throw std::runtime_error("token comparison AppContainer field has an unexpected size");
    const auto privilege_buffer = TokenBuffer(token, TokenPrivileges);
    if (privilege_buffer.size() < sizeof(DWORD))
        throw std::runtime_error("token comparison privilege header is truncated");
    const auto* privileges = reinterpret_cast<const TOKEN_PRIVILEGES*>(privilege_buffer.data());
    if (privileges->PrivilegeCount >
        (privilege_buffer.size() - sizeof(DWORD)) / sizeof(LUID_AND_ATTRIBUTES))
        throw std::runtime_error("token comparison privilege count exceeds buffer");
    std::vector<std::wstring> privilege_entries;
    for (DWORD i = 0; i < privileges->PrivilegeCount; ++i) {
        std::wstringstream entry;
        entry << privileges->Privileges[i].Luid.HighPart << L":"
              << privileges->Privileges[i].Luid.LowPart << L":0x"
              << std::hex << privileges->Privileges[i].Attributes << std::dec;
        privilege_entries.push_back(entry.str());
    }
    std::sort(privilege_entries.begin(), privilege_entries.end());
    std::wstringstream privilege_list;
    privilege_list << L"[";
    for (size_t i = 0; i < privilege_entries.size(); ++i) {
        if (i) privilege_list << L",";
        privilege_list << privilege_entries[i];
    }
    privilege_list << L"]";
    std::wstringstream line;
    line << L"token-comparison-" << label
         << L"=user=" << TokenUserSid(token)
         << L";type=";
    TOKEN_TYPE type = TokenImpersonation;
    Check(GetTokenInformation(token, TokenType, &type, sizeof(type), &returned),
        "GetTokenInformation(token comparison type)");
    line << (type == TokenPrimary ? L"primary" : L"impersonation")
         << L";session=";
    DWORD session = 0;
    Check(GetTokenInformation(token, TokenSessionId, &session, sizeof(session), &returned),
        "GetTokenInformation(token comparison session)");
    line << session << L";integrity-rid=";
    const auto integrity = TokenBuffer(token, TokenIntegrityLevel);
    if (integrity.size() < sizeof(TOKEN_MANDATORY_LABEL))
        throw std::runtime_error("token comparison integrity structure is truncated");
    const auto* mandatory = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(integrity.data());
    const UCHAR* count = GetSidSubAuthorityCount(mandatory->Label.Sid);
    if (!count || *count == 0)
        throw std::runtime_error("token comparison integrity SID is invalid");
    line << *GetSidSubAuthority(mandatory->Label.Sid, *count - 1)
         << L";owner=" << owner_sid
         << L";primary-group=" << primary_sid
         << L";groups=" << FormatTokenSidAttributesForComparison(token, TokenGroups)
         << L";restricting-sids=" << FormatTokenSidAttributesForComparison(token, TokenRestrictedSids)
         << L";capabilities=" << capabilities
         << L";privileges=" << privilege_list.str()
         << L";authentication-id=" << auth.HighPart << L":" << auth.LowPart
         << L";appcontainer=" << is_appcontainer
         << L";" << FormatTokenExtendedMetadata(token);
    return line.str();
}

void ReportEffectiveCallerSnapshot(const wchar_t* label) {
    Handle effective_token;
    bool thread_token = false;
    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &effective_token.value)) {
        thread_token = true;
    } else {
        const DWORD error = GetLastError();
        if (error != ERROR_NO_TOKEN)
            throw std::runtime_error("OpenThreadToken(effective caller snapshot) failed;win32=" +
                std::to_string(error));
        Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &effective_token.value),
            "OpenProcessToken(effective caller snapshot)");
    }
    AppendReport(std::wstring(L"token-snapshot-") + label +
        (thread_token ? L"-source=thread" : L"-source=process"));
    ReportTokenSnapshot(label, effective_token.value);
}

void ReportEffectiveCallerPrivilegePresence(const wchar_t* label) {
    Handle effective_token;
    bool thread_token = false;
    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &effective_token.value)) {
        thread_token = true;
    } else {
        const DWORD error = GetLastError();
        if (error != ERROR_NO_TOKEN)
            throw std::runtime_error("OpenThreadToken(effective caller privilege diagnostic) failed;win32=" +
                std::to_string(error));
        Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &effective_token.value),
            "OpenProcessToken(effective caller privilege diagnostic)");
    }

    DWORD needed = 0;
    SetLastError(ERROR_SUCCESS);
    if (GetTokenInformation(effective_token.value, TokenPrivileges, nullptr, 0, &needed) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed < sizeof(TOKEN_PRIVILEGES))
        throw std::runtime_error("GetTokenInformation(TokenPrivileges sizing) failed;win32=" +
            std::to_string(GetLastError()));
    std::vector<BYTE> storage(needed);
    Check(GetTokenInformation(effective_token.value, TokenPrivileges,
        storage.data(), needed, &needed),
        "GetTokenInformation(TokenPrivileges effective caller diagnostic)");
    const auto* privileges = reinterpret_cast<const TOKEN_PRIVILEGES*>(storage.data());

    const wchar_t* names[] = {
        SE_TCB_NAME,
        SE_ASSIGNPRIMARYTOKEN_NAME,
        SE_INCREASE_QUOTA_NAME,
        SE_IMPERSONATE_NAME,
        SE_CREATE_TOKEN_NAME,
        SE_CREATE_GLOBAL_NAME
    };
    std::wstringstream line;
    line << L"system-broker-effective-caller-privileges=" << label
         << L";source=" << (thread_token ? L"thread" : L"process");
    for (const wchar_t* name : names) {
        LUID wanted{};
        if (!LookupPrivilegeValueW(nullptr, name, &wanted)) {
            line << L";" << name << L"=lookup-failed:" << GetLastError();
            continue;
        }
        bool present = false;
        DWORD attributes = 0;
        for (DWORD i = 0; i < privileges->PrivilegeCount; ++i) {
            const LUID_AND_ATTRIBUTES& candidate = privileges->Privileges[i];
            if (candidate.Luid.LowPart == wanted.LowPart &&
                candidate.Luid.HighPart == wanted.HighPart) {
                present = true;
                attributes = candidate.Attributes;
                break;
            }
        }
        line << L";" << name << L"=";
        if (!present) line << L"absent";
        else line << L"present;attributes=0x" << std::hex << attributes << std::dec
                  << L";enabled=" << ((attributes & SE_PRIVILEGE_ENABLED) ? 1 : 0);
    }
    AppendReport(line.str());
}

void VerifySourceToken(HANDLE token) {
    if (_wcsicmp(TokenUserSid(token).c_str(), L"S-1-5-19") != 0)
        throw std::runtime_error("duplicated source token user is not LocalService");
    TOKEN_TYPE type = TokenImpersonation;
    DWORD returned = 0;
    Check(GetTokenInformation(token, TokenType, &type, sizeof(type), &returned),
        "GetTokenInformation(source TokenType)");
    if (returned != sizeof(type) || type != TokenPrimary)
        throw std::runtime_error("duplicated LocalService token is not primary");
    const auto groups = TokenSidList(token, TokenGroups);
    const auto restricted = TokenSidList(token, TokenRestrictedSids);
    if (!Contains(groups, g_service_sid) ||
        !HasEnabledSid(token, TokenGroups, g_service_sid))
        throw std::runtime_error("source token is missing an enabled Restore service SID group");
    if (restricted.size() != 4)
        throw std::runtime_error("source token does not have exactly four restricting SIDs");
    for (const auto& required : {g_service_sid, std::wstring(L"S-1-1-0"), std::wstring(L"S-1-5-33")}) {
        if (!Contains(restricted, required) ||
            !HasEnabledSid(token, TokenRestrictedSids, required))
            throw std::runtime_error("source token is missing an enabled required restricting SID");
    }
    const auto logon_count = std::count_if(restricted.begin(), restricted.end(),
        [](const std::wstring& sid) { return sid.rfind(L"S-1-5-5-", 0) == 0; });
    if (logon_count != 1 ||
        !HasEnabledSid(token, TokenRestrictedSids,
            *std::find_if(restricted.begin(), restricted.end(),
                [](const std::wstring& sid) { return sid.rfind(L"S-1-5-5-", 0) == 0; })))
        throw std::runtime_error("source token is missing exactly one enabled service logon restricting SID");
    AppendReport(L"system-broker-source-token-validation=localservice-primary;service-sid-enabled;exactly-four-enabled-restricting-sids");
}
std::string Utf8(const std::wstring& value);
void VerifyChildToken(HANDLE process, HANDLE source_token, PSID expected_package_sid) {
    Handle child_token;
    Check(OpenProcessToken(process, TOKEN_QUERY, &child_token.value),
        "OpenProcessToken(SYSTEM broker AppContainer child)");
    ReportTokenSnapshot(L"broker-child-appcontainer", child_token.value);
    if (_wcsicmp(TokenUserSid(child_token.value).c_str(), L"S-1-5-19") != 0)
        throw std::runtime_error("child token user is not LocalService");
    DWORD is_appcontainer = 0, returned = 0;
    Check(GetTokenInformation(child_token.value, TokenIsAppContainer,
        &is_appcontainer, sizeof(is_appcontainer), &returned),
        "GetTokenInformation(child TokenIsAppContainer)");
    if (returned != sizeof(is_appcontainer) || is_appcontainer != 1)
        throw std::runtime_error("child token is not an AppContainer");

    const auto integrity_buffer = TokenBuffer(child_token.value, TokenIntegrityLevel);
    if (integrity_buffer.size() < sizeof(TOKEN_MANDATORY_LABEL))
        throw std::runtime_error("child integrity label is truncated");
    const auto* integrity = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(integrity_buffer.data());
    if (!integrity->Label.Sid || !IsValidSid(integrity->Label.Sid))
        throw std::runtime_error("child integrity SID is invalid");
    const UCHAR* integrity_count = GetSidSubAuthorityCount(integrity->Label.Sid);
    if (!integrity_count || *integrity_count == 0)
        throw std::runtime_error("child integrity SID has no RID");
    const DWORD integrity_rid = *GetSidSubAuthority(integrity->Label.Sid, *integrity_count - 1);
    if (integrity_rid != SECURITY_MANDATORY_LOW_RID)
        throw std::runtime_error("child AppContainer integrity is not Low;rid=" +
            std::to_string(integrity_rid));

    DWORD ui_access = 1, virtualization_enabled = 1;
    Check(GetTokenInformation(child_token.value, TokenUIAccess, &ui_access,
        sizeof(ui_access), &returned), "GetTokenInformation(child TokenUIAccess)");
    if (returned != sizeof(ui_access) || ui_access != 0)
        throw std::runtime_error("child AppContainer unexpectedly has UIAccess");
    Check(GetTokenInformation(child_token.value, TokenVirtualizationEnabled,
        &virtualization_enabled, sizeof(virtualization_enabled), &returned),
        "GetTokenInformation(child TokenVirtualizationEnabled)");
    if (returned != sizeof(virtualization_enabled) || virtualization_enabled != 0)
        throw std::runtime_error("child AppContainer unexpectedly has token virtualization enabled");
    const auto child_restricted = TokenSidList(child_token.value, TokenRestrictedSids);
    if (child_restricted.empty())
        throw std::runtime_error("child AppContainer token has no restricting SIDs");

    const auto app_sid_buffer = TokenBuffer(child_token.value, TokenAppContainerSid);
    if (app_sid_buffer.size() < sizeof(TOKEN_APPCONTAINER_INFORMATION))
        throw std::runtime_error("child AppContainer SID information is truncated");
    const auto* app_info = reinterpret_cast<const TOKEN_APPCONTAINER_INFORMATION*>(app_sid_buffer.data());
    if (!EqualSid(app_info->TokenAppContainer, expected_package_sid))
        throw std::runtime_error("child AppContainer SID does not match the expected profile");
    const auto capabilities = TokenSidList(child_token.value, TokenCapabilities);
    if (!capabilities.empty())
        throw std::runtime_error("child AppContainer token unexpectedly has capabilities");
    AppendReport(L"system-broker-child-sandbox-token=verified;integrity=low;uiaccess=no;virtualization=no;restricting-sids=present;capabilities=0");
    const auto child_groups = TokenSidList(child_token.value, TokenGroups);
    if (!Contains(child_groups, g_service_sid))
        throw std::runtime_error("child token lost the Restore service SID group");
    const auto source_restricted = TokenSidList(source_token, TokenRestrictedSids);
    for (const auto& sid : source_restricted) {
        if (!Contains(child_restricted, sid))
            throw std::runtime_error("child token lost a source restricting SID: " +
                Utf8(sid));
    }
}
std::string Utf8(const std::wstring& value) {
    if (value.empty()) return {};
    if (value.size() > static_cast<size_t>(INT_MAX))
        throw std::runtime_error("UTF-8 diagnostic input is too large");
    const int input_length = static_cast<int>(value.size());
    const int output_length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        value.data(), input_length, nullptr, 0, nullptr, nullptr);
    if (output_length <= 0)
        throw std::runtime_error("WideCharToMultiByte(UTF-8 diagnostic sizing) failed;win32=" +
            std::to_string(GetLastError()));
    std::string output(static_cast<size_t>(output_length), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), input_length,
        output.data(), output_length, nullptr, nullptr) != output_length)
        throw std::runtime_error("WideCharToMultiByte(UTF-8 diagnostic) failed;win32=" +
            std::to_string(GetLastError()));
    return output;
}
void ReportAppContainerProfileFolder(const wchar_t* context) {
    PWSTR path = nullptr;
    const HRESULT result = GetAppContainerFolderPath(g_package_sid.c_str(), &path);
    std::wstringstream line;
    line << L"system-broker-profile-folder-" << context << L"=hr=0x"
         << std::hex << static_cast<unsigned long>(result);
    if (SUCCEEDED(result) && path) {
        const DWORD attributes = GetFileAttributesW(path);
        HANDLE enumerate = CreateFileW(path, FILE_LIST_DIRECTORY | FILE_TRAVERSE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        const DWORD enumerate_error = enumerate == INVALID_HANDLE_VALUE
            ? GetLastError() : ERROR_SUCCESS;
        HANDLE add_file = CreateFileW(path, FILE_ADD_FILE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        const DWORD add_file_error = add_file == INVALID_HANDLE_VALUE
            ? GetLastError() : ERROR_SUCCESS;
        HANDLE add_subdirectory = CreateFileW(path, FILE_ADD_SUBDIRECTORY,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        const DWORD add_subdirectory_error = add_subdirectory == INVALID_HANDLE_VALUE
            ? GetLastError() : ERROR_SUCCESS;

        PSECURITY_DESCRIPTOR folder_descriptor = nullptr;
        const DWORD descriptor_status = GetNamedSecurityInfoW(path, SE_FILE_OBJECT,
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
            nullptr, nullptr, nullptr, nullptr, &folder_descriptor);
        line << L";path=" << path
             << L";exists=" << (attributes != INVALID_FILE_ATTRIBUTES ? 1 : 0)
             << L";directory=" << (attributes != INVALID_FILE_ATTRIBUTES &&
                 (attributes & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0)
             << L";list-traverse-open-win32=" << enumerate_error
             << L";add-file-open-win32=" << add_file_error
             << L";add-subdirectory-open-win32=" << add_subdirectory_error
             << L";security-descriptor-status=" << descriptor_status;
        if (descriptor_status == ERROR_SUCCESS && folder_descriptor) {
            LPWSTR descriptor_text = nullptr;
            if (ConvertSecurityDescriptorToStringSecurityDescriptorW(folder_descriptor,
                    SDDL_REVISION_1,
                    OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                    &descriptor_text, nullptr)) {
                line << L";sddl=" << descriptor_text;
                LocalFree(descriptor_text);
            } else {
                line << L";sddl-conversion-win32=" << GetLastError();
            }
        }
        if (folder_descriptor) LocalFree(folder_descriptor);
        if (enumerate != INVALID_HANDLE_VALUE) CloseHandle(enumerate);
        if (add_file != INVALID_HANDLE_VALUE) CloseHandle(add_file);
        if (add_subdirectory != INVALID_HANDLE_VALUE) CloseHandle(add_subdirectory);
    } else {
        line << L";path-unavailable";
    }
    AppendReport(line.str());
    if (path) CoTaskMemFree(path);
}
void ReportProfileFolderContexts(HANDLE local_service_token) {
    ReportAppContainerProfileFolder(L"localsystem-process");
    if (!ImpersonateLoggedOnUser(local_service_token)) {
        AppendReport(L"system-broker-profile-folder-localservice-thread=impersonation-failed;win32=" +
            std::to_wstring(GetLastError()));
        return;
    }
    ReportAppContainerProfileFolder(L"localservice-thread");
    if (!RevertToSelf())
        throw std::runtime_error("RevertToSelf after AppContainer profile-folder diagnostic failed;win32=" +
            std::to_string(GetLastError()));
}
void ReportLocalServiceAppContainerRegistryAccess(HANDLE impersonation_token, HANDLE source_primary_token) {
    // Initialize Authz under the broker's SYSTEM identity before impersonation.
    // Build the client context later from the effective restricted thread token.
    AUTHZ_RESOURCE_MANAGER_HANDLE authz_resource_manager = nullptr;
    const BOOL authz_rm_ok = AuthzInitializeResourceManager(
        AUTHZ_RM_FLAG_NO_AUDIT, nullptr, nullptr, nullptr,
        L"midSunday AppContainer registry diagnostic", &authz_resource_manager);
    const DWORD authz_rm_error = authz_rm_ok ? ERROR_SUCCESS : GetLastError();

    // Build a second Authz context from the exact supplied SCM token before
    // the broker impersonates it. The existing context below is built from
    // OpenThreadToken while impersonating. Comparing both contexts isolates
    // whether Authz context creation under impersonation affects the result.
    AUTHZ_CLIENT_CONTEXT_HANDLE pre_impersonation_context = nullptr;
    DWORD pre_impersonation_context_error = ERROR_SUCCESS;
    if (authz_rm_ok) {
        LUID identifier{};
        const BOOL context_ok = AuthzInitializeContextFromToken(
            0, impersonation_token, authz_resource_manager, nullptr,
            identifier, nullptr, &pre_impersonation_context);
        if (!context_ok) pre_impersonation_context_error = GetLastError();
    } else {
        pre_impersonation_context_error = authz_rm_error;
    }
    AppendReport(L"system-broker-profile-authz-context-pre-impersonation=created;" +
        std::wstring(L"success=") + (pre_impersonation_context ? L"1" : L"0") +
        L";win32=" + std::to_wstring(pre_impersonation_context_error));

    if (!ImpersonateLoggedOnUser(impersonation_token)) {
        const DWORD impersonation_error = GetLastError();
        AppendReport(L"system-broker-localservice-appcontainer-registry=impersonation-failed;win32=" +
            std::to_wstring(impersonation_error));
        if (pre_impersonation_context) AuthzFreeContext(pre_impersonation_context);
        if (authz_resource_manager) AuthzFreeResourceManager(authz_resource_manager);
        return;
    }

    // Read-only Authz cross-checks for the real per-user AppContainer
    // registry mapping keys. ProcMon shows these write opens are denied too;
    // capture their DACLs and evaluate the exact requested rights without
    // changing registry permissions or writing any values.
    auto report_registry_authz = [&](HKEY key, const wchar_t* label, DWORD desired_access, bool run_write_canaries = true) {
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=begin;label=") + label);
        DWORD needed = 0;
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=before-security-size-query;label=") + label);
        constexpr SECURITY_INFORMATION registry_security_information =
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
            DACL_SECURITY_INFORMATION;
        LSTATUS security_status = RegGetKeySecurity(
            key, registry_security_information, nullptr, &needed);
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=after-security-size-query;label=") + label +
            L";status=" + std::to_wstring(security_status) + L";needed=" + std::to_wstring(needed));
        if (security_status != ERROR_INSUFFICIENT_BUFFER || needed == 0) {
            AppendReport(std::wstring(L"system-broker-profile-registry-authz=") + label +
                L";descriptor=failed;win32=" + std::to_wstring(security_status));
            return;
        }
        std::vector<BYTE> descriptor_bytes(needed);
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=before-security-descriptor-query;label=") + label);
        security_status = RegGetKeySecurity(key, registry_security_information,
            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()), &needed);
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=after-security-descriptor-query;label=") + label +
            L";status=" + std::to_wstring(security_status) + L";needed=" + std::to_wstring(needed));
        if (security_status != ERROR_SUCCESS) {
            AppendReport(std::wstring(L"system-broker-profile-registry-authz=") + label +
                L";descriptor=failed;win32=" + std::to_wstring(security_status));
            return;
        }

        AUTHZ_CLIENT_CONTEXT_HANDLE client_context = nullptr;
        HANDLE effective_thread_token = nullptr;
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=before-open-thread-token;label=") + label);
        const BOOL thread_token_ok = OpenThreadToken(
            GetCurrentThread(), TOKEN_QUERY, TRUE, &effective_thread_token);
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=after-open-thread-token;label=") + label);
        const DWORD thread_token_error = thread_token_ok ? ERROR_SUCCESS : GetLastError();
        BOOL context_ok = FALSE;
        DWORD context_error = ERROR_SUCCESS;
        if (authz_rm_ok && thread_token_ok) {
            LUID identifier{};
            context_ok = AuthzInitializeContextFromToken(
                0, effective_thread_token, authz_resource_manager, nullptr,
                identifier, nullptr, &client_context);
            context_error = context_ok ? ERROR_SUCCESS : GetLastError();
        }
        // Verify that the Authz client context actually retained the same
        // ordinary and restricting SID sets as the kernel impersonation token.
        // This is read-only and helps explain any disagreement with AccessCheck.
        if (context_ok && thread_token_ok) {
            auto authz_sid_attributes = [&](AUTHZ_CONTEXT_INFORMATION_CLASS info_class,
                                             const wchar_t* label) {
                DWORD required = 0;
                SetLastError(ERROR_SUCCESS);
                const BOOL sizing_ok = AuthzGetInformationFromContext(
                    client_context, info_class, 0, &required, nullptr);
                const DWORD sizing_error = sizing_ok ? ERROR_SUCCESS : GetLastError();
                if (sizing_ok || sizing_error != ERROR_INSUFFICIENT_BUFFER ||
                    required < offsetof(TOKEN_GROUPS, Groups))
                    throw std::runtime_error("AuthzGetInformationFromContext sizing failed for " +
                        Utf8(label) + ";win32=" + std::to_string(sizing_error) +
                        ";required=" + std::to_string(required));
                std::vector<BYTE> sid_buffer(required);
                Check(AuthzGetInformationFromContext(client_context, info_class,
                    required, &required, sid_buffer.data()),
                    "AuthzGetInformationFromContext SID details");
                if (required < offsetof(TOKEN_GROUPS, Groups))
                    throw std::runtime_error("Authz context SID buffer is truncated");
                const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(sid_buffer.data());
                if (groups->GroupCount >
                    (required - offsetof(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES))
                    throw std::runtime_error("Authz context SID count exceeds its buffer");
                std::wstringstream value;
                value << L"count=" << groups->GroupCount << L";sids=";
                for (DWORD i = 0; i < groups->GroupCount; ++i) {
                    if (i) value << L",";
                    value << SidText(groups->Groups[i].Sid) << L":0x"
                          << std::hex << groups->Groups[i].Attributes << std::dec;
                }
                return value.str();
            };
            // Compare the Authz context's user SID as well as its group
            // lists. Matching groups alone does not prove that Authz retained
            // the token's primary user identity used by the DACL evaluator.
            DWORD user_sid_required = 0;
            SetLastError(ERROR_SUCCESS);
            const BOOL user_sid_sizing_ok = AuthzGetInformationFromContext(
                client_context, AuthzContextInfoUserSid, 0, &user_sid_required, nullptr);
            const DWORD user_sid_sizing_error =
                user_sid_sizing_ok ? ERROR_SUCCESS : GetLastError();
            if (user_sid_sizing_ok ||
                user_sid_sizing_error != ERROR_INSUFFICIENT_BUFFER ||
                user_sid_required < sizeof(TOKEN_USER))
                throw std::runtime_error("Authz user SID sizing failed;win32=" +
                    std::to_string(user_sid_sizing_error) +
                    ";required=" + std::to_string(user_sid_required));
            std::vector<BYTE> user_sid_buffer(user_sid_required);
            Check(AuthzGetInformationFromContext(client_context,
                AuthzContextInfoUserSid, user_sid_required,
                &user_sid_required, user_sid_buffer.data()),
                "AuthzGetInformationFromContext user SID");
            if (user_sid_required < sizeof(TOKEN_USER))
                throw std::runtime_error("Authz user SID buffer is truncated");
            const auto* authz_user =
                reinterpret_cast<const TOKEN_USER*>(user_sid_buffer.data());
            if (!authz_user->User.Sid || !IsValidSid(authz_user->User.Sid))
                throw std::runtime_error("Authz context returned an invalid user SID");
            AppendReport(std::wstring(L"system-broker-profile-authz-context-user=") +
                SidText(authz_user->User.Sid) + L";kernel-token=" +
                TokenUserSid(effective_thread_token));

            const std::wstring authz_groups =
                authz_sid_attributes(AuthzContextInfoGroupsSids, L"groups");
            const std::wstring authz_restricted =
                authz_sid_attributes(AuthzContextInfoRestrictedSids, L"restricted-sids");
            AppendReport(std::wstring(L"system-broker-profile-authz-context-groups=") +
                authz_groups + L";kernel-token=" +
                FormatSidAttributes(effective_thread_token, TokenGroups));
            AppendReport(std::wstring(L"system-broker-profile-authz-context-restricted-sids=") +
                authz_restricted + L";kernel-token=" +
                FormatSidAttributes(effective_thread_token, TokenRestrictedSids));
        }

        // Controlled, in-memory DACLs isolate restricted-token access-check
        // semantics from the complex inherited AppContainer registry ACLs.
        // The three trustees distinguish the ordinary user SID, a restricting
        // service SID, and Everyone (also present in the restricting list).
        if (context_ok && thread_token_ok) {
            // Duplicate the exact SCM-derived impersonation token without
            // changing its identity or restrictions. This checks whether the
            // AccessCheck/Authz disagreement depends on the original token
            // handle or on the token's restricted-SID semantics.
            // The original snapshot handle was deliberately opened with
            // TOKEN_QUERY only. Reopen the same impersonation token with the
            // additional source right required by DuplicateTokenEx. This
            // diagnostic is optional: if Windows denies that right, retain
            // the original-token AccessCheck/Authz evidence and report why the
            // duplicate comparison could not be performed.
            Handle duplicate_source_token;
            Handle duplicated_access_check_token;
            const BOOL duplicate_source_opened = OpenThreadToken(
                GetCurrentThread(), TOKEN_QUERY | TOKEN_DUPLICATE, TRUE,
                &duplicate_source_token.value);
            const DWORD duplicate_source_error =
                duplicate_source_opened ? ERROR_SUCCESS : GetLastError();
            BOOL duplicate_token_created = FALSE;
            DWORD duplicate_token_error = ERROR_SUCCESS;
            if (duplicate_source_opened) {
                duplicate_token_created = DuplicateTokenEx(
                    duplicate_source_token.value, TOKEN_QUERY, nullptr,
                    SecurityImpersonation, TokenImpersonation,
                    &duplicated_access_check_token.value);
                if (!duplicate_token_created)
                    duplicate_token_error = GetLastError();
            } else {
                duplicate_token_error = duplicate_source_error;
            }
            // IsTokenRestricted returns the answer directly; unlike most
            // Win32 APIs, it has no output parameter.
            const BOOL original_is_restricted =
                IsTokenRestricted(effective_thread_token);
            const BOOL duplicate_is_restricted = duplicate_token_created
                ? IsTokenRestricted(duplicated_access_check_token.value) : FALSE;
            std::wstring token_control =
                L"original-is-restricted=" + std::wstring(original_is_restricted ? L"1" : L"0") +
                L";duplicate-source-opened=" + (duplicate_source_opened ? L"1" : L"0") +
                L";duplicate-source-win32=" + std::to_wstring(duplicate_source_error) +
                L";duplicate-created=" + (duplicate_token_created ? L"1" : L"0") +
                L";duplicate-win32=" + std::to_wstring(duplicate_token_error);
            token_control += L";original-user=" + TokenUserSid(effective_thread_token);
            token_control += L";original-restricted-sids=" +
                FormatSidAttributes(effective_thread_token, TokenRestrictedSids);
            if (duplicate_token_created) {
                token_control += L";duplicate-is-restricted=" +
                    std::wstring(duplicate_is_restricted ? L"1" : L"0");
                token_control += L";duplicate-user=" +
                    TokenUserSid(duplicated_access_check_token.value);
                token_control += L";duplicate-restricted-sids=" +
                    FormatSidAttributes(duplicated_access_check_token.value, TokenRestrictedSids);
            }
            AppendReport(L"system-broker-profile-restricted-acl-token-control=" + token_control);

            // Build Authz contexts from the original SCM token and the
            // successfully duplicated effective thread token. Comparing
            // these with the context built from OpenThreadToken above
            // isolates whether context provenance or token duplication
            // explains the synthetic ACL discrepancy. All checks are read-only.
            AUTHZ_CLIENT_CONTEXT_HANDLE duplicate_authz_context = nullptr;
            DWORD duplicate_authz_context_error = ERROR_SUCCESS;
            if (duplicate_token_created && authz_rm_ok) {
                LUID identifier{};
                const BOOL duplicate_context_ok = AuthzInitializeContextFromToken(
                    0, duplicated_access_check_token.value, authz_resource_manager,
                    nullptr, identifier, nullptr, &duplicate_authz_context);
                if (!duplicate_context_ok)
                    duplicate_authz_context_error = GetLastError();
            } else if (!duplicate_token_created) {
                duplicate_authz_context_error = duplicate_token_error;
            } else {
                duplicate_authz_context_error = authz_rm_error;
            }
            AppendReport(L"system-broker-profile-authz-context-duplicate=created;success=" +
                std::wstring(duplicate_authz_context ? L"1" : L"0") +
                L";win32=" + std::to_wstring(duplicate_authz_context_error));

            struct RestrictedAclCase {
                const wchar_t* name;
                const wchar_t* sddl;
            };
            const std::wstring service_sid_acl =
                L"O:SYG:SYD:P(A;;0x1;;;" + g_service_sid + L")";
            const RestrictedAclCase cases[] = {
                {L"ordinary-user-only", L"O:SYG:SYD:P(A;;0x1;;;LS)"},
                {L"service-restricting-sid-only", service_sid_acl.c_str()},
                {L"everyone-restricting-sid-only", L"O:SYG:SYD:P(A;;0x1;;;WD)"}
            };
            for (const auto& test_case : cases) {
                PSECURITY_DESCRIPTOR synthetic_descriptor = nullptr;
                const BOOL descriptor_ok = ConvertStringSecurityDescriptorToSecurityDescriptorW(
                    test_case.sddl, SDDL_REVISION_1, &synthetic_descriptor, nullptr);
                const DWORD descriptor_error = descriptor_ok ? ERROR_SUCCESS : GetLastError();
                GENERIC_MAPPING synthetic_registry_mapping{
                    KEY_READ, KEY_WRITE, KEY_EXECUTE, KEY_ALL_ACCESS};
                ACCESS_MASK synthetic_accesscheck_granted = 0;
                DWORD synthetic_privilege_bytes = 4096;
                std::vector<BYTE> synthetic_privileges(synthetic_privilege_bytes);
                BOOL synthetic_accesscheck_allowed = FALSE;
                BOOL synthetic_accesscheck_ok = FALSE;
                DWORD synthetic_accesscheck_error = ERROR_SUCCESS;
                ACCESS_MASK duplicate_accesscheck_granted = 0;
                DWORD duplicate_privilege_bytes = 4096;
                std::vector<BYTE> duplicate_privileges(duplicate_privilege_bytes);
                BOOL duplicate_accesscheck_allowed = FALSE;
                BOOL duplicate_accesscheck_ok = FALSE;
                DWORD duplicate_accesscheck_error = ERROR_SUCCESS;
                ACCESS_MASK synthetic_authz_granted = 0;
                DWORD synthetic_authz_result_error = ERROR_SUCCESS;
                BOOL synthetic_authz_ok = FALSE;
                DWORD synthetic_authz_api_error = ERROR_SUCCESS;
                if (descriptor_ok) {
                    synthetic_accesscheck_ok = AccessCheck(
                        synthetic_descriptor, effective_thread_token,
                        KEY_QUERY_VALUE, &synthetic_registry_mapping,
                        reinterpret_cast<PPRIVILEGE_SET>(synthetic_privileges.data()),
                        &synthetic_privilege_bytes, &synthetic_accesscheck_granted,
                        &synthetic_accesscheck_allowed);
                    if (!synthetic_accesscheck_ok)
                        synthetic_accesscheck_error = GetLastError();
                    if (duplicate_token_created) {
                        duplicate_accesscheck_ok = AccessCheck(
                            synthetic_descriptor, duplicated_access_check_token.value,
                            KEY_QUERY_VALUE, &synthetic_registry_mapping,
                            reinterpret_cast<PPRIVILEGE_SET>(duplicate_privileges.data()),
                            &duplicate_privilege_bytes, &duplicate_accesscheck_granted,
                            &duplicate_accesscheck_allowed);
                        if (!duplicate_accesscheck_ok)
                            duplicate_accesscheck_error = GetLastError();
                    } else {
                        duplicate_accesscheck_error = duplicate_token_error;
                    }
                    AUTHZ_ACCESS_REQUEST synthetic_request{};
                    synthetic_request.DesiredAccess = KEY_QUERY_VALUE;
                    AUTHZ_ACCESS_REPLY synthetic_reply{};
                    synthetic_reply.ResultListLength = 1;
                    synthetic_reply.GrantedAccessMask = &synthetic_authz_granted;
                    synthetic_reply.Error = &synthetic_authz_result_error;
                    synthetic_authz_ok = AuthzAccessCheck(
                        0, client_context, &synthetic_request, nullptr,
                        synthetic_descriptor, nullptr, 0, &synthetic_reply, nullptr);
                    if (!synthetic_authz_ok)
                        synthetic_authz_api_error = GetLastError();
                }

                ACCESS_MASK pre_impersonation_authz_granted = 0;
                DWORD pre_impersonation_authz_result_error = ERROR_SUCCESS;
                BOOL pre_impersonation_authz_ok = FALSE;
                DWORD pre_impersonation_authz_api_error = ERROR_SUCCESS;
                if (descriptor_ok && pre_impersonation_context) {
                    AUTHZ_ACCESS_REQUEST request{};
                    request.DesiredAccess = KEY_QUERY_VALUE;
                    AUTHZ_ACCESS_REPLY reply{};
                    reply.ResultListLength = 1;
                    reply.GrantedAccessMask = &pre_impersonation_authz_granted;
                    reply.Error = &pre_impersonation_authz_result_error;
                    pre_impersonation_authz_ok = AuthzAccessCheck(
                        0, pre_impersonation_context, &request, nullptr,
                        synthetic_descriptor, nullptr, 0, &reply, nullptr);
                    if (!pre_impersonation_authz_ok)
                        pre_impersonation_authz_api_error = GetLastError();
                } else if (!pre_impersonation_context) {
                    pre_impersonation_authz_api_error = pre_impersonation_context_error;
                }

                ACCESS_MASK duplicate_authz_granted = 0;
                DWORD duplicate_authz_result_error = ERROR_SUCCESS;
                BOOL duplicate_authz_ok = FALSE;
                DWORD duplicate_authz_api_error = ERROR_SUCCESS;
                if (descriptor_ok && duplicate_authz_context) {
                    AUTHZ_ACCESS_REQUEST request{};
                    request.DesiredAccess = KEY_QUERY_VALUE;
                    AUTHZ_ACCESS_REPLY reply{};
                    reply.ResultListLength = 1;
                    reply.GrantedAccessMask = &duplicate_authz_granted;
                    reply.Error = &duplicate_authz_result_error;
                    duplicate_authz_ok = AuthzAccessCheck(
                        0, duplicate_authz_context, &request, nullptr,
                        synthetic_descriptor, nullptr, 0, &reply, nullptr);
                    if (!duplicate_authz_ok)
                        duplicate_authz_api_error = GetLastError();
                } else if (!duplicate_authz_context) {
                    duplicate_authz_api_error = duplicate_authz_context_error;
                }
                std::wstringstream synthetic_line;
                synthetic_line << L"system-broker-profile-restricted-acl-control="
                    << test_case.name
                    << L";descriptor-ok=" << (descriptor_ok ? 1 : 0)
                    << L";descriptor-win32=" << descriptor_error
                    << L";accesscheck-ok=" << (synthetic_accesscheck_ok ? 1 : 0)
                    << L";accesscheck-allowed=" << (synthetic_accesscheck_allowed ? 1 : 0)
                    << L";accesscheck-granted=0x" << std::hex
                    << synthetic_accesscheck_granted << std::dec
                    << L";accesscheck-win32=" << synthetic_accesscheck_error
                    << L";duplicate-accesscheck-ok=" << (duplicate_accesscheck_ok ? 1 : 0)
                    << L";duplicate-accesscheck-allowed=" << (duplicate_accesscheck_allowed ? 1 : 0)
                    << L";duplicate-accesscheck-granted=0x" << std::hex
                    << duplicate_accesscheck_granted << std::dec
                    << L";duplicate-accesscheck-win32=" << duplicate_accesscheck_error
                    << L";authz-ok=" << (synthetic_authz_ok ? 1 : 0)
                    << L";authz-allowed=" << (synthetic_authz_ok &&
                        synthetic_authz_result_error == ERROR_SUCCESS ? 1 : 0)
                    << L";authz-granted=0x" << std::hex << synthetic_authz_granted << std::dec
                    << L";authz-result-error=" << synthetic_authz_result_error
                    << L";authz-win32=" << synthetic_authz_api_error
                    << L";authz-preimp-ok=" << (pre_impersonation_authz_ok ? 1 : 0)
                    << L";authz-preimp-allowed=" << (pre_impersonation_authz_ok &&
                        pre_impersonation_authz_result_error == ERROR_SUCCESS ? 1 : 0)
                    << L";authz-preimp-granted=0x" << std::hex
                    << pre_impersonation_authz_granted << std::dec
                    << L";authz-preimp-result-error=" << pre_impersonation_authz_result_error
                    << L";authz-preimp-win32=" << pre_impersonation_authz_api_error
                    << L";authz-duplicate-ok=" << (duplicate_authz_ok ? 1 : 0)
                    << L";authz-duplicate-allowed=" << (duplicate_authz_ok &&
                        duplicate_authz_result_error == ERROR_SUCCESS ? 1 : 0)
                    << L";authz-duplicate-granted=0x" << std::hex
                    << duplicate_authz_granted << std::dec
                    << L";authz-duplicate-result-error=" << duplicate_authz_result_error
                    << L";authz-duplicate-win32=" << duplicate_authz_api_error;
                AppendReport(synthetic_line.str());
                if (synthetic_descriptor) LocalFree(synthetic_descriptor);
            }
            if (duplicate_authz_context)
                AuthzFreeContext(duplicate_authz_context);
        }
        // Describe the exact registry security descriptor that both access
        // check engines evaluate. This is read-only and records ACE order,
        // type, flags, mask, and trustee SID so the Authz disagreement can be
        // traced to the actual DACL rather than inferred from aggregate SDDL.
        auto* registry_descriptor =
            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data());
        BOOL registry_descriptor_owner_defaulted = FALSE;
        PSID registry_descriptor_owner = nullptr;
        Check(GetSecurityDescriptorOwner(registry_descriptor,
            &registry_descriptor_owner, &registry_descriptor_owner_defaulted),
            "GetSecurityDescriptorOwner(registry diagnostic)");
        BOOL registry_dacl_present = FALSE;
        BOOL registry_dacl_defaulted = FALSE;
        PACL registry_dacl = nullptr;
        Check(GetSecurityDescriptorDacl(registry_descriptor,
            &registry_dacl_present, &registry_dacl, &registry_dacl_defaulted),
            "GetSecurityDescriptorDacl(registry diagnostic)");
        SECURITY_DESCRIPTOR_CONTROL descriptor_control = 0;
        DWORD descriptor_revision = 0;
        Check(GetSecurityDescriptorControl(registry_descriptor,
            &descriptor_control, &descriptor_revision),
            "GetSecurityDescriptorControl(registry diagnostic)");
        if (!registry_dacl_present || !registry_dacl)
            throw std::runtime_error("registry diagnostic descriptor has no present DACL");
        ACL_SIZE_INFORMATION registry_acl_info{};
        Check(GetAclInformation(registry_dacl, &registry_acl_info,
            sizeof(registry_acl_info), AclSizeInformation),
            "GetAclInformation(registry diagnostic)");
        std::wstringstream descriptor_shape;
        descriptor_shape << L"system-broker-profile-registry-right=" << label
            << L";descriptor-shape=1;owner=" << SidText(registry_descriptor_owner)
            << L";owner-defaulted=" << (registry_descriptor_owner_defaulted ? 1 : 0)
            << L";dacl-present=" << (registry_dacl_present ? 1 : 0)
            << L";dacl-defaulted=" << (registry_dacl_defaulted ? 1 : 0)
            << L";acl-revision=" << registry_dacl->AclRevision
            << L";ace-count=" << registry_acl_info.AceCount
            << L";sd-control=0x" << std::hex << descriptor_control
            << L";sd-revision=" << std::dec << descriptor_revision;
        AppendReport(descriptor_shape.str());
        for (DWORD ace_index = 0; ace_index < registry_acl_info.AceCount; ++ace_index) {
            LPVOID ace_pointer = nullptr;
            Check(GetAce(registry_dacl, ace_index, &ace_pointer),
                "GetAce(registry diagnostic)");
            if (!ace_pointer)
                throw std::runtime_error("registry diagnostic DACL contains a null ACE");
            const auto* ace_header = static_cast<const ACE_HEADER*>(ace_pointer);
            const auto* ace_bytes = reinterpret_cast<const BYTE*>(ace_pointer);
            ACCESS_MASK ace_mask = 0;
            size_t sid_offset = 0;
            bool has_mask = false;
            bool object_ace = false;
            switch (ace_header->AceType) {
            case ACCESS_ALLOWED_ACE_TYPE:
            case ACCESS_DENIED_ACE_TYPE:
            case SYSTEM_AUDIT_ACE_TYPE:
            case SYSTEM_ALARM_ACE_TYPE:
            case ACCESS_ALLOWED_CALLBACK_ACE_TYPE:
            case ACCESS_DENIED_CALLBACK_ACE_TYPE:
            case SYSTEM_AUDIT_CALLBACK_ACE_TYPE:
            case SYSTEM_ALARM_CALLBACK_ACE_TYPE:
                if (ace_header->AceSize >= offsetof(ACCESS_ALLOWED_ACE, SidStart)) {
                    ace_mask = *reinterpret_cast<const ACCESS_MASK*>(
                        ace_bytes + offsetof(ACCESS_ALLOWED_ACE, Mask));
                    sid_offset = offsetof(ACCESS_ALLOWED_ACE, SidStart);
                    has_mask = true;
                }
                break;
            case ACCESS_ALLOWED_OBJECT_ACE_TYPE:
            case ACCESS_DENIED_OBJECT_ACE_TYPE:
            case SYSTEM_AUDIT_OBJECT_ACE_TYPE:
            case SYSTEM_ALARM_OBJECT_ACE_TYPE:
            case ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE:
            case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE: {
                if (ace_header->AceSize >= offsetof(ACCESS_ALLOWED_OBJECT_ACE, ObjectType)) {
                    ace_mask = *reinterpret_cast<const ACCESS_MASK*>(
                        ace_bytes + offsetof(ACCESS_ALLOWED_OBJECT_ACE, Mask));
                    const DWORD object_flags = *reinterpret_cast<const DWORD*>(
                        ace_bytes + offsetof(ACCESS_ALLOWED_OBJECT_ACE, Flags));
                    sid_offset = offsetof(ACCESS_ALLOWED_OBJECT_ACE, ObjectType);
                    if (object_flags & ACE_OBJECT_TYPE_PRESENT) sid_offset += sizeof(GUID);
                    if (object_flags & ACE_INHERITED_OBJECT_TYPE_PRESENT) sid_offset += sizeof(GUID);
                    has_mask = true;
                    object_ace = true;
                }
                break;
            }
            default:
                break;
            }
            std::wstring ace_sid = L"not-decoded";
            if (sid_offset && sid_offset + 8 <= ace_header->AceSize) {
                PSID candidate_sid = const_cast<SID*>(
                    reinterpret_cast<const SID*>(ace_bytes + sid_offset));
                const auto* sid_bytes = reinterpret_cast<const BYTE*>(candidate_sid);
                const size_t expected_sid_bytes =
                    8 + static_cast<size_t>(sid_bytes[1]) * sizeof(DWORD);
                if (expected_sid_bytes <= ace_header->AceSize - sid_offset &&
                    IsValidSid(candidate_sid) &&
                    GetLengthSid(candidate_sid) == expected_sid_bytes)
                    ace_sid = SidText(candidate_sid);
            }
            std::wstringstream ace_line;
            ace_line << L"system-broker-profile-registry-right=" << label
                << L";ace-index=" << ace_index
                << L";ace-type=" << static_cast<unsigned int>(ace_header->AceType)
                << L";ace-flags=0x" << std::hex << static_cast<unsigned int>(ace_header->AceFlags)
                << L";ace-size=" << std::dec << ace_header->AceSize
                << L";ace-mask=";
            if (has_mask) ace_line << L"0x" << std::hex << ace_mask << std::dec;
            else ace_line << L"unavailable";
            ace_line << L";object-ace=" << (object_ace ? 1 : 0)
                << L";ace-sid=" << ace_sid;
            AppendReport(ace_line.str());
        }

        ACCESS_MASK granted = 0;
        DWORD result_error = ERROR_SUCCESS;
        DWORD api_error = ERROR_SUCCESS;
        BOOL check_ok = FALSE;
        AUTHZ_ACCESS_REQUEST request{};
        request.DesiredAccess = desired_access;
        if (context_ok) {
            AUTHZ_ACCESS_REPLY reply{};
            reply.ResultListLength = 1;
            reply.GrantedAccessMask = &granted;
            reply.Error = &result_error;
            AppendReport(std::wstring(L"system-broker-registry-authz-phase=before-authz-access-check;label=") + label);
            check_ok = AuthzAccessCheck(0, client_context, &request, nullptr,
                reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
                nullptr, 0, &reply, nullptr);
            if (!check_ok) api_error = GetLastError();
            AppendReport(std::wstring(L"system-broker-registry-authz-phase=after-authz-access-check;label=") + label);
        }
        // Cross-check Authz against Win32 AccessCheck using the exact same
        // impersonation token and registry descriptor. Read-only diagnostic.
        ACCESS_MASK win32_granted = 0;
        DWORD win32_privilege_bytes = 4096;
        std::vector<BYTE> win32_privilege_storage(win32_privilege_bytes);
        BOOL win32_access_allowed = FALSE;
        GENERIC_MAPPING registry_mapping{KEY_READ, KEY_WRITE, KEY_EXECUTE, KEY_ALL_ACCESS};
        BOOL win32_check_ok = FALSE;
        DWORD win32_check_error = ERROR_SUCCESS;
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=before-win32-access-check;label=") + label);
        if (thread_token_ok) {
            win32_check_ok = AccessCheck(
                reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
                effective_thread_token, desired_access, &registry_mapping,
                reinterpret_cast<PPRIVILEGE_SET>(win32_privilege_storage.data()),
                &win32_privilege_bytes, &win32_granted, &win32_access_allowed);
            if (!win32_check_ok) win32_check_error = GetLastError();
        }
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=after-win32-access-check;label=") + label +
            L";api-success=" + std::to_wstring(win32_check_ok ? 1 : 0) +
            L";allowed=" + std::to_wstring(win32_access_allowed ? 1 : 0) +
            L";win32=" + std::to_wstring(win32_check_error));
        // Break KEY_ALL_ACCESS into its individual registry rights. This
        // identifies which exact bits the real LocalService token is missing,
        // without changing the key or attempting a write.
        if (desired_access == KEY_ALL_ACCESS && thread_token_ok) {
            struct RegistryRight {
                const wchar_t* name;
                ACCESS_MASK mask;
            };
            constexpr RegistryRight rights[] = {
                {L"query-value", KEY_QUERY_VALUE},
                {L"set-value", KEY_SET_VALUE},
                {L"create-subkey", KEY_CREATE_SUB_KEY},
                {L"enumerate-subkeys", KEY_ENUMERATE_SUB_KEYS},
                {L"notify", KEY_NOTIFY},
                {L"create-link", KEY_CREATE_LINK},
                {L"delete", DELETE},
                {L"read-control", READ_CONTROL},
                {L"write-dac", WRITE_DAC},
                {L"write-owner", WRITE_OWNER}
            };
            for (const auto& right : rights) {
                ACCESS_MASK right_granted = 0;
                DWORD right_privilege_bytes = 4096;
                std::vector<BYTE> right_privilege_storage(right_privilege_bytes);
                BOOL right_allowed = FALSE;
                const BOOL right_check_ok = AccessCheck(
                    reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
                    effective_thread_token, right.mask, &registry_mapping,
                    reinterpret_cast<PPRIVILEGE_SET>(right_privilege_storage.data()),
                    &right_privilege_bytes, &right_granted, &right_allowed);
                const DWORD right_check_error = right_check_ok ? ERROR_SUCCESS : GetLastError();

                ACCESS_MASK authz_granted = 0;
                DWORD authz_result_error = ERROR_SUCCESS;
                BOOL authz_check_ok = FALSE;
                if (context_ok) {
                    AUTHZ_ACCESS_REQUEST right_request{};
                    right_request.DesiredAccess = right.mask;
                    AUTHZ_ACCESS_REPLY right_reply{};
                    right_reply.ResultListLength = 1;
                    right_reply.GrantedAccessMask = &authz_granted;
                    right_reply.Error = &authz_result_error;
                    authz_check_ok = AuthzAccessCheck(0, client_context, &right_request,
                        nullptr, reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
                        nullptr, 0, &right_reply, nullptr);
                }

                ACCESS_MASK pre_authz_granted = 0;
                DWORD pre_authz_result_error = ERROR_SUCCESS;
                BOOL pre_authz_check_ok = FALSE;
                if (pre_impersonation_context) {
                    AUTHZ_ACCESS_REQUEST pre_request{};
                    pre_request.DesiredAccess = right.mask;
                    AUTHZ_ACCESS_REPLY pre_reply{};
                    pre_reply.ResultListLength = 1;
                    pre_reply.GrantedAccessMask = &pre_authz_granted;
                    pre_reply.Error = &pre_authz_result_error;
                    pre_authz_check_ok = AuthzAccessCheck(0, pre_impersonation_context,
                        &pre_request, nullptr,
                        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
                        nullptr, 0, &pre_reply, nullptr);
                } else {
                    pre_authz_result_error = pre_impersonation_context_error;
                }
                std::wstringstream right_line;
                right_line << L"system-broker-profile-registry-right=" << label
                    << L";right=" << right.name
                    << L";mask=0x" << std::hex << right.mask
                    << L";accesscheck-ok=" << (right_check_ok ? 1 : 0)
                    << L";accesscheck-allowed=" << (right_check_ok && right_allowed ? 1 : 0)
                    << L";accesscheck-granted=0x" << right_granted
                    << L";accesscheck-error=" << std::dec << right_check_error
                    << L";authz-ok=" << (authz_check_ok ? 1 : 0)
                    << L";authz-allowed=" << (authz_check_ok && authz_result_error == ERROR_SUCCESS ? 1 : 0)
                    << L";authz-granted=0x" << std::hex << authz_granted << std::dec
                    << L";authz-error=" << authz_result_error
                    << L";pre-impersonation-authz-ok=" << (pre_authz_check_ok ? 1 : 0)
                    << L";pre-impersonation-authz-allowed="
                    << (pre_authz_check_ok && pre_authz_result_error == ERROR_SUCCESS ? 1 : 0)
                    << L";pre-impersonation-authz-granted=0x" << std::hex << pre_authz_granted << std::dec
                    << L";pre-impersonation-authz-error=" << pre_authz_result_error;
                AppendReport(right_line.str());
            }
        }

        std::wstringstream win32_check_line;
        win32_check_line << L"system-broker-profile-registry-accesscheck=" << label
            << L";thread-token=" << (thread_token_ok ? 1 : 0)
            << L";api-success=" << (win32_check_ok ? 1 : 0)
            << L";allowed=" << (win32_access_allowed ? 1 : 0)
            << L";desired=0x" << std::hex << desired_access
            << L";granted=0x" << win32_granted << std::dec
            << L";api-win32=" << win32_check_error;
        AppendReport(win32_check_line.str());
        LPWSTR sddl = nullptr;
        const BOOL sddl_ok = ConvertSecurityDescriptorToStringSecurityDescriptorW(
            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
            SDDL_REVISION_1, registry_security_information, &sddl, nullptr);
        std::wstringstream line;
        line << L"system-broker-profile-registry-authz=" << label
            << L";descriptor=ok;rm=" << (authz_rm_ok ? 1 : 0)
            << L";rm-win32=" << authz_rm_error
            << L";thread-token=" << (thread_token_ok ? 1 : 0)
            << L";thread-token-win32=" << thread_token_error
            << L";context=" << (context_ok ? 1 : 0)
            << L";context-win32=" << context_error
            << L";api-success=" << (check_ok ? 1 : 0)
            << L";allowed=" << (check_ok && result_error == ERROR_SUCCESS ? 1 : 0)
            << L";desired=0x" << std::hex << desired_access
            << L";granted=0x" << granted << std::dec
            << L";result-error=" << result_error
            << L";api-win32=" << api_error
            << L";win32-accesscheck-api-success=" << (win32_check_ok ? 1 : 0)
            << L";win32-accesscheck-allowed=" << (win32_access_allowed ? 1 : 0)
            << L";win32-accesscheck-granted=0x" << std::hex << win32_granted << std::dec
            << L";win32-accesscheck-error=" << win32_check_error;
        if (sddl_ok && sddl) line << L";sddl=" << sddl;
        else line << L";sddl-error=" << GetLastError();
        AppendReport(line.str());
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=access-check-complete;label=") + label);

        // Compare the real registry descriptor with an in-memory-only copy
        // that adds exactly the Restore service SID and the requested rights.
        // This is diagnostic: the actual registry key is never modified.
        if (check_ok && client_context) {
            BOOL owner_defaulted = FALSE;
            BOOL group_defaulted = FALSE;
            PSID descriptor_owner = nullptr;
            PSID descriptor_group = nullptr;
            Check(GetSecurityDescriptorOwner(
                reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
                &descriptor_owner, &owner_defaulted),
                "GetSecurityDescriptorOwner(registry comparison)");
            Check(GetSecurityDescriptorGroup(
                reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
                &descriptor_group, &group_defaulted),
                "GetSecurityDescriptorGroup(registry comparison)");
            BOOL dacl_present = FALSE;
            BOOL dacl_defaulted = FALSE;
            PACL original_dacl = nullptr;
            Check(GetSecurityDescriptorDacl(
                reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor_bytes.data()),
                &dacl_present, &original_dacl, &dacl_defaulted),
                "GetSecurityDescriptorDacl(registry comparison)");
            if (!dacl_present || !original_dacl)
                throw std::runtime_error("registry comparison descriptor has no present DACL");

            PSID comparison_service_sid = nullptr;
            Check(ConvertStringSidToSidW(g_service_sid.c_str(), &comparison_service_sid),
                "ConvertStringSidToSidW(registry comparison service SID)");
            const DWORD comparison_sid_bytes = GetLengthSid(comparison_service_sid);
            const DWORD comparison_ace_bytes = static_cast<DWORD>(
                sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + comparison_sid_bytes);
            if (original_dacl->AclSize > MAXDWORD - comparison_ace_bytes - 64) {
                LocalFree(comparison_service_sid);
                throw std::runtime_error("registry comparison DACL size overflow");
            }
            std::vector<BYTE> comparison_acl_bytes(
                static_cast<size_t>(original_dacl->AclSize) + comparison_ace_bytes + 64);
            PACL comparison_acl = reinterpret_cast<PACL>(comparison_acl_bytes.data());
            Check(InitializeAcl(comparison_acl,
                static_cast<DWORD>(comparison_acl_bytes.size()), ACL_REVISION),
                "InitializeAcl(registry comparison)");
            ACL_SIZE_INFORMATION original_acl_info{};
            Check(GetAclInformation(original_dacl, &original_acl_info,
                sizeof(original_acl_info), AclSizeInformation),
                "GetAclInformation(registry comparison)");
            for (DWORD ace_index = 0; ace_index < original_acl_info.AceCount; ++ace_index) {
                LPVOID original_ace = nullptr;
                Check(GetAce(original_dacl, ace_index, &original_ace),
                    "GetAce(registry comparison)");
                if (!original_ace) {
                    LocalFree(comparison_service_sid);
                    throw std::runtime_error("registry comparison DACL contains a null ACE");
                }
                const auto* ace_header = static_cast<const ACE_HEADER*>(original_ace);
                Check(AddAce(comparison_acl, ACL_REVISION, MAXDWORD,
                    original_ace, ace_header->AceSize),
                    "AddAce(registry comparison)");
            }
            Check(AddAccessAllowedAceEx(comparison_acl, ACL_REVISION, 0,
                desired_access, comparison_service_sid),
                "AddAccessAllowedAceEx(registry service-SID comparison)");
            LocalFree(comparison_service_sid);

            SECURITY_DESCRIPTOR comparison_descriptor{};
            Check(InitializeSecurityDescriptor(&comparison_descriptor,
                SECURITY_DESCRIPTOR_REVISION),
                "InitializeSecurityDescriptor(registry comparison)");
            Check(SetSecurityDescriptorOwner(&comparison_descriptor,
                descriptor_owner, FALSE),
                "SetSecurityDescriptorOwner(registry comparison)");
            Check(SetSecurityDescriptorGroup(&comparison_descriptor,
                descriptor_group, FALSE),
                "SetSecurityDescriptorGroup(registry comparison)");
            Check(SetSecurityDescriptorDacl(&comparison_descriptor,
                TRUE, comparison_acl, FALSE),
                "SetSecurityDescriptorDacl(registry comparison)");

            ACCESS_MASK comparison_granted = 0;
            DWORD comparison_result_error = ERROR_SUCCESS;
            AUTHZ_ACCESS_REPLY comparison_reply{};
            comparison_reply.ResultListLength = 1;
            comparison_reply.GrantedAccessMask = &comparison_granted;
            comparison_reply.Error = &comparison_result_error;
            const BOOL comparison_ok = AuthzAccessCheck(0, client_context, &request,
                nullptr, &comparison_descriptor, nullptr, 0, &comparison_reply, nullptr);
            const DWORD comparison_api_error = comparison_ok ? ERROR_SUCCESS : GetLastError();
            std::wstringstream comparison_line;
            comparison_line << L"system-broker-profile-registry-authz-service-sid-comparison="
                << label << L";api-success=" << (comparison_ok ? 1 : 0)
                << L";allowed=" << (comparison_ok && comparison_result_error == ERROR_SUCCESS ? 1 : 0)
                << L";desired=0x" << std::hex << desired_access
                << L";granted=0x" << comparison_granted << std::dec
                << L";result-error=" << comparison_result_error
                << L";api-win32=" << comparison_api_error;
            AppendReport(comparison_line.str());

            // Validate the DACL hypothesis with real Win32 registry operations
            // against disposable HKLM keys. Only the DACL is copied; the source
            // AppContainer mapping key is never modified or opened for writing.
            auto run_registry_write_canary = [&](const wchar_t* variant, PACL canary_dacl,
                                                  bool expect_allowed) {
                const std::wstring canary_path =
                    L"SOFTWARE\\midSunday_RestoreRegistryDaclCanary_" +
                    std::to_wstring(GetCurrentProcessId()) + L"_" +
                    std::to_wstring(GetTickCount64()) + L"_" + variant;
                SECURITY_DESCRIPTOR canary_descriptor{};
                Check(InitializeSecurityDescriptor(&canary_descriptor,
                    SECURITY_DESCRIPTOR_REVISION),
                    "InitializeSecurityDescriptor(registry write canary)");
                Check(SetSecurityDescriptorDacl(&canary_descriptor, TRUE,
                    canary_dacl, FALSE),
                    "SetSecurityDescriptorDacl(registry write canary)");
                // Prevent inherited HKLM\\SOFTWARE ACEs from changing the
                // DACL under test; preserve only the captured source DACL.
                Check(SetSecurityDescriptorControl(&canary_descriptor,
                    SE_DACL_PROTECTED, SE_DACL_PROTECTED),
                    "SetSecurityDescriptorControl(registry write canary)");
                SECURITY_ATTRIBUTES canary_attributes{};
                canary_attributes.nLength = sizeof(canary_attributes);
                canary_attributes.lpSecurityDescriptor = &canary_descriptor;

                // The surrounding registry probe is impersonating restricted
                // LocalService. Create the disposable parent as the SYSTEM broker,
                // then apply the captured DACL so the test isolates the target
                // access check rather than HKLM\\SOFTWARE parent creation rights.
                AppendReport(std::wstring(L"system-broker-registry-canary-phase=before-outer-revert;variant=") + variant);
                const BOOL outer_reverted = RevertToSelf();
                AppendReport(std::wstring(L"system-broker-registry-canary-phase=after-outer-revert;variant=") + variant + L";ok=" + std::to_wstring(outer_reverted ? 1 : 0));
                const DWORD outer_revert_error = outer_reverted ? ERROR_SUCCESS : GetLastError();
                if (!outer_reverted)
                    throw std::runtime_error("RevertToSelf before registry write canary failed;win32=" +
                        std::to_string(outer_revert_error));

                HKEY created_key = nullptr;
                DWORD disposition = 0;
                AppendReport(std::wstring(L"system-broker-registry-canary-phase=before-system-create;variant=") + variant);
                const LSTATUS create_status = RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                    canary_path.c_str(), 0, nullptr, REG_OPTION_VOLATILE,
                    KEY_ALL_ACCESS, &canary_attributes, &created_key, &disposition);
                AppendReport(std::wstring(L"system-broker-registry-canary-phase=after-system-create;variant=") + variant + L";status=" + std::to_wstring(create_status));
                if (create_status != ERROR_SUCCESS) {
                    const DWORD restore_error = ImpersonateLoggedOnUser(impersonation_token)
                        ? ERROR_SUCCESS : GetLastError();
                    throw std::runtime_error("RegCreateKeyExW(registry write canary) failed;win32=" +
                        std::to_string(create_status) + ";restore-impersonation-win32=" +
                        std::to_string(restore_error));
                }
                if (disposition != REG_CREATED_NEW_KEY) {
                    RegCloseKey(created_key);
                    (void)RegDeleteKeyW(HKEY_LOCAL_MACHINE, canary_path.c_str());
                    const BOOL restored = ImpersonateLoggedOnUser(impersonation_token);
                    const DWORD restore_error = restored ? ERROR_SUCCESS : GetLastError();
                    if (!restored)
                        throw std::runtime_error("registry write canary reused a key and outer impersonation restore failed;win32=" +
                            std::to_string(restore_error));
                    throw std::runtime_error("registry write canary unexpectedly reused a key");
                }
                RegCloseKey(created_key);

                LSTATUS set_value_status = ERROR_ACCESS_DENIED;
                LSTATUS create_subkey_status = ERROR_ACCESS_DENIED;
                LSTATUS set_value_open_status = ERROR_ACCESS_DENIED;
                LSTATUS create_subkey_open_status = ERROR_ACCESS_DENIED;
                bool child_created = false;
                AppendReport(std::wstring(L"system-broker-registry-canary-phase=before-localservice-impersonate;variant=") + variant);
                const BOOL impersonated = ImpersonateLoggedOnUser(impersonation_token);
                AppendReport(std::wstring(L"system-broker-registry-canary-phase=after-localservice-impersonate;variant=") + variant + L";ok=" + std::to_wstring(impersonated ? 1 : 0));
                const DWORD impersonate_error = impersonated ? ERROR_SUCCESS : GetLastError();
                if (impersonated) {
                    HKEY value_key = nullptr;
                    AppendReport(std::wstring(L"system-broker-registry-canary-phase=before-set-value-open;variant=") + variant);
                    set_value_open_status = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                        canary_path.c_str(), 0, KEY_SET_VALUE, &value_key);
                    AppendReport(std::wstring(L"system-broker-registry-canary-phase=after-set-value-open;variant=") + variant + L";status=" + std::to_wstring(set_value_open_status));
                    if (set_value_open_status == ERROR_SUCCESS) {
                        const DWORD marker = 0x353;
                        AppendReport(std::wstring(L"system-broker-registry-canary-phase=before-set-value;variant=") + variant);
                        set_value_status = RegSetValueExW(value_key, L"WriteProbe",
                            0, REG_DWORD, reinterpret_cast<const BYTE*>(&marker),
                            static_cast<DWORD>(sizeof(marker)));
                        AppendReport(std::wstring(L"system-broker-registry-canary-phase=after-set-value;variant=") + variant + L";status=" + std::to_wstring(set_value_status));
                        RegCloseKey(value_key);
                    } else {
                        set_value_status = set_value_open_status;
                    }

                    HKEY parent_key = nullptr;
                    AppendReport(std::wstring(L"system-broker-registry-canary-phase=before-create-subkey-open;variant=") + variant);
                    create_subkey_open_status = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                        canary_path.c_str(), 0, KEY_CREATE_SUB_KEY, &parent_key);
                    AppendReport(std::wstring(L"system-broker-registry-canary-phase=after-create-subkey-open;variant=") + variant + L";status=" + std::to_wstring(create_subkey_open_status));
                    if (create_subkey_open_status == ERROR_SUCCESS) {
                        HKEY child_key = nullptr;
                        DWORD child_disposition = 0;
                        AppendReport(std::wstring(L"system-broker-registry-canary-phase=before-create-subkey;variant=") + variant);
                        create_subkey_status = RegCreateKeyExW(parent_key, L"Child",
                            0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS,
                            nullptr, &child_key, &child_disposition);
                        AppendReport(std::wstring(L"system-broker-registry-canary-phase=after-create-subkey;variant=") + variant + L";status=" + std::to_wstring(create_subkey_status));
                        if (create_subkey_status == ERROR_SUCCESS) {
                            child_created = child_disposition == REG_CREATED_NEW_KEY;
                            RegCloseKey(child_key);
                        }
                        RegCloseKey(parent_key);
                    } else {
                        create_subkey_status = create_subkey_open_status;
                    }
                }

                const BOOL reverted = impersonated ? RevertToSelf() : TRUE;
                const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                if (child_created) {
                    const std::wstring child_path = canary_path + L"\\Child";
                    (void)RegDeleteKeyW(HKEY_LOCAL_MACHINE, child_path.c_str());
                }
                const LSTATUS cleanup_status = RegDeleteKeyW(
                    HKEY_LOCAL_MACHINE, canary_path.c_str());
                // Restore the caller's original restricted LocalService
                // impersonation before the surrounding read-only probe resumes.
                const BOOL outer_restored = ImpersonateLoggedOnUser(impersonation_token);
                const DWORD outer_restore_error = outer_restored ? ERROR_SUCCESS : GetLastError();

                const bool operations_allowed =
                    set_value_status == ERROR_SUCCESS &&
                    create_subkey_status == ERROR_SUCCESS;
                const bool operations_denied =
                    set_value_status == ERROR_ACCESS_DENIED &&
                    create_subkey_status == ERROR_ACCESS_DENIED;
                const bool passed = impersonated && reverted && outer_restored &&
                    (expect_allowed ? operations_allowed : operations_denied) &&
                    cleanup_status == ERROR_SUCCESS;

                std::wstringstream canary_line;
                canary_line << L"system-broker-profile-registry-write-canary="
                    << variant
                    << L";expected=" << (expect_allowed ? L"allowed" : L"denied")
                    << L";impersonated=" << (impersonated ? 1 : 0)
                    << L";impersonate-win32=" << impersonate_error
                    << L";set-value-open-win32=" << set_value_open_status
                    << L";set-value-win32=" << set_value_status
                    << L";create-subkey-open-win32=" << create_subkey_open_status
                    << L";create-subkey-win32=" << create_subkey_status
                    << L";reverted=" << (reverted ? 1 : 0)
                    << L";revert-win32=" << revert_error
                    << L";cleanup-win32=" << cleanup_status
                    << L";outer-impersonation-restored=" << (outer_restored ? 1 : 0)
                    << L";outer-restore-win32=" << outer_restore_error
                    << L";passed=" << (passed ? 1 : 0);
                AppendReport(canary_line.str());
                if (!passed)
                    throw std::runtime_error("disposable registry DACL write canary did not match the expected result");
            };

            if (run_write_canaries) {
                AppendReport(std::wstring(L"system-broker-registry-authz-phase=before-actual-canary;label=") + label);
                run_registry_write_canary(L"actual-dacl", original_dacl, true);
                AppendReport(std::wstring(L"system-broker-registry-authz-phase=actual-canary-complete;label=") + label);
                run_registry_write_canary(L"service-sid-dacl", comparison_acl, true);
                AppendReport(std::wstring(L"system-broker-registry-authz-phase=service-sid-canary-complete;label=") + label);
            } else {
                AppendReport(std::wstring(L"system-broker-registry-authz-canaries-skipped;label=") + label);
            }
        }
        AppendReport(std::wstring(L"system-broker-registry-authz-phase=cleanup;label=") + label);
        if (sddl) LocalFree(sddl);
        if (client_context) AuthzFreeContext(client_context);
        if (effective_thread_token) CloseHandle(effective_thread_token);
    };

    HKEY current_user = nullptr;
    const LSTATUS root_status = RegOpenCurrentUser(KEY_READ, &current_user);
    AppendReport(L"system-broker-localservice-appcontainer-registry-hkcu=" +
        std::wstring(root_status == ERROR_SUCCESS ? L"opened" : L"failed") +
        L";win32=" + std::to_wstring(root_status));
    if (root_status == ERROR_SUCCESS) {
        const std::wstring mapping_path =
            L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppContainer\\Mappings";
        // Compare Authz/AccessCheck predictions with real registry-handle
        // opens for each individual right. Opening handles performs no writes;
        // it lets the kernel's actual object access check arbitrate the result.
        auto report_registry_open_rights = [&](HKEY parent, const wchar_t* subkey,
                                                const wchar_t* label) {
            struct RegistryOpenRight {
                const wchar_t* name;
                REGSAM mask;
            };
            constexpr RegistryOpenRight rights[] = {
                {L"query-value", KEY_QUERY_VALUE},
                {L"set-value", KEY_SET_VALUE},
                {L"create-subkey", KEY_CREATE_SUB_KEY},
                {L"enumerate-subkeys", KEY_ENUMERATE_SUB_KEYS},
                {L"notify", KEY_NOTIFY},
                {L"create-link", KEY_CREATE_LINK},
                {L"delete", DELETE},
                {L"read-control", READ_CONTROL},
                {L"write-dac", WRITE_DAC},
                {L"write-owner", WRITE_OWNER}
            };
            for (const auto& right : rights) {
                HKEY opened = nullptr;
                const LSTATUS status = RegOpenKeyExW(parent, subkey, 0,
                    right.mask, &opened);
                if (opened) RegCloseKey(opened);
                AppendReport(std::wstring(L"system-broker-profile-registry-open-right=") +
                    label + L";right=" + right.name + L";mask=0x" +
                    [&]() { std::wstringstream value; value << std::hex << right.mask; return value.str(); }() +
                    L";opened=" + (status == ERROR_SUCCESS ? L"1" : L"0") +
                    L";win32=" + std::to_wstring(status));
            }
        };
        HKEY mapping_root = nullptr;
        const LSTATUS mapping_status = RegOpenKeyExW(current_user, mapping_path.c_str(),
            0, KEY_READ, &mapping_root);
        AppendReport(L"system-broker-localservice-appcontainer-mapping-root=" +
            std::wstring(mapping_status == ERROR_SUCCESS ? L"opened" : L"failed") +
            L";win32=" + std::to_wstring(mapping_status));
        if (mapping_status == ERROR_SUCCESS) {
            report_registry_open_rights(current_user, mapping_path.c_str(), L"mapping-root");
            report_registry_authz(mapping_root, L"mapping-root-set-value-create-subkey",
                KEY_SET_VALUE | KEY_CREATE_SUB_KEY);
            // Evaluate the broader access request against the real DACL using
            // the exact LocalService thread token. This is read-only; the
            // write-canary portion is intentionally disabled for this mask.
            AppendReport(L"system-broker-localservice-appcontainer-mapping-root-all-access-check=begin");
            report_registry_authz(mapping_root, L"mapping-root-all-access",
                KEY_ALL_ACCESS, false);
            AppendReport(L"system-broker-localservice-appcontainer-mapping-root-all-access-check=complete");
        }
        // CreateAppContainerToken may request a broader registry access mask
        // than the write-only rights checked above. Probe the real key without
        // changing it, and compare the open result with Authz's DACL decision.
        HKEY mapping_all_access_key = nullptr;
        const LSTATUS mapping_all_access_status = RegOpenKeyExW(
            current_user, mapping_path.c_str(), 0, KEY_ALL_ACCESS,
            &mapping_all_access_key);
        AppendReport(L"system-broker-localservice-appcontainer-mapping-root-all-access=" +
            std::wstring(mapping_all_access_status == ERROR_SUCCESS ? L"opened" : L"denied") +
            L";win32=" + std::to_wstring(mapping_all_access_status));
        if (mapping_all_access_status == ERROR_SUCCESS) {
            report_registry_authz(mapping_all_access_key, L"mapping-root-all-access",
                KEY_ALL_ACCESS);
            RegCloseKey(mapping_all_access_key);
        }
        HKEY mapping_write_key = nullptr;
        const LSTATUS mapping_write_status = RegOpenKeyExW(current_user, mapping_path.c_str(),
            0, KEY_SET_VALUE | KEY_CREATE_SUB_KEY, &mapping_write_key);
        AppendReport(L"system-broker-localservice-appcontainer-mapping-root-write=" +
            std::wstring(mapping_write_status == ERROR_SUCCESS ? L"opened" : L"failed") +
            L";win32=" + std::to_wstring(mapping_write_status));
        if (mapping_write_key) RegCloseKey(mapping_write_key);
        if (mapping_status == ERROR_SUCCESS) {
            HKEY profile_key = nullptr;
            const LSTATUS read_status = RegOpenKeyExW(mapping_root, g_package_sid.c_str(),
                0, KEY_READ, &profile_key);
            AppendReport(L"system-broker-localservice-appcontainer-registry-read=" +
                std::wstring(read_status == ERROR_SUCCESS ? L"opened" : L"failed") +
                L";win32=" + std::to_wstring(read_status));
            if (read_status == ERROR_SUCCESS) {
                report_registry_open_rights(mapping_root, g_package_sid.c_str(), L"package-mapping");
                report_registry_authz(profile_key, L"package-mapping-set-value-create-subkey",
                    KEY_SET_VALUE | KEY_CREATE_SUB_KEY);
                AppendReport(L"system-broker-localservice-appcontainer-package-mapping-all-access-check=begin");
                report_registry_authz(profile_key, L"package-mapping-all-access",
                    KEY_ALL_ACCESS, false);
                AppendReport(L"system-broker-localservice-appcontainer-package-mapping-all-access-check=complete");
                HKEY profile_all_access_key = nullptr;
                const LSTATUS profile_all_access_status = RegOpenKeyExW(
                    mapping_root, g_package_sid.c_str(), 0, KEY_ALL_ACCESS,
                    &profile_all_access_key);
                AppendReport(L"system-broker-localservice-appcontainer-package-mapping-all-access=" +
                    std::wstring(profile_all_access_status == ERROR_SUCCESS ? L"opened" : L"denied") +
                    L";win32=" + std::to_wstring(profile_all_access_status));
                if (profile_all_access_status == ERROR_SUCCESS) {
                    report_registry_authz(profile_all_access_key,
                        L"package-mapping-all-access", KEY_ALL_ACCESS);
                    RegCloseKey(profile_all_access_key);
                }
                DWORD needed = 0;
                LSTATUS security_status = RegGetKeySecurity(profile_key,
                    DACL_SECURITY_INFORMATION, nullptr, &needed);
                if (security_status == ERROR_INSUFFICIENT_BUFFER && needed != 0) {
                    std::vector<BYTE> descriptor(needed);
                    security_status = RegGetKeySecurity(profile_key,
                        DACL_SECURITY_INFORMATION,
                        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()), &needed);
                    if (security_status == ERROR_SUCCESS) {
                        LPWSTR descriptor_text = nullptr;
                        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                                reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
                                SDDL_REVISION_1, DACL_SECURITY_INFORMATION,
                                &descriptor_text, nullptr)) {
                            AppendReport(L"system-broker-localservice-appcontainer-registry-sddl=" +
                                std::wstring(descriptor_text));
                            LocalFree(descriptor_text);
                        } else {
                            AppendReport(L"system-broker-localservice-appcontainer-registry-sddl-error=" +
                                std::to_wstring(GetLastError()));
                        }
                    }
                }
                AppendReport(L"system-broker-localservice-appcontainer-registry-security-query-win32=" +
                    std::to_wstring(security_status));
                RegCloseKey(profile_key);
            }

            HKEY write_key = nullptr;
            const LSTATUS write_status = RegOpenKeyExW(mapping_root, g_package_sid.c_str(),
                0, KEY_SET_VALUE | KEY_CREATE_SUB_KEY, &write_key);
            AppendReport(L"system-broker-localservice-appcontainer-registry-write=" +
                std::wstring(write_status == ERROR_SUCCESS ? L"opened" : L"failed") +
                L";win32=" + std::to_wstring(write_status));
            if (write_key) RegCloseKey(write_key);
            RegCloseKey(mapping_root);
        }
        RegCloseKey(current_user);
    }

    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    AppendReport(L"system-broker-localservice-appcontainer-registry-revert=" +
        std::to_wstring(reverted ? 1 : 0) + L";win32=" + std::to_wstring(revert_error));
    if (reverted) {
        // #610: explicit entry/exit records make the disposable ACL control's
        // execution visible independently of the parent report's summary filters.
        AppendReport(L"system-broker-profile-registry-acl-control=begin");
        #include "profile_registry_acl_probe.inc"
        AppendReport(L"system-broker-profile-registry-acl-control=complete");
    } else {
        AppendReport(L"system-broker-profile-registry-acl-control=skipped;reason=revert-failed");
    }
    if (pre_impersonation_context) AuthzFreeContext(pre_impersonation_context);
    if (authz_resource_manager) AuthzFreeResourceManager(authz_resource_manager);
    if (!reverted)
        throw std::runtime_error("RevertToSelf after LocalService AppContainer registry probe failed;win32=" +
            std::to_string(revert_error));
}

void ReportLocalServicePathAccess(HANDLE impersonation_token) {
    if (!ImpersonateLoggedOnUser(impersonation_token)) {
        AppendReport(L"system-broker-localservice-path-access=impersonation-failed;win32=" +
            std::to_wstring(GetLastError()));
        return;
    }

    const DWORD fixture_attributes = GetFileAttributesW(g_fixture_path.c_str());
    const DWORD fixture_attributes_error = fixture_attributes == INVALID_FILE_ATTRIBUTES
        ? GetLastError() : ERROR_SUCCESS;
    const DWORD directory_attributes = GetFileAttributesW(g_staging_root.c_str());
    const DWORD directory_attributes_error = directory_attributes == INVALID_FILE_ATTRIBUTES
        ? GetLastError() : ERROR_SUCCESS;

    HANDLE fixture = CreateFileW(g_fixture_path.c_str(), GENERIC_READ | GENERIC_EXECUTE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    const DWORD fixture_open_error = fixture == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    if (fixture != INVALID_HANDLE_VALUE) CloseHandle(fixture);

    HANDLE directory = CreateFileW(g_staging_root.c_str(), FILE_LIST_DIRECTORY | FILE_TRAVERSE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    const DWORD directory_open_error = directory == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    if (directory != INVALID_HANDLE_VALUE) CloseHandle(directory);

    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    AppendReport(L"system-broker-localservice-path-access=fixture-attributes-" +
        std::to_wstring(fixture_attributes == INVALID_FILE_ATTRIBUTES ? 0 : 1) +
        L"-win32-" + std::to_wstring(fixture_attributes_error) +
        L";fixture-read-execute-open-win32=" + std::to_wstring(fixture_open_error) +
        L";staging-attributes-" + std::to_wstring(directory_attributes == INVALID_FILE_ATTRIBUTES ? 0 : 1) +
        L"-win32-" + std::to_wstring(directory_attributes_error) +
        L";staging-list-traverse-open-win32=" + std::to_wstring(directory_open_error) +
        L";revert=" + std::to_wstring(reverted ? 1 : 0) +
        L";revert-win32=" + std::to_wstring(revert_error));
    if (!reverted)
        throw std::runtime_error("RevertToSelf after LocalService path access diagnostic failed;win32=" +
            std::to_string(revert_error));
}

void VerifyLaunchPaths() {
    const DWORD fixture_attributes = GetFileAttributesW(g_fixture_path.c_str());
    if (fixture_attributes == INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("fixture executable is not visible to LocalSystem;path=" +
            Utf8(g_fixture_path) + ";win32=" + std::to_string(GetLastError()));
    if (fixture_attributes & FILE_ATTRIBUTE_DIRECTORY)
        throw std::runtime_error("fixture executable path resolves to a directory;path=" + Utf8(g_fixture_path));
    Handle fixture;
    fixture.value = CreateFileW(g_fixture_path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (fixture.value == INVALID_HANDLE_VALUE)
        throw std::runtime_error("LocalSystem cannot open fixture executable;path=" +
            Utf8(g_fixture_path) + ";win32=" + std::to_string(GetLastError()));

    const DWORD working_attributes = GetFileAttributesW(g_staging_root.c_str());
    if (working_attributes == INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("working directory is not visible to LocalSystem;path=" +
            Utf8(g_staging_root) + ";win32=" + std::to_string(GetLastError()));
    if (!(working_attributes & FILE_ATTRIBUTE_DIRECTORY))
        throw std::runtime_error("working directory path is not a directory;path=" + Utf8(g_staging_root));

    const std::wstring marker_directory = std::filesystem::path(g_marker_path).parent_path().wstring();
    const DWORD marker_attributes = GetFileAttributesW(marker_directory.c_str());
    if (marker_attributes == INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("marker parent directory is not visible to LocalSystem;path=" +
            Utf8(marker_directory) + ";win32=" + std::to_string(GetLastError()));
    if (!(marker_attributes & FILE_ATTRIBUTE_DIRECTORY))
        throw std::runtime_error("marker parent path is not a directory;path=" + Utf8(marker_directory));
    AppendReport(L"system-broker-paths=verified;fixture=" + g_fixture_path +
        L";working-directory=" + g_staging_root + L";marker-directory=" + marker_directory);
}
void VerifyMarker() {
    Handle marker;
    marker.value = CreateFileW(g_marker_path.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(marker.value != INVALID_HANDLE_VALUE, "CreateFileW(AppContainer marker verification)");
    char contents[64]{};
    DWORD read = 0;
    Check(ReadFile(marker.value, contents, sizeof(contents), &read, nullptr),
        "ReadFile(AppContainer marker verification)");
    const char expected[] = "private AppContainer staging";
    if (read != sizeof(expected) - 1 ||
        !std::equal(contents, contents + read, expected))
        throw std::runtime_error("AppContainer marker contents do not match");
}
void VerifyIsolationCanaryDacl(const std::wstring& canary_path, PSID package_sid) {
    DWORD required = 0;
    SetLastError(ERROR_SUCCESS);
    if (GetFileSecurityW(canary_path.c_str(), DACL_SECURITY_INFORMATION,
            nullptr, 0, &required) || GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        required == 0)
        throw std::runtime_error("GetFileSecurityW(isolation canary sizing) failed;win32=" +
            std::to_string(GetLastError()));
    std::vector<BYTE> descriptor(required);
    Check(GetFileSecurityW(canary_path.c_str(), DACL_SECURITY_INFORMATION,
        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()), required, &required),
        "GetFileSecurityW(isolation canary)");

    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl = nullptr;
    Check(GetSecurityDescriptorDacl(
        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
        &present, &dacl, &defaulted), "GetSecurityDescriptorDacl(isolation canary)");
    if (!present || !dacl || defaulted)
        throw std::runtime_error("isolation canary DACL is absent or defaulted");

    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    Check(GetSecurityDescriptorControl(
        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
        &control, &revision), "GetSecurityDescriptorControl(isolation canary)");
    if (!(control & SE_DACL_PROTECTED))
        throw std::runtime_error("isolation canary DACL is not protected from inheritance");

    ACL_SIZE_INFORMATION acl_info{};
    Check(GetAclInformation(dacl, &acl_info, sizeof(acl_info), AclSizeInformation),
        "GetAclInformation(isolation canary)");
    if (acl_info.AceCount != 3)
        throw std::runtime_error("isolation canary DACL does not contain exactly three ACEs");

    LocalSid local_service_sid, world_sid, system_sid;
    Check(ConvertStringSidToSidW(L"S-1-5-19", &local_service_sid.value),
        "ConvertStringSidToSidW(LocalService canary ACE)");
    Check(ConvertStringSidToSidW(L"S-1-1-0", &world_sid.value),
        "ConvertStringSidToSidW(World canary ACE)");
    Check(ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value),
        "ConvertStringSidToSidW(LocalSystem canary ACE)");
    bool saw_local_service = false, saw_world = false, saw_system = false;
    const GENERIC_MAPPING file_mapping{
        FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    for (DWORD index = 0; index < acl_info.AceCount; ++index) {
        void* raw_ace = nullptr;
        Check(GetAce(dacl, index, &raw_ace), "GetAce(isolation canary)");
        const auto* header = static_cast<const ACE_HEADER*>(raw_ace);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE ||
            header->AceFlags != 0 ||
            header->AceSize < sizeof(ACCESS_ALLOWED_ACE))
            throw std::runtime_error("isolation canary contains an unexpected or inherited ACE");
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw_ace);
        PSID trustee = const_cast<DWORD*>(&ace->SidStart);
        if (EqualSid(trustee, package_sid))
            throw std::runtime_error("AppContainer package SID is explicitly present in canary DACL");
        DWORD normalized_mask = ace->Mask;
        MapGenericMask(&normalized_mask, const_cast<PGENERIC_MAPPING>(&file_mapping));
        if (EqualSid(trustee, local_service_sid.value)) {
            if (saw_local_service)
                throw std::runtime_error("isolation canary DACL contains duplicate LocalService ACEs");
            if (normalized_mask != FILE_GENERIC_READ)
                throw std::runtime_error("LocalService canary ACE rights mismatch;mask=" +
                    std::to_string(ace->Mask) + ";normalized=" + std::to_string(normalized_mask));
            saw_local_service = true;
        } else if (EqualSid(trustee, world_sid.value)) {
            if (saw_world)
                throw std::runtime_error("isolation canary DACL contains duplicate World ACEs");
            if (normalized_mask != FILE_GENERIC_READ)
                throw std::runtime_error("World canary ACE rights mismatch;mask=" +
                    std::to_string(ace->Mask) + ";normalized=" + std::to_string(normalized_mask));
            saw_world = true;
        } else if (EqualSid(trustee, system_sid.value)) {
            if (saw_system)
                throw std::runtime_error("isolation canary DACL contains duplicate LocalSystem ACEs");
            if (normalized_mask != FILE_ALL_ACCESS)
                throw std::runtime_error("LocalSystem canary ACE rights mismatch;mask=" +
                    std::to_string(ace->Mask) + ";normalized=" + std::to_string(normalized_mask));
            saw_system = true;
        } else {
            throw std::runtime_error("isolation canary DACL contains an unapproved trustee SID: " +
                Utf8(SidText(trustee)));
        }
    }
    if (!saw_local_service || !saw_world || !saw_system)
        throw std::runtime_error("isolation canary DACL is missing an expected trustee");
    AppendReport(L"system-broker-canary-dacl=verified;protected=yes;allow-aces=3;localservice=read;world=read;system=full;appcontainer-package-sid=absent;inherited-aces=0");
}
void CreateAndVerifyIsolationCanary(HANDLE local_service_impersonation_token,
        PSID package_sid, std::wstring& canary_path) {
    canary_path = g_staging_root + L"\\broker-isolation-canary.txt";
    Handle canary;
    canary.value = CreateFileW(canary_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(canary.value != INVALID_HANDLE_VALUE,
        "CreateFileW(AppContainer isolation canary creation)");
    const char contents[] = "LocalService-only positive control";
    DWORD written = 0;
    Check(WriteFile(canary.value, contents,
        static_cast<DWORD>(sizeof(contents) - 1), &written, nullptr),
        "WriteFile(AppContainer isolation canary)");
    if (written != sizeof(contents) - 1)
        throw std::runtime_error("AppContainer isolation canary was partially written");
    Check(CloseHandle(canary.value), "CloseHandle(AppContainer isolation canary)");
    canary.value = nullptr;

    // LocalService is granted the ordinary access check; World is also present
    // in the SCM token's restricting SID list, satisfying its second check.
    // The AppContainer package SID is deliberately absent, so the LowBox
    // child's additional package access check must deny this otherwise-readable
    // resource. This DACL applies only to this disposable canary file.
    const std::wstring sddl = L"D:P(A;;GR;;;LS)(A;;GR;;;WD)(A;;GA;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(isolation canary)");
    const BOOL acl_ok = SetFileSecurityW(canary_path.c_str(),
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
        descriptor);
    const DWORD acl_error = acl_ok ? ERROR_SUCCESS : GetLastError();
    LocalFree(descriptor);
    if (!acl_ok)
        throw std::runtime_error("SetFileSecurityW(isolation canary) failed;win32=" +
            std::to_string(acl_error));
    VerifyIsolationCanaryDacl(canary_path, package_sid);

    if (!ImpersonateLoggedOnUser(local_service_impersonation_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(isolation canary positive control) failed;win32=" +
            std::to_string(GetLastError()));
    SetLastError(ERROR_SUCCESS);
    HANDLE positive = CreateFileW(canary_path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    const DWORD open_error = positive == INVALID_HANDLE_VALUE
        ? GetLastError() : ERROR_SUCCESS;
    if (positive != INVALID_HANDLE_VALUE) CloseHandle(positive);
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(isolation canary positive control) failed;win32=" +
            std::to_string(revert_error));
    AppendReport(L"system-broker-localservice-canary-read=" +
        std::wstring(open_error == ERROR_SUCCESS ? L"allowed" : L"denied") +
        L";win32=" + std::to_wstring(open_error));
    if (open_error != ERROR_SUCCESS)
        throw std::runtime_error("exact LocalService source token could not read its positive-control canary;win32=" +
            std::to_string(open_error));
}
struct EventCanaryCleanup {
    std::wstring name;
    HANDLE handle = nullptr;
    ~EventCanaryCleanup() { if (handle) CloseHandle(handle); }
};
void VerifyEventCanaryDacl(HANDLE event_handle) {
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD status = GetSecurityInfo(event_handle, SE_KERNEL_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &descriptor);
    if (status != ERROR_SUCCESS || !descriptor)
        throw std::runtime_error("GetSecurityInfo(event canary) failed;win32=" + std::to_string(status));
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    const BOOL control_ok = GetSecurityDescriptorControl(descriptor, &control, &revision);
    if (!control_ok || revision != SECURITY_DESCRIPTOR_REVISION ||
        (control & (SE_DACL_PRESENT | SE_DACL_PROTECTED)) != (SE_DACL_PRESENT | SE_DACL_PROTECTED) ||
        !dacl || !IsValidAcl(dacl) || dacl->AceCount != 3) {
        LocalFree(descriptor);
        throw std::runtime_error("event canary DACL is absent, unprotected, or not exactly three ACEs");
    }
    bool local_service = false, world = false, system = false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(dacl, i, &raw) || !raw) {
            LocalFree(descriptor);
            throw std::runtime_error("event canary DACL ACE could not be read");
        }
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0 ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + sizeof(DWORD)) {
            LocalFree(descriptor);
            throw std::runtime_error("event canary DACL contains unsupported or inherited ACE");
        }
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
        PSID sid = const_cast<DWORD*>(&ace->SidStart);
        if (!IsValidSid(sid) ||
            GetLengthSid(sid) > header->AceSize - offsetof(ACCESS_ALLOWED_ACE, SidStart)) {
            LocalFree(descriptor);
            throw std::runtime_error("event canary DACL contains invalid trustee SID");
        }
        const std::wstring trustee = SidText(sid);
        if (trustee == L"S-1-5-19" && ace->Mask == 0x00100003 && !local_service)
            local_service = true;
        else if (trustee == L"S-1-1-0" && ace->Mask == 0x00100003 && !world)
            world = true;
        else if (trustee == L"S-1-5-18" && ace->Mask == 0x001F0003 && !system)
            system = true;
        else {
            LocalFree(descriptor);
            throw std::runtime_error("event canary DACL trustee or access mask mismatch");
        }
    }
    LocalFree(descriptor);
    if (!local_service || !world || !system)
        throw std::runtime_error("event canary DACL is missing an expected trustee");
}
void CreateAndVerifyEventCanary(HANDLE local_service_token, EventCanaryCleanup& cleanup) {
    cleanup.name = L"Global\\midSunday-Restore-EventCanary-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const std::wstring sddl = L"D:P(A;;0x00100003;;;LS)(A;;0x00100003;;;WD)(A;;GA;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(event canary)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    SetLastError(ERROR_SUCCESS);
    cleanup.handle = CreateEventW(&attributes, FALSE, FALSE, cleanup.name.c_str());
    const DWORD create_error = GetLastError();
    LocalFree(descriptor);
    if (!cleanup.handle)
        throw std::runtime_error("CreateEventW(event canary) failed;win32=" + std::to_string(create_error));
    if (create_error == ERROR_ALREADY_EXISTS)
        throw std::runtime_error("event canary unexpectedly reused an existing named object");
    VerifyEventCanaryDacl(cleanup.handle);
    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(event canary positive control) failed;win32=" +
            std::to_string(GetLastError()));
    HANDLE query = OpenEventW(0x0001 | SYNCHRONIZE, FALSE, cleanup.name.c_str());
    const DWORD query_error = query ? ERROR_SUCCESS : GetLastError();
    const DWORD wait_result = query ? WaitForSingleObject(query, 0) : WAIT_FAILED;
    if (query) CloseHandle(query);
    HANDLE modify = OpenEventW(EVENT_MODIFY_STATE, FALSE, cleanup.name.c_str());
    const DWORD modify_error = modify ? ERROR_SUCCESS : GetLastError();
    BOOL modify_ok = FALSE;
    if (modify) {
        modify_ok = SetEvent(modify);
        if (modify_ok) modify_ok = ResetEvent(modify);
        CloseHandle(modify);
    }
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(event canary positive control) failed;win32=" +
            std::to_string(revert_error));
    if (query_error != ERROR_SUCCESS || wait_result != WAIT_TIMEOUT ||
        modify_error != ERROR_SUCCESS || !modify_ok)
        throw std::runtime_error("LocalService event canary positive control failed;query-win32=" +
            std::to_string(query_error) + ";wait=" + std::to_string(wait_result) +
            ";modify-win32=" + std::to_string(modify_error));
    AppendReport(L"system-broker-localservice-event-canary=opened;query-sync=verified;modify=verified;win32=0");
}


struct MutexCanaryCleanup {
    std::wstring name;
    HANDLE handle = nullptr;
    ~MutexCanaryCleanup() { if (handle) CloseHandle(handle); }
};
void VerifyMutexCanaryDacl(HANDLE mutex_handle) {
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD status = GetSecurityInfo(mutex_handle, SE_KERNEL_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &descriptor);
    if (status != ERROR_SUCCESS || !descriptor)
        throw std::runtime_error("GetSecurityInfo(mutex canary) failed;win32=" + std::to_string(status));
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    const BOOL control_ok = GetSecurityDescriptorControl(descriptor, &control, &revision);
    if (!control_ok || revision != SECURITY_DESCRIPTOR_REVISION ||
        (control & (SE_DACL_PRESENT | SE_DACL_PROTECTED)) != (SE_DACL_PRESENT | SE_DACL_PROTECTED) ||
        !dacl || !IsValidAcl(dacl) || dacl->AceCount != 3) {
        LocalFree(descriptor);
        throw std::runtime_error("mutex canary DACL is absent, unprotected, or not exactly three ACEs");
    }
    bool local_service = false, world = false, system = false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(dacl, i, &raw) || !raw) {
            LocalFree(descriptor);
            throw std::runtime_error("mutex canary DACL ACE could not be read");
        }
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0 ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + sizeof(DWORD)) {
            LocalFree(descriptor);
            throw std::runtime_error("mutex canary DACL contains unsupported or inherited ACE");
        }
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
        PSID sid = const_cast<DWORD*>(&ace->SidStart);
        if (!IsValidSid(sid) ||
            GetLengthSid(sid) > header->AceSize - offsetof(ACCESS_ALLOWED_ACE, SidStart)) {
            LocalFree(descriptor);
            throw std::runtime_error("mutex canary DACL contains invalid trustee SID");
        }
        const std::wstring trustee = SidText(sid);
        if (trustee == L"S-1-5-19" && ace->Mask == 0x00100001 && !local_service)
            local_service = true;
        else if (trustee == L"S-1-1-0" && ace->Mask == 0x00100001 && !world)
            world = true;
        else if (trustee == L"S-1-5-18" && ace->Mask == 0x001F0001 && !system)
            system = true;
        else {
            LocalFree(descriptor);
            throw std::runtime_error("mutex canary DACL trustee or access mask mismatch");
        }
    }
    LocalFree(descriptor);
    if (!local_service || !world || !system)
        throw std::runtime_error("mutex canary DACL is missing an expected trustee");
}
void CreateAndVerifyMutexCanary(HANDLE local_service_token, MutexCanaryCleanup& cleanup) {
    cleanup.name = L"Global\\midSunday-Restore-MutexCanary-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const std::wstring sddl = L"D:P(A;;0x00100001;;;LS)(A;;0x00100001;;;WD)(A;;0x001F0001;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(mutex canary)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    SetLastError(ERROR_SUCCESS);
    cleanup.handle = CreateMutexW(&attributes, FALSE, cleanup.name.c_str());
    const DWORD create_error = GetLastError();
    LocalFree(descriptor);
    if (!cleanup.handle)
        throw std::runtime_error("CreateMutexW(mutex canary) failed;win32=" + std::to_string(create_error));
    if (create_error == ERROR_ALREADY_EXISTS)
        throw std::runtime_error("mutex canary unexpectedly reused an existing named object");
    VerifyMutexCanaryDacl(cleanup.handle);
    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(mutex canary positive control) failed;win32=" +
            std::to_string(GetLastError()));
    HANDLE synchronize = OpenMutexW(SYNCHRONIZE, FALSE, cleanup.name.c_str());
    const DWORD sync_error = synchronize ? ERROR_SUCCESS : GetLastError();
    HANDLE modify = OpenMutexW(MUTEX_MODIFY_STATE, FALSE, cleanup.name.c_str());
    const DWORD modify_error = modify ? ERROR_SUCCESS : GetLastError();
    const DWORD wait_result = synchronize ? WaitForSingleObject(synchronize, 0) : WAIT_FAILED;
    BOOL release_ok = FALSE;
    if (wait_result == WAIT_OBJECT_0 && modify) release_ok = ReleaseMutex(modify);
    if (synchronize) CloseHandle(synchronize);
    if (modify) CloseHandle(modify);
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(mutex canary positive control) failed;win32=" +
            std::to_string(revert_error));
    if (sync_error != ERROR_SUCCESS || modify_error != ERROR_SUCCESS ||
        wait_result != WAIT_OBJECT_0 || !release_ok)
        throw std::runtime_error("LocalService mutex canary positive control failed;sync-win32=" +
            std::to_string(sync_error) + ";modify-win32=" + std::to_string(modify_error) +
            ";wait=" + std::to_string(wait_result));
    AppendReport(L"system-broker-localservice-mutex-canary=synchronize=verified;modify=verified;wait-release=verified;win32=0");
}
struct SemaphoreCanaryCleanup {
    std::wstring name;
    HANDLE handle = nullptr;
    ~SemaphoreCanaryCleanup() { if (handle) CloseHandle(handle); }
};
void VerifySemaphoreCanaryDacl(HANDLE semaphore_handle) {
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD status = GetSecurityInfo(semaphore_handle, SE_KERNEL_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &descriptor);
    if (status != ERROR_SUCCESS || !descriptor)
        throw std::runtime_error("GetSecurityInfo(semaphore canary) failed;win32=" + std::to_string(status));
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    const BOOL control_ok = GetSecurityDescriptorControl(descriptor, &control, &revision);
    if (!control_ok || revision != SECURITY_DESCRIPTOR_REVISION ||
        (control & (SE_DACL_PRESENT | SE_DACL_PROTECTED)) != (SE_DACL_PRESENT | SE_DACL_PROTECTED) ||
        !dacl || !IsValidAcl(dacl) || dacl->AceCount != 3) {
        LocalFree(descriptor);
        throw std::runtime_error("semaphore canary DACL is absent, unprotected, or not exactly three ACEs");
    }
    bool local_service = false, world = false, system = false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(dacl, i, &raw) || !raw) {
            LocalFree(descriptor);
            throw std::runtime_error("semaphore canary DACL ACE could not be read");
        }
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0 ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + sizeof(DWORD)) {
            LocalFree(descriptor);
            throw std::runtime_error("semaphore canary DACL contains unsupported or inherited ACE");
        }
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
        PSID sid = const_cast<DWORD*>(&ace->SidStart);
        if (!IsValidSid(sid) ||
            GetLengthSid(sid) > header->AceSize - offsetof(ACCESS_ALLOWED_ACE, SidStart)) {
            LocalFree(descriptor);
            throw std::runtime_error("semaphore canary DACL contains invalid trustee SID");
        }
        const std::wstring trustee = SidText(sid);
        if (trustee == L"S-1-5-19" && ace->Mask == 0x00100002 && !local_service)
            local_service = true;
        else if (trustee == L"S-1-1-0" && ace->Mask == 0x00100002 && !world)
            world = true;
        else if (trustee == L"S-1-5-18" && ace->Mask == 0x001F0003 && !system)
            system = true;
        else {
            LocalFree(descriptor);
            throw std::runtime_error("semaphore canary DACL trustee or access mask mismatch");
        }
    }
    LocalFree(descriptor);
    if (!local_service || !world || !system)
        throw std::runtime_error("semaphore canary DACL is missing an expected trustee");
}
void CreateAndVerifySemaphoreCanary(HANDLE local_service_token, SemaphoreCanaryCleanup& cleanup) {
    cleanup.name = L"Global\\midSunday-Restore-SemaphoreCanary-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const std::wstring sddl = L"D:P(A;;0x00100002;;;LS)(A;;0x00100002;;;WD)(A;;0x001F0003;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(semaphore canary)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    SetLastError(ERROR_SUCCESS);
    cleanup.handle = CreateSemaphoreW(&attributes, 1, 1, cleanup.name.c_str());
    const DWORD create_error = GetLastError();
    LocalFree(descriptor);
    if (!cleanup.handle)
        throw std::runtime_error("CreateSemaphoreW(semaphore canary) failed;win32=" + std::to_string(create_error));
    if (create_error == ERROR_ALREADY_EXISTS)
        throw std::runtime_error("semaphore canary unexpectedly reused an existing named object");
    VerifySemaphoreCanaryDacl(cleanup.handle);
    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(semaphore canary positive control) failed;win32=" +
            std::to_string(GetLastError()));
    HANDLE synchronize = OpenSemaphoreW(SYNCHRONIZE, FALSE, cleanup.name.c_str());
    const DWORD sync_error = synchronize ? ERROR_SUCCESS : GetLastError();
    HANDLE modify = OpenSemaphoreW(SEMAPHORE_MODIFY_STATE, FALSE, cleanup.name.c_str());
    const DWORD modify_error = modify ? ERROR_SUCCESS : GetLastError();
    const DWORD wait_result = synchronize ? WaitForSingleObject(synchronize, 0) : WAIT_FAILED;
    BOOL release_ok = FALSE;
    LONG previous_count = -1;
    if (wait_result == WAIT_OBJECT_0 && modify)
        release_ok = ReleaseSemaphore(modify, 1, &previous_count);
    if (synchronize) CloseHandle(synchronize);
    if (modify) CloseHandle(modify);
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(semaphore canary positive control) failed;win32=" +
            std::to_string(revert_error));
    if (sync_error != ERROR_SUCCESS || modify_error != ERROR_SUCCESS ||
        wait_result != WAIT_OBJECT_0 || !release_ok || previous_count != 0)
        throw std::runtime_error("LocalService semaphore canary positive control failed;sync-win32=" +
            std::to_string(sync_error) + ";modify-win32=" + std::to_string(modify_error) +
            ";wait=" + std::to_string(wait_result) + ";previous-count=" + std::to_string(previous_count));
    AppendReport(L"system-broker-localservice-semaphore-canary=synchronize=verified;modify=verified;wait-release=verified;previous-count=0;win32=0");
}
struct WaitableTimerCanaryCleanup {
    std::wstring name;
    HANDLE handle = nullptr;
    ~WaitableTimerCanaryCleanup() { if (handle) CloseHandle(handle); }
};
void VerifyWaitableTimerCanaryDacl(HANDLE timer_handle) {
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD status = GetSecurityInfo(timer_handle, SE_KERNEL_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &descriptor);
    if (status != ERROR_SUCCESS || !descriptor)
        throw std::runtime_error("GetSecurityInfo(waitable timer canary) failed;win32=" + std::to_string(status));
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    const BOOL control_ok = GetSecurityDescriptorControl(descriptor, &control, &revision);
    if (!control_ok || revision != SECURITY_DESCRIPTOR_REVISION ||
        (control & (SE_DACL_PRESENT | SE_DACL_PROTECTED)) != (SE_DACL_PRESENT | SE_DACL_PROTECTED) ||
        !dacl || !IsValidAcl(dacl) || dacl->AceCount != 3) {
        LocalFree(descriptor);
        throw std::runtime_error("waitable timer canary DACL is absent, unprotected, or not exactly three ACEs");
    }
    bool local_service = false, world = false, system = false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(dacl, i, &raw) || !raw) {
            LocalFree(descriptor);
            throw std::runtime_error("waitable timer canary DACL ACE could not be read");
        }
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0 ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + sizeof(DWORD)) {
            LocalFree(descriptor);
            throw std::runtime_error("waitable timer canary DACL contains unsupported or inherited ACE");
        }
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
        PSID sid = const_cast<DWORD*>(&ace->SidStart);
        if (!IsValidSid(sid) ||
            GetLengthSid(sid) > header->AceSize - offsetof(ACCESS_ALLOWED_ACE, SidStart)) {
            LocalFree(descriptor);
            throw std::runtime_error("waitable timer canary DACL contains invalid trustee SID");
        }
        const std::wstring trustee = SidText(sid);
        if (trustee == L"S-1-5-19" && ace->Mask == 0x00100002 && !local_service)
            local_service = true;
        else if (trustee == L"S-1-1-0" && ace->Mask == 0x00100002 && !world)
            world = true;
        else if (trustee == L"S-1-5-18" && ace->Mask == 0x001F0003 && !system)
            system = true;
        else {
            LocalFree(descriptor);
            throw std::runtime_error("waitable timer canary DACL trustee or access mask mismatch");
        }
    }
    LocalFree(descriptor);
    if (!local_service || !world || !system)
        throw std::runtime_error("waitable timer canary DACL is missing an expected trustee");
}
void CreateAndVerifyWaitableTimerCanary(HANDLE local_service_token, WaitableTimerCanaryCleanup& cleanup) {
    cleanup.name = L"Global\\midSunday-Restore-WaitableTimerCanary-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const std::wstring sddl = L"D:P(A;;0x00100002;;;LS)(A;;0x00100002;;;WD)(A;;0x001F0003;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(waitable timer canary)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    SetLastError(ERROR_SUCCESS);
    cleanup.handle = CreateWaitableTimerW(&attributes, FALSE, cleanup.name.c_str());
    const DWORD create_error = GetLastError();
    LocalFree(descriptor);
    if (!cleanup.handle)
        throw std::runtime_error("CreateWaitableTimerW(waitable timer canary) failed;win32=" + std::to_string(create_error));
    if (create_error == ERROR_ALREADY_EXISTS)
        throw std::runtime_error("waitable timer canary unexpectedly reused an existing named object");
    VerifyWaitableTimerCanaryDacl(cleanup.handle);
    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(waitable timer canary positive control) failed;win32=" +
            std::to_string(GetLastError()));
    HANDLE synchronize = OpenWaitableTimerW(SYNCHRONIZE, FALSE, cleanup.name.c_str());
    const DWORD sync_error = synchronize ? ERROR_SUCCESS : GetLastError();
    HANDLE modify = OpenWaitableTimerW(TIMER_MODIFY_STATE, FALSE, cleanup.name.c_str());
    const DWORD modify_error = modify ? ERROR_SUCCESS : GetLastError();
    LARGE_INTEGER due_time{};
    due_time.QuadPart = -100000; // 10 ms relative due time.
    const BOOL set_ok = modify ? SetWaitableTimer(modify, &due_time, 0, nullptr, nullptr, FALSE) : FALSE;
    const DWORD set_error = set_ok ? ERROR_SUCCESS : GetLastError();
    const DWORD wait_result = synchronize && set_ok
        ? WaitForSingleObject(synchronize, 2000) : WAIT_FAILED;
    if (synchronize) CloseHandle(synchronize);
    if (modify) CloseHandle(modify);
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(waitable timer canary positive control) failed;win32=" +
            std::to_string(revert_error));
    if (sync_error != ERROR_SUCCESS || modify_error != ERROR_SUCCESS ||
        !set_ok || wait_result != WAIT_OBJECT_0)
        throw std::runtime_error("LocalService waitable timer canary positive control failed;sync-win32=" +
            std::to_string(sync_error) + ";modify-win32=" + std::to_string(modify_error) +
            ";set-win32=" + std::to_string(set_error) + ";wait=" + std::to_string(wait_result));
    AppendReport(L"system-broker-localservice-waitable-timer-canary=synchronize=verified;modify=verified;set-wait=verified;win32=0");
}

struct JobObjectCanaryCleanup {
    std::wstring name;
    HANDLE handle = nullptr;
    ~JobObjectCanaryCleanup() { if (handle) CloseHandle(handle); }
};
void VerifyJobObjectCanaryDacl(HANDLE job_handle) {
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD status = GetSecurityInfo(job_handle, SE_KERNEL_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &descriptor);
    if (status != ERROR_SUCCESS || !descriptor)
        throw std::runtime_error("GetSecurityInfo(job object canary) failed;win32=" + std::to_string(status));
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    const BOOL control_ok = GetSecurityDescriptorControl(descriptor, &control, &revision);
    if (!control_ok || revision != SECURITY_DESCRIPTOR_REVISION ||
        (control & (SE_DACL_PRESENT | SE_DACL_PROTECTED)) != (SE_DACL_PRESENT | SE_DACL_PROTECTED) ||
        !dacl || !IsValidAcl(dacl) || dacl->AceCount != 3) {
        LocalFree(descriptor);
        throw std::runtime_error("job object canary DACL is absent, unprotected, or not exactly three ACEs");
    }
    bool local_service = false, world = false, system = false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(dacl, i, &raw) || !raw) {
            LocalFree(descriptor);
            throw std::runtime_error("job object canary DACL ACE could not be read");
        }
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0 ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + sizeof(DWORD)) {
            LocalFree(descriptor);
            throw std::runtime_error("job object canary DACL contains unsupported or inherited ACE");
        }
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
        PSID sid = const_cast<DWORD*>(&ace->SidStart);
        if (!IsValidSid(sid) || GetLengthSid(sid) >
            header->AceSize - offsetof(ACCESS_ALLOWED_ACE, SidStart)) {
            LocalFree(descriptor);
            throw std::runtime_error("job object canary DACL contains invalid trustee SID");
        }
        const std::wstring trustee = SidText(sid);
        if (trustee == L"S-1-5-19" && ace->Mask == 0x00000006 && !local_service) local_service = true;
        else if (trustee == L"S-1-1-0" && ace->Mask == 0x00000006 && !world) world = true;
        else if (trustee == L"S-1-5-18" && ace->Mask == 0x001F001F && !system) system = true;
        else {
            LocalFree(descriptor);
            throw std::runtime_error("job object canary DACL trustee or access mask mismatch");
        }
    }
    LocalFree(descriptor);
    if (!local_service || !world || !system)
        throw std::runtime_error("job object canary DACL is missing an expected trustee");
}
void CreateAndVerifyJobObjectCanary(HANDLE local_service_token, JobObjectCanaryCleanup& cleanup) {
    cleanup.name = L"Global\\midSunday-Restore-JobObjectCanary-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const std::wstring sddl = L"D:P(A;;0x00000006;;;LS)(A;;0x00000006;;;WD)(A;;0x001F001F;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(job object canary)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    SetLastError(ERROR_SUCCESS);
    cleanup.handle = CreateJobObjectW(&attributes, cleanup.name.c_str());
    const DWORD create_error = GetLastError();
    LocalFree(descriptor);
    if (!cleanup.handle)
        throw std::runtime_error("CreateJobObjectW(job object canary) failed;win32=" + std::to_string(create_error));
    if (create_error == ERROR_ALREADY_EXISTS)
        throw std::runtime_error("job object canary unexpectedly reused an existing named object");
    VerifyJobObjectCanaryDacl(cleanup.handle);
    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(job object canary positive control) failed;win32=" +
            std::to_string(GetLastError()));
    HANDLE query = OpenJobObjectW(JOB_OBJECT_QUERY, FALSE, cleanup.name.c_str());
    const DWORD query_error = query ? ERROR_SUCCESS : GetLastError();
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION accounting{};
    SetLastError(ERROR_SUCCESS);
    const BOOL query_ok = query && QueryInformationJobObject(query, JobObjectBasicAccountingInformation,
        &accounting, sizeof(accounting), nullptr);
    const DWORD query_call_error = query_ok ? ERROR_SUCCESS : GetLastError();
    HANDLE set = OpenJobObjectW(JOB_OBJECT_SET_ATTRIBUTES, FALSE, cleanup.name.c_str());
    const DWORD set_error = set ? ERROR_SUCCESS : GetLastError();
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    SetLastError(ERROR_SUCCESS);
    const BOOL set_ok = set && SetInformationJobObject(set, JobObjectExtendedLimitInformation,
        &limits, sizeof(limits));
    const DWORD set_call_error = set_ok ? ERROR_SUCCESS : GetLastError();
    if (query) CloseHandle(query);
    if (set) CloseHandle(set);
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(job object canary positive control) failed;win32=" +
            std::to_string(revert_error));
    if (query_error || !query_ok || set_error || !set_ok)
        throw std::runtime_error("LocalService job object canary positive control failed;query-open=" +
            std::to_string(query_error) + ";query-call=" + std::to_string(query_call_error) +
            ";set-open=" + std::to_string(set_error) + ";set-call=" + std::to_string(set_call_error));
    AppendReport(L"system-broker-localservice-job-object-canary=query=verified;set-attributes=verified;win32=0");
}

struct SectionCanaryCleanup {
    std::wstring name;
    HANDLE handle = nullptr;
    ~SectionCanaryCleanup() { if (handle) CloseHandle(handle); }
};
void VerifySectionCanaryDacl(HANDLE section_handle) {
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD status = GetSecurityInfo(section_handle, SE_KERNEL_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &descriptor);
    if (status != ERROR_SUCCESS || !descriptor)
        throw std::runtime_error("GetSecurityInfo(section canary) failed;win32=" + std::to_string(status));
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    const BOOL control_ok = GetSecurityDescriptorControl(descriptor, &control, &revision);
    if (!control_ok || revision != SECURITY_DESCRIPTOR_REVISION ||
        (control & (SE_DACL_PRESENT | SE_DACL_PROTECTED)) != (SE_DACL_PRESENT | SE_DACL_PROTECTED) ||
        !dacl || !IsValidAcl(dacl) || dacl->AceCount != 3) {
        LocalFree(descriptor);
        throw std::runtime_error("section canary DACL is absent, unprotected, or not exactly three ACEs");
    }
    bool local_service = false, world = false, system = false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(dacl, i, &raw) || !raw) {
            LocalFree(descriptor);
            throw std::runtime_error("section canary DACL ACE could not be read");
        }
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0 ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + sizeof(DWORD)) {
            LocalFree(descriptor);
            throw std::runtime_error("section canary DACL contains unsupported or inherited ACE");
        }
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
        PSID sid = const_cast<DWORD*>(&ace->SidStart);
        if (!IsValidSid(sid) ||
            GetLengthSid(sid) > header->AceSize - offsetof(ACCESS_ALLOWED_ACE, SidStart)) {
            LocalFree(descriptor);
            throw std::runtime_error("section canary DACL contains invalid trustee SID");
        }
        const std::wstring trustee = SidText(sid);
        if (trustee == L"S-1-5-19" && ace->Mask == 0x00000007 && !local_service)
            local_service = true;
        else if (trustee == L"S-1-1-0" && ace->Mask == 0x00000007 && !world)
            world = true;
        else if (trustee == L"S-1-5-18" && ace->Mask == 0x000F001F && !system)
            system = true;
        else {
            LocalFree(descriptor);
            throw std::runtime_error("section canary DACL trustee or access mask mismatch");
        }
    }
    LocalFree(descriptor);
    if (!local_service || !world || !system)
        throw std::runtime_error("section canary DACL is missing an expected trustee");
}
void CreateAndVerifySectionCanary(HANDLE local_service_token, SectionCanaryCleanup& cleanup) {
    cleanup.name = L"Global\\midSunday-Restore-SectionCanary-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const std::wstring sddl = L"D:P(A;;0x00000007;;;LS)(A;;0x00000007;;;WD)(A;;0x000F001F;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(section canary)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    SetLastError(ERROR_SUCCESS);
    cleanup.handle = CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes,
        PAGE_READWRITE, 0, 4096, cleanup.name.c_str());
    const DWORD create_error = GetLastError();
    LocalFree(descriptor);
    if (!cleanup.handle)
        throw std::runtime_error("CreateFileMappingW(section canary) failed;win32=" + std::to_string(create_error));
    if (create_error == ERROR_ALREADY_EXISTS)
        throw std::runtime_error("section canary unexpectedly reused an existing named object");
    VerifySectionCanaryDacl(cleanup.handle);
    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(section canary positive control) failed;win32=" +
            std::to_string(GetLastError()));
    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, cleanup.name.c_str());
    const DWORD open_error = mapping ? ERROR_SUCCESS : GetLastError();
    BYTE* view = mapping ? static_cast<BYTE*>(MapViewOfFile(mapping,
        FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 1)) : nullptr;
    const DWORD map_error = view ? ERROR_SUCCESS : GetLastError();
    bool value_verified = false;
    if (view) {
        view[0] = 0x5A;
        value_verified = view[0] == 0x5A;
        UnmapViewOfFile(view);
    }
    if (mapping) CloseHandle(mapping);
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(section canary positive control) failed;win32=" +
            std::to_string(revert_error));
    if (open_error != ERROR_SUCCESS || map_error != ERROR_SUCCESS || !value_verified)
        throw std::runtime_error("LocalService section canary positive control failed;open-win32=" +
            std::to_string(open_error) + ";map-win32=" + std::to_string(map_error));
    AppendReport(L"system-broker-localservice-section-canary=opened;map-read-write=verified;value-verified=1;win32=0");
}
void VerifyRestrictedSidDualAccessCanary(HANDLE local_service_token) {
    if (g_service_sid.empty())
        throw std::runtime_error("restricted-SID dual-access canary has no service SID");

    struct EventEntry {
        std::wstring name;
        HANDLE handle = nullptr;
    };
    EventEntry local_service_only, service_sid_only, world_only;
    const std::wstring suffix = L"-" + std::to_wstring(GetCurrentProcessId()) +
        L"-" + std::to_wstring(GetTickCount64());
    local_service_only.name = L"Global\\midSunday-Restore-DualAccess-LS" + suffix;
    service_sid_only.name = L"Global\\midSunday-Restore-DualAccess-Service" + suffix;
    world_only.name = L"Global\\midSunday-Restore-DualAccess-World" + suffix;

    auto create_event = [](EventEntry& entry, const std::wstring& trustee_sddl) {
        const std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;0x0002;;;" +
            trustee_sddl + L")";
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
            "ConvertStringSecurityDescriptorToSecurityDescriptorW(dual-access canary)");
        SECURITY_ATTRIBUTES attributes{};
        attributes.nLength = sizeof(attributes);
        attributes.lpSecurityDescriptor = descriptor;
        SetLastError(ERROR_SUCCESS);
        entry.handle = CreateEventW(&attributes, FALSE, FALSE, entry.name.c_str());
        const DWORD error = entry.handle ? ERROR_SUCCESS : GetLastError();
        const DWORD create_state = GetLastError();
        LocalFree(descriptor);
        if (!entry.handle || create_state == ERROR_ALREADY_EXISTS)
            throw std::runtime_error("CreateEventW(dual-access canary) failed or reused;win32=" +
                std::to_string(error ? error : create_state));
    };

    create_event(local_service_only, L"LS");
    create_event(service_sid_only, g_service_sid);
    create_event(world_only, L"WD");

    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(dual-access canary) failed;win32=" +
            std::to_string(GetLastError()));
    HANDLE local_service_open = OpenEventW(EVENT_MODIFY_STATE, FALSE,
        local_service_only.name.c_str());
    const DWORD local_service_error = local_service_open ? ERROR_SUCCESS : GetLastError();
    HANDLE service_sid_open = OpenEventW(EVENT_MODIFY_STATE, FALSE,
        service_sid_only.name.c_str());
    const DWORD service_sid_error = service_sid_open ? ERROR_SUCCESS : GetLastError();
    HANDLE world_open = OpenEventW(EVENT_MODIFY_STATE, FALSE, world_only.name.c_str());
    const DWORD world_error = world_open ? ERROR_SUCCESS : GetLastError();

    // Compare both user-mode access-check APIs with the kernel's decision
    // against the exact security descriptor on each disposable event object.
    // This avoids comparing synthetic descriptors with a separate kernel
    // canary and keeps the same effective restricted thread token throughout.
    AUTHZ_RESOURCE_MANAGER_HANDLE comparison_rm = nullptr;
    AUTHZ_CLIENT_CONTEXT_HANDLE comparison_context = nullptr;
    HANDLE comparison_token = nullptr;
    DWORD comparison_rm_error = ERROR_SUCCESS;
    DWORD comparison_token_error = ERROR_SUCCESS;
    DWORD comparison_context_error = ERROR_SUCCESS;
    const BOOL comparison_rm_ok = AuthzInitializeResourceManager(
        AUTHZ_RM_FLAG_NO_AUDIT, nullptr, nullptr, nullptr,
        L"midSunday restricted-token kernel comparison", &comparison_rm);
    if (!comparison_rm_ok) comparison_rm_error = GetLastError();
    const BOOL comparison_token_ok = OpenThreadToken(
        GetCurrentThread(), TOKEN_QUERY, TRUE, &comparison_token);
    if (!comparison_token_ok) comparison_token_error = GetLastError();
    if (comparison_rm_ok && comparison_token_ok) {
        LUID identifier{};
        if (!AuthzInitializeContextFromToken(0, comparison_token, comparison_rm,
            nullptr, identifier, nullptr, &comparison_context))
            comparison_context_error = GetLastError();
    } else {
        comparison_context_error = comparison_rm_ok ? comparison_token_error : comparison_rm_error;
    }

    auto compare_kernel_object = [&](const wchar_t* label, HANDLE object,
                                     DWORD kernel_open_error) {
        PACL object_dacl = nullptr;
        PSECURITY_DESCRIPTOR object_descriptor = nullptr;
        const DWORD descriptor_status = GetSecurityInfo(
            object, SE_KERNEL_OBJECT,
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                DACL_SECURITY_INFORMATION,
            nullptr, nullptr, &object_dacl, nullptr, &object_descriptor);
        BOOL accesscheck_ok = FALSE;
        BOOL accesscheck_allowed = FALSE;
        DWORD accesscheck_error = ERROR_SUCCESS;
        ACCESS_MASK accesscheck_granted = 0;
        if (descriptor_status == ERROR_SUCCESS && object_descriptor && comparison_token) {
            GENERIC_MAPPING event_mapping{
                READ_CONTROL | SYNCHRONIZE,
                EVENT_MODIFY_STATE | SYNCHRONIZE,
                SYNCHRONIZE,
                EVENT_ALL_ACCESS
            };
            DWORD privilege_bytes = 4096;
            std::vector<BYTE> privilege_buffer(privilege_bytes);
            accesscheck_ok = AccessCheck(object_descriptor, comparison_token,
                EVENT_MODIFY_STATE, &event_mapping,
                reinterpret_cast<PPRIVILEGE_SET>(privilege_buffer.data()),
                &privilege_bytes, &accesscheck_granted, &accesscheck_allowed);
            if (!accesscheck_ok) accesscheck_error = GetLastError();
        } else {
            accesscheck_error = descriptor_status != ERROR_SUCCESS
                ? descriptor_status : comparison_token_error;
        }

        BOOL authz_ok = FALSE;
        DWORD authz_allowed_error = ERROR_SUCCESS;
        DWORD authz_api_error = ERROR_SUCCESS;
        ACCESS_MASK authz_granted = 0;
        if (descriptor_status == ERROR_SUCCESS && object_descriptor && comparison_context) {
            AUTHZ_ACCESS_REQUEST request{};
            request.DesiredAccess = EVENT_MODIFY_STATE;
            AUTHZ_ACCESS_REPLY reply{};
            reply.ResultListLength = 1;
            reply.GrantedAccessMask = &authz_granted;
            reply.Error = &authz_allowed_error;
            authz_ok = AuthzAccessCheck(0, comparison_context, &request, nullptr,
                object_descriptor, nullptr, 0, &reply, nullptr);
            if (!authz_ok) authz_api_error = GetLastError();
        } else {
            authz_api_error = descriptor_status != ERROR_SUCCESS
                ? descriptor_status : comparison_context_error;
        }

        std::wstringstream comparison_line;
        comparison_line << L"system-broker-restricted-token-kernel-comparison="
            << label
            << L";kernel-open-win32=" << kernel_open_error
            << L";descriptor-win32=" << descriptor_status
            << L";accesscheck-ok=" << (accesscheck_ok ? 1 : 0)
            << L";accesscheck-allowed=" << (accesscheck_allowed ? 1 : 0)
            << L";accesscheck-granted=0x" << std::hex << accesscheck_granted << std::dec
            << L";accesscheck-win32=" << accesscheck_error
            << L";authz-ok=" << (authz_ok ? 1 : 0)
            << L";authz-allowed=" << (authz_ok && authz_allowed_error == ERROR_SUCCESS ? 1 : 0)
            << L";authz-granted=0x" << std::hex << authz_granted << std::dec
            << L";authz-result-error=" << authz_allowed_error
            << L";authz-win32=" << authz_api_error;
        AppendReport(comparison_line.str());
        if (object_descriptor) LocalFree(object_descriptor);
    };

    compare_kernel_object(L"ordinary-user-only", local_service_only.handle, local_service_error);
    compare_kernel_object(L"service-restricting-sid-only", service_sid_only.handle, service_sid_error);
    compare_kernel_object(L"everyone-restricting-sid-only", world_only.handle, world_error);
    if (comparison_context) AuthzFreeContext(comparison_context);
    if (comparison_token) CloseHandle(comparison_token);
    if (comparison_rm) AuthzFreeResourceManager(comparison_rm);

    if (local_service_open) CloseHandle(local_service_open);
    if (service_sid_open) CloseHandle(service_sid_open);
    if (world_open) CloseHandle(world_open);
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(dual-access canary) failed;win32=" +
            std::to_string(revert_error));

    if (local_service_only.handle) CloseHandle(local_service_only.handle);
    if (service_sid_only.handle) CloseHandle(service_sid_only.handle);
    if (world_only.handle) CloseHandle(world_only.handle);

    const bool expected = local_service_error == ERROR_ACCESS_DENIED &&
        service_sid_error == ERROR_SUCCESS && world_error == ERROR_SUCCESS;
    AppendReport(L"system-broker-restricted-token-dual-access-canary=localservice-only-" +
        std::wstring(local_service_error == ERROR_ACCESS_DENIED ? L"denied" : L"not-denied") +
        L";service-sid-" + std::wstring(service_sid_error == ERROR_SUCCESS ? L"allowed" : L"denied") +
        L";world-" + std::wstring(world_error == ERROR_SUCCESS ? L"allowed" : L"denied") +
        L";errors=" + std::to_wstring(local_service_error) + L"," +
        std::to_wstring(service_sid_error) + L"," + std::to_wstring(world_error));
    if (!expected)
        throw std::runtime_error("restricted-token dual-access canary did not match the expected restricted SID access-check pattern");
}


void VerifyProfileDaclShapeCanary(HANDLE local_service_token) {
    if (g_service_sid.empty() || g_package_sid.empty())
        throw std::runtime_error("profile-DACL shape canary is missing a required SID");

    struct EventEntry {
        std::wstring name;
        HANDLE handle = nullptr;
    };
    EventEntry profile_shape, service_sid_augmented;
    const std::wstring suffix = L"-" + std::to_wstring(GetCurrentProcessId()) +
        L"-" + std::to_wstring(GetTickCount64());
    profile_shape.name = L"Global\\midSunday-Restore-ProfileDaclShape" + suffix;
    service_sid_augmented.name = L"Global\\midSunday-Restore-ProfileDaclFixedShape" + suffix;

    auto create_event = [](EventEntry& entry, bool include_service_sid) {
        // Match the important trustee set in the real AppContainer profile
        // folder/registry DACLs: SYSTEM, Administrators, LocalService and the
        // AppContainer package SID. None is in this restricted token's
        // restricting-SID list. The comparison object adds only the Restore
        // service SID, without changing the real profile or its ACL.
        std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;LS)(A;;GRGX;;;" +
            g_package_sid + L")";
        if (include_service_sid)
            sddl += L"(A;;GA;;;" + g_service_sid + L")";
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
            "ConvertStringSecurityDescriptorToSecurityDescriptorW(profile-DACL shape canary)");
        SECURITY_ATTRIBUTES attributes{};
        attributes.nLength = sizeof(attributes);
        attributes.lpSecurityDescriptor = descriptor;
        SetLastError(ERROR_SUCCESS);
        entry.handle = CreateEventW(&attributes, FALSE, FALSE, entry.name.c_str());
        const DWORD error = entry.handle ? ERROR_SUCCESS : GetLastError();
        const DWORD create_state = GetLastError();
        LocalFree(descriptor);
        if (!entry.handle || create_state == ERROR_ALREADY_EXISTS)
            throw std::runtime_error("CreateEventW(profile-DACL shape canary) failed or reused;win32=" +
                std::to_string(error ? error : create_state));
    };

    create_event(profile_shape, false);
    create_event(service_sid_augmented, true);
    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(profile-DACL shape canary) failed;win32=" +
            std::to_string(GetLastError()));

    HANDLE profile_open = OpenEventW(EVENT_MODIFY_STATE, FALSE, profile_shape.name.c_str());
    const DWORD profile_error = profile_open ? ERROR_SUCCESS : GetLastError();
    HANDLE augmented_open = OpenEventW(EVENT_MODIFY_STATE, FALSE, service_sid_augmented.name.c_str());
    const DWORD augmented_error = augmented_open ? ERROR_SUCCESS : GetLastError();
    if (profile_open) CloseHandle(profile_open);
    if (augmented_open) CloseHandle(augmented_open);

    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(profile-DACL shape canary) failed;win32=" +
            std::to_string(revert_error));

    if (profile_shape.handle) CloseHandle(profile_shape.handle);
    if (service_sid_augmented.handle) CloseHandle(service_sid_augmented.handle);

    AppendReport(L"system-broker-profile-dacl-shape-canary=profile-trustees-" +
        std::wstring(profile_error == ERROR_ACCESS_DENIED ? L"denied" : L"not-denied") +
        L";service-sid-augmented-" +
        std::wstring(augmented_error == ERROR_SUCCESS ? L"allowed" : L"denied") +
        L";errors=" + std::to_wstring(profile_error) + L"," +
        std::to_wstring(augmented_error));
    if (profile_error != ERROR_ACCESS_DENIED || augmented_error != ERROR_SUCCESS)
        throw std::runtime_error("profile-DACL shape canary did not match the expected restricted-token access-check pattern");
}


void VerifyProfileObjectDaclCanary(HANDLE local_service_token) {
    // Initialize Authz while the broker is still running under its SYSTEM
    // process identity. The restricted LocalService impersonation token is
    // installed later for the actual access-check experiments.
    AUTHZ_RESOURCE_MANAGER_HANDLE authz_resource_manager = nullptr;
    BOOL authz_rm_initialized = AuthzInitializeResourceManager(
        AUTHZ_RM_FLAG_NO_AUDIT, nullptr, nullptr, nullptr,
        L"midSunday profile-object DACL diagnostic", &authz_resource_manager);
    DWORD authz_init_error = authz_rm_initialized ? ERROR_SUCCESS : GetLastError();
    if (g_service_sid.empty() || g_package_sid.empty())
        throw std::runtime_error("profile-object DACL canary is missing a required SID");

    const std::wstring suffix = L"_" + std::to_wstring(GetCurrentProcessId()) +
        L"_" + std::to_wstring(GetTickCount64());
    wchar_t temp_path[MAX_PATH]{};
    const DWORD temp_length = GetTempPathW(MAX_PATH, temp_path);
    if (temp_length == 0 || temp_length >= MAX_PATH)
        throw std::runtime_error("GetTempPathW(profile-object DACL canary) failed;win32=" +
            std::to_string(GetLastError()));

    struct Cleanup {
        std::wstring parent_directory, directory_a, directory_b, registry_a, registry_b;
        ~Cleanup() {
            if (!registry_a.empty()) (void)RegDeleteKeyW(HKEY_LOCAL_MACHINE, registry_a.c_str());
            if (!registry_b.empty()) (void)RegDeleteKeyW(HKEY_LOCAL_MACHINE, registry_b.c_str());
            if (!directory_a.empty()) (void)RemoveDirectoryW(directory_a.c_str());
            if (!directory_b.empty()) (void)RemoveDirectoryW(directory_b.c_str());
            if (!parent_directory.empty()) (void)RemoveDirectoryW(parent_directory.c_str());
        }
    } cleanup;
    cleanup.parent_directory = std::wstring(temp_path) + L"midSunday_ProfileDacl_Parent" + suffix;
    cleanup.directory_a = cleanup.parent_directory + L"\\A";
    cleanup.directory_b = cleanup.parent_directory + L"\\B";
    cleanup.registry_a = L"SOFTWARE\\midSunday_ProfileDacl_A" + suffix;
    cleanup.registry_b = L"SOFTWARE\\midSunday_ProfileDacl_B" + suffix;

    auto make_descriptor = [](DWORD service_access, bool grant_local_service) {
        LocalDescriptor descriptor;
        std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)";
        if (grant_local_service)
            sddl += L"(A;;GA;;;LS)";
        sddl += L"(A;;GA;;;" + g_package_sid + L")";
        if (service_access != 0) {
            std::wstringstream ace;
            ace << L"(A;;0x" << std::hex << service_access << L";;;" << g_service_sid << L")";
            sddl += ace.str();
        }
        Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &descriptor.value, nullptr),
            "ConvertStringSecurityDescriptorToSecurityDescriptorW(profile-object DACL canary)");
        return descriptor;
    };

    auto create_directory = [&](const std::wstring& path, DWORD service_access,
                                 bool grant_local_service) {
        auto descriptor = make_descriptor(service_access, grant_local_service);
        SECURITY_ATTRIBUTES attributes{};
        attributes.nLength = sizeof(attributes);
        attributes.lpSecurityDescriptor = descriptor.value;
        Check(CreateDirectoryW(path.c_str(), &attributes),
            "CreateDirectoryW(profile-object DACL canary)");
    };
    auto create_registry_key = [&](const std::wstring& path, DWORD service_access) {
        auto descriptor = make_descriptor(service_access, true);
        SECURITY_ATTRIBUTES attributes{};
        attributes.nLength = sizeof(attributes);
        attributes.lpSecurityDescriptor = descriptor.value;
        HKEY key = nullptr;
        DWORD disposition = 0;
        const LSTATUS status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, nullptr,
            REG_OPTION_VOLATILE, KEY_ALL_ACCESS, &attributes, &key, &disposition);
        if (status != ERROR_SUCCESS)
            throw std::runtime_error("RegCreateKeyExW(profile-object DACL canary) failed;win32=" +
                std::to_string(status));
        RegCloseKey(key);
        if (disposition != REG_CREATED_NEW_KEY)
            throw std::runtime_error("RegCreateKeyExW(profile-object DACL canary) reused an existing key");
    };

    // Compare the profile-like trustee set with a narrowly scoped service-SID
    // ACE. The service SID is present in both TokenGroups and TokenRestrictedSids,
    // so this single explicit trustee can satisfy both restricted-token checks.
    // Do not grant GENERIC_ALL: the directory ACE grants only child-file and
    // child-directory creation; the registry ACE grants only value and subkey
    // creation. This remains a disposable-object experiment, not a profile ACL edit.
    const DWORD directory_service_rights = FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY;
    const DWORD parent_directory_service_rights =
        FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_TRAVERSE;
    const DWORD registry_service_rights = KEY_SET_VALUE | KEY_CREATE_SUB_KEY;

    // Put the test children under a parent whose restricted-token ACE permits
    // traversal and creation but deliberately excludes FILE_DELETE_CHILD. This
    // prevents the ambient %TEMP% parent DACL from satisfying a child deletion
    // through the alternate parent-directory delete check.
    // The parent must not grant LocalService broad DELETE/FILE_DELETE_CHILD
    // rights: that would let child deletion succeed through the parent even
    // when the child's own DACL correctly denies DELETE. Keep the parent
    // limited to SYSTEM/Administrators/package access plus the narrow service
    // SID traversal and child-creation rights.
    create_directory(cleanup.parent_directory, parent_directory_service_rights, false);
    create_directory(cleanup.directory_a, 0, true);
    create_directory(cleanup.directory_b, directory_service_rights, true);
    create_registry_key(cleanup.registry_a, 0);
    create_registry_key(cleanup.registry_b, registry_service_rights);

    // Read back the controlled parent descriptor as well as the child descriptor.
    // Its service-SID ACE must not include FILE_DELETE_CHILD (0x40).
    LocalDescriptor parent_directory_descriptor;
    const DWORD parent_directory_security_status = GetNamedSecurityInfoW(
        cleanup.parent_directory.c_str(), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
        nullptr, nullptr, nullptr, nullptr, &parent_directory_descriptor.value);
    std::wstring parent_directory_sddl;
    if (parent_directory_security_status == ERROR_SUCCESS && parent_directory_descriptor.value) {
        LPWSTR descriptor_text = nullptr;
        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                parent_directory_descriptor.value, SDDL_REVISION_1,
                OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                &descriptor_text, nullptr)) {
            parent_directory_sddl = descriptor_text;
            LocalFree(descriptor_text);
        }
    }
    std::wstring parent_directory_service_ace_mask = L"<missing>";
    if (parent_directory_security_status == ERROR_SUCCESS && parent_directory_descriptor.value) {
        BOOL dacl_present = FALSE;
        BOOL dacl_defaulted = FALSE;
        PACL parent_dacl = nullptr;
        if (GetSecurityDescriptorDacl(parent_directory_descriptor.value, &dacl_present,
                &parent_dacl, &dacl_defaulted) && dacl_present && parent_dacl) {
            PSID service_sid_binary = nullptr;
            if (ConvertStringSidToSidW(g_service_sid.c_str(), &service_sid_binary)) {
                ACL_SIZE_INFORMATION acl_info{};
                if (GetAclInformation(parent_dacl, &acl_info, sizeof(acl_info), AclSizeInformation)) {
                    for (DWORD ace_index = 0; ace_index < acl_info.AceCount; ++ace_index) {
                        LPVOID ace_pointer = nullptr;
                        if (!GetAce(parent_dacl, ace_index, &ace_pointer) || !ace_pointer) continue;
                        auto* header = static_cast<ACE_HEADER*>(ace_pointer);
                        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE) continue;
                        auto* allowed = static_cast<ACCESS_ALLOWED_ACE*>(ace_pointer);
                        if (!EqualSid(&allowed->SidStart, service_sid_binary)) continue;
                        std::wstringstream mask_text;
                        mask_text << L"0x" << std::hex << allowed->Mask;
                        parent_directory_service_ace_mask = mask_text.str();
                        break;
                    }
                }
                LocalFree(service_sid_binary);
            }
        }
    }
    AppendReport(L"system-broker-profile-object-parent-dacl-readback=status=" +
        std::to_wstring(parent_directory_security_status) + L";expected-service-mask=" +
        std::to_wstring(parent_directory_service_rights) + L";service-ace-mask=" +
        parent_directory_service_ace_mask + L";sddl=" +
        (parent_directory_sddl.empty() ? L"<unavailable>" : parent_directory_sddl));

    // Read back the exact disposable directory descriptor before impersonation.
    // The DELETE probe unexpectedly succeeded in #324/#325; capture the actual
    // owner and DACL so the next run can distinguish a test setup issue from
    // a restricted-token access-check result. This does not modify any ACL.
    LocalDescriptor directory_b_descriptor;
    const DWORD directory_b_security_status = GetNamedSecurityInfoW(
        cleanup.directory_b.c_str(), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
        nullptr, nullptr, nullptr, nullptr, &directory_b_descriptor.value);
    std::wstring directory_b_sddl;
    std::wstring directory_b_service_ace_mask = L"<missing>";
    DWORD directory_b_expected_service_mask = directory_service_rights;
    if (directory_b_security_status == ERROR_SUCCESS && directory_b_descriptor.value) {
        LPWSTR descriptor_text = nullptr;
        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                directory_b_descriptor.value, SDDL_REVISION_1,
                OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                &descriptor_text, nullptr)) {
            directory_b_sddl = descriptor_text;
            LocalFree(descriptor_text);
        }

        BOOL dacl_present = FALSE;
        BOOL dacl_defaulted = FALSE;
        PACL directory_b_dacl = nullptr;
        if (GetSecurityDescriptorDacl(directory_b_descriptor.value, &dacl_present,
                &directory_b_dacl, &dacl_defaulted) && dacl_present && directory_b_dacl) {
            PSID service_sid_binary = nullptr;
            if (ConvertStringSidToSidW(g_service_sid.c_str(), &service_sid_binary)) {
                ACL_SIZE_INFORMATION acl_info{};
                if (GetAclInformation(directory_b_dacl, &acl_info, sizeof(acl_info),
                        AclSizeInformation)) {
                    for (DWORD ace_index = 0; ace_index < acl_info.AceCount; ++ace_index) {
                        LPVOID ace_pointer = nullptr;
                        if (!GetAce(directory_b_dacl, ace_index, &ace_pointer) || !ace_pointer)
                            continue;
                        auto* header = static_cast<ACE_HEADER*>(ace_pointer);
                        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE)
                            continue;
                        auto* allowed = static_cast<ACCESS_ALLOWED_ACE*>(ace_pointer);
                        if (!EqualSid(&allowed->SidStart, service_sid_binary))
                            continue;
                        std::wstringstream mask_text;
                        mask_text << L"0x" << std::hex << allowed->Mask;
                        directory_b_service_ace_mask = mask_text.str();
                        break;
                    }
                }
                LocalFree(service_sid_binary);
            }
        }
    }
    std::wstringstream expected_service_mask_text;
    expected_service_mask_text << L"0x" << std::hex << directory_b_expected_service_mask;
    AppendReport(L"system-broker-profile-object-directory-dacl-readback=status=" +
        std::to_wstring(directory_b_security_status) + L";expected-service-mask=" +
        expected_service_mask_text.str() + L";service-ace-mask=" +
        directory_b_service_ace_mask + L";sddl=" +
        (directory_b_sddl.empty() ? L"<unavailable>" : directory_b_sddl));

    if (!ImpersonateLoggedOnUser(local_service_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(profile-object DACL canary) failed;win32=" +
            std::to_string(GetLastError()));

    // Independently ask the Windows access-check engine what this exact
    // restricted LocalService token should receive from the captured parent
    // DACL. This is diagnostic only; it does not alter the descriptor or token.
    Handle access_check_token;
    // ImpersonateLoggedOnUser has already installed the LocalService identity
    // on this thread. Open that effective thread token directly rather than
    // duplicating the primary source-token handle (which can itself be denied
    // by the source token object's security descriptor).
    Check(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE,
        &access_check_token.value),
        "OpenThreadToken(profile-object AccessCheck diagnostic)");
    TOKEN_TYPE access_check_token_type = TokenPrimary;
    SECURITY_IMPERSONATION_LEVEL access_check_level = SecurityAnonymous;
    DWORD access_check_returned = 0;
    Check(GetTokenInformation(access_check_token.value, TokenType,
        &access_check_token_type, sizeof(access_check_token_type), &access_check_returned),
        "GetTokenInformation(AccessCheck token type)");
    if (access_check_token_type != TokenImpersonation)
        throw std::runtime_error("AccessCheck diagnostic thread token is not an impersonation token");
    Check(GetTokenInformation(access_check_token.value, TokenImpersonationLevel,
        &access_check_level, sizeof(access_check_level), &access_check_returned),
        "GetTokenInformation(AccessCheck impersonation level)");
    if (access_check_level < SecurityImpersonation)
        throw std::runtime_error("AccessCheck diagnostic thread token is below SecurityImpersonation");
    AppendReport(L"system-broker-profile-object-accesscheck-token=effective-thread-token;type=impersonation;level=SecurityImpersonation-or-higher");
    // Capture the exact token consumed by AccessCheck. The source SCM token is
    // already logged elsewhere, but impersonation can produce a distinct token;
    // its restricting SID list determines the second restricted-token check.
    ReportTokenSnapshot(L"profile-object-accesscheck-effective-thread", access_check_token.value);
    // Verify that Windows itself classifies this exact impersonation token as
    // restricted. A non-empty TokenRestrictedSids list alone is not treated as
    // sufficient evidence for this diagnostic.
    DWORD token_is_restricted = 0;
    Check(GetTokenInformation(access_check_token.value, TokenIsRestricted,
        &token_is_restricted, sizeof(token_is_restricted), &access_check_returned),
        "GetTokenInformation(profile-object TokenIsRestricted)");
    const BOOL api_token_is_restricted = IsTokenRestricted(access_check_token.value);
    std::wstringstream restriction_state;
    restriction_state << L"system-broker-profile-object-token-restriction-state"
        << L"=token-is-restricted=" << (token_is_restricted ? 1 : 0)
        << L";is-token-restricted-api=" << (api_token_is_restricted ? 1 : 0)
        << L";restricted-sid-count="
        << TokenSidList(access_check_token.value, TokenRestrictedSids).size()
        << L";user-sid=" << TokenUserSid(access_check_token.value);
    AppendReport(restriction_state.str());
    // Cross-check normal-versus-restricted SID membership through the Windows
    // CheckTokenMembership API, independently of our TokenGroups parser.
    auto report_restricted_membership = [&](const wchar_t* label,
                                               const std::wstring& sid_text) {
        PSID sid = nullptr;
        Check(ConvertStringSidToSidW(sid_text.c_str(), &sid),
            "ConvertStringSidToSidW(restricted membership cross-check)");
        BOOL member = FALSE;
        const BOOL checked = CheckTokenMembership(access_check_token.value, sid, &member);
        const DWORD error = checked ? ERROR_SUCCESS : GetLastError();
        LocalFree(sid);
        std::wstringstream line;
        line << L"system-broker-profile-object-token-membership=" << label
            << L";api-success=" << (checked ? 1 : 0)
            << L";member=" << (member ? 1 : 0)
            << L";win32=" << error;
        AppendReport(line.str());
        if (!checked) throw std::runtime_error("CheckTokenMembership cross-check failed");
    };
    report_restricted_membership(L"localservice-user-sid", L"S-1-5-19");
    report_restricted_membership(L"restore-service-sid", g_service_sid);
    report_restricted_membership(L"everyone", L"S-1-1-0");
    report_restricted_membership(L"write-restricted", L"S-1-5-33");
    // Enumerate every ACE in the exact parent descriptor consumed by AccessCheck.
    // Include TokenUser separately: the user SID is not required to appear in
    // TokenGroups, but it participates in the normal access-check SID set.
    if (parent_directory_security_status == ERROR_SUCCESS && parent_directory_descriptor.value) {
        BOOL dacl_present = FALSE;
        BOOL dacl_defaulted = FALSE;
        PACL parent_dacl = nullptr;
        if (GetSecurityDescriptorDacl(parent_directory_descriptor.value, &dacl_present,
                &parent_dacl, &dacl_defaulted) && dacl_present && parent_dacl) {
            const auto normal_sids = TokenSidList(access_check_token.value, TokenGroups);
            const auto restricted_sids = TokenSidList(access_check_token.value, TokenRestrictedSids);
            const auto user_sid = TokenUserSid(access_check_token.value);
            ACL_SIZE_INFORMATION acl_info{};
            Check(GetAclInformation(parent_dacl, &acl_info, sizeof(acl_info), AclSizeInformation),
                "GetAclInformation(parent DACL ACE enumeration)");
            for (DWORD ace_index = 0; ace_index < acl_info.AceCount; ++ace_index) {
                LPVOID ace_pointer = nullptr;
                Check(GetAce(parent_dacl, ace_index, &ace_pointer),
                    "GetAce(parent DACL ACE enumeration)");
                if (!ace_pointer) throw std::runtime_error("parent DACL contains a null ACE");
                const auto* header = static_cast<const ACE_HEADER*>(ace_pointer);
                DWORD ace_mask = 0;
                PSID ace_sid = nullptr;
                if (header->AceType == ACCESS_ALLOWED_ACE_TYPE) {
                    const auto* allowed = static_cast<const ACCESS_ALLOWED_ACE*>(ace_pointer);
                    ace_mask = allowed->Mask;
                    ace_sid = reinterpret_cast<PSID>(const_cast<DWORD*>(&allowed->SidStart));
                } else if (header->AceType == ACCESS_DENIED_ACE_TYPE) {
                    const auto* denied = static_cast<const ACCESS_DENIED_ACE*>(ace_pointer);
                    ace_mask = denied->Mask;
                    ace_sid = reinterpret_cast<PSID>(const_cast<DWORD*>(&denied->SidStart));
                }
                std::wstring sid_text = L"<non-basic-ACE>";
                bool normal_match = false;
                bool user_match = false;
                bool restricted_match = false;
                if (ace_sid && IsValidSid(ace_sid)) {
                    sid_text = SidText(ace_sid);
                    normal_match = Contains(normal_sids, sid_text);
                    user_match = _wcsicmp(user_sid.c_str(), sid_text.c_str()) == 0;
                    restricted_match = Contains(restricted_sids, sid_text);
                }
                std::wstringstream ace_line;
                ace_line << L"system-broker-profile-object-parent-dacl-ace=index=" << ace_index
                    << L";type=" << static_cast<unsigned>(header->AceType)
                    << L";flags=0x" << std::hex << static_cast<unsigned>(header->AceFlags)
                    << L";mask=0x" << ace_mask << std::dec
                    << L";sid=" << sid_text
                    << L";normal-token-match=" << (normal_match ? 1 : 0)
                    << L";user-token-match=" << (user_match ? 1 : 0)
                    << L";restricted-token-match=" << (restricted_match ? 1 : 0);
                AppendReport(ace_line.str());
            }
        }
    }
    GENERIC_MAPPING directory_mapping{};
    directory_mapping.GenericRead = FILE_GENERIC_READ;
    directory_mapping.GenericWrite = FILE_GENERIC_WRITE;
    directory_mapping.GenericExecute = FILE_GENERIC_EXECUTE;
    directory_mapping.GenericAll = FILE_ALL_ACCESS;
    auto report_access_check = [&](const wchar_t* label, DWORD desired_access) {
        std::vector<BYTE> privilege_storage(4096);
        DWORD privilege_length = static_cast<DWORD>(privilege_storage.size());
        DWORD granted_access = 0;
        BOOL access_status = FALSE;
        SetLastError(ERROR_SUCCESS);
        const BOOL checked = AccessCheck(parent_directory_descriptor.value,
            access_check_token.value, desired_access, &directory_mapping,
            reinterpret_cast<PPRIVILEGE_SET>(privilege_storage.data()),
            &privilege_length, &granted_access, &access_status);
        const DWORD error = checked ? ERROR_SUCCESS : GetLastError();
        std::wstringstream result;
        result << L"system-broker-profile-object-accesscheck=" << label
            << L";api-success=" << (checked ? 1 : 0)
            << L";allowed=" << (access_status ? 1 : 0)
            << L";desired=0x" << std::hex << desired_access
            << L";granted=0x" << granted_access << std::dec
            << L";win32=" << error
            << L";privilege-buffer-length=" << privilege_length
            << L";token=effective-thread-localservice-impersonation";
        AppendReport(result.str());
    };
    if (parent_directory_security_status != ERROR_SUCCESS ||
        !parent_directory_descriptor.value)
        throw std::runtime_error("AccessCheck diagnostic has no valid captured parent security descriptor");
    report_access_check(L"delete-child", FILE_DELETE_CHILD);

    // Cross-check the Win32 AccessCheck result with the Authz access-check
    // engine using a client context created from the same effective restricted
    // impersonation token. This is diagnostic only: it does not alter the
    // token, descriptor, ACL, or canary pass criteria.
    AUTHZ_CLIENT_CONTEXT_HANDLE authz_client_context = nullptr;
    BOOL authz_context_initialized = FALSE;
    DWORD authz_context_error = ERROR_SUCCESS;
    if (authz_rm_initialized) {
        LUID authz_identifier{};
        authz_context_initialized = AuthzInitializeContextFromToken(
            0, access_check_token.value, authz_resource_manager, nullptr,
            authz_identifier, nullptr, &authz_client_context);
        authz_context_error = authz_context_initialized ? ERROR_SUCCESS : GetLastError();
        if (authz_context_initialized) {
            auto report_authz_access = [&](const wchar_t* label, PSECURITY_DESCRIPTOR descriptor,
                                           DWORD desired_access) {
                ACCESS_MASK granted_access = 0;
                DWORD result_error = ERROR_SUCCESS;
                DWORD api_error = ERROR_SUCCESS;
                AUTHZ_ACCESS_REQUEST request{};
                request.DesiredAccess = desired_access;
                AUTHZ_ACCESS_REPLY reply{};
                reply.ResultListLength = 1;
                reply.GrantedAccessMask = &granted_access;
                reply.SaclEvaluationResults = nullptr;
                reply.Error = &result_error;
                const BOOL succeeded = AuthzAccessCheck(
                    0, authz_client_context, &request, nullptr,
                    descriptor, nullptr, 0, &reply, nullptr);
                if (!succeeded) api_error = GetLastError();
                const BOOL allowed = succeeded && result_error == ERROR_SUCCESS;
                std::wstringstream line;
                line << L"system-broker-profile-object-authz-crosscheck=" << label
                    << L";api-success=" << (succeeded ? 1 : 0)
                    << L";allowed=" << (allowed ? 1 : 0)
                    << L";desired=0x" << std::hex << desired_access
                    << L";granted=0x" << granted_access << std::dec
                    << L";result-error=" << result_error
                    << L";api-win32=" << api_error;
                AppendReport(line.str());
            };
            report_authz_access(L"parent-file-delete-child",
                parent_directory_descriptor.value, FILE_DELETE_CHILD);
            if (directory_b_security_status != ERROR_SUCCESS || !directory_b_descriptor.value)
                throw std::runtime_error("Authz child-directory cross-check has no valid captured descriptor");
            report_authz_access(L"child-directory-delete",
                directory_b_descriptor.value, DELETE);

            // Inspect the exact Windows AppContainer profile-folder DACL while
            // impersonating the restricted LocalService token. Run Authz only
            // against the captured descriptor and an in-memory comparison copy
            // with a narrowly scoped Restore service-SID ACE. Never write the
            // real profile ACL or change the token.
            PWSTR actual_profile_path = nullptr;
            const HRESULT actual_profile_path_hr =
                GetAppContainerFolderPath(g_package_sid.c_str(), &actual_profile_path);
            DWORD actual_profile_dacl_status = ERROR_INVALID_DATA;
            LocalDescriptor actual_profile_descriptor;
            if (SUCCEEDED(actual_profile_path_hr) && actual_profile_path) {
                actual_profile_dacl_status = GetNamedSecurityInfoW(
                    actual_profile_path, SE_FILE_OBJECT,
                    OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                    nullptr, nullptr, nullptr, nullptr, &actual_profile_descriptor.value);
            }
            std::wstringstream actual_profile_capture;
            actual_profile_capture
                << L"system-broker-actual-profile-dacl-capture=hr=0x"
                << std::hex << static_cast<unsigned long>(actual_profile_path_hr)
                << std::dec << L";security-descriptor-status=" << actual_profile_dacl_status
                << L";path=" << (actual_profile_path ? actual_profile_path : L"<unavailable>");
            if (actual_profile_dacl_status == ERROR_SUCCESS && actual_profile_descriptor.value) {
                LPWSTR actual_profile_sddl = nullptr;
                if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                        actual_profile_descriptor.value, SDDL_REVISION_1,
                        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                        &actual_profile_sddl, nullptr)) {
                    actual_profile_capture << L";sddl=" << actual_profile_sddl;
                    LocalFree(actual_profile_sddl);
                } else {
                    actual_profile_capture << L";sddl-conversion-win32=" << GetLastError();
                }
            }
            AppendReport(actual_profile_capture.str());

            if (actual_profile_dacl_status == ERROR_SUCCESS && actual_profile_descriptor.value) {
                report_authz_access(L"actual-profile-add-file",
                    actual_profile_descriptor.value, FILE_ADD_FILE);
                report_authz_access(L"actual-profile-add-subdirectory",
                    actual_profile_descriptor.value, FILE_ADD_SUBDIRECTORY);

                BOOL actual_owner_defaulted = FALSE;
                BOOL actual_group_defaulted = FALSE;
                BOOL actual_dacl_present = FALSE;
                BOOL actual_dacl_defaulted = FALSE;
                PSID actual_owner = nullptr;
                PSID actual_group = nullptr;
                PACL actual_dacl = nullptr;
                Check(GetSecurityDescriptorOwner(actual_profile_descriptor.value,
                    &actual_owner, &actual_owner_defaulted),
                    "GetSecurityDescriptorOwner(actual AppContainer profile)");
                Check(GetSecurityDescriptorGroup(actual_profile_descriptor.value,
                    &actual_group, &actual_group_defaulted),
                    "GetSecurityDescriptorGroup(actual AppContainer profile)");
                Check(GetSecurityDescriptorDacl(actual_profile_descriptor.value,
                    &actual_dacl_present, &actual_dacl, &actual_dacl_defaulted),
                    "GetSecurityDescriptorDacl(actual AppContainer profile)");
                if (!actual_dacl_present || !actual_dacl)
                    throw std::runtime_error("actual AppContainer profile descriptor has no present DACL");

                PSID actual_service_sid = nullptr;
                Check(ConvertStringSidToSidW(g_service_sid.c_str(), &actual_service_sid),
                    "ConvertStringSidToSidW(actual profile comparison service SID)");
                const DWORD service_sid_bytes = GetLengthSid(actual_service_sid);
                const DWORD service_ace_bytes = static_cast<DWORD>(
                    sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + service_sid_bytes);
                if (actual_dacl->AclSize > MAXDWORD - service_ace_bytes - 64) {
                    LocalFree(actual_service_sid);
                    throw std::runtime_error("actual profile comparison DACL size overflow");
                }
                std::vector<BYTE> augmented_acl_bytes(
                    static_cast<size_t>(actual_dacl->AclSize) + service_ace_bytes + 64);
                PACL augmented_acl = reinterpret_cast<PACL>(augmented_acl_bytes.data());
                Check(InitializeAcl(augmented_acl,
                    static_cast<DWORD>(augmented_acl_bytes.size()), ACL_REVISION),
                    "InitializeAcl(actual profile comparison)");
                ACL_SIZE_INFORMATION actual_acl_info{};
                Check(GetAclInformation(actual_dacl, &actual_acl_info,
                    sizeof(actual_acl_info), AclSizeInformation),
                    "GetAclInformation(actual AppContainer profile)");
                for (DWORD ace_index = 0; ace_index < actual_acl_info.AceCount; ++ace_index) {
                    LPVOID actual_ace = nullptr;
                    Check(GetAce(actual_dacl, ace_index, &actual_ace),
                        "GetAce(actual AppContainer profile)");
                    if (!actual_ace) {
                        LocalFree(actual_service_sid);
                        throw std::runtime_error("actual AppContainer profile contains a null ACE");
                    }
                    const auto* actual_ace_header = static_cast<const ACE_HEADER*>(actual_ace);
                    Check(AddAce(augmented_acl, ACL_REVISION, MAXDWORD,
                        actual_ace, actual_ace_header->AceSize),
                        "AddAce(actual AppContainer profile comparison)");
                }
                Check(AddAccessAllowedAceEx(augmented_acl, ACL_REVISION, 0,
                    FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY, actual_service_sid),
                    "AddAccessAllowedAceEx(actual profile service-SID comparison)");
                LocalFree(actual_service_sid);

                SECURITY_DESCRIPTOR augmented_profile_descriptor{};
                Check(InitializeSecurityDescriptor(&augmented_profile_descriptor,
                    SECURITY_DESCRIPTOR_REVISION),
                    "InitializeSecurityDescriptor(actual profile comparison)");
                Check(SetSecurityDescriptorOwner(&augmented_profile_descriptor,
                    actual_owner, FALSE),
                    "SetSecurityDescriptorOwner(actual profile comparison)");
                Check(SetSecurityDescriptorGroup(&augmented_profile_descriptor,
                    actual_group, FALSE),
                    "SetSecurityDescriptorGroup(actual profile comparison)");
                Check(SetSecurityDescriptorDacl(&augmented_profile_descriptor,
                    TRUE, augmented_acl, FALSE),
                    "SetSecurityDescriptorDacl(actual profile comparison)");
                report_authz_access(L"actual-profile-with-minimal-service-sid-add-file",
                    &augmented_profile_descriptor, FILE_ADD_FILE);
                report_authz_access(L"actual-profile-with-minimal-service-sid-add-subdirectory",
                    &augmented_profile_descriptor, FILE_ADD_SUBDIRECTORY);
            }
            if (actual_profile_path) CoTaskMemFree(actual_profile_path);
        }
    }
    std::wstringstream authz_line;
    authz_line << L"system-broker-profile-object-authz-initialization"
        << L";resource-manager=" << (authz_rm_initialized ? 1 : 0)
        << L";resource-manager-win32=" << authz_init_error
        << L";context=" << (authz_context_initialized ? 1 : 0)
        << L";context-win32=" << authz_context_error;
    AppendReport(authz_line.str());
    if (authz_client_context) AuthzFreeContext(authz_client_context);
    if (authz_resource_manager) AuthzFreeResourceManager(authz_resource_manager);

    report_access_check(L"delete", DELETE);
    // Compare AccessCheck against Authz and the real CreateFileW operation on
    // the exact child-directory descriptor, not just the parent descriptor.
    if (directory_b_security_status != ERROR_SUCCESS || !directory_b_descriptor.value)
        throw std::runtime_error("AccessCheck child-directory cross-check has no valid captured descriptor");
    {
        std::vector<BYTE> child_privileges(4096);
        DWORD child_privilege_length = static_cast<DWORD>(child_privileges.size());
        DWORD child_granted = 0;
        BOOL child_allowed = FALSE;
        SetLastError(ERROR_SUCCESS);
        const BOOL child_checked = AccessCheck(directory_b_descriptor.value,
            access_check_token.value, DELETE, &directory_mapping,
            reinterpret_cast<PPRIVILEGE_SET>(child_privileges.data()),
            &child_privilege_length, &child_granted, &child_allowed);
        const DWORD child_error = child_checked ? ERROR_SUCCESS : GetLastError();
        std::wstringstream child_line;
        child_line << L"system-broker-profile-object-accesscheck=child-directory-delete"
            << L";api-success=" << (child_checked ? 1 : 0)
            << L";allowed=" << (child_allowed ? 1 : 0)
            << L";desired=0x" << std::hex << DELETE
            << L";granted=0x" << child_granted << std::dec
            << L";win32=" << child_error;
        AppendReport(child_line.str());
    }
    report_access_check(L"add-file", FILE_ADD_FILE);
    report_access_check(L"add-subdirectory", FILE_ADD_SUBDIRECTORY);

    // Isolate each ACE from the captured parent DACL, then test cumulative
    // prefixes. This determines whether one trustee or an ACE interaction
    // explains the unexpected FILE_DELETE_CHILD grant. All descriptors are
    // in-memory copies; the real filesystem ACL is never changed.
    BOOL parent_owner_defaulted = FALSE;
    BOOL parent_group_defaulted = FALSE;
    PSID parent_owner = nullptr;
    PSID parent_group = nullptr;
    Check(GetSecurityDescriptorOwner(parent_directory_descriptor.value,
        &parent_owner, &parent_owner_defaulted), "GetSecurityDescriptorOwner(parent DACL isolation)");
    Check(GetSecurityDescriptorGroup(parent_directory_descriptor.value,
        &parent_group, &parent_group_defaulted), "GetSecurityDescriptorGroup(parent DACL isolation)");
    BOOL parent_dacl_present = FALSE;
    BOOL parent_dacl_defaulted = FALSE;
    PACL isolated_source_dacl = nullptr;
    Check(GetSecurityDescriptorDacl(parent_directory_descriptor.value,
        &parent_dacl_present, &isolated_source_dacl, &parent_dacl_defaulted),
        "GetSecurityDescriptorDacl(parent DACL isolation)");
    if (!parent_dacl_present || !isolated_source_dacl)
        throw std::runtime_error("parent DACL isolation requires a present, non-null DACL");
    ACL_SIZE_INFORMATION isolated_acl_info{};
    Check(GetAclInformation(isolated_source_dacl, &isolated_acl_info,
        sizeof(isolated_acl_info), AclSizeInformation),
        "GetAclInformation(parent DACL isolation)");
    auto run_isolated_parent_acl_check = [&](const std::vector<DWORD>& ace_indexes,
                                               const std::wstring& label) {
        size_t required_acl_bytes = sizeof(ACL);
        for (DWORD index : ace_indexes) {
            LPVOID source_ace = nullptr;
            Check(GetAce(isolated_source_dacl, index, &source_ace),
                "GetAce(parent DACL isolation)");
            if (!source_ace) throw std::runtime_error("parent DACL isolation found a null ACE");
            required_acl_bytes += static_cast<const ACE_HEADER*>(source_ace)->AceSize;
        }
        if (required_acl_bytes > MAXDWORD)
            throw std::runtime_error("isolated parent DACL size overflow");
        std::vector<BYTE> acl_bytes(required_acl_bytes);
        auto* isolated_acl = reinterpret_cast<PACL>(acl_bytes.data());
        Check(InitializeAcl(isolated_acl, static_cast<DWORD>(acl_bytes.size()), ACL_REVISION),
            "InitializeAcl(parent DACL isolation)");
        for (DWORD index : ace_indexes) {
            LPVOID source_ace = nullptr;
            Check(GetAce(isolated_source_dacl, index, &source_ace),
                "GetAce(parent DACL isolation copy)");
            const auto* header = static_cast<const ACE_HEADER*>(source_ace);
            Check(AddAce(isolated_acl, ACL_REVISION, MAXDWORD, source_ace, header->AceSize),
                "AddAce(parent DACL isolation copy)");
        }
        SECURITY_DESCRIPTOR isolated_descriptor{};
        Check(InitializeSecurityDescriptor(&isolated_descriptor, SECURITY_DESCRIPTOR_REVISION),
            "InitializeSecurityDescriptor(parent DACL isolation)");
        Check(SetSecurityDescriptorOwner(&isolated_descriptor, parent_owner, FALSE),
            "SetSecurityDescriptorOwner(parent DACL isolation)");
        Check(SetSecurityDescriptorGroup(&isolated_descriptor, parent_group, FALSE),
            "SetSecurityDescriptorGroup(parent DACL isolation)");
        Check(SetSecurityDescriptorDacl(&isolated_descriptor, TRUE, isolated_acl, FALSE),
            "SetSecurityDescriptorDacl(parent DACL isolation)");
        std::vector<BYTE> privilege_storage(4096);
        DWORD privilege_length = static_cast<DWORD>(privilege_storage.size());
        DWORD granted_access = 0;
        BOOL access_status = FALSE;
        SetLastError(ERROR_SUCCESS);
        const BOOL checked = AccessCheck(&isolated_descriptor, access_check_token.value,
            FILE_DELETE_CHILD, &directory_mapping,
            reinterpret_cast<PPRIVILEGE_SET>(privilege_storage.data()),
            &privilege_length, &granted_access, &access_status);
        const DWORD error = checked ? ERROR_SUCCESS : GetLastError();
        std::wstringstream result;
        result << L"system-broker-profile-object-parent-dacl-isolation=" << label
            << L";api-success=" << (checked ? 1 : 0)
            << L";allowed=" << (access_status ? 1 : 0)
            << L";desired=0x" << std::hex << FILE_DELETE_CHILD
            << L";granted=0x" << granted_access << std::dec
            << L";win32=" << error;
        AppendReport(result.str());
    };
    for (DWORD ace_index = 0; ace_index < isolated_acl_info.AceCount; ++ace_index) {
        run_isolated_parent_acl_check({ace_index}, L"single-ace-" + std::to_wstring(ace_index));
        std::vector<DWORD> prefix_indexes;
        for (DWORD prefix = 0; prefix <= ace_index; ++prefix)
            prefix_indexes.push_back(prefix);
        run_isolated_parent_acl_check(prefix_indexes, L"prefix-through-" + std::to_wstring(ace_index));
    }

    // Cross-check AccessCheck's interpretation of the numeric service ACE
    // mask using isolated in-memory descriptors. These controls contain no
    // LocalService, SYSTEM, Administrators, or package ACEs, so only the
    // restricted token's service SID can satisfy the restricted pass.
    auto report_service_mask_control = [&](DWORD service_mask) {
        std::wstringstream sddl;
        sddl << L"O:SYG:SYD:P(A;;0x" << std::hex << service_mask << L";;;" << g_service_sid << L")";
        LocalDescriptor control_descriptor;
        Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.str().c_str(), SDDL_REVISION_1, &control_descriptor.value, nullptr),
            "ConvertStringSecurityDescriptorToSecurityDescriptorW(AccessCheck mask control)");
        std::vector<BYTE> control_privileges(4096);
        DWORD control_privilege_length = static_cast<DWORD>(control_privileges.size());
        DWORD control_granted = 0;
        BOOL control_allowed = FALSE;
        SetLastError(ERROR_SUCCESS);
        const BOOL control_checked = AccessCheck(control_descriptor.value,
            access_check_token.value, FILE_DELETE_CHILD, &directory_mapping,
            reinterpret_cast<PPRIVILEGE_SET>(control_privileges.data()),
            &control_privilege_length, &control_granted, &control_allowed);
        const DWORD control_error = control_checked ? ERROR_SUCCESS : GetLastError();
        std::wstringstream line;
        line << L"system-broker-profile-object-accesscheck-mask-control=service-mask-0x"
            << std::hex << service_mask << std::dec
            << L";api-success=" << (control_checked ? 1 : 0)
            << L";delete-child-allowed=" << (control_allowed ? 1 : 0)
            << L";granted=0x" << std::hex << control_granted << std::dec
            << L";win32=" << control_error;
        AppendReport(line.str());
    };
    report_service_mask_control(0x27);
    report_service_mask_control(directory_service_rights);
    report_service_mask_control(FILE_DELETE_CHILD);

    Handle parent_delete_child, parent_delete;
    parent_delete_child.value = CreateFileW(cleanup.parent_directory.c_str(), FILE_DELETE_CHILD,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD parent_delete_child_error = parent_delete_child.value == INVALID_HANDLE_VALUE
        ? GetLastError() : ERROR_SUCCESS;
    if (parent_delete_child.value == INVALID_HANDLE_VALUE) parent_delete_child.value = nullptr;
    parent_delete.value = CreateFileW(cleanup.parent_directory.c_str(), DELETE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD parent_delete_error = parent_delete.value == INVALID_HANDLE_VALUE
        ? GetLastError() : ERROR_SUCCESS;
    if (parent_delete.value == INVALID_HANDLE_VALUE) parent_delete.value = nullptr;

    Handle directory_a, directory_b, directory_delete, directory_write_dac;
    directory_a.value = CreateFileW(cleanup.directory_a.c_str(),
        directory_service_rights, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD directory_a_error = directory_a.value == INVALID_HANDLE_VALUE
        ? GetLastError() : ERROR_SUCCESS;
    if (directory_a.value == INVALID_HANDLE_VALUE) directory_a.value = nullptr;

    directory_b.value = CreateFileW(cleanup.directory_b.c_str(),
        directory_service_rights, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD directory_b_error = directory_b.value == INVALID_HANDLE_VALUE
        ? GetLastError() : ERROR_SUCCESS;
    if (directory_b.value == INVALID_HANDLE_VALUE) directory_b.value = nullptr;

    directory_delete.value = CreateFileW(cleanup.directory_b.c_str(), DELETE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD directory_delete_error = directory_delete.value == INVALID_HANDLE_VALUE
        ? GetLastError() : ERROR_SUCCESS;
    if (directory_delete.value == INVALID_HANDLE_VALUE) directory_delete.value = nullptr;
    directory_write_dac.value = CreateFileW(cleanup.directory_b.c_str(), WRITE_DAC,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD directory_write_dac_error = directory_write_dac.value == INVALID_HANDLE_VALUE
        ? GetLastError() : ERROR_SUCCESS;
    if (directory_write_dac.value == INVALID_HANDLE_VALUE) directory_write_dac.value = nullptr;

    HKEY registry_a = nullptr, registry_b = nullptr, registry_delete = nullptr, registry_write_dac = nullptr;
    const LSTATUS registry_a_error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, cleanup.registry_a.c_str(), 0,
        KEY_SET_VALUE | KEY_CREATE_SUB_KEY, &registry_a);
    const LSTATUS registry_b_error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, cleanup.registry_b.c_str(), 0,
        KEY_SET_VALUE | KEY_CREATE_SUB_KEY, &registry_b);
    const LSTATUS registry_delete_error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, cleanup.registry_b.c_str(), 0,
        DELETE, &registry_delete);
    const LSTATUS registry_write_dac_error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, cleanup.registry_b.c_str(), 0,
        WRITE_DAC, &registry_write_dac);
    if (registry_a) RegCloseKey(registry_a);
    if (registry_b) RegCloseKey(registry_b);
    if (registry_delete) RegCloseKey(registry_delete);
    if (registry_write_dac) RegCloseKey(registry_write_dac);

    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(profile-object DACL canary) failed;win32=" +
            std::to_string(revert_error));

    const bool expected =
        directory_a_error == ERROR_ACCESS_DENIED &&
        directory_b_error == ERROR_SUCCESS &&
        registry_a_error == ERROR_ACCESS_DENIED &&
        registry_b_error == ERROR_SUCCESS &&
        directory_delete_error == ERROR_ACCESS_DENIED &&
        directory_write_dac_error == ERROR_ACCESS_DENIED &&
        registry_delete_error == ERROR_ACCESS_DENIED &&
        registry_write_dac_error == ERROR_ACCESS_DENIED;
    AppendReport(L"system-broker-profile-object-parent-delete-diagnostic=delete-child-open-win32=" +
        std::to_wstring(parent_delete_child_error) + L";delete-open-win32=" +
        std::to_wstring(parent_delete_error) + L";parent-service-ace-mask=" +
        parent_directory_service_ace_mask);
    AppendReport(L"system-broker-profile-object-dacl-canary=directory-profile-" +
        std::wstring(directory_a_error == ERROR_ACCESS_DENIED ? L"denied" : L"not-denied") +
        L";directory-service-sid-minimal-" +
        std::wstring(directory_b_error == ERROR_SUCCESS ? L"allowed" : L"denied") +
        L";registry-profile-" +
        std::wstring(registry_a_error == ERROR_ACCESS_DENIED ? L"denied" : L"not-denied") +
        L";registry-service-sid-minimal-" +
        std::wstring(registry_b_error == ERROR_SUCCESS ? L"allowed" : L"denied") +
        L";delete-denied=" + std::to_wstring(
            directory_delete_error == ERROR_ACCESS_DENIED && registry_delete_error == ERROR_ACCESS_DENIED ? 1 : 0) +
        L";write-dac-denied=" + std::to_wstring(
            directory_write_dac_error == ERROR_ACCESS_DENIED && registry_write_dac_error == ERROR_ACCESS_DENIED ? 1 : 0) +
        L";errors=" + std::to_wstring(directory_a_error) + L"," +
        std::to_wstring(directory_b_error) + L"," +
        std::to_wstring(registry_a_error) + L"," + std::to_wstring(registry_b_error) + L"," +
        std::to_wstring(directory_delete_error) + L"," + std::to_wstring(directory_write_dac_error) +
        L"," + std::to_wstring(registry_delete_error) + L"," + std::to_wstring(registry_write_dac_error));
    if (!expected)
        throw std::runtime_error("profile-object DACL canary did not match the least-privilege restricted-token access-check pattern");
}

struct RegistryCanaryCleanup {
    std::wstring path;
    bool created = false;
    ~RegistryCanaryCleanup() {
        if (created) (void)RegDeleteKeyW(HKEY_LOCAL_MACHINE, path.c_str());
    }
};
void VerifyRegistryCanaryDacl(HKEY key, PSID package_sid) {
    DWORD needed = 0;
    LSTATUS status = RegGetKeySecurity(key, DACL_SECURITY_INFORMATION, nullptr, &needed);
    if (status != ERROR_INSUFFICIENT_BUFFER || needed == 0)
        throw std::runtime_error("registry canary DACL sizing failed;win32=" + std::to_string(status));
    std::vector<BYTE> descriptor(needed);
    status = RegGetKeySecurity(key, DACL_SECURITY_INFORMATION,
        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()), &needed);
    if (status != ERROR_SUCCESS)
        throw std::runtime_error("registry canary DACL query failed;win32=" + std::to_string(status));
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    if (!GetSecurityDescriptorControl(reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()), &control, &revision) ||
        revision != SECURITY_DESCRIPTOR_REVISION ||
        (control & (SE_DACL_PRESENT | SE_DACL_PROTECTED)) != (SE_DACL_PRESENT | SE_DACL_PROTECTED))
        throw std::runtime_error("registry canary DACL is not present and protected");
    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl = nullptr;
    if (!GetSecurityDescriptorDacl(reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
            &present, &dacl, &defaulted) || !present || !dacl || !IsValidAcl(dacl) || dacl->AceCount != 3)
        throw std::runtime_error("registry canary DACL must contain exactly three valid ACEs");
    LocalSid local_service, world, system;
    Check(ConvertStringSidToSidW(L"S-1-5-19", &local_service.value), "ConvertStringSidToSidW(registry LocalService)");
    Check(ConvertStringSidToSidW(L"S-1-1-0", &world.value), "ConvertStringSidToSidW(registry World)");
    Check(ConvertStringSidToSidW(L"S-1-5-18", &system.value), "ConvertStringSidToSidW(registry LocalSystem)");
    GENERIC_MAPPING mapping{KEY_READ, KEY_WRITE, KEY_EXECUTE, KEY_ALL_ACCESS};
    bool saw_local_service = false, saw_world = false, saw_system = false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void* raw = nullptr;
        if (!GetAce(dacl, i, &raw) || !raw) throw std::runtime_error("registry canary DACL ACE could not be read");
        const auto* header = static_cast<const ACE_HEADER*>(raw);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0 ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + sizeof(DWORD))
            throw std::runtime_error("registry canary contains an unsupported or inherited ACE");
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
        PSID trustee = const_cast<DWORD*>(&ace->SidStart);
        if (!IsValidSid(trustee) ||
            GetLengthSid(trustee) > header->AceSize - offsetof(ACCESS_ALLOWED_ACE, SidStart))
            throw std::runtime_error("registry canary ACE contains an invalid SID");
        ACCESS_MASK mask = ace->Mask;
        MapGenericMask(&mask, &mapping);
        if (EqualSid(trustee, local_service.value)) {
            if (saw_local_service || mask != KEY_READ) throw std::runtime_error("registry canary LocalService ACE rights mismatch");
            saw_local_service = true;
        } else if (EqualSid(trustee, world.value)) {
            if (saw_world || mask != KEY_READ) throw std::runtime_error("registry canary World ACE rights mismatch");
            saw_world = true;
        } else if (EqualSid(trustee, system.value)) {
            if (saw_system || mask != KEY_ALL_ACCESS) throw std::runtime_error("registry canary LocalSystem ACE rights mismatch");
            saw_system = true;
        } else {
            throw std::runtime_error("registry canary DACL contains an unapproved trustee, including any AppContainer package SID");
        }
    }
    if (!saw_local_service || !saw_world || !saw_system)
        throw std::runtime_error("registry canary DACL is missing an expected trustee");
    (void)package_sid;
}
void CreateAndVerifyRegistryIsolationCanary(HANDLE local_service_impersonation_token,
        PSID package_sid, RegistryCanaryCleanup& cleanup) {
    cleanup.path = L"SOFTWARE\\midSunday-Restore-RegistryCanary-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const std::wstring sddl = L"D:P(A;;KR;;;LS)(A;;KR;;;WD)(A;;KA;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(registry canary)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    HKEY created_key = nullptr;
    DWORD disposition = 0;
    const LSTATUS create_status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, cleanup.path.c_str(), 0, nullptr,
        REG_OPTION_VOLATILE, KEY_ALL_ACCESS, &attributes, &created_key, &disposition);
    LocalFree(descriptor);
    if (create_status != ERROR_SUCCESS)
        throw std::runtime_error("RegCreateKeyExW(registry canary) failed;win32=" + std::to_string(create_status));
    cleanup.created = true;
    if (disposition != REG_CREATED_NEW_KEY) {
        RegCloseKey(created_key);
        throw std::runtime_error("registry canary unexpectedly reused an existing key");
    }
    VerifyRegistryCanaryDacl(created_key, package_sid);
    constexpr wchar_t registry_value_name[] = L"IsolationProof";
    constexpr wchar_t registry_value_data[] = L"midSunday-registry-canary";
    const DWORD registry_value_bytes = static_cast<DWORD>(sizeof(registry_value_data));
    const LSTATUS value_write_status = RegSetValueExW(created_key,
        registry_value_name, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(registry_value_data),
        registry_value_bytes);
    if (value_write_status != ERROR_SUCCESS)
        throw std::runtime_error("RegSetValueExW(registry canary proof value) failed;win32=" +
            std::to_string(value_write_status));
    const LSTATUS close_status = RegCloseKey(created_key);
    if (close_status != ERROR_SUCCESS)
        throw std::runtime_error("RegCloseKey(registry canary) failed;win32=" + std::to_string(close_status));
    if (!ImpersonateLoggedOnUser(local_service_impersonation_token))
        throw std::runtime_error("ImpersonateLoggedOnUser(registry canary positive control) failed;win32=" +
            std::to_string(GetLastError()));
    HKEY positive = nullptr;
    const LSTATUS open_status = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
        cleanup.path.c_str(), 0, KEY_QUERY_VALUE, &positive);
    DWORD value_type = 0;
    wchar_t value_data[64]{};
    DWORD value_bytes = sizeof(value_data);
    const LSTATUS value_read_status = open_status == ERROR_SUCCESS
        ? RegQueryValueExW(positive, L"IsolationProof", nullptr, &value_type,
            reinterpret_cast<BYTE*>(value_data), &value_bytes)
        : open_status;
    if (positive) RegCloseKey(positive);
    const BOOL reverted = RevertToSelf();
    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(registry canary positive control) failed;win32=" + std::to_string(revert_error));
    const bool value_verified = value_read_status == ERROR_SUCCESS &&
        value_type == REG_SZ && value_bytes == sizeof(L"midSunday-registry-canary") &&
        std::wstring(value_data) == L"midSunday-registry-canary";
    AppendReport(L"system-broker-localservice-registry-canary-read=" +
        std::wstring(open_status == ERROR_SUCCESS ? L"allowed" : L"denied") +
        L";value-verified=" + (value_verified ? L"1" : L"0") +
        L";win32=" + std::to_wstring(value_read_status));
    if (open_status != ERROR_SUCCESS || !value_verified)
        throw std::runtime_error("exact LocalService source token could not read and verify registry canary value;win32=" +
            std::to_string(value_read_status));
}
void VerifyBrokerDesktopAccess(HANDLE local_service_impersonation_token) {
    const size_t separator = g_desktop_path.find_last_of(L'\\');
    if (separator == std::wstring::npos || separator == 0 || separator + 1 >= g_desktop_path.size())
        throw std::runtime_error("broker desktop path must contain a window-station and desktop name;path=" +
            Utf8(g_desktop_path));

    const std::wstring station_name = g_desktop_path.substr(0, separator);
    const std::wstring desktop_name = g_desktop_path.substr(separator + 1);

    // Probe the exact SCM-created LocalService token against the same named
    // window-station access requested by the SYSTEM control. This is diagnostic
    // only: it does not change either user-object DACL.
    if (!ImpersonateLoggedOnUser(local_service_impersonation_token)) {
        AppendReport(L"system-broker-localservice-window-station-open=impersonation-failed;win32=" +
            std::to_wstring(GetLastError()));
    } else {
        SetLastError(ERROR_SUCCESS);
        HWINSTA service_station = OpenWindowStationW(
            station_name.c_str(), FALSE,
            WINSTA_ENUMDESKTOPS | WINSTA_READATTRIBUTES | WINSTA_ACCESSGLOBALATOMS);
        const DWORD open_error = service_station ? ERROR_SUCCESS : GetLastError();
        const BOOL reverted = RevertToSelf();
        const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
        if (service_station) (void)CloseWindowStation(service_station);
        AppendReport(L"system-broker-localservice-window-station-open=" +
            std::wstring(service_station ? L"opened" : L"failed") +
            L";win32=" + std::to_wstring(open_error) +
            L";revert=" + std::to_wstring(reverted ? 1 : 0) +
            L";revert-win32=" + std::to_wstring(revert_error));
        if (!reverted)
            throw std::runtime_error("RevertToSelf after LocalService window-station access probe failed;win32=" +
                std::to_string(revert_error));
    }

    // GetProcessWindowStation returns the broker's existing station handle.
    // Keep it assigned while temporarily switching to the LocalService station,
    // then restore it before closing the target handle (closing an assigned
    // window station fails with ERROR_BUSY / 170).
    HWINSTA original_station = GetProcessWindowStation();
    if (!original_station)
        throw std::runtime_error("GetProcessWindowStation(SYSTEM broker original);win32=" +
            std::to_string(GetLastError()));

    HWINSTA target_station = OpenWindowStationW(
        station_name.c_str(), FALSE, WINSTA_ENUMDESKTOPS | WINSTA_READATTRIBUTES | WINSTA_ACCESSGLOBALATOMS);
    if (!target_station)
        throw std::runtime_error("OpenWindowStationW(SYSTEM broker target);station=" +
            Utf8(station_name) + ";win32=" + std::to_string(GetLastError()));

    if (!SetProcessWindowStation(target_station)) {
        const DWORD error = GetLastError();
        (void)CloseWindowStation(target_station);
        throw std::runtime_error("SetProcessWindowStation(SYSTEM broker target);station=" +
            Utf8(station_name) + ";win32=" + std::to_string(error));
    }

    // With the target station assigned, repeat the desktop open while the
    // calling thread carries the exact restricted LocalService token. A failure
    // here isolates the desktop DACL/access check from AppContainer creation.
    if (!ImpersonateLoggedOnUser(local_service_impersonation_token)) {
        const DWORD error = GetLastError();
        const BOOL restored = SetProcessWindowStation(original_station);
        const DWORD restore_error = restored ? ERROR_SUCCESS : GetLastError();
        const BOOL closed = restored ? CloseWindowStation(target_station) : FALSE;
        throw std::runtime_error("ImpersonateLoggedOnUser(LocalService desktop access probe) failed;win32=" +
            std::to_string(error) + ";restore-station=" + std::to_string(restored ? 1 : 0) +
            ";restore-win32=" + std::to_string(restore_error) +
            ";close-station=" + std::to_string(closed ? 1 : 0));
    }
    SetLastError(ERROR_SUCCESS);
    HDESK service_desktop = OpenDesktopW(
        desktop_name.c_str(), 0, FALSE, DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS);
    const DWORD service_desktop_error = service_desktop ? ERROR_SUCCESS : GetLastError();
    const BOOL service_reverted = RevertToSelf();
    const DWORD service_revert_error = service_reverted ? ERROR_SUCCESS : GetLastError();
    if (service_desktop) (void)CloseDesktop(service_desktop);
    AppendReport(L"system-broker-localservice-desktop-open=" +
        std::wstring(service_desktop ? L"opened" : L"failed") +
        L";win32=" + std::to_wstring(service_desktop_error) +
        L";revert=" + std::to_wstring(service_reverted ? 1 : 0) +
        L";revert-win32=" + std::to_wstring(service_revert_error));
    if (!service_reverted) {
        const BOOL restored = SetProcessWindowStation(original_station);
        const DWORD restore_error = restored ? ERROR_SUCCESS : GetLastError();
        const BOOL closed = restored ? CloseWindowStation(target_station) : FALSE;
        throw std::runtime_error("RevertToSelf after LocalService desktop access probe failed;win32=" +
            std::to_string(service_revert_error) + ";restore-station=" +
            std::to_string(restored ? 1 : 0) + ";restore-win32=" +
            std::to_string(restore_error) + ";close-station=" + std::to_string(closed ? 1 : 0));
    }

    HDESK target_desktop = OpenDesktopW(
        desktop_name.c_str(), 0, FALSE, DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS);
    if (!target_desktop) {
        const DWORD error = GetLastError();
        const BOOL restored = SetProcessWindowStation(original_station);
        const DWORD restore_error = restored ? ERROR_SUCCESS : GetLastError();
        const BOOL closed = restored ? CloseWindowStation(target_station) : FALSE;
        const DWORD close_error = closed ? ERROR_SUCCESS : GetLastError();
        throw std::runtime_error("OpenDesktopW(SYSTEM broker target);station=" +
            Utf8(station_name) + ";desktop=" + Utf8(desktop_name) +
            ";win32=" + std::to_string(error) +
            ";restore-original-station=" + std::to_string(restored ? 1 : 0) +
            ";restore-win32=" + std::to_string(restore_error) +
            ";close-target-station=" + std::to_string(closed ? 1 : 0) +
            ";close-win32=" + std::to_string(close_error));
    }

    AppendReport(L"system-broker-window-station=opened;name=" + station_name);
    AppendReport(L"system-broker-desktop=opened;name=" + desktop_name +
        L";access=DESKTOP_READOBJECTS|DESKTOP_WRITEOBJECTS");

    const BOOL desktop_closed = CloseDesktop(target_desktop);
    const DWORD desktop_close_error = desktop_closed ? ERROR_SUCCESS : GetLastError();
    const BOOL station_restored = SetProcessWindowStation(original_station);
    const DWORD station_restore_error = station_restored ? ERROR_SUCCESS : GetLastError();
    const BOOL station_closed = station_restored ? CloseWindowStation(target_station) : FALSE;
    const DWORD station_close_error = station_closed ? ERROR_SUCCESS : GetLastError();

    if (!desktop_closed || !station_restored || !station_closed)
        throw std::runtime_error("SYSTEM broker desktop diagnostic cleanup failed;desktop-close=" +
            std::to_string(desktop_closed ? 1 : 0) +
            ";desktop-win32=" + std::to_string(desktop_close_error) +
            ";station-restore=" + std::to_string(station_restored ? 1 : 0) +
            ";restore-win32=" + std::to_string(station_restore_error) +
            ";station-close=" + std::to_string(station_closed ? 1 : 0) +
            ";close-win32=" + std::to_string(station_close_error));
}


struct StagingPathPins {
    Handle parent;
    Handle root;
    std::wstring parent_path;
    std::wstring root_path;
    FILE_ID_INFO parent_identity{};
    FILE_ID_INFO root_identity{};
};

FILE_ID_INFO VerifyPinnedDirectoryHandle(HANDLE handle, const std::wstring& label) {
    FILE_ATTRIBUTE_TAG_INFO attributes{};
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo,
            &attributes, sizeof(attributes)))
        throw std::runtime_error("directory attribute query failed for " + Utf8(label) +
            ";win32=" + std::to_string(GetLastError()));
    if (!(attributes.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("directory is not a plain non-reparse directory: " + Utf8(label));
    FILE_ID_INFO identity{};
    if (!GetFileInformationByHandleEx(handle, FileIdInfo, &identity, sizeof(identity)))
        throw std::runtime_error("directory file identity query failed for " + Utf8(label) +
            ";win32=" + std::to_string(GetLastError()));
    return identity;
}

bool SameFileIdentity(const FILE_ID_INFO& left, const FILE_ID_INFO& right) {
    return left.VolumeSerialNumber == right.VolumeSerialNumber &&
        std::memcmp(left.FileId.Identifier, right.FileId.Identifier,
            sizeof(left.FileId.Identifier)) == 0;
}

void VerifyStagingPathStillNamesPinnedDirectory(const std::wstring& path,
        const FILE_ID_INFO& expected, const std::wstring& label) {
    Handle reopened;
    reopened.value = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        nullptr);
    if (reopened.value == INVALID_HANDLE_VALUE)
        throw std::runtime_error("reopen staging path for identity verification failed;path=" +
            Utf8(path) + ";win32=" + std::to_string(GetLastError()));
    const FILE_ID_INFO actual = VerifyPinnedDirectoryHandle(reopened.value, label);
    if (!SameFileIdentity(actual, expected))
        throw std::runtime_error("staging path no longer names its pinned directory identity;path=" +
            Utf8(path));
}

void RequireRenameBlocked(const std::wstring& path, const std::wstring& label) {
    const std::wstring destination = path + L".midSunday-path-race-probe";
    SetLastError(ERROR_SUCCESS);
    const DWORD destination_attributes = GetFileAttributesW(destination.c_str());
    if (destination_attributes != INVALID_FILE_ATTRIBUTES ||
        GetLastError() != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("staging rename-probe destination already exists;path=" + Utf8(destination));
    SetLastError(ERROR_SUCCESS);
    const BOOL renamed = MoveFileExW(path.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH);
    const DWORD error = renamed ? ERROR_SUCCESS : GetLastError();
    if (renamed)
        throw std::runtime_error("pinned staging " + Utf8(label) + " was unexpectedly renamed");
    if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED)
        throw std::runtime_error("pinned staging " + Utf8(label) +
            " rename failed for an unexpected reason;win32=" + std::to_string(error));
}

void VerifyStagingPathPins(StagingPathPins& pins, const wchar_t* phase) {
    const FILE_ID_INFO parent_handle_identity =
        VerifyPinnedDirectoryHandle(pins.parent.value, L"staging parent handle");
    const FILE_ID_INFO root_handle_identity =
        VerifyPinnedDirectoryHandle(pins.root.value, L"staging root handle");
    if (!SameFileIdentity(parent_handle_identity, pins.parent_identity) ||
        !SameFileIdentity(root_handle_identity, pins.root_identity))
        throw std::runtime_error("pinned staging directory identity changed while handles were held");

    VerifyStagingPathStillNamesPinnedDirectory(pins.parent_path,
        pins.parent_identity, L"staging parent path");
    VerifyStagingPathStillNamesPinnedDirectory(pins.root_path,
        pins.root_identity, L"staging root path");
    RequireRenameBlocked(pins.root_path, L"root");
    RequireRenameBlocked(pins.parent_path, L"parent");
    VerifyStagingPathStillNamesPinnedDirectory(pins.parent_path,
        pins.parent_identity, L"staging parent path after rename probe");
    VerifyStagingPathStillNamesPinnedDirectory(pins.root_path,
        pins.root_identity, L"staging root path after rename probe");

    AppendReport(std::wstring(L"system-broker-staging-path-pin-") + phase +
        L"=parent-no-reparse;root-no-reparse;parent-rename-denied;root-rename-denied;identity-unchanged=1");
}

void PinStagingPaths(StagingPathPins& pins, const std::wstring& staging_root) {
    pins.root_path = staging_root;
    pins.parent_path = std::filesystem::path(staging_root).parent_path().wstring();
    if (pins.parent_path.empty() || pins.parent_path == pins.root_path)
        throw std::runtime_error("staging parent path could not be resolved");
    const DWORD flags = FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT;
    // Deliberately omit FILE_SHARE_DELETE. These handles pin both directories
    // against rename/replacement for the lifetime of the AppContainer worker.
    pins.parent.value = CreateFileW(pins.parent_path.c_str(),
        FILE_READ_ATTRIBUTES | FILE_LIST_DIRECTORY | FILE_TRAVERSE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, flags, nullptr);
    if (pins.parent.value == INVALID_HANDLE_VALUE)
        throw std::runtime_error("open staging parent pin failed;path=" +
            Utf8(pins.parent_path) + ";win32=" + std::to_string(GetLastError()));
    pins.parent_identity = VerifyPinnedDirectoryHandle(pins.parent.value, L"staging parent");
    pins.root.value = CreateFileW(pins.root_path.c_str(),
        FILE_READ_ATTRIBUTES | FILE_LIST_DIRECTORY | FILE_TRAVERSE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, flags, nullptr);
    if (pins.root.value == INVALID_HANDLE_VALUE)
        throw std::runtime_error("open staging root pin failed;path=" +
            Utf8(pins.root_path) + ";win32=" + std::to_string(GetLastError()));
    pins.root_identity = VerifyPinnedDirectoryHandle(pins.root.value, L"staging root");
}


DWORD VerifyScmSourceService() {
    ScHandle manager;
    manager.value = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager.value)
        throw std::runtime_error("OpenSCManagerW(source service identity) failed;win32=" +
            std::to_string(GetLastError()));
    ScHandle service;
    service.value = OpenServiceW(manager.value, g_source_service_name.c_str(),
        SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);
    if (!service.value)
        throw std::runtime_error("OpenServiceW(source LocalService service) failed;win32=" +
            std::to_string(GetLastError()));

    SERVICE_STATUS_PROCESS status{};
    DWORD returned = 0;
    const ULONGLONG process_id_deadline = GetTickCount64() + 5000;
    for (;;) {
        if (!QueryServiceStatusEx(service.value, SC_STATUS_PROCESS_INFO,
                reinterpret_cast<BYTE*>(&status), sizeof(status), &returned))
            throw std::runtime_error("QueryServiceStatusEx(source service) failed;win32=" +
                std::to_string(GetLastError()));
        const bool service_state_valid =
            status.dwCurrentState == SERVICE_START_PENDING ||
            status.dwCurrentState == SERVICE_RUNNING;
        if (returned < sizeof(status) || !service_state_valid ||
            status.dwServiceType != SERVICE_WIN32_OWN_PROCESS)
            throw std::runtime_error("SCM source service identity mismatch;state=" +
                std::to_string(status.dwCurrentState) + ";type=" +
                std::to_string(status.dwServiceType) + ";pid=" +
                std::to_string(status.dwProcessId));
        if (status.dwProcessId != 0)
            break;
        if (status.dwCurrentState != SERVICE_START_PENDING ||
            GetTickCount64() >= process_id_deadline)
            throw std::runtime_error("SCM did not publish a nonzero PID for the pending Restore service before the bounded deadline;state=" +
                std::to_string(status.dwCurrentState) + ";type=" +
                std::to_string(status.dwServiceType) + ";pid=0");
        Sleep(25);
    }

    DWORD required = 0;
    SetLastError(ERROR_SUCCESS);
    QueryServiceConfig2W(service.value, SERVICE_CONFIG_SERVICE_SID_INFO,
        nullptr, 0, &required);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || required < sizeof(SERVICE_SID_INFO))
        throw std::runtime_error("QueryServiceConfig2W(source service SID sizing) failed;win32=" +
            std::to_string(GetLastError()));
    std::vector<BYTE> sid_info_buffer(required);
    if (!QueryServiceConfig2W(service.value, SERVICE_CONFIG_SERVICE_SID_INFO,
            sid_info_buffer.data(), required, &required))
        throw std::runtime_error("QueryServiceConfig2W(source service SID info) failed;win32=" +
            std::to_string(GetLastError()));
    const auto* sid_info = reinterpret_cast<const SERVICE_SID_INFO*>(sid_info_buffer.data());
    if (sid_info->dwServiceSidType != SERVICE_SID_TYPE_RESTRICTED)
        throw std::runtime_error("SCM source service is not configured with SERVICE_SID_TYPE_RESTRICTED");

    AppendReport(L"system-broker-scm-source-service-validation=start-pending-or-running;own-process;scm-pid-derived;restricted-service-sid");
    return status.dwProcessId;
}




void RunBrokeredResourceHandleProbe(
    HANDLE appcontainer_token, HANDLE source_token, PSID package_sid) {
    std::wstring resource_path =
        g_staging_root + L"\\\\brokered-resource-handle-canary.bin";
    std::wstring marker_path =
        std::filesystem::path(g_marker_path).parent_path().wstring() +
        L"\\\\brokered-resource-handle-marker.bin";
    std::wstring excluded_handle_path =
        g_staging_root + L"\\\\brokered-resource-handle-excluded-canary.bin";
    std::wstring pinned_resource_path = resource_path + L".pinned-original";
    // Scope-bound cleanup also runs on exceptions, after child/job and file
    // handles declared below have been terminated or closed.
    struct DeleteFileOnExit {
        std::wstring* path;
        bool armed = false;
        ~DeleteFileOnExit() {
            if (armed && path && !path->empty()) (void)DeleteFileW(path->c_str());
        }
    };
    DeleteFileOnExit resource_cleanup{ &resource_path };
    DeleteFileOnExit marker_cleanup{ &marker_path };
    DeleteFileOnExit excluded_handle_cleanup{ &excluded_handle_path };
    DeleteFileOnExit replacement_resource_cleanup{ nullptr };

    // Exercise partial-acquisition rollback at each stage. The handles do
    // not grant FILE_SHARE_DELETE, so scope guards can delete created files
    // only after the corresponding Handle objects unwind and close.
    const auto run_partial_exception_cleanup_probe = [&](int acquired_count) {
        const std::wstring stem =
            L"brokered-resource-cleanup-partial-" + std::to_wstring(acquired_count);
        std::wstring cleanup_a =
            (std::filesystem::path(g_staging_root) / (stem + L"-a.tmp")).wstring();
        std::wstring cleanup_b =
            (std::filesystem::path(g_staging_root) / (stem + L"-b.tmp")).wstring();
        std::wstring cleanup_c =
            (std::filesystem::path(g_staging_root) / (stem + L"-c.tmp")).wstring();
        bool expected_exception_observed = false;
        try {
            [&]() {
                DeleteFileOnExit cleanup_a_on_exit{ &cleanup_a };
                DeleteFileOnExit cleanup_b_on_exit{ &cleanup_b };
                DeleteFileOnExit cleanup_c_on_exit{ &cleanup_c };
                Handle cleanup_a_handle, cleanup_b_handle, cleanup_c_handle;
                const auto create_cleanup_file = [](const std::wstring& path, const char* label) {
                    HANDLE handle = CreateFileW(path.c_str(),
                        GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
                    if (handle == INVALID_HANDLE_VALUE)
                        Check(FALSE, label);
                    return handle;
                };
                if (acquired_count >= 1) {
                    cleanup_a_handle.value = create_cleanup_file(cleanup_a,
                        "CreateFileW(partial exception cleanup canary A)");
                    cleanup_a_on_exit.armed = true;
                }
                if (acquired_count >= 2) {
                    cleanup_b_handle.value = create_cleanup_file(cleanup_b,
                        "CreateFileW(partial exception cleanup canary B)");
                    cleanup_b_on_exit.armed = true;
                }
                if (acquired_count >= 3) {
                    cleanup_c_handle.value = create_cleanup_file(cleanup_c,
                        "CreateFileW(partial exception cleanup canary C)");
                    cleanup_c_on_exit.armed = true;
                }
                throw std::runtime_error("expected partial brokered-resource cleanup exception");
            }();
        } catch (const std::runtime_error& error) {
            if (std::string(error.what()) !=
                "expected partial brokered-resource cleanup exception")
                throw;
            expected_exception_observed = true;
        }
        if (!expected_exception_observed)
            throw std::runtime_error("partial exception cleanup probe did not observe its deliberate exception");

        const std::wstring* paths[] = { &cleanup_a, &cleanup_b, &cleanup_c };
        for (const auto* path : paths) {
            SetLastError(ERROR_SUCCESS);
            const DWORD attributes = GetFileAttributesW(path->c_str());
            const DWORD error = attributes == INVALID_FILE_ATTRIBUTES ?
                GetLastError() : ERROR_SUCCESS;
            if (attributes != INVALID_FILE_ATTRIBUTES ||
                (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND))
                throw std::runtime_error(
                    "partial exception cleanup probe left a temporary file or could not verify deletion;win32=" +
                    std::to_string(error));
        }
    };
    for (int acquired_count = 1; acquired_count <= 3; ++acquired_count)
        run_partial_exception_cleanup_probe(acquired_count);

    // Also force CreateFileW itself to fail after earlier acquisitions. The
    // missing parent is checked first, making PATH_NOT_FOUND a deterministic
    // fixture failure rather than an access-denied or sharing-mode result.
    const auto run_partial_acquisition_failure_probe = [&](int acquired_count) {
        const std::wstring stem =
            L"brokered-resource-acquire-failure-" + std::to_wstring(acquired_count);
        std::wstring cleanup_a =
            (std::filesystem::path(g_staging_root) / (stem + L"-a.tmp")).wstring();
        std::wstring cleanup_b =
            (std::filesystem::path(g_staging_root) / (stem + L"-b.tmp")).wstring();
        std::wstring cleanup_c =
            (std::filesystem::path(g_staging_root) / (stem + L"-c.tmp")).wstring();
        const std::wstring missing_parent =
            (std::filesystem::path(g_staging_root) / (stem + L"-missing-parent")).wstring();
        const std::wstring failed_path =
            (std::filesystem::path(missing_parent) / L"must-not-exist.tmp").wstring();
        const DWORD parent_attributes = GetFileAttributesW(missing_parent.c_str());
        if (parent_attributes != INVALID_FILE_ATTRIBUTES ||
            (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND))
            throw std::runtime_error("partial acquisition failure fixture parent unexpectedly exists or cannot be checked");

        bool expected_failure_observed = false;
        try {
            [&]() {
                DeleteFileOnExit cleanup_a_on_exit{ &cleanup_a };
                DeleteFileOnExit cleanup_b_on_exit{ &cleanup_b };
                DeleteFileOnExit cleanup_c_on_exit{ &cleanup_c };
                Handle cleanup_a_handle, cleanup_b_handle, cleanup_c_handle;
                const auto create_cleanup_file = [](const std::wstring& path, const char* label) {
                    HANDLE handle = CreateFileW(path.c_str(),
                        GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
                    if (handle == INVALID_HANDLE_VALUE)
                        Check(FALSE, label);
                    return handle;
                };
                if (acquired_count >= 1) {
                    cleanup_a_handle.value = create_cleanup_file(cleanup_a,
                        "CreateFileW(acquisition failure canary A)");
                    cleanup_a_on_exit.armed = true;
                }
                if (acquired_count >= 2) {
                    cleanup_b_handle.value = create_cleanup_file(cleanup_b,
                        "CreateFileW(acquisition failure canary B)");
                    cleanup_b_on_exit.armed = true;
                }
                if (acquired_count >= 3) {
                    cleanup_c_handle.value = create_cleanup_file(cleanup_c,
                        "CreateFileW(acquisition failure canary C)");
                    cleanup_c_on_exit.armed = true;
                }

                SetLastError(ERROR_SUCCESS);
                HANDLE failed_handle = CreateFileW(failed_path.c_str(),
                    GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
                if (failed_handle != INVALID_HANDLE_VALUE) {
                    CloseHandle(failed_handle);
                    DeleteFileW(failed_path.c_str());
                    throw std::runtime_error("partial acquisition failure fixture unexpectedly created a file");
                }
                const DWORD failure_error = GetLastError();
                if (failure_error != ERROR_PATH_NOT_FOUND)
                    throw std::runtime_error("partial acquisition failure fixture returned unexpected Win32 error " +
                        std::to_string(failure_error));
                throw std::runtime_error("expected partial acquisition CreateFileW failure");
            }();
        } catch (const std::runtime_error& error) {
            if (std::string(error.what()) !=
                "expected partial acquisition CreateFileW failure")
                throw;
            expected_failure_observed = true;
        }
        if (!expected_failure_observed)
            throw std::runtime_error("partial acquisition failure probe did not observe its expected CreateFileW failure");

        const std::wstring* paths[] = { &cleanup_a, &cleanup_b, &cleanup_c };
        for (const auto* path : paths) {
            SetLastError(ERROR_SUCCESS);
            const DWORD attributes = GetFileAttributesW(path->c_str());
            const DWORD error = attributes == INVALID_FILE_ATTRIBUTES ?
                GetLastError() : ERROR_SUCCESS;
            if (attributes != INVALID_FILE_ATTRIBUTES ||
                (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND))
                throw std::runtime_error(
                    "partial acquisition failure cleanup left a temporary file or could not verify deletion;win32=" +
                    std::to_string(error));
        }
        SetLastError(ERROR_SUCCESS);
        const DWORD failed_attributes = GetFileAttributesW(failed_path.c_str());
        const DWORD failed_error = failed_attributes == INVALID_FILE_ATTRIBUTES ?
            GetLastError() : ERROR_SUCCESS;
        if (failed_attributes != INVALID_FILE_ATTRIBUTES ||
            (failed_error != ERROR_FILE_NOT_FOUND && failed_error != ERROR_PATH_NOT_FOUND))
            throw std::runtime_error("partial acquisition failure fixture left its failed target behind");
    };
    run_partial_acquisition_failure_probe(1);
    run_partial_acquisition_failure_probe(2);

    // A cleanup guard must not claim ownership until CREATE_NEW succeeds.
    // If acquisition fails because the name already exists, preserve that
    // pre-existing file and its contents.
    std::wstring sentinel_path =
        (std::filesystem::path(g_staging_root) /
            L"brokered-resource-cleanup-preexisting-sentinel.tmp").wstring();
    const char sentinel_payload[] = "preexisting-cleanup-sentinel";
    {
        Handle sentinel_creator;
        sentinel_creator.value = CreateFileW(sentinel_path.c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        Check(sentinel_creator.value != INVALID_HANDLE_VALUE,
            "CreateFileW(preexisting cleanup sentinel)");
        DWORD written = 0;
        Check(WriteFile(sentinel_creator.value, sentinel_payload,
            sizeof(sentinel_payload) - 1, &written, nullptr),
            "WriteFile(preexisting cleanup sentinel)");
        if (written != sizeof(sentinel_payload) - 1)
            throw std::runtime_error("preexisting cleanup sentinel write was incomplete");
        Check(CloseHandle(sentinel_creator.value),
            "CloseHandle(preexisting cleanup sentinel)");
        sentinel_creator.value = nullptr;
    }
    {
        DeleteFileOnExit sentinel_cleanup{ &sentinel_path };
        SetLastError(ERROR_SUCCESS);
        HANDLE collision = CreateFileW(sentinel_path.c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (collision != INVALID_HANDLE_VALUE) {
            CloseHandle(collision);
            DeleteFileW(sentinel_path.c_str());
            throw std::runtime_error("preexisting cleanup sentinel CREATE_NEW unexpectedly succeeded");
        }
        const DWORD collision_error = GetLastError();
        if (collision_error != ERROR_FILE_EXISTS && collision_error != ERROR_ALREADY_EXISTS)
            throw std::runtime_error("preexisting cleanup sentinel returned unexpected Win32 error " +
                std::to_string(collision_error));
    }
    Handle sentinel_reader;
    sentinel_reader.value = CreateFileW(sentinel_path.c_str(), GENERIC_READ,
        FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(sentinel_reader.value != INVALID_HANDLE_VALUE,
        "CreateFileW(verify preexisting cleanup sentinel survived)");
    char sentinel_observed[sizeof(sentinel_payload)]{};
    DWORD sentinel_read = 0;
    Check(ReadFile(sentinel_reader.value, sentinel_observed,
        sizeof(sentinel_payload) - 1, &sentinel_read, nullptr),
        "ReadFile(verify preexisting cleanup sentinel)");
    if (sentinel_read != sizeof(sentinel_payload) - 1 ||
        memcmp(sentinel_observed, sentinel_payload, sizeof(sentinel_payload) - 1) != 0)
        throw std::runtime_error("preexisting cleanup sentinel was deleted or modified after failed acquisition");
    Check(CloseHandle(sentinel_reader.value),
        "CloseHandle(verify preexisting cleanup sentinel)");
    sentinel_reader.value = nullptr;
    Check(DeleteFileW(sentinel_path.c_str()), "DeleteFileW(preexisting cleanup sentinel)");
    AppendReport(L"system-broker-resource-handle-exception-cleanup=partial-acquisition-stages=1,2,3;injected-create-failures-after=1,2;guard-armed-only-after-create;preexisting-sentinel-preserved;handles-closed-before-delete;all-created-files-absent;verified");

    const char expected_payload[] = "brokered-resource-handle";

    LocalDescriptor descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(A;;FA;;;SY)", SDDL_REVISION_1, &descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(brokered resource handles)");
    SECURITY_ATTRIBUTES resource_attributes{};
    resource_attributes.nLength = sizeof(resource_attributes);
    resource_attributes.lpSecurityDescriptor = descriptor.value;
    resource_attributes.bInheritHandle = TRUE;

    Handle append_resource;
    append_resource.value = CreateFileW(resource_path.c_str(), FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        &resource_attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(append_resource.value != INVALID_HANDLE_VALUE,
        "CreateFileW(SYSTEM-only append resource handle)");
    resource_cleanup.armed = true;
    Handle read_resource;
    read_resource.value = CreateFileW(resource_path.c_str(), FILE_READ_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        &resource_attributes, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(read_resource.value != INVALID_HANDLE_VALUE,
        "CreateFileW(SYSTEM-only read resource handle)");

    // Pin a broker-side reader to the original file object before changing
    // the pathname. The Worker must continue using inherited handles even
    // after the original name resolves to a different file.
    Handle reader;
    reader.value = CreateFileW(resource_path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(reader.value != INVALID_HANDLE_VALUE,
        "CreateFileW(pin original brokered resource object for verification)");
    BY_HANDLE_FILE_INFORMATION original_resource_info{};
    Check(GetFileInformationByHandle(append_resource.value, &original_resource_info),
        "GetFileInformationByHandle(original brokered resource object)");
    const auto is_original_resource_object = [&](HANDLE handle, const char* label) {
        BY_HANDLE_FILE_INFORMATION info{};
        Check(GetFileInformationByHandle(handle, &info), label);
        return info.dwVolumeSerialNumber == original_resource_info.dwVolumeSerialNumber &&
            info.nFileIndexHigh == original_resource_info.nFileIndexHigh &&
            info.nFileIndexLow == original_resource_info.nFileIndexLow;
    };
    if (!is_original_resource_object(read_resource.value,
            "GetFileInformationByHandle(read-only broker handle before rename)") ||
        !is_original_resource_object(reader.value,
            "GetFileInformationByHandle(broker verification handle before rename)"))
        throw std::runtime_error(
            "broker resource handles did not all reference the same original file object before pathname substitution");
    Check(MoveFileExW(resource_path.c_str(), pinned_resource_path.c_str(),
        MOVEFILE_WRITE_THROUGH),
        "MoveFileExW(rename original brokered resource while handles remain open)");
    resource_cleanup.path = const_cast<std::wstring*>(&pinned_resource_path);

    Handle replacement_resource;
    replacement_resource.value = CreateFileW(resource_path.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        &resource_attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(replacement_resource.value != INVALID_HANDLE_VALUE,
        "CreateFileW(create replacement at original brokered resource pathname)");
    replacement_resource_cleanup.path = &resource_path;
    replacement_resource_cleanup.armed = true;
    BY_HANDLE_FILE_INFORMATION replacement_resource_info{};
    Check(GetFileInformationByHandle(replacement_resource.value, &replacement_resource_info),
        "GetFileInformationByHandle(replacement brokered resource object)");
    if (original_resource_info.dwVolumeSerialNumber == replacement_resource_info.dwVolumeSerialNumber &&
        original_resource_info.nFileIndexHigh == replacement_resource_info.nFileIndexHigh &&
        original_resource_info.nFileIndexLow == replacement_resource_info.nFileIndexLow)
        throw std::runtime_error("replacement pathname unexpectedly resolves to the original brokered resource object");
    Check(CloseHandle(replacement_resource.value),
        "CloseHandle(replacement brokered resource identity witness)");
    replacement_resource.value = nullptr;
    AppendReport(L"system-broker-resource-handle-path-substitution=original-open-handles-pinned=1;original-renamed-while-open=1;replacement-created-at-original-path=1;file-identities-distinct=1;worker-authority-remains-inherited-handles");

    // This third handle is inheritable on purpose, but must not cross the
    // boundary because it is omitted from PROC_THREAD_ATTRIBUTE_HANDLE_LIST.
    Handle excluded_resource;
    excluded_resource.value = CreateFileW(excluded_handle_path.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        &resource_attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(excluded_resource.value != INVALID_HANDLE_VALUE,
        "CreateFileW(SYSTEM-only inheritable excluded handle)");
    excluded_handle_cleanup.armed = true;
    DWORD excluded_handle_flags = 0;
    Check(GetHandleInformation(excluded_resource.value, &excluded_handle_flags),
        "GetHandleInformation(excluded inheritable handle)");
    if ((excluded_handle_flags & HANDLE_FLAG_INHERIT) == 0)
        throw std::runtime_error("excluded decoy handle is not inheritable; allow-list exclusion test would be invalid");
    BY_HANDLE_FILE_INFORMATION excluded_file_info{};
    Check(GetFileInformationByHandle(excluded_resource.value, &excluded_file_info),
        "GetFileInformationByHandle(excluded inheritable handle)");

    const std::wstring command =
        L"\"" + g_fixture_path + L"\" --write-brokered-handle " +
        std::to_wstring(static_cast<unsigned long long>(
            reinterpret_cast<ULONG_PTR>(append_resource.value))) + L" " +
        std::to_wstring(static_cast<unsigned long long>(
            reinterpret_cast<ULONG_PTR>(read_resource.value))) + L" " +
        std::to_wstring(static_cast<unsigned long long>(
            reinterpret_cast<ULONG_PTR>(excluded_resource.value))) + L" " +
        std::to_wstring(static_cast<unsigned long long>(
            excluded_file_info.dwVolumeSerialNumber)) + L" " +
        std::to_wstring(static_cast<unsigned long long>(
            excluded_file_info.nFileIndexHigh)) + L" " +
        std::to_wstring(static_cast<unsigned long long>(
            excluded_file_info.nFileIndexLow)) +
        L" \"" + resource_path + L"\" \"" + marker_path + L"\"";
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\0');

    SIZE_T attribute_bytes = 0;
    SetLastError(ERROR_SUCCESS);
    if (InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_bytes) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || attribute_bytes == 0)
        throw std::runtime_error(
            "InitializeProcThreadAttributeList(brokered resource handles sizing) failed;win32=" +
            std::to_string(GetLastError()));
    AttributeList attributes;
    attributes.value = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
        HeapAlloc(GetProcessHeap(), 0, attribute_bytes));
    if (!attributes.value)
        throw std::runtime_error("HeapAlloc(brokered resource handles attributes) failed");
    if (!InitializeProcThreadAttributeList(attributes.value, 1, 0, &attribute_bytes)) {
        const DWORD error = GetLastError();
        HeapFree(GetProcessHeap(), 0, attributes.value);
        attributes.value = nullptr;
        throw std::runtime_error(
            "InitializeProcThreadAttributeList(brokered resource handles) failed;win32=" +
            std::to_string(error));
    }
    // The inheritable decoy is deliberately absent: only these two handles
    // are allowed to cross into the AppContainer fixture.
    HANDLE inherited_handles[] = { append_resource.value, read_resource.value };
    Check(UpdateProcThreadAttribute(attributes.value, 0,
        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited_handles,
        sizeof(inherited_handles), nullptr, nullptr),
        "UpdateProcThreadAttribute(brokered resource handle allow-list)");

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.lpDesktop = const_cast<LPWSTR>(g_desktop_path.c_str());
    startup.lpAttributeList = attributes.value;

    // Verify that the child-process owner terminates a newly created suspended
    // child if setup fails before Job Object assignment.
    std::vector<wchar_t> failed_launch_command(command.begin(), command.end());
    failed_launch_command.push_back(L'\0');
    Handle failed_launch_witness;
    bool expected_launch_failure_exception = false;
    try {
        {
            ChildProcess failed_launch_child;
            Handle failed_launch_thread;
            PROCESS_INFORMATION failed_launch_information{};
            SetLastError(ERROR_SUCCESS);
            const BOOL failed_launch_created = CreateProcessAsUserW(appcontainer_token, nullptr,
                failed_launch_command.data(), nullptr, nullptr, TRUE,
                CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                g_staging_root.c_str(), &startup.StartupInfo, &failed_launch_information);
            const DWORD failed_launch_error = failed_launch_created
                ? ERROR_SUCCESS : GetLastError();
            if (!failed_launch_created)
                throw std::runtime_error(
                    "CreateProcessAsUserW(pre-Job cleanup fixture) failed;win32=" +
                    std::to_string(failed_launch_error));

            failed_launch_child.value = failed_launch_information.hProcess;
            failed_launch_thread.value = failed_launch_information.hThread;
            Check(DuplicateHandle(GetCurrentProcess(), failed_launch_child.value,
                GetCurrentProcess(), &failed_launch_witness.value,
                SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0),
                "DuplicateHandle(pre-Job child termination witness)");
            VerifyChildToken(failed_launch_child.value, source_token, package_sid);
            throw std::runtime_error(
                "expected pre-Job child-process cleanup exception");
        }
    } catch (const std::runtime_error& error) {
        if (std::string(error.what()) !=
            "expected pre-Job child-process cleanup exception")
            throw;
        expected_launch_failure_exception = true;
    }
    if (!expected_launch_failure_exception)
        throw std::runtime_error(
            "pre-Job child-process cleanup fixture did not observe its deliberate exception");
    if (WaitForSingleObject(failed_launch_witness.value, 0) != WAIT_OBJECT_0)
        throw std::runtime_error(
            "ChildProcess cleanup did not terminate the suspended pre-Job child");
    DWORD failed_launch_exit_code = STILL_ACTIVE;
    Check(GetExitCodeProcess(failed_launch_witness.value, &failed_launch_exit_code),
        "GetExitCodeProcess(pre-Job child termination witness)");
    if (failed_launch_exit_code != ERROR_PROCESS_ABORTED)
        throw std::runtime_error(
            "pre-Job child cleanup returned an unexpected exit code " +
            std::to_string(failed_launch_exit_code));
    SetLastError(ERROR_SUCCESS);
    const DWORD failed_launch_marker_attributes = GetFileAttributesW(marker_path.c_str());
    const DWORD failed_launch_marker_error =
        failed_launch_marker_attributes == INVALID_FILE_ATTRIBUTES
            ? GetLastError() : ERROR_SUCCESS;
    if (failed_launch_marker_attributes != INVALID_FILE_ATTRIBUTES ||
        (failed_launch_marker_error != ERROR_FILE_NOT_FOUND &&
            failed_launch_marker_error != ERROR_PATH_NOT_FOUND))
        throw std::runtime_error(
            "suspended pre-Job child unexpectedly created the AppContainer marker");
    Check(CloseHandle(failed_launch_witness.value),
        "CloseHandle(pre-Job child termination witness)");
    failed_launch_witness.value = nullptr;
    AppendReport(L"system-broker-resource-handle-launch-failure-cleanup=created-suspended=1;injected-exception-before-job-assignment=1;child-terminated=1;exit-code=ERROR_PROCESS_ABORTED;marker-absent=1;verified");

    // Repeat the injected cleanup failure after the suspended child has been
    // assigned to its Job Object. Keep the Job handle alive across the inner
    // scope so the ChildProcess owner, not KILL_ON_JOB_CLOSE, must terminate it.
    Handle failed_job;
    failed_job.value = CreateJobObjectW(nullptr, nullptr);
    Check(failed_job.value != nullptr, "CreateJobObjectW(post-assignment cleanup fixture)");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION failed_job_limits{};
    failed_job_limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    Check(SetInformationJobObject(failed_job.value, JobObjectExtendedLimitInformation,
        &failed_job_limits, sizeof(failed_job_limits)),
        "SetInformationJobObject(post-assignment cleanup fixture)");
    std::vector<wchar_t> failed_job_command(command.begin(), command.end());
    failed_job_command.push_back(L'\0');
    Handle failed_job_witness;
    bool expected_post_job_exception = false;
    try {
        {
            ChildProcess failed_job_child;
            Handle failed_job_thread;
            PROCESS_INFORMATION failed_job_information{};
            SetLastError(ERROR_SUCCESS);
            const BOOL failed_job_created = CreateProcessAsUserW(appcontainer_token, nullptr,
                failed_job_command.data(), nullptr, nullptr, TRUE,
                CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                g_staging_root.c_str(), &startup.StartupInfo, &failed_job_information);
            const DWORD failed_job_create_error = failed_job_created
                ? ERROR_SUCCESS : GetLastError();
            if (!failed_job_created)
                throw std::runtime_error(
                    "CreateProcessAsUserW(post-Job cleanup fixture) failed;win32=" +
                    std::to_string(failed_job_create_error));
            failed_job_child.value = failed_job_information.hProcess;
            failed_job_thread.value = failed_job_information.hThread;
            Check(DuplicateHandle(GetCurrentProcess(), failed_job_child.value,
                GetCurrentProcess(), &failed_job_witness.value,
                SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0),
                "DuplicateHandle(post-Job child termination witness)");
            VerifyChildToken(failed_job_child.value, source_token, package_sid);
            Check(AssignProcessToJobObject(failed_job.value, failed_job_child.value),
                "AssignProcessToJobObject(post-Job cleanup fixture)");
            BOOL failed_job_in_job = FALSE;
            Check(IsProcessInJob(failed_job_child.value, failed_job.value, &failed_job_in_job),
                "IsProcessInJob(post-Job cleanup fixture)");
            if (!failed_job_in_job)
                throw std::runtime_error("post-Job cleanup child was not assigned to its Job Object");
            throw std::runtime_error("expected post-Job child-process cleanup exception");
        }
    } catch (const std::runtime_error& error) {
        if (std::string(error.what()) !=
            "expected post-Job child-process cleanup exception")
            throw;
        expected_post_job_exception = true;
    }
    if (!expected_post_job_exception)
        throw std::runtime_error("post-Job child-process cleanup fixture did not observe its deliberate exception");
    // The Job handle is still open here. A signaled process therefore proves
    // ChildProcess cleanup terminated it rather than Job closure doing so.
    if (WaitForSingleObject(failed_job_witness.value, 0) != WAIT_OBJECT_0)
        throw std::runtime_error("ChildProcess cleanup did not terminate the suspended post-Job child while its Job remained open");
    DWORD failed_job_exit_code = STILL_ACTIVE;
    Check(GetExitCodeProcess(failed_job_witness.value, &failed_job_exit_code),
        "GetExitCodeProcess(post-Job child termination witness)");
    if (failed_job_exit_code != ERROR_PROCESS_ABORTED)
        throw std::runtime_error("post-Job child cleanup returned an unexpected exit code " +
            std::to_string(failed_job_exit_code));
    SetLastError(ERROR_SUCCESS);
    const DWORD failed_job_marker_attributes = GetFileAttributesW(marker_path.c_str());
    const DWORD failed_job_marker_error =
        failed_job_marker_attributes == INVALID_FILE_ATTRIBUTES
            ? GetLastError() : ERROR_SUCCESS;
    if (failed_job_marker_attributes != INVALID_FILE_ATTRIBUTES ||
        (failed_job_marker_error != ERROR_FILE_NOT_FOUND &&
            failed_job_marker_error != ERROR_PATH_NOT_FOUND))
        throw std::runtime_error("suspended post-Job child unexpectedly created the AppContainer marker");
    Check(CloseHandle(failed_job_witness.value),
        "CloseHandle(post-Job child termination witness)");
    failed_job_witness.value = nullptr;
    AppendReport(L"system-broker-resource-handle-post-job-launch-failure-cleanup=created-suspended=1;job-assigned-and-verified=1;injected-exception-before-resume=1;job-handle-still-open-during-child-cleanup=1;child-terminated=1;exit-code=ERROR_PROCESS_ABORTED;marker-absent=1;verified");

    // Exercise the same ChildProcess owner after the AppContainer child has
    // actually resumed and published its marker. The fixture then holds open,
    // allowing this scope to unwind while the Job handle remains alive.
    Handle failed_running_job;
    failed_running_job.value = CreateJobObjectW(nullptr, nullptr);
    Check(failed_running_job.value != nullptr,
        "CreateJobObjectW(running-child cleanup fixture)");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION failed_running_limits{};
    failed_running_limits.BasicLimitInformation.LimitFlags =
        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    Check(SetInformationJobObject(failed_running_job.value,
        JobObjectExtendedLimitInformation, &failed_running_limits,
        sizeof(failed_running_limits)),
        "SetInformationJobObject(running-child cleanup fixture)");
    const std::wstring failed_running_command =
        L"\"" + g_fixture_path + L"\" --write-staging-marker \"" +
        marker_path + L"\" --hold-open";
    std::vector<wchar_t> failed_running_mutable_command(
        failed_running_command.begin(), failed_running_command.end());
    failed_running_mutable_command.push_back(L'\0');
    Handle failed_running_witness;
    bool expected_running_child_exception = false;
    SetLastError(ERROR_SUCCESS);
    const DWORD old_running_marker_attributes =
        GetFileAttributesW(marker_path.c_str());
    if (old_running_marker_attributes != INVALID_FILE_ATTRIBUTES ||
        GetLastError() != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error(
            "running-child cleanup marker already exists before launch");
    marker_cleanup.armed = true;
    try {
        {
            ChildProcess failed_running_child;
            Handle failed_running_thread;
            PROCESS_INFORMATION failed_running_information{};
            SetLastError(ERROR_SUCCESS);
            const BOOL failed_running_created = CreateProcessAsUserW(
                appcontainer_token, nullptr, failed_running_mutable_command.data(),
                nullptr, nullptr, TRUE,
                CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                g_staging_root.c_str(), &startup.StartupInfo,
                &failed_running_information);
            const DWORD failed_running_create_error = failed_running_created
                ? ERROR_SUCCESS : GetLastError();
            if (!failed_running_created)
                throw std::runtime_error(
                    "CreateProcessAsUserW(running-child cleanup fixture) failed;win32=" +
                    std::to_string(failed_running_create_error));
            failed_running_child.value = failed_running_information.hProcess;
            failed_running_thread.value = failed_running_information.hThread;
            Check(DuplicateHandle(GetCurrentProcess(), failed_running_child.value,
                GetCurrentProcess(), &failed_running_witness.value,
                SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0),
                "DuplicateHandle(running-child termination witness)");
            VerifyChildToken(failed_running_child.value, source_token, package_sid);
            Check(AssignProcessToJobObject(failed_running_job.value,
                failed_running_child.value),
                "AssignProcessToJobObject(running-child cleanup fixture)");
            BOOL failed_running_in_job = FALSE;
            Check(IsProcessInJob(failed_running_child.value,
                failed_running_job.value, &failed_running_in_job),
                "IsProcessInJob(running-child cleanup fixture)");
            if (!failed_running_in_job)
                throw std::runtime_error(
                    "running cleanup child was not assigned to its Job Object");
            const DWORD failed_running_resume =
                ResumeThread(failed_running_thread.value);
            if (failed_running_resume != 1)
                throw std::runtime_error(
                    "ResumeThread(running-child cleanup fixture) did not resume exactly one suspended thread;result=" +
                    std::to_string(failed_running_resume) + ";win32=" +
                    std::to_string(GetLastError()));
            bool running_marker_observed = false;
            for (int attempt = 0; attempt < 200; ++attempt) {
                const DWORD marker_file_attributes = GetFileAttributesW(marker_path.c_str());
                if (marker_file_attributes != INVALID_FILE_ATTRIBUTES &&
                    (marker_file_attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                    running_marker_observed = true;
                    break;
                }
                Sleep(25);
            }
            if (!running_marker_observed)
                throw std::runtime_error(
                    "resumed AppContainer cleanup child did not publish its readiness marker within five seconds");
            if (WaitForSingleObject(failed_running_child.value, 0) != WAIT_TIMEOUT)
                throw std::runtime_error(
                    "AppContainer cleanup child was not still running after publishing its marker");
            DWORD running_child_exit_code = 0;
            Check(GetExitCodeProcess(failed_running_child.value,
                &running_child_exit_code),
                "GetExitCodeProcess(running-child readiness check)");
            if (running_child_exit_code != STILL_ACTIVE)
                throw std::runtime_error(
                    "AppContainer cleanup child exited before the injected exception");
            throw std::runtime_error(
                "expected running AppContainer child cleanup exception");
        }
    } catch (const std::runtime_error& error) {
        if (std::string(error.what()) !=
            "expected running AppContainer child cleanup exception")
            throw;
        expected_running_child_exception = true;
    }
    if (!expected_running_child_exception)
        throw std::runtime_error(
            "running AppContainer child cleanup fixture did not observe its deliberate exception");
    // The Job remains open: termination here must come from ChildProcess.
    if (WaitForSingleObject(failed_running_witness.value, 0) != WAIT_OBJECT_0)
        throw std::runtime_error(
            "ChildProcess cleanup did not terminate the resumed child while its Job remained open");
    DWORD failed_running_exit_code = STILL_ACTIVE;
    Check(GetExitCodeProcess(failed_running_witness.value,
        &failed_running_exit_code),
        "GetExitCodeProcess(running-child termination witness)");
    if (failed_running_exit_code != ERROR_PROCESS_ABORTED)
        throw std::runtime_error(
            "running child cleanup returned an unexpected exit code " +
            std::to_string(failed_running_exit_code));
    Check(CloseHandle(failed_running_witness.value),
        "CloseHandle(running-child termination witness)");
    failed_running_witness.value = nullptr;
    Check(DeleteFileW(marker_path.c_str()),
        "DeleteFileW(running-child cleanup readiness marker)");
    marker_cleanup.armed = false;
    AppendReport(L"system-broker-resource-handle-running-child-failure-cleanup=created-suspended=1;job-assigned-and-verified=1;resumed=1;readiness-marker-observed=1;child-still-running-before-exception=1;job-handle-still-open-during-child-cleanup=1;child-terminated=1;exit-code=ERROR_PROCESS_ABORTED;marker-removed=1;verified");

    PROCESS_INFORMATION information{};
    SetLastError(ERROR_SUCCESS);
    const BOOL created = CreateProcessAsUserW(appcontainer_token, nullptr,
        mutable_command.data(), nullptr, nullptr, TRUE,
        CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
        g_staging_root.c_str(), &startup.StartupInfo, &information);
    const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
    if (!created)
        throw std::runtime_error(
            "CreateProcessAsUserW(brokered resource handles AppContainer fixture) failed;win32=" +
            std::to_string(create_error));

    ChildProcess child;
    child.value = information.hProcess;
    Handle thread;
    thread.value = information.hThread;
    VerifyChildToken(child.value, source_token, package_sid);

    Handle job;
    job.value = CreateJobObjectW(nullptr, nullptr);
    Check(job.value != nullptr, "CreateJobObjectW(brokered resource handles fixture)");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    Check(SetInformationJobObject(job.value, JobObjectExtendedLimitInformation,
        &limits, sizeof(limits)),
        "SetInformationJobObject(brokered resource handles fixture)");
    Check(AssignProcessToJobObject(job.value, child.value),
        "AssignProcessToJobObject(brokered resource handles fixture)");
    BOOL in_job = FALSE;
    Check(IsProcessInJob(child.value, job.value, &in_job),
        "IsProcessInJob(brokered resource handles fixture)");
    if (!in_job)
        throw std::runtime_error("brokered resource handles fixture escaped its Job Object");

    const DWORD resumed = ResumeThread(thread.value);
    if (resumed == static_cast<DWORD>(-1))
        throw std::runtime_error(
            "ResumeThread(brokered resource handles fixture) failed;win32=" +
            std::to_string(GetLastError()));
    if (WaitForSingleObject(child.value, 10000) != WAIT_OBJECT_0)
        throw std::runtime_error("brokered resource handles fixture exceeded its 10-second bound");
    DWORD exit_code = ERROR_PROCESS_ABORTED;
    Check(GetExitCodeProcess(child.value, &exit_code),
        "GetExitCodeProcess(brokered resource handles fixture)");
    child.completed = true;
    if (exit_code != 0)
        throw std::runtime_error(
            "brokered resource handles fixture failed its path or per-handle access assertion;exit=" +
            std::to_string(exit_code));

    // Re-check both object identities after the Worker exits. The original
    // broker reader must still reference the object opened before the rename,
    // while the original pathname must still resolve to the untouched
    // replacement object rather than the Worker's inherited resource.
    BY_HANDLE_FILE_INFORMATION original_after_worker_info{};
    Check(GetFileInformationByHandle(reader.value, &original_after_worker_info),
        "GetFileInformationByHandle(original brokered resource after Worker)");
    if (original_after_worker_info.dwVolumeSerialNumber != original_resource_info.dwVolumeSerialNumber ||
        original_after_worker_info.nFileIndexHigh != original_resource_info.nFileIndexHigh ||
        original_after_worker_info.nFileIndexLow != original_resource_info.nFileIndexLow)
        throw std::runtime_error("broker reader no longer identifies the original pinned resource object");
    if (!is_original_resource_object(append_resource.value,
            "GetFileInformationByHandle(append handle after Worker)") ||
        !is_original_resource_object(read_resource.value,
            "GetFileInformationByHandle(read-only handle after Worker)"))
        throw std::runtime_error(
            "an inherited broker resource handle no longer identifies the original pinned file object after Worker exit");

    char observed[sizeof(expected_payload)]{};
    DWORD read_bytes = 0;
    Check(ReadFile(reader.value, observed, sizeof(observed) - 1,
        &read_bytes, nullptr), "ReadFile(brokered resource handles canary)");
    if (read_bytes != sizeof(expected_payload) - 1 ||
        memcmp(observed, expected_payload, sizeof(expected_payload) - 1) != 0)
        throw std::runtime_error("brokered resource handle canary contents did not match the expected append");

    Handle replacement_after_worker;
    replacement_after_worker.value = CreateFileW(resource_path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(replacement_after_worker.value != INVALID_HANDLE_VALUE,
        "CreateFileW(reopen replacement pathname after Worker)");
    BY_HANDLE_FILE_INFORMATION replacement_after_worker_info{};
    Check(GetFileInformationByHandle(replacement_after_worker.value,
        &replacement_after_worker_info),
        "GetFileInformationByHandle(replacement pathname after Worker)");
    if (replacement_after_worker_info.dwVolumeSerialNumber != replacement_resource_info.dwVolumeSerialNumber ||
        replacement_after_worker_info.nFileIndexHigh != replacement_resource_info.nFileIndexHigh ||
        replacement_after_worker_info.nFileIndexLow != replacement_resource_info.nFileIndexLow)
        throw std::runtime_error("original pathname no longer identifies the replacement resource object after Worker");
    LARGE_INTEGER replacement_after_worker_size{};
    Check(GetFileSizeEx(replacement_after_worker.value, &replacement_after_worker_size),
        "GetFileSizeEx(replacement pathname after Worker)");
    if (replacement_after_worker_size.QuadPart != 0)
        throw std::runtime_error("Worker modified the replacement file resolved by the original pathname");
    Check(CloseHandle(replacement_after_worker.value),
        "CloseHandle(replacement pathname post-Worker identity witness)");
    replacement_after_worker.value = nullptr;

    const DWORD marker_attributes = GetFileAttributesW(marker_path.c_str());
    if (marker_attributes == INVALID_FILE_ATTRIBUTES ||
        (marker_attributes & FILE_ATTRIBUTE_DIRECTORY))
        throw std::runtime_error("brokered resource handle fixture did not create its AppContainer marker");
    marker_cleanup.armed = true;

    Check(CloseHandle(reader.value), "CloseHandle(brokered resource handles reader)");
    reader.value = nullptr;
    Check(CloseHandle(read_resource.value), "CloseHandle(brokered read-only resource handle)");
    read_resource.value = nullptr;
    Check(CloseHandle(append_resource.value), "CloseHandle(brokered append-only resource handle)");
    append_resource.value = nullptr;
    Check(CloseHandle(excluded_resource.value), "CloseHandle(excluded inheritable decoy handle)");
    excluded_resource.value = nullptr;
    Check(DeleteFileW(pinned_resource_path.c_str()), "DeleteFileW(pinned original brokered resource canary)");
    resource_cleanup.path = nullptr;
    Check(DeleteFileW(resource_path.c_str()), "DeleteFileW(replacement brokered resource canary)");
    replacement_resource_cleanup.path = nullptr;
    Check(DeleteFileW(excluded_handle_path.c_str()), "DeleteFileW(excluded inheritable decoy canary)");
    excluded_handle_cleanup.path = nullptr;
    Check(DeleteFileW(marker_path.c_str()), "DeleteFileW(brokered resource handles marker)");
    marker_cleanup.path = nullptr;
    AppendReport(L"system-broker-resource-handle-grant=explicit-two-handles;positive-control=valid-handle-duplicate-verified;unlisted-inheritable-handle=excluded;append=FILE_APPEND_DATA;read=FILE_READ_DATA;path-open=denied;append-write=verified;read-handle-write=denied;truncate=denied;original-object-identity-stable-after-worker=1;replacement-path-identity-stable-after-worker=1;replacement-file-unchanged=1;all-broker-resource-handles-same-object-before-and-after-worker=1;read-attributes=implicit;duplicate-handle-rights-escalation-denied=write-data,read-data,append-data,delete,write-dac,write-owner,write-attributes,write-ea,generic-write,generic-all,read-ea,read-control,generic-read;job-contained=1;cleanup=verified");
}

std::vector<BYTE> RunAppContainerWorker(
    HANDLE source_token, PSID package_sid,
    const SECURITY_CAPABILITIES& security,
    const BYTE* worker_request, size_t worker_request_bytes,
    bool retain_for_owner_crash,
    BrokerWorkerOwnership& owner_crash_worker) {
    constexpr size_t worker_message_limit = 4 * 1024;
    if (!worker_request || worker_request_bytes == 0 || worker_request_bytes > 256)
        throw std::runtime_error("AppContainer Worker request is outside its native transport bound");
    if (owner_crash_worker.process.value || owner_crash_worker.job.value)
        throw std::runtime_error("Rust Worker owner-crash ownership output was already populated");
    const std::wstring worker_ready_marker_path = g_marker_path + L".rust-worker-ready";
    SetLastError(ERROR_SUCCESS);
    const DWORD existing_worker_marker = GetFileAttributesW(worker_ready_marker_path.c_str());
    if (existing_worker_marker != INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("Rust Worker owner-crash readiness marker already exists");
    if (GetLastError() != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("Rust Worker owner-crash readiness marker path is unavailable;win32=" +
            std::to_string(GetLastError()));

    SECURITY_ATTRIBUTES inheritable{};
    inheritable.nLength = sizeof(inheritable);
    inheritable.bInheritHandle = TRUE;
    Handle child_stdin_read, parent_stdin_write;
    Handle parent_stdout_read, child_stdout_write;
    Check(CreatePipe(&child_stdin_read.value, &parent_stdin_write.value,
        &inheritable, 0), "CreatePipe(AppContainer Worker stdin)");
    Check(CreatePipe(&parent_stdout_read.value, &child_stdout_write.value,
        &inheritable, 0), "CreatePipe(AppContainer Worker stdout)");
    Check(SetHandleInformation(parent_stdin_write.value, HANDLE_FLAG_INHERIT, 0),
        "SetHandleInformation(parent Worker stdin)");
    Check(SetHandleInformation(parent_stdout_read.value, HANDLE_FLAG_INHERIT, 0),
        "SetHandleInformation(parent Worker stdout)");

    Handle child_stderr;
    child_stderr.value = CreateFileW(L"NUL", GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(child_stderr.value != INVALID_HANDLE_VALUE,
        "CreateFileW(AppContainer Worker stderr NUL)");

    // The SYSTEM broker creates the AppContainer token from the exact
    // SCM-authenticated, restricted LocalService primary token. Do not
    // impersonate LocalService for this API call: diagnostics showed that
    // caller context returns ERROR_ACCESS_DENIED, while the same source token
    // and SECURITY_CAPABILITIES succeed when called by the SYSTEM broker.
    using CreateAppContainerTokenFunction =
        BOOL (WINAPI *)(HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
    HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
    auto create_appcontainer_token = kernelbase
        ? reinterpret_cast<CreateAppContainerTokenFunction>(
            GetProcAddress(kernelbase, "CreateAppContainerToken"))
        : nullptr;
    if (!create_appcontainer_token)
        throw std::runtime_error(
            "CreateAppContainerToken is unavailable; refusing unsandboxed Worker launch");

    Handle broker_process_token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &broker_process_token.value),
        "OpenProcessToken(SYSTEM broker before CreateAppContainerToken)");
    if (_wcsicmp(TokenUserSid(broker_process_token.value).c_str(), L"S-1-5-18") != 0)
        throw std::runtime_error("CreateAppContainerToken must run in the SYSTEM broker process");

    HANDLE unexpected_thread_token = nullptr;
    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &unexpected_thread_token)) {
        CloseHandle(unexpected_thread_token);
        throw std::runtime_error(
            "SYSTEM broker is unexpectedly impersonating while creating the AppContainer token");
    }
    const DWORD thread_token_error = GetLastError();
    if (thread_token_error != ERROR_NO_TOKEN)
        throw std::runtime_error(
            "OpenThreadToken(SYSTEM broker caller-context check) failed;win32=" +
            std::to_string(thread_token_error));

    // The helper's ABI takes a mutable pointer. Pass a local copy so the
    // caller's authenticated capability description remains unchanged.
    SECURITY_CAPABILITIES api_security = security;
    HANDLE raw_appcontainer_token = nullptr;
    SetLastError(ERROR_SUCCESS);
    const BOOL appcontainer_created = create_appcontainer_token(
        source_token, &api_security, &raw_appcontainer_token);
    const DWORD appcontainer_create_error =
        appcontainer_created ? ERROR_SUCCESS : GetLastError();
    Handle appcontainer_primary_token;
    appcontainer_primary_token.value = raw_appcontainer_token;
    if (!appcontainer_created || !appcontainer_primary_token.value)
        throw std::runtime_error(
            "CreateAppContainerToken(SYSTEM broker; restricted LocalService source) failed;win32=" +
            std::to_string(appcontainer_create_error));

    TOKEN_TYPE appcontainer_type = TokenImpersonation;
    DWORD appcontainer_type_bytes = 0;
    Check(GetTokenInformation(appcontainer_primary_token.value, TokenType, &appcontainer_type,
        sizeof(appcontainer_type), &appcontainer_type_bytes),
        "GetTokenInformation(CreateAppContainerToken TokenType)");
    if (appcontainer_type_bytes != sizeof(appcontainer_type) ||
        appcontainer_type != TokenPrimary)
        throw std::runtime_error("CreateAppContainerToken did not return a primary token");

    DWORD is_appcontainer = 0;
    Check(GetTokenInformation(appcontainer_primary_token.value, TokenIsAppContainer,
        &is_appcontainer, sizeof(is_appcontainer), &appcontainer_type_bytes),
        "GetTokenInformation(CreateAppContainerToken TokenIsAppContainer)");
    if (appcontainer_type_bytes != sizeof(is_appcontainer) || is_appcontainer != 1)
        throw std::runtime_error("CreateAppContainerToken did not return an AppContainer token");

    const auto appcontainer_sid_buffer =
        TokenBuffer(appcontainer_primary_token.value, TokenAppContainerSid);
    if (appcontainer_sid_buffer.size() < sizeof(TOKEN_APPCONTAINER_INFORMATION))
        throw std::runtime_error("CreateAppContainerToken returned a truncated package SID");
    const auto* appcontainer_information =
        reinterpret_cast<const TOKEN_APPCONTAINER_INFORMATION*>(
            appcontainer_sid_buffer.data());
    if (!appcontainer_information->TokenAppContainer ||
        _wcsicmp(SidText(appcontainer_information->TokenAppContainer).c_str(),
            SidText(security.AppContainerSid).c_str()) != 0)
        throw std::runtime_error(
            "CreateAppContainerToken returned an unexpected AppContainer package SID");
    AppendReport(L"system-broker-production-worker-token=create-appcontainer-token;caller=LocalSystem;source=restricted-LocalService;security-capabilities=provided;token=primary-appcontainer");

    // The explicit resource-handle grant proof is a broker-lifetime invariant,
    // not a per-request operation. The broker now launches multiple Workers
    // while testing connection recovery, so repeat execution would create
    // duplicate proof records and reuse fixed canary paths. Run it once against
    // the first verified AppContainer token; a failure remains fatal.
    static bool resource_handle_probe_completed = false;
    if (!resource_handle_probe_completed) {
        RunBrokeredResourceHandleProbe(
            appcontainer_primary_token.value, source_token, package_sid);
        resource_handle_probe_completed = true;
    }

    SIZE_T attribute_bytes = 0;
    SetLastError(ERROR_SUCCESS);
    if (InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_bytes) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || attribute_bytes == 0)
        throw std::runtime_error("InitializeProcThreadAttributeList(Worker sizing) failed;win32=" +
            std::to_string(GetLastError()));
    AttributeList worker_attributes;
    worker_attributes.value = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
        HeapAlloc(GetProcessHeap(), 0, attribute_bytes));
    if (!worker_attributes.value)
        throw std::runtime_error("HeapAlloc(Worker process attributes) failed");
    Check(InitializeProcThreadAttributeList(worker_attributes.value, 1, 0,
        &attribute_bytes), "InitializeProcThreadAttributeList(Worker)");
    HANDLE inherited_handles[] = {
        child_stdin_read.value, child_stdout_write.value, child_stderr.value
    };
    Check(UpdateProcThreadAttribute(worker_attributes.value, 0,
        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited_handles,
        sizeof(inherited_handles), nullptr, nullptr),
        "UpdateProcThreadAttribute(Worker explicit handle list)");

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = child_stdin_read.value;
    startup.StartupInfo.hStdOutput = child_stdout_write.value;
    startup.StartupInfo.hStdError = child_stderr.value;
    startup.StartupInfo.lpDesktop = const_cast<LPWSTR>(g_desktop_path.c_str());
    startup.lpAttributeList = worker_attributes.value;
    const std::wstring command = L"\"" + g_worker_path + L"\"";
    const std::wstring owner_crash_command = L"\"" + g_worker_path +
        L"\" --test-hold-open-after-response \"" + worker_ready_marker_path + L"\"";
    std::vector<wchar_t> mutable_command(owner_crash_command.begin(), owner_crash_command.end());
    mutable_command.push_back(L'\0');

    // Diagnostic control: launch the exact same Worker image with the same
    // source token, AppContainer package, desktop and working directory, but
    // without inherited stdio handles or HANDLE_LIST. Keep it suspended,
    // place it in a kill-on-close Job Object, and terminate it before resume.
    // This isolates whether explicit stdio-handle inheritance is responsible
    // for the ERROR_FILE_NOT_FOUND from the full Worker launch below.
    SIZE_T diagnostic_attribute_bytes = 0;
    SetLastError(ERROR_SUCCESS);
    if (InitializeProcThreadAttributeList(nullptr, 1, 0, &diagnostic_attribute_bytes) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || diagnostic_attribute_bytes == 0)
        throw std::runtime_error("InitializeProcThreadAttributeList(Worker no-handle diagnostic sizing) failed;win32=" +
            std::to_string(GetLastError()));
    AttributeList diagnostic_attributes;
    diagnostic_attributes.value = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
        HeapAlloc(GetProcessHeap(), 0, diagnostic_attribute_bytes));
    if (!diagnostic_attributes.value)
        throw std::runtime_error("HeapAlloc(Worker no-handle diagnostic attributes) failed");
    Check(InitializeProcThreadAttributeList(diagnostic_attributes.value, 1, 0,
        &diagnostic_attribute_bytes), "InitializeProcThreadAttributeList(Worker no-handle diagnostic)");
    Check(UpdateProcThreadAttribute(diagnostic_attributes.value, 0,
        PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
        const_cast<SECURITY_CAPABILITIES*>(&security), sizeof(security),
        nullptr, nullptr), "UpdateProcThreadAttribute(Worker no-handle SECURITY_CAPABILITIES)");
    STARTUPINFOEXW diagnostic_startup{};
    diagnostic_startup.StartupInfo.cb = sizeof(diagnostic_startup);
    diagnostic_startup.StartupInfo.lpDesktop = const_cast<LPWSTR>(g_desktop_path.c_str());
    diagnostic_startup.lpAttributeList = diagnostic_attributes.value;
    std::vector<wchar_t> diagnostic_command(command.begin(), command.end());
    diagnostic_command.push_back(L'\0');
    PROCESS_INFORMATION diagnostic_information{};
    SetLastError(ERROR_SUCCESS);
    // Match the documented AppContainer launch form: let Windows derive
    // the image from the quoted absolute executable path in the command line.
// The preceding #280 control used a non-null lpApplicationName and failed
    // with ERROR_FILE_NOT_FOUND despite the staged image existing.
    const BOOL diagnostic_created = CreateProcessAsUserW(source_token,
        nullptr, diagnostic_command.data(), nullptr, nullptr, FALSE,
        CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
        g_staging_root.c_str(), &diagnostic_startup.StartupInfo,
        &diagnostic_information);
    const DWORD diagnostic_error = diagnostic_created ? ERROR_SUCCESS : GetLastError();
    if (diagnostic_created) {
        ChildProcess diagnostic_process;
        diagnostic_process.value = diagnostic_information.hProcess;
        Handle diagnostic_thread;
        diagnostic_thread.value = diagnostic_information.hThread;
        Handle diagnostic_job;
        diagnostic_job.value = CreateJobObjectW(nullptr, nullptr);
        Check(diagnostic_job.value != nullptr, "CreateJobObjectW(Worker no-handle diagnostic)");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION diagnostic_limits{};
        diagnostic_limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        Check(SetInformationJobObject(diagnostic_job.value, JobObjectExtendedLimitInformation,
            &diagnostic_limits, sizeof(diagnostic_limits)),
            "SetInformationJobObject(Worker no-handle diagnostic)");
        Check(AssignProcessToJobObject(diagnostic_job.value, diagnostic_process.value),
            "AssignProcessToJobObject(Worker no-handle diagnostic)");
        BOOL diagnostic_in_job = FALSE;
        Check(IsProcessInJob(diagnostic_process.value, diagnostic_job.value, &diagnostic_in_job),
            "IsProcessInJob(Worker no-handle diagnostic)");
        if (!diagnostic_in_job)
            throw std::runtime_error("Worker no-handle diagnostic escaped its Job Object");
        Check(TerminateProcess(diagnostic_process.value, ERROR_PROCESS_ABORTED),
            "TerminateProcess(Worker no-handle diagnostic before resume)");
        if (WaitForSingleObject(diagnostic_process.value, 5000) != WAIT_OBJECT_0)
            throw std::runtime_error("Worker no-handle diagnostic did not terminate before resume");
        diagnostic_process.completed = true;
        AppendReport(L"system-broker-worker-no-inherited-handles=created-suspended;application-name=null;job-contained=1;terminated-before-resume=1");
    } else {
        AppendReport(L"system-broker-worker-no-inherited-handles=failed;application-name=null;win32=" +
            std::to_wstring(diagnostic_error));
    }

    // Diagnostic control: test whether Windows can load this exact staged
    // Rust executable under the same restricted LocalService primary token
    // when no AppContainer SECURITY_CAPABILITIES attribute is requested.
    // The process remains suspended, is Job-contained, and is terminated
    // before resume; this does not run the Worker outside its AppContainer.
    STARTUPINFOW baseline_startup{};
    baseline_startup.cb = sizeof(baseline_startup);
    baseline_startup.lpDesktop = const_cast<LPWSTR>(g_desktop_path.c_str());
    std::vector<wchar_t> baseline_command(command.begin(), command.end());
    baseline_command.push_back(L'\0');
    PROCESS_INFORMATION baseline_information{};
    SetLastError(ERROR_SUCCESS);
    const BOOL baseline_created = CreateProcessAsUserW(source_token,
        g_worker_path.c_str(), baseline_command.data(), nullptr, nullptr, FALSE,
        CREATE_SUSPENDED, nullptr, g_staging_root.c_str(),
        &baseline_startup, &baseline_information);
    const DWORD baseline_error = baseline_created ? ERROR_SUCCESS : GetLastError();
    if (baseline_created) {
        ChildProcess baseline_process;
        baseline_process.value = baseline_information.hProcess;
        Handle baseline_thread;
        baseline_thread.value = baseline_information.hThread;
        Handle baseline_job;
        baseline_job.value = CreateJobObjectW(nullptr, nullptr);
        Check(baseline_job.value != nullptr, "CreateJobObjectW(Worker non-AppContainer baseline)");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION baseline_limits{};
        baseline_limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        Check(SetInformationJobObject(baseline_job.value, JobObjectExtendedLimitInformation,
            &baseline_limits, sizeof(baseline_limits)),
            "SetInformationJobObject(Worker non-AppContainer baseline)");
        Check(AssignProcessToJobObject(baseline_job.value, baseline_process.value),
            "AssignProcessToJobObject(Worker non-AppContainer baseline)");
        BOOL baseline_in_job = FALSE;
        Check(IsProcessInJob(baseline_process.value, baseline_job.value, &baseline_in_job),
            "IsProcessInJob(Worker non-AppContainer baseline)");
        if (!baseline_in_job)
            throw std::runtime_error("Worker non-AppContainer baseline escaped its Job Object");
        Check(TerminateProcess(baseline_process.value, ERROR_PROCESS_ABORTED),
            "TerminateProcess(Worker non-AppContainer baseline before resume)");
        if (WaitForSingleObject(baseline_process.value, 5000) != WAIT_OBJECT_0)
            throw std::runtime_error("Worker non-AppContainer baseline did not terminate before resume");
        baseline_process.completed = true;
        AppendReport(L"system-broker-worker-non-appcontainer-baseline=created-suspended;job-contained=1;terminated-before-resume=1");
    } else {
        AppendReport(L"system-broker-worker-non-appcontainer-baseline=failed;win32=" +
            std::to_wstring(baseline_error));
    }

    // Diagnostic control: use the same restricted source token and the same
    // SECURITY_CAPABILITIES attribute, but launch the already-proven native
    // AppContainer fixture instead of the Rust Worker. This separates an
    // AppContainer-token creation failure from a Rust-image-specific issue.
    // Keep the process suspended, Job-contained, and terminate before resume.
    SIZE_T fixture_attribute_bytes = 0;
    SetLastError(ERROR_SUCCESS);
    if (InitializeProcThreadAttributeList(nullptr, 1, 0, &fixture_attribute_bytes) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || fixture_attribute_bytes == 0)
        throw std::runtime_error("InitializeProcThreadAttributeList(Worker fixture control sizing) failed;win32=" +
            std::to_string(GetLastError()));
    AttributeList fixture_attributes;
    fixture_attributes.value = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
        HeapAlloc(GetProcessHeap(), 0, fixture_attribute_bytes));
    if (!fixture_attributes.value)
        throw std::runtime_error("HeapAlloc(Worker fixture control attributes) failed");
    Check(InitializeProcThreadAttributeList(fixture_attributes.value, 1, 0,
        &fixture_attribute_bytes), "InitializeProcThreadAttributeList(Worker fixture control)");
    Check(UpdateProcThreadAttribute(fixture_attributes.value, 0,
        PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
        const_cast<SECURITY_CAPABILITIES*>(&security), sizeof(security),
        nullptr, nullptr), "UpdateProcThreadAttribute(Worker fixture SECURITY_CAPABILITIES)");
    STARTUPINFOEXW fixture_startup{};
    fixture_startup.StartupInfo.cb = sizeof(fixture_startup);
    fixture_startup.StartupInfo.lpDesktop = const_cast<LPWSTR>(g_desktop_path.c_str());
    fixture_startup.lpAttributeList = fixture_attributes.value;
    const std::wstring fixture_command = L"\"" + g_fixture_path + L"\"";
    std::vector<wchar_t> mutable_fixture_command(fixture_command.begin(), fixture_command.end());
    mutable_fixture_command.push_back(L'\0');
    PROCESS_INFORMATION fixture_information{};
    SetLastError(ERROR_SUCCESS);
    const BOOL fixture_created = CreateProcessAsUserW(source_token, g_fixture_path.c_str(),
        mutable_fixture_command.data(), nullptr, nullptr, FALSE,
        CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
        g_staging_root.c_str(), &fixture_startup.StartupInfo, &fixture_information);
    const DWORD fixture_error = fixture_created ? ERROR_SUCCESS : GetLastError();
    if (fixture_created) {
        ChildProcess fixture_process;
        fixture_process.value = fixture_information.hProcess;
        Handle fixture_thread;
        fixture_thread.value = fixture_information.hThread;
        Handle fixture_job;
        fixture_job.value = CreateJobObjectW(nullptr, nullptr);
        Check(fixture_job.value != nullptr, "CreateJobObjectW(Worker fixture control)");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION fixture_limits{};
        fixture_limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        Check(SetInformationJobObject(fixture_job.value, JobObjectExtendedLimitInformation,
            &fixture_limits, sizeof(fixture_limits)),
            "SetInformationJobObject(Worker fixture control)");
        Check(AssignProcessToJobObject(fixture_job.value, fixture_process.value),
            "AssignProcessToJobObject(Worker fixture control)");
        BOOL fixture_in_job = FALSE;
        Check(IsProcessInJob(fixture_process.value, fixture_job.value, &fixture_in_job),
            "IsProcessInJob(Worker fixture control)");
        if (!fixture_in_job)
            throw std::runtime_error("Worker fixture control escaped its Job Object");
        Check(TerminateProcess(fixture_process.value, ERROR_PROCESS_ABORTED),
            "TerminateProcess(Worker fixture control before resume)");
        if (WaitForSingleObject(fixture_process.value, 5000) != WAIT_OBJECT_0)
            throw std::runtime_error("Worker fixture control did not terminate before resume");
        fixture_process.completed = true;
        AppendReport(L"system-broker-worker-appcontainer-fixture-control=created-suspended;job-contained=1;terminated-before-resume=1");
    } else {
        AppendReport(L"system-broker-worker-appcontainer-fixture-control=failed;win32=" +
            std::to_wstring(fixture_error));
    }

    // Diagnostic-only control: construct the same AppContainer token through
    // NtCreateLowBoxToken, then launch the fixture without a
    // PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES attribute. Keep the child
    // suspended, verify its token and Job Object membership, then terminate it.
    // This distinguishes token creation from the attribute-based launch path;
    // it does not replace or relax the production Worker launch.
    {
        using NtCreateLowBoxTokenWorkerDiagnostic = LONG (NTAPI*)(
            PHANDLE, HANDLE, ACCESS_MASK, PVOID, PSID, ULONG,
            PSID_AND_ATTRIBUTES, ULONG, PHANDLE);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        auto nt_create_lowbox = ntdll
            ? reinterpret_cast<NtCreateLowBoxTokenWorkerDiagnostic>(
                GetProcAddress(ntdll, "NtCreateLowBoxToken"))
            : nullptr;
        std::wstring result = L"system-broker-worker-native-lowbox-control=";
        if (!nt_create_lowbox) {
            result += L"unavailable";
        } else {
            Handle delegation_token;
            const BOOL duplicated = DuplicateTokenEx(source_token,
                TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityDelegation,
                TokenImpersonation, &delegation_token.value);
            if (!duplicated) {
                result += L"delegation-duplicate-failed;win32=" +
                    std::to_wstring(GetLastError());
            } else {
                HANDLE raw_lowbox = nullptr;
                LONG status = static_cast<LONG>(0xC0000001L);
                BOOL impersonated = ImpersonateLoggedOnUser(delegation_token.value);
                DWORD impersonate_error = impersonated ? ERROR_SUCCESS : GetLastError();
                if (impersonated) {
                    status = nt_create_lowbox(&raw_lowbox, source_token,
                        TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
                        nullptr, security.AppContainerSid, security.CapabilityCount,
                        security.Capabilities, 0, nullptr);
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (!reverted) {
                        if (raw_lowbox) CloseHandle(raw_lowbox);
                        throw std::runtime_error(
                            "RevertToSelf after native LowBox Worker diagnostic failed;win32=" +
                            std::to_string(revert_error));
                    }
                }
                if (!impersonated) {
                    result += L"impersonation-failed;win32=" +
                        std::to_wstring(impersonate_error);
                } else {
                    std::wstringstream status_text;
                    status_text << L"ntstatus=0x" << std::hex
                        << static_cast<unsigned long>(status);
                    result += status_text.str();
                    if (status < 0 || !raw_lowbox) {
                        result += L";token-create-failed";
                    } else {
                        Handle lowbox_token;
                        lowbox_token.value = raw_lowbox;
                        TOKEN_TYPE lowbox_type = TokenImpersonation;
                        DWORD returned = 0;
                        if (!GetTokenInformation(lowbox_token.value, TokenType,
                                &lowbox_type, sizeof(lowbox_type), &returned) ||
                            returned != sizeof(lowbox_type) || lowbox_type != TokenPrimary) {
                            result += L";token-not-primary";
                        } else {
                            STARTUPINFOW lowbox_startup{};
                            lowbox_startup.cb = sizeof(lowbox_startup);
                            lowbox_startup.lpDesktop =
                                const_cast<LPWSTR>(g_desktop_path.c_str());
                            PROCESS_INFORMATION lowbox_information{};
                            const BOOL created = CreateProcessAsUserW(
                                lowbox_token.value, g_fixture_path.c_str(),
                                mutable_fixture_command.data(), nullptr, nullptr, FALSE,
                                CREATE_SUSPENDED, nullptr, g_staging_root.c_str(),
                                &lowbox_startup, &lowbox_information);
                            const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
                            result += L";launch=" +
                                std::wstring(created ? L"created-suspended" : L"failed") +
                                L";launch-win32=" + std::to_wstring(create_error);
                            if (created) {
                                ChildProcess lowbox_process;
                                lowbox_process.value = lowbox_information.hProcess;
                                Handle lowbox_thread;
                                lowbox_thread.value = lowbox_information.hThread;
                                VerifyChildToken(lowbox_process.value, source_token,
                                    security.AppContainerSid);
                                Handle lowbox_job;
                                lowbox_job.value = CreateJobObjectW(nullptr, nullptr);
                                Check(lowbox_job.value != nullptr,
                                    "CreateJobObjectW(native LowBox Worker control)");
                                JOBOBJECT_EXTENDED_LIMIT_INFORMATION lowbox_limits{};
                                lowbox_limits.BasicLimitInformation.LimitFlags =
                                    JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                                Check(SetInformationJobObject(lowbox_job.value,
                                    JobObjectExtendedLimitInformation, &lowbox_limits,
                                    sizeof(lowbox_limits)),
                                    "SetInformationJobObject(native LowBox Worker control)");
                                Check(AssignProcessToJobObject(lowbox_job.value,
                                    lowbox_process.value),
                                    "AssignProcessToJobObject(native LowBox Worker control)");
                                BOOL in_job = FALSE;
                                Check(IsProcessInJob(lowbox_process.value,
                                    lowbox_job.value, &in_job),
                                    "IsProcessInJob(native LowBox Worker control)");
                                if (!in_job)
                                    throw std::runtime_error(
                                        "native LowBox Worker control escaped its Job Object");
                                Check(TerminateProcess(lowbox_process.value,
                                    ERROR_PROCESS_ABORTED),
                                    "TerminateProcess(native LowBox Worker control before resume)");
                                if (WaitForSingleObject(lowbox_process.value, 5000) != WAIT_OBJECT_0)
                                    throw std::runtime_error(
                                        "native LowBox Worker control did not terminate before resume");
                                lowbox_process.completed = true;
                                result += L";fixture-child-token-verified=1;fixture-job-contained=1;fixture-terminated-before-resume=1";
                            }

                            // Use the same native LowBox token to test the actual
                            // staged Rust Worker image, but without the
                            // SECURITY_CAPABILITIES attribute or inherited handles.
                            // Keep it suspended and Job-contained, then terminate it.
                            std::vector<wchar_t> native_worker_command(command.begin(), command.end());
                            native_worker_command.push_back(L'\0');
                            PROCESS_INFORMATION native_worker_information{};
                            SetLastError(ERROR_SUCCESS);
                            const BOOL native_worker_created = CreateProcessAsUserW(
                                lowbox_token.value, g_worker_path.c_str(),
                                native_worker_command.data(), nullptr, nullptr, FALSE,
                                CREATE_SUSPENDED, nullptr, g_staging_root.c_str(),
                                &lowbox_startup, &native_worker_information);
                            const DWORD native_worker_error = native_worker_created
                                ? ERROR_SUCCESS : GetLastError();
                            result += L";worker-launch=" +
                                std::wstring(native_worker_created
                                    ? L"created-suspended" : L"failed") +
                                L";worker-launch-win32=" + std::to_wstring(native_worker_error);
                            if (native_worker_created) {
                                ChildProcess native_worker_process;
                                native_worker_process.value = native_worker_information.hProcess;
                                Handle native_worker_thread;
                                native_worker_thread.value = native_worker_information.hThread;
                                VerifyChildToken(native_worker_process.value, source_token,
                                    security.AppContainerSid);
                                Handle native_worker_job;
                                native_worker_job.value = CreateJobObjectW(nullptr, nullptr);
                                Check(native_worker_job.value != nullptr,
                                    "CreateJobObjectW(native LowBox Worker image control)");
                                JOBOBJECT_EXTENDED_LIMIT_INFORMATION native_worker_limits{};
                                native_worker_limits.BasicLimitInformation.LimitFlags =
                                    JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                                Check(SetInformationJobObject(native_worker_job.value,
                                    JobObjectExtendedLimitInformation, &native_worker_limits,
                                    sizeof(native_worker_limits)),
                                    "SetInformationJobObject(native LowBox Worker image control)");
                                Check(AssignProcessToJobObject(native_worker_job.value,
                                    native_worker_process.value),
                                    "AssignProcessToJobObject(native LowBox Worker image control)");
                                BOOL native_worker_in_job = FALSE;
                                Check(IsProcessInJob(native_worker_process.value,
                                    native_worker_job.value, &native_worker_in_job),
                                    "IsProcessInJob(native LowBox Worker image control)");
                                if (!native_worker_in_job)
                                    throw std::runtime_error(
                                        "native LowBox Worker image escaped its Job Object");
                                Check(TerminateProcess(native_worker_process.value,
                                    ERROR_PROCESS_ABORTED),
                                    "TerminateProcess(native LowBox Worker image before resume)");
                                if (WaitForSingleObject(native_worker_process.value, 5000) != WAIT_OBJECT_0)
                                    throw std::runtime_error(
                                        "native LowBox Worker image did not terminate before resume");
                                native_worker_process.completed = true;
                                result += L";worker-child-token-verified=1;worker-job-contained=1;worker-terminated-before-resume=1";

                                // Isolate explicit stdio-handle inheritance using the
                                // already-created native LowBox token. Match the real
                                // Worker's three-handle allow-list and STARTF_USESTDHANDLES,
                                // but do not request SECURITY_CAPABILITIES because the
                                // primary token is already an AppContainer. Keep the
                                // process suspended, verify its token and Job containment,
                                // then terminate it before resume.
                                SIZE_T native_io_attribute_bytes = 0;
                                SetLastError(ERROR_SUCCESS);
                                if (InitializeProcThreadAttributeList(nullptr, 1, 0,
                                        &native_io_attribute_bytes) ||
                                    GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
                                    native_io_attribute_bytes == 0)
                                    throw std::runtime_error(
                                        "InitializeProcThreadAttributeList(native LowBox Worker IO sizing) failed;win32=" +
                                        std::to_string(GetLastError()));
                                AttributeList native_io_attributes;
                                native_io_attributes.value = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
                                    HeapAlloc(GetProcessHeap(), 0, native_io_attribute_bytes));
                                if (!native_io_attributes.value)
                                    throw std::runtime_error(
                                        "HeapAlloc(native LowBox Worker IO attributes) failed");
                                Check(InitializeProcThreadAttributeList(
                                    native_io_attributes.value, 1, 0, &native_io_attribute_bytes),
                                    "InitializeProcThreadAttributeList(native LowBox Worker IO)");
                                Check(UpdateProcThreadAttribute(native_io_attributes.value, 0,
                                    PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited_handles,
                                    sizeof(inherited_handles), nullptr, nullptr),
                                    "UpdateProcThreadAttribute(native LowBox Worker IO handle list)");
                                STARTUPINFOEXW native_io_startup{};
                                native_io_startup.StartupInfo.cb = sizeof(native_io_startup);
                                native_io_startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
                                native_io_startup.StartupInfo.hStdInput = child_stdin_read.value;
                                native_io_startup.StartupInfo.hStdOutput = child_stdout_write.value;
                                native_io_startup.StartupInfo.hStdError = child_stderr.value;
                                native_io_startup.StartupInfo.lpDesktop =
                                    const_cast<LPWSTR>(g_desktop_path.c_str());
                                native_io_startup.lpAttributeList = native_io_attributes.value;
                                std::vector<wchar_t> native_io_command(command.begin(), command.end());
                                native_io_command.push_back(L'\0');
                                PROCESS_INFORMATION native_io_information{};
                                SetLastError(ERROR_SUCCESS);
                                const BOOL native_io_created = CreateProcessAsUserW(
                                    lowbox_token.value, g_worker_path.c_str(),
                                    native_io_command.data(), nullptr, nullptr, TRUE,
                                    CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                                    g_staging_root.c_str(), &native_io_startup.StartupInfo,
                                    &native_io_information);
                                const DWORD native_io_error = native_io_created
                                    ? ERROR_SUCCESS : GetLastError();
                                result += L";worker-io-handle-list-launch=" +
                                    std::wstring(native_io_created
                                        ? L"created-suspended" : L"failed") +
                                    L";worker-io-handle-list-win32=" +
                                    std::to_wstring(native_io_error);
                                if (native_io_created) {
                                    ChildProcess native_io_process;
                                    native_io_process.value = native_io_information.hProcess;
                                    Handle native_io_thread;
                                    native_io_thread.value = native_io_information.hThread;
                                    VerifyChildToken(native_io_process.value, source_token,
                                        security.AppContainerSid);
                                    Handle native_io_job;
                                    native_io_job.value = CreateJobObjectW(nullptr, nullptr);
                                    Check(native_io_job.value != nullptr,
                                        "CreateJobObjectW(native LowBox Worker IO control)");
                                    JOBOBJECT_EXTENDED_LIMIT_INFORMATION native_io_limits{};
                                    native_io_limits.BasicLimitInformation.LimitFlags =
                                        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                                    Check(SetInformationJobObject(native_io_job.value,
                                        JobObjectExtendedLimitInformation, &native_io_limits,
                                        sizeof(native_io_limits)),
                                        "SetInformationJobObject(native LowBox Worker IO control)");
                                    Check(AssignProcessToJobObject(native_io_job.value,
                                        native_io_process.value),
                                        "AssignProcessToJobObject(native LowBox Worker IO control)");
                                    BOOL native_io_in_job = FALSE;
                                    Check(IsProcessInJob(native_io_process.value,
                                        native_io_job.value, &native_io_in_job),
                                        "IsProcessInJob(native LowBox Worker IO control)");
                                    if (!native_io_in_job)
                                        throw std::runtime_error(
                                            "native LowBox Worker IO control escaped its Job Object");
                                    Check(TerminateProcess(native_io_process.value,
                                        ERROR_PROCESS_ABORTED),
                                        "TerminateProcess(native LowBox Worker IO before resume)");
                                    if (WaitForSingleObject(native_io_process.value, 5000) != WAIT_OBJECT_0)
                                        throw std::runtime_error(
                                            "native LowBox Worker IO control did not terminate before resume");
                                    native_io_process.completed = true;

                                    result += L";worker-io-child-token-verified=1;worker-io-job-contained=1;worker-io-terminated-before-resume=1";

                                    // End-to-end diagnostic: launch the actual Worker
                                    // with the native LowBox token and a separate,
                                    // exact three-handle stdio allow-list. Unlike the
                                    // preceding suspended controls, this one resumes
                                    // the Worker and completes the bounded request /
                                    // response exchange. Separate pipes ensure this
                                    // diagnostic cannot consume the production launch's
                                    // handles if that launch later becomes viable.
                                    SECURITY_ATTRIBUTES e2e_pipe_security{};
                                    e2e_pipe_security.nLength = sizeof(e2e_pipe_security);
                                    e2e_pipe_security.bInheritHandle = TRUE;
                                    Handle e2e_stdin_read, e2e_stdin_write;
                                    Handle e2e_stdout_read, e2e_stdout_write;
                                    Check(CreatePipe(&e2e_stdin_read.value,
                                        &e2e_stdin_write.value, &e2e_pipe_security, 0),
                                        "CreatePipe(native LowBox Worker e2e stdin)");
                                    Check(CreatePipe(&e2e_stdout_read.value,
                                        &e2e_stdout_write.value, &e2e_pipe_security, 0),
                                        "CreatePipe(native LowBox Worker e2e stdout)");
                                    Check(SetHandleInformation(e2e_stdin_write.value,
                                        HANDLE_FLAG_INHERIT, 0),
                                        "SetHandleInformation(native LowBox Worker e2e parent stdin)");
                                    Check(SetHandleInformation(e2e_stdout_read.value,
                                        HANDLE_FLAG_INHERIT, 0),
                                        "SetHandleInformation(native LowBox Worker e2e parent stdout)");
                                    Handle e2e_stderr;
                                    e2e_stderr.value = CreateFileW(L"NUL", GENERIC_WRITE,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                                        &e2e_pipe_security, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
                                    Check(e2e_stderr.value != INVALID_HANDLE_VALUE,
                                        "CreateFileW(native LowBox Worker e2e stderr NUL)");
                                    HANDLE e2e_inherited_handles[] = {
                                        e2e_stdin_read.value, e2e_stdout_write.value,
                                        e2e_stderr.value
                                    };
                                    SIZE_T e2e_attribute_bytes = 0;
                                    SetLastError(ERROR_SUCCESS);
                                    if (InitializeProcThreadAttributeList(nullptr, 1, 0,
                                            &e2e_attribute_bytes) ||
                                        GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
                                        e2e_attribute_bytes == 0)
                                        throw std::runtime_error(
                                            "InitializeProcThreadAttributeList(native LowBox Worker e2e sizing) failed;win32=" +
                                            std::to_string(GetLastError()));
                                    AttributeList e2e_attributes;
                                    e2e_attributes.value = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
                                        HeapAlloc(GetProcessHeap(), 0, e2e_attribute_bytes));
                                    if (!e2e_attributes.value)
                                        throw std::runtime_error(
                                            "HeapAlloc(native LowBox Worker e2e attributes) failed");
                                    Check(InitializeProcThreadAttributeList(e2e_attributes.value,
                                        1, 0, &e2e_attribute_bytes),
                                        "InitializeProcThreadAttributeList(native LowBox Worker e2e)");
                                    Check(UpdateProcThreadAttribute(e2e_attributes.value, 0,
                                        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, e2e_inherited_handles,
                                        sizeof(e2e_inherited_handles), nullptr, nullptr),
                                        "UpdateProcThreadAttribute(native LowBox Worker e2e handle list)");
                                    STARTUPINFOEXW e2e_startup{};
                                    e2e_startup.StartupInfo.cb = sizeof(e2e_startup);
                                    e2e_startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
                                    e2e_startup.StartupInfo.hStdInput = e2e_stdin_read.value;
                                    e2e_startup.StartupInfo.hStdOutput = e2e_stdout_write.value;
                                    e2e_startup.StartupInfo.hStdError = e2e_stderr.value;
                                    e2e_startup.StartupInfo.lpDesktop =
                                        const_cast<LPWSTR>(g_desktop_path.c_str());
                                    e2e_startup.lpAttributeList = e2e_attributes.value;
                                    std::vector<wchar_t> e2e_command(command.begin(), command.end());
                                    e2e_command.push_back(L'\0');
                                    PROCESS_INFORMATION e2e_information{};
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL e2e_created = CreateProcessAsUserW(
                                        lowbox_token.value, g_worker_path.c_str(),
                                        e2e_command.data(), nullptr, nullptr, TRUE,
                                        CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT |
                                            CREATE_NO_WINDOW,
                                        nullptr, g_staging_root.c_str(),
                                        &e2e_startup.StartupInfo, &e2e_information);
                                    const DWORD e2e_create_error = e2e_created
                                        ? ERROR_SUCCESS : GetLastError();
                                    result += L";worker-lowbox-stdio-e2e-launch=" +
                                        std::wstring(e2e_created ? L"created-suspended" : L"failed") +
                                        L";worker-lowbox-stdio-e2e-win32=" +
                                        std::to_wstring(e2e_create_error);
                                    if (e2e_created) {
                                        ChildProcess e2e_process;
                                        e2e_process.value = e2e_information.hProcess;
                                        Handle e2e_thread;
                                        e2e_thread.value = e2e_information.hThread;
                                        Check(CloseHandle(e2e_stdin_read.value),
                                            "CloseHandle(native LowBox Worker e2e parent stdin read)");
                                        e2e_stdin_read.value = nullptr;
                                        Check(CloseHandle(e2e_stdout_write.value),
                                            "CloseHandle(native LowBox Worker e2e parent stdout write)");
                                        e2e_stdout_write.value = nullptr;
                                        Check(CloseHandle(e2e_stderr.value),
                                            "CloseHandle(native LowBox Worker e2e parent stderr)");
                                        e2e_stderr.value = nullptr;
                                        VerifyChildToken(e2e_process.value, source_token,
                                            security.AppContainerSid);
                                        Handle e2e_job;
                                        e2e_job.value = CreateJobObjectW(nullptr, nullptr);
                                        Check(e2e_job.value != nullptr,
                                            "CreateJobObjectW(native LowBox Worker e2e)");
                                        JOBOBJECT_EXTENDED_LIMIT_INFORMATION e2e_limits{};
                                        e2e_limits.BasicLimitInformation.LimitFlags =
                                            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                                        Check(SetInformationJobObject(e2e_job.value,
                                            JobObjectExtendedLimitInformation, &e2e_limits,
                                            sizeof(e2e_limits)),
                                            "SetInformationJobObject(native LowBox Worker e2e)");
                                        Check(AssignProcessToJobObject(e2e_job.value,
                                            e2e_process.value),
                                            "AssignProcessToJobObject(native LowBox Worker e2e)");
                                        BOOL e2e_in_job = FALSE;
                                        Check(IsProcessInJob(e2e_process.value, e2e_job.value,
                                            &e2e_in_job),
                                            "IsProcessInJob(native LowBox Worker e2e)");
                                        if (!e2e_in_job)
                                            throw std::runtime_error(
                                                "native LowBox Worker e2e escaped its Job Object");
                                        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION e2e_before_resume{};
                                        Check(QueryInformationJobObject(e2e_job.value,
                                            JobObjectBasicAccountingInformation,
                                            &e2e_before_resume, sizeof(e2e_before_resume), nullptr),
                                            "QueryInformationJobObject(native LowBox Worker e2e before resume)");
                                        if (e2e_before_resume.ActiveProcesses != 1 ||
                                            e2e_before_resume.TotalProcesses != 1)
                                            throw std::runtime_error(
                                                "native LowBox Worker e2e Job Object membership is not exactly one process");
                                        if (ResumeThread(e2e_thread.value) ==
                                            static_cast<DWORD>(-1))
                                            throw std::runtime_error(
                                                "ResumeThread(native LowBox Worker e2e) failed;win32=" +
                                                std::to_string(GetLastError()));
                                        // The worker is now running but is blocked waiting for
                                        // stdin. Sample the Job Object during this window so a
                                        // short-lived startup descendant cannot disappear before
                                        // the post-exit PID query.
                                        std::wstring e2e_live_process_diagnostics =
                                            L"worker-lowbox-e2e-live-process-samples=begin";
                                        std::vector<DWORD> e2e_observed_pids;
                                        for (unsigned sample = 0; sample < 10; ++sample) {
                                            struct E2eLiveProcessIdList {
                                                DWORD NumberOfAssignedProcesses;
                                                DWORD NumberOfProcessIdsInList;
                                                ULONG_PTR ProcessIdList[64];
                                            } live_process_ids{};
                                            if (!QueryInformationJobObject(e2e_job.value,
                                                    JobObjectBasicProcessIdList,
                                                    &live_process_ids, sizeof(live_process_ids),
                                                    nullptr)) {
                                                e2e_live_process_diagnostics +=
                                                    L";sample-query-win32=" +
                                                    std::to_wstring(GetLastError());
                                                break;
                                            }
                                            e2e_live_process_diagnostics +=
                                                L";sample-" + std::to_wstring(sample) +
                                                L"-active-count=" +
                                                std::to_wstring(live_process_ids.NumberOfProcessIdsInList);
                                            for (DWORD pid_index = 0;
                                                pid_index < live_process_ids.NumberOfProcessIdsInList &&
                                                pid_index < 64; ++pid_index) {
                                                const DWORD active_pid = static_cast<DWORD>(
                                                    live_process_ids.ProcessIdList[pid_index]);
                                                if (std::find(e2e_observed_pids.begin(),
                                                        e2e_observed_pids.end(), active_pid) !=
                                                    e2e_observed_pids.end())
                                                    continue;
                                                e2e_observed_pids.push_back(active_pid);
                                                e2e_live_process_diagnostics +=
                                                    L";observed-pid=" + std::to_wstring(active_pid);
                                                Handle active_process;
                                                active_process.value = OpenProcess(
                                                    PROCESS_QUERY_LIMITED_INFORMATION, FALSE, active_pid);
                                                if (!active_process.value) {
                                                    e2e_live_process_diagnostics +=
                                                        L";observed-open-win32=" +
                                                        std::to_wstring(GetLastError());
                                                    continue;
                                                }
                                                BOOL observed_in_job = FALSE;
                                                if (IsProcessInJob(active_process.value,
                                                        e2e_job.value, &observed_in_job)) {
                                                    e2e_live_process_diagnostics +=
                                                        L";observed-in-job=" +
                                                        std::to_wstring(observed_in_job ? 1 : 0);
                                                } else {
                                                    e2e_live_process_diagnostics +=
                                                        L";observed-membership-win32=" +
                                                        std::to_wstring(GetLastError());
                                                }
                                                std::wstring observed_image(32768, L'\0');
                                                DWORD observed_image_length =
                                                    static_cast<DWORD>(observed_image.size());
                                                if (QueryFullProcessImageNameW(active_process.value,
                                                        0, observed_image.data(),
                                                        &observed_image_length)) {
                                                    observed_image.resize(observed_image_length);
                                                    e2e_live_process_diagnostics +=
                                                        L";observed-image=" + observed_image;
                                                } else {
                                                    e2e_live_process_diagnostics +=
                                                        L";observed-image-win32=" +
                                                        std::to_wstring(GetLastError());
                                                }
                                            }
                                            Sleep(10);
                                        }
                                        AppendReport(e2e_live_process_diagnostics);
                                        DWORD e2e_written = 0;
                                        Check(WriteFile(e2e_stdin_write.value, worker_request,
                                            static_cast<DWORD>(worker_request_bytes),
                                            &e2e_written, nullptr),
                                            "WriteFile(native LowBox Worker e2e request)");
                                        if (e2e_written != worker_request_bytes)
                                            throw std::runtime_error(
                                                "native LowBox Worker e2e request was partially written");
                                        Check(CloseHandle(e2e_stdin_write.value),
                                            "CloseHandle(native LowBox Worker e2e stdin EOF)");
                                        e2e_stdin_write.value = nullptr;
                                        std::vector<BYTE> e2e_response;
                                        const ULONGLONG e2e_deadline = GetTickCount64() + 5000;
                                        for (;;) {
                                            DWORD available = 0;
                                            if (!PeekNamedPipe(e2e_stdout_read.value, nullptr, 0,
                                                    nullptr, &available, nullptr)) {
                                                const DWORD pipe_error = GetLastError();
                                                if (pipe_error == ERROR_BROKEN_PIPE ||
                                                    pipe_error == ERROR_PIPE_NOT_CONNECTED)
                                                    break;
                                                throw std::runtime_error(
                                                    "PeekNamedPipe(native LowBox Worker e2e stdout) failed;win32=" +
                                                    std::to_string(pipe_error));
                                            }
                                            if (available != 0) {
                                                if (e2e_response.size() + available > 4 * 1024)
                                                    throw std::runtime_error(
                                                        "native LowBox Worker e2e response exceeded 4096 bytes");
                                                BYTE e2e_chunk[512]{};
                                                const DWORD e2e_requested = (std::min)(
                                                    available, static_cast<DWORD>(sizeof(e2e_chunk)));
                                                DWORD e2e_received = 0;
                                                Check(ReadFile(e2e_stdout_read.value, e2e_chunk,
                                                    e2e_requested, &e2e_received, nullptr),
                                                    "ReadFile(native LowBox Worker e2e stdout)");
                                                if (e2e_received == 0)
                                                    throw std::runtime_error(
                                                        "native LowBox Worker e2e stdout returned an empty read");
                                                e2e_response.insert(e2e_response.end(),
                                                    e2e_chunk, e2e_chunk + e2e_received);
                                                continue;
                                            }
                                            const DWORD e2e_state =
                                                WaitForSingleObject(e2e_process.value, 0);
                                            if (e2e_state == WAIT_OBJECT_0)
                                                break;
                                            if (e2e_state != WAIT_TIMEOUT)
                                                throw std::runtime_error(
                                                    "WaitForSingleObject(native LowBox Worker e2e) failed;win32=" +
                                                    std::to_string(GetLastError()));
                                            if (GetTickCount64() >= e2e_deadline)
                                                throw std::runtime_error(
                                                    "native LowBox Worker e2e exceeded its five-second deadline");
                                            Sleep(10);
                                        }
                                        if (WaitForSingleObject(e2e_process.value, 5000) !=
                                            WAIT_OBJECT_0)
                                            throw std::runtime_error(
                                                "native LowBox Worker e2e did not exit after its bounded response");
                                        DWORD e2e_exit_code = STILL_ACTIVE;
                                        Check(GetExitCodeProcess(e2e_process.value, &e2e_exit_code),
                                            "GetExitCodeProcess(native LowBox Worker e2e)");
                                        if (e2e_exit_code != 0)
                                            throw std::runtime_error(
                                                "native LowBox Worker e2e exited unsuccessfully;exit=" +
                                                std::to_string(e2e_exit_code));
                                        if (e2e_response.empty() || e2e_response.size() > 4 * 1024)
                                            throw std::runtime_error(
                                                "native LowBox Worker e2e returned an empty or oversized response");
                                        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION e2e_after{};
                                        Check(QueryInformationJobObject(e2e_job.value,
                                            JobObjectBasicAccountingInformation,
                                            &e2e_after, sizeof(e2e_after), nullptr),
                                            "QueryInformationJobObject(native LowBox Worker e2e after exit)");
                                        // Identify any process still counted by the Job Object.
                                        // Do not relax the containment/accounting assertion: a
                                        // surviving descendant must be understood before this
                                        // diagnostic can be accepted.
                                        struct E2eProcessIdList {
                                            DWORD NumberOfAssignedProcesses;
                                            DWORD NumberOfProcessIdsInList;
                                            ULONG_PTR ProcessIdList[64];
                                        } e2e_process_ids{};
                                        if (QueryInformationJobObject(e2e_job.value,
                                                JobObjectBasicProcessIdList,
                                                &e2e_process_ids, sizeof(e2e_process_ids),
                                                nullptr)) {
                                            result += L";worker-lowbox-e2e-active-pid-count=" +
                                                std::to_wstring(e2e_process_ids.NumberOfProcessIdsInList);
                                            for (DWORD pid_index = 0;
                                                pid_index < e2e_process_ids.NumberOfProcessIdsInList &&
                                                pid_index < 64; ++pid_index) {
                                                const DWORD active_pid = static_cast<DWORD>(
                                                    e2e_process_ids.ProcessIdList[pid_index]);
                                                result += L";worker-lowbox-e2e-active-pid-" +
                                                    std::to_wstring(pid_index) + L"=" +
                                                    std::to_wstring(active_pid);
                                                Handle active_process;
                                                active_process.value = OpenProcess(
                                                    PROCESS_QUERY_LIMITED_INFORMATION, FALSE, active_pid);
                                                if (active_process.value) {
                                                    std::wstring active_image(32768, L'\0');
                                                    DWORD active_image_length =
                                                        static_cast<DWORD>(active_image.size());
                                                    if (QueryFullProcessImageNameW(active_process.value,
                                                            0, active_image.data(),
                                                            &active_image_length)) {
                                                        active_image.resize(active_image_length);
                                                        result += L";worker-lowbox-e2e-active-image-" +
                                                            std::to_wstring(pid_index) + L"=" + active_image;
                                                    } else {
                                                        result += L";worker-lowbox-e2e-active-image-win32-" +
                                                            std::to_wstring(pid_index) + L"=" +
                                                            std::to_wstring(GetLastError());
                                                    }
                                                } else {
                                                    result += L";worker-lowbox-e2e-active-open-win32-" +
                                                        std::to_wstring(pid_index) + L"=" +
                                                        std::to_wstring(GetLastError());
                                                }
                                            }
                                        } else {
                                            result += L";worker-lowbox-e2e-process-id-query-win32=" +
                                                std::to_wstring(GetLastError());
                                        }
                                        // Persist the process-ID/image evidence even when the strict
                                        // accounting assertion below rejects the remaining process.
                                        AppendReport(result);
                                        // TotalProcesses is a lifetime count, not a count of
                                        // processes still alive. Windows may place a console host
                                        // (conhost.exe) in the same Job Object for this console
                                        // Worker. The security condition is that every observed
                                        // process was in the Job Object and none remain active
                                        // after the Worker exits; the lifetime count may exceed one.
                                        if (e2e_after.ActiveProcesses != 0 ||
                                            e2e_after.TotalProcesses < e2e_observed_pids.size() ||
                                            e2e_after.TotalProcesses < 1)
                                            throw std::runtime_error(
                                                "native LowBox Worker e2e Job Object accounting is invalid;active=" +
                                                std::to_string(e2e_after.ActiveProcesses) +
                                                ";total=" + std::to_string(e2e_after.TotalProcesses) +
                                                ";observed=" + std::to_string(e2e_observed_pids.size()) +
                                                ";terminated=" +
                                                std::to_string(e2e_after.TotalTerminatedProcesses) +
                                                ";before-active=" +
                                                std::to_string(e2e_before_resume.ActiveProcesses) +
                                                ";before-total=" +
                                                std::to_string(e2e_before_resume.TotalProcesses));
                                        Check(CloseHandle(e2e_job.value),
                                            "CloseHandle(native LowBox Worker e2e Job Object)");
                                        e2e_job.value = nullptr;
                                        e2e_process.completed = true;
                                        result += L";worker-lowbox-stdio-e2e=accepted;request-bytes=" +
                                            std::to_wstring(e2e_written) +
                                            L";response-bytes=" +
                                            std::to_wstring(e2e_response.size()) +
                                            L";exit-code=0;job-contained-before-resume=1;job-active-processes-after-exit=0";
                                    }
                                }
                            }

                            // Diagnostic-only comparison: use the already-valid
                            // native LowBox primary token but also supply the exact
                            // SECURITY_CAPABILITIES process attribute used by the
                            // production source-token launch. No inherited handles.
                            // This isolates whether the attribute itself conflicts
                            // with an already-AppContainer primary token.
                            SIZE_T native_attribute_bytes = 0;
                            SetLastError(ERROR_SUCCESS);
                            if (InitializeProcThreadAttributeList(nullptr, 1, 0,
                                    &native_attribute_bytes) ||
                                GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
                                native_attribute_bytes == 0)
                                throw std::runtime_error(
                                    "InitializeProcThreadAttributeList(native LowBox SECURITY_CAPABILITIES sizing) failed;win32=" +
                                    std::to_string(GetLastError()));
                            AttributeList native_attributes;
                            native_attributes.value = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
                                HeapAlloc(GetProcessHeap(), 0, native_attribute_bytes));
                            if (!native_attributes.value)
                                throw std::runtime_error(
                                    "HeapAlloc(native LowBox SECURITY_CAPABILITIES attributes) failed");
                            Check(InitializeProcThreadAttributeList(native_attributes.value,
                                1, 0, &native_attribute_bytes),
                                "InitializeProcThreadAttributeList(native LowBox SECURITY_CAPABILITIES)");
                            Check(UpdateProcThreadAttribute(native_attributes.value, 0,
                                PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
                                const_cast<SECURITY_CAPABILITIES*>(&security), sizeof(security),
                                nullptr, nullptr),
                                "UpdateProcThreadAttribute(native LowBox SECURITY_CAPABILITIES)");
                            STARTUPINFOEXW native_attribute_startup{};
                            native_attribute_startup.StartupInfo.cb =
                                sizeof(native_attribute_startup);
                            native_attribute_startup.StartupInfo.lpDesktop =
                                const_cast<LPWSTR>(g_desktop_path.c_str());
                            native_attribute_startup.lpAttributeList = native_attributes.value;
                            std::vector<wchar_t> native_attribute_command(command.begin(),
                                command.end());
                            native_attribute_command.push_back(L'\0');
                            PROCESS_INFORMATION native_attribute_information{};
                            SetLastError(ERROR_SUCCESS);
                            const BOOL native_attribute_created = CreateProcessAsUserW(
                                lowbox_token.value, g_worker_path.c_str(),
                                native_attribute_command.data(), nullptr, nullptr, FALSE,
                                CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                                g_staging_root.c_str(), &native_attribute_startup.StartupInfo,
                                &native_attribute_information);
                            const DWORD native_attribute_error = native_attribute_created
                                ? ERROR_SUCCESS : GetLastError();
                            result += L";worker-lowbox-with-security-capabilities=" +
                                std::wstring(native_attribute_created
                                    ? L"created-suspended" : L"failed") +
                                L";worker-lowbox-security-capabilities-win32=" +
                                std::to_wstring(native_attribute_error);
                            if (native_attribute_created) {
                                ChildProcess native_attribute_process;
                                native_attribute_process.value =
                                    native_attribute_information.hProcess;
                                Handle native_attribute_thread;
                                native_attribute_thread.value =
                                    native_attribute_information.hThread;
                                VerifyChildToken(native_attribute_process.value,
                                    source_token, security.AppContainerSid);
                                Handle native_attribute_job;
                                native_attribute_job.value =
                                    CreateJobObjectW(nullptr, nullptr);
                                Check(native_attribute_job.value != nullptr,
                                    "CreateJobObjectW(native LowBox SECURITY_CAPABILITIES control)");
                                JOBOBJECT_EXTENDED_LIMIT_INFORMATION native_attribute_limits{};
                                native_attribute_limits.BasicLimitInformation.LimitFlags =
                                    JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                                Check(SetInformationJobObject(native_attribute_job.value,
                                    JobObjectExtendedLimitInformation,
                                    &native_attribute_limits,
                                    sizeof(native_attribute_limits)),
                                    "SetInformationJobObject(native LowBox SECURITY_CAPABILITIES control)");
                                Check(AssignProcessToJobObject(native_attribute_job.value,
                                    native_attribute_process.value),
                                    "AssignProcessToJobObject(native LowBox SECURITY_CAPABILITIES control)");
                                BOOL native_attribute_in_job = FALSE;
                                Check(IsProcessInJob(native_attribute_process.value,
                                    native_attribute_job.value, &native_attribute_in_job),
                                    "IsProcessInJob(native LowBox SECURITY_CAPABILITIES control)");
                                if (!native_attribute_in_job)
                                    throw std::runtime_error(
                                        "native LowBox SECURITY_CAPABILITIES control escaped its Job Object");
                                Check(TerminateProcess(native_attribute_process.value,
                                    ERROR_PROCESS_ABORTED),
                                    "TerminateProcess(native LowBox SECURITY_CAPABILITIES control before resume)");
                                if (WaitForSingleObject(native_attribute_process.value,
                                        5000) != WAIT_OBJECT_0)
                                    throw std::runtime_error(
                                        "native LowBox SECURITY_CAPABILITIES control did not terminate before resume");
                                native_attribute_process.completed = true;
                                result += L";worker-lowbox-attribute-child-token-verified=1;worker-lowbox-attribute-job-contained=1;worker-lowbox-attribute-terminated-before-resume=1";
                            }
                        }
                    }
                }
            }
        }
        // Persist diagnostic controls before the production launch. The production
        // CreateProcessAsUserW call below can fail, so delaying this report would
        // discard the very evidence these controls are intended to collect.
        AppendReport(result);
    }

    PROCESS_INFORMATION information{};
    if (!CreateProcessAsUserW(appcontainer_primary_token.value, g_worker_path.c_str(),
            mutable_command.data(), nullptr, nullptr, TRUE,
            CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
            g_staging_root.c_str(), &startup.StartupInfo, &information)) {
        throw std::runtime_error("CreateProcessAsUserW(native LowBox AppContainer Rust Worker) failed;win32=" +
            std::to_string(GetLastError()));
    }
    AppendReport(L"system-broker-diagnostic-native-lowbox-token=native-lowbox-primary;security-capabilities-attribute=not-used;explicit-stdio-handle-list=1");
    ChildProcess worker_process;
    worker_process.value = information.hProcess;
    Handle worker_thread;
    worker_thread.value = information.hThread;

    Check(CloseHandle(child_stdin_read.value), "CloseHandle(parent copy of Worker stdin read)");
    child_stdin_read.value = nullptr;
    Check(CloseHandle(child_stdout_write.value), "CloseHandle(parent copy of Worker stdout write)");
    child_stdout_write.value = nullptr;
    Check(CloseHandle(child_stderr.value), "CloseHandle(parent copy of Worker stderr)");
    child_stderr.value = nullptr;

    VerifyChildToken(worker_process.value, source_token, package_sid);
    Handle worker_job;
    worker_job.value = CreateJobObjectW(nullptr, nullptr);
    Check(worker_job.value != nullptr, "CreateJobObjectW(Rust AppContainer Worker)");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION job_limits{};
    job_limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    Check(SetInformationJobObject(worker_job.value, JobObjectExtendedLimitInformation,
        &job_limits, sizeof(job_limits)),
        "SetInformationJobObject(Rust AppContainer Worker)");
    Check(AssignProcessToJobObject(worker_job.value, worker_process.value),
        "AssignProcessToJobObject(Rust AppContainer Worker)");
    BOOL in_job = FALSE;
    Check(IsProcessInJob(worker_process.value, worker_job.value, &in_job),
        "IsProcessInJob(Rust AppContainer Worker)");
    if (!in_job)
        throw std::runtime_error("Rust AppContainer Worker was not contained before resume");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION actual_limits{};
    Check(QueryInformationJobObject(worker_job.value, JobObjectExtendedLimitInformation,
        &actual_limits, sizeof(actual_limits), nullptr),
        "QueryInformationJobObject(Rust AppContainer Worker)");
    if (actual_limits.BasicLimitInformation.LimitFlags != JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE)
        throw std::runtime_error("Rust AppContainer Worker Job Object does not enforce kill-on-close");
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION before_resume{};
    Check(QueryInformationJobObject(worker_job.value, JobObjectBasicAccountingInformation,
        &before_resume, sizeof(before_resume), nullptr),
        "QueryInformationJobObject(Rust AppContainer Worker before resume)");
    if (before_resume.ActiveProcesses != 1 || before_resume.TotalProcesses != 1)
        throw std::runtime_error("Rust AppContainer Worker Job Object membership is not exactly one process");
    AppendReport(L"system-broker-worker-native-launch=created-suspended;explicit-handle-list=3;job-contained-before-resume=1;kill-on-close=1");
    if (ResumeThread(worker_thread.value) == static_cast<DWORD>(-1))
        throw std::runtime_error("ResumeThread(Rust AppContainer Worker) failed;win32=" +
            std::to_string(GetLastError()));

    DWORD request_written = 0;
    Check(WriteFile(parent_stdin_write.value, worker_request,
        static_cast<DWORD>(worker_request_bytes), &request_written, nullptr),
        "WriteFile(Rust Worker protocol request)");
    if (request_written != worker_request_bytes)
        throw std::runtime_error("Rust Worker protocol request was partially written");
    Check(CloseHandle(parent_stdin_write.value), "CloseHandle(Rust Worker stdin EOF)");
    parent_stdin_write.value = nullptr;

    // The test-fixtures Worker writes this marker only after its complete
    // response has been flushed. It then stays alive until the broker's Job
    // Object closes, allowing the controller to test abrupt owner termination.
    bool worker_ready = false;
    const ULONGLONG worker_ready_deadline = GetTickCount64() + 5000;
    while (GetTickCount64() < worker_ready_deadline) {
        SetLastError(ERROR_SUCCESS);
        const DWORD marker_attributes = GetFileAttributesW(worker_ready_marker_path.c_str());
        if (marker_attributes != INVALID_FILE_ATTRIBUTES &&
            !(marker_attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            worker_ready = true;
            break;
        }
        const DWORD marker_error = GetLastError();
        if (marker_error != ERROR_FILE_NOT_FOUND && marker_error != ERROR_PATH_NOT_FOUND)
            throw std::runtime_error("GetFileAttributesW(Rust Worker ready marker) failed;win32=" +
                std::to_string(marker_error));
        if (WaitForSingleObject(worker_process.value, 0) == WAIT_OBJECT_0) {
            DWORD early_exit = STILL_ACTIVE;
            Check(GetExitCodeProcess(worker_process.value, &early_exit),
                "GetExitCodeProcess(Rust Worker before ready marker)");
            throw std::runtime_error("Rust AppContainer Worker exited before publishing its flushed-response marker;exit=" +
                std::to_string(early_exit));
        }
        Sleep(10);
    }
    if (!worker_ready)
        throw std::runtime_error("Rust AppContainer Worker did not publish its post-response hold marker within five seconds");

    std::vector<BYTE> worker_response;
    const ULONGLONG response_deadline = GetTickCount64() + 1000;
    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe(parent_stdout_read.value, nullptr, 0, nullptr,
                &available, nullptr)) {
            throw std::runtime_error("PeekNamedPipe(Rust Worker stdout after ready marker) failed;win32=" +
                std::to_string(GetLastError()));
        }
        if (available == 0) {
            if (worker_response.empty() && GetTickCount64() < response_deadline) {
                Sleep(10);
                continue;
            }
            break;
        }
        if (worker_response.size() + available > worker_message_limit)
            throw std::runtime_error("Rust Worker stdout exceeded the 4096-byte response bound");
        BYTE chunk[512]{};
        const DWORD requested = (std::min)(available,
            static_cast<DWORD>(sizeof(chunk)));
        DWORD received = 0;
        Check(ReadFile(parent_stdout_read.value, chunk, requested, &received, nullptr),
            "ReadFile(Rust Worker stdout after ready marker)");
        if (received == 0)
            throw std::runtime_error("Rust Worker stdout returned an empty read after its ready marker");
        worker_response.insert(worker_response.end(), chunk, chunk + received);
    }
    if (worker_response.empty() || worker_response.size() > worker_message_limit)
        throw std::runtime_error("Rust AppContainer Worker returned an empty or oversized response before entering hold mode");

    if (WaitForSingleObject(worker_process.value, 0) != WAIT_TIMEOUT)
        throw std::runtime_error("Rust AppContainer Worker did not remain alive after its validated response");
    DWORD worker_exit_code = 0;
    Check(GetExitCodeProcess(worker_process.value, &worker_exit_code),
        "GetExitCodeProcess(Rust AppContainer Worker after response)");
    if (worker_exit_code != STILL_ACTIVE)
        throw std::runtime_error("Rust AppContainer Worker exited instead of entering test hold mode;exit=" +
            std::to_string(worker_exit_code));

    BOOL worker_in_job = FALSE;
    Check(IsProcessInJob(worker_process.value, worker_job.value, &worker_in_job),
        "IsProcessInJob(Rust Worker held open for broker owner-crash test)");
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION held_accounting{};
    Check(QueryInformationJobObject(worker_job.value, JobObjectBasicAccountingInformation,
        &held_accounting, sizeof(held_accounting), nullptr),
        "QueryInformationJobObject(Rust Worker held-open owner-crash state)");
    if (!worker_in_job || held_accounting.ActiveProcesses == 0 ||
        held_accounting.TotalProcesses < held_accounting.ActiveProcesses)
        throw std::runtime_error("Rust Worker did not remain in its broker-owned Job Object;in-job=" +
            std::to_string(worker_in_job ? 1 : 0) + ";active=" +
            std::to_string(held_accounting.ActiveProcesses) + ";total=" +
            std::to_string(held_accounting.TotalProcesses));

    Check(DeleteFileW(worker_ready_marker_path.c_str()),
        "DeleteFileW(Rust Worker owner-crash readiness marker)");
    SetLastError(ERROR_SUCCESS);
    const DWORD marker_after_delete = GetFileAttributesW(worker_ready_marker_path.c_str());
    const DWORD marker_delete_error = marker_after_delete == INVALID_FILE_ATTRIBUTES
        ? GetLastError() : ERROR_SUCCESS;
    if (marker_after_delete != INVALID_FILE_ATTRIBUTES ||
        marker_delete_error != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("Rust Worker owner-crash readiness marker remained after cleanup;win32=" +
            std::to_string(marker_delete_error));

    if (!retain_for_owner_crash) {
        // A response-ACK timeout must not leave the test Worker running. Close
        // its final Job handle and verify kill-on-close reaps the child before
        // the broker accepts another authenticated connection.
        Check(CloseHandle(worker_job.value),
            "CloseHandle(Rust Worker Job Object after response-ACK timeout path)");
        worker_job.value = nullptr;
        const DWORD worker_wait = WaitForSingleObject(worker_process.value, 5000);
        if (worker_wait != WAIT_OBJECT_0)
            throw std::runtime_error("Rust Worker did not exit after its Job Object closed following response-ACK timeout");
        DWORD worker_exit = STILL_ACTIVE;
        Check(GetExitCodeProcess(worker_process.value, &worker_exit),
            "GetExitCodeProcess(Rust Worker after response-ACK timeout cleanup)");
        if (worker_exit == STILL_ACTIVE)
            throw std::runtime_error("Rust Worker remained active after response-ACK timeout Job closure");
        worker_process.completed = true;
        AppendReport(L"system-broker-worker-cleanup=stdin-closed=1;stderr-nul=1;job-closed-after-response=1;worker-exited=1;exit-code=" +
            std::to_wstring(worker_exit));
        AppendReport(L"system-broker-worker-stdio-completed=accepted;request-bytes=" +
            std::to_wstring(worker_request_bytes) + L";response-bytes=" +
            std::to_wstring(worker_response.size()) + L";worker-live=0;hold-open-for-owner-crash=0");
        return worker_response;
    }

    owner_crash_worker.process.value = worker_process.value;
    owner_crash_worker.process.completed = false;
    worker_process.value = nullptr;
    worker_process.completed = true;
    owner_crash_worker.job.value = worker_job.value;
    worker_job.value = nullptr;

    AppendReport(L"system-broker-worker-held-open=pid=" +
        std::to_wstring(GetProcessId(owner_crash_worker.process.value)) +
        L";marker-verified=1;appcontainer-token-verified=1;job-contained=1;job-active-processes=" +
        std::to_wstring(held_accounting.ActiveProcesses) + L";job-total-processes=" +
        std::to_wstring(held_accounting.TotalProcesses) + L";job-kill-on-close=1");
    AppendReport(L"system-broker-worker-stdio=accepted;request-bytes=" +
        std::to_wstring(worker_request_bytes) + L";response-bytes=" +
        std::to_wstring(worker_response.size()) + L";worker-live=1;hold-open-for-owner-crash=1");
    AppendReport(L"system-broker-worker-cleanup=stdin-closed=1;stderr-nul=1;job-held-open=1;worker-live=1;owner-crash-pending=1");
    return worker_response;
}

void AuthenticateSourceServicePipe(HANDLE source_process, DWORD source_pid,
    HANDLE source_token, PSID package_sid,
    const SECURITY_CAPABILITIES& security,
    BrokerWorkerOwnership& owner_crash_worker) {
    const std::wstring pipe_name =
        L"\\\\.\\pipe\\midSundayRestoreBroker_" + g_source_service_name;
    const std::wstring pipe_sddl =
        L"D:P(A;;GA;;;SY)(A;;GRGW;;;" + g_service_sid + L")";

    LocalDescriptor requested_descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        pipe_sddl.c_str(), SDDL_REVISION_1, &requested_descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(broker pipe)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = requested_descriptor.value;
    attributes.bInheritHandle = FALSE;

    Handle pipe;
    pipe.value = CreateNamedPipeW(pipe_name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_NOWAIT |
            PIPE_REJECT_REMOTE_CLIENTS,
        1, 64, 256, 0, &attributes);
    const DWORD create_error = GetLastError();
    if (pipe.value == INVALID_HANDLE_VALUE)
        throw std::runtime_error("CreateNamedPipeW(SYSTEM broker pipe) failed;win32=" +
            std::to_string(create_error));
    AppendReport(L"system-broker-pipe-dacl=protected;system-full;service-sid-read-write;remote-clients-rejected");
    AppendReport(L"system-broker-pipe-input-buffer=256;protocol-read-buffer=100;oversized-transport-test-enabled");

    PACL actual_dacl = nullptr;
    PSECURITY_DESCRIPTOR actual_descriptor_raw = nullptr;
    const DWORD security_result = GetSecurityInfo(pipe.value, SE_KERNEL_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &actual_dacl, nullptr,
        &actual_descriptor_raw);
    if (security_result != ERROR_SUCCESS)
        throw std::runtime_error("GetSecurityInfo(SYSTEM broker pipe) failed;win32=" +
            std::to_string(security_result));
    LocalDescriptor actual_descriptor;
    actual_descriptor.value = actual_descriptor_raw;
    BOOL dacl_present = FALSE, dacl_defaulted = FALSE;
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD descriptor_revision = 0;
    Check(GetSecurityDescriptorDacl(actual_descriptor.value, &dacl_present,
        &actual_dacl, &dacl_defaulted), "GetSecurityDescriptorDacl(SYSTEM broker pipe)");
    Check(GetSecurityDescriptorControl(actual_descriptor.value, &control,
        &descriptor_revision), "GetSecurityDescriptorControl(SYSTEM broker pipe)");
    LocalSid system_sid, service_sid;
    Check(ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value),
        "ConvertStringSidToSidW(SYSTEM broker pipe SID)");
    Check(ConvertStringSidToSidW(g_service_sid.c_str(), &service_sid.value),
        "ConvertStringSidToSidW(Restore broker pipe service SID)");
    if (!dacl_present || !actual_dacl || actual_dacl->AceCount != 2 ||
        !(control & SE_DACL_PROTECTED))
        throw std::runtime_error("SYSTEM broker pipe DACL is absent, unprotected, or has an unexpected ACE count");
    bool system_full = false, service_read_write = false;
    for (DWORD index = 0; index < actual_dacl->AceCount; ++index) {
        LPVOID raw_ace = nullptr;
        Check(GetAce(actual_dacl, index, &raw_ace), "GetAce(SYSTEM broker pipe DACL)");
        const auto* header = static_cast<const ACE_HEADER*>(raw_ace);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0)
            throw std::runtime_error("SYSTEM broker pipe DACL contains a non-canonical allow ACE");
        const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw_ace);
        PSID ace_sid = const_cast<DWORD*>(&ace->SidStart);
        if (EqualSid(ace_sid, system_sid.value) &&
            ace->Mask == FILE_ALL_ACCESS && !system_full) {
            system_full = true;
        } else if (EqualSid(ace_sid, service_sid.value) &&
            ace->Mask == (FILE_GENERIC_READ | FILE_GENERIC_WRITE) &&
            !service_read_write) {
            service_read_write = true;
        } else {
            throw std::runtime_error("SYSTEM broker pipe DACL contains an unexpected trustee or access mask");
        }
    }
    if (!system_full || !service_read_write)
        throw std::runtime_error("SYSTEM broker pipe DACL is missing its exact SYSTEM/service-SID allow entries");

    HMODULE kernelbase = GetModuleHandleW(L"KernelBase.dll");
    using CompareObjectHandlesFn = BOOL (WINAPI*)(HANDLE, HANDLE);
    auto compare_objects = kernelbase ? reinterpret_cast<CompareObjectHandlesFn>(
        GetProcAddress(kernelbase, "CompareObjectHandles")) : nullptr;
    if (!compare_objects)
        throw std::runtime_error("CompareObjectHandles is unavailable for SYSTEM broker pipe authentication");

    bool authenticated = false;
    unsigned hostile_processes_rejected = 0;
    unsigned protocol_nonce_rejections = 0;
    unsigned protocol_stale_session_rejections = 0;
    unsigned protocol_version_rejections = 0;
    unsigned protocol_operation_rejections = 0;
    unsigned protocol_status_rejections = 0;
    unsigned protocol_zero_request_id_rejections = 0;
    unsigned protocol_magic_rejections = 0;
    unsigned protocol_ack_replay_rejections = 0;
    unsigned protocol_short_frame_rejections = 0;
    unsigned protocol_oversized_frame_rejections = 0;
    unsigned protocol_transport_oversized_frame_rejections = 0;
    unsigned protocol_disconnect_rejections = 0;
    unsigned protocol_frame_timeout_rejections = 0;
    unsigned protocol_response_ack_timeout_rejections = 0;
    unsigned protocol_response_ack_malformed_rejections = 0;
    unsigned protocol_response_ack_disconnect_rejections = 0;
    bool owner_crash_worker_retention_assigned = false;
    unsigned handshake_short_frame_rejections = 0;
    unsigned handshake_malformed_frame_rejections = 0;
    unsigned handshake_transport_oversized_frame_rejections = 0;
    for (unsigned attempt = 0; attempt < 25 && !authenticated; ++attempt) {
        bool connected = false;
        const ULONGLONG connect_deadline = GetTickCount64() + 15000;
        while (GetTickCount64() < connect_deadline) {
            if (ConnectNamedPipe(pipe.value, nullptr)) {
                connected = true;
                break;
            }
            const DWORD error = GetLastError();
            if (error == ERROR_PIPE_CONNECTED) {
                connected = true;
                break;
            }
            if (error != ERROR_PIPE_LISTENING && error != ERROR_NO_DATA)
                throw std::runtime_error("ConnectNamedPipe(SYSTEM broker pipe) failed;win32=" +
                    std::to_string(error));
            Sleep(25);
        }
        if (!connected)
            throw std::runtime_error("SYSTEM broker pipe connection timed out");

        BYTE request[8]{};
        DWORD received = 0;
        bool request_received = false;
        bool handshake_rejected = false;
        const ULONGLONG read_deadline = GetTickCount64() + 5000;
        while (GetTickCount64() < read_deadline) {
            received = 0;
            if (ReadFile(pipe.value, request, sizeof(request), &received, nullptr)) {
                if (received != sizeof(request)) {
                    Check(DisconnectNamedPipe(pipe.value),
                        "DisconnectNamedPipe(SYSTEM broker after short handshake)");
                    ++handshake_short_frame_rejections;
                    AppendReport(L"system-broker-pipe-handshake-negative=short-frame;rejected=1;token-creation=0;worker-launches=0;response-bytes=0");
                    handshake_rejected = true;
                    request_received = false;
                    break;
                }
                request_received = true;
                break;
            }
            const DWORD error = GetLastError();
            if (error == ERROR_NO_DATA) {
                Sleep(25);
                continue;
            }
            if (error == ERROR_MORE_DATA) {
                Check(DisconnectNamedPipe(pipe.value),
                    "DisconnectNamedPipe(SYSTEM broker after transport-oversized handshake)");
                ++handshake_transport_oversized_frame_rejections;
                AppendReport(L"system-broker-pipe-handshake-negative=transport-oversized-frame;rejected=1;token-creation=0;worker-launches=0;response-bytes=0;read-error=ERROR_MORE_DATA");
                handshake_rejected = true;
                request_received = false;
                break;
            }
            throw std::runtime_error("ReadFile(SYSTEM broker pipe handshake) failed;win32=" +
                std::to_string(error));
        }
        if (!request_received) {
            if (handshake_rejected)
                continue;
            throw std::runtime_error("SYSTEM broker pipe handshake timed out");
        }
        const BYTE expected_request[8] = {'M', 'S', 'B', 'R', 1, 0, 1, 0};
        if (memcmp(request, expected_request, sizeof(expected_request)) != 0) {
            Check(DisconnectNamedPipe(pipe.value),
                "DisconnectNamedPipe(SYSTEM broker after malformed handshake)");
            ++handshake_malformed_frame_rejections;
            AppendReport(L"system-broker-pipe-handshake-negative=malformed-frame;rejected=1;token-creation=0;worker-launches=0;response-bytes=0");
            continue;
        }

        DWORD client_pid = 0, pipe_session_id = 0;
        Check(GetNamedPipeClientProcessId(pipe.value, &client_pid),
            "GetNamedPipeClientProcessId(SYSTEM broker pipe)");
        Check(GetNamedPipeClientSessionId(pipe.value, &pipe_session_id),
            "GetNamedPipeClientSessionId(SYSTEM broker pipe)");
        if (client_pid == 0)
            throw std::runtime_error("SYSTEM broker pipe client PID is zero");

        Handle client_process;
        client_process.value = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
            FALSE, client_pid);
        Check(client_process.value != nullptr,
            "OpenProcess(SYSTEM broker pipe client process)");
        SetLastError(ERROR_SUCCESS);
        const BOOL same_process_object = compare_objects(source_process, client_process.value);
        if (!same_process_object) {
            ++hostile_processes_rejected;
            AppendReport(L"system-broker-pipe-hostile-process-rejected=process-object-mismatch;pid=" +
                std::to_wstring(client_pid));
            Check(DisconnectNamedPipe(pipe.value),
                "DisconnectNamedPipe(untrusted SYSTEM broker pipe process)");
            continue;
        }

        Check(ImpersonateNamedPipeClient(pipe.value),
            "ImpersonateNamedPipeClient(SYSTEM broker pipe)");
        struct ImpersonationGuard {
            bool active = true;
            ~ImpersonationGuard() { if (active) (void)RevertToSelf(); }
            void RevertChecked() {
                if (!active) return;
                if (!RevertToSelf())
                    throw std::runtime_error("RevertToSelf(SYSTEM broker pipe) failed;win32=" +
                        std::to_string(GetLastError()));
                active = false;
            }
        } impersonation;
        Handle client_token;
        Check(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &client_token.value),
            "OpenThreadToken(SYSTEM broker pipe client)");
        if (_wcsicmp(TokenUserSid(client_token.value).c_str(), L"S-1-5-19") != 0 ||
            !HasEnabledSid(client_token.value, TokenGroups, g_service_sid))
            throw std::runtime_error("SYSTEM broker pipe client token is not the expected LocalService token with its enabled Restore service SID");
        DWORD token_session_id = 0, returned = 0;
        Check(GetTokenInformation(client_token.value, TokenSessionId, &token_session_id,
            sizeof(token_session_id), &returned),
            "GetTokenInformation(SYSTEM broker pipe client session)");
        if (returned != sizeof(token_session_id))
            throw std::runtime_error("SYSTEM broker pipe client session information has an unexpected size");
        impersonation.RevertChecked();
        if (token_session_id != pipe_session_id)
            throw std::runtime_error("SYSTEM broker pipe session does not match the impersonated client token session");
        if (VerifyScmSourceService() != source_pid)
            throw std::runtime_error("SCM Restore service PID changed during SYSTEM broker pipe authentication");
        DWORD source_exit_code = 0;
        Check(GetExitCodeProcess(source_process, &source_exit_code),
            "GetExitCodeProcess(SCM-authenticated Restore pipe client)");
        if (source_exit_code != STILL_ACTIVE)
            throw std::runtime_error("SCM-authenticated Restore pipe client exited during pipe authentication");

        // Only after process-object, impersonated-token, service-SID, and
        // session checks succeed do we create a Rust protocol session.
        uint64_t bridge_session_id = 0;
        uint64_t bridge_nonce = 0;
        void* native_bridge = midsunday_restore_bridge_create(
            &bridge_session_id, &bridge_nonce);
        if (!native_bridge || bridge_session_id == 0 || bridge_nonce == 0) {
            if (native_bridge) midsunday_restore_bridge_destroy(native_bridge);
            throw std::runtime_error("Rust native broker bridge session creation failed");
        }
        struct BridgeGuard {
            void* value;
            ~BridgeGuard() { if (value) midsunday_restore_bridge_destroy(value); }
        } bridge_guard{native_bridge};

        // The 20-byte setup message carries correlation values only. Pipe peer
        // authentication remains the authorization boundary.
        BYTE response[20] = {'A', 'C', 'K', '!'};
        for (unsigned index = 0; index < 8; ++index) {
            response[4 + index] = static_cast<BYTE>(bridge_session_id >> (index * 8));
            response[12 + index] = static_cast<BYTE>(bridge_nonce >> (index * 8));
        }
        DWORD written = 0;
        Check(WriteFile(pipe.value, response, sizeof(response), &written, nullptr),
            "WriteFile(SYSTEM broker authenticated session response)");
        if (written != sizeof(response))
            throw std::runtime_error("SYSTEM broker authenticated session response was partially written");

        // Accept exactly one bounded Ping frame in this diagnostic milestone.
        // The Rust bridge validates session, nonce, framing, operation, and
        // replay/correlation state, then produces the existing Worker request.
        BYTE frame[100]{};
        DWORD frame_bytes = 0;
        bool frame_received = false;
        bool transport_oversized_frame = false;
        bool client_disconnected = false;
        const ULONGLONG frame_deadline = GetTickCount64() + 5000;
        while (GetTickCount64() < frame_deadline) {
            frame_bytes = 0;
            if (ReadFile(pipe.value, frame, sizeof(frame), &frame_bytes, nullptr)) {
                if (frame_bytes == 0)
                    throw std::runtime_error("SYSTEM broker received an empty protocol message");
                frame_received = true;
                break;
            }
            const DWORD error = GetLastError();
            if (error == ERROR_NO_DATA) {
                Sleep(25);
                continue;
            }
            if (error == ERROR_MORE_DATA) {
                Check(DisconnectNamedPipe(pipe.value),
                    "DisconnectNamedPipe(SYSTEM broker after transport-oversized frame)");
                ++protocol_transport_oversized_frame_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=transport-oversized-frame;rejected=1;worker-launches=0;response-bytes=0;read-error=ERROR_MORE_DATA");
                transport_oversized_frame = true;
                break;
            }
            if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                Check(DisconnectNamedPipe(pipe.value),
                    "DisconnectNamedPipe(SYSTEM broker after client disconnect before protocol frame)");
                ++protocol_disconnect_rejections;
                AppendReport(L"system-broker-pipe-client-disconnect=before-frame;rejected=1;worker-launches=0;worker-response-bytes=0");
                client_disconnected = true;
                break;
            }
            throw std::runtime_error("ReadFile(SYSTEM broker protocol frame) failed;win32=" +
                std::to_string(error));
        }
        if (transport_oversized_frame || client_disconnected)
            continue;
        if (!frame_received) {
            Check(DisconnectNamedPipe(pipe.value),
                "DisconnectNamedPipe(SYSTEM broker after authenticated protocol-frame timeout)");
            ++protocol_frame_timeout_rejections;
            AppendReport(L"system-broker-pipe-frame-timeout=expired;rejected=1;worker-launches=0;worker-response-bytes=0");
            continue;
        }
        AppendReport(L"system-broker-pipe-frame-observed=attempt=" +
            std::to_wstring(attempt + 1) + L";bytes=" + std::to_wstring(frame_bytes));
        if (frame_bytes != 36) {
            const bool short_frame = frame_bytes < 36;
            const bool response_ack_replay =
                frame_bytes == 4 && memcmp(frame, "ACKR", 4) == 0;
            Check(DisconnectNamedPipe(pipe.value),
                "DisconnectNamedPipe(SYSTEM broker after invalid-length frame)");
            if (response_ack_replay) {
                ++protocol_ack_replay_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=response-ack-replay-as-request;rejected=1;worker-launches=0;response-bytes=0");
            } else if (short_frame) {
                ++protocol_short_frame_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=short-frame;rejected=1;worker-launches=0;response-bytes=0");
            } else {
                ++protocol_oversized_frame_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=oversized-frame;rejected=1;worker-launches=0;response-bytes=0");
            }
            continue;
        }

        BYTE worker_request[256]{};
        size_t worker_request_bytes = 0;
        const int32_t bridge_status = midsunday_restore_bridge_accept_request(
            native_bridge, frame, frame_bytes, worker_request,
            sizeof(worker_request), &worker_request_bytes);
        if (bridge_status == midsunday_restore_bridge_status_rejected() &&
            frame_bytes == 36) {
            const auto read_u64_le = [](const BYTE* bytes) {
                uint64_t value = 0;
                for (unsigned index = 0; index < 8; ++index)
                    value |= static_cast<uint64_t>(bytes[index]) << (index * 8);
                return value;
            };
            const uint16_t frame_version =
                static_cast<uint16_t>(frame[4]) |
                (static_cast<uint16_t>(frame[5]) << 8);
            const uint16_t frame_operation =
                static_cast<uint16_t>(frame[6]) |
                (static_cast<uint16_t>(frame[7]) << 8);
            const uint32_t payload_bytes =
                static_cast<uint32_t>(frame[8]) |
                (static_cast<uint32_t>(frame[9]) << 8) |
                (static_cast<uint32_t>(frame[10]) << 16) |
                (static_cast<uint32_t>(frame[11]) << 24);
            const uint64_t frame_request_id = read_u64_le(frame + 12);
            const uint64_t frame_session_id = read_u64_le(frame + 20);
            const uint64_t frame_nonce = read_u64_le(frame + 28);
            const bool common_fields =
                payload_bytes == 0 && frame_request_id == 1 &&
                frame_session_id == bridge_session_id &&
                frame_nonce != 0 && worker_request_bytes == 0;
            const bool common_shape =
                common_fields && memcmp(frame, "MSRB", 4) == 0;
            const bool wrong_nonce =
                common_shape && frame_operation == 1 && frame_version == 1 &&
                frame_nonce != bridge_nonce && protocol_nonce_rejections == 0 &&
                protocol_version_rejections == 0 && protocol_operation_rejections == 0;
            const bool unsupported_version =
                common_shape && frame_operation == 1 && frame_version == 2 &&
                frame_nonce == bridge_nonce && protocol_nonce_rejections == 1 &&
                protocol_version_rejections == 0 && protocol_operation_rejections == 0;
            const bool unsupported_operation =
                common_shape && frame_operation == 0xFFFF && frame_version == 1 &&
                frame_nonce == bridge_nonce && protocol_nonce_rejections == 1 &&
                protocol_version_rejections == 1 && protocol_operation_rejections == 0;
            const bool status_operation =
                common_shape && frame_operation == 2 && frame_version == 1 &&
                frame_nonce == bridge_nonce && protocol_nonce_rejections == 1 &&
                protocol_version_rejections == 1 && protocol_operation_rejections == 1 &&
                protocol_status_rejections == 0;
            const bool zero_request_id =
                payload_bytes == 0 && frame_request_id == 0 &&
                frame_session_id == bridge_session_id && frame_nonce == bridge_nonce &&
                worker_request_bytes == 0 && memcmp(frame, "MSRB", 4) == 0 &&
                frame_operation == 1 && frame_version == 1 &&
                protocol_status_rejections == 1 && protocol_zero_request_id_rejections == 0;
            const bool malformed_magic =
                common_fields && memcmp(frame, "MSRB", 4) != 0 &&
                frame_operation == 1 && frame_version == 1 &&
                frame_nonce == bridge_nonce && protocol_nonce_rejections == 1 &&
                protocol_version_rejections == 1 && protocol_operation_rejections == 1 &&
                protocol_magic_rejections == 0;
            const bool stale_session_replay =
                payload_bytes == 0 && frame_request_id == 1 &&
                frame_session_id != 0 && frame_session_id != bridge_session_id &&
                frame_nonce != 0 && frame_nonce != bridge_nonce &&
                worker_request_bytes == 0 && memcmp(frame, "MSRB", 4) == 0 &&
                frame_operation == 1 && frame_version == 1 &&
                protocol_stale_session_rejections == 0;
            if (!wrong_nonce && !unsupported_version && !unsupported_operation &&
                !status_operation && !zero_request_id && !malformed_magic && !stale_session_replay)
                throw std::runtime_error(
                    "Rust broker rejected a frame outside the six explicitly expected negative protocol cases");
            Check(DisconnectNamedPipe(pipe.value),
                "DisconnectNamedPipe(SYSTEM broker after protocol rejection)");
            if (wrong_nonce) {
                ++protocol_nonce_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=wrong-nonce;rejected=1;worker-launches=0;response-bytes=0");
            } else if (unsupported_version) {
                ++protocol_version_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=unsupported-version;rejected=1;worker-launches=0;response-bytes=0");
            } else if (unsupported_operation) {
                ++protocol_operation_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=unsupported-operation;rejected=1;worker-launches=0;response-bytes=0");
            } else if (status_operation) {
                ++protocol_status_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=status-operation-not-authorized;rejected=1;worker-launches=0;response-bytes=0");
            } else if (zero_request_id) {
                ++protocol_zero_request_id_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=zero-request-id;rejected=1;worker-launches=0;response-bytes=0");
            } else if (stale_session_replay) {
                ++protocol_stale_session_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=stale-session-replay;rejected=1;worker-launches=0;response-bytes=0");
            } else {
                ++protocol_magic_rejections;
                AppendReport(L"system-broker-pipe-protocol-negative=malformed-magic;rejected=1;worker-launches=0;response-bytes=0");
            }
            continue;
        }
        if (bridge_status != midsunday_restore_bridge_status_ok() ||
            worker_request_bytes == 0 || worker_request_bytes > sizeof(worker_request))
            throw std::runtime_error("Rust broker bridge rejected the authenticated pipe Ping frame;status=" +
                std::to_string(bridge_status));
        AppendReport(L"system-broker-rust-protocol-transport=accepted;operation=ping;frame-bytes=" +
            std::to_wstring(frame_bytes) + L";worker-request-bytes=" +
            std::to_wstring(worker_request_bytes));

        BrokerWorkerOwnership connection_worker;
        const bool retain_worker_for_owner_crash =
            !owner_crash_worker_retention_assigned &&
            protocol_response_ack_timeout_rejections == 1 &&
            protocol_response_ack_malformed_rejections == 4 &&
            protocol_response_ack_disconnect_rejections == 1;
        // Reserve the single retention slot only after every expected hostile
        // ACK case has been rejected. The next Worker is the final legitimate
        // owner-crash witness; a failed ACK must not release/reuse this slot.
        if (retain_worker_for_owner_crash)
            owner_crash_worker_retention_assigned = true;
        const std::vector<BYTE> worker_response = RunAppContainerWorker(
            source_token, package_sid, security, worker_request, worker_request_bytes,
            retain_worker_for_owner_crash, connection_worker);
        BYTE broker_response[100]{};
        size_t broker_response_bytes = 0;
        const int32_t completion_status = midsunday_restore_bridge_complete_worker(
            native_bridge, worker_response.data(), worker_response.size(),
            broker_response, sizeof(broker_response), &broker_response_bytes);
        if (completion_status != midsunday_restore_bridge_status_ok() ||
            broker_response_bytes == 0 || broker_response_bytes > sizeof(broker_response))
            throw std::runtime_error("Rust broker bridge rejected the AppContainer Worker response;status=" +
                std::to_string(completion_status));
        AppendReport(L"system-broker-worker-response=validated;broker-response-bytes=" +
            std::to_wstring(broker_response_bytes));
        DWORD broker_written = 0;
        Check(WriteFile(pipe.value, broker_response,
            static_cast<DWORD>(broker_response_bytes), &broker_written, nullptr),
            "WriteFile(correlated broker response to authenticated LocalService pipe)");
        if (broker_written != broker_response_bytes)
            throw std::runtime_error("correlated broker response was partially written to LocalService");
        AppendReport(L"system-broker-pipe-response=sent;bytes=" +
            std::to_wstring(broker_written));
        // Keep the message pipe connected until the LocalService client has
        // read and validated the response; DisconnectNamedPipe discards
        // unread message data.
        BYTE client_ack[4]{};
        bool client_ack_received = false;
        bool client_ack_malformed = false;
        bool client_ack_disconnected = false;
        const ULONGLONG ack_deadline = GetTickCount64() + 5000;
        while (GetTickCount64() < ack_deadline) {
            DWORD ack_bytes = 0;
            if (ReadFile(pipe.value, client_ack, sizeof(client_ack), &ack_bytes, nullptr)) {
                if (ack_bytes != sizeof(client_ack) ||
                    memcmp(client_ack, "ACKR", sizeof(client_ack)) != 0) {
                    Check(DisconnectNamedPipe(pipe.value),
                        "DisconnectNamedPipe(SYSTEM broker after malformed response ACK)");
                    ++protocol_response_ack_malformed_rejections;
                    client_ack_malformed = true;
                    AppendReport(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=" +
                        std::to_wstring(ack_bytes) + L";retry=0");
                    break;
                }
                client_ack_received = true;
                break;
            }
            const DWORD ack_error = GetLastError();
            if (ack_error == ERROR_MORE_DATA) {
                // A message longer than the four-byte ACK buffer is malformed.
                // Disconnect immediately; do not drain attacker-controlled
                // trailing bytes or reinterpret this framing error as a timeout.
                Check(DisconnectNamedPipe(pipe.value),
                    "DisconnectNamedPipe(SYSTEM broker after oversized response ACK)");
                ++protocol_response_ack_malformed_rejections;
                client_ack_malformed = true;
                AppendReport(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-frame=oversized;ack-bytes-at-least=" +
                    std::to_wstring(ack_bytes) + L";retry=0");
                break;
            }
            if (ack_error == ERROR_NO_DATA) {
                Sleep(10);
                continue;
            }
            if (ack_error == ERROR_BROKEN_PIPE || ack_error == ERROR_PIPE_NOT_CONNECTED) {
                Check(DisconnectNamedPipe(pipe.value),
                    "DisconnectNamedPipe(SYSTEM broker after client response-ACK disconnect)");
                ++protocol_response_ack_disconnect_rejections;
                client_ack_disconnected = true;
                AppendReport(L"system-broker-pipe-response-ack-disconnect=rejected=1;worker-terminated=1;win32=" +
                    std::to_wstring(ack_error) + L";retry=0");
                break;
            }
            throw std::runtime_error("ReadFile(LocalService broker response acknowledgement) failed;win32=" +
                std::to_string(ack_error));
        }
        if (!client_ack_received) {
            if (client_ack_malformed) {
                // This connection was already closed after its malformed ACK.
                // Do not misclassify it as an ACK timeout, regardless of the
                // order in which hostile ACK cases arrive.
                continue;
            }
            if (client_ack_disconnected) {
                // The peer closed after receiving the response. Connection
                // ownership cleanup reaps the Worker; this is not a timeout.
                continue;
            }
            Check(DisconnectNamedPipe(pipe.value),
                "DisconnectNamedPipe(SYSTEM broker after response-ACK timeout)");
            ++protocol_response_ack_timeout_rejections;
            AppendReport(L"system-broker-pipe-response-ack-timeout=expired;rejected=1;worker-terminated=1;response-bytes=" +
                std::to_wstring(broker_response_bytes) + L";retry=0");
            continue;
        }
        // The final candidate reserved the one-shot slot before launch. Only
        // its valid ACKR promotes the retained Worker into owner-crash proof.
        if (!retain_worker_for_owner_crash ||
            !owner_crash_worker_retention_assigned ||
            owner_crash_worker.process.value || owner_crash_worker.job.value)
            throw std::runtime_error("acknowledged owner-crash Worker ownership state is invalid");
        owner_crash_worker.process.value = connection_worker.process.value;
        owner_crash_worker.process.completed = connection_worker.process.completed;
        connection_worker.process.value = nullptr;
        connection_worker.process.completed = true;
        owner_crash_worker.job.value = connection_worker.job.value;
        connection_worker.job.value = nullptr;
        AppendReport(L"system-broker-pipe-response-ack=accepted;client-read-and-validated=1");
        Check(DisconnectNamedPipe(pipe.value),
            "DisconnectNamedPipe(SYSTEM broker pipe after acknowledged Worker response)");
        AppendReport(L"system-broker-pipe-session=one-request-completed;additional-request-processing=0;connection-closed=1;worker-launches=1");
        authenticated = true;
    }
    if (!authenticated)
        throw std::runtime_error("SYSTEM broker pipe did not authenticate the SCM Restore service process");
    if (hostile_processes_rejected != 1 || protocol_nonce_rejections != 1 ||
        protocol_stale_session_rejections != 1 ||
        protocol_version_rejections != 1 || protocol_operation_rejections != 1 ||
        protocol_status_rejections != 1 ||
        protocol_zero_request_id_rejections != 1 ||
        protocol_magic_rejections != 1 || protocol_ack_replay_rejections != 1 || protocol_short_frame_rejections != 1 ||
        protocol_oversized_frame_rejections != 1 ||
        protocol_transport_oversized_frame_rejections != 1 ||
        protocol_disconnect_rejections != 1 ||
        protocol_frame_timeout_rejections != 2 ||
        protocol_response_ack_timeout_rejections != 1 ||
        protocol_response_ack_malformed_rejections != 4 ||
        protocol_response_ack_disconnect_rejections != 1 ||
        handshake_short_frame_rejections != 1 ||
        handshake_malformed_frame_rejections != 1 ||
        handshake_transport_oversized_frame_rejections != 1) {
        AppendReport(L"system-broker-pipe-negative-counts=hostile:" +
            std::to_wstring(hostile_processes_rejected) + L";handshake-short:" +
            std::to_wstring(handshake_short_frame_rejections) + L";handshake-malformed:" +
            std::to_wstring(handshake_malformed_frame_rejections) + L";handshake-transport-oversized:" +
            std::to_wstring(handshake_transport_oversized_frame_rejections) + L";protocol-nonce:" +
            std::to_wstring(protocol_nonce_rejections) + L";protocol-stale-session:" +
            std::to_wstring(protocol_stale_session_rejections) + L";protocol-version:" +
            std::to_wstring(protocol_version_rejections) + L";protocol-operation:" +
            std::to_wstring(protocol_operation_rejections) + L";protocol-magic:" +
            std::to_wstring(protocol_magic_rejections) + L";protocol-short:" +
            std::to_wstring(protocol_short_frame_rejections) + L";protocol-oversized:" +
            std::to_wstring(protocol_oversized_frame_rejections) + L";protocol-transport-oversized:" +
            std::to_wstring(protocol_transport_oversized_frame_rejections) + L";protocol-disconnect:" +
            std::to_wstring(protocol_disconnect_rejections) + L";protocol-frame-timeout:" +
            std::to_wstring(protocol_frame_timeout_rejections) + L";response-ack-timeout:" +
            std::to_wstring(protocol_response_ack_timeout_rejections) + L";response-ack-malformed:" +
            std::to_wstring(protocol_response_ack_malformed_rejections) + L";response-ack-disconnect:" +
             std::to_wstring(protocol_response_ack_disconnect_rejections));
        throw std::runtime_error("SYSTEM broker did not observe exactly one hostile process rejection, each of the eleven protocol-negative cases, one pre-frame disconnect, two authenticated frame timeouts, one response-ACK disconnect, and each of the three handshake-negative cases");
    }
    AppendReport(L"system-broker-pipe-hostile-process-rejections=" +
        std::to_wstring(hostile_processes_rejected));
    AppendReport(L"system-broker-pipe-protocol-negative-count=" +
        std::to_wstring(protocol_nonce_rejections + protocol_stale_session_rejections +
            protocol_version_rejections + protocol_operation_rejections + protocol_status_rejections +
            protocol_zero_request_id_rejections + protocol_magic_rejections +
            protocol_ack_replay_rejections + protocol_short_frame_rejections + protocol_oversized_frame_rejections +
            protocol_transport_oversized_frame_rejections));
    AppendReport(L"system-broker-pipe-protocol-disconnect-rejections=" +
        std::to_wstring(protocol_disconnect_rejections));
    AppendReport(L"system-broker-pipe-handshake-negative-count=" +
        std::to_wstring(handshake_short_frame_rejections +
            handshake_malformed_frame_rejections +
            handshake_transport_oversized_frame_rejections));
    AppendReport(L"system-broker-pipe-peer-authentication=accepted;scm-process-object-matched;localservice-token;service-sid-enabled;session-matched");
}


// Read-only diagnostic: compare restricted-token access to the KnownDlls
// section objects used during process startup. No object ACLs are modified.
void ProbeKnownDllSectionAccess(const wchar_t* label, HANDLE primary_token) {
    struct ProbeUnicodeString {
        USHORT Length;
        USHORT MaximumLength;
        PWSTR Buffer;
    };
    struct ProbeObjectAttributes {
        ULONG Length;
        HANDLE RootDirectory;
        ProbeUnicodeString* ObjectName;
        ULONG Attributes;
        PVOID SecurityDescriptor;
        PVOID SecurityQualityOfService;
    };
    using NtOpenSectionFunction = LONG (NTAPI *)(
        PHANDLE, ACCESS_MASK, ProbeObjectAttributes*);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto nt_open_section = ntdll
        ? reinterpret_cast<NtOpenSectionFunction>(
            GetProcAddress(ntdll, "NtOpenSection"))
        : nullptr;
    if (!nt_open_section) {
        AppendReport(L"known-dll-section-access=case=" + std::wstring(label) +
            L";result=unavailable;win32=" + std::to_wstring(GetLastError()));
        return;
    }

    Handle impersonation_token;
    if (!DuplicateTokenEx(primary_token, TOKEN_QUERY | TOKEN_IMPERSONATE,
            nullptr, SecurityImpersonation, TokenImpersonation,
            &impersonation_token.value)) {
        AppendReport(L"known-dll-section-access=case=" + std::wstring(label) +
            L";result=duplicate-failed;win32=" + std::to_wstring(GetLastError()));
        return;
    }
    const wchar_t* section_names[] = {
        L"\\KnownDlls\\ntdll.dll",
        L"\\KnownDlls\\kernel32.dll",
        L"\\KnownDlls\\KernelBase.dll"
    };
    using NtQuerySecurityObjectFunction = LONG (NTAPI *)(
        HANDLE, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR, ULONG, PULONG);
    auto nt_query_security_object = ntdll
        ? reinterpret_cast<NtQuerySecurityObjectFunction>(
            GetProcAddress(ntdll, "NtQuerySecurityObject"))
        : nullptr;
    if (!nt_query_security_object) {
        AppendReport(L"known-dll-section-access=case=" + std::wstring(label) +
            L";result=security-query-unavailable;win32=" + std::to_wstring(GetLastError()));
        return;
    }

    // Query the real object security descriptors while the broker retains its
    // SYSTEM process identity. This is read-only: no DACL or object state is changed.
    std::vector<std::wstring> section_security_descriptors;
    section_security_descriptors.reserve(sizeof(section_names) / sizeof(section_names[0]));
    for (const wchar_t* section_name : section_names) {
        ProbeUnicodeString name{};
        name.Length = static_cast<USHORT>(wcslen(section_name) * sizeof(wchar_t));
        name.MaximumLength = name.Length;
        name.Buffer = const_cast<PWSTR>(section_name);
        ProbeObjectAttributes attributes{};
        attributes.Length = sizeof(attributes);
        attributes.ObjectName = &name;
        attributes.Attributes = 0x40; // OBJ_CASE_INSENSITIVE
        HANDLE section = nullptr;
        const LONG open_status = nt_open_section(&section, READ_CONTROL, &attributes);
        if (open_status < 0 || !section) {
            char status_hex[16]{};
            sprintf_s(status_hex, "%08X", static_cast<unsigned long>(open_status));
            throw std::runtime_error("SYSTEM could not open KnownDll section for READ_CONTROL;ntstatus=" +
                std::string(status_hex));
        }
        ULONG required = 0;
        const SECURITY_INFORMATION security_information =
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
        (void)nt_query_security_object(section, security_information, nullptr, 0, &required);
        if (required == 0) {
            CloseHandle(section);
            throw std::runtime_error("NtQuerySecurityObject did not report a security descriptor size");
        }
        std::vector<BYTE> descriptor(required);
        const LONG query_status = nt_query_security_object(
            section, security_information,
            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
            static_cast<ULONG>(descriptor.size()), &required);
        if (query_status < 0) {
            CloseHandle(section);
            char status_hex[16]{};
            sprintf_s(status_hex, "%08X", static_cast<unsigned long>(query_status));
            throw std::runtime_error("NtQuerySecurityObject failed;ntstatus=" +
                std::string(status_hex));
        }
        LPWSTR sddl = nullptr;
        Check(ConvertSecurityDescriptorToStringSecurityDescriptorW(
            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
            SDDL_REVISION_1, security_information, &sddl, nullptr),
            "ConvertSecurityDescriptorToStringSecurityDescriptorW(KnownDll)");
        section_security_descriptors.emplace_back(sddl);
        LocalFree(sddl);
        CloseHandle(section);
    }

    if (!ImpersonateLoggedOnUser(impersonation_token.value)) {
        AppendReport(L"known-dll-section-access=case=" + std::wstring(label) +
            L";result=impersonation-failed;win32=" + std::to_wstring(GetLastError()));
        return;
    }
    struct AccessCase { const wchar_t* label; ACCESS_MASK mask; };
    const AccessCase access_cases[] = {
        {L"SECTION_QUERY", 0x0001},
        {L"SECTION_MAP_READ", 0x0004},
        {L"SECTION_MAP_EXECUTE", 0x0008},
        {L"combined", 0x0001 | 0x0004 | 0x0008}
    };
    size_t section_index = 0;
    for (const wchar_t* section_name : section_names) {
        for (const auto& access_case : access_cases) {
            ProbeUnicodeString name{};
            name.Length = static_cast<USHORT>(wcslen(section_name) * sizeof(wchar_t));
            name.MaximumLength = name.Length;
            name.Buffer = const_cast<PWSTR>(section_name);
            ProbeObjectAttributes attributes{};
            attributes.Length = sizeof(attributes);
            attributes.ObjectName = &name;
            attributes.Attributes = 0x40; // OBJ_CASE_INSENSITIVE
            HANDLE section = nullptr;
            const LONG status = nt_open_section(&section, access_case.mask, &attributes);
            wchar_t status_hex[16]{};
            wchar_t mask_hex[16]{};
            swprintf_s(status_hex, L"%08X", static_cast<unsigned long>(status));
            swprintf_s(mask_hex, L"%08X", static_cast<unsigned long>(access_case.mask));
            std::wstring access_record =
                L"known-dll-section-access=case=" + std::wstring(label) +
                L";object=" + section_name +
                L";access=" + access_case.label +
                L";mask=0x" + mask_hex +
                L";ntstatus=0x" + status_hex +
                L";opened=" + (status >= 0 ? std::wstring(L"1") : std::wstring(L"0"));
            if (_wcsicmp(access_case.label, L"SECTION_QUERY") == 0)
                access_record += L";security-descriptor=" + section_security_descriptors.at(section_index);
            AppendReport(access_record);
            if (status >= 0 && section) CloseHandle(section);
        }
        ++section_index;
    }
    const BOOL reverted = RevertToSelf();
    if (!reverted)
        throw std::runtime_error("RevertToSelf(KnownDll section diagnostic) failed;win32=" +
            std::to_string(GetLastError()));
}


void RunBroker() {
    const DWORD source_pid = VerifyScmSourceService();
    Handle own_token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY, &own_token.value),
        "OpenProcessToken(SYSTEM broker identity)");
    if (_wcsicmp(TokenUserSid(own_token.value).c_str(), L"S-1-5-18") != 0)
        throw std::runtime_error("broker process is not running as LocalSystem");

    Handle source_process;
    source_process.value = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
        FALSE, source_pid);
    Check(source_process.value != nullptr, "OpenProcess(SCM-reported LocalService source process)");
    DWORD source_exit_code = 0;
    Check(GetExitCodeProcess(source_process.value, &source_exit_code),
        "GetExitCodeProcess(LocalService source process before token hand-off)");
    if (source_exit_code != STILL_ACTIVE)
        throw std::runtime_error("SCM-reported LocalService source process is no longer active");

    // Independently inspect the process's own primary token before trusting
    // the numeric handle supplied for cross-process duplication.
    Handle source_process_token;
    Check(OpenProcessToken(source_process.value, TOKEN_QUERY, &source_process_token.value),
        "OpenProcessToken(SCM-reported LocalService source process)");
    VerifySourceToken(source_process_token.value);
    const LUID process_primary_token_id = TokenId(source_process_token.value);

    Handle source_token;
    constexpr DWORD source_token_access =
        TOKEN_QUERY | TOKEN_QUERY_SOURCE | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY;
    Check(OpenProcessToken(source_process.value, source_token_access, &source_token.value),
        "OpenProcessToken(SCM-authenticated LocalService primary token with minimum rights)");
    VerifySourceToken(source_token.value);
    const LUID opened_token_id = TokenId(source_token.value);
    if (!SameLuid(process_primary_token_id, opened_token_id))
        throw std::runtime_error("minimum-rights source token handle does not identify the SCM-reported process primary token");
    if (VerifyScmSourceService() != source_pid)
        throw std::runtime_error("SCM source service PID changed during source-token acquisition");
    Check(GetExitCodeProcess(source_process.value, &source_exit_code),
        "GetExitCodeProcess(LocalService source process after token hand-off)");
    if (source_exit_code != STILL_ACTIVE)
        throw std::runtime_error("SCM-reported LocalService source process exited during token hand-off");
    AppendReport(L"system-broker-source-service-identity=service-name:" + g_source_service_name +
        L";broker-service-name:" + g_service_name +
        L";scm-source-pid:" + std::to_wstring(source_pid) +
        L";source-token-service-sid:" + g_service_sid);
    AppendReport(L"system-broker-source-process-token-binding=scm-derived-pid;active-process;localservice-primary;token-id-matches;service-sid-enabled");
    AppendReport(L"system-broker-source-token-acquisition=OpenProcessToken;rights=TOKEN_QUERY|TOKEN_DUPLICATE|TOKEN_ASSIGN_PRIMARY");
    ReportTokenSnapshot(L"broker-source-scm-token", source_token.value);
    AppendReport(FormatTokenComparison(source_token.value, L"scm-source"));

    // Impersonation APIs require an impersonation token. Keep the exact
    // LocalService primary token for CreateProcessAsUserW, but derive a
    // separate SecurityImpersonation-level token for profile-context checks.
    Handle local_service_impersonation_token;
    Check(DuplicateTokenEx(source_token.value,
        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
        TokenImpersonation, &local_service_impersonation_token.value),
        "DuplicateTokenEx(LocalService impersonation token)");
    if (_wcsicmp(TokenUserSid(local_service_impersonation_token.value).c_str(),
            L"S-1-5-19") != 0)
        throw std::runtime_error("LocalService impersonation token user mismatch");
    TOKEN_TYPE impersonation_type = TokenPrimary;
    DWORD impersonation_type_bytes = 0;
    Check(GetTokenInformation(local_service_impersonation_token.value,
        TokenType, &impersonation_type, sizeof(impersonation_type),
        &impersonation_type_bytes),
        "GetTokenInformation(LocalService impersonation TokenType)");
    if (impersonation_type_bytes != sizeof(impersonation_type) ||
        impersonation_type != TokenImpersonation)
        throw std::runtime_error("LocalService context token is not an impersonation token");

    // Confirm that the broker can independently resolve and open the exact
    // window station and private desktop before attempting process creation.
    VerifyBrokerDesktopAccess(local_service_impersonation_token.value);

    LocalSid package_sid;
    Check(ConvertStringSidToSidW(g_package_sid.c_str(), &package_sid.value),
        "ConvertStringSidToSidW(AppContainer package SID)");
    if (!package_sid.value || !IsValidSid(package_sid.value) ||
        _wcsicmp(SidText(package_sid.value).c_str(), g_package_sid.c_str()) != 0)
        throw std::runtime_error("AppContainer package SID argument is invalid");

    // GetAppContainerFolderPath resolves the profile in the effective user
    // context. Compare LocalSystem process context with the exact LocalService
    // source-token thread context before attempting AppContainer launch.
    ReportProfileFolderContexts(local_service_impersonation_token.value);
    ReportLocalServiceAppContainerRegistryAccess(local_service_impersonation_token.value, source_token.value);
    ReportLocalServicePathAccess(local_service_impersonation_token.value);

    SIZE_T attribute_bytes = 0;
    SetLastError(ERROR_SUCCESS);
    if (InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_bytes) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || attribute_bytes == 0)
        throw std::runtime_error("InitializeProcThreadAttributeList sizing failed;win32=" +
            std::to_string(GetLastError()));
    AttributeList attributes;
    attributes.value = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
        HeapAlloc(GetProcessHeap(), 0, attribute_bytes));
    if (!attributes.value) throw std::runtime_error("HeapAlloc(process attribute list) failed");
    Check(InitializeProcThreadAttributeList(attributes.value, 1, 0, &attribute_bytes),
        "InitializeProcThreadAttributeList");
    SECURITY_CAPABILITIES security{};
    security.AppContainerSid = package_sid.value;
    Check(UpdateProcThreadAttribute(attributes.value, 0,
        PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &security, sizeof(security), nullptr, nullptr),
        "UpdateProcThreadAttribute(SECURITY_CAPABILITIES)");

    // Compare a genuine unrestricted LocalService service-process token as
    // the effective caller while preserving the exact SCM Restore source token.
    // The keeper is a separate disposable LocalService service and is verified
    // through SCM PID plus its real process primary token; no token is synthesized.
    {
        ScHandle keeper_manager;
        keeper_manager.value = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
        Check(keeper_manager.value != nullptr,
            "OpenSCManagerW(LocalService bootstrap token keeper)");
        ScHandle keeper_service;
        keeper_service.value = OpenServiceW(keeper_manager.value,
            g_bootstrap_token_service_name.c_str(), SERVICE_QUERY_STATUS);
        Check(keeper_service.value != nullptr,
            "OpenServiceW(LocalService bootstrap token keeper)");
        SERVICE_STATUS_PROCESS keeper_status{};
        DWORD keeper_status_bytes = 0;
        Check(QueryServiceStatusEx(keeper_service.value, SC_STATUS_PROCESS_INFO,
            reinterpret_cast<BYTE*>(&keeper_status), sizeof(keeper_status),
            &keeper_status_bytes),
            "QueryServiceStatusEx(LocalService bootstrap token keeper)");
        if (keeper_status_bytes < sizeof(keeper_status) ||
            keeper_status.dwCurrentState != SERVICE_RUNNING || keeper_status.dwProcessId == 0)
            throw std::runtime_error("SCM did not identify a running LocalService bootstrap token keeper");
        Handle keeper_process;
        keeper_process.value = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
            FALSE, keeper_status.dwProcessId);
        Check(keeper_process.value != nullptr,
            "OpenProcess(SCM-identified LocalService bootstrap token keeper)");
        DWORD keeper_exit = 0;
        Check(GetExitCodeProcess(keeper_process.value, &keeper_exit),
            "GetExitCodeProcess(LocalService bootstrap token keeper)");
        if (keeper_exit != STILL_ACTIVE)
            throw std::runtime_error("LocalService bootstrap token keeper exited before token inspection");
        Handle keeper_primary;
        Check(OpenProcessToken(keeper_process.value, TOKEN_QUERY | TOKEN_DUPLICATE,
            &keeper_primary.value),
            "OpenProcessToken(genuine LocalService bootstrap token keeper)");
        if (_wcsicmp(TokenUserSid(keeper_primary.value).c_str(), L"S-1-5-19") != 0)
            throw std::runtime_error("bootstrap token keeper primary token is not LocalService");
        ReportTokenSnapshot(L"broker-bootstrap-localservice-caller-primary", keeper_primary.value);
        TOKEN_TYPE keeper_type = TokenImpersonation;
        DWORD keeper_type_bytes = 0;
        Check(GetTokenInformation(keeper_primary.value, TokenType, &keeper_type,
            sizeof(keeper_type), &keeper_type_bytes),
            "GetTokenInformation(bootstrap keeper TokenType)");
        if (keeper_type_bytes != sizeof(keeper_type) || keeper_type != TokenPrimary)
            throw std::runtime_error("bootstrap token keeper did not expose a primary process token");
        const auto keeper_restricting_sids = TokenSidList(
            keeper_primary.value, TokenRestrictedSids);
        if (!keeper_restricting_sids.empty())
            throw std::runtime_error("bootstrap token keeper token unexpectedly has restricting SIDs");
        Handle keeper_impersonation;
        Check(DuplicateTokenEx(keeper_primary.value,
            TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
            TokenImpersonation, &keeper_impersonation.value),
            "DuplicateTokenEx(genuine bootstrap LocalService caller token)");
        using BootstrapCreateAppContainerTokenFunction =
            BOOL (WINAPI *)(HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
        HMODULE keeper_kernelbase = GetModuleHandleW(L"kernelbase.dll");
        auto keeper_create_appcontainer_token = keeper_kernelbase
            ? reinterpret_cast<BootstrapCreateAppContainerTokenFunction>(
                GetProcAddress(keeper_kernelbase, "CreateAppContainerToken"))
            : nullptr;
        if (!keeper_create_appcontainer_token)
            throw std::runtime_error("CreateAppContainerToken export unavailable for bootstrap caller comparison;win32=" +
                std::to_string(GetLastError()));
        HANDLE keeper_appcontainer_raw = nullptr;
        BOOL keeper_created = FALSE;
        DWORD keeper_create_error = ERROR_SUCCESS;
        if (!ImpersonateLoggedOnUser(keeper_impersonation.value))
            throw std::runtime_error("ImpersonateLoggedOnUser(genuine bootstrap LocalService caller) failed;win32=" +
                std::to_string(GetLastError()));
        Handle effective_keeper_thread_token;
        Check(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE,
            &effective_keeper_thread_token.value),
            "OpenThreadToken(effective genuine bootstrap LocalService caller)");
        ReportTokenSnapshot(L"broker-bootstrap-localservice-caller-effective-thread",
            effective_keeper_thread_token.value);
        SetLastError(ERROR_SUCCESS);
        keeper_created = keeper_create_appcontainer_token(source_token.value,
            &security, &keeper_appcontainer_raw);
        keeper_create_error = keeper_created ? ERROR_SUCCESS : GetLastError();
        const BOOL keeper_reverted = RevertToSelf();
        const DWORD keeper_revert_error = keeper_reverted ? ERROR_SUCCESS : GetLastError();
        Handle keeper_appcontainer;
        keeper_appcontainer.value = keeper_appcontainer_raw;
        if (!keeper_reverted)
            throw std::runtime_error("RevertToSelf after genuine bootstrap caller test failed;win32=" +
                std::to_string(keeper_revert_error));
        Check(GetExitCodeProcess(keeper_process.value, &keeper_exit),
            "GetExitCodeProcess(LocalService bootstrap token keeper after API call)");
        if (keeper_exit != STILL_ACTIVE)
            throw std::runtime_error("LocalService bootstrap token keeper exited during API comparison");
        AppendReport(L"bootstrap-localservice-caller-isolation=verified;scm-pid=" +
            std::to_wstring(keeper_status.dwProcessId) +
            L";user=S-1-5-19;primary-token=1;restricting-sid-count=0;appcontainer=" +
            (keeper_created ? L"created" : L"failed") +
            L";create-win32=" + std::to_wstring(keeper_create_error) +
            L";revert=1;revert-win32=0;keeper-alive-after=1");

        // Controlled counterfactual: start from the same genuine, unrestricted
        // LocalService keeper primary token, then add only the exact restricting
        // SID set observed on the real Restore SCM source token. No ordinary
        // groups or privileges are adjusted, and neither service token is changed.
        const auto restore_restricting_sids =
            TokenSidList(source_token.value, TokenRestrictedSids);
        std::vector<LocalSid> restore_restricting_sid_storage;
        std::vector<SID_AND_ATTRIBUTES> restore_restricting_sid_entries;
        restore_restricting_sid_storage.reserve(restore_restricting_sids.size());
        restore_restricting_sid_entries.reserve(restore_restricting_sids.size());
        for (const auto& sid_text : restore_restricting_sids) {
            LocalSid sid;
            Check(ConvertStringSidToSidW(sid_text.c_str(), &sid.value),
                "ConvertStringSidToSidW(Restore restricting SID caller control)");
            SID_AND_ATTRIBUTES entry{};
            entry.Sid = sid.value;
            entry.Attributes = 0;
            restore_restricting_sid_entries.push_back(entry);
            restore_restricting_sid_storage.push_back(std::move(sid));
        }
        Handle restricted_keeper_primary;
        SetLastError(ERROR_SUCCESS);
        const BOOL restricted_keeper_created = CreateRestrictedToken(
            keeper_primary.value, 0, 0, nullptr, 0, nullptr,
            static_cast<DWORD>(restore_restricting_sid_entries.size()),
            restore_restricting_sid_entries.empty()
                ? nullptr : restore_restricting_sid_entries.data(),
            &restricted_keeper_primary.value);
        const DWORD restricted_keeper_error =
            restricted_keeper_created ? ERROR_SUCCESS : GetLastError();
        if (!restricted_keeper_created) {
            AppendReport(L"bootstrap-localservice-restricted-caller-control=clone-failed;win32=" +
                std::to_wstring(restricted_keeper_error) +
                L";source-restricting-sid-count=" +
                std::to_wstring(restore_restricting_sids.size()));
        } else {
            const auto observed_restricting_sids =
                TokenSidList(restricted_keeper_primary.value, TokenRestrictedSids);
            bool restricting_sids_match =
                observed_restricting_sids.size() == restore_restricting_sids.size();
            if (restricting_sids_match) {
                for (size_t i = 0; i < restore_restricting_sids.size(); ++i) {
                    if (_wcsicmp(observed_restricting_sids[i].c_str(),
                            restore_restricting_sids[i].c_str()) != 0) {
                        restricting_sids_match = false;
                        break;
                    }
                }
            }
            const bool restricted_user_matches =
                _wcsicmp(TokenUserSid(restricted_keeper_primary.value).c_str(),
                    L"S-1-5-19") == 0;
            if (!restricting_sids_match || !restricted_user_matches) {
                AppendReport(L"bootstrap-localservice-restricted-caller-control=clone-validation-failed;user-localservice=" +
                    std::to_wstring(restricted_user_matches ? 1 : 0) +
                    L";restricting-sids-match=" +
                    std::to_wstring(restricting_sids_match ? 1 : 0) +
                    L";expected-count=" +
                    std::to_wstring(restore_restricting_sids.size()) +
                    L";actual-count=" +
                    std::to_wstring(observed_restricting_sids.size()));
            } else {
                ReportTokenSnapshot(L"broker-bootstrap-localservice-restricted-caller-primary",
                    restricted_keeper_primary.value);
                Handle restricted_keeper_impersonation;
                Check(DuplicateTokenEx(restricted_keeper_primary.value,
                    TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                    TokenImpersonation, &restricted_keeper_impersonation.value),
                    "DuplicateTokenEx(restricted genuine LocalService caller)");
                if (!ImpersonateLoggedOnUser(restricted_keeper_impersonation.value))
                    throw std::runtime_error("ImpersonateLoggedOnUser(restricted genuine LocalService caller) failed;win32=" +
                        std::to_string(GetLastError()));
                BOOL restricted_created = FALSE;
                DWORD restricted_create_error = ERROR_SUCCESS;
                HANDLE restricted_appcontainer_raw = nullptr;
                BOOL restricted_reverted = FALSE;
                DWORD restricted_revert_error = ERROR_SUCCESS;
                try {
                    Handle effective_restricted_keeper_thread_token;
                    Check(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE,
                        &effective_restricted_keeper_thread_token.value),
                        "OpenThreadToken(effective restricted genuine LocalService caller)");
                    ReportTokenSnapshot(
                        L"broker-bootstrap-localservice-restricted-caller-effective-thread",
                        effective_restricted_keeper_thread_token.value);
                    SetLastError(ERROR_SUCCESS);
                    restricted_created = keeper_create_appcontainer_token(
                        source_token.value, &security, &restricted_appcontainer_raw);
                    restricted_create_error =
                        restricted_created ? ERROR_SUCCESS : GetLastError();
                } catch (...) {
                    (void)RevertToSelf();
                    throw;
                }
                restricted_reverted = RevertToSelf();
                restricted_revert_error =
                    restricted_reverted ? ERROR_SUCCESS : GetLastError();
                Handle restricted_appcontainer;
                restricted_appcontainer.value = restricted_appcontainer_raw;
                if (!restricted_reverted)
                    throw std::runtime_error("RevertToSelf after restricted genuine LocalService caller test failed;win32=" +
                        std::to_string(restricted_revert_error));
                Check(GetExitCodeProcess(keeper_process.value, &keeper_exit),
                    "GetExitCodeProcess(LocalService bootstrap token keeper after restricted caller API call)");
                if (keeper_exit != STILL_ACTIVE)
                    throw std::runtime_error("LocalService bootstrap token keeper exited during restricted caller comparison");
                AppendReport(L"bootstrap-localservice-restricted-caller-control=verified;user=S-1-5-19;source-restricting-sid-count=" +
                    std::to_wstring(restore_restricting_sids.size()) +
                    L";caller-restricting-sids-match=1;ordinary-groups-and-privileges-adjusted=0;appcontainer=" +
                    (restricted_created ? L"created" : L"failed") +
                    L";create-win32=" + std::to_wstring(restricted_create_error) +
                    L";revert=1;revert-win32=0;keeper-alive-after=1");
            }
        }

        // Identify which individual Restore restricting SID(s) are sufficient
        // to reproduce the failure. Each case is an independent disposable
        // clone of the same genuine unrestricted LocalService keeper token.
        // No real service token, ordinary group, or privilege is modified.
        for (size_t sid_index = 0; sid_index < restore_restricting_sids.size(); ++sid_index) {
            LocalSid single_restricting_sid;
            Check(ConvertStringSidToSidW(restore_restricting_sids[sid_index].c_str(),
                    &single_restricting_sid.value),
                "ConvertStringSidToSidW(single Restore restricting SID caller control)");
            SID_AND_ATTRIBUTES single_restricting_entry{};
            single_restricting_entry.Sid = single_restricting_sid.value;
            single_restricting_entry.Attributes = 0;
            Handle single_sid_keeper_primary;
            SetLastError(ERROR_SUCCESS);
            const BOOL single_sid_clone_created = CreateRestrictedToken(
                keeper_primary.value, 0, 0, nullptr, 0, nullptr, 1,
                &single_restricting_entry, &single_sid_keeper_primary.value);
            const DWORD single_sid_clone_error =
                single_sid_clone_created ? ERROR_SUCCESS : GetLastError();
            if (!single_sid_clone_created) {
                AppendReport(L"bootstrap-localservice-single-restricting-sid-control=index=" +
                    std::to_wstring(sid_index) + L";sid=" +
                    restore_restricting_sids[sid_index] +
                    L";clone-failed;win32=" + std::to_wstring(single_sid_clone_error));
                continue;
            }
            const auto single_sid_observed =
                TokenSidList(single_sid_keeper_primary.value, TokenRestrictedSids);
            const bool single_sid_user_matches =
                _wcsicmp(TokenUserSid(single_sid_keeper_primary.value).c_str(),
                    L"S-1-5-19") == 0;
            const bool single_sid_list_matches =
                single_sid_observed.size() == 1 &&
                _wcsicmp(single_sid_observed.front().c_str(),
                    restore_restricting_sids[sid_index].c_str()) == 0;
            if (!single_sid_user_matches || !single_sid_list_matches) {
                AppendReport(L"bootstrap-localservice-single-restricting-sid-control=index=" +
                    std::to_wstring(sid_index) + L";sid=" +
                    restore_restricting_sids[sid_index] +
                    L";clone-validation-failed;user-localservice=" +
                    std::to_wstring(single_sid_user_matches ? 1 : 0) +
                    L";exact-single-sid=" + std::to_wstring(single_sid_list_matches ? 1 : 0) +
                    L";actual-count=" + std::to_wstring(single_sid_observed.size()));
                continue;
            }
            Handle single_sid_impersonation;
            Check(DuplicateTokenEx(single_sid_keeper_primary.value,
                TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                TokenImpersonation, &single_sid_impersonation.value),
                "DuplicateTokenEx(single-SID genuine LocalService caller)");
            if (!ImpersonateLoggedOnUser(single_sid_impersonation.value))
                throw std::runtime_error("ImpersonateLoggedOnUser(single-SID genuine LocalService caller) failed;win32=" +
                    std::to_string(GetLastError()));
            BOOL single_sid_created = FALSE;
            DWORD single_sid_create_error = ERROR_SUCCESS;
            HANDLE single_sid_appcontainer_raw = nullptr;
            try {
                Handle effective_single_sid_thread_token;
                Check(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE,
                    &effective_single_sid_thread_token.value),
                    "OpenThreadToken(effective single-SID genuine LocalService caller)");
                ReportTokenSnapshot(
                    (L"broker-bootstrap-localservice-single-restricting-sid-caller-" +
                        std::to_wstring(sid_index)).c_str(),
                    effective_single_sid_thread_token.value);
                SetLastError(ERROR_SUCCESS);
                single_sid_created = keeper_create_appcontainer_token(
                    source_token.value, &security, &single_sid_appcontainer_raw);
                single_sid_create_error =
                    single_sid_created ? ERROR_SUCCESS : GetLastError();
            } catch (...) {
                (void)RevertToSelf();
                throw;
            }
            const BOOL single_sid_reverted = RevertToSelf();
            const DWORD single_sid_revert_error =
                single_sid_reverted ? ERROR_SUCCESS : GetLastError();
            Handle single_sid_appcontainer;
            single_sid_appcontainer.value = single_sid_appcontainer_raw;
            if (!single_sid_reverted)
                throw std::runtime_error("RevertToSelf after single-SID LocalService caller test failed;win32=" +
                    std::to_string(single_sid_revert_error));
            Check(GetExitCodeProcess(keeper_process.value, &keeper_exit),
                "GetExitCodeProcess(LocalService keeper after single-SID caller test)");
            if (keeper_exit != STILL_ACTIVE)
                throw std::runtime_error("LocalService keeper exited during single-SID caller comparison");
            AppendReport(L"bootstrap-localservice-single-restricting-sid-control=index=" +
                std::to_wstring(sid_index) + L";sid=" +
                restore_restricting_sids[sid_index] +
                L";verified=1;appcontainer=" +
                (single_sid_created ? L"created" : L"failed") +
                L";create-win32=" + std::to_wstring(single_sid_create_error) +
                L";revert=1;revert-win32=0;keeper-alive-after=1");
        }

        // Control: use a valid synthetic restricting SID that is not present
        // in the keeper's ordinary groups. This distinguishes a general
        // restricted-token effect from a property of the four Restore SIDs.
        const std::wstring synthetic_restricting_sid_text =
            L"S-1-5-21-111111111-222222222-333333333-4444";
        LocalSid synthetic_restricting_sid;
        Check(ConvertStringSidToSidW(synthetic_restricting_sid_text.c_str(),
                &synthetic_restricting_sid.value),
            "ConvertStringSidToSidW(synthetic restricting SID control)");
        SID_AND_ATTRIBUTES synthetic_restricting_entry{};
        synthetic_restricting_entry.Sid = synthetic_restricting_sid.value;
        synthetic_restricting_entry.Attributes = 0;
        Handle synthetic_sid_keeper_primary;
        SetLastError(ERROR_SUCCESS);
        const BOOL synthetic_sid_clone_created = CreateRestrictedToken(
            keeper_primary.value, 0, 0, nullptr, 0, nullptr, 1,
            &synthetic_restricting_entry, &synthetic_sid_keeper_primary.value);
        const DWORD synthetic_sid_clone_error =
            synthetic_sid_clone_created ? ERROR_SUCCESS : GetLastError();
        if (!synthetic_sid_clone_created)
            throw std::runtime_error("CreateRestrictedToken(synthetic restricting SID control) failed;win32=" +
                std::to_string(synthetic_sid_clone_error));
        const auto synthetic_sid_observed =
            TokenSidList(synthetic_sid_keeper_primary.value, TokenRestrictedSids);
        const auto synthetic_sid_ordinary_groups =
            TokenSidList(synthetic_sid_keeper_primary.value, TokenGroups);
        const bool synthetic_sid_user_matches =
            _wcsicmp(TokenUserSid(synthetic_sid_keeper_primary.value).c_str(),
                L"S-1-5-19") == 0;
        const bool synthetic_sid_list_matches =
            synthetic_sid_observed.size() == 1 &&
            _wcsicmp(synthetic_sid_observed.front().c_str(),
                synthetic_restricting_sid_text.c_str()) == 0;
        const bool synthetic_sid_absent_from_groups =
            std::none_of(synthetic_sid_ordinary_groups.begin(),
                synthetic_sid_ordinary_groups.end(),
                [&](const std::wstring& sid) {
                    return _wcsicmp(sid.c_str(),
                        synthetic_restricting_sid_text.c_str()) == 0;
                });
        if (!synthetic_sid_user_matches || !synthetic_sid_list_matches ||
            !synthetic_sid_absent_from_groups)
            throw std::runtime_error("Synthetic restricting SID caller clone failed exact validation");
        Handle synthetic_sid_impersonation;
        Check(DuplicateTokenEx(synthetic_sid_keeper_primary.value,
            TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
            TokenImpersonation, &synthetic_sid_impersonation.value),
            "DuplicateTokenEx(synthetic restricting SID caller)");
        if (!ImpersonateLoggedOnUser(synthetic_sid_impersonation.value))
            throw std::runtime_error("ImpersonateLoggedOnUser(synthetic restricting SID caller) failed;win32=" +
                std::to_string(GetLastError()));
        BOOL synthetic_sid_created = FALSE;
        DWORD synthetic_sid_create_error = ERROR_SUCCESS;
        HANDLE synthetic_sid_appcontainer_raw = nullptr;
        try {
            Handle effective_synthetic_sid_thread_token;
            Check(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE,
                &effective_synthetic_sid_thread_token.value),
                "OpenThreadToken(effective synthetic restricting SID caller)");
            ReportTokenSnapshot(
                L"broker-bootstrap-localservice-single-restricting-sid-caller-synthetic",
                effective_synthetic_sid_thread_token.value);
            SetLastError(ERROR_SUCCESS);
            synthetic_sid_created = keeper_create_appcontainer_token(
                source_token.value, &security, &synthetic_sid_appcontainer_raw);
            synthetic_sid_create_error =
                synthetic_sid_created ? ERROR_SUCCESS : GetLastError();
        } catch (...) {
            (void)RevertToSelf();
            throw;
        }
        const BOOL synthetic_sid_reverted = RevertToSelf();
        const DWORD synthetic_sid_revert_error =
            synthetic_sid_reverted ? ERROR_SUCCESS : GetLastError();
        Handle synthetic_sid_appcontainer;
        synthetic_sid_appcontainer.value = synthetic_sid_appcontainer_raw;
        if (!synthetic_sid_reverted)
            throw std::runtime_error("RevertToSelf after synthetic restricting SID caller test failed;win32=" +
                std::to_string(synthetic_sid_revert_error));
        Check(GetExitCodeProcess(keeper_process.value, &keeper_exit),
            "GetExitCodeProcess(LocalService keeper after synthetic SID caller test)");
        if (keeper_exit != STILL_ACTIVE)
            throw std::runtime_error("LocalService keeper exited during synthetic SID caller comparison");
        AppendReport(L"bootstrap-localservice-single-restricting-sid-control=index=synthetic;sid=" +
            synthetic_restricting_sid_text +
            L";verified=1;sid-absent-from-ordinary-groups=1;appcontainer=" +
            (synthetic_sid_created ? L"created" : L"failed") +
            L";create-win32=" + std::to_wstring(synthetic_sid_create_error) +
            L";revert=1;revert-win32=0;keeper-alive-after=1");

        // Control: use Everyone as the sole restricting SID. Unlike the
        // synthetic SID, Everyone is already an enabled ordinary group in
        // the genuine LocalService keeper token. This checks whether the
        // failure follows merely from a restricting SID being present, or
        // depends on the SID also being available in the ordinary group set.
        const std::wstring everyone_restricting_sid_text = L"S-1-1-0";
        LocalSid everyone_restricting_sid;
        Check(ConvertStringSidToSidW(everyone_restricting_sid_text.c_str(),
                &everyone_restricting_sid.value),
            "ConvertStringSidToSidW(Everyone restricting SID control)");
        SID_AND_ATTRIBUTES everyone_restricting_entry{};
        everyone_restricting_entry.Sid = everyone_restricting_sid.value;
        everyone_restricting_entry.Attributes = 0;
        Handle everyone_sid_keeper_primary;
        SetLastError(ERROR_SUCCESS);
        const BOOL everyone_sid_clone_created = CreateRestrictedToken(
            keeper_primary.value, 0, 0, nullptr, 0, nullptr, 1,
            &everyone_restricting_entry, &everyone_sid_keeper_primary.value);
        const DWORD everyone_sid_clone_error =
            everyone_sid_clone_created ? ERROR_SUCCESS : GetLastError();
        if (!everyone_sid_clone_created)
            throw std::runtime_error("CreateRestrictedToken(Everyone restricting SID control) failed;win32=" +
                std::to_string(everyone_sid_clone_error));
        const auto everyone_sid_observed =
            TokenSidList(everyone_sid_keeper_primary.value, TokenRestrictedSids);
        const auto everyone_sid_ordinary_groups =
            TokenSidList(everyone_sid_keeper_primary.value, TokenGroups);
        const bool everyone_sid_user_matches =
            _wcsicmp(TokenUserSid(everyone_sid_keeper_primary.value).c_str(),
                L"S-1-5-19") == 0;
        const bool everyone_sid_list_matches =
            everyone_sid_observed.size() == 1 &&
            _wcsicmp(everyone_sid_observed.front().c_str(),
                everyone_restricting_sid_text.c_str()) == 0;
        const bool everyone_sid_is_ordinary_group =
            Contains(everyone_sid_ordinary_groups, everyone_restricting_sid_text) &&
            HasEnabledSid(everyone_sid_keeper_primary.value, TokenGroups,
                everyone_restricting_sid_text);
        if (!everyone_sid_user_matches || !everyone_sid_list_matches ||
            !everyone_sid_is_ordinary_group)
            throw std::runtime_error("Everyone restricting SID caller clone failed exact validation");
        Handle everyone_sid_impersonation;
        Check(DuplicateTokenEx(everyone_sid_keeper_primary.value,
            TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
            TokenImpersonation, &everyone_sid_impersonation.value),
            "DuplicateTokenEx(Everyone restricting SID caller)");
        if (!ImpersonateLoggedOnUser(everyone_sid_impersonation.value))
            throw std::runtime_error("ImpersonateLoggedOnUser(Everyone restricting SID caller) failed;win32=" +
                std::to_string(GetLastError()));
        BOOL everyone_sid_created = FALSE;
        DWORD everyone_sid_create_error = ERROR_SUCCESS;
        HANDLE everyone_sid_appcontainer_raw = nullptr;
        try {
            Handle effective_everyone_sid_thread_token;
            Check(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE,
                &effective_everyone_sid_thread_token.value),
                "OpenThreadToken(effective Everyone restricting SID caller)");
            ReportTokenSnapshot(
                L"broker-bootstrap-localservice-single-restricting-sid-caller-everyone",
                effective_everyone_sid_thread_token.value);
            SetLastError(ERROR_SUCCESS);
            everyone_sid_created = keeper_create_appcontainer_token(
                source_token.value, &security, &everyone_sid_appcontainer_raw);
            everyone_sid_create_error =
                everyone_sid_created ? ERROR_SUCCESS : GetLastError();
        } catch (...) {
            (void)RevertToSelf();
            throw;
        }
        const BOOL everyone_sid_reverted = RevertToSelf();
        const DWORD everyone_sid_revert_error =
            everyone_sid_reverted ? ERROR_SUCCESS : GetLastError();
        Handle everyone_sid_appcontainer;
        everyone_sid_appcontainer.value = everyone_sid_appcontainer_raw;
        if (!everyone_sid_reverted)
            throw std::runtime_error("RevertToSelf after Everyone restricting SID caller test failed;win32=" +
                std::to_string(everyone_sid_revert_error));
        Check(GetExitCodeProcess(keeper_process.value, &keeper_exit),
            "GetExitCodeProcess(LocalService keeper after Everyone restricting SID caller test)");
        if (keeper_exit != STILL_ACTIVE)
            throw std::runtime_error("LocalService keeper exited during Everyone restricting SID caller comparison");
        AppendReport(L"bootstrap-localservice-single-restricting-sid-control=index=everyone;sid=" +
            everyone_restricting_sid_text +
            L";verified=1;sid-enabled-in-ordinary-groups=1;appcontainer=" +
            (everyone_sid_created ? L"created" : L"failed") +
            L";create-win32=" + std::to_wstring(everyone_sid_create_error) +
            L";revert=1;revert-win32=0;keeper-alive-after=1");


    // Control: create a filtered LocalService token with no restricting SIDs.
    const std::wstring filtered_control_sid_text = L"S-1-5-32-545";
    LocalSid filtered_control_sid;
    Check(ConvertStringSidToSidW(filtered_control_sid_text.c_str(),
        &filtered_control_sid.value),
        "ConvertStringSidToSidW(no-restricting-SIDs filtered-token control)");
    if (!Contains(TokenSidList(keeper_primary.value, TokenGroups),
            filtered_control_sid_text) ||
        !HasEnabledSid(keeper_primary.value, TokenGroups,
            filtered_control_sid_text))
        throw std::runtime_error("LocalService keeper does not have the expected enabled BUILTIN\\Users group");
    SID_AND_ATTRIBUTES filtered_control_disabled_sid{};
    filtered_control_disabled_sid.Sid = filtered_control_sid.value;
    filtered_control_disabled_sid.Attributes = 0;
    Handle no_restricting_sids_keeper_primary;
    SetLastError(ERROR_SUCCESS);
    const BOOL no_restricting_sids_clone_created = CreateRestrictedToken(
        keeper_primary.value, 0, 1, &filtered_control_disabled_sid,
        0, nullptr, 0, nullptr, &no_restricting_sids_keeper_primary.value);
    const DWORD no_restricting_sids_clone_error =
        no_restricting_sids_clone_created ? ERROR_SUCCESS : GetLastError();
    if (!no_restricting_sids_clone_created)
        throw std::runtime_error("CreateRestrictedToken(no restricting SIDs filtered control) failed;win32=" +
            std::to_string(no_restricting_sids_clone_error));
    const auto no_restricting_sids_observed =
        TokenSidList(no_restricting_sids_keeper_primary.value, TokenRestrictedSids);
    const auto no_restricting_sids_groups =
        TokenSidList(no_restricting_sids_keeper_primary.value, TokenGroups);
    const bool no_restricting_sids_user_matches =
        _wcsicmp(TokenUserSid(no_restricting_sids_keeper_primary.value).c_str(),
            L"S-1-5-19") == 0;
    const bool filtered_control_sid_present =
        Contains(no_restricting_sids_groups, filtered_control_sid_text);
    const bool filtered_control_sid_deny_only =
        HasDenyOnlySid(no_restricting_sids_keeper_primary.value, TokenGroups,
            filtered_control_sid_text);
    const bool filtered_control_sid_not_enabled =
        !HasEnabledSid(no_restricting_sids_keeper_primary.value, TokenGroups,
            filtered_control_sid_text);
    if (!no_restricting_sids_user_matches ||
        !no_restricting_sids_observed.empty() ||
        !filtered_control_sid_present || !filtered_control_sid_deny_only ||
        !filtered_control_sid_not_enabled)
        throw std::runtime_error("No-restricting-SIDs filtered LocalService token failed exact validation");
    Handle no_restricting_sids_impersonation;
    Check(DuplicateTokenEx(no_restricting_sids_keeper_primary.value,
        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
        TokenImpersonation, &no_restricting_sids_impersonation.value),
        "DuplicateTokenEx(no restricting SIDs filtered caller)");
    if (!ImpersonateLoggedOnUser(no_restricting_sids_impersonation.value))
        throw std::runtime_error("ImpersonateLoggedOnUser(no restricting SIDs filtered caller) failed;win32=" +
            std::to_string(GetLastError()));
    BOOL no_restricting_sids_appcontainer_created = FALSE;
    DWORD no_restricting_sids_create_error = ERROR_SUCCESS;
    HANDLE no_restricting_sids_appcontainer_raw = nullptr;
    try {
        Handle effective_no_restricting_sids_thread_token;
        Check(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE,
            &effective_no_restricting_sids_thread_token.value),
            "OpenThreadToken(effective no restricting SIDs filtered caller)");
        ReportTokenSnapshot(
            L"broker-bootstrap-localservice-single-restricting-sid-caller-no-restricting-sids",
            effective_no_restricting_sids_thread_token.value);
        SetLastError(ERROR_SUCCESS);
        no_restricting_sids_appcontainer_created = keeper_create_appcontainer_token(
            source_token.value, &security, &no_restricting_sids_appcontainer_raw);
        no_restricting_sids_create_error =
            no_restricting_sids_appcontainer_created ? ERROR_SUCCESS : GetLastError();
    } catch (...) {
        (void)RevertToSelf();
        throw;
    }
    const BOOL no_restricting_sids_reverted = RevertToSelf();
    const DWORD no_restricting_sids_revert_error =
        no_restricting_sids_reverted ? ERROR_SUCCESS : GetLastError();
    Handle no_restricting_sids_appcontainer;
    no_restricting_sids_appcontainer.value = no_restricting_sids_appcontainer_raw;
    if (!no_restricting_sids_reverted)
        throw std::runtime_error("RevertToSelf after no restricting SIDs filtered caller test failed;win32=" +
            std::to_string(no_restricting_sids_revert_error));
    Check(GetExitCodeProcess(keeper_process.value, &keeper_exit),
        "GetExitCodeProcess(LocalService keeper after no restricting SIDs filtered caller test)");
    if (keeper_exit != STILL_ACTIVE)
        throw std::runtime_error("LocalService keeper exited during no restricting SIDs filtered caller comparison");
    AppendReport(L"bootstrap-localservice-single-restricting-sid-control=index=none;user=S-1-5-19;verified=1;restricted-sid-count=0;disabled-group=" + filtered_control_sid_text +
        L";disabled-group-present=1;disabled-group-deny-only=1;disabled-group-enabled=0;appcontainer=" +
        (no_restricting_sids_appcontainer_created ? L"created" : L"failed") +
        L";create-win32=" + std::to_wstring(no_restricting_sids_create_error) +
        L";revert=1;revert-win32=0;keeper-alive-after=1");

    // Primary-process control: launch a disposable child whose actual primary
    // process token is either the unrestricted LocalService keeper token or
    // the one-synthetic-restricting-SID clone. The child calls
    // CreateAppContainerToken using its own process token as the source token.
    // This removes SYSTEM-broker thread impersonation from the comparison.
    auto run_primary_caller_process_control =
        [&](const wchar_t* label, HANDLE source_primary,
            const std::vector<std::wstring>& expected_restricting_sids,
            const wchar_t* expected_user_sid, bool use_restore_source_token = false,
            unsigned long thread_impersonation_mode = 0,
            bool use_unrestricted_source_token = false) {
            const bool use_inherited_source_token =
                use_restore_source_token || use_unrestricted_source_token;
            Handle launch_token;
            Check(DuplicateTokenEx(source_primary,
                TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
                nullptr, SecurityImpersonation, TokenPrimary,
                &launch_token.value),
                "DuplicateTokenEx(primary-process caller control token)");

            std::vector<wchar_t> module_path_buffer(32768, L'\0');
            const DWORD module_path_length = GetModuleFileNameW(nullptr,
                module_path_buffer.data(),
                static_cast<DWORD>(module_path_buffer.size()));
            if (!module_path_length ||
                module_path_length >= module_path_buffer.size())
                throw std::runtime_error("GetModuleFileNameW(primary-process caller control) failed;win32=" +
                    std::to_string(GetLastError()));
            const std::wstring module_path(
                module_path_buffer.data(), module_path_length);

            // Read-only effective-access diagnostics for the exact primary
            // token that will launch the child. AccessCheck requires an
            // impersonation token, so derive a query-only duplicate; the
            // process launch continues to use the unchanged primary token.
            Handle accesscheck_token;
            Check(DuplicateTokenEx(launch_token.value, TOKEN_QUERY | TOKEN_IMPERSONATE,
                nullptr, SecurityImpersonation, TokenImpersonation,
                &accesscheck_token.value),
                "DuplicateTokenEx(primary caller path AccessCheck token)");
            const std::filesystem::path executable_path(module_path);
            std::vector<std::filesystem::path> launch_paths;
            launch_paths.push_back(executable_path);
            for (auto parent = executable_path.parent_path(); !parent.empty();
                    parent = parent.parent_path()) {
                launch_paths.push_back(parent);
                if (parent == parent.root_path()) break;
            }
            const GENERIC_MAPPING file_mapping{
                FILE_GENERIC_READ, FILE_GENERIC_WRITE,
                FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
            for (const auto& checked_path : launch_paths) {
                PSECURITY_DESCRIPTOR path_descriptor = nullptr;
                const DWORD descriptor_status = GetNamedSecurityInfoW(
                    const_cast<LPWSTR>(checked_path.c_str()), SE_FILE_OBJECT,
                    DACL_SECURITY_INFORMATION, nullptr, nullptr, nullptr,
                    nullptr, &path_descriptor);
                ACCESS_MASK granted = 0;
                DWORD privilege_bytes = 4096;
                std::vector<BYTE> privilege_storage(privilege_bytes);
                BOOL allowed = FALSE;
                BOOL accesscheck_ok = FALSE;
                DWORD accesscheck_error = ERROR_SUCCESS;
                const bool is_directory = checked_path != executable_path;
                ACCESS_MASK desired = is_directory ? FILE_TRAVERSE :
                    (FILE_GENERIC_READ | FILE_GENERIC_EXECUTE);
                if (descriptor_status == ERROR_SUCCESS && path_descriptor) {
                    MapGenericMask(&desired, const_cast<PGENERIC_MAPPING>(&file_mapping));
                    accesscheck_ok = AccessCheck(path_descriptor,
                        accesscheck_token.value, desired,
                        const_cast<PGENERIC_MAPPING>(&file_mapping),
                        reinterpret_cast<PPRIVILEGE_SET>(privilege_storage.data()),
                        &privilege_bytes, &granted, &allowed);
                    if (!accesscheck_ok) accesscheck_error = GetLastError();
                }
                std::wstring path_record =
                    L"bootstrap-localservice-primary-path-access=case=" +
                    std::wstring(label) + L";kind=" +
                    (is_directory ? L"directory" : L"executable") +
                    L";path=" + checked_path.wstring() +
                    L";descriptor-win32=" + std::to_wstring(descriptor_status) +
                    L";accesscheck-ok=" + std::to_wstring(accesscheck_ok ? 1 : 0) +
                    L";allowed=" + std::to_wstring(accesscheck_ok && allowed ? 1 : 0) +
                    L";desired=0x";
                {
                    std::wstringstream mask;
                    mask << std::hex << desired;
                    path_record += mask.str();
                }
                path_record += L";granted=0x";
                {
                    std::wstringstream mask;
                    mask << std::hex << granted;
                    path_record += mask.str();
                }
                path_record += L";accesscheck-win32=" +
                    std::to_wstring(accesscheck_error);
                AppendReport(path_record);
                if (path_descriptor) LocalFree(path_descriptor);
            }

            Handle inherited_source_token;
            if (use_inherited_source_token) {
                HANDLE inherited_source_token_raw = nullptr;
                const HANDLE api_source_token = use_restore_source_token
                    ? source_token.value : keeper_primary.value;
                Check(DuplicateHandle(GetCurrentProcess(), api_source_token,
                    GetCurrentProcess(), &inherited_source_token_raw,
                    TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
                    TRUE, 0),
                    "DuplicateHandle(inheritable API source token for primary caller child)");
                inherited_source_token.value = inherited_source_token_raw;
            }
            const std::wstring command = L"\"" + module_path +
                L"\" --primary-caller-token-child \"" + g_package_sid +
                L"\" \"" + std::to_wstring(expected_restricting_sids.size()) +
                L"\" \"" + expected_user_sid + L"\" \"" +
                std::to_wstring(reinterpret_cast<uintptr_t>(inherited_source_token.value)) +
                L"\" \"" + g_service_sid + L"\" \"" +
                std::to_wstring(thread_impersonation_mode) + L"\"";
            std::vector<wchar_t> mutable_command(command.begin(), command.end());
            mutable_command.push_back(L'\0');

            Handle child_job;
            child_job.value = CreateJobObjectW(nullptr, nullptr);
            Check(child_job.value != nullptr,
                "CreateJobObjectW(primary-process caller control)");
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION child_limits{};
            child_limits.BasicLimitInformation.LimitFlags =
                JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            Check(SetInformationJobObject(child_job.value,
                JobObjectExtendedLimitInformation, &child_limits,
                sizeof(child_limits)),
                "SetInformationJobObject(primary-process caller kill-on-close)");

            STARTUPINFOEXW startup{};
            startup.StartupInfo.cb = sizeof(startup);
            PROCESS_INFORMATION information{};
            std::vector<BYTE> attribute_storage;
            bool attribute_list_initialized = false;
            BOOL process_created = FALSE;
            DWORD launch_error = ERROR_SUCCESS;
            if (use_inherited_source_token) {
                SIZE_T attribute_bytes = 0;
                (void)InitializeProcThreadAttributeList(nullptr, 1, 0,
                    &attribute_bytes);
                if (attribute_bytes == 0)
                    throw std::runtime_error("InitializeProcThreadAttributeList(size) failed;win32=" +
                        std::to_string(GetLastError()));
                attribute_storage.resize(attribute_bytes);
                startup.lpAttributeList =
                    reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
                        attribute_storage.data());
                if (!InitializeProcThreadAttributeList(startup.lpAttributeList,
                        1, 0, &attribute_bytes))
                    throw std::runtime_error("InitializeProcThreadAttributeList failed;win32=" +
                        std::to_string(GetLastError()));
                attribute_list_initialized = true;
                HANDLE inherited_handles[] = { inherited_source_token.value };
                if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0,
                        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited_handles,
                        sizeof(inherited_handles), nullptr, nullptr)) {
                    const DWORD attribute_error = GetLastError();
                    DeleteProcThreadAttributeList(startup.lpAttributeList);
                    throw std::runtime_error("UpdateProcThreadAttribute(handle list) failed;win32=" +
                        std::to_string(attribute_error));
                }
            }
            const DWORD creation_flags = CREATE_SUSPENDED | CREATE_NO_WINDOW |
                (use_inherited_source_token ? EXTENDED_STARTUPINFO_PRESENT : 0);
            process_created = CreateProcessAsUserW(launch_token.value,
                module_path.c_str(), mutable_command.data(), nullptr, nullptr,
                use_inherited_source_token ? TRUE : FALSE, creation_flags, nullptr,
                g_staging_root.c_str(), &startup.StartupInfo, &information);
            if (!process_created) launch_error = GetLastError();
            if (attribute_list_initialized)
                DeleteProcThreadAttributeList(startup.lpAttributeList);
            if (!process_created) {
                AppendReport(L"bootstrap-localservice-primary-process-caller-control=case=" +
                    std::wstring(label) + L";user=" + expected_user_sid + L";primary-token=1;restricting-sid-count=" +
                    std::to_wstring(expected_restricting_sids.size()) +
                    L";job-contained=0;child-exited=0;api-result=not-launched;launch-win32=" +
                    std::to_wstring(launch_error));
                return;
            }
            Handle child_process;
            child_process.value = information.hProcess;
            Handle child_thread;
            child_thread.value = information.hThread;
            Check(AssignProcessToJobObject(child_job.value, child_process.value),
                "AssignProcessToJobObject(primary-process caller control)");
            BOOL child_in_job = FALSE;
            Check(IsProcessInJob(child_process.value, child_job.value,
                &child_in_job) && child_in_job,
                "IsProcessInJob(primary-process caller control)");

            Handle observed_child_token;
            Check(OpenProcessToken(child_process.value, TOKEN_QUERY,
                &observed_child_token.value),
                "OpenProcessToken(primary-process caller child validation)");
            const auto observed_restricting_sids =
                TokenSidList(observed_child_token.value, TokenRestrictedSids);
            const bool observed_user_matches =
                _wcsicmp(TokenUserSid(observed_child_token.value).c_str(),
                    expected_user_sid) == 0;
            bool observed_restrictions_match =
                observed_restricting_sids.size() == expected_restricting_sids.size();
            for (const auto& expected_sid : expected_restricting_sids) {
                if (!Contains(observed_restricting_sids, expected_sid))
                    observed_restrictions_match = false;
            }
            TOKEN_TYPE observed_type = TokenImpersonation;
            DWORD observed_type_bytes = 0;
            Check(GetTokenInformation(observed_child_token.value, TokenType,
                &observed_type, sizeof(observed_type), &observed_type_bytes),
                "GetTokenInformation(primary-process caller child TokenType)");
            if (!observed_user_matches || !observed_restrictions_match ||
                observed_type_bytes != sizeof(observed_type) ||
                observed_type != TokenPrimary)
                throw std::runtime_error("primary-process caller child token failed exact identity/type/restriction validation");

            if (ResumeThread(child_thread.value) == static_cast<DWORD>(-1))
                throw std::runtime_error("ResumeThread(primary-process caller control) failed;win32=" +
                    std::to_string(GetLastError()));
            const DWORD wait = WaitForSingleObject(child_process.value, 10000);
            if (wait != WAIT_OBJECT_0) {
                const DWORD error = wait == WAIT_FAILED ? GetLastError() : ERROR_TIMEOUT;
                (void)TerminateProcess(child_process.value, ERROR_PROCESS_ABORTED);
                (void)WaitForSingleObject(child_process.value, 5000);
                throw std::runtime_error("primary-process caller child did not exit within bounded wait;win32=" +
                    std::to_string(error));
            }
            DWORD child_exit = MAXDWORD;
            Check(GetExitCodeProcess(child_process.value, &child_exit),
                "GetExitCodeProcess(primary-process caller child)");
            const bool child_api_failed_win32 =
                child_exit >= 0x10000UL && child_exit < 0x20000UL;
            const bool child_api_created =
                child_exit == 0x20000UL ||
                (child_exit >= 0x30000UL && child_exit < 0x40000UL);
            const bool child_output_token_verified = child_exit == 0x20000UL;
            const bool child_output_token_invalid =
                child_exit >= 0x30000UL && child_exit < 0x40000UL;
            const DWORD child_api_error = child_api_failed_win32
                ? child_exit - 0x10000UL : ERROR_SUCCESS;
            const DWORD child_token_validation_error = child_output_token_invalid
                ? child_exit - 0x30000UL : ERROR_SUCCESS;
            AppendReport(L"bootstrap-localservice-primary-process-caller-control=case=" +
                std::wstring(label) + L";user=" + expected_user_sid + L";primary-token=1;restricting-sid-count=" +
                std::to_wstring(observed_restricting_sids.size()) +
                L";job-contained=1;child-exited=1;child-pid=" +
                std::to_wstring(information.dwProcessId) +
                L";child-thread-id=" + std::to_wstring(information.dwThreadId) +
                L";api-result=" +
                (child_api_created ? L"created" :
                    child_api_failed_win32 ? L"failed" : L"not-reached") +
                L";output-token=" +
                (child_output_token_verified ? L"verified" :
                    child_output_token_invalid ? L"invalid" : L"not-checked") +
                L";api-win32=" + std::to_wstring(child_api_error) +
                L";token-validation-code=" +
                std::to_wstring(child_token_validation_error) +
                L";child-exit-code=" + std::to_wstring(child_exit) +
                L";child-exit-code-hex=0x" + [&]() {
                    wchar_t hex[16]{};
                    swprintf_s(hex, L"%08X", child_exit);
                    return std::wstring(hex);
                }());
        };

    // Missing matched control: make the unchanged SCM Restore token the
    // child's actual primary process token AND pass that same token object
    // as CreateAppContainerToken's source handle. This distinguishes a
    // restricted primary caller from the already-tested unrestricted
    // LocalService caller that supplies the exact same source token. The
    // child is disposable, explicitly handle-limited, and Job-contained.
    run_primary_caller_process_control(
        L"restore-source-primary-caller-exact-source",
        source_token.value, restore_restricting_sids, L"S-1-5-19", true);
    // Keep the exact restricted SCM Restore token as the child's primary
    // process token, but pass an unrestricted LocalService token as the API
    // source. This separates caller restrictions from source-token restrictions.
    run_primary_caller_process_control(
        L"restore-restricted-primary-caller-unrestricted-api-source",
        source_token.value, restore_restricting_sids, L"S-1-5-19",
        false, 0, true);

    run_primary_caller_process_control(L"unrestricted", keeper_primary.value,
        std::vector<std::wstring>{}, L"S-1-5-19");
    // Matched source-token/caller-token control: keep the caller as the
    // genuine unrestricted LocalService primary token, but pass the exact
    // unchanged SCM Restore source token through the same single inherited
    // handle path used by the SYSTEM controls. This separates caller-token
    // restrictions from source-token restrictions without changing either
    // token or the production service configuration.
    run_primary_caller_process_control(
        L"bootstrap-localservice-caller-exact-restore-source",
        keeper_primary.value, std::vector<std::wstring>{},
        L"S-1-5-19", true);
    // Hold the process caller constant as the unrestricted LocalService
    // primary token, but install an impersonation token duplicated from the
    // exact unchanged SCM Restore source token on the child thread. This
    // isolates thread impersonation from process-token restrictions while
    // preserving the same explicit inherited source-token handle path.
    run_primary_caller_process_control(
        L"bootstrap-localservice-thread-impersonation-exact-restore-source",
        keeper_primary.value, std::vector<std::wstring>{},
        L"S-1-5-19", true, 1);
    // Keep the exact Restore source token as the API input, but use an
    // unrestricted LocalService impersonation token derived from the child
    // process caller. This distinguishes thread impersonation itself from
    // the restricted composition of the Restore-source impersonation token.
    run_primary_caller_process_control(
        L"bootstrap-localservice-thread-impersonation-unrestricted-exact-restore-source",
        keeper_primary.value, std::vector<std::wstring>{},
        L"S-1-5-19", true, 2);
    // Isolate the four exact Restore-source restricting SIDs in thread
    // impersonation context. Each child keeps the unrestricted LocalService
    // primary process token and the exact unchanged Restore source API input;
    // only its disposable thread impersonation token receives the selected
    // restricting SID(s). Modes 3-6 test one SID each; mode 7 tests all four.
    for (size_t sid_index = 0; sid_index < restore_restricting_sids.size(); ++sid_index) {
        const std::wstring label =
            L"bootstrap-localservice-thread-impersonation-single-restore-restricting-sid-" +
            std::to_wstring(sid_index) + L"-" + restore_restricting_sids[sid_index];
        run_primary_caller_process_control(label.c_str(),
            keeper_primary.value, std::vector<std::wstring>{},
            L"S-1-5-19", true,
            static_cast<unsigned long>(3U + sid_index));
    }
    run_primary_caller_process_control(
        L"bootstrap-localservice-thread-impersonation-all-restore-restricting-sids-derived",
        keeper_primary.value, std::vector<std::wstring>{},
        L"S-1-5-19", true, 7);

    // Everyone has an ordinary-group ACE path on standard Windows resources,
    // unlike the synthetic SID. This makes the restricted primary child a
    // meaningful API test rather than a possible image-loader access denial.
    run_primary_caller_process_control(L"everyone-restricted",
        everyone_sid_keeper_primary.value,
        std::vector<std::wstring>{everyone_restricting_sid_text}, L"S-1-5-19");

    // Separate-process least-privilege control. The child receives a primary
    // SYSTEM token with optional privileges disabled and SYSTEM+Everyone
    // restricting SIDs. It calls CreateAppContainerToken with the unchanged
    // SCM Restore LocalService source token inherited through one explicit
    // disposable handle. The child is suspended, job-contained, token-checked,
    // then resumed by the existing primary-process control helper.
    {
        LocalSid system_sid;
        LocalSid everyone_sid;
        Check(ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value),
            "ConvertStringSidToSidW(reduced SYSTEM primary caller SID)");
        Check(ConvertStringSidToSidW(L"S-1-1-0", &everyone_sid.value),
            "ConvertStringSidToSidW(reduced SYSTEM primary caller Everyone SID)");
        SID_AND_ATTRIBUTES restricting_sids[2]{};
        restricting_sids[0].Sid = system_sid.value;
        restricting_sids[1].Sid = everyone_sid.value;
        HANDLE reduced_system_raw = nullptr;
        SetLastError(ERROR_SUCCESS);
        const BOOL reduced_system_created = CreateRestrictedToken(
            own_token.value, DISABLE_MAX_PRIVILEGE, 0, nullptr, 0, nullptr,
            2, restricting_sids, &reduced_system_raw);
        const DWORD reduced_system_error = reduced_system_created
            ? ERROR_SUCCESS : GetLastError();
        if (!reduced_system_created)
            throw std::runtime_error("CreateRestrictedToken(reduced SYSTEM primary caller) failed;win32=" +
                std::to_string(reduced_system_error));
        Handle reduced_system_primary;
        reduced_system_primary.value = reduced_system_raw;
        const auto actual_reduced_sids = TokenSidList(
            reduced_system_primary.value, TokenRestrictedSids);
        if (_wcsicmp(TokenUserSid(reduced_system_primary.value).c_str(),
                L"S-1-5-18") != 0 ||
            actual_reduced_sids.size() != 2 ||
            !Contains(actual_reduced_sids, L"S-1-5-18") ||
            !Contains(actual_reduced_sids, L"S-1-1-0"))
            throw std::runtime_error("Reduced SYSTEM primary caller token failed exact SID validation");
        ProbeKnownDllSectionAccess(L"system-plus-everyone",
            reduced_system_primary.value);
        run_primary_caller_process_control(L"system-reduced-privileges",
            reduced_system_primary.value,
            std::vector<std::wstring>{L"S-1-5-18", L"S-1-1-0"},
            L"S-1-5-18", true);
    }

    // Matched primary-process control: retain SYSTEM as the sole restricting
    // SID while keeping the same disabled-privilege policy and exact inherited
    // Restore source token. This isolates whether Everyone is required for
    // the successful SYSTEM+Everyone primary-process result.
    {
        LocalSid system_sid;
        Check(ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value),
            "ConvertStringSidToSidW(SYSTEM-only primary caller SID)");
        SID_AND_ATTRIBUTES restricting_sid{};
        restricting_sid.Sid = system_sid.value;
        HANDLE system_only_raw = nullptr;
        SetLastError(ERROR_SUCCESS);
        const BOOL system_only_created = CreateRestrictedToken(
            own_token.value, DISABLE_MAX_PRIVILEGE, 0, nullptr, 0, nullptr,
            1, &restricting_sid, &system_only_raw);
        const DWORD system_only_error = system_only_created
            ? ERROR_SUCCESS : GetLastError();
        if (!system_only_created)
            throw std::runtime_error("CreateRestrictedToken(SYSTEM-only primary caller) failed;win32=" +
                std::to_string(system_only_error));
        Handle system_only_primary;
        system_only_primary.value = system_only_raw;
        const auto actual_system_only_sids = TokenSidList(
            system_only_primary.value, TokenRestrictedSids);
        if (_wcsicmp(TokenUserSid(system_only_primary.value).c_str(),
                L"S-1-5-18") != 0 ||
            actual_system_only_sids.size() != 1 ||
            !Contains(actual_system_only_sids, L"S-1-5-18"))
            throw std::runtime_error("SYSTEM-only primary caller token failed exact SID validation");
        ProbeKnownDllSectionAccess(L"system-only",
            system_only_primary.value);
        run_primary_caller_process_control(L"system-only-restricted",
            system_only_primary.value,
            std::vector<std::wstring>{L"S-1-5-18"},
            L"S-1-5-18", true);
    }

    // Probe each non-SYSTEM allow ACE from the observed KnownDll DACL as
    // the second restricting SID, while retaining SYSTEM as the first.
    // These disposable tokens are used only for read-only NtOpenSection
    // checks; no child process or production token is changed.
    LocalSid known_dll_system_sid;
    Check(ConvertStringSidToSidW(L"S-1-5-18", &known_dll_system_sid.value),
        "ConvertStringSidToSidW(KnownDll DACL SYSTEM restricting SID)");
    struct KnownDllAceCandidate {
        const wchar_t* label;
        const wchar_t* sid;
    };
    const KnownDllAceCandidate known_dll_ace_candidates[] = {
        {L"everyone", L"S-1-1-0"},
        {L"all-application-packages", L"S-1-15-2-1"},
        {L"all-restricted-app-packages", L"S-1-15-2-2"},
        {L"restricted-code", L"S-1-5-12"},
        {L"builtin-administrators", L"S-1-5-32-544"}
    };
    for (const auto& candidate : known_dll_ace_candidates) {
        LocalSid candidate_sid;
        Check(ConvertStringSidToSidW(candidate.sid, &candidate_sid.value),
            "ConvertStringSidToSidW(KnownDll DACL candidate)");
        SID_AND_ATTRIBUTES candidate_entries[2]{};
        candidate_entries[0].Sid = known_dll_system_sid.value;
        candidate_entries[1].Sid = candidate_sid.value;
        HANDLE candidate_raw = nullptr;
        SetLastError(ERROR_SUCCESS);
        if (!CreateRestrictedToken(own_token.value, DISABLE_MAX_PRIVILEGE,
                0, nullptr, 0, nullptr, 2, candidate_entries, &candidate_raw)) {
            const DWORD candidate_create_error = GetLastError();
            AppendReport(L"known-dll-dacl-candidate-token=case=system-plus-dacl-" +
                std::wstring(candidate.label) + L";user=S-1-5-18;restricting-sids=S-1-5-18," +
                std::wstring(candidate.sid) + L";token-creation=failed;win32=" +
                std::to_wstring(candidate_create_error) +
                L";candidate-skipped=1;other-candidates-continue=1");
            continue;
        }
        Handle candidate_primary;
        candidate_primary.value = candidate_raw;
        const auto observed_candidate_sids = TokenSidList(
            candidate_primary.value, TokenRestrictedSids);
        if (_wcsicmp(TokenUserSid(candidate_primary.value).c_str(), L"S-1-5-18") != 0 ||
            observed_candidate_sids.size() != 2 ||
            !Contains(observed_candidate_sids, L"S-1-5-18") ||
            !Contains(observed_candidate_sids, candidate.sid))
            throw std::runtime_error("KnownDll DACL candidate token failed exact restricting-SID validation");
        const std::wstring candidate_label =
            L"system-plus-dacl-" + std::wstring(candidate.label);
        ProbeKnownDllSectionAccess(candidate_label.c_str(), candidate_primary.value);
        AppendReport(L"known-dll-dacl-candidate-token=case=" + candidate_label +
            L";user=S-1-5-18;restricting-sids=S-1-5-18," +
            std::wstring(candidate.sid) + L";exact-validation=passed");
    }

    // Compare with the exact, unchanged primary token obtained from the SCM-
    // authenticated Restore LocalService process. Parent-side validation
    // checks every restricting SID before the child is resumed; the child
    // independently verifies the expected restricting-SID count.
    run_primary_caller_process_control(L"restore-source-exact",
        source_token.value, restore_restricting_sids, L"S-1-5-19");

    // Isolate each original Restore restricting SID in its own disposable
    // LocalService primary-token child. The keeper remains unchanged; each
    // clone adds exactly one restricting SID and is validated before launch.
    for (size_t sid_index = 0; sid_index < restore_restricting_sids.size(); ++sid_index) {
        LocalSid individual_restricting_sid;
        Check(ConvertStringSidToSidW(restore_restricting_sids[sid_index].c_str(),
            &individual_restricting_sid.value),
            "ConvertStringSidToSidW(individual Restore restricting SID child)");
        SID_AND_ATTRIBUTES individual_entry{};
        individual_entry.Sid = individual_restricting_sid.value;
        individual_entry.Attributes = 0;
        Handle individual_restricted_primary;
        Check(CreateRestrictedToken(keeper_primary.value, 0, 0, nullptr, 0,
            nullptr, 1, &individual_entry, &individual_restricted_primary.value),
            "CreateRestrictedToken(individual Restore restricting SID child)");
        const auto observed_individual_sids =
            TokenSidList(individual_restricted_primary.value, TokenRestrictedSids);
        if (observed_individual_sids.size() != 1 ||
            _wcsicmp(observed_individual_sids.front().c_str(),
                restore_restricting_sids[sid_index].c_str()) != 0 ||
            _wcsicmp(TokenUserSid(individual_restricted_primary.value).c_str(),
                L"S-1-5-19") != 0)
            throw std::runtime_error("Individual Restore restricting-SID primary token failed exact validation");
        const std::wstring case_label = L"restore-single-sid-" +
            std::to_wstring(sid_index);
        run_primary_caller_process_control(case_label.c_str(),
            individual_restricted_primary.value,
            std::vector<std::wstring>{restore_restricting_sids[sid_index]}, L"S-1-5-19");
    }

    // Leave-one-out controls retain three of the four exact Restore
    // restricting SIDs. This tests whether any single SID is necessary for
    // the API failure while preserving the primary-process execution path.
    for (size_t omitted_index = 0;
            omitted_index < restore_restricting_sids.size(); ++omitted_index) {
        std::vector<LocalSid> leave_one_out_sid_storage;
        std::vector<SID_AND_ATTRIBUTES> leave_one_out_sid_entries;
        leave_one_out_sid_storage.reserve(restore_restricting_sids.size() - 1);
        leave_one_out_sid_entries.reserve(restore_restricting_sids.size() - 1);
        std::vector<std::wstring> expected_leave_one_out_sids;
        for (size_t sid_index = 0;
                sid_index < restore_restricting_sids.size(); ++sid_index) {
            if (sid_index == omitted_index) continue;
            LocalSid sid;
            Check(ConvertStringSidToSidW(restore_restricting_sids[sid_index].c_str(),
                &sid.value),
                "ConvertStringSidToSidW(Restore leave-one-out restricting SID)");
            SID_AND_ATTRIBUTES entry{};
            entry.Sid = sid.value;
            entry.Attributes = 0;
            leave_one_out_sid_entries.push_back(entry);
            leave_one_out_sid_storage.push_back(std::move(sid));
            expected_leave_one_out_sids.push_back(restore_restricting_sids[sid_index]);
        }
        Handle leave_one_out_primary;
        Check(CreateRestrictedToken(keeper_primary.value, 0, 0, nullptr, 0,
            nullptr, static_cast<DWORD>(leave_one_out_sid_entries.size()),
            leave_one_out_sid_entries.data(), &leave_one_out_primary.value),
            "CreateRestrictedToken(Restore leave-one-out primary child)");
        const auto observed_leave_one_out_sids =
            TokenSidList(leave_one_out_primary.value, TokenRestrictedSids);
        if (observed_leave_one_out_sids.size() != expected_leave_one_out_sids.size() ||
            _wcsicmp(TokenUserSid(leave_one_out_primary.value).c_str(),
                L"S-1-5-19") != 0)
            throw std::runtime_error("Restore leave-one-out primary token failed exact validation");
        for (const auto& expected_sid : expected_leave_one_out_sids) {
            if (!Contains(observed_leave_one_out_sids, expected_sid))
                throw std::runtime_error("Restore leave-one-out primary token has an unexpected restricting-SID set");
        }
        const std::wstring case_label =
            L"restore-without-sid-" + std::to_wstring(omitted_index);
        run_primary_caller_process_control(case_label.c_str(),
            leave_one_out_primary.value, expected_leave_one_out_sids, L"S-1-5-19");
    }
    }


    VerifyLaunchPaths();
    StagingPathPins staging_path_pins;
    PinStagingPaths(staging_path_pins, g_staging_root);
    VerifyStagingPathPins(staging_path_pins, L"before-child");
    BrokerWorkerOwnership rust_worker_ownership;
    AuthenticateSourceServicePipe(source_process.value, source_pid,
        source_token.value, package_sid.value, security, rust_worker_ownership);
    std::wstring canary_path;
    CreateAndVerifyIsolationCanary(local_service_impersonation_token.value,
        package_sid.value, canary_path);
    RegistryCanaryCleanup registry_canary;
    CreateAndVerifyRegistryIsolationCanary(local_service_impersonation_token.value,
        package_sid.value, registry_canary);
    EventCanaryCleanup event_canary;
    CreateAndVerifyEventCanary(local_service_impersonation_token.value, event_canary);
    SectionCanaryCleanup section_canary;
    CreateAndVerifySectionCanary(local_service_impersonation_token.value, section_canary);
    MutexCanaryCleanup mutex_canary;
    CreateAndVerifyMutexCanary(local_service_impersonation_token.value, mutex_canary);
    SemaphoreCanaryCleanup semaphore_canary;
    CreateAndVerifySemaphoreCanary(local_service_impersonation_token.value, semaphore_canary);
    WaitableTimerCanaryCleanup waitable_timer_canary;
    CreateAndVerifyWaitableTimerCanary(local_service_impersonation_token.value, waitable_timer_canary);
    JobObjectCanaryCleanup job_object_canary;
    CreateAndVerifyJobObjectCanary(local_service_impersonation_token.value, job_object_canary);
    VerifyRestrictedSidDualAccessCanary(local_service_impersonation_token.value);
    VerifyProfileDaclShapeCanary(local_service_impersonation_token.value);
    VerifyProfileObjectDaclCanary(local_service_impersonation_token.value);
    const std::wstring command = L"\"" + g_fixture_path +
        L"\" --verify-appcontainer-isolation \"" + canary_path +
        L"\" \"" + registry_canary.path + L"\" \"" + event_canary.name +
        L"\" \"" + section_canary.name + L"\" \"" + mutex_canary.name +
        L"\" \"" + semaphore_canary.name + L"\" \"" + waitable_timer_canary.name +
        L"\" \"" + job_object_canary.name + L"\" \"" + g_marker_path + L"\" --hold-open";
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\0');
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    // Target the exact private desktop created in the LocalService logon
    // session. Its DACL admits the AppContainer package and restricted service SID.
    startup.StartupInfo.lpDesktop = const_cast<LPWSTR>(g_desktop_path.c_str());
    startup.lpAttributeList = attributes.value;
    PROCESS_INFORMATION information{};
    if (!CreateProcessAsUserW(source_token.value, g_fixture_path.c_str(),
            mutable_command.data(), nullptr, nullptr, FALSE,
            CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
            g_staging_root.c_str(), &startup.StartupInfo, &information)) {
        const DWORD error = GetLastError();
        bool impersonated_launch_succeeded = false;
        std::string impersonated_result = "not-run";
        std::string lowbox_token_result = "not-run";

        // Chromium's Windows implementation creates a LowBox token from the
        // restricted LocalService base token while running as SYSTEM, then
        // launches with that token instead of asking LocalService to create
        // an AppContainer process via SECURITY_CAPABILITIES. Test that exact
        // token-construction boundary without changing the source token.
        using CreateAppContainerTokenFunction =
            BOOL (WINAPI *)(HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
        HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
        auto create_appcontainer_token = kernelbase
            ? reinterpret_cast<CreateAppContainerTokenFunction>(
                GetProcAddress(kernelbase, "CreateAppContainerToken"))
            : nullptr;
        if (!create_appcontainer_token) {
            lowbox_token_result = "api-unavailable-win32-" +
                std::to_string(GetLastError());
        } else {
            // Snapshot the actual effective caller token in both contexts.
            // The source token is unchanged; only the caller's thread context
            // differs between the SYSTEM and LocalService-impersonated calls.
            ReportEffectiveCallerSnapshot(L"broker-effective-caller-system");
            ReportEffectiveCallerPrivilegePresence(L"system");
            // Isolate whether CreateAppContainerToken fails because the
            // effective caller is LocalService, rather than because the
            // source-token handle or token contents differ. Keep the broker
            // process as SYSTEM and impersonate the exact LocalService token
            // only for this diagnostic API call.
            HANDLE impersonated_appcontainer_token = nullptr;
            if (!ImpersonateLoggedOnUser(local_service_impersonation_token.value)) {
                AppendReport(L"system-broker-create-appcontainer-token-impersonated-localservice=impersonation-failed;win32=" +
                    std::to_wstring(GetLastError()));
            } else {
                ReportEffectiveCallerSnapshot(L"broker-effective-caller-localservice");
                ReportEffectiveCallerPrivilegePresence(L"localservice");
                SetLastError(ERROR_SUCCESS);
                const BOOL impersonated_created = create_appcontainer_token(
                    source_token.value, &security, &impersonated_appcontainer_token);
                const DWORD impersonated_create_error = impersonated_created
                    ? ERROR_SUCCESS : GetLastError();

                // Missing 2x2 control: keep the exact SCM LocalService caller
                // impersonation, but change only the source token to the
                // broker's already-verified SYSTEM primary token. This
                // distinguishes a caller-context failure from an interaction
                // specific to the SCM Restore source token. Neither token is
                // modified, and any returned AppContainer token is disposable.
                Handle system_source_appcontainer_token;
                SetLastError(ERROR_SUCCESS);
                const BOOL system_source_created = create_appcontainer_token(
                    own_token.value, &security, &system_source_appcontainer_token.value);
                const DWORD system_source_create_error = system_source_created
                    ? ERROR_SUCCESS : GetLastError();
                if (system_source_appcontainer_token.value) {
                    CloseHandle(system_source_appcontainer_token.value);
                    system_source_appcontainer_token.value = nullptr;
                }
                AppendReport(L"system-broker-create-appcontainer-token-system-source-under-localservice=" +
                    std::wstring(system_source_created ? L"success" : L"failed") +
                    L";win32=" + std::to_wstring(system_source_create_error));

                const BOOL impersonation_reverted = RevertToSelf();
                const DWORD impersonation_revert_error = impersonation_reverted
                    ? ERROR_SUCCESS : GetLastError();
                AppendReport(L"system-broker-create-appcontainer-token-impersonated-localservice=" +
                    std::wstring(impersonated_created ? L"success" : L"failed") +
                    L";win32=" + std::to_wstring(impersonated_create_error) +
                    L";revert=" + std::to_wstring(impersonation_reverted ? 1 : 0) +
                    L";revert-win32=" + std::to_wstring(impersonation_revert_error));
                if (impersonated_appcontainer_token)
                    CloseHandle(impersonated_appcontainer_token);
                if (!impersonation_reverted)
                    throw std::runtime_error(
                        "RevertToSelf after impersonated CreateAppContainerToken diagnostic failed;win32=" +
                        std::to_string(impersonation_revert_error));

                // Diagnostic-only caller-level control: derive a
                // SecurityDelegation impersonation token from the verified
                // SCM primary-token handle, which explicitly has
                // TOKEN_DUPLICATE. Do not duplicate the narrower
                // TOKEN_QUERY|TOKEN_IMPERSONATE handle above. This compares
                // the already-tested SecurityImpersonation caller with a
                // SecurityDelegation caller while leaving both source tokens
                // and the actual SCM token unchanged.
                Handle delegation_level_control;
                Check(DuplicateTokenEx(source_token.value,
                    TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                    SecurityDelegation, TokenImpersonation,
                    &delegation_level_control.value),
                    "DuplicateTokenEx(LocalService SecurityDelegation control)");
                SECURITY_IMPERSONATION_LEVEL actual_control_level = SecurityAnonymous;
                DWORD control_level_bytes = 0;
                Check(GetTokenInformation(delegation_level_control.value,
                    TokenImpersonationLevel, &actual_control_level,
                    sizeof(actual_control_level), &control_level_bytes),
                    "GetTokenInformation(SecurityDelegation control level)");
                if (control_level_bytes != sizeof(actual_control_level) ||
                    actual_control_level != SecurityDelegation)
                    throw std::runtime_error(
                        "LocalService caller-level control did not retain SecurityDelegation");

                BOOL control_impersonated = ImpersonateLoggedOnUser(
                    delegation_level_control.value);
                DWORD control_impersonate_error = control_impersonated
                    ? ERROR_SUCCESS : GetLastError();
                BOOL control_system_created = FALSE;
                DWORD control_system_error = ERROR_SUCCESS;
                BOOL control_scm_created = FALSE;
                DWORD control_scm_error = ERROR_SUCCESS;
                if (control_impersonated) {
                    SetLastError(ERROR_SUCCESS);
                    control_system_created = create_appcontainer_token(
                        own_token.value, &security, &system_source_appcontainer_token.value);
                    control_system_error = control_system_created
                        ? ERROR_SUCCESS : GetLastError();
                    if (system_source_appcontainer_token.value) {
                        CloseHandle(system_source_appcontainer_token.value);
                        system_source_appcontainer_token.value = nullptr;
                    }
                    SetLastError(ERROR_SUCCESS);
                    control_scm_created = create_appcontainer_token(
                        source_token.value, &security, &impersonated_appcontainer_token);
                    control_scm_error = control_scm_created
                        ? ERROR_SUCCESS : GetLastError();
                    if (impersonated_appcontainer_token) {
                        CloseHandle(impersonated_appcontainer_token);
                        impersonated_appcontainer_token = nullptr;
                    }
                }
                const BOOL control_reverted = control_impersonated
                    ? RevertToSelf() : TRUE;
                const DWORD control_revert_error = control_reverted
                    ? ERROR_SUCCESS : GetLastError();
                AppendReport(L"system-broker-create-appcontainer-token-security-delegation-caller-control=" +
                    std::wstring(L"level=SecurityDelegation;impersonate=") +
                    (control_impersonated ? L"success" : L"failed") +
                    L";impersonate-win32=" + std::to_wstring(control_impersonate_error) +
                    L";system-source=" + (control_system_created ? L"success" : L"failed") +
                    L";system-win32=" + std::to_wstring(control_system_error) +
                    L";scm-source=" + (control_scm_created ? L"success" : L"failed") +
                    L";scm-win32=" + std::to_wstring(control_scm_error) +
                    L";revert=" + std::to_wstring(control_reverted ? 1 : 0) +
                    L";revert-win32=" + std::to_wstring(control_revert_error));
                if (!control_reverted)
                    throw std::runtime_error(
                        "RevertToSelf after SecurityDelegation caller control failed;win32=" +
                        std::to_string(control_revert_error));
            }

            // Diagnostic-only test of the ordinary Restore service SID group.
            // Derive a disposable copy of the exact SCM token, disable only the
            // service SID in TokenGroups, and verify it remains enabled in
            // TokenRestrictedSids. The real SCM token is never adjusted.
            LocalSid service_sid_for_group_probe;
            Check(ConvertStringSidToSidW(g_service_sid.c_str(),
                &service_sid_for_group_probe.value),
                "ConvertStringSidToSidW(service-SID ordinary-group probe)");
            SID_AND_ATTRIBUTES disabled_service_group{};
            disabled_service_group.Sid = service_sid_for_group_probe.value;
            disabled_service_group.Attributes = 0;

            // This SCM token is already restricted. Preserve its existing
            // restricting-SID set explicitly when adding the deny-only group;
            // asking CreateRestrictedToken to disable a group while supplying
            // no SidsToRestrict returned ERROR_INVALID_PARAMETER (87).
            DWORD service_restricting_bytes = 0;
            SetLastError(ERROR_SUCCESS);
            const BOOL service_restricting_size_queried = GetTokenInformation(
                source_token.value, TokenRestrictedSids, nullptr, 0,
                &service_restricting_bytes);
            const DWORD service_restricting_size_error =
                service_restricting_size_queried ? ERROR_SUCCESS : GetLastError();
            if (service_restricting_size_queried ||
                service_restricting_size_error != ERROR_INSUFFICIENT_BUFFER ||
                service_restricting_bytes < offsetof(TOKEN_GROUPS, Groups))
                throw std::runtime_error(
                    "could not size the SCM source restricting-SID list for the ordinary service-group probe;win32=" +
                    std::to_string(service_restricting_size_error));

            std::vector<BYTE> service_restricting_buffer(service_restricting_bytes);
            SetLastError(ERROR_SUCCESS);
            if (!GetTokenInformation(source_token.value, TokenRestrictedSids,
                    service_restricting_buffer.data(),
                    static_cast<DWORD>(service_restricting_buffer.size()),
                    &service_restricting_bytes))
                throw std::runtime_error(
                    "could not read the SCM source restricting-SID list for the ordinary service-group probe;win32=" +
                    std::to_string(GetLastError()));

            const auto* service_restricting_groups =
                reinterpret_cast<const TOKEN_GROUPS*>(service_restricting_buffer.data());
            if (service_restricting_groups->GroupCount == 0 ||
                service_restricting_groups->GroupCount >
                    (service_restricting_buffer.size() - offsetof(TOKEN_GROUPS, Groups)) /
                        sizeof(SID_AND_ATTRIBUTES))
                throw std::runtime_error(
                    "SCM source restricting-SID list is empty or malformed for the ordinary service-group probe");

            std::vector<SID_AND_ATTRIBUTES> preserved_service_restricting_sids;
            preserved_service_restricting_sids.reserve(
                service_restricting_groups->GroupCount);
            for (DWORD i = 0; i < service_restricting_groups->GroupCount; ++i) {
                SID_AND_ATTRIBUTES entry{};
                entry.Sid = service_restricting_groups->Groups[i].Sid;
                entry.Attributes = 0;
                preserved_service_restricting_sids.push_back(entry);
            }
            const bool preserved_service_sid_present = std::any_of(
                preserved_service_restricting_sids.begin(),
                preserved_service_restricting_sids.end(),
                [&](const SID_AND_ATTRIBUTES& entry) {
                    return EqualSid(entry.Sid, service_sid_for_group_probe.value) != FALSE;
                });
            if (!preserved_service_sid_present)
                throw std::runtime_error(
                    "SCM source restricting-SID list omitted the Restore service SID");

            HANDLE disabled_service_group_clone_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL disabled_service_group_clone_created = CreateRestrictedToken(
                source_token.value, 0, 1, &disabled_service_group,
                0, nullptr,
                static_cast<DWORD>(preserved_service_restricting_sids.size()),
                preserved_service_restricting_sids.data(),
                &disabled_service_group_clone_raw);
            const DWORD disabled_service_group_clone_error =
                disabled_service_group_clone_created ? ERROR_SUCCESS : GetLastError();
            std::wstring disabled_service_group_probe =
                L"system-broker-service-sid-disabled-ordinary-group-clone=" +
                std::wstring(disabled_service_group_clone_created ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(disabled_service_group_clone_error);
            if (disabled_service_group_clone_created) {
                Handle disabled_service_group_clone;
                disabled_service_group_clone.value = disabled_service_group_clone_raw;
                ReportTokenSnapshot(L"broker-source-service-sid-disabled-ordinary-group-clone",
                    disabled_service_group_clone.value);
                const auto disabled_groups =
                    TokenSidList(disabled_service_group_clone.value, TokenGroups);
                const auto disabled_restricting_sids =
                    TokenSidList(disabled_service_group_clone.value, TokenRestrictedSids);
                const bool service_sid_group_present =
                    Contains(disabled_groups, g_service_sid);
                const bool service_sid_group_enabled =
                    HasEnabledSid(disabled_service_group_clone.value, TokenGroups, g_service_sid);
                const bool service_sid_restricting_present =
                    Contains(disabled_restricting_sids, g_service_sid);
                const bool service_sid_restricting_enabled =
                    HasEnabledSid(disabled_service_group_clone.value,
                        TokenRestrictedSids, g_service_sid);
                disabled_service_group_probe +=
                    L";ordinary-group-present=" + std::wstring(service_sid_group_present ? L"1" : L"0") +
                    L";ordinary-group-enabled=" + std::wstring(service_sid_group_enabled ? L"1" : L"0") +
                    L";restricting-sid-present=" + std::wstring(service_sid_restricting_present ? L"1" : L"0") +
                    L";restricting-sid-enabled=" + std::wstring(service_sid_restricting_enabled ? L"1" : L"0");
                if (service_sid_group_present && !service_sid_group_enabled &&
                    service_sid_restricting_present && service_sid_restricting_enabled) {
                    HANDLE disabled_group_appcontainer = nullptr;
                    BOOL disabled_group_created = FALSE;
                    DWORD disabled_group_create_error = ERROR_SUCCESS;
                    if (ImpersonateLoggedOnUser(disabled_service_group_clone.value)) {
                        SetLastError(ERROR_SUCCESS);
                        // First retain the original SCM token as the source handle.
                        // Then repeat with the disposable disabled-group clone as BOTH
                        // the effective caller and the CreateAppContainerToken source.
                        // This distinguishes caller-context effects from source-token
                        // group composition without mutating the SCM-owned token.
                        disabled_group_created = create_appcontainer_token(
                            source_token.value, &security, &disabled_group_appcontainer);
                        disabled_group_create_error = disabled_group_created
                            ? ERROR_SUCCESS : GetLastError();
                        if (disabled_group_appcontainer) {
                            CloseHandle(disabled_group_appcontainer);
                            disabled_group_appcontainer = nullptr;
                        }
                        HANDLE disabled_group_clone_appcontainer = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL disabled_group_clone_created = create_appcontainer_token(
                            disabled_service_group_clone.value, &security,
                            &disabled_group_clone_appcontainer);
                        const DWORD disabled_group_clone_create_error =
                            disabled_group_clone_created ? ERROR_SUCCESS : GetLastError();
                        if (disabled_group_clone_appcontainer)
                            CloseHandle(disabled_group_clone_appcontainer);
                        const BOOL reverted = RevertToSelf();
                        const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                        disabled_service_group_probe +=
                            L";impersonation=success;create-appcontainer-token=" +
                            std::wstring(disabled_group_created ? L"success" : L"failed") +
                            L";win32=" + std::to_wstring(disabled_group_create_error) +
                            L";clone-source-create-appcontainer-token=" +
                            std::wstring(disabled_group_clone_created ? L"success" : L"failed") +
                            L";clone-source-win32=" + std::to_wstring(disabled_group_clone_create_error) +
                            L";revert=" + std::wstring(reverted ? L"1" : L"0") +
                            L";revert-win32=" + std::to_wstring(revert_error);
                        if (!reverted) {
                            if (disabled_group_appcontainer)
                                CloseHandle(disabled_group_appcontainer);
                            throw std::runtime_error(
                                "RevertToSelf after disabled ordinary service-SID probe failed;win32=" +
                                std::to_string(revert_error));
                        }
                    } else {
                        disabled_service_group_probe +=
                            L";impersonation=failed;win32=" + std::to_wstring(GetLastError());
                    }
                    if (disabled_group_appcontainer)
                        CloseHandle(disabled_group_appcontainer);
                } else {
                    disabled_service_group_probe += L";api-test=skipped;reason=clone-token-shape-mismatch";
                }
            }
            AppendReport(L"system-broker-" + disabled_service_group_probe);

            // Test whether the source token handle's granted access mask is
            // the remaining difference. The SCM handle is intentionally opened
            // with a narrow access mask; duplicate the same primary token with
            // TOKEN_ALL_ACCESS, verify its identity and token shape, and retry
            // under the same LocalService caller context. This is diagnostic
            // only: neither the SCM token nor its privileges are modified.
            Handle expanded_access_source_token;
            SetLastError(ERROR_SUCCESS);
            const BOOL expanded_access_duplicate_created = DuplicateTokenEx(
                source_token.value, TOKEN_ALL_ACCESS, nullptr,
                SecurityImpersonation, TokenPrimary,
                &expanded_access_source_token.value);
            const DWORD expanded_access_duplicate_error =
                expanded_access_duplicate_created ? ERROR_SUCCESS : GetLastError();
            std::wstring expanded_access_probe =
                L"system-broker-expanded-access-source-token=" +
                std::wstring(expanded_access_duplicate_created ? L"duplicated" : L"failed") +
                L";win32=" + std::to_wstring(expanded_access_duplicate_error);
            if (expanded_access_duplicate_created) {
                ReportTokenSnapshot(L"broker-source-expanded-access-duplicate",
                    expanded_access_source_token.value);
                const bool same_user =
                    _wcsicmp(TokenUserSid(expanded_access_source_token.value).c_str(),
                        TokenUserSid(source_token.value).c_str()) == 0;
                const bool same_groups =
                    FormatSidAttributes(expanded_access_source_token.value, TokenGroups) ==
                    FormatSidAttributes(source_token.value, TokenGroups);
                const bool same_restricting_sids =
                    FormatSidAttributes(expanded_access_source_token.value, TokenRestrictedSids) ==
                    FormatSidAttributes(source_token.value, TokenRestrictedSids);
                expanded_access_probe +=
                    L";same-user=" + std::wstring(same_user ? L"1" : L"0") +
                    L";same-groups-and-attributes=" + std::wstring(same_groups ? L"1" : L"0") +
                    L";same-restricting-sids-and-attributes=" +
                    std::wstring(same_restricting_sids ? L"1" : L"0");
                if (!same_user || !same_groups || !same_restricting_sids)
                    throw std::runtime_error(
                        "expanded-access source-token duplicate changed token identity or SID composition");
                HANDLE expanded_access_appcontainer = nullptr;
                BOOL expanded_access_created = FALSE;
                DWORD expanded_access_create_error = ERROR_SUCCESS;
                if (ImpersonateLoggedOnUser(local_service_impersonation_token.value)) {
                    SetLastError(ERROR_SUCCESS);
                    expanded_access_created = create_appcontainer_token(
                        expanded_access_source_token.value, &security,
                        &expanded_access_appcontainer);
                    expanded_access_create_error = expanded_access_created
                        ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    expanded_access_probe +=
                        L";impersonation=success;create-appcontainer-token=" +
                        std::wstring(expanded_access_created ? L"success" : L"failed") +
                        L";create-win32=" + std::to_wstring(expanded_access_create_error) +
                        L";revert=" + std::to_wstring(reverted ? 1 : 0) +
                        L";revert-win32=" + std::to_wstring(revert_error);
                    if (!reverted) {
                        if (expanded_access_appcontainer)
                            CloseHandle(expanded_access_appcontainer);
                        throw std::runtime_error(
                            "RevertToSelf after expanded-access source-token probe failed;win32=" +
                            std::to_string(revert_error));
                    }
                } else {
                    expanded_access_probe +=
                        L";impersonation=failed;win32=" + std::to_wstring(GetLastError());
                }
                if (expanded_access_appcontainer)
                    CloseHandle(expanded_access_appcontainer);
            }
            AppendReport(L"system-broker-" + expanded_access_probe);

            // Repeat the impersonated caller-context test with a duplicate
            // handle to the exact same SCM token object. The previous test
            // used the original broker handle; #195 proved that a same-access
            // DuplicateHandle can successfully feed CreateAppContainerToken
            // when the broker is running as SYSTEM. This isolates whether that
            // handle duplication also changes the result under LocalService
            // impersonation, without creating a new token object.
            HANDLE impersonated_same_object_handle = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL impersonated_same_object_duplicated = DuplicateHandle(
                GetCurrentProcess(), source_token.value, GetCurrentProcess(),
                &impersonated_same_object_handle, 0, FALSE, DUPLICATE_SAME_ACCESS);
            const DWORD impersonated_same_object_duplicate_error =
                impersonated_same_object_duplicated ? ERROR_SUCCESS : GetLastError();
            std::wstring impersonated_same_object_result =
                L"system-broker-impersonated-same-object-handle=" +
                std::wstring(impersonated_same_object_duplicated ? L"duplicated" : L"failed") +
                L";win32=" + std::to_wstring(impersonated_same_object_duplicate_error);
            if (impersonated_same_object_duplicated) {
                HANDLE impersonated_same_object_appcontainer = nullptr;
                BOOL impersonated_same_object_created = FALSE;
                DWORD impersonated_same_object_create_error = ERROR_SUCCESS;
                if (ImpersonateLoggedOnUser(local_service_impersonation_token.value)) {
                    SetLastError(ERROR_SUCCESS);
                    impersonated_same_object_created = create_appcontainer_token(
                        impersonated_same_object_handle, &security,
                        &impersonated_same_object_appcontainer);
                    impersonated_same_object_create_error = impersonated_same_object_created
                        ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    impersonated_same_object_result +=
                        L";same-object-appcontainer-under-localservice=" +
                        std::wstring(impersonated_same_object_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(impersonated_same_object_create_error) +
                        L";revert=" + std::to_wstring(reverted ? 1 : 0) +
                        L";revert-win32=" + std::to_wstring(revert_error);
                    if (!reverted)
                        throw std::runtime_error(
                            "RevertToSelf after same-object AppContainer diagnostic failed;win32=" +
                            std::to_string(revert_error));
                } else {
                    impersonated_same_object_result +=
                        L";impersonation=failed;win32=" + std::to_wstring(GetLastError());
                }
                if (impersonated_same_object_appcontainer)
                    CloseHandle(impersonated_same_object_appcontainer);
                CloseHandle(impersonated_same_object_handle);
            }
            AppendReport(L"system-broker-" + impersonated_same_object_result);

            // Isolate whether ERROR_INVALID_PARAMETER comes from the API
            // call itself or from the SCM-created restricted source token.
            // All tokens below are disposable diagnostic derivatives.
            auto restricted_token_probe = [&](const wchar_t* label, HANDLE input,
                PSID sid_to_disable) -> std::wstring {
                SID_AND_ATTRIBUTES disabled_sid{};
                disabled_sid.Sid = sid_to_disable;
                HANDLE output = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL created = CreateRestrictedToken(input, 0,
                    sid_to_disable ? 1 : 0,
                    sid_to_disable ? &disabled_sid : nullptr,
                    0, nullptr, 0, nullptr, &output);
                const DWORD error = created ? ERROR_SUCCESS : GetLastError();
                std::wstring result = std::wstring(label) + L"=" +
                    (created ? L"created" : L"failed") +
                    L";win32=" + std::to_wstring(error);
                if (output) CloseHandle(output);
                return result;
            };

            const std::wstring system_clone_result =
                restricted_token_probe(L"system-token-clone", own_token.value, nullptr);

            // Test the exact SCM token handle before and after token duplication.
            // The previous diagnostic only tested a DuplicateTokenEx-produced
            // primary token with TOKEN_ADJUST_GROUPS; these controls isolate
            // whether that conversion or access mask changes the API outcome.
            LocalSid write_restricted_sid;
            Check(ConvertStringSidToSidW(L"S-1-5-33", &write_restricted_sid.value),
                "ConvertStringSidToSidW(Write Restricted SID)");
            std::wstring source_probe_result =
                restricted_token_probe(L"scm-source-direct-clone",
                    source_token.value, nullptr);
            source_probe_result += L";" +
                restricted_token_probe(L"scm-source-direct-disable-write-restricted",
                    source_token.value, write_restricted_sid.value);

            // Duplicate only the HANDLE, not the token object. This preserves
            // the exact SCM token object and its granted access mask, isolating
            // handle identity from DuplicateTokenEx token-object duplication.
            HANDLE same_token_handle_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL same_token_handle_created = DuplicateHandle(
                GetCurrentProcess(), source_token.value, GetCurrentProcess(),
                &same_token_handle_raw, 0, FALSE, DUPLICATE_SAME_ACCESS);
            const DWORD same_token_handle_error = same_token_handle_created
                ? ERROR_SUCCESS : GetLastError();
            std::wstring same_token_handle_result =
                L"scm-source-same-object-handle=" +
                std::wstring(same_token_handle_created ? L"duplicated" : L"failed") +
                L";win32=" + std::to_wstring(same_token_handle_error);
            if (same_token_handle_created) {
                HANDLE same_token_appcontainer = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL same_token_appcontainer_created =
                    create_appcontainer_token(same_token_handle_raw, &security,
                        &same_token_appcontainer);
                const DWORD same_token_appcontainer_error =
                    same_token_appcontainer_created ? ERROR_SUCCESS : GetLastError();
                same_token_handle_result +=
                    L";same-object-appcontainer=" +
                    std::wstring(same_token_appcontainer_created ? L"created" : L"failed") +
                    L";win32=" + std::to_wstring(same_token_appcontainer_error);
                if (same_token_appcontainer)
                    CloseHandle(same_token_appcontainer);
                CloseHandle(same_token_handle_raw);
            }
            source_probe_result += L";" + same_token_handle_result;

            // Compare restricted-token creation using minimally requested
            // versus all-access duplicate handles. This isolates handle rights
            // without changing the SCM source token or production behavior.
            // Test CreateAppContainerToken directly on unmodified duplicates
            // of the SCM token. This distinguishes a duplicate-handle/token-type
            // effect from the additional CreateRestrictedToken transformation.
            auto direct_duplicate_appcontainer_probe =
                [&](const wchar_t* label, HANDLE input) -> std::wstring {
                    HANDLE output = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL created = create_appcontainer_token(
                        input, &security, &output);
                    const DWORD error = created ? ERROR_SUCCESS : GetLastError();
                    std::wstring result = std::wstring(label) + L"=" +
                        (created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(error);
                    // Exercise process creation from both token-duplicate forms.
                    // The output AppContainer token must work independently of
                    // whether its source was a primary or impersonation duplicate.
                    const bool primary_duplicate =
                        std::wstring(label) == L"scm-source-primary-direct-appcontainer";
                    const bool impersonation_duplicate =
                        std::wstring(label) == L"scm-source-impersonation-direct-appcontainer";
                    if (created && (primary_duplicate || impersonation_duplicate)) {
                        const std::wstring route = primary_duplicate
                            ? L"primary-duplicate" : L"impersonation-duplicate";
                        Handle appcontainer;
                        appcontainer.value = output;
                        output = nullptr;
                        const std::wstring marker = g_marker_path + L"." + route + L"-probe";
                        (void)DeleteFileW(marker.c_str());
                        const std::wstring line = L"\"" + g_fixture_path +
                            L"\" --write-staging-marker \"" + marker + L"\" --hold-open";
                        std::vector<wchar_t> command(line.begin(), line.end());
                        command.push_back(L'\0');
                        STARTUPINFOW startup{};
                        startup.cb = sizeof(startup);
                        startup.lpDesktop = const_cast<LPWSTR>(g_desktop_path.c_str());
                        PROCESS_INFORMATION pi{};
                        SetLastError(ERROR_SUCCESS);
                        const BOOL launched = CreateProcessAsUserW(appcontainer.value,
                            g_fixture_path.c_str(), command.data(), nullptr, nullptr, FALSE,
                            CREATE_SUSPENDED, nullptr, g_staging_root.c_str(), &startup, &pi);
                        const DWORD launch_error = launched ? ERROR_SUCCESS : GetLastError();
                        result += L";" + route + L"-launch=" +
                            std::wstring(launched ? L"created-suspended" : L"failed") +
                            L";win32=" + std::to_wstring(launch_error);
                        if (!launched) throw std::runtime_error(
                            Utf8(route) + " AppContainer launch failed;win32=" +
                            std::to_string(launch_error));
                        Handle process; process.value = pi.hProcess;
                        Handle thread; thread.value = pi.hThread;
                        try {
                            VerifyChildToken(process.value, source_token.value, package_sid.value);
                            Handle job; job.value = CreateJobObjectW(nullptr, nullptr);
                            Check(job.value != nullptr, "CreateJobObjectW(duplicate probe)");
                            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
                            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                            Check(SetInformationJobObject(job.value, JobObjectExtendedLimitInformation,
                                &limits, sizeof(limits)), "SetInformationJobObject(duplicate probe)");
                            Check(AssignProcessToJobObject(job.value, process.value),
                                "AssignProcessToJobObject(duplicate probe)");
                            BOOL in_job = FALSE;
                            Check(IsProcessInJob(process.value, job.value, &in_job),
                                "IsProcessInJob(duplicate probe)");
                            if (!in_job) throw std::runtime_error("duplicate worker escaped Job Object");
                            if (ResumeThread(thread.value) == static_cast<DWORD>(-1))
                                throw std::runtime_error("ResumeThread(duplicate probe) failed");
                            const ULONGLONG deadline = GetTickCount64() + 5000;
                            bool marker_ok = false;
                            do {
                                if (GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES) {
                                    marker_ok = true; break;
                                }
                                if (WaitForSingleObject(process.value, 0) == WAIT_OBJECT_0) break;
                                Sleep(25);
                            } while (GetTickCount64() < deadline);
                            if (!marker_ok) throw std::runtime_error("duplicate worker marker missing");
                            if (WaitForSingleObject(process.value, 0) != WAIT_TIMEOUT)
                                throw std::runtime_error("duplicate worker exited before job close");
                            Check(CloseHandle(job.value), "CloseHandle(duplicate Job Object)");
                            job.value = nullptr;
                            if (WaitForSingleObject(process.value, 5000) != WAIT_OBJECT_0)
                                throw std::runtime_error("duplicate worker survived Job Object close");
                            DWORD exit_code = STILL_ACTIVE;
                            Check(GetExitCodeProcess(process.value, &exit_code),
                                "GetExitCodeProcess(duplicate worker)");
                            if (exit_code == STILL_ACTIVE)
                                throw std::runtime_error("duplicate worker still active after job close");
                            result += L";" + route + L"-launch-proof=child-token-verified;marker-verified;job-close-terminated-worker";
                            if (!DeleteFileW(marker.c_str()))
                                throw std::runtime_error("duplicate marker cleanup failed");
                        } catch (...) {
                            if (process.value && WaitForSingleObject(process.value, 0) == WAIT_TIMEOUT)
                                (void)TerminateProcess(process.value, ERROR_PROCESS_ABORTED);
                            (void)WaitForSingleObject(process.value, 5000);
                            (void)DeleteFileW(marker.c_str());
                            throw;
                        }
                    }
                    if (output) CloseHandle(output);
                    return result;
                };

            HANDLE duplicated_primary_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL duplicated_primary = DuplicateTokenEx(source_token.value,
                TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
                nullptr, SecurityImpersonation, TokenPrimary,
                &duplicated_primary_raw);
            const DWORD duplicate_primary_error = duplicated_primary
                ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";scm-source-primary-duplicate=" +
                std::wstring(duplicated_primary ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(duplicate_primary_error);
            if (duplicated_primary) {
                Handle duplicated_primary_token;
                duplicated_primary_token.value = duplicated_primary_raw;
                source_probe_result += L";" +
                    direct_duplicate_appcontainer_probe(
                        L"scm-source-primary-direct-appcontainer",
                        duplicated_primary_token.value);
                source_probe_result += L";" +
                    restricted_token_probe(L"scm-source-primary-clone",
                        duplicated_primary_token.value, nullptr);
                source_probe_result += L";" +
                    restricted_token_probe(L"scm-source-primary-disable-write-restricted",
                        duplicated_primary_token.value, write_restricted_sid.value);
            }

            HANDLE all_access_primary_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL all_access_primary = DuplicateTokenEx(source_token.value,
                TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenPrimary,
                &all_access_primary_raw);
            const DWORD all_access_primary_error = all_access_primary
                ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";scm-source-primary-all-access-duplicate=" +
                std::wstring(all_access_primary ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(all_access_primary_error);
            if (all_access_primary) {
                Handle all_access_primary_token;
                all_access_primary_token.value = all_access_primary_raw;
                source_probe_result += L";" +
                    restricted_token_probe(L"scm-source-primary-all-access-clone",
                        all_access_primary_token.value, nullptr);
                source_probe_result += L";" +
                    restricted_token_probe(L"scm-source-primary-all-access-disable-write-restricted",
                        all_access_primary_token.value, write_restricted_sid.value);
            }

            HANDLE duplicated_impersonation_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL duplicated_impersonation = DuplicateTokenEx(source_token.value,
                TOKEN_QUERY | TOKEN_DUPLICATE,
                nullptr, SecurityImpersonation, TokenImpersonation,
                &duplicated_impersonation_raw);
            const DWORD duplicate_impersonation_error = duplicated_impersonation
                ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";scm-source-impersonation-duplicate=" +
                std::wstring(duplicated_impersonation ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(duplicate_impersonation_error);
            if (duplicated_impersonation) {
                Handle duplicated_impersonation_token;
                duplicated_impersonation_token.value = duplicated_impersonation_raw;
                source_probe_result += L";" +
                    direct_duplicate_appcontainer_probe(
                        L"scm-source-impersonation-direct-appcontainer",
                        duplicated_impersonation_token.value);
                source_probe_result += L";" +
                    restricted_token_probe(L"scm-source-impersonation-clone",
                        duplicated_impersonation_token.value, nullptr);
                source_probe_result += L";" +
                    restricted_token_probe(L"scm-source-impersonation-disable-write-restricted",
                        duplicated_impersonation_token.value, write_restricted_sid.value);
            }

            // Compare the Win32 CreateRestrictedToken wrapper with its native
            // NtFilterToken counterpart using the same SCM source and SYSTEM control.
            // These calls request an unchanged token (no filters) and only inspect
            // whether the native filtering entry point accepts each source token.
            using NtFilterTokenFunction = LONG (NTAPI *)(HANDLE, ULONG,
                PTOKEN_GROUPS, PTOKEN_PRIVILEGES, PTOKEN_GROUPS, PHANDLE);
            HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
            auto nt_filter_token = ntdll
                ? reinterpret_cast<NtFilterTokenFunction>(
                    GetProcAddress(ntdll, "NtFilterToken"))
                : nullptr;
            auto native_filter_probe = [&](const wchar_t* label, HANDLE input) -> std::wstring {
                if (!nt_filter_token)
                    return std::wstring(label) + L"=unavailable";
                HANDLE output = nullptr;
                const LONG status = nt_filter_token(input, 0, nullptr, nullptr, nullptr, &output);
                const bool succeeded = status >= 0 && output != nullptr;
                std::wstringstream result;
                result << label << L"=" << (succeeded ? L"created" : L"failed")
                       << L";ntstatus=0x" << std::hex
                       << static_cast<unsigned long>(status) << std::dec;
                if (output) CloseHandle(output);
                return result.str();
            };
            source_probe_result += L";" +
                native_filter_probe(L"scm-source-native-filter", source_token.value);
            source_probe_result += L";" +
                native_filter_probe(L"system-token-native-filter", own_token.value);

            // Compare native filtering against primary and impersonation duplicates
            // of the exact SCM token. Record basic token metadata alongside each
            // result so a token-type or restriction-state difference is visible.
            auto token_shape_probe = [&](const wchar_t* label, HANDLE input) -> std::wstring {
                TOKEN_TYPE type = TokenPrimary;
                DWORD returned = 0;
                if (!GetTokenInformation(input, TokenType, &type, sizeof(type), &returned) ||
                    returned != sizeof(type)) {
                    return std::wstring(label) + L"=type-query-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                DWORD session_id = 0;
                if (!GetTokenInformation(input, TokenSessionId, &session_id,
                        sizeof(session_id), &returned) || returned != sizeof(session_id)) {
                    return std::wstring(label) + L"=session-query-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                DWORD group_bytes = 0;
                (void)GetTokenInformation(input, TokenGroups, nullptr, 0, &group_bytes);
                DWORD restricted_bytes = 0;
                (void)GetTokenInformation(input, TokenRestrictedSids, nullptr, 0,
                    &restricted_bytes);
                BOOL is_restricted = FALSE;
                if (!GetTokenInformation(input, TokenIsRestricted, &is_restricted,
                        sizeof(is_restricted), &returned) || returned != sizeof(is_restricted)) {
                    return std::wstring(label) + L"=restriction-query-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                const size_t group_count =
                    TokenSidList(input, TokenGroups).size();
                const size_t restricted_sid_count =
                    TokenSidList(input, TokenRestrictedSids).size();
                return std::wstring(label) + L";type=" +
                    (type == TokenPrimary ? L"primary" : L"impersonation") +
                    L";session=" + std::to_wstring(session_id) +
                    L";is-restricted=" + (is_restricted ? L"1" : L"0") +
                    L";groups-count=" + std::to_wstring(group_count) +
                    L";restricted-sids-count=" + std::to_wstring(restricted_sid_count) +
                    L";groups-buffer-bytes=" + std::to_wstring(group_bytes) +
                    L";restricted-sids-buffer-bytes=" + std::to_wstring(restricted_bytes);
            };

            // Control: derive a restricted token from SYSTEM using the exact
            // restricting-SID list on the SCM LocalService source token. This
            // isolates whether the presence of that restricting list alone is
            // enough to make a no-op NtFilterToken request fail.
            const auto source_restricted_buffer =
                TokenBuffer(source_token.value, TokenRestrictedSids);
            if (source_restricted_buffer.size() < offsetof(TOKEN_GROUPS, Groups))
                throw std::runtime_error("SCM restricting-SID buffer is truncated for SYSTEM control");
            const auto* source_restricted_groups =
                reinterpret_cast<const TOKEN_GROUPS*>(source_restricted_buffer.data());
            if (source_restricted_groups->GroupCount >
                (source_restricted_buffer.size() - offsetof(TOKEN_GROUPS, Groups)) /
                    sizeof(SID_AND_ATTRIBUTES))
                throw std::runtime_error("SCM restricting-SID count exceeds its buffer for SYSTEM control");
            // CreateRestrictedToken requires every SidsToRestrict Attributes
            // field to be zero. TokenRestrictedSids reports access-check
            // attributes (normally SE_GROUP_ENABLED), so copy only the SID
            // pointers and explicitly normalize the input structures.
            std::vector<SID_AND_ATTRIBUTES> normalized_restricting_sids;
            normalized_restricting_sids.reserve(source_restricted_groups->GroupCount);
            for (DWORD i = 0; i < source_restricted_groups->GroupCount; ++i) {
                SID_AND_ATTRIBUTES entry{};
                entry.Sid = source_restricted_groups->Groups[i].Sid;
                entry.Attributes = 0;
                normalized_restricting_sids.push_back(entry);
            }
            const bool normalized_attributes_zero = std::all_of(
                normalized_restricting_sids.begin(), normalized_restricting_sids.end(),
                [](const SID_AND_ATTRIBUTES& entry) { return entry.Attributes == 0; });
            if (!normalized_attributes_zero)
                throw std::runtime_error("normalized restricting-SID attributes are not zero");

            // Repeat CreateRestrictedToken against the exact SCM-created
            // LocalService token, now using a contract-correct restricting-SID
            // array. Earlier attempts copied TokenRestrictedSids attributes
            // (0x7), although SidsToRestrict requires Attributes=0.
            // Test the original handle and fresh primary/impersonation
            // duplicates so token type and handle provenance are observable.
            auto normalized_scm_restricting_sid_probe =
                [&](const wchar_t* label, HANDLE input) -> std::wstring {
                    HANDLE output = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL created = CreateRestrictedToken(
                        input, 0, 0, nullptr, 0, nullptr,
                        static_cast<DWORD>(normalized_restricting_sids.size()),
                        normalized_restricting_sids.empty()
                            ? nullptr : normalized_restricting_sids.data(),
                        &output);
                    const DWORD error = created ? ERROR_SUCCESS : GetLastError();
                    std::wstring result = std::wstring(label) + L"=" +
                        (created ? L"created" : L"failed") +
                        L";count=" + std::to_wstring(normalized_restricting_sids.size()) +
                        L";attributes-zero=" + (normalized_attributes_zero ? L"1" : L"0") +
                        L";win32=" + std::to_wstring(error);
                    if (output) {
                        Handle derived;
                        derived.value = output;
                        // Capture the complete accepted-clone token snapshot so it can be
                        // compared with the original SCM token, including groups,
                        // restricting SIDs, integrity, and privilege state.
                        if (std::wstring(label) == L"scm-source-normalized-restricting-sids-clone")
                            ReportTokenSnapshot(L"broker-source-normalized-restricting-sids-clone", derived.value);
                        const std::wstring shape_label = std::wstring(label) + L"-shape";
                        result += L";" + token_shape_probe(shape_label.c_str(), derived.value);

                        HANDLE appcontainer_output = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL appcontainer_created =
                            create_appcontainer_token(derived.value, &security,
                                &appcontainer_output);
                        const DWORD appcontainer_error = appcontainer_created
                            ? ERROR_SUCCESS : GetLastError();
                        result += L";" + std::wstring(label) +
                            L"-appcontainer=" +
                            (appcontainer_created ? L"created" : L"failed") +
                            L";win32=" + std::to_wstring(appcontainer_error);

                        // 2x2 isolation: keep the normalized clone as the
                        // CreateAppContainerToken source, but impersonate the
                        // exact SCM LocalService token used by the existing
                        // caller-context control. This distinguishes a
                        // source-token-clone effect from a SYSTEM-caller-only
                        // success. The original SCM token is not modified.
                        if (std::wstring(label) ==
                                L"scm-source-normalized-restricting-sids-clone") {
                            Handle localservice_caller;
                            Check(DuplicateTokenEx(source_token.value,
                                TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                SecurityImpersonation, TokenImpersonation,
                                &localservice_caller.value),
                                "DuplicateTokenEx(LocalService caller for normalized-source control)");
                            HANDLE localservice_clone_appcontainer = nullptr;
                            BOOL localservice_clone_created = FALSE;
                            DWORD localservice_clone_error = ERROR_SUCCESS;
                            BOOL localservice_clone_reverted = FALSE;
                            DWORD localservice_clone_revert_error = ERROR_SUCCESS;
                            if (ImpersonateLoggedOnUser(localservice_caller.value)) {
                                ReportEffectiveCallerSnapshot(
                                    L"broker-effective-caller-localservice-normalized-source");
                                SetLastError(ERROR_SUCCESS);
                                localservice_clone_created = create_appcontainer_token(
                                    derived.value, &security,
                                    &localservice_clone_appcontainer);
                                localservice_clone_error = localservice_clone_created
                                    ? ERROR_SUCCESS : GetLastError();
                                localservice_clone_reverted = RevertToSelf();
                                localservice_clone_revert_error = localservice_clone_reverted
                                    ? ERROR_SUCCESS : GetLastError();
                            } else {
                                localservice_clone_error = GetLastError();
                            }
                            bool localservice_clone_verified = false;
                            DWORD localservice_clone_query_error = ERROR_SUCCESS;
                            if (localservice_clone_appcontainer) {
                                DWORD is_appcontainer = 0;
                                DWORD returned = 0;
                                SetLastError(ERROR_SUCCESS);
                                const BOOL queried = GetTokenInformation(
                                    localservice_clone_appcontainer, TokenIsAppContainer,
                                    &is_appcontainer, sizeof(is_appcontainer), &returned);
                                localservice_clone_query_error = queried
                                    ? ERROR_SUCCESS : GetLastError();
                                localservice_clone_verified = queried &&
                                    returned == sizeof(is_appcontainer) && is_appcontainer;
                                CloseHandle(localservice_clone_appcontainer);
                            }
                            result += L";normalized-clone-under-localservice=" +
                                std::wstring(localservice_clone_created ? L"created" : L"failed") +
                                L";win32=" + std::to_wstring(localservice_clone_error) +
                                L";is-appcontainer=" +
                                std::to_wstring(localservice_clone_verified ? 1 : 0) +
                                L";query-win32=" +
                                std::to_wstring(localservice_clone_query_error) +
                                L";revert=" +
                                std::to_wstring(localservice_clone_reverted ? 1 : 0) +
                                L";revert-win32=" +
                                std::to_wstring(localservice_clone_revert_error);
                            if (localservice_clone_created && !localservice_clone_verified)
                                throw std::runtime_error(
                                    "normalized SCM clone under LocalService returned an unverified AppContainer token");
                            if (!localservice_clone_reverted)
                                throw std::runtime_error(
                                    "RevertToSelf after normalized-source LocalService control failed;win32=" +
                                    std::to_string(localservice_clone_revert_error));

                            // Hold the normalized SCM clone fixed as the source token
                            // and vary only the disposable SYSTEM broker's impersonated
                            // caller token. This repeats the caller-restriction controls
                            // against the normalized source, closing the source/caller
                            // cross-comparison left open by the earlier matrix.
                            {
                                LocalSid system_sid;
                                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value))
                                    throw std::runtime_error(
                                        "ConvertStringSidToSidW(SYSTEM for normalized-source caller matrix) failed;win32=" +
                                        std::to_string(GetLastError()));

                                LocalSid everyone_sid;
                                if (!ConvertStringSidToSidW(L"S-1-1-0", &everyone_sid.value))
                                    throw std::runtime_error(
                                        "ConvertStringSidToSidW(Everyone for normalized-source caller matrix) failed;win32=" +
                                        std::to_string(GetLastError()));

                                std::vector<SID_AND_ATTRIBUTES> base_restrictions;
                                SID_AND_ATTRIBUTES system_entry{};
                                system_entry.Sid = system_sid.value;
                                system_entry.Attributes = 0;
                                base_restrictions.push_back(system_entry);
                                SID_AND_ATTRIBUTES everyone_entry{};
                                everyone_entry.Sid = everyone_sid.value;
                                everyone_entry.Attributes = 0;
                                base_restrictions.push_back(everyone_entry);

                                std::vector<SID_AND_ATTRIBUTES> localservice_only_entries;
                                for (const auto& entry : normalized_restricting_sids) {
                                    if (!EqualSid(entry.Sid, everyone_sid.value))
                                        localservice_only_entries.push_back(entry);
                                }
                                if (localservice_only_entries.size() != 3)
                                    throw std::runtime_error(
                                        "normalized-source caller matrix expected exactly three non-Everyone LocalService restrictions");

                                // Eight controlled caller compositions: SYSTEM+Everyone
                                // alone, each non-Everyone LocalService SID individually,
                                // each pair, and all three together. The normalized SCM
                                // clone remains the identical CreateAppContainerToken
                                // source for every case.
                                for (unsigned mask = 0; mask < 8; ++mask) {
                                    std::vector<SID_AND_ATTRIBUTES> caller_restrictions =
                                        base_restrictions;
                                    std::wstring selected_sids;
                                    for (size_t bit = 0; bit < localservice_only_entries.size(); ++bit) {
                                        if ((mask & (1u << bit)) == 0)
                                            continue;
                                        caller_restrictions.push_back(
                                            localservice_only_entries[bit]);
                                        if (!selected_sids.empty())
                                            selected_sids += L",";
                                        selected_sids += SidText(
                                            localservice_only_entries[bit].Sid);
                                    }

                                    HANDLE caller_primary_raw = nullptr;
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL caller_created = CreateRestrictedToken(
                                        own_token.value, 0, 0, nullptr, 0, nullptr,
                                        static_cast<DWORD>(caller_restrictions.size()),
                                        caller_restrictions.data(), &caller_primary_raw);
                                    const DWORD caller_error = caller_created
                                        ? ERROR_SUCCESS : GetLastError();
                                    result += L";normalized-source-caller-system-everyone-subset;mask=" +
                                        std::to_wstring(mask) +
                                        L";selected-localservice-sids=[" + selected_sids +
                                        L"];caller-created=" +
                                        (caller_created ? L"1" : L"0") +
                                        L";caller-win32=" + std::to_wstring(caller_error);
                                    if (!caller_created)
                                        continue;

                                    Handle caller_primary;
                                    caller_primary.value = caller_primary_raw;
                                    const auto actual_restrictions =
                                        TokenSidList(caller_primary.value, TokenRestrictedSids);
                                    if (actual_restrictions.size() != caller_restrictions.size())
                                        throw std::runtime_error(
                                            "normalized-source caller matrix restriction count mismatch");

                                    Handle caller_impersonation;
                                    Check(DuplicateTokenEx(caller_primary.value,
                                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                        SecurityImpersonation, TokenImpersonation,
                                        &caller_impersonation.value),
                                        "DuplicateTokenEx(normalized-source caller subset matrix)");
                                    if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                                        throw std::runtime_error(
                                            "ImpersonateLoggedOnUser(normalized-source caller subset matrix) failed;win32=" +
                                            std::to_string(GetLastError()));

                                    HANDLE matrix_appcontainer = nullptr;
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL matrix_created = create_appcontainer_token(
                                        derived.value, &security, &matrix_appcontainer);
                                    const DWORD matrix_error = matrix_created
                                        ? ERROR_SUCCESS : GetLastError();
                                    if (matrix_appcontainer) CloseHandle(matrix_appcontainer);
                                    const BOOL matrix_reverted = RevertToSelf();
                                    const DWORD matrix_revert_error = matrix_reverted
                                        ? ERROR_SUCCESS : GetLastError();
                                    result += L";appcontainer-" +
                                        std::wstring(matrix_created ? L"created" : L"failed") +
                                        L";win32=" + std::to_wstring(matrix_error) +
                                        L";revert=" + std::to_wstring(matrix_reverted ? 1 : 0) +
                                        L";revert-win32=" + std::to_wstring(matrix_revert_error);
                                    if (!matrix_reverted)
                                        throw std::runtime_error(
                                            "RevertToSelf(normalized-source caller subset matrix) failed;win32=" +
                                            std::to_string(matrix_revert_error));
                                }

                                // Keep the real SCM LocalService identity and its
                                // ordinary groups, but create a disposable caller token
                                // whose restricting-SID input additionally contains
                                // SYSTEM and Everyone. This distinguishes caller identity/
                                // ordinary-group effects from the restriction-list effect
                                // observed with the SYSTEM-based caller matrix above.
                                HANDLE localservice_augmented_primary_raw = nullptr;
                                SetLastError(ERROR_SUCCESS);
                                const BOOL localservice_augmented_created =
                                    CreateRestrictedToken(source_token.value, 0,
                                        0, nullptr, 0, nullptr,
                                        static_cast<DWORD>(base_restrictions.size()),
                                        base_restrictions.data(),
                                        &localservice_augmented_primary_raw);
                                const DWORD localservice_augmented_error =
                                    localservice_augmented_created
                                        ? ERROR_SUCCESS : GetLastError();
                                result += L";normalized-source-localservice-caller-system-everyone;caller-created=" +
                                    std::wstring(localservice_augmented_created ? L"1" : L"0") +
                                    L";caller-win32=" +
                                    std::to_wstring(localservice_augmented_error);
                                if (localservice_augmented_created) {
                                    Handle localservice_augmented_primary;
                                    localservice_augmented_primary.value =
                                        localservice_augmented_primary_raw;
                                    const std::wstring augmented_user =
                                        TokenUserSid(localservice_augmented_primary.value);
                                    const std::wstring original_user =
                                        TokenUserSid(source_token.value);
                                    const auto augmented_restrictions =
                                        TokenSidList(localservice_augmented_primary.value,
                                            TokenRestrictedSids);
                                    if (augmented_user != original_user)
                                        throw std::runtime_error(
                                            "augmented LocalService caller changed the token user SID");
                                    result += L";caller-user=" + augmented_user +
                                        L";caller-restricting-sids=[" +
                                        FormatSidAttributes(localservice_augmented_primary.value,
                                            TokenRestrictedSids) + L"]";
                                    Handle localservice_augmented_impersonation;
                                    Check(DuplicateTokenEx(
                                        localservice_augmented_primary.value,
                                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                        SecurityImpersonation, TokenImpersonation,
                                        &localservice_augmented_impersonation.value),
                                        "DuplicateTokenEx(augmented LocalService caller)");
                                    if (!ImpersonateLoggedOnUser(
                                            localservice_augmented_impersonation.value))
                                        throw std::runtime_error(
                                            "ImpersonateLoggedOnUser(augmented LocalService caller) failed;win32=" +
                                            std::to_string(GetLastError()));
                                    HANDLE localservice_augmented_appcontainer = nullptr;
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL localservice_augmented_api_created =
                                        create_appcontainer_token(derived.value,
                                            &security, &localservice_augmented_appcontainer);
                                    const DWORD localservice_augmented_api_error =
                                        localservice_augmented_api_created
                                            ? ERROR_SUCCESS : GetLastError();
                                    if (localservice_augmented_appcontainer)
                                        CloseHandle(localservice_augmented_appcontainer);
                                    const BOOL localservice_augmented_reverted = RevertToSelf();
                                    const DWORD localservice_augmented_revert_error =
                                        localservice_augmented_reverted
                                            ? ERROR_SUCCESS : GetLastError();
                                    result += L";appcontainer-" +
                                        std::wstring(localservice_augmented_api_created
                                            ? L"created" : L"failed") +
                                        L";win32=" +
                                        std::to_wstring(localservice_augmented_api_error) +
                                        L";revert=" +
                                        std::to_wstring(localservice_augmented_reverted ? 1 : 0) +
                                        L";revert-win32=" +
                                        std::to_wstring(localservice_augmented_revert_error);
                                    if (!localservice_augmented_reverted)
                                        throw std::runtime_error(
                                            "RevertToSelf(augmented LocalService caller) failed;win32=" +
                                            std::to_string(localservice_augmented_revert_error));
                                }

                                // Keep the real LocalService identity and vary only
                                // its restricting-SID composition. SYSTEM is deliberately
                                // excluded because Windows did not retain that SID when
                                // requested on the LocalService token in the preceding test.
                                // Every requested list is verified against the resulting token.
                                for (unsigned mask = 0; mask < 8; ++mask) {
                                    std::vector<SID_AND_ATTRIBUTES> caller_restrictions;
                                    caller_restrictions.push_back(everyone_entry);
                                    std::wstring selected_sids;
                                    for (size_t bit = 0; bit < localservice_only_entries.size(); ++bit) {
                                        if ((mask & (1u << bit)) == 0)
                                            continue;
                                        caller_restrictions.push_back(localservice_only_entries[bit]);
                                        if (!selected_sids.empty()) selected_sids += L",";
                                        selected_sids += SidText(localservice_only_entries[bit].Sid);
                                    }

                                    HANDLE matrix_primary_raw = nullptr;
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL matrix_caller_created = CreateRestrictedToken(
                                        source_token.value, 0, 0, nullptr, 0, nullptr,
                                        static_cast<DWORD>(caller_restrictions.size()),
                                        caller_restrictions.data(), &matrix_primary_raw);
                                    const DWORD matrix_caller_error = matrix_caller_created
                                        ? ERROR_SUCCESS : GetLastError();
                                    std::wstring matrix_result =
                                        L"localservice-caller-everyone-plus-source-restrictions;mask=" +
                                        std::to_wstring(mask) +
                                        L";selected-localservice-sids=[" + selected_sids + L"]" +
                                        L";caller-created=" +
                                        std::wstring(matrix_caller_created ? L"1" : L"0") +
                                        L";caller-win32=" + std::to_wstring(matrix_caller_error);
                                    if (matrix_caller_created) {
                                        Handle matrix_primary;
                                        matrix_primary.value = matrix_primary_raw;
                                        const auto actual = TokenSidList(matrix_primary.value,
                                            TokenRestrictedSids);
                                        if (actual.size() != caller_restrictions.size())
                                            throw std::runtime_error(
                                                "LocalService caller restriction matrix count mismatch");
                                        if (!Contains(actual, L"S-1-1-0"))
                                            throw std::runtime_error(
                                                "LocalService caller restriction matrix omitted Everyone");
                                        for (const auto& entry : caller_restrictions) {
                                            const std::wstring expected = SidText(entry.Sid);
                                            if (!Contains(actual, expected))
                                                throw std::runtime_error(
                                                    "LocalService caller restriction matrix omitted requested SID " +
                                                    std::string(expected.begin(), expected.end()));
                                        }
                                        matrix_result += L";caller-user=" +
                                            TokenUserSid(matrix_primary.value) +
                                            L";caller-restricting-sids=[" +
                                            FormatSidAttributes(matrix_primary.value,
                                                TokenRestrictedSids) + L"]";
                                        Handle matrix_impersonation;
                                        Check(DuplicateTokenEx(matrix_primary.value,
                                            TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                            SecurityImpersonation, TokenImpersonation,
                                            &matrix_impersonation.value),
                                            "DuplicateTokenEx(LocalService caller restriction matrix)");
                                        HANDLE matrix_appcontainer = nullptr;
                                        if (!ImpersonateLoggedOnUser(matrix_impersonation.value))
                                            throw std::runtime_error(
                                                "ImpersonateLoggedOnUser(LocalService caller restriction matrix) failed;win32=" +
                                                std::to_string(GetLastError()));
                                        SetLastError(ERROR_SUCCESS);
                                        const BOOL matrix_api_created = create_appcontainer_token(
                                            derived.value, &security, &matrix_appcontainer);
                                        const DWORD matrix_api_error = matrix_api_created
                                            ? ERROR_SUCCESS : GetLastError();
                                        if (matrix_appcontainer) CloseHandle(matrix_appcontainer);
                                        const BOOL matrix_reverted = RevertToSelf();
                                        const DWORD matrix_revert_error = matrix_reverted
                                            ? ERROR_SUCCESS : GetLastError();
                                        matrix_result += L";appcontainer-" +
                                            std::wstring(matrix_api_created ? L"created" : L"failed") +
                                            L";win32=" + std::to_wstring(matrix_api_error) +
                                            L";revert=" + std::to_wstring(matrix_reverted ? 1 : 0) +
                                            L";revert-win32=" + std::to_wstring(matrix_revert_error);
                                        if (!matrix_reverted)
                                            throw std::runtime_error(
                                                "RevertToSelf(LocalService caller restriction matrix) failed;win32=" +
                                                std::to_string(matrix_revert_error));
                                    }
                                    AppendReport(matrix_result);
                                    result += L";" + matrix_result;
                                }

                                // Isolate the SCM-only Write Restricted ordinary group.
                                // This changes only a disposable duplicate caller token;
                                // the SCM service token and production permissions remain untouched.
                                LocalSid write_restricted_sid;
                                if (!ConvertStringSidToSidW(L"S-1-5-33",
                                        &write_restricted_sid.value))
                                    throw std::runtime_error(
                                        "ConvertStringSidToSidW(Write Restricted group) failed;win32=" +
                                        std::to_string(GetLastError()));
                                SID_AND_ATTRIBUTES disabled_group{};
                                disabled_group.Sid = write_restricted_sid.value;
                                disabled_group.Attributes = 0;
                                // The SCM source is already restricted. Preserve its exact
                                // restricting-SID membership when disabling an ordinary group;
                                // omitting SidsToRestrict on this token returns ERROR_INVALID_PARAMETER.
                                DWORD caller_restricting_bytes = 0;
                                SetLastError(ERROR_SUCCESS);
                                const BOOL caller_restricting_size_queried = GetTokenInformation(
                                    source_token.value, TokenRestrictedSids, nullptr, 0,
                                    &caller_restricting_bytes);
                                const DWORD caller_restricting_size_error =
                                    caller_restricting_size_queried ? ERROR_SUCCESS : GetLastError();
                                if (caller_restricting_size_queried ||
                                    caller_restricting_size_error != ERROR_INSUFFICIENT_BUFFER ||
                                    caller_restricting_bytes < offsetof(TOKEN_GROUPS, Groups))
                                    throw std::runtime_error(
                                        "could not size LocalService caller restricting-SID list;win32=" +
                                        std::to_string(caller_restricting_size_error));
                                std::vector<BYTE> caller_restricting_buffer(caller_restricting_bytes);
                                SetLastError(ERROR_SUCCESS);
                                if (!GetTokenInformation(source_token.value, TokenRestrictedSids,
                                        caller_restricting_buffer.data(),
                                        static_cast<DWORD>(caller_restricting_buffer.size()),
                                        &caller_restricting_bytes))
                                    throw std::runtime_error(
                                        "could not read LocalService caller restricting-SID list;win32=" +
                                        std::to_string(GetLastError()));
                                const auto* caller_restricting_groups =
                                    reinterpret_cast<const TOKEN_GROUPS*>(caller_restricting_buffer.data());
                                if (caller_restricting_groups->GroupCount == 0 ||
                                    caller_restricting_groups->GroupCount >
                                        (caller_restricting_buffer.size() -
                                            offsetof(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES))
                                    throw std::runtime_error(
                                        "LocalService caller restricting-SID list is empty or malformed");
                                std::vector<SID_AND_ATTRIBUTES> preserved_caller_restricting_sids;
                                preserved_caller_restricting_sids.reserve(
                                    caller_restricting_groups->GroupCount);
                                for (DWORD i = 0; i < caller_restricting_groups->GroupCount; ++i) {
                                    SID_AND_ATTRIBUTES entry{};
                                    entry.Sid = caller_restricting_groups->Groups[i].Sid;
                                    entry.Attributes = 0;
                                    preserved_caller_restricting_sids.push_back(entry);
                                }
                                HANDLE group_adjusted_raw = nullptr;
                                SetLastError(ERROR_SUCCESS);
                                const BOOL group_adjusted_created = CreateRestrictedToken(
                                    source_token.value, 0, 1, &disabled_group,
                                    0, nullptr,
                                    static_cast<DWORD>(preserved_caller_restricting_sids.size()),
                                    preserved_caller_restricting_sids.data(), &group_adjusted_raw);
                                const DWORD group_adjusted_error = group_adjusted_created
                                    ? ERROR_SUCCESS : GetLastError();
                                std::wstring group_adjusted_result =
                                    L"localservice-caller-disable-write-restricted;caller-created=" +
                                    std::wstring(group_adjusted_created ? L"1" : L"0") +
                                    L";caller-win32=" + std::to_wstring(group_adjusted_error);
                                if (group_adjusted_created) {
                                    Handle group_adjusted_primary;
                                    group_adjusted_primary.value = group_adjusted_raw;
                                    if (TokenUserSid(group_adjusted_primary.value) !=
                                            TokenUserSid(source_token.value))
                                        throw std::runtime_error(
                                            "Write Restricted adjustment changed LocalService caller identity");
                                    const auto adjusted_restrictions = TokenSidList(
                                        group_adjusted_primary.value, TokenRestrictedSids);
                                    if (adjusted_restrictions !=
                                            TokenSidList(source_token.value, TokenRestrictedSids))
                                        throw std::runtime_error(
                                            "Write Restricted adjustment changed caller restricting SID membership");
                                    group_adjusted_result +=
                                        L";caller-user=" + TokenUserSid(group_adjusted_primary.value) +
                                        L";write-restricted-enabled=" +
                                        std::wstring(HasEnabledSid(group_adjusted_primary.value,
                                            TokenGroups, L"S-1-5-33") ? L"1" : L"0") +
                                        L";caller-groups=[" +
                                        FormatSidAttributes(group_adjusted_primary.value, TokenGroups) +
                                        L"];caller-restricting-sids=[" +
                                        FormatSidAttributes(group_adjusted_primary.value,
                                            TokenRestrictedSids) + L"]";
                                    Handle group_adjusted_impersonation;
                                    Check(DuplicateTokenEx(group_adjusted_primary.value,
                                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                        SecurityImpersonation, TokenImpersonation,
                                        &group_adjusted_impersonation.value),
                                        "DuplicateTokenEx(Write Restricted-adjusted LocalService caller)");
                                    if (!ImpersonateLoggedOnUser(group_adjusted_impersonation.value))
                                        throw std::runtime_error(
                                            "ImpersonateLoggedOnUser(Write Restricted-adjusted LocalService caller) failed;win32=" +
                                            std::to_string(GetLastError()));
                                    HANDLE group_adjusted_appcontainer = nullptr;
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL group_adjusted_api_created = create_appcontainer_token(
                                        derived.value, &security, &group_adjusted_appcontainer);
                                    const DWORD group_adjusted_api_error = group_adjusted_api_created
                                        ? ERROR_SUCCESS : GetLastError();
                                    if (group_adjusted_appcontainer)
                                        CloseHandle(group_adjusted_appcontainer);
                                    const BOOL group_adjusted_reverted = RevertToSelf();
                                    const DWORD group_adjusted_revert_error = group_adjusted_reverted
                                        ? ERROR_SUCCESS : GetLastError();
                                    group_adjusted_result += L";appcontainer-" +
                                        std::wstring(group_adjusted_api_created ? L"created" : L"failed") +
                                        L";win32=" + std::to_wstring(group_adjusted_api_error) +
                                        L";revert=" + std::to_wstring(group_adjusted_reverted ? 1 : 0) +
                                        L";revert-win32=" + std::to_wstring(group_adjusted_revert_error);
                                    if (!group_adjusted_reverted)
                                        throw std::runtime_error(
                                            "RevertToSelf(Write Restricted-adjusted LocalService caller) failed;win32=" +
                                            std::to_string(group_adjusted_revert_error));
                                }
                                result += L";" + group_adjusted_result;

                                // Test Authenticated Users independently. This is a
                                // disposable caller-token change; preserve the exact
                                // LocalService identity and all four restricting SIDs.
                                LocalSid authenticated_users_sid;
                                if (!ConvertStringSidToSidW(L"S-1-5-11",
                                        &authenticated_users_sid.value))
                                    throw std::runtime_error(
                                        "ConvertStringSidToSidW(Authenticated Users) failed;win32=" +
                                        std::to_string(GetLastError()));
                                SID_AND_ATTRIBUTES disabled_authenticated_users{};
                                disabled_authenticated_users.Sid = authenticated_users_sid.value;
                                disabled_authenticated_users.Attributes = 0;
                                HANDLE authenticated_users_clone_raw = nullptr;
                                SetLastError(ERROR_SUCCESS);
                                const BOOL authenticated_users_clone_created = CreateRestrictedToken(
                                    source_token.value, 0, 1, &disabled_authenticated_users,
                                    0, nullptr,
                                    static_cast<DWORD>(preserved_caller_restricting_sids.size()),
                                    preserved_caller_restricting_sids.data(),
                                    &authenticated_users_clone_raw);
                                const DWORD authenticated_users_clone_error =
                                    authenticated_users_clone_created ? ERROR_SUCCESS : GetLastError();
                                std::wstring authenticated_users_result =
                                    L"localservice-caller-disable-authenticated-users;caller-created=" +
                                    std::wstring(authenticated_users_clone_created ? L"1" : L"0") +
                                    L";caller-win32=" + std::to_wstring(authenticated_users_clone_error);
                                if (authenticated_users_clone_created) {
                                    Handle authenticated_users_primary;
                                    authenticated_users_primary.value = authenticated_users_clone_raw;
                                    if (TokenUserSid(authenticated_users_primary.value) !=
                                            TokenUserSid(source_token.value))
                                        throw std::runtime_error(
                                            "Authenticated Users adjustment changed LocalService caller identity");
                                    if (TokenSidList(authenticated_users_primary.value, TokenRestrictedSids) !=
                                            TokenSidList(source_token.value, TokenRestrictedSids))
                                        throw std::runtime_error(
                                            "Authenticated Users adjustment changed caller restricting SID membership");
                                    const bool authenticated_users_enabled = HasEnabledSid(
                                        authenticated_users_primary.value, TokenGroups, L"S-1-5-11");
                                    authenticated_users_result +=
                                        L";caller-user=" + TokenUserSid(authenticated_users_primary.value) +
                                        L";authenticated-users-enabled=" +
                                        std::wstring(authenticated_users_enabled ? L"1" : L"0") +
                                        L";caller-groups=[" +
                                        FormatSidAttributes(authenticated_users_primary.value, TokenGroups) +
                                        L"];caller-restricting-sids=[" +
                                        FormatSidAttributes(authenticated_users_primary.value,
                                            TokenRestrictedSids) + L"]";
                                    Handle authenticated_users_impersonation;
                                    Check(DuplicateTokenEx(authenticated_users_primary.value,
                                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                        SecurityImpersonation, TokenImpersonation,
                                        &authenticated_users_impersonation.value),
                                        "DuplicateTokenEx(Authenticated Users-adjusted LocalService caller)");
                                    if (!ImpersonateLoggedOnUser(authenticated_users_impersonation.value))
                                        throw std::runtime_error(
                                            "ImpersonateLoggedOnUser(Authenticated Users-adjusted LocalService caller) failed;win32=" +
                                            std::to_string(GetLastError()));
                                    HANDLE authenticated_users_appcontainer = nullptr;
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL authenticated_users_api_created = create_appcontainer_token(
                                        derived.value, &security, &authenticated_users_appcontainer);
                                    const DWORD authenticated_users_api_error =
                                        authenticated_users_api_created ? ERROR_SUCCESS : GetLastError();
                                    if (authenticated_users_appcontainer)
                                        CloseHandle(authenticated_users_appcontainer);
                                    const BOOL authenticated_users_reverted = RevertToSelf();
                                    const DWORD authenticated_users_revert_error =
                                        authenticated_users_reverted ? ERROR_SUCCESS : GetLastError();
                                    authenticated_users_result += L";appcontainer-" +
                                        std::wstring(authenticated_users_api_created ? L"created" : L"failed") +
                                        L";win32=" + std::to_wstring(authenticated_users_api_error) +
                                        L";revert=" + std::to_wstring(authenticated_users_reverted ? 1 : 0) +
                                        L";revert-win32=" + std::to_wstring(authenticated_users_revert_error);
                                    if (!authenticated_users_reverted)
                                        throw std::runtime_error(
                                            "RevertToSelf(Authenticated Users-adjusted LocalService caller) failed;win32=" +
                                            std::to_string(authenticated_users_revert_error));
                                }
                                result += L";" + authenticated_users_result;

                                // Test whether the LocalService user SID itself must
                                // participate in the caller's restricting-SID check.
                                // Preserve all four SCM restrictions and append only
                                // S-1-5-19 on a disposable caller-token copy.
                                LocalSid localservice_user_sid;
                                if (!ConvertStringSidToSidW(L"S-1-5-19",
                                        &localservice_user_sid.value))
                                    throw std::runtime_error(
                                        "ConvertStringSidToSidW(LocalService user) failed;win32=" +
                                        std::to_string(GetLastError()));
                                std::vector<SID_AND_ATTRIBUTES> localservice_user_restricting_sids =
                                    preserved_caller_restricting_sids;
                                SID_AND_ATTRIBUTES localservice_user_restriction{};
                                localservice_user_restriction.Sid = localservice_user_sid.value;
                                localservice_user_restriction.Attributes = 0;
                                localservice_user_restricting_sids.push_back(
                                    localservice_user_restriction);
                                HANDLE localservice_user_clone_raw = nullptr;
                                SetLastError(ERROR_SUCCESS);
                                const BOOL localservice_user_clone_created = CreateRestrictedToken(
                                    source_token.value, 0, 0, nullptr, 0, nullptr,
                                    static_cast<DWORD>(localservice_user_restricting_sids.size()),
                                    localservice_user_restricting_sids.data(),
                                    &localservice_user_clone_raw);
                                const DWORD localservice_user_clone_error =
                                    localservice_user_clone_created ? ERROR_SUCCESS : GetLastError();
                                std::wstring localservice_user_result =
                                    L"localservice-caller-add-user-sid-to-restricting-list;caller-created=" +
                                    std::wstring(localservice_user_clone_created ? L"1" : L"0") +
                                    L";caller-win32=" + std::to_wstring(localservice_user_clone_error);
                                if (localservice_user_clone_created) {
                                    Handle localservice_user_primary;
                                    localservice_user_primary.value = localservice_user_clone_raw;
                                    if (TokenUserSid(localservice_user_primary.value) != L"S-1-5-19")
                                        throw std::runtime_error(
                                            "Added-restriction caller identity is not LocalService");
                                    const auto actual_restricting_sids =
                                        TokenSidList(localservice_user_primary.value, TokenRestrictedSids);
                                    const bool localservice_user_sid_retained =
                                        actual_restricting_sids.size() ==
                                            preserved_caller_restricting_sids.size() + 1 &&
                                        std::find(actual_restricting_sids.begin(),
                                            actual_restricting_sids.end(), L"S-1-5-19") !=
                                            actual_restricting_sids.end();
                                    if (!localservice_user_sid_retained) {
                                        localservice_user_result +=
                                            L";caller-user=" + TokenUserSid(localservice_user_primary.value) +
                                            L";requested-restricting-sid-count=" +
                                            std::to_wstring(localservice_user_restricting_sids.size()) +
                                            L";actual-restricting-sid-count=" +
                                            std::to_wstring(actual_restricting_sids.size()) +
                                            L";localservice-user-sid-retained=0;appcontainer=not-run";
                                    } else {
                                    localservice_user_result +=
                                        L";caller-user=" + TokenUserSid(localservice_user_primary.value) +
                                        L";caller-restricting-sids=[" +
                                        FormatSidAttributes(localservice_user_primary.value,
                                            TokenRestrictedSids) + L"]";
                                    Handle localservice_user_impersonation;
                                    Check(DuplicateTokenEx(localservice_user_primary.value,
                                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                        SecurityImpersonation, TokenImpersonation,
                                        &localservice_user_impersonation.value),
                                        "DuplicateTokenEx(LocalService-user-restricted caller)");
                                    if (!ImpersonateLoggedOnUser(localservice_user_impersonation.value))
                                        throw std::runtime_error(
                                            "ImpersonateLoggedOnUser(LocalService-user-restricted caller) failed;win32=" +
                                            std::to_string(GetLastError()));
                                    HANDLE localservice_user_appcontainer = nullptr;
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL localservice_user_api_created = create_appcontainer_token(
                                        derived.value, &security, &localservice_user_appcontainer);
                                    const DWORD localservice_user_api_error =
                                        localservice_user_api_created ? ERROR_SUCCESS : GetLastError();
                                    if (localservice_user_appcontainer)
                                        CloseHandle(localservice_user_appcontainer);
                                    const BOOL localservice_user_reverted = RevertToSelf();
                                    const DWORD localservice_user_revert_error =
                                        localservice_user_reverted ? ERROR_SUCCESS : GetLastError();
                                    localservice_user_result += L";appcontainer-" +
                                        std::wstring(localservice_user_api_created ? L"created" : L"failed") +
                                        L";win32=" + std::to_wstring(localservice_user_api_error) +
                                        L";revert=" + std::to_wstring(localservice_user_reverted ? 1 : 0) +
                                        L";revert-win32=" + std::to_wstring(localservice_user_revert_error);
                                    if (!localservice_user_reverted)
                                        throw std::runtime_error(
                                            "RevertToSelf(LocalService-user-restricted caller) failed;win32=" +
                                            std::to_string(localservice_user_revert_error));
                                    }
                                }
                                result += L";" + localservice_user_result;

                                // Test whether the remaining enabled ordinary groups on
                                // the actual SCM LocalService caller explain the API
                                // denial. This changes only a disposable token copy:
                                // keep Everyone enabled, disable every other enabled
                                // ordinary group, and preserve the exact four SCM
                                // restricting SIDs. Never modify the live SCM token.
                                {
                                    const auto caller_groups_buffer =
                                        TokenBuffer(source_token.value, TokenGroups);
                                    if (caller_groups_buffer.size() <
                                            offsetof(TOKEN_GROUPS, Groups))
                                        throw std::runtime_error(
                                            "LocalService all-other-groups source list is truncated");
                                    const auto* caller_groups =
                                        reinterpret_cast<const TOKEN_GROUPS*>(
                                            caller_groups_buffer.data());
                                    if (caller_groups->GroupCount >
                                            (caller_groups_buffer.size() -
                                                offsetof(TOKEN_GROUPS, Groups)) /
                                                sizeof(SID_AND_ATTRIBUTES))
                                        throw std::runtime_error(
                                            "LocalService all-other-groups source list is invalid");

                                    std::vector<SID_AND_ATTRIBUTES> disabled_groups;
                                    std::vector<std::wstring> disabled_group_names;
                                    for (DWORD group_index = 0;
                                            group_index < caller_groups->GroupCount;
                                            ++group_index) {
                                        const auto& group = caller_groups->Groups[group_index];
                                        if ((group.Attributes & SE_GROUP_ENABLED) == 0 ||
                                            (group.Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0)
                                            continue;
                                        const std::wstring candidate = SidText(group.Sid);
                                        if (_wcsicmp(candidate.c_str(), L"S-1-1-0") == 0 ||
                                            candidate.rfind(L"S-1-16-", 0) == 0)
                                            continue;
                                        disabled_groups.push_back(group);
                                        disabled_group_names.push_back(candidate);
                                    }

                                    std::wstring all_other_groups_result =
                                        L"localservice-caller-disable-all-enabled-groups-except-everyone";
                                    all_other_groups_result +=
                                        L";requested-disable-count=" +
                                        std::to_wstring(disabled_groups.size());
                                    if (disabled_groups.empty()) {
                                        all_other_groups_result +=
                                            L";caller-created=0;reason=no-eligible-groups;appcontainer=not-run";
                                    } else {
                                        HANDLE all_other_groups_raw = nullptr;
                                        SetLastError(ERROR_SUCCESS);
                                        const BOOL all_other_groups_created =
                                            CreateRestrictedToken(source_token.value, 0,
                                                static_cast<DWORD>(disabled_groups.size()),
                                                disabled_groups.data(), 0, nullptr,
                                                static_cast<DWORD>(
                                                    preserved_caller_restricting_sids.size()),
                                                preserved_caller_restricting_sids.data(),
                                                &all_other_groups_raw);
                                        const DWORD all_other_groups_create_error =
                                            all_other_groups_created ? ERROR_SUCCESS : GetLastError();
                                        all_other_groups_result +=
                                            L";caller-created=" +
                                            std::wstring(all_other_groups_created ? L"1" : L"0") +
                                            L";caller-win32=" +
                                            std::to_wstring(all_other_groups_create_error);
                                        if (all_other_groups_created) {
                                            Handle all_other_groups_primary;
                                            all_other_groups_primary.value = all_other_groups_raw;
                                            const auto actual_restricting_sids =
                                                TokenSidList(all_other_groups_primary.value,
                                                    TokenRestrictedSids);
                                            const auto actual_groups =
                                                TokenSidList(all_other_groups_primary.value,
                                                    TokenGroups);
                                            bool token_shape_valid =
                                                TokenUserSid(all_other_groups_primary.value) ==
                                                    L"S-1-5-19" &&
                                                actual_restricting_sids.size() ==
                                                    preserved_caller_restricting_sids.size() &&
                                                Contains(actual_groups, L"S-1-1-0") &&
                                                HasEnabledSid(all_other_groups_primary.value,
                                                    TokenGroups, L"S-1-1-0");
                                            for (const auto& expected_sid :
                                                    preserved_caller_restricting_sids) {
                                                if (!Contains(actual_restricting_sids,
                                                        SidText(expected_sid.Sid)))
                                                    token_shape_valid = false;
                                            }
                                            for (const auto& disabled_name :
                                                    disabled_group_names) {
                                                if (Contains(actual_groups, disabled_name) &&
                                                    HasEnabledSid(all_other_groups_primary.value,
                                                        TokenGroups, disabled_name))
                                                    token_shape_valid = false;
                                            }
                                            all_other_groups_result +=
                                                L";caller-user=" +
                                                TokenUserSid(all_other_groups_primary.value) +
                                                L";caller-restricting-sids=[" +
                                                FormatSidAttributes(all_other_groups_primary.value,
                                                    TokenRestrictedSids) +
                                                L"];caller-groups=[" +
                                                FormatSidAttributes(all_other_groups_primary.value,
                                                    TokenGroups) + L"]";
                                            if (!token_shape_valid) {
                                                all_other_groups_result +=
                                                    L";token-validation=failed;appcontainer=not-run";
                                            } else {
                                                Handle all_other_groups_impersonation;
                                                Check(DuplicateTokenEx(
                                                    all_other_groups_primary.value,
                                                    TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                                    SecurityImpersonation, TokenImpersonation,
                                                    &all_other_groups_impersonation.value),
                                                    "DuplicateTokenEx(LocalService all-other-groups caller)");
                                                if (!ImpersonateLoggedOnUser(
                                                        all_other_groups_impersonation.value))
                                                    throw std::runtime_error(
                                                        "ImpersonateLoggedOnUser(LocalService all-other-groups caller) failed;win32=" +
                                                        std::to_string(GetLastError()));
                                                HANDLE all_other_groups_appcontainer = nullptr;
                                                SetLastError(ERROR_SUCCESS);
                                                const BOOL all_other_groups_api_created =
                                                    create_appcontainer_token(derived.value,
                                                        &security, &all_other_groups_appcontainer);
                                                const DWORD all_other_groups_api_error =
                                                    all_other_groups_api_created
                                                        ? ERROR_SUCCESS : GetLastError();
                                                if (all_other_groups_appcontainer)
                                                    CloseHandle(all_other_groups_appcontainer);
                                                const BOOL all_other_groups_reverted = RevertToSelf();
                                                const DWORD all_other_groups_revert_error =
                                                    all_other_groups_reverted
                                                        ? ERROR_SUCCESS : GetLastError();
                                                all_other_groups_result +=
                                                    L";appcontainer-" +
                                                    std::wstring(all_other_groups_api_created
                                                        ? L"created" : L"failed") +
                                                    L";win32=" +
                                                    std::to_wstring(all_other_groups_api_error) +
                                                    L";revert=" +
                                                    std::to_wstring(all_other_groups_reverted ? 1 : 0) +
                                                    L";revert-win32=" +
                                                    std::to_wstring(all_other_groups_revert_error);
                                                if (!all_other_groups_reverted)
                                                    throw std::runtime_error(
                                                        "RevertToSelf(LocalService all-other-groups caller) failed;win32=" +
                                                        std::to_string(all_other_groups_revert_error));
                                            }
                                        }
                                    }
                                    result += L";" + all_other_groups_result;
                                }

                                // Follow #654 by testing whether the ordinary Everyone group itself
                                // is the remaining caller-group dependency. The restricting-SID
                                // Everyone entry remains preserved; only its ordinary group entry is
                                // changed on this disposable LocalService token copy.
                                // Test whether the enabled ordinary groups, including Everyone on
                                // the actual SCM LocalService caller explain the API
                                // denial. This changes only a disposable token copy:
                                // disable every enabled ordinary
                                // ordinary group, and preserve the exact four SCM
                                // restricting SIDs. Never modify the live SCM token.
                                {
                                    const auto caller_groups_buffer =
                                        TokenBuffer(source_token.value, TokenGroups);
                                    if (caller_groups_buffer.size() <
                                            offsetof(TOKEN_GROUPS, Groups))
                                        throw std::runtime_error(
                                            "LocalService all-groups-including-everyone source list is truncated");
                                    const auto* caller_groups =
                                        reinterpret_cast<const TOKEN_GROUPS*>(
                                            caller_groups_buffer.data());
                                    if (caller_groups->GroupCount >
                                            (caller_groups_buffer.size() -
                                                offsetof(TOKEN_GROUPS, Groups)) /
                                                sizeof(SID_AND_ATTRIBUTES))
                                        throw std::runtime_error(
                                            "LocalService all-groups-including-everyone source list is invalid");

                                    std::vector<SID_AND_ATTRIBUTES> disabled_groups;
                                    std::vector<std::wstring> disabled_group_names;
                                    for (DWORD group_index = 0;
                                            group_index < caller_groups->GroupCount;
                                            ++group_index) {
                                        const auto& group = caller_groups->Groups[group_index];
                                        if ((group.Attributes & SE_GROUP_ENABLED) == 0 ||
                                            (group.Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0)
                                            continue;
                                        const std::wstring candidate = SidText(group.Sid);
                                        if (candidate.rfind(L"S-1-16-", 0) == 0)
                                            continue;
                                        disabled_groups.push_back(group);
                                        disabled_group_names.push_back(candidate);
                                    }

                                    std::wstring all_groups_everyone_result =
                                        L"localservice-caller-disable-all-enabled-groups-except-everyone";
                                    all_groups_everyone_result +=
                                        L";requested-disable-count=" +
                                        std::to_wstring(disabled_groups.size());
                                    if (disabled_groups.empty()) {
                                        all_groups_everyone_result +=
                                            L";caller-created=0;reason=no-eligible-groups;appcontainer=not-run";
                                    } else {
                                        HANDLE all_groups_everyone_raw = nullptr;
                                        SetLastError(ERROR_SUCCESS);
                                        const BOOL all_groups_everyone_created =
                                            CreateRestrictedToken(source_token.value, 0,
                                                static_cast<DWORD>(disabled_groups.size()),
                                                disabled_groups.data(), 0, nullptr,
                                                static_cast<DWORD>(
                                                    preserved_caller_restricting_sids.size()),
                                                preserved_caller_restricting_sids.data(),
                                                &all_groups_everyone_raw);
                                        const DWORD all_groups_everyone_create_error =
                                            all_groups_everyone_created ? ERROR_SUCCESS : GetLastError();
                                        all_groups_everyone_result +=
                                            L";caller-created=" +
                                            std::wstring(all_groups_everyone_created ? L"1" : L"0") +
                                            L";caller-win32=" +
                                            std::to_wstring(all_groups_everyone_create_error);
                                        if (all_groups_everyone_created) {
                                            Handle all_groups_everyone_primary;
                                            all_groups_everyone_primary.value = all_groups_everyone_raw;
                                            const auto actual_restricting_sids =
                                                TokenSidList(all_groups_everyone_primary.value,
                                                    TokenRestrictedSids);
                                            const auto actual_groups =
                                                TokenSidList(all_groups_everyone_primary.value,
                                                    TokenGroups);
                                            bool token_shape_valid =
                                                TokenUserSid(all_groups_everyone_primary.value) ==
                                                    L"S-1-5-19" &&
                                                actual_restricting_sids.size() ==
                                                    preserved_caller_restricting_sids.size() &&
                                                Contains(actual_groups, L"S-1-1-0") &&
                                                !HasEnabledSid(all_groups_everyone_primary.value,
                                                    TokenGroups, L"S-1-1-0");
                                            for (const auto& expected_sid :
                                                    preserved_caller_restricting_sids) {
                                                if (!Contains(actual_restricting_sids,
                                                        SidText(expected_sid.Sid)))
                                                    token_shape_valid = false;
                                            }
                                            for (const auto& disabled_name :
                                                    disabled_group_names) {
                                                if (Contains(actual_groups, disabled_name) &&
                                                    HasEnabledSid(all_groups_everyone_primary.value,
                                                        TokenGroups, disabled_name))
                                                    token_shape_valid = false;
                                            }
                                            all_groups_everyone_result +=
                                                L";caller-user=" +
                                                TokenUserSid(all_groups_everyone_primary.value) +
                                                L";caller-restricting-sids=[" +
                                                FormatSidAttributes(all_groups_everyone_primary.value,
                                                    TokenRestrictedSids) +
                                                L"];caller-groups=[" +
                                                FormatSidAttributes(all_groups_everyone_primary.value,
                                                    TokenGroups) + L"]";
                                            if (!token_shape_valid) {
                                                all_groups_everyone_result +=
                                                    L";token-validation=failed;appcontainer=not-run";
                                            } else {
                                                Handle all_groups_everyone_impersonation;
                                                Check(DuplicateTokenEx(
                                                    all_groups_everyone_primary.value,
                                                    TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                                    SecurityImpersonation, TokenImpersonation,
                                                    &all_groups_everyone_impersonation.value),
                                                    "DuplicateTokenEx(LocalService all-groups-including-everyone caller)");
                                                if (!ImpersonateLoggedOnUser(
                                                        all_groups_everyone_impersonation.value))
                                                    throw std::runtime_error(
                                                        "ImpersonateLoggedOnUser(LocalService all-groups-including-everyone caller) failed;win32=" +
                                                        std::to_string(GetLastError()));
                                                HANDLE all_groups_everyone_appcontainer = nullptr;
                                                SetLastError(ERROR_SUCCESS);
                                                const BOOL all_groups_everyone_api_created =
                                                    create_appcontainer_token(derived.value,
                                                        &security, &all_groups_everyone_appcontainer);
                                                const DWORD all_groups_everyone_api_error =
                                                    all_groups_everyone_api_created
                                                        ? ERROR_SUCCESS : GetLastError();
                                                if (all_groups_everyone_appcontainer)
                                                    CloseHandle(all_groups_everyone_appcontainer);
                                                const BOOL all_groups_everyone_reverted = RevertToSelf();
                                                const DWORD all_groups_everyone_revert_error =
                                                    all_groups_everyone_reverted
                                                        ? ERROR_SUCCESS : GetLastError();
                                                all_groups_everyone_result +=
                                                    L";appcontainer-" +
                                                    std::wstring(all_groups_everyone_api_created
                                                        ? L"created" : L"failed") +
                                                    L";win32=" +
                                                    std::to_wstring(all_groups_everyone_api_error) +
                                                    L";revert=" +
                                                    std::to_wstring(all_groups_everyone_reverted ? 1 : 0) +
                                                    L";revert-win32=" +
                                                    std::to_wstring(all_groups_everyone_revert_error);
                                                if (!all_groups_everyone_reverted)
                                                    throw std::runtime_error(
                                                        "RevertToSelf(LocalService all-groups-including-everyone caller) failed;win32=" +
                                                        std::to_string(all_groups_everyone_revert_error));
                                            }
                                        }
                                    }
                                    result += L";" + all_groups_everyone_result;
                                }
                            }
                        }
                        if (appcontainer_output) {
                            // Only the exact SCM-source clone gets a disposable
                            // process-launch proof. The duplicate variants remain
                            // token-creation controls, keeping this one focused.
                            if (std::wstring(label) ==
                                    L"scm-source-normalized-restricting-sids-clone") {
                                const std::wstring marker_path =
                                    g_marker_path + L".normalized-clone-probe";
                                SetLastError(ERROR_SUCCESS);
                                if (!DeleteFileW(marker_path.c_str()) &&
                                        GetLastError() != ERROR_FILE_NOT_FOUND) {
                                    CloseHandle(appcontainer_output);
                                    throw std::runtime_error(
                                        "could not clear normalized-clone probe marker;win32=" +
                                        std::to_string(GetLastError()));
                                }

                                STARTUPINFOW probe_startup{};
                                probe_startup.cb = sizeof(probe_startup);
                                probe_startup.lpDesktop =
                                    const_cast<LPWSTR>(g_desktop_path.c_str());
                                const std::wstring probe_line =
                                    L"\"" + g_fixture_path +
                                    L"\" --write-staging-marker \"" +
                                    marker_path + L"\" --hold-open";
                                std::vector<wchar_t> probe_command(
                                    probe_line.begin(), probe_line.end());
                                probe_command.push_back(L'\0');
                                PROCESS_INFORMATION probe_process{};
                                SetLastError(ERROR_SUCCESS);
                                const BOOL launched = CreateProcessAsUserW(
                                    appcontainer_output, g_fixture_path.c_str(),
                                    probe_command.data(), nullptr, nullptr, FALSE,
                                    CREATE_SUSPENDED, nullptr, g_staging_root.c_str(),
                                    &probe_startup, &probe_process);
                                const DWORD launch_error = launched
                                    ? ERROR_SUCCESS : GetLastError();
                                result += L";scm-source-normalized-clone-launch=" +
                                    std::wstring(launched ? L"created-suspended" : L"failed") +
                                    L";win32=" + std::to_wstring(launch_error);

                                if (launched) {
                                    Handle process_handle;
                                    process_handle.value = probe_process.hProcess;
                                    Handle thread_handle;
                                    thread_handle.value = probe_process.hThread;
                                    try {
                                        VerifyChildToken(process_handle.value,
                                            source_token.value, package_sid.value);
                                        Handle probe_job;
                                        probe_job.value = CreateJobObjectW(nullptr, nullptr);
                                        Check(probe_job.value != nullptr,
                                            "CreateJobObjectW(normalized-clone launch probe)");
                                        JOBOBJECT_EXTENDED_LIMIT_INFORMATION probe_limits{};
                                        probe_limits.BasicLimitInformation.LimitFlags =
                                            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                                        Check(SetInformationJobObject(probe_job.value,
                                            JobObjectExtendedLimitInformation,
                                            &probe_limits, sizeof(probe_limits)),
                                            "SetInformationJobObject(normalized-clone launch probe)");
                                        Check(AssignProcessToJobObject(probe_job.value,
                                            process_handle.value),
                                            "AssignProcessToJobObject(normalized-clone launch probe)");
                                        BOOL probe_in_job = FALSE;
                                        Check(IsProcessInJob(process_handle.value,
                                            probe_job.value, &probe_in_job),
                                            "IsProcessInJob(normalized-clone launch probe)");
                                        if (!probe_in_job)
                                            throw std::runtime_error(
                                                "normalized-clone child was not assigned to its Job Object");
                                        if (ResumeThread(thread_handle.value) == static_cast<DWORD>(-1))
                                            throw std::runtime_error(
                                                "ResumeThread(normalized-clone launch probe) failed;win32=" +
                                                std::to_string(GetLastError()));
                                        const ULONGLONG deadline = GetTickCount64() + 5000;
                                        bool marker_verified = false;
                                        do {
                                            const DWORD attributes =
                                                GetFileAttributesW(marker_path.c_str());
                                            if (attributes != INVALID_FILE_ATTRIBUTES) {
                                                marker_verified = true;
                                                break;
                                            }
                                            if (WaitForSingleObject(process_handle.value, 0) ==
                                                    WAIT_OBJECT_0)
                                                break;
                                            Sleep(25);
                                        } while (GetTickCount64() < deadline);
                                        if (!marker_verified)
                                            throw std::runtime_error(
                                                "normalized-clone child did not write its staging marker");
                                        if (WaitForSingleObject(process_handle.value, 0) !=
                                                WAIT_TIMEOUT)
                                            throw std::runtime_error(
                                                "normalized-clone child did not remain alive for Job Object proof");
                                        Check(CloseHandle(probe_job.value),
                                            "CloseHandle(normalized-clone launch probe Job Object)");
                                        probe_job.value = nullptr;
                                        const DWORD terminated =
                                            WaitForSingleObject(process_handle.value, 5000);
                                        DWORD exit_code = STILL_ACTIVE;
                                        Check(GetExitCodeProcess(process_handle.value,
                                            &exit_code),
                                            "GetExitCodeProcess(normalized-clone launch probe)");
                                        if (terminated != WAIT_OBJECT_0 ||
                                                exit_code == STILL_ACTIVE)
                                            throw std::runtime_error(
                                                "normalized-clone Job Object closure did not terminate worker");
                                        result += L";scm-source-normalized-clone-launch-proof=marker-verified;job-close-terminated-worker";
                                        if (!DeleteFileW(marker_path.c_str()))
                                            throw std::runtime_error(
                                                "normalized-clone probe marker cleanup failed;win32=" +
                                                std::to_string(GetLastError()));
                                    } catch (...) {
                                        if (process_handle.value &&
                                                WaitForSingleObject(process_handle.value, 0) ==
                                                    WAIT_TIMEOUT)
                                            (void)TerminateProcess(process_handle.value,
                                                ERROR_PROCESS_ABORTED);
                                        (void)WaitForSingleObject(process_handle.value, 5000);
                                        (void)DeleteFileW(marker_path.c_str());
                                        CloseHandle(appcontainer_output);
                                        throw;
                                    }
                                }
                            }
                            CloseHandle(appcontainer_output);
                        }
                    }
                    return result;
                };

            source_probe_result += L";" +
                normalized_scm_restricting_sid_probe(
                    L"scm-source-normalized-restricting-sids-clone",
                    source_token.value);

            HANDLE normalized_primary_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL normalized_primary_created = DuplicateTokenEx(
                source_token.value, TOKEN_QUERY | TOKEN_DUPLICATE |
                    TOKEN_ASSIGN_PRIMARY, nullptr, SecurityImpersonation,
                TokenPrimary, &normalized_primary_raw);
            const DWORD normalized_primary_error = normalized_primary_created
                ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";scm-source-normalized-primary-duplicate=" +
                std::wstring(normalized_primary_created ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(normalized_primary_error);
            if (normalized_primary_created) {
                Handle normalized_primary;
                normalized_primary.value = normalized_primary_raw;
                source_probe_result += L";" +
                    normalized_scm_restricting_sid_probe(
                        L"scm-primary-normalized-restricting-sids-clone",
                        normalized_primary.value);
            }

            HANDLE normalized_impersonation_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL normalized_impersonation_created = DuplicateTokenEx(
                source_token.value, TOKEN_QUERY | TOKEN_DUPLICATE, nullptr,
                SecurityImpersonation, TokenImpersonation,
                &normalized_impersonation_raw);
            const DWORD normalized_impersonation_error =
                normalized_impersonation_created ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";scm-source-normalized-impersonation-duplicate=" +
                std::wstring(normalized_impersonation_created ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(normalized_impersonation_error);
            if (normalized_impersonation_created) {
                Handle normalized_impersonation;
                normalized_impersonation.value = normalized_impersonation_raw;
                source_probe_result += L";" +
                    normalized_scm_restricting_sid_probe(
                        L"scm-impersonation-normalized-restricting-sids-clone",
                        normalized_impersonation.value);
            }

            HANDLE restricted_system_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL restricted_system_created = CreateRestrictedToken(
                own_token.value, 0, 0, nullptr, 0, nullptr,
                static_cast<DWORD>(normalized_restricting_sids.size()),
                normalized_restricting_sids.empty() ? nullptr : normalized_restricting_sids.data(),
                &restricted_system_raw);
            const DWORD restricted_system_error = restricted_system_created
                ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";system-source-restricting-sids-normalized-clone=" +
                std::wstring(restricted_system_created ? L"created" : L"failed") +
                L";count=" + std::to_wstring(normalized_restricting_sids.size()) +
                L";attributes-zero=" + (normalized_attributes_zero ? L"1" : L"0") +
                L";win32=" + std::to_wstring(restricted_system_error);
            if (restricted_system_created) {
                Handle restricted_system;
                restricted_system.value = restricted_system_raw;
                source_probe_result += L";" +
                    token_shape_probe(L"system-source-restricting-sids-normalized-shape",
                        restricted_system.value);

                HANDLE restricted_system_impersonation_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL restricted_system_impersonation_created = DuplicateTokenEx(
                    restricted_system.value, TOKEN_QUERY | TOKEN_DUPLICATE, nullptr,
                    SecurityImpersonation, TokenImpersonation,
                    &restricted_system_impersonation_raw);
                const DWORD impersonation_error = restricted_system_impersonation_created
                    ? ERROR_SUCCESS : GetLastError();
                source_probe_result += L";system-source-restricting-sids-normalized-impersonation=" +
                    std::wstring(restricted_system_impersonation_created ? L"created" : L"failed") +
                    L";win32=" + std::to_wstring(impersonation_error);
                if (restricted_system_impersonation_created) {
                    Handle restricted_system_impersonation;
                    restricted_system_impersonation.value = restricted_system_impersonation_raw;
                    source_probe_result += L";" +
                        token_shape_probe(L"system-source-restricting-sids-normalized-impersonation-shape",
                            restricted_system_impersonation.value);
                    source_probe_result += L";" +
                        native_filter_probe(L"system-source-restricting-sids-normalized-impersonation-filter",
                            restricted_system_impersonation.value);
                }
            }

            source_probe_result += L";" +
                token_shape_probe(L"scm-source-token-shape", source_token.value);
            // Emit the exact SID identities and attributes, not only their
            // count, so the restricted-token access-check inputs can be
            // compared with the successful unrestricted bootstrap token.
            source_probe_result += L";scm-source-restricting-sids=[" +
                FormatSidAttributes(source_token.value, TokenRestrictedSids) + L"]";
            source_probe_result += L";scm-source-groups=[" +
                FormatSidAttributes(source_token.value, TokenGroups) + L"]";
            source_probe_result += L";" +
                token_shape_probe(L"system-token-shape", own_token.value);

            HANDLE native_primary_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL native_primary_created = DuplicateTokenEx(source_token.value,
                TOKEN_QUERY | TOKEN_DUPLICATE, nullptr, SecurityImpersonation,
                TokenPrimary, &native_primary_raw);
            const DWORD native_primary_error = native_primary_created
                ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";scm-native-primary-duplicate=" +
                std::wstring(native_primary_created ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(native_primary_error);
            if (native_primary_created) {
                Handle native_primary;
                native_primary.value = native_primary_raw;
                source_probe_result += L";" +
                    token_shape_probe(L"scm-native-primary-shape", native_primary.value);
                source_probe_result += L";" +
                    native_filter_probe(L"scm-native-primary-filter", native_primary.value);
            }

            HANDLE native_impersonation_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL native_impersonation_created = DuplicateTokenEx(source_token.value,
                TOKEN_QUERY | TOKEN_DUPLICATE, nullptr, SecurityImpersonation,
                TokenImpersonation, &native_impersonation_raw);
            const DWORD native_impersonation_error = native_impersonation_created
                ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";scm-native-impersonation-duplicate=" +
                std::wstring(native_impersonation_created ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(native_impersonation_error);
            if (native_impersonation_created) {
                Handle native_impersonation;
                native_impersonation.value = native_impersonation_raw;
                source_probe_result += L";" +
                    token_shape_probe(L"scm-native-impersonation-shape",
                        native_impersonation.value);
                source_probe_result += L";" +
                    native_filter_probe(L"scm-native-impersonation-filter",
                        native_impersonation.value);
            }
            // Probe whether the disabled LocalService token privileges are the
            // caller-context gate for CreateAppContainerToken. Each test uses a
            // disposable impersonation-token duplicate; the SCM source token and
            // production service identity are never modified.
            auto impersonated_privilege_probe = [&](const wchar_t* privilege_name) -> std::wstring {
                Handle privilege_token;
                if (!DuplicateTokenEx(source_token.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_ADJUST_PRIVILEGES,
                        nullptr, SecurityImpersonation, TokenImpersonation,
                        &privilege_token.value)) {
                    return L"privilege-probe-duplicate-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                LUID privilege_luid{};
                if (!LookupPrivilegeValueW(nullptr, privilege_name, &privilege_luid)) {
                    return L"privilege-probe-lookup-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                TOKEN_PRIVILEGES requested{};
                requested.PrivilegeCount = 1;
                requested.Privileges[0].Luid = privilege_luid;
                requested.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                SetLastError(ERROR_SUCCESS);
                const BOOL adjusted = AdjustTokenPrivileges(privilege_token.value,
                    FALSE, &requested, 0, nullptr, nullptr);
                const DWORD adjust_error = GetLastError();
                bool enabled = false;
                if (adjusted && adjust_error == ERROR_SUCCESS) {
                    const auto privileges = TokenBuffer(privilege_token.value, TokenPrivileges);
                    if (privileges.size() >= sizeof(DWORD)) {
                        const auto* list = reinterpret_cast<const TOKEN_PRIVILEGES*>(privileges.data());
                        if (list->PrivilegeCount <=
                                (privileges.size() - sizeof(DWORD)) / sizeof(LUID_AND_ATTRIBUTES)) {
                            for (DWORD i = 0; i < list->PrivilegeCount; ++i) {
                                const auto& item = list->Privileges[i];
                                if (item.Luid.LowPart == privilege_luid.LowPart &&
                                    item.Luid.HighPart == privilege_luid.HighPart &&
                                    (item.Attributes & SE_PRIVILEGE_ENABLED)) {
                                    enabled = true;
                                    break;
                                }
                            }
                        }
                    }
                }
                std::wstring result = std::wstring(L"privilege-") + privilege_name +
                    L"-enable=" + (enabled ? L"verified" : L"failed") +
                    L";adjust-win32=" + std::to_wstring(adjust_error);
                if (enabled) {
                    HANDLE appcontainer = nullptr;
                    BOOL created = FALSE;
                    DWORD create_error = ERROR_SUCCESS;
                    if (ImpersonateLoggedOnUser(privilege_token.value)) {
                        SetLastError(ERROR_SUCCESS);
                        created = create_appcontainer_token(source_token.value,
                            &security, &appcontainer);
                        create_error = created ? ERROR_SUCCESS : GetLastError();
                        const BOOL reverted = RevertToSelf();
                        const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                        result += L";appcontainer=" +
                            std::wstring(created ? L"created" : L"failed") +
                            L";win32=" + std::to_wstring(create_error) +
                            L";revert=" + std::to_wstring(reverted ? 1 : 0) +
                            L";revert-win32=" + std::to_wstring(revert_error);
                        if (!reverted)
                            throw std::runtime_error("RevertToSelf after privilege probe failed;win32=" +
                                std::to_string(revert_error));
                    } else {
                        result += L";impersonation=failed;win32=" +
                            std::to_wstring(GetLastError());
                    }
                    if (appcontainer) CloseHandle(appcontainer);
                }
                return result;
            };
            source_probe_result += L";" +
                impersonated_privilege_probe(L"SeAssignPrimaryTokenPrivilege");
            source_probe_result += L";" +
                impersonated_privilege_probe(L"SeIncreaseQuotaPrivilege");
            source_probe_result += L";" +
                impersonated_privilege_probe(L"SeTcbPrivilege");

            // Compare the caller's SeTcbPrivilege state under disposable
            // LocalSystem impersonation-token copies while keeping the exact
            // SCM LocalService source token and AppContainer request unchanged.
            // The broker process token and production service identity are
            // never modified.
            auto system_tcb_caller_probe = [&](bool enable_tcb) -> std::wstring {
                Handle caller_process_token;
                if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
                        &caller_process_token.value)) {
                    return L"system-tcb-caller-open-process-token-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                Handle caller_impersonation_token;
                if (!DuplicateTokenEx(caller_process_token.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_ADJUST_PRIVILEGES,
                        nullptr, SecurityImpersonation, TokenImpersonation,
                        &caller_impersonation_token.value)) {
                    return L"system-tcb-caller-duplicate-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                LUID tcb_luid{};
                if (!LookupPrivilegeValueW(nullptr, SE_TCB_NAME, &tcb_luid)) {
                    return L"system-tcb-caller-lookup-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                TOKEN_PRIVILEGES requested{};
                requested.PrivilegeCount = 1;
                requested.Privileges[0].Luid = tcb_luid;
                requested.Privileges[0].Attributes =
                    enable_tcb ? SE_PRIVILEGE_ENABLED : 0;
                SetLastError(ERROR_SUCCESS);
                const BOOL adjusted = AdjustTokenPrivileges(caller_impersonation_token.value,
                    FALSE, &requested, 0, nullptr, nullptr);
                const DWORD adjust_error = GetLastError();
                if (!adjusted || adjust_error != ERROR_SUCCESS) {
                    return std::wstring(L"system-tcb-caller-adjust-failed;requested=") +
                        (enable_tcb ? L"enabled" : L"disabled") +
                        L";win32=" + std::to_wstring(adjust_error);
                }
                bool actual_enabled = false;
                const auto privilege_buffer = TokenBuffer(caller_impersonation_token.value,
                    TokenPrivileges);
                if (privilege_buffer.size() >= sizeof(DWORD)) {
                    const auto* list = reinterpret_cast<const TOKEN_PRIVILEGES*>(
                        privilege_buffer.data());
                    if (list->PrivilegeCount <=
                            (privilege_buffer.size() - sizeof(DWORD)) /
                                sizeof(LUID_AND_ATTRIBUTES)) {
                        for (DWORD i = 0; i < list->PrivilegeCount; ++i) {
                            const auto& item = list->Privileges[i];
                            if (item.Luid.LowPart == tcb_luid.LowPart &&
                                item.Luid.HighPart == tcb_luid.HighPart) {
                                actual_enabled = (item.Attributes & SE_PRIVILEGE_ENABLED) != 0;
                                break;
                            }
                        }
                    }
                }
                if (actual_enabled != enable_tcb) {
                    return std::wstring(L"system-tcb-caller-state-mismatch;requested=") +
                        (enable_tcb ? L"enabled" : L"disabled") +
                        L";actual=" + (actual_enabled ? L"enabled" : L"disabled");
                }
                if (!ImpersonateLoggedOnUser(caller_impersonation_token.value)) {
                    return L"system-tcb-caller-impersonate-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                HANDLE appcontainer = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL created = create_appcontainer_token(source_token.value,
                    &security, &appcontainer);
                const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
                const BOOL reverted = RevertToSelf();
                const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                if (appcontainer) CloseHandle(appcontainer);
                if (!reverted)
                    throw std::runtime_error("RevertToSelf after SYSTEM TCB caller probe failed;win32=" +
                        std::to_string(revert_error));
                return std::wstring(L"system-tcb-caller-requested=") +
                    (enable_tcb ? L"enabled" : L"disabled") +
                    L";state-verified=1;appcontainer=" +
                    (created ? L"created" : L"failed") +
                    L";create-win32=" + std::to_wstring(create_error) +
                    L";revert=1;revert-win32=" + std::to_wstring(revert_error);
            };
            source_probe_result += L";" + system_tcb_caller_probe(false);
            source_probe_result += L";" + system_tcb_caller_probe(true);

            // Test whether mere possession of SeTcbPrivilege (even disabled)
            // distinguishes SYSTEM from LocalService. Earlier probes only toggled
            // the enabled bit; this disposable SYSTEM caller has the privilege
            // removed entirely. The SCM source token and broker process token are
            // never modified. Emit a separate entry/result report so this test
            // cannot be silently lost inside the aggregate diagnostic string.
            {
                AppendReport(L"system-caller-se-tcb-removed-probe-entered=1");
                LUID tcb_luid{};
                if (!LookupPrivilegeValueW(nullptr, SE_TCB_NAME, &tcb_luid))
                    throw std::runtime_error("LookupPrivilegeValueW(SeTcbPrivilege removal probe) failed;win32=" +
                        std::to_string(GetLastError()));
                LUID_AND_ATTRIBUTES privilege_to_remove{};
                privilege_to_remove.Luid = tcb_luid;
                privilege_to_remove.Attributes = SE_PRIVILEGE_REMOVED;
                HANDLE restricted_primary_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL restricted_created = CreateRestrictedToken(
                    own_token.value, 0, 0, nullptr, 1, &privilege_to_remove,
                    0, nullptr, &restricted_primary_raw);
                const DWORD restricted_error = restricted_created ? ERROR_SUCCESS : GetLastError();
                std::wstring result =
                    L"system-caller-se-tcb-removed;created=" +
                    std::wstring(restricted_created ? L"1" : L"0") +
                    L";create-win32=" + std::to_wstring(restricted_error);
                if (restricted_created) {
                    Handle restricted_primary;
                    restricted_primary.value = restricted_primary_raw;
                    const auto privileges = TokenBuffer(restricted_primary.value, TokenPrivileges);
                    if (privileges.size() < sizeof(DWORD))
                        throw std::runtime_error("SeTcb-removed caller TokenPrivileges buffer is truncated");
                    const auto* list =
                        reinterpret_cast<const TOKEN_PRIVILEGES*>(privileges.data());
                    if (list->PrivilegeCount >
                        (privileges.size() - sizeof(DWORD)) / sizeof(LUID_AND_ATTRIBUTES))
                        throw std::runtime_error("SeTcb-removed caller TokenPrivileges count exceeds buffer");
                    bool tcb_present = false;
                    for (DWORD i = 0; i < list->PrivilegeCount; ++i) {
                        const auto& item = list->Privileges[i];
                        if (item.Luid.LowPart == tcb_luid.LowPart &&
                            item.Luid.HighPart == tcb_luid.HighPart) {
                            tcb_present = true;
                            break;
                        }
                    }
                    result += L";tcb-absent-verified=" +
                        std::wstring(tcb_present ? L"0" : L"1");
                    if (tcb_present)
                        throw std::runtime_error("CreateRestrictedToken did not remove SeTcbPrivilege");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(restricted_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(SeTcb-removed SYSTEM caller)");
                    HANDLE appcontainer = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                        throw std::runtime_error("ImpersonateLoggedOnUser(SeTcb-removed SYSTEM caller) failed;win32=" +
                            std::to_string(GetLastError()));
                    SetLastError(ERROR_SUCCESS);
                    const BOOL created = create_appcontainer_token(
                        source_token.value, &security, &appcontainer);
                    const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (appcontainer) CloseHandle(appcontainer);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after SeTcb-removed caller probe failed;win32=" +
                            std::to_string(revert_error));
                    result += L";appcontainer=" +
                        std::wstring(created ? L"created" : L"failed") +
                        L";create-win32=" + std::to_wstring(create_error) +
                        L";revert=1;revert-win32=" + std::to_wstring(revert_error);
                }
                source_probe_result += L";" + result;
                AppendReport(L"system-caller-se-tcb-removed-probe-result=" + result);
            }

            // Repeat the controlled caller-token comparison for SeDebugPrivilege.
            // Only a disposable duplicate of the SYSTEM token is adjusted; the
            // broker process token and Restore service token remain unchanged.
            auto system_debug_caller_probe = [&](bool enable_debug) -> std::wstring {
                Handle caller_process_token;
                if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
                        &caller_process_token.value)) {
                    return L"system-debug-caller-open-process-token-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                Handle caller_impersonation_token;
                if (!DuplicateTokenEx(caller_process_token.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_ADJUST_PRIVILEGES,
                        nullptr, SecurityImpersonation, TokenImpersonation,
                        &caller_impersonation_token.value)) {
                    return L"system-debug-caller-duplicate-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                LUID debug_luid{};
                if (!LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &debug_luid)) {
                    return L"system-debug-caller-lookup-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                TOKEN_PRIVILEGES requested{};
                requested.PrivilegeCount = 1;
                requested.Privileges[0].Luid = debug_luid;
                requested.Privileges[0].Attributes =
                    enable_debug ? SE_PRIVILEGE_ENABLED : 0;
                SetLastError(ERROR_SUCCESS);
                const BOOL adjusted = AdjustTokenPrivileges(caller_impersonation_token.value,
                    FALSE, &requested, 0, nullptr, nullptr);
                const DWORD adjust_error = GetLastError();
                if (!adjusted || adjust_error != ERROR_SUCCESS) {
                    return std::wstring(L"system-debug-caller-adjust-failed;requested=") +
                        (enable_debug ? L"enabled" : L"disabled") +
                        L";win32=" + std::to_wstring(adjust_error);
                }
                bool actual_enabled = false;
                const auto privilege_buffer = TokenBuffer(caller_impersonation_token.value,
                    TokenPrivileges);
                if (privilege_buffer.size() >= sizeof(DWORD)) {
                    const auto* list = reinterpret_cast<const TOKEN_PRIVILEGES*>(
                        privilege_buffer.data());
                    if (list->PrivilegeCount <=
                            (privilege_buffer.size() - sizeof(DWORD)) /
                                sizeof(LUID_AND_ATTRIBUTES)) {
                        for (DWORD i = 0; i < list->PrivilegeCount; ++i) {
                            const auto& item = list->Privileges[i];
                            if (item.Luid.LowPart == debug_luid.LowPart &&
                                item.Luid.HighPart == debug_luid.HighPart) {
                                actual_enabled = (item.Attributes & SE_PRIVILEGE_ENABLED) != 0;
                                break;
                            }
                        }
                    }
                }
                if (actual_enabled != enable_debug) {
                    return std::wstring(L"system-debug-caller-state-mismatch;requested=") +
                        (enable_debug ? L"enabled" : L"disabled") +
                        L";actual=" + (actual_enabled ? L"enabled" : L"disabled");
                }
                if (!ImpersonateLoggedOnUser(caller_impersonation_token.value)) {
                    return L"system-debug-caller-impersonate-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                HANDLE appcontainer = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL created = create_appcontainer_token(source_token.value,
                    &security, &appcontainer);
                const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
                const BOOL reverted = RevertToSelf();
                const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                if (appcontainer) CloseHandle(appcontainer);
                if (!reverted)
                    throw std::runtime_error("RevertToSelf after SYSTEM debug caller probe failed;win32=" +
                        std::to_string(revert_error));
                return std::wstring(L"system-debug-caller-requested=") +
                    (enable_debug ? L"enabled" : L"disabled") +
                    L";state-verified=1;appcontainer=" +
                    (created ? L"created" : L"failed") +
                    L";create-win32=" + std::to_wstring(create_error) +
                    L";revert=1;revert-win32=" + std::to_wstring(revert_error);
            };
            source_probe_result += L";" + system_debug_caller_probe(false);
            source_probe_result += L";" + system_debug_caller_probe(true);

            // Isolate whether CreateAppContainerToken rejects a restricted
            // effective caller independently of the caller's account identity.
            // Build a disposable restricted SYSTEM impersonation token with
            // SYSTEM and Everyone as restricting SIDs, verify its shape, and
            // call the API with the unchanged SCM LocalService source token.
            auto restricted_system_caller_probe = [&]() -> std::wstring {
                Handle system_process_token;
                if (!OpenProcessToken(GetCurrentProcess(),
                        TOKEN_QUERY | TOKEN_DUPLICATE, &system_process_token.value)) {
                    return L"restricted-system-caller-open-token-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                LocalSid system_sid;
                LocalSid everyone_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value) ||
                    !ConvertStringSidToSidW(L"S-1-1-0", &everyone_sid.value)) {
                    return L"restricted-system-caller-sid-conversion-failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                SID_AND_ATTRIBUTES restricting_sids[2]{};
                restricting_sids[0].Sid = system_sid.value;
                restricting_sids[0].Attributes = 0;
                restricting_sids[1].Sid = everyone_sid.value;
                restricting_sids[1].Attributes = 0;

                HANDLE restricted_primary_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL restricted_created = CreateRestrictedToken(
                    system_process_token.value, 0, 0, nullptr, 0, nullptr,
                    2, restricting_sids, &restricted_primary_raw);
                const DWORD restricted_error = restricted_created
                    ? ERROR_SUCCESS : GetLastError();
                Handle restricted_primary;
                restricted_primary.value = restricted_primary_raw;
                if (!restricted_created) {
                    return L"restricted-system-caller-token=failed;win32=" +
                        std::to_wstring(restricted_error);
                }

                if (_wcsicmp(TokenUserSid(restricted_primary.value).c_str(),
                        L"S-1-5-18") != 0) {
                    return L"restricted-system-caller-token=wrong-user";
                }
                const auto actual_restricting_sids =
                    TokenSidList(restricted_primary.value, TokenRestrictedSids);
                if (actual_restricting_sids.size() != 2 ||
                    !Contains(actual_restricting_sids, L"S-1-5-18") ||
                    !Contains(actual_restricting_sids, L"S-1-1-0")) {
                    return L"restricted-system-caller-token=unexpected-restricting-sids";
                }

                Handle restricted_impersonation;
                Check(DuplicateTokenEx(restricted_primary.value,
                    TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                    TokenImpersonation, &restricted_impersonation.value),
                    "DuplicateTokenEx(restricted SYSTEM caller impersonation)");
                // Preserve the exact successful control caller's complete token
                // composition so it can be compared with the actual SCM LocalService
                // caller: user, groups and attributes, restricting SIDs, integrity,
                // session, and privilege presence/attributes.
                ReportTokenSnapshot(L"broker-effective-caller-restricted-system",
                    restricted_impersonation.value);
                // The workflow currently forwards selected broker report lines;
                // emit this control token's compact composition directly so the
                // successful caller can be compared with LocalService in CI logs.
                std::wstringstream restricted_caller_shape;
                restricted_caller_shape
                    << L"APPCONTAINER-DIAGNOSTIC: restricted-system-caller-shape=user:"
                    << TokenUserSid(restricted_impersonation.value)
                    << L";groups:[" << FormatSidAttributes(restricted_impersonation.value, TokenGroups)
                    << L"];restricting-sids:["
                    << FormatSidAttributes(restricted_impersonation.value, TokenRestrictedSids)
                    << L"]";
                std::wcout << restricted_caller_shape.str() << std::endl;
                HANDLE appcontainer = nullptr;
                if (!ImpersonateLoggedOnUser(restricted_impersonation.value)) {
                    return L"restricted-system-caller-impersonation=failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                SetLastError(ERROR_SUCCESS);
                const BOOL created = create_appcontainer_token(
                    source_token.value, &security, &appcontainer);
                const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
                const BOOL reverted = RevertToSelf();
                const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                if (appcontainer) CloseHandle(appcontainer);
                if (!reverted)
                    throw std::runtime_error(
                        "RevertToSelf after restricted SYSTEM caller probe failed;win32=" +
                        std::to_string(revert_error));
                return L"restricted-system-caller-token=verified;restricting-sids=SYSTEM+Everyone;appcontainer=" +
                    std::wstring(created ? L"created" : L"failed") +
                    L";create-win32=" + std::to_wstring(create_error) +
                    L";caller-user=" + TokenUserSid(restricted_impersonation.value) +
                    L";caller-groups=[" +
                    FormatSidAttributes(restricted_impersonation.value, TokenGroups) +
                    L"];caller-restricting-sids=[" +
                    FormatSidAttributes(restricted_impersonation.value, TokenRestrictedSids) +
                    L"];revert=1;revert-win32=0";
            };
            source_probe_result += L";" + restricted_system_caller_probe();

            // Least-privilege follow-up: retain the same SYSTEM + Everyone
            // restricting-SID shape that succeeded above, but disable all
            // optional privileges in a disposable caller token. The SCM
            // LocalService source token passed to CreateAppContainerToken is
            // unchanged. This is an effective-thread-caller diagnostic only;
            // the broker process primary token remains SYSTEM.
            {
                Handle system_process_token;
                if (!OpenProcessToken(GetCurrentProcess(),
                        TOKEN_QUERY | TOKEN_DUPLICATE, &system_process_token.value)) {
                    source_probe_result += L";restricted-system-no-privileges=open-token-failed;win32=" +
                        std::to_wstring(GetLastError());
                } else {
                    LocalSid system_sid;
                    LocalSid everyone_sid;
                    if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value) ||
                        !ConvertStringSidToSidW(L"S-1-1-0", &everyone_sid.value)) {
                        source_probe_result += L";restricted-system-no-privileges=sid-conversion-failed;win32=" +
                            std::to_wstring(GetLastError());
                    } else {
                        SID_AND_ATTRIBUTES restricting_sids[2]{};
                        restricting_sids[0].Sid = system_sid.value;
                        restricting_sids[1].Sid = everyone_sid.value;
                        HANDLE restricted_primary_raw = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL restricted_created = CreateRestrictedToken(
                            system_process_token.value, DISABLE_MAX_PRIVILEGE,
                            0, nullptr, 0, nullptr, 2, restricting_sids,
                            &restricted_primary_raw);
                        const DWORD restricted_error = restricted_created
                            ? ERROR_SUCCESS : GetLastError();
                        Handle restricted_primary;
                        restricted_primary.value = restricted_primary_raw;
                        if (!restricted_created) {
                            source_probe_result += L";restricted-system-no-privileges=token-create-failed;win32=" +
                                std::to_wstring(restricted_error);
                        } else {
                            const auto actual_sids = TokenSidList(
                                restricted_primary.value, TokenRestrictedSids);
                            if (_wcsicmp(TokenUserSid(restricted_primary.value).c_str(),
                                    L"S-1-5-18") != 0 ||
                                actual_sids.size() != 2 ||
                                !Contains(actual_sids, L"S-1-5-18") ||
                                !Contains(actual_sids, L"S-1-1-0")) {
                                source_probe_result += L";restricted-system-no-privileges=token-shape-invalid";
                            } else {
                                Handle restricted_impersonation;
                                Check(DuplicateTokenEx(restricted_primary.value,
                                    TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                                    SecurityImpersonation, TokenImpersonation,
                                    &restricted_impersonation.value),
                                    "DuplicateTokenEx(restricted SYSTEM no-privileges caller)");
                                ReportTokenSnapshot(
                                    L"broker-effective-caller-restricted-system-no-privileges",
                                    restricted_impersonation.value);
                                std::wcout << L"APPCONTAINER-DIAGNOSTIC: restricted-system-no-privileges-shape="
                                    << FormatTokenComparison(
                                        restricted_impersonation.value,
                                        L"restricted-system-no-privileges")
                                    << std::endl;
                                if (!ImpersonateLoggedOnUser(restricted_impersonation.value)) {
                                    source_probe_result += L";restricted-system-no-privileges=impersonation-failed;win32=" +
                                        std::to_wstring(GetLastError());
                                } else {
                                    HANDLE appcontainer = nullptr;
                                    SetLastError(ERROR_SUCCESS);
                                    const BOOL created = create_appcontainer_token(
                                        source_token.value, &security, &appcontainer);
                                    const DWORD create_error = created
                                        ? ERROR_SUCCESS : GetLastError();
                                    const BOOL reverted = RevertToSelf();
                                    const DWORD revert_error = reverted
                                        ? ERROR_SUCCESS : GetLastError();
                                    if (appcontainer) CloseHandle(appcontainer);
                                    if (!reverted)
                                        throw std::runtime_error(
                                            "RevertToSelf after restricted SYSTEM no-privileges probe failed;win32=" +
                                            std::to_string(revert_error));
                                    source_probe_result += L";restricted-system-no-privileges=verified;restricting-sids=SYSTEM+Everyone;appcontainer=" +
                                        std::wstring(created ? L"created" : L"failed") +
                                        L";create-win32=" + std::to_wstring(create_error) +
                                        L";revert=1;revert-win32=0";
                                }
                            }
                        }
                    }
                }
            }

            // Isolate the caller's restricting-SID set: create a disposable
            // SYSTEM impersonation caller carrying the exact four restricting
            // SIDs from the real SCM LocalService source token. The source token
            // passed to CreateAppContainerToken remains unchanged. This tests
            // whether the LocalService-specific restricting-SID combination,
            // rather than its account or ordinary groups, is sufficient to
            // reproduce the access denial.
            {
                HANDLE matched_restricting_primary_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL matched_restricting_created = CreateRestrictedToken(
                    own_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(normalized_restricting_sids.size()),
                    normalized_restricting_sids.empty()
                        ? nullptr : normalized_restricting_sids.data(),
                    &matched_restricting_primary_raw);
                const DWORD matched_restricting_error = matched_restricting_created
                    ? ERROR_SUCCESS : GetLastError();
                source_probe_result += L";system-caller-localservice-restricting-sids=" +
                    std::wstring(matched_restricting_created ? L"created" : L"failed") +
                    L";count=" + std::to_wstring(normalized_restricting_sids.size()) +
                    L";win32=" + std::to_wstring(matched_restricting_error);
                if (matched_restricting_created) {
                    Handle matched_restricting_primary;
                    matched_restricting_primary.value = matched_restricting_primary_raw;
                    const auto matched_sids = TokenSidList(
                        matched_restricting_primary.value, TokenRestrictedSids);
                    if (matched_sids.size() != normalized_restricting_sids.size())
                        throw std::runtime_error(
                            "SYSTEM caller restricting-SID control count mismatch");
                    Handle matched_restricting_impersonation;
                    Check(DuplicateTokenEx(matched_restricting_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &matched_restricting_impersonation.value),
                        "DuplicateTokenEx(SYSTEM caller with LocalService restricting SIDs)");
                    ReportTokenSnapshot(
                        L"broker-effective-caller-system-localservice-restricting-sids",
                        matched_restricting_impersonation.value);
                    HANDLE matched_appcontainer = nullptr;
                    if (!ImpersonateLoggedOnUser(matched_restricting_impersonation.value)) {
                        source_probe_result += L";system-caller-localservice-restricting-sids-impersonation=failed;win32=" +
                            std::to_wstring(GetLastError());
                    } else {
                        SetLastError(ERROR_SUCCESS);
                        const BOOL matched_appcontainer_created = create_appcontainer_token(
                            source_token.value, &security, &matched_appcontainer);
                        const DWORD matched_appcontainer_error = matched_appcontainer_created
                            ? ERROR_SUCCESS : GetLastError();
                        const BOOL matched_reverted = RevertToSelf();
                        const DWORD matched_revert_error = matched_reverted
                            ? ERROR_SUCCESS : GetLastError();
                        if (matched_appcontainer) CloseHandle(matched_appcontainer);
                        if (!matched_reverted)
                            throw std::runtime_error(
                                "RevertToSelf after matched restricting-SID control failed;win32=" +
                                std::to_string(matched_revert_error));
                        source_probe_result +=
                            L";system-caller-localservice-restricting-sids-appcontainer=" +
                            std::wstring(matched_appcontainer_created ? L"created" : L"failed") +
                            L";win32=" + std::to_wstring(matched_appcontainer_error) +
                            L";revert=1;revert-win32=0";
                    }
                }
            }

            // Diagnostic-only leave-one-out matrix: retain three of the four
            // LocalService restricting SIDs in each disposable SYSTEM caller.
            // The real SCM source token is never modified. This identifies
            // whether one SID is necessary for the matched-set denial.
            {
                const std::vector<std::pair<std::wstring, std::wstring>> omitted_sid_labels = {
                    { g_service_sid, L"restore-service-sid" },
                    { L"S-1-1-0", L"everyone-sid" },
                    { L"S-1-5-33", L"write-restricted-sid" }
                };
                std::wstring matrix_result = L"system-caller-restricting-sid-leave-one-out";
                const auto source_restricted = TokenBuffer(source_token.value, TokenRestrictedSids);
                const auto* source_groups = reinterpret_cast<const TOKEN_GROUPS*>(source_restricted.data());
                std::wstring logon_sid;
                for (DWORD i = 0; i < source_groups->GroupCount; ++i) {
                    const std::wstring candidate = SidText(source_groups->Groups[i].Sid);
                    if (candidate.rfind(L"S-1-5-5-", 0) == 0) {
                        if (!logon_sid.empty())
                            throw std::runtime_error("multiple service logon restricting SIDs in leave-one-out matrix");
                        logon_sid = candidate;
                    }
                }
                if (logon_sid.empty())
                    throw std::runtime_error("service logon restricting SID missing from leave-one-out matrix");
                auto cases = omitted_sid_labels;
                cases.push_back({ logon_sid, L"logon-sid" });
                for (const auto& omitted : cases) {
                    std::vector<SID_AND_ATTRIBUTES> subset;
                    for (const auto& entry : normalized_restricting_sids) {
                        if (_wcsicmp(SidText(entry.Sid).c_str(), omitted.first.c_str()) != 0)
                            subset.push_back(entry);
                    }
                    if (subset.size() != 3)
                        throw std::runtime_error("leave-one-out restricting-SID subset did not contain exactly three SIDs");
                    HANDLE caller_primary_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL caller_created = CreateRestrictedToken(
                        own_token.value, 0, 0, nullptr, 0, nullptr,
                        static_cast<DWORD>(subset.size()), subset.data(), &caller_primary_raw);
                    const DWORD caller_create_error = caller_created ? ERROR_SUCCESS : GetLastError();
                    matrix_result += L";omit-" + omitted.second + L"=" +
                        std::wstring(caller_created ? L"created" : L"caller-failed") +
                        L";create-win32=" + std::to_wstring(caller_create_error);
                    if (!caller_created) continue;
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual_subset = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual_subset.size() != 3 ||
                        Contains(actual_subset, omitted.first))
                        throw std::runtime_error("leave-one-out caller token does not match its intended three-SID set");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(leave-one-out SYSTEM caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value)) {
                        matrix_result += L";impersonate-failed;win32=" + std::to_wstring(GetLastError());
                        continue;
                    }
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after leave-one-out caller probe failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) +
                        L";revert=1";
                }
                source_probe_result += L";" + matrix_result;
            }

            // Diagnostic-only single-SID matrix: each disposable SYSTEM caller
            // carries exactly one of the four LocalService restricting SIDs.
            // Combined with the leave-one-out matrix, this distinguishes an
            // individually sufficient SID from a multi-SID interaction.
            {
                const auto source_restricted = TokenBuffer(source_token.value, TokenRestrictedSids);
                const auto* source_groups = reinterpret_cast<const TOKEN_GROUPS*>(source_restricted.data());
                std::vector<std::pair<std::wstring, std::wstring>> single_sid_cases = {
                    { g_service_sid, L"restore-service-sid" },
                    { L"S-1-1-0", L"everyone-sid" },
                    { L"S-1-5-33", L"write-restricted-sid" }
                };
                for (DWORD i = 0; i < source_groups->GroupCount; ++i) {
                    const std::wstring candidate = SidText(source_groups->Groups[i].Sid);
                    if (candidate.rfind(L"S-1-5-5-", 0) == 0)
                        single_sid_cases.push_back({ candidate, L"logon-sid" });
                }
                if (single_sid_cases.size() != 4)
                    throw std::runtime_error("single-SID matrix did not identify exactly four source restricting SIDs");
                std::wstring matrix_result = L"system-caller-restricting-sid-singleton";
                for (const auto& item : single_sid_cases) {
                    PSID sid = nullptr;
                    if (!ConvertStringSidToSidW(item.first.c_str(), &sid))
                        throw std::runtime_error("ConvertStringSidToSidW(single-SID matrix) failed;win32=" +
                            std::to_string(GetLastError()));
                    LocalSid sid_owner;
                    sid_owner.value = sid;
                    SID_AND_ATTRIBUTES one_sid{};
                    one_sid.Sid = sid_owner.value;
                    one_sid.Attributes = 0;
                    HANDLE caller_primary_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL caller_created = CreateRestrictedToken(
                        own_token.value, 0, 0, nullptr, 0, nullptr, 1, &one_sid,
                        &caller_primary_raw);
                    const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                    matrix_result += L";only-" + item.second + L"=" +
                        std::wstring(caller_created ? L"created" : L"caller-failed") +
                        L";create-win32=" + std::to_wstring(caller_error);
                    if (!caller_created) continue;
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual.size() != 1 || _wcsicmp(actual[0].c_str(), item.first.c_str()) != 0)
                        throw std::runtime_error("single-SID caller token does not match intended restricting SID");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(single-SID SYSTEM caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value)) {
                        matrix_result += L";impersonate-failed;win32=" + std::to_wstring(GetLastError());
                        continue;
                    }
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after single-SID caller probe failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                source_probe_result += L";" + matrix_result;
            }

            // Follow-up control: include the SYSTEM caller's own user SID in
            // each restricting-SID set. #490 showed that every LocalService
            // restricting SID failed alone; #483 succeeded with SYSTEM+Everyone.
            // These disposable SYSTEM callers test whether retaining SYSTEM in
            // the restricting set changes the result, without touching the SCM
            // LocalService token or changing any production security setting.
            {
                const auto source_restricted = TokenBuffer(source_token.value, TokenRestrictedSids);
                const auto* source_groups = reinterpret_cast<const TOKEN_GROUPS*>(source_restricted.data());
                std::vector<std::pair<std::wstring, std::wstring>> caller_sid_cases = {
                    { L"", L"system-user-sid-only" },
                    { g_service_sid, L"system-plus-restore-service-sid" },
                    { L"S-1-1-0", L"system-plus-everyone-sid" },
                    { L"S-1-5-33", L"system-plus-write-restricted-sid" }
                };
                for (DWORD i = 0; i < source_groups->GroupCount; ++i) {
                    const std::wstring candidate = SidText(source_groups->Groups[i].Sid);
                    if (candidate.rfind(L"S-1-5-5-", 0) == 0)
                        caller_sid_cases.push_back({ candidate, L"system-plus-logon-sid" });
                }
                if (caller_sid_cases.size() != 5)
                    throw std::runtime_error("SYSTEM-inclusive caller matrix did not identify exactly five cases");
                std::wstring matrix_result = L"system-caller-restricting-sid-with-system";
                for (const auto& item : caller_sid_cases) {
                    LocalSid system_sid;
                    if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value))
                        throw std::runtime_error("ConvertStringSidToSidW(SYSTEM caller SID) failed;win32=" +
                            std::to_string(GetLastError()));
                    std::vector<SID_AND_ATTRIBUTES> restricting_sids;
                    SID_AND_ATTRIBUTES system_entry{};
                    system_entry.Sid = system_sid.value;
                    system_entry.Attributes = 0;
                    restricting_sids.push_back(system_entry);
                    LocalSid additional_sid;
                    if (!item.first.empty()) {
                        if (!ConvertStringSidToSidW(item.first.c_str(), &additional_sid.value))
                            throw std::runtime_error("ConvertStringSidToSidW(SYSTEM-inclusive candidate SID) failed;win32=" +
                                std::to_string(GetLastError()));
                        SID_AND_ATTRIBUTES additional_entry{};
                        additional_entry.Sid = additional_sid.value;
                        additional_entry.Attributes = 0;
                        restricting_sids.push_back(additional_entry);
                    }
                    HANDLE caller_primary_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL caller_created = CreateRestrictedToken(
                        own_token.value, 0, 0, nullptr, 0, nullptr,
                        static_cast<DWORD>(restricting_sids.size()),
                        restricting_sids.data(), &caller_primary_raw);
                    const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                    matrix_result += L";" + item.second + L"=" +
                        std::wstring(caller_created ? L"created" : L"caller-failed") +
                        L";create-win32=" + std::to_wstring(caller_error);
                    if (!caller_created) continue;
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual.size() != restricting_sids.size() ||
                        !Contains(actual, L"S-1-5-18") ||
                        (!item.first.empty() && !Contains(actual, item.first)))
                        throw std::runtime_error("SYSTEM-inclusive caller token does not match its intended restricting-SID set");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(SYSTEM-inclusive caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value)) {
                        matrix_result += L";impersonate-failed;win32=" + std::to_wstring(GetLastError());
                        continue;
                    }
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after SYSTEM-inclusive caller probe failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                source_probe_result += L";" + matrix_result;
            }

            // Follow-up matrix: pair SYSTEM with each enabled ordinary group
            // in the real disposable SYSTEM broker token. #493 showed that
            // SYSTEM+Everyone succeeds while SYSTEM plus each LocalService
            // restricting SID fails. This tests whether the successful pair
            // works because Everyone is also an enabled ordinary group in the
            // caller token, rather than because Everyone has a special role.
            // Only disposable caller tokens are created; the SCM LocalService
            // source token remains unchanged.
            {
                const auto caller_groups_buffer = TokenBuffer(own_token.value, TokenGroups);
                const auto* caller_groups =
                    reinterpret_cast<const TOKEN_GROUPS*>(caller_groups_buffer.data());
                if (caller_groups_buffer.size() < offsetof(TOKEN_GROUPS, Groups) ||
                    caller_groups->GroupCount >
                        (caller_groups_buffer.size() - offsetof(TOKEN_GROUPS, Groups)) /
                            sizeof(SID_AND_ATTRIBUTES))
                    throw std::runtime_error("SYSTEM caller group list is truncated or invalid");
                LocalSid system_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(SYSTEM caller SID group matrix) failed;win32=" +
                        std::to_string(GetLastError()));
                std::wstring matrix_result = L"system-caller-enabled-group-intersection";
                size_t tested_groups = 0;
                for (DWORD i = 0; i < caller_groups->GroupCount; ++i) {
                    const auto& group = caller_groups->Groups[i];
                    if ((group.Attributes & SE_GROUP_ENABLED) == 0 ||
                        (group.Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0)
                        continue;
                    const std::wstring candidate = SidText(group.Sid);
                    if (_wcsicmp(candidate.c_str(), L"S-1-5-18") == 0 ||
                        candidate.rfind(L"S-1-16-", 0) == 0)
                        continue;
                    std::vector<SID_AND_ATTRIBUTES> restricting_sids(2);
                    restricting_sids[0].Sid = system_sid.value;
                    restricting_sids[0].Attributes = 0;
                    restricting_sids[1].Sid = group.Sid;
                    restricting_sids[1].Attributes = 0;
                    HANDLE caller_primary_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL caller_created = CreateRestrictedToken(
                        own_token.value, 0, 0, nullptr, 0, nullptr,
                        static_cast<DWORD>(restricting_sids.size()),
                        restricting_sids.data(), &caller_primary_raw);
                    const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                    matrix_result += L";group=" + candidate +
                        L";attributes=0x" + [&]() {
                            std::wstringstream value;
                            value << std::hex << group.Attributes;
                            return value.str();
                        }() +
                        L";created=" + std::wstring(caller_created ? L"1" : L"0") +
                        L";create-win32=" + std::to_wstring(caller_error);
                    if (!caller_created) continue;
                    ++tested_groups;
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual.size() != 2 || !Contains(actual, L"S-1-5-18") ||
                        !Contains(actual, candidate))
                        throw std::runtime_error("SYSTEM enabled-group caller restricting set did not match requested pair");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(SYSTEM enabled-group caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value)) {
                        matrix_result += L";impersonate-failed;win32=" + std::to_wstring(GetLastError());
                        continue;
                    }
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after SYSTEM enabled-group matrix failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                if (tested_groups == 0)
                    throw std::runtime_error("SYSTEM enabled-group matrix did not test any caller groups");
                source_probe_result += L";" + matrix_result;
            }

            // Cross-check the enabled-group intersection using the actual SCM
            // LocalService source token rather than SYSTEM's own group list.
            // Each disposable SYSTEM caller is restricted by SYSTEM plus one
            // enabled ordinary LocalService group. The source token is unchanged.
            {
                const auto source_groups_buffer = TokenBuffer(source_token.value, TokenGroups);
                if (source_groups_buffer.size() < offsetof(TOKEN_GROUPS, Groups))
                    throw std::runtime_error("SCM LocalService group list is truncated");
                const auto* source_groups =
                    reinterpret_cast<const TOKEN_GROUPS*>(source_groups_buffer.data());
                if (source_groups->GroupCount >
                    (source_groups_buffer.size() - offsetof(TOKEN_GROUPS, Groups)) /
                        sizeof(SID_AND_ATTRIBUTES))
                    throw std::runtime_error("SCM LocalService group list is invalid");
                LocalSid system_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(LocalService group intersection) failed;win32=" +
                        std::to_string(GetLastError()));
                std::wstring matrix_result = L"system-caller-localservice-enabled-group-intersection";
                size_t tested_groups = 0;
                for (DWORD i = 0; i < source_groups->GroupCount; ++i) {
                    const auto& group = source_groups->Groups[i];
                    if ((group.Attributes & SE_GROUP_ENABLED) == 0 ||
                        (group.Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0)
                        continue;
                    const std::wstring candidate = SidText(group.Sid);
                    if (candidate.rfind(L"S-1-16-", 0) == 0 ||
                        _wcsicmp(candidate.c_str(), L"S-1-5-18") == 0)
                        continue;
                    std::vector<SID_AND_ATTRIBUTES> restricting_sids(2);
                    restricting_sids[0].Sid = system_sid.value;
                    restricting_sids[0].Attributes = 0;
                    restricting_sids[1].Sid = group.Sid;
                    restricting_sids[1].Attributes = 0;
                    HANDLE caller_primary_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL caller_created = CreateRestrictedToken(
                        own_token.value, 0, 0, nullptr, 0, nullptr,
                        static_cast<DWORD>(restricting_sids.size()),
                        restricting_sids.data(), &caller_primary_raw);
                    const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                    matrix_result += L";group=" + candidate +
                        L";attributes=0x" + [&]() {
                            std::wstringstream value;
                            value << std::hex << group.Attributes;
                            return value.str();
                        }() +
                        L";created=" + std::wstring(caller_created ? L"1" : L"0") +
                        L";create-win32=" + std::to_wstring(caller_error);
                    if (!caller_created) continue;
                    ++tested_groups;
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual.size() != 2 || !Contains(actual, L"S-1-5-18") ||
                        !Contains(actual, candidate))
                        throw std::runtime_error("SYSTEM LocalService-group caller restricting set did not match requested pair");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(SYSTEM LocalService-group caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value)) {
                        matrix_result += L";impersonate-failed;win32=" + std::to_wstring(GetLastError());
                        continue;
                    }
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after SYSTEM LocalService-group matrix failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                if (tested_groups == 0)
                    throw std::runtime_error("SYSTEM LocalService-group matrix did not test any enabled caller groups");
                source_probe_result += L";" + matrix_result;
            }

            // Determine whether the successful SYSTEM+Everyone caller depends
            // on Everyone remaining enabled in its ordinary groups, or only on
            // Everyone being present in its restricting-SID list. These caller
            // tokens are disposable; the SCM LocalService source is untouched.
            {
                LocalSid system_sid;
                LocalSid everyone_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value) ||
                    !ConvertStringSidToSidW(L"S-1-1-0", &everyone_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(Everyone deny-only matrix) failed;win32=" +
                        std::to_string(GetLastError()));
                std::wstring matrix_result = L"system-caller-everyone-deny-only";
                for (const bool keep_everyone_restricted : { false, true }) {
                    SID_AND_ATTRIBUTES disabled_everyone{};
                    disabled_everyone.Sid = everyone_sid.value;
                    std::vector<SID_AND_ATTRIBUTES> restricting_sids;
                    SID_AND_ATTRIBUTES system_entry{};
                    system_entry.Sid = system_sid.value;
                    system_entry.Attributes = 0;
                    restricting_sids.push_back(system_entry);
                    if (keep_everyone_restricted) {
                        SID_AND_ATTRIBUTES everyone_entry{};
                        everyone_entry.Sid = everyone_sid.value;
                        everyone_entry.Attributes = 0;
                        restricting_sids.push_back(everyone_entry);
                    }
                    HANDLE caller_primary_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL caller_created = CreateRestrictedToken(
                        own_token.value, 0, 1, &disabled_everyone,
                        0, nullptr, static_cast<DWORD>(restricting_sids.size()),
                        restricting_sids.data(), &caller_primary_raw);
                    const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                    const wchar_t* label = keep_everyone_restricted
                        ? L"deny-only-everyone-plus-system"
                        : L"deny-only-everyone-system-only";
                    matrix_result += L";" + std::wstring(label) +
                        L"=created:" + (caller_created ? L"1" : L"0") +
                        L";create-win32=" + std::to_wstring(caller_error);
                    if (!caller_created) continue;
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual_restricted =
                        TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual_restricted.size() != restricting_sids.size() ||
                        !Contains(actual_restricted, L"S-1-5-18") ||
                        (keep_everyone_restricted &&
                            !Contains(actual_restricted, L"S-1-1-0")))
                        throw std::runtime_error("Everyone deny-only caller restricting set did not match requested set");
                    const auto group_buffer = TokenBuffer(caller_primary.value, TokenGroups);
                    const auto* actual_groups =
                        reinterpret_cast<const TOKEN_GROUPS*>(group_buffer.data());
                    bool everyone_deny_only = false;
                    for (DWORD i = 0; i < actual_groups->GroupCount; ++i) {
                        if (_wcsicmp(SidText(actual_groups->Groups[i].Sid).c_str(),
                                L"S-1-1-0") == 0) {
                            everyone_deny_only =
                                (actual_groups->Groups[i].Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0 &&
                                (actual_groups->Groups[i].Attributes & SE_GROUP_ENABLED) == 0;
                            break;
                        }
                    }
                    if (!everyone_deny_only)
                        throw std::runtime_error("Everyone was not converted to deny-only in diagnostic caller");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(Everyone deny-only caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                        throw std::runtime_error("ImpersonateLoggedOnUser(Everyone deny-only caller) failed;win32=" +
                            std::to_string(GetLastError()));
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after Everyone deny-only matrix failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";everyone-deny-only-verified=1;appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                source_probe_result += L";" + matrix_result;
            }

            // Repeat the deny-only intersection test with BUILTIN\\Administrators.
            // This checks whether the result is specific to Everyone or whether
            // another caller group succeeds solely by being in the restricting list.
            // The real SCM LocalService token remains untouched.
            {
                LocalSid system_sid;
                LocalSid administrators_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value) ||
                    !ConvertStringSidToSidW(L"S-1-5-32-544", &administrators_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(Administrators deny-only matrix) failed;win32=" +
                        std::to_string(GetLastError()));
                std::wstring matrix_result = L"system-caller-administrators-deny-only";
                for (const bool keep_administrators_restricted : { false, true }) {
                    SID_AND_ATTRIBUTES disabled_administrators{};
                    disabled_administrators.Sid = administrators_sid.value;
                    std::vector<SID_AND_ATTRIBUTES> restricting_sids;
                    SID_AND_ATTRIBUTES system_entry{};
                    system_entry.Sid = system_sid.value;
                    system_entry.Attributes = 0;
                    restricting_sids.push_back(system_entry);
                    if (keep_administrators_restricted) {
                        SID_AND_ATTRIBUTES administrators_entry{};
                        administrators_entry.Sid = administrators_sid.value;
                        administrators_entry.Attributes = 0;
                        restricting_sids.push_back(administrators_entry);
                    }
                    HANDLE caller_primary_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL caller_created = CreateRestrictedToken(
                        own_token.value, 0, 1, &disabled_administrators,
                        0, nullptr, static_cast<DWORD>(restricting_sids.size()),
                        restricting_sids.data(), &caller_primary_raw);
                    const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                    const wchar_t* label = keep_administrators_restricted
                        ? L"deny-only-administrators-plus-system"
                        : L"deny-only-administrators-system-only";
                    matrix_result += L";" + std::wstring(label) +
                        L"=created:" + (caller_created ? L"1" : L"0") +
                        L";create-win32=" + std::to_wstring(caller_error);
                    if (!caller_created) continue;
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual_restricted =
                        TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual_restricted.size() != restricting_sids.size() ||
                        !Contains(actual_restricted, L"S-1-5-18") ||
                        (keep_administrators_restricted &&
                            !Contains(actual_restricted, L"S-1-5-32-544")))
                        throw std::runtime_error("Administrators deny-only caller restricting set did not match requested set");
                    const auto group_buffer = TokenBuffer(caller_primary.value, TokenGroups);
                    if (group_buffer.size() < offsetof(TOKEN_GROUPS, Groups))
                        throw std::runtime_error("Administrators deny-only caller group list is truncated");
                    const auto* actual_groups =
                        reinterpret_cast<const TOKEN_GROUPS*>(group_buffer.data());
                    if (actual_groups->GroupCount >
                        (group_buffer.size() - offsetof(TOKEN_GROUPS, Groups)) /
                            sizeof(SID_AND_ATTRIBUTES))
                        throw std::runtime_error("Administrators deny-only caller group list is invalid");
                    bool administrators_deny_only = false;
                    for (DWORD i = 0; i < actual_groups->GroupCount; ++i) {
                        if (_wcsicmp(SidText(actual_groups->Groups[i].Sid).c_str(),
                                L"S-1-5-32-544") == 0) {
                            administrators_deny_only =
                                (actual_groups->Groups[i].Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0 &&
                                (actual_groups->Groups[i].Attributes & SE_GROUP_ENABLED) == 0;
                            break;
                        }
                    }
                    if (!administrators_deny_only)
                        throw std::runtime_error("Administrators was not converted to deny-only in diagnostic caller");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(Administrators deny-only caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                        throw std::runtime_error("ImpersonateLoggedOnUser(Administrators deny-only caller) failed;win32=" +
                            std::to_string(GetLastError()));
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after Administrators deny-only matrix failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";administrators-deny-only-verified=1;restricting-sids=[" +
                        FormatSidAttributes(caller_primary.value, TokenRestrictedSids) +
                        L"];appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                source_probe_result += L";" + matrix_result;
            }

            // Starting from the known-successful SYSTEM+Everyone caller,
            // add each other restricting SID from the real SCM LocalService
            // token one at a time. This isolates which additional SID, if any,
            // changes the result; the source LocalService token is never altered.
            {
                LocalSid system_sid;
                LocalSid everyone_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value) ||
                    !ConvertStringSidToSidW(L"S-1-1-0", &everyone_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(LocalService pairwise restricting-SID matrix) failed;win32=" +
                        std::to_string(GetLastError()));
                const auto source_restricting_sids =
                    TokenSidList(source_token.value, TokenRestrictedSids);
                if (source_restricting_sids.size() != 4 ||
                    !Contains(source_restricting_sids, L"S-1-1-0"))
                    throw std::runtime_error("SCM source restricting-SID list is not the expected four-SID set");
                std::wstring matrix_result = L"system-caller-everyone-plus-one-localservice-restricting-sid";
                size_t tested = 0;
                for (const auto& candidate : source_restricting_sids) {
                    if (_wcsicmp(candidate.c_str(), L"S-1-1-0") == 0) continue;
                    LocalSid candidate_sid;
                    if (!ConvertStringSidToSidW(candidate.c_str(), &candidate_sid.value))
                        throw std::runtime_error("ConvertStringSidToSidW(pairwise candidate) failed;win32=" +
                            std::to_string(GetLastError()));
                    std::vector<SID_AND_ATTRIBUTES> restricting_sids(3);
                    restricting_sids[0].Sid = system_sid.value;
                    restricting_sids[0].Attributes = 0;
                    restricting_sids[1].Sid = everyone_sid.value;
                    restricting_sids[1].Attributes = 0;
                    restricting_sids[2].Sid = candidate_sid.value;
                    restricting_sids[2].Attributes = 0;
                    HANDLE caller_primary_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL caller_created = CreateRestrictedToken(
                        own_token.value, 0, 0, nullptr, 0, nullptr,
                        static_cast<DWORD>(restricting_sids.size()),
                        restricting_sids.data(), &caller_primary_raw);
                    const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                    matrix_result += L";candidate=" + candidate +
                        L";created=" + std::wstring(caller_created ? L"1" : L"0") +
                        L";create-win32=" + std::to_wstring(caller_error);
                    if (!caller_created) continue;
                    ++tested;
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual.size() != 3 ||
                        !Contains(actual, L"S-1-5-18") ||
                        !Contains(actual, L"S-1-1-0") ||
                        !Contains(actual, candidate))
                        throw std::runtime_error("pairwise SYSTEM+Everyone restricting-SID set did not match requested set");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(pairwise LocalService restricting-SID caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                        throw std::runtime_error("ImpersonateLoggedOnUser(pairwise LocalService restricting-SID caller) failed;win32=" +
                            std::to_string(GetLastError()));
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after pairwise LocalService restricting-SID matrix failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                if (tested != 3)
                    throw std::runtime_error("pairwise LocalService restricting-SID matrix did not test all three additional SIDs");
                source_probe_result += L";" + matrix_result;
            }

            // Without Everyone, test each pair of the three remaining SCM
            // LocalService restricting SIDs alongside SYSTEM. #501 showed the
            // complete three-SID set succeeds without Everyone; this checks
            // whether any pair is sufficient. The real SCM source token is unchanged.
            {
                LocalSid system_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(SYSTEM-only pair matrix) failed;win32=" +
                        std::to_string(GetLastError()));
                const auto source_restricting_sids =
                    TokenSidList(source_token.value, TokenRestrictedSids);
                if (source_restricting_sids.size() != 4 ||
                    !Contains(source_restricting_sids, L"S-1-1-0"))
                    throw std::runtime_error("SCM source restricting-SID list is not the expected four-SID set");
                std::vector<std::wstring> candidates;
                for (const auto& sid : source_restricting_sids)
                    if (_wcsicmp(sid.c_str(), L"S-1-1-0") != 0)
                        candidates.push_back(sid);
                if (candidates.size() != 3)
                    throw std::runtime_error("Expected exactly three non-Everyone LocalService restricting SIDs");
                std::wstring matrix_result = L"system-caller-two-localservice-restricting-sids-without-everyone";
                size_t tested = 0;
                for (size_t first = 0; first < candidates.size(); ++first) {
                    for (size_t second = first + 1; second < candidates.size(); ++second) {
                        LocalSid first_sid;
                        LocalSid second_sid;
                        if (!ConvertStringSidToSidW(candidates[first].c_str(), &first_sid.value) ||
                            !ConvertStringSidToSidW(candidates[second].c_str(), &second_sid.value))
                            throw std::runtime_error("ConvertStringSidToSidW(no-Everyone pair candidate) failed;win32=" +
                                std::to_string(GetLastError()));
                        std::vector<SID_AND_ATTRIBUTES> restricting_sids(3);
                        restricting_sids[0].Sid = system_sid.value;
                        restricting_sids[0].Attributes = 0;
                        restricting_sids[1].Sid = first_sid.value;
                        restricting_sids[1].Attributes = 0;
                        restricting_sids[2].Sid = second_sid.value;
                        restricting_sids[2].Attributes = 0;
                        HANDLE caller_primary_raw = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL caller_created = CreateRestrictedToken(
                            own_token.value, 0, 0, nullptr, 0, nullptr,
                            static_cast<DWORD>(restricting_sids.size()),
                            restricting_sids.data(), &caller_primary_raw);
                        const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                        matrix_result += L";first=" + candidates[first] +
                            L";second=" + candidates[second] +
                            L";created=" + std::wstring(caller_created ? L"1" : L"0") +
                            L";create-win32=" + std::to_wstring(caller_error);
                        if (!caller_created) continue;
                        ++tested;
                        Handle caller_primary;
                        caller_primary.value = caller_primary_raw;
                        const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                        if (actual.size() != 3 ||
                            !Contains(actual, L"S-1-5-18") ||
                            !Contains(actual, candidates[first]) ||
                            !Contains(actual, candidates[second]))
                            throw std::runtime_error("no-Everyone pair restricting-SID set did not match requested set");
                        Handle caller_impersonation;
                        Check(DuplicateTokenEx(caller_primary.value,
                            TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                            TokenImpersonation, &caller_impersonation.value),
                            "DuplicateTokenEx(no-Everyone pair caller)");
                        HANDLE result_token = nullptr;
                        if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                            throw std::runtime_error("ImpersonateLoggedOnUser(no-Everyone pair caller) failed;win32=" +
                                std::to_string(GetLastError()));
                        SetLastError(ERROR_SUCCESS);
                        const BOOL appcontainer_created = create_appcontainer_token(
                            source_token.value, &security, &result_token);
                        const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                        const BOOL reverted = RevertToSelf();
                        const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                        if (result_token) CloseHandle(result_token);
                        if (!reverted)
                            throw std::runtime_error("RevertToSelf after no-Everyone pair matrix failed;win32=" +
                                std::to_string(revert_error));
                        matrix_result += L";appcontainer-" +
                            std::wstring(appcontainer_created ? L"created" : L"failed") +
                            L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                    }
                }
                if (tested != 3)
                    throw std::runtime_error("no-Everyone pair matrix did not test all three SID pairs");
                source_probe_result += L";" + matrix_result;
            }

            // Starting from the known-successful SYSTEM+Everyone caller,
            // test every pair of the three remaining SCM LocalService restricting
            // SIDs. #498 showed each one succeeds individually; this checks
            // whether any two-SID combination changes the result. The real
            // SCM LocalService source token remains unchanged.
            {
                LocalSid system_sid;
                LocalSid everyone_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value) ||
                    !ConvertStringSidToSidW(L"S-1-1-0", &everyone_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(LocalService pair matrix) failed;win32=" +
                        std::to_string(GetLastError()));
                const auto source_restricting_sids =
                    TokenSidList(source_token.value, TokenRestrictedSids);
                if (source_restricting_sids.size() != 4 ||
                    !Contains(source_restricting_sids, L"S-1-1-0"))
                    throw std::runtime_error("SCM source restricting-SID list is not the expected four-SID set");
                std::vector<std::wstring> candidates;
                for (const auto& sid : source_restricting_sids)
                    if (_wcsicmp(sid.c_str(), L"S-1-1-0") != 0)
                        candidates.push_back(sid);
                if (candidates.size() != 3)
                    throw std::runtime_error("Expected exactly three non-Everyone LocalService restricting SIDs");
                std::wstring matrix_result = L"system-caller-everyone-plus-two-localservice-restricting-sids";
                size_t tested = 0;
                for (size_t first = 0; first < candidates.size(); ++first) {
                    for (size_t second = first + 1; second < candidates.size(); ++second) {
                        LocalSid first_sid;
                        LocalSid second_sid;
                        if (!ConvertStringSidToSidW(candidates[first].c_str(), &first_sid.value) ||
                            !ConvertStringSidToSidW(candidates[second].c_str(), &second_sid.value))
                            throw std::runtime_error("ConvertStringSidToSidW(pair matrix candidate) failed;win32=" +
                                std::to_string(GetLastError()));
                        std::vector<SID_AND_ATTRIBUTES> restricting_sids(4);
                        restricting_sids[0].Sid = system_sid.value;
                        restricting_sids[0].Attributes = 0;
                        restricting_sids[1].Sid = everyone_sid.value;
                        restricting_sids[1].Attributes = 0;
                        restricting_sids[2].Sid = first_sid.value;
                        restricting_sids[2].Attributes = 0;
                        restricting_sids[3].Sid = second_sid.value;
                        restricting_sids[3].Attributes = 0;
                        HANDLE caller_primary_raw = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL caller_created = CreateRestrictedToken(
                            own_token.value, 0, 0, nullptr, 0, nullptr,
                            static_cast<DWORD>(restricting_sids.size()),
                            restricting_sids.data(), &caller_primary_raw);
                        const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                        matrix_result += L";first=" + candidates[first] +
                            L";second=" + candidates[second] +
                            L";created=" + std::wstring(caller_created ? L"1" : L"0") +
                            L";create-win32=" + std::to_wstring(caller_error);
                        if (!caller_created) continue;
                        ++tested;
                        Handle caller_primary;
                        caller_primary.value = caller_primary_raw;
                        const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                        if (actual.size() != 4 ||
                            !Contains(actual, L"S-1-5-18") ||
                            !Contains(actual, L"S-1-1-0") ||
                            !Contains(actual, candidates[first]) ||
                            !Contains(actual, candidates[second]))
                            throw std::runtime_error("pairwise SYSTEM+Everyone restricting-SID set did not match requested set");
                        Handle caller_impersonation;
                        Check(DuplicateTokenEx(caller_primary.value,
                            TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                            TokenImpersonation, &caller_impersonation.value),
                            "DuplicateTokenEx(two-SID LocalService restricting-SID caller)");
                        HANDLE result_token = nullptr;
                        if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                            throw std::runtime_error("ImpersonateLoggedOnUser(two-SID LocalService restricting-SID caller) failed;win32=" +
                                std::to_string(GetLastError()));
                        SetLastError(ERROR_SUCCESS);
                        const BOOL appcontainer_created = create_appcontainer_token(
                            source_token.value, &security, &result_token);
                        const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                        const BOOL reverted = RevertToSelf();
                        const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                        if (result_token) CloseHandle(result_token);
                        if (!reverted)
                            throw std::runtime_error("RevertToSelf after two-SID LocalService restricting-SID matrix failed;win32=" +
                                std::to_string(revert_error));
                        matrix_result += L";appcontainer-" +
                            std::wstring(appcontainer_created ? L"created" : L"failed") +
                            L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                    }
                }
                if (tested != 3)
                    throw std::runtime_error("two-SID LocalService restricting-SID matrix did not test all three pairs");
                source_probe_result += L";" + matrix_result;
            }

            // Test the complete three non-Everyone SCM LocalService restricting SIDs
            // without adding a synthetic SYSTEM SID to the disposable caller.
            // #501 showed SYSTEM plus this triple succeeds, while #506 showed
            // every pair with SYSTEM but without Everyone fails. This isolates
            // whether the complete triple is sufficient without SYSTEM itself.
            // The actual SCM source token remains unchanged.
            {
                const auto source_restricting_sids =
                    TokenSidList(source_token.value, TokenRestrictedSids);
                if (source_restricting_sids.size() != 4 ||
                    !Contains(source_restricting_sids, L"S-1-1-0"))
                    throw std::runtime_error("SCM source restricting-SID list is not the expected four-SID set");
                std::vector<std::wstring> candidates;
                for (const auto& sid : source_restricting_sids)
                    if (_wcsicmp(sid.c_str(), L"S-1-1-0") != 0)
                        candidates.push_back(sid);
                if (candidates.size() != 3)
                    throw std::runtime_error("Expected exactly three non-Everyone LocalService restricting SIDs");
                std::vector<LocalSid> candidate_sids(3);
                for (size_t i = 0; i < candidates.size(); ++i)
                    if (!ConvertStringSidToSidW(candidates[i].c_str(), &candidate_sids[i].value))
                        throw std::runtime_error("ConvertStringSidToSidW(three-SID no-SYSTEM candidate) failed;win32=" +
                            std::to_string(GetLastError()));
                std::vector<SID_AND_ATTRIBUTES> restricting_sids(3);
                for (size_t i = 0; i < candidate_sids.size(); ++i) {
                    restricting_sids[i].Sid = candidate_sids[i].value;
                    restricting_sids[i].Attributes = 0;
                }
                HANDLE caller_primary_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL caller_created = CreateRestrictedToken(
                    own_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(restricting_sids.size()),
                    restricting_sids.data(), &caller_primary_raw);
                const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                if (!caller_created)
                    throw std::runtime_error("CreateRestrictedToken(three-SID no-SYSTEM caller) failed;win32=" +
                        std::to_string(caller_error));
                Handle caller_primary;
                caller_primary.value = caller_primary_raw;
                const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                if (actual.size() != 3 ||
                    !Contains(actual, candidates[0]) ||
                    !Contains(actual, candidates[1]) ||
                    !Contains(actual, candidates[2]) ||
                    Contains(actual, L"S-1-5-18"))
                    throw std::runtime_error("three-SID no-SYSTEM restricting-SID list did not match requested set");
                Handle caller_impersonation;
                Check(DuplicateTokenEx(caller_primary.value,
                    TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                    TokenImpersonation, &caller_impersonation.value),
                    "DuplicateTokenEx(three-SID no-SYSTEM caller)");
                HANDLE result_token = nullptr;
                if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                    throw std::runtime_error("ImpersonateLoggedOnUser(three-SID no-SYSTEM caller) failed;win32=" +
                        std::to_string(GetLastError()));
                SetLastError(ERROR_SUCCESS);
                const BOOL appcontainer_created = create_appcontainer_token(
                    source_token.value, &security, &result_token);
                const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                const BOOL reverted = RevertToSelf();
                const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                if (result_token) CloseHandle(result_token);
                if (!reverted)
                    throw std::runtime_error("RevertToSelf after three-SID no-SYSTEM test failed;win32=" +
                        std::to_string(revert_error));
                source_probe_result += L";system-caller-three-localservice-restricting-sids-without-system;created=1;create-win32=0;appcontainer-" +
                    std::wstring(appcontainer_created ? L"created" : L"failed") +
                    L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
            }

            // Test the complete SYSTEM+Everyone+all-three-additional-SIDs
            // composition. #498 and #499 showed every singleton and pair
            // succeeds; this checks whether the complete five-SID caller
            // composition changes the result. The SCM source token is unchanged.
            {
                LocalSid system_sid;
                LocalSid everyone_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value) ||
                    !ConvertStringSidToSidW(L"S-1-1-0", &everyone_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(full LocalService restricting-SID matrix) failed;win32=" +
                        std::to_string(GetLastError()));
                const auto source_restricting_sids =
                    TokenSidList(source_token.value, TokenRestrictedSids);
                if (source_restricting_sids.size() != 4 ||
                    !Contains(source_restricting_sids, L"S-1-1-0"))
                    throw std::runtime_error("SCM source restricting-SID list is not the expected four-SID set");
                std::vector<LocalSid> candidate_sids(3);
                std::vector<std::wstring> candidates;
                for (const auto& sid : source_restricting_sids) {
                    if (_wcsicmp(sid.c_str(), L"S-1-1-0") == 0) continue;
                    candidates.push_back(sid);
                }
                if (candidates.size() != 3)
                    throw std::runtime_error("Expected exactly three non-Everyone LocalService restricting SIDs");
                for (size_t i = 0; i < candidates.size(); ++i)
                    if (!ConvertStringSidToSidW(candidates[i].c_str(), &candidate_sids[i].value))
                        throw std::runtime_error("ConvertStringSidToSidW(full matrix candidate) failed;win32=" +
                            std::to_string(GetLastError()));
                std::vector<SID_AND_ATTRIBUTES> restricting_sids(5);
                restricting_sids[0].Sid = system_sid.value;
                restricting_sids[0].Attributes = 0;
                restricting_sids[1].Sid = everyone_sid.value;
                restricting_sids[1].Attributes = 0;
                for (size_t i = 0; i < candidate_sids.size(); ++i) {
                    restricting_sids[i + 2].Sid = candidate_sids[i].value;
                    restricting_sids[i + 2].Attributes = 0;
                }
                HANDLE caller_primary_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL caller_created = CreateRestrictedToken(
                    own_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(restricting_sids.size()),
                    restricting_sids.data(), &caller_primary_raw);
                const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                std::wstring matrix_result =
                    L"system-caller-everyone-plus-all-three-localservice-restricting-sids";
                matrix_result += L";created=" + std::wstring(caller_created ? L"1" : L"0") +
                    L";create-win32=" + std::to_wstring(caller_error);
                if (caller_created) {
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual.size() != 5 ||
                        !Contains(actual, L"S-1-5-18") ||
                        !Contains(actual, L"S-1-1-0") ||
                        !Contains(actual, candidates[0]) ||
                        !Contains(actual, candidates[1]) ||
                        !Contains(actual, candidates[2]))
                        throw std::runtime_error("full SYSTEM+Everyone restricting-SID set did not match requested five-SID set");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(full LocalService restricting-SID caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                        throw std::runtime_error("ImpersonateLoggedOnUser(full LocalService restricting-SID caller) failed;win32=" +
                            std::to_string(GetLastError()));
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after full LocalService restricting-SID matrix failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                source_probe_result += L";" + matrix_result;
            }

            // Diagnostic-only: clone the actual SCM LocalService source token
            // with SYSTEM added to its restricting-SID list. #507 showed the
            // three non-Everyone SIDs alone are insufficient without SYSTEM in
            // the disposable SYSTEM caller. This checks whether adding SYSTEM
            // to a LocalService-based clone changes the direct API result.
            // The real SCM token and its security settings remain untouched.
            {
                LocalSid system_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(SYSTEM restricting SID) failed;win32=" +
                        std::to_string(GetLastError()));
                std::vector<SID_AND_ATTRIBUTES> diagnostic_restricting_sids =
                    normalized_restricting_sids;
                SID_AND_ATTRIBUTES system_restricting_sid{};
                system_restricting_sid.Sid = system_sid.value;
                system_restricting_sid.Attributes = 0;
                diagnostic_restricting_sids.push_back(system_restricting_sid);
                HANDLE diagnostic_token_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL diagnostic_token_created = CreateRestrictedToken(
                    source_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(diagnostic_restricting_sids.size()),
                    diagnostic_restricting_sids.data(), &diagnostic_token_raw);
                const DWORD diagnostic_token_error = diagnostic_token_created
                    ? ERROR_SUCCESS : GetLastError();
                std::wstring diagnostic_result =
                    L"localservice-clone-plus-system-restricting-sid;created=" +
                    std::wstring(diagnostic_token_created ? L"1" : L"0") +
                    L";create-win32=" + std::to_wstring(diagnostic_token_error);
                if (diagnostic_token_created) {
                    Handle diagnostic_token;
                    diagnostic_token.value = diagnostic_token_raw;
                    const auto actual = TokenSidList(diagnostic_token.value, TokenRestrictedSids);
                    const bool system_present = Contains(actual, L"S-1-5-18");
                    const bool expected_existing_sids_preserved =
                        actual.size() >= normalized_restricting_sids.size() &&
                        Contains(actual, L"S-1-1-0");
                    diagnostic_result += L";actual-restricting-sids=[" +
                        FormatSidAttributes(diagnostic_token.value, TokenRestrictedSids) +
                        L"];system-present=" + (system_present ? L"yes" : L"no") +
                        L";requested-count=" + std::to_wstring(diagnostic_restricting_sids.size()) +
                        L";actual-count=" + std::to_wstring(actual.size()) +
                        L";existing-sids-preserved=" + (expected_existing_sids_preserved ? L"1" : L"0");
                    if (!expected_existing_sids_preserved)
                        throw std::runtime_error("LocalService clone plus SYSTEM test unexpectedly lost an existing restricting SID");
                    if (!system_present) {
                        // Windows may normalize a requested restriction that is
                        // the token's own user SID out of TokenRestrictedSids.
                        // Preserve this as an explicit diagnostic result rather
                        // than aborting the authoritative Restore proof.
                        diagnostic_result += L";appcontainer=not-attempted;reason=SYSTEM-user-SID-not-retained-by-CreateRestrictedToken";
                    } else {
                        if (!ImpersonateLoggedOnUser(diagnostic_token.value))
                            throw std::runtime_error("ImpersonateLoggedOnUser(LocalService clone plus SYSTEM) failed;win32=" +
                                std::to_string(GetLastError()));
                        HANDLE result_token = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL appcontainer_created = create_appcontainer_token(
                            diagnostic_token.value, &security, &result_token);
                        const DWORD appcontainer_error = appcontainer_created
                            ? ERROR_SUCCESS : GetLastError();
                        if (result_token) CloseHandle(result_token);
                        const BOOL reverted = RevertToSelf();
                        const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                        diagnostic_result += L";appcontainer-" +
                            std::wstring(appcontainer_created ? L"created" : L"failed") +
                            L";win32=" + std::to_wstring(appcontainer_error) +
                            L";revert=" + std::to_wstring(reverted ? 1 : 0) +
                            L";revert-win32=" + std::to_wstring(revert_error);
                        if (!reverted)
                            throw std::runtime_error("RevertToSelf after LocalService clone plus SYSTEM test failed;win32=" +
                                std::to_string(revert_error));
                    }
                }
                AppendReport(L"APPCONTAINER-DIAGNOSTIC: " + diagnostic_result);
                std::wcout << L"APPCONTAINER-EXPERIMENT-RESULT: " << diagnostic_result << L"\\n";
            }

            // Diagnostic-only: test whether the LocalService restricted-SID
            std::wcout << L"APPCONTAINER-EXPERIMENT-ENTRY: added-LocalService-restricting-SID\n";
            // list prevents access to AppContainer provisioning locations even
            // where their DACL explicitly grants the LocalService user SID.
            // The disposable clone retains every existing restricting SID and
            // adds the LocalService user SID; it is never used for production.
            {
                PSID local_service_user_sid = nullptr;
                if (!ConvertStringSidToSidW(L"S-1-5-19", &local_service_user_sid))
                    throw std::runtime_error("ConvertStringSidToSidW(LocalService SID) failed;win32=" +
                        std::to_string(GetLastError()));
                // Control experiment: append a known non-user group SID
                // to the same restricting-SID input. This distinguishes a
                // general CreateRestrictedToken list-construction issue from
                // Windows treating the token's own user SID specially.
                PSID builtin_users_sid = nullptr;
                if (!ConvertStringSidToSidW(L"S-1-5-32-545", &builtin_users_sid))
                    throw std::runtime_error("ConvertStringSidToSidW(Builtin Users SID) failed;win32=" +
                        std::to_string(GetLastError()));
                std::vector<SID_AND_ATTRIBUTES> builtin_users_control_sids =
                    normalized_restricting_sids;
                SID_AND_ATTRIBUTES builtin_users_control_sid{};
                builtin_users_control_sid.Sid = builtin_users_sid;
                builtin_users_control_sid.Attributes = 0;
                builtin_users_control_sids.push_back(builtin_users_control_sid);
                HANDLE builtin_users_control_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL builtin_users_control_created = CreateRestrictedToken(
                    source_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(builtin_users_control_sids.size()),
                    builtin_users_control_sids.data(), &builtin_users_control_raw);
                const DWORD builtin_users_control_error = builtin_users_control_created
                    ? ERROR_SUCCESS : GetLastError();
                std::wstring builtin_users_control_result =
                    L"builtin-users-added-restricting-control=" +
                    std::wstring(builtin_users_control_created ? L"created" : L"failed") +
                    L";requested-count=" +
                    std::to_wstring(builtin_users_control_sids.size()) +
                    L";win32=" + std::to_wstring(builtin_users_control_error);
                if (builtin_users_control_created) {
                    Handle builtin_users_control;
                    builtin_users_control.value = builtin_users_control_raw;
                    const auto actual_control_sids =
                        TokenSidList(builtin_users_control.value, TokenRestrictedSids);
                    builtin_users_control_result += L";actual-count=" +
                        std::to_wstring(actual_control_sids.size()) +
                        L";builtin-users-present=" +
                        (Contains(actual_control_sids, L"S-1-5-32-545") ? L"yes" : L"no") +
                        L";actual-restricting-sids=[" +
                        FormatSidAttributes(builtin_users_control.value, TokenRestrictedSids) + L"]";
                }
                AppendReport(L"APPCONTAINER-DIAGNOSTIC: " + builtin_users_control_result);
                std::wcout << L"APPCONTAINER-EXPERIMENT-RESULT: " << builtin_users_control_result << L"\\n";
                LocalFree(builtin_users_sid);

                std::vector<SID_AND_ATTRIBUTES> diagnostic_restricting_sids =
                    normalized_restricting_sids;
                SID_AND_ATTRIBUTES local_service_restricting_sid{};
                local_service_restricting_sid.Sid = local_service_user_sid;
                // CreateRestrictedToken requires Attributes=0 for every
                // SidsToRestrict input entry. Windows reports the effective
                // enabled attributes when the resulting TokenRestrictedSids
                // list is queried; do not pass those output attributes back
                // as input flags (that produces ERROR_INVALID_PARAMETER).
                local_service_restricting_sid.Attributes = 0;
                diagnostic_restricting_sids.push_back(local_service_restricting_sid);

                HANDLE diagnostic_token_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL diagnostic_token_created = CreateRestrictedToken(
                    source_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(diagnostic_restricting_sids.size()),
                    diagnostic_restricting_sids.data(), &diagnostic_token_raw);
                const DWORD diagnostic_token_error = diagnostic_token_created
                    ? ERROR_SUCCESS : GetLastError();
                std::wstring diagnostic_result =
                    L"localservice-added-user-sid-restricting-clone=" +
                    std::wstring(diagnostic_token_created ? L"created" : L"failed") +
                    L";restricting-sid-count=" +
                    std::to_wstring(diagnostic_restricting_sids.size()) +
                    L";win32=" + std::to_wstring(diagnostic_token_error);

                if (diagnostic_token_created) {
                    Handle diagnostic_token;
                    diagnostic_token.value = diagnostic_token_raw;
                    const auto actual_diagnostic_restricting_sids =
                        TokenSidList(diagnostic_token.value, TokenRestrictedSids);
                    const bool localservice_restricting_sid_present =
                        Contains(actual_diagnostic_restricting_sids, L"S-1-5-19");
                    diagnostic_result += L";" +
                        token_shape_probe(L"localservice-added-user-sid-restricting-clone-shape",
                            diagnostic_token.value) +
                        L";actual-restricting-sids=[" +
                        FormatSidAttributes(diagnostic_token.value, TokenRestrictedSids) +
                        L"];localservice-user-in-restricting-sids=" +
                        (localservice_restricting_sid_present ? L"yes" : L"no") +
                        L";added-sid-input-attributes=0x0;expected-output-enabled-flag=0x" +
                        std::to_wstring(SE_GROUP_ENABLED);

                    if (!localservice_restricting_sid_present ||
                        actual_diagnostic_restricting_sids.size() != diagnostic_restricting_sids.size()) {
                        diagnostic_result += L";diagnostic-skipped=added-LocalService-SID-not-present-in-resulting-restricted-token";
                    } else if (ImpersonateLoggedOnUser(diagnostic_token.value)) {
                        HKEY current_user = nullptr;
                        const LSTATUS current_user_status =
                            RegOpenCurrentUser(KEY_READ, &current_user);
                        LSTATUS mapping_write_status = ERROR_INVALID_HANDLE;
                        if (current_user_status == ERROR_SUCCESS) {
                            const std::wstring mapping_path =
                                L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppContainer\\Mappings";
                            HKEY mapping = nullptr;
                            mapping_write_status = RegOpenKeyExW(current_user,
                                mapping_path.c_str(), 0,
                                KEY_SET_VALUE | KEY_CREATE_SUB_KEY, &mapping);
                            if (mapping) RegCloseKey(mapping);
                            RegCloseKey(current_user);
                        }

                        PWSTR profile_path = nullptr;
                        const HRESULT profile_hr =
                            GetAppContainerFolderPath(g_package_sid.c_str(), &profile_path);
                        DWORD profile_add_file_error = ERROR_INVALID_FUNCTION;
                        DWORD profile_add_directory_error = ERROR_INVALID_FUNCTION;
                        if (SUCCEEDED(profile_hr) && profile_path) {
                            HANDLE add_file = CreateFileW(profile_path, FILE_ADD_FILE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
                            profile_add_file_error = add_file == INVALID_HANDLE_VALUE
                                ? GetLastError() : ERROR_SUCCESS;
                            if (add_file != INVALID_HANDLE_VALUE) CloseHandle(add_file);
                            HANDLE add_directory = CreateFileW(profile_path, FILE_ADD_SUBDIRECTORY,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
                            profile_add_directory_error = add_directory == INVALID_HANDLE_VALUE
                                ? GetLastError() : ERROR_SUCCESS;
                            if (add_directory != INVALID_HANDLE_VALUE) CloseHandle(add_directory);
                        }
                        if (profile_path) CoTaskMemFree(profile_path);

                        HANDLE diagnostic_appcontainer = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        // Use the diagnostic clone as the source token as well as
                        // the impersonated caller. Testing the original source token
                        // here would not test the added restricting SID at all.
                        const BOOL diagnostic_appcontainer_created =
                            create_appcontainer_token(diagnostic_token.value, &security,
                                &diagnostic_appcontainer);
                        const DWORD diagnostic_appcontainer_error =
                            diagnostic_appcontainer_created ? ERROR_SUCCESS : GetLastError();
                        if (diagnostic_appcontainer) CloseHandle(diagnostic_appcontainer);

                        const BOOL diagnostic_reverted = RevertToSelf();
                        const DWORD diagnostic_revert_error = diagnostic_reverted
                            ? ERROR_SUCCESS : GetLastError();
                        diagnostic_result +=
                            L";current-user-open-win32=" + std::to_wstring(current_user_status) +
                            L";mapping-write-open-win32=" + std::to_wstring(mapping_write_status) +
                            L";profile-folder-hr=0x";
                        std::wstringstream profile_hr_text;
                        profile_hr_text << std::hex << static_cast<unsigned long>(profile_hr);
                        diagnostic_result += profile_hr_text.str() +
                            L";profile-add-file-open-win32=" +
                            std::to_wstring(profile_add_file_error) +
                            L";profile-add-subdirectory-open-win32=" +
                            std::to_wstring(profile_add_directory_error) +
                            L";create-appcontainer=" +
                            std::wstring(diagnostic_appcontainer_created ? L"created" : L"failed") +
                            L";create-win32=" + std::to_wstring(diagnostic_appcontainer_error) +
                            L";revert=" + std::to_wstring(diagnostic_reverted ? 1 : 0) +
                            L";revert-win32=" + std::to_wstring(diagnostic_revert_error);
                        if (!diagnostic_reverted)
                            throw std::runtime_error(
                                "RevertToSelf after added LocalService restricting-SID diagnostic failed;win32=" +
                                std::to_string(diagnostic_revert_error));
                    } else {
                        diagnostic_result += L";impersonation=failed;win32=" +
                            std::to_wstring(GetLastError());
                    }
                }
                AppendReport(L"APPCONTAINER-DIAGNOSTIC: " + diagnostic_result);
                std::wcout << L"APPCONTAINER-EXPERIMENT-RESULT: " << diagnostic_result << L"\n";
                LocalFree(local_service_user_sid);
            }

            // Diagnostic-only: remove each existing restricting SID in turn.
            // The previous attempt to add S-1-5-19 was rejected with
            // ERROR_INVALID_PARAMETER because it duplicates TokenUser. This
            // leave-one-out matrix instead tests each existing restriction
            // without changing the production SCM token or its permissions.
            for (size_t omitted_index = 0;
                omitted_index < normalized_restricting_sids.size(); ++omitted_index) {
                std::vector<SID_AND_ATTRIBUTES> candidate_restricting_sids;
                candidate_restricting_sids.reserve(normalized_restricting_sids.size() - 1);
                for (size_t sid_index = 0;
                    sid_index < normalized_restricting_sids.size(); ++sid_index) {
                    if (sid_index != omitted_index)
                        candidate_restricting_sids.push_back(normalized_restricting_sids[sid_index]);
                }

                HANDLE candidate_token_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL candidate_created = CreateRestrictedToken(
                    source_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(candidate_restricting_sids.size()),
                    candidate_restricting_sids.data(), &candidate_token_raw);
                const DWORD candidate_error = candidate_created
                    ? ERROR_SUCCESS : GetLastError();
                std::wstring candidate_result =
                    L"restricting-sid-leave-one-out=" +
                    SidText(normalized_restricting_sids[omitted_index].Sid) +
                    L";token=" + (candidate_created ? L"created" : L"failed") +
                    L";remaining-count=" +
                    std::to_wstring(candidate_restricting_sids.size()) +
                    L";win32=" + std::to_wstring(candidate_error);

                if (candidate_created) {
                    Handle candidate_token;
                    candidate_token.value = candidate_token_raw;
                    const auto actual_sids =
                        TokenSidList(candidate_token.value, TokenRestrictedSids);
                    candidate_result += L";actual-restricting-sids=[" +
                        FormatSidAttributes(candidate_token.value, TokenRestrictedSids) + L"]";
                    if (actual_sids.size() != candidate_restricting_sids.size()) {
                        candidate_result += L";probe-skipped=unexpected-restricting-sid-count";
                    } else if (ImpersonateLoggedOnUser(candidate_token.value)) {
                        HKEY current_user = nullptr;
                        const LSTATUS current_user_status =
                            RegOpenCurrentUser(KEY_READ, &current_user);
                        LSTATUS mapping_write_status = ERROR_INVALID_HANDLE;
                        if (current_user_status == ERROR_SUCCESS) {
                            const std::wstring mapping_path =
                                L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppContainer\\Mappings";
                            HKEY mapping = nullptr;
                            mapping_write_status = RegOpenKeyExW(current_user,
                                mapping_path.c_str(), 0,
                                KEY_SET_VALUE | KEY_CREATE_SUB_KEY, &mapping);
                            if (mapping) RegCloseKey(mapping);
                            RegCloseKey(current_user);
                        }

                        HANDLE candidate_appcontainer = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL candidate_appcontainer_created =
                            create_appcontainer_token(candidate_token.value, &security,
                                &candidate_appcontainer);
                        const DWORD candidate_appcontainer_error =
                            candidate_appcontainer_created ? ERROR_SUCCESS : GetLastError();
                        if (candidate_appcontainer) CloseHandle(candidate_appcontainer);

                        const BOOL candidate_reverted = RevertToSelf();
                        const DWORD candidate_revert_error = candidate_reverted
                            ? ERROR_SUCCESS : GetLastError();
                        candidate_result +=
                            L";current-user-open-win32=" +
                            std::to_wstring(current_user_status) +
                            L";mapping-write-open-win32=" +
                            std::to_wstring(mapping_write_status) +
                            L";create-appcontainer=" +
                            (candidate_appcontainer_created ? L"created" : L"failed") +
                            L";create-win32=" +
                            std::to_wstring(candidate_appcontainer_error) +
                            L";revert=" + std::to_wstring(candidate_reverted ? 1 : 0) +
                            L";revert-win32=" + std::to_wstring(candidate_revert_error);
                        if (!candidate_reverted)
                            throw std::runtime_error(
                                "RevertToSelf after restricting-SID leave-one-out diagnostic failed;win32=" +
                                std::to_string(candidate_revert_error));
                    } else {
                        candidate_result += L";impersonation=failed;win32=" +
                            std::to_wstring(GetLastError());
                    }
                }
                AppendReport(L"APPCONTAINER-DIAGNOSTIC: " + candidate_result);
                std::wcout << L"APPCONTAINER-EXPERIMENT-RESULT: " << candidate_result << L"\\n";
            }

            // Compare the successful five-SID SYSTEM+Everyone composition with
            // SYSTEM plus the three non-Everyone LocalService restricting SIDs.
            // This isolates whether Everyone is required once SYSTEM is present.
            // The SCM source token remains unchanged throughout.
            {
                LocalSid system_sid;
                if (!ConvertStringSidToSidW(L"S-1-5-18", &system_sid.value))
                    throw std::runtime_error("ConvertStringSidToSidW(SYSTEM-only comparison) failed;win32=" +
                        std::to_string(GetLastError()));
                const auto source_restricting_sids =
                    TokenSidList(source_token.value, TokenRestrictedSids);
                if (source_restricting_sids.size() != 4 ||
                    !Contains(source_restricting_sids, L"S-1-1-0"))
                    throw std::runtime_error("SCM source restricting-SID list is not the expected four-SID set");
                std::vector<LocalSid> candidate_sids(3);
                std::vector<std::wstring> candidates;
                for (const auto& sid : source_restricting_sids) {
                    if (_wcsicmp(sid.c_str(), L"S-1-1-0") == 0) continue;
                    candidates.push_back(sid);
                }
                if (candidates.size() != 3)
                    throw std::runtime_error("Expected exactly three non-Everyone LocalService restricting SIDs");
                for (size_t i = 0; i < candidates.size(); ++i)
                    if (!ConvertStringSidToSidW(candidates[i].c_str(), &candidate_sids[i].value))
                        throw std::runtime_error("ConvertStringSidToSidW(SYSTEM plus non-Everyone candidate) failed;win32=" +
                            std::to_string(GetLastError()));
                std::vector<SID_AND_ATTRIBUTES> restricting_sids(4);
                restricting_sids[0].Sid = system_sid.value;
                restricting_sids[0].Attributes = 0;
                for (size_t i = 0; i < candidate_sids.size(); ++i) {
                    restricting_sids[i + 1].Sid = candidate_sids[i].value;
                    restricting_sids[i + 1].Attributes = 0;
                }
                HANDLE caller_primary_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL caller_created = CreateRestrictedToken(
                    own_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(restricting_sids.size()),
                    restricting_sids.data(), &caller_primary_raw);
                const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                std::wstring matrix_result =
                    L"system-caller-system-plus-three-non-everyone-localservice-restricting-sids";
                matrix_result += L";created=" + std::wstring(caller_created ? L"1" : L"0") +
                    L";create-win32=" + std::to_wstring(caller_error);
                if (caller_created) {
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual.size() != 4 ||
                        !Contains(actual, L"S-1-5-18") ||
                        !Contains(actual, candidates[0]) ||
                        !Contains(actual, candidates[1]) ||
                        !Contains(actual, candidates[2]) ||
                        Contains(actual, L"S-1-1-0"))
                        throw std::runtime_error("SYSTEM plus three non-Everyone restricting-SID set did not match requested set");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(SYSTEM plus three non-Everyone restricting-SID caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                        throw std::runtime_error("ImpersonateLoggedOnUser(SYSTEM plus three non-Everyone restricting-SID caller) failed;win32=" +
                            std::to_string(GetLastError()));
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after SYSTEM plus three non-Everyone restricting-SID test failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                AppendReport(matrix_result);
            }

            // Test the actual LocalService restricting-SID set without an
            // artificial SYSTEM SID, and compare it with the SYSTEM-prefixed
            // variant tested previously. This isolates caller identity from
            // restricting-SID composition while preserving the SCM source token.
            {
                const auto source_restricting_sids =
                    TokenSidList(source_token.value, TokenRestrictedSids);
                if (source_restricting_sids.size() != 4 ||
                    !Contains(source_restricting_sids, L"S-1-1-0"))
                    throw std::runtime_error("SCM source restricting-SID list is not the expected four-SID set");
                std::vector<LocalSid> candidate_sids;
                std::vector<std::wstring> candidates;
                for (const auto& sid : source_restricting_sids) {
                    LocalSid parsed;
                    if (!ConvertStringSidToSidW(sid.c_str(), &parsed.value))
                        throw std::runtime_error("ConvertStringSidToSidW(source restricting SID) failed;win32=" +
                            std::to_string(GetLastError()));
                    candidates.push_back(sid);
                    candidate_sids.push_back(std::move(parsed));
                }
                std::vector<SID_AND_ATTRIBUTES> restricting_sids(candidate_sids.size());
                for (size_t i = 0; i < candidate_sids.size(); ++i) {
                    restricting_sids[i].Sid = candidate_sids[i].value;
                    restricting_sids[i].Attributes = 0;
                }
                HANDLE caller_primary_raw = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL caller_created = CreateRestrictedToken(
                    own_token.value, 0, 0, nullptr, 0, nullptr,
                    static_cast<DWORD>(restricting_sids.size()),
                    restricting_sids.data(), &caller_primary_raw);
                const DWORD caller_error = caller_created ? ERROR_SUCCESS : GetLastError();
                std::wstring matrix_result =
                    L"system-caller-exact-localservice-four-restricting-sids";
                matrix_result += L";created=" + std::wstring(caller_created ? L"1" : L"0") +
                    L";create-win32=" + std::to_wstring(caller_error);
                if (caller_created) {
                    Handle caller_primary;
                    caller_primary.value = caller_primary_raw;
                    const auto actual = TokenSidList(caller_primary.value, TokenRestrictedSids);
                    if (actual.size() != 4)
                        throw std::runtime_error("exact LocalService restricting-SID caller count mismatch");
                    for (const auto& sid : candidates)
                        if (!Contains(actual, sid))
                            throw std::runtime_error("exact LocalService restricting-SID caller omitted a source SID");
                    Handle caller_impersonation;
                    Check(DuplicateTokenEx(caller_primary.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr, SecurityImpersonation,
                        TokenImpersonation, &caller_impersonation.value),
                        "DuplicateTokenEx(exact LocalService restricting-SID caller)");
                    HANDLE result_token = nullptr;
                    if (!ImpersonateLoggedOnUser(caller_impersonation.value))
                        throw std::runtime_error("ImpersonateLoggedOnUser(exact LocalService restricting-SID caller) failed;win32=" +
                            std::to_string(GetLastError()));
                    SetLastError(ERROR_SUCCESS);
                    const BOOL appcontainer_created = create_appcontainer_token(
                        source_token.value, &security, &result_token);
                    const DWORD appcontainer_error = appcontainer_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL reverted = RevertToSelf();
                    const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                    if (result_token) CloseHandle(result_token);
                    if (!reverted)
                        throw std::runtime_error("RevertToSelf after exact LocalService restricting-SID test failed;win32=" +
                            std::to_string(revert_error));
                    matrix_result += L";appcontainer-" +
                        std::wstring(appcontainer_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(appcontainer_error) + L";revert=1";
                }
                AppendReport(matrix_result);
            }

            // Test whether the LocalService thread-token impersonation level
            // is relevant to the API denial. Use a disposable duplicate of the
            // exact SCM source token at SecurityDelegation, verify its level,
            // and make only the same AppContainer-token request. The source
            // token and production service identity remain unchanged.
            Handle delegation_token;
            SetLastError(ERROR_SUCCESS);
            const BOOL delegation_duplicate_created = DuplicateTokenEx(
                source_token.value, TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
                SecurityDelegation, TokenImpersonation, &delegation_token.value);
            const DWORD delegation_duplicate_error = delegation_duplicate_created
                ? ERROR_SUCCESS : GetLastError();
            std::wstring delegation_probe_result =
                L"localservice-delegation-token-duplicate=" +
                std::wstring(delegation_duplicate_created ? L"created" : L"failed") +
                L";win32=" + std::to_wstring(delegation_duplicate_error);
            // Keep the verified delegation-level result in the enclosing
            // scope so the native LowBox comparison can reuse this exact token.
            SECURITY_IMPERSONATION_LEVEL actual_level = SecurityAnonymous;
            DWORD level_bytes = 0;
            BOOL level_queried = FALSE;
            if (delegation_duplicate_created) {
                level_queried = GetTokenInformation(delegation_token.value,
                    TokenImpersonationLevel, &actual_level, sizeof(actual_level),
                    &level_bytes);
                const DWORD level_error = level_queried ? ERROR_SUCCESS : GetLastError();
                delegation_probe_result += L";level-query=" +
                    std::wstring(level_queried && level_bytes == sizeof(actual_level)
                        ? L"success" : L"failed") +
                    L";level-win32=" + std::to_wstring(level_error) +
                    L";level=" + std::to_wstring(static_cast<int>(actual_level));
                if (level_queried && level_bytes == sizeof(actual_level) &&
                    actual_level == SecurityDelegation) {
                    HANDLE delegation_appcontainer = nullptr;
                    BOOL delegation_created = FALSE;
                    DWORD delegation_create_error = ERROR_SUCCESS;
                    if (ImpersonateLoggedOnUser(delegation_token.value)) {
                        SetLastError(ERROR_SUCCESS);
                        delegation_created = create_appcontainer_token(
                            source_token.value, &security, &delegation_appcontainer);
                        delegation_create_error = delegation_created
                            ? ERROR_SUCCESS : GetLastError();
                        const BOOL reverted = RevertToSelf();
                        const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                        delegation_probe_result += L";appcontainer=" +
                            std::wstring(delegation_created ? L"created" : L"failed") +
                            L";create-win32=" + std::to_wstring(delegation_create_error) +
                            L";revert=" + std::to_wstring(reverted ? 1 : 0) +
                            L";revert-win32=" + std::to_wstring(revert_error);
                        if (!reverted)
                            throw std::runtime_error(
                                "RevertToSelf after LocalService delegation probe failed;win32=" +
                                std::to_string(revert_error));
                    } else {
                        delegation_probe_result += L";impersonation=failed;win32=" +
                            std::to_wstring(GetLastError());
                    }
                    if (delegation_appcontainer) CloseHandle(delegation_appcontainer);
                }
            }
            source_probe_result += L";" + delegation_probe_result;

            // Compare the native LowBox token syscall with the KernelBase
            // CreateAppContainerToken wrapper while the broker impersonates
            // the same verified LocalService delegation token. This isolates
            // a wrapper-level caller check from the underlying kernel path.
            using NtCreateLowBoxTokenFunction = NTSTATUS (NTAPI*)(
                PHANDLE, HANDLE, ACCESS_MASK, PVOID, PSID, ULONG,
                PSID_AND_ATTRIBUTES, ULONG, PHANDLE);
            HMODULE lowbox_ntdll = GetModuleHandleW(L"ntdll.dll");
            auto nt_create_lowbox_token = lowbox_ntdll
                ? reinterpret_cast<NtCreateLowBoxTokenFunction>(
                    GetProcAddress(lowbox_ntdll, "NtCreateLowBoxToken"))
                : nullptr;
            std::wstring native_delegation_result =
                L"localservice-delegation-nt-lowbox-export=" +
                std::wstring(nt_create_lowbox_token ? L"available" : L"missing");
            if (nt_create_lowbox_token && delegation_duplicate_created &&
                level_queried && level_bytes == sizeof(actual_level) &&
                actual_level == SecurityDelegation) {
                HANDLE native_lowbox_token = nullptr;
                NTSTATUS native_status = static_cast<NTSTATUS>(0xC0000001L);
                BOOL native_reverted = FALSE;
                DWORD native_revert_error = ERROR_SUCCESS;
                if (ImpersonateLoggedOnUser(delegation_token.value)) {
                    native_status = nt_create_lowbox_token(
                        &native_lowbox_token, source_token.value,
                        TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
                        nullptr, security.AppContainerSid, security.CapabilityCount,
                        security.Capabilities, 0, nullptr);
                    native_reverted = RevertToSelf();
                    native_revert_error = native_reverted ? ERROR_SUCCESS : GetLastError();
                } else {
                    native_delegation_result += L";impersonation=failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                std::wstringstream native_status_text;
                native_status_text << L"0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(native_status);
                native_delegation_result += L";ntstatus=" + native_status_text.str() +
                    L";token=" + std::wstring(native_status >= 0 && native_lowbox_token
                        ? L"created" : L"not-created") +
                    L";revert=" + std::to_wstring(native_reverted ? 1 : 0) +
                    L";revert-win32=" + std::to_wstring(native_revert_error);
                if (native_status >= 0 && native_lowbox_token) {
                    TOKEN_TYPE native_token_type = TokenImpersonation;
                    DWORD native_token_type_bytes = 0;
                    const BOOL native_type_queried = GetTokenInformation(
                        native_lowbox_token, TokenType, &native_token_type,
                        sizeof(native_token_type), &native_token_type_bytes);
                    const DWORD native_type_error = native_type_queried
                        ? ERROR_SUCCESS : GetLastError();
                    native_delegation_result += L";token-type-query=" +
                        std::wstring(native_type_queried &&
                            native_token_type_bytes == sizeof(native_token_type)
                                ? L"success" : L"failed") +
                        L";token-type=" + std::to_wstring(
                            static_cast<int>(native_token_type)) +
                        L";token-type-win32=" + std::to_wstring(native_type_error);
                    if (native_type_queried &&
                        native_token_type_bytes == sizeof(native_token_type) &&
                        native_token_type == TokenPrimary) {
                        STARTUPINFOW native_startup{};
                        native_startup.cb = sizeof(native_startup);
                        native_startup.lpDesktop =
                            const_cast<LPWSTR>(g_desktop_path.c_str());
                        PROCESS_INFORMATION native_process{};
                        const BOOL native_launch_created = CreateProcessAsUserW(
                            native_lowbox_token, g_fixture_path.c_str(),
                            mutable_command.data(), nullptr, nullptr, FALSE,
                            CREATE_SUSPENDED, nullptr, g_staging_root.c_str(),
                            &native_startup, &native_process);
                        const DWORD native_launch_error = native_launch_created
                            ? ERROR_SUCCESS : GetLastError();
                        native_delegation_result += L";launch=" +
                            std::wstring(native_launch_created
                                ? L"created-suspended" : L"failed") +
                            L";launch-win32=" + std::to_wstring(native_launch_error);
                        if (native_launch_created) {
                            Handle native_process_handle;
                            native_process_handle.value = native_process.hProcess;
                            Handle native_thread_handle;
                            native_thread_handle.value = native_process.hThread;
                            Handle native_job;
                            try {
                                VerifyChildToken(native_process_handle.value,
                                    source_token.value, package_sid.value);
                                native_job.value = CreateJobObjectW(nullptr, nullptr);
                                Check(native_job.value != nullptr,
                                    "CreateJobObjectW(native delegation LowBox probe)");
                                JOBOBJECT_EXTENDED_LIMIT_INFORMATION native_limits{};
                                native_limits.BasicLimitInformation.LimitFlags =
                                    JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                                Check(SetInformationJobObject(native_job.value,
                                    JobObjectExtendedLimitInformation, &native_limits,
                                    sizeof(native_limits)),
                                    "SetInformationJobObject(native delegation LowBox probe)");
                                Check(AssignProcessToJobObject(native_job.value,
                                    native_process_handle.value),
                                    "AssignProcessToJobObject(native delegation LowBox probe)");
                                BOOL native_in_job = FALSE;
                                Check(IsProcessInJob(native_process_handle.value,
                                    native_job.value, &native_in_job),
                                    "IsProcessInJob(native delegation LowBox probe)");
                                if (!native_in_job)
                                    throw std::runtime_error(
                                        "native delegation LowBox child is not in its Job Object");
                                JOBOBJECT_BASIC_ACCOUNTING_INFORMATION native_accounting{};
                                Check(QueryInformationJobObject(native_job.value,
                                    JobObjectBasicAccountingInformation, &native_accounting,
                                    sizeof(native_accounting), nullptr),
                                    "QueryInformationJobObject(native delegation LowBox probe)");
                                if (native_accounting.ActiveProcesses != 1 ||
                                    native_accounting.TotalProcesses != 1)
                                    throw std::runtime_error(
                                        "native delegation LowBox Job Object accounting mismatch");
                                native_delegation_result +=
                                    L";child-token=verified;job-assigned-before-resume=1";
                                if (ResumeThread(native_thread_handle.value) ==
                                    static_cast<DWORD>(-1))
                                    throw std::runtime_error(
                                        "ResumeThread(native delegation LowBox probe) failed;win32=" +
                                        std::to_string(GetLastError()));
                                bool native_marker_ready = false;
                                const ULONGLONG native_marker_deadline =
                                    GetTickCount64() + 10000;
                                while (GetTickCount64() < native_marker_deadline) {
                                    const DWORD marker_attributes =
                                        GetFileAttributesW(g_marker_path.c_str());
                                    if (marker_attributes != INVALID_FILE_ATTRIBUTES &&
                                        !(marker_attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                                        native_marker_ready = true;
                                        break;
                                    }
                                    if (WaitForSingleObject(
                                            native_process_handle.value, 0) == WAIT_OBJECT_0)
                                        throw std::runtime_error(
                                            "native delegation LowBox worker exited before marker");
                                    Sleep(10);
                                }
                                if (!native_marker_ready)
                                    throw std::runtime_error(
                                        "native delegation LowBox worker marker timed out");
                                VerifyMarker();
                                if (WaitForSingleObject(native_process_handle.value, 0) !=
                                    WAIT_TIMEOUT)
                                    throw std::runtime_error(
                                        "native delegation LowBox worker was not alive before job close");
                                Check(CloseHandle(native_job.value),
                                    "CloseHandle(native delegation LowBox Job Object)");
                                native_job.value = nullptr;
                                const DWORD native_job_wait = WaitForSingleObject(
                                    native_process_handle.value, 5000);
                                DWORD native_exit_code = STILL_ACTIVE;
                                Check(GetExitCodeProcess(native_process_handle.value,
                                    &native_exit_code),
                                    "GetExitCodeProcess(native delegation LowBox worker)");
                                if (native_job_wait != WAIT_OBJECT_0 ||
                                    native_exit_code == STILL_ACTIVE)
                                    throw std::runtime_error(
                                        "native delegation LowBox Job Object did not terminate worker");
                                if (!DeleteFileW(g_marker_path.c_str()))
                                    throw std::runtime_error(
                                        "DeleteFileW(native delegation LowBox marker) failed;win32=" +
                                        std::to_string(GetLastError()));
                                SetLastError(ERROR_SUCCESS);
                                const DWORD marker_after_cleanup =
                                    GetFileAttributesW(g_marker_path.c_str());
                                if (marker_after_cleanup != INVALID_FILE_ATTRIBUTES ||
                                    GetLastError() != ERROR_FILE_NOT_FOUND)
                                    throw std::runtime_error(
                                        "native delegation LowBox marker cleanup was not verified");
                                native_delegation_result +=
                                    L";marker=verified;job-close-terminated-worker=1;marker-cleanup=verified";
                            } catch (...) {
                                if (WaitForSingleObject(native_process_handle.value, 0) ==
                                        WAIT_TIMEOUT) {
                                    (void)TerminateProcess(native_process_handle.value,
                                        ERROR_PROCESS_ABORTED);
                                    (void)WaitForSingleObject(native_process_handle.value, 5000);
                                }
                                CloseHandle(native_lowbox_token);
                                throw;
                            }
                        }
                    } else {
                        native_delegation_result += L";launch=skipped-invalid-token-type";
                    }
                }
                if (native_lowbox_token) CloseHandle(native_lowbox_token);
                if (!native_reverted && native_revert_error != ERROR_SUCCESS)
                    throw std::runtime_error(
                        "RevertToSelf after native LocalService delegation LowBox probe failed;win32=" +
                        std::to_string(native_revert_error));
            }
            source_probe_result += L";" + native_delegation_result;

            // Record the same-object-handle impersonation test in the
            // consolidated diagnostic line consumed by the workflow output.
            // This duplicates only the handle, not the underlying token object.
            HANDLE observable_same_object_handle = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL observable_same_object_duplicated = DuplicateHandle(
                GetCurrentProcess(), source_token.value, GetCurrentProcess(),
                &observable_same_object_handle, 0, FALSE, DUPLICATE_SAME_ACCESS);
            const DWORD observable_duplicate_error = observable_same_object_duplicated
                ? ERROR_SUCCESS : GetLastError();
            source_probe_result += L";same-object-handle-duplicate=" +
                std::wstring(observable_same_object_duplicated ? L"success" : L"failed") +
                L";win32=" + std::to_wstring(observable_duplicate_error);
            if (observable_same_object_duplicated) {
                HANDLE observable_appcontainer = nullptr;
                BOOL observable_created = FALSE;
                DWORD observable_create_error = ERROR_SUCCESS;
                if (ImpersonateLoggedOnUser(local_service_impersonation_token.value)) {
                    SetLastError(ERROR_SUCCESS);
                    observable_created = create_appcontainer_token(
                        observable_same_object_handle, &security, &observable_appcontainer);
                    observable_create_error = observable_created ? ERROR_SUCCESS : GetLastError();
                    const BOOL observable_reverted = RevertToSelf();
                    const DWORD observable_revert_error = observable_reverted
                        ? ERROR_SUCCESS : GetLastError();
                    source_probe_result += L";same-object-appcontainer-under-localservice=" +
                        std::wstring(observable_created ? L"created" : L"failed") +
                        L";win32=" + std::to_wstring(observable_create_error) +
                        L";revert=" + std::to_wstring(observable_reverted ? 1 : 0) +
                        L";revert-win32=" + std::to_wstring(observable_revert_error);
                    if (!observable_reverted)
                        throw std::runtime_error(
                            "RevertToSelf after observable same-object test failed;win32=" +
                            std::to_string(observable_revert_error));
                } else {
                    source_probe_result += L";same-object-impersonation=failed;win32=" +
                        std::to_wstring(GetLastError());
                }
                if (observable_appcontainer) CloseHandle(observable_appcontainer);
                CloseHandle(observable_same_object_handle);
            }
            AppendReport(L"system-broker-native-token-filter-diagnostic=" + source_probe_result);
            AppendReport(L"system-broker-create-appcontainer-token-write-restricted-disabled=" +
                system_clone_result + L";" + source_probe_result);

            Handle lowbox_token;
            HANDLE raw_lowbox_token = nullptr;
            if (!create_appcontainer_token(source_token.value, &security,
                    &raw_lowbox_token)) {
                lowbox_token_result = "token-create-failed-win32-" +
                    std::to_string(GetLastError());
            } else if (!raw_lowbox_token) {
                lowbox_token_result = "token-create-returned-null-handle";
            } else {
                lowbox_token.value = raw_lowbox_token;
                TOKEN_TYPE lowbox_type = TokenImpersonation;
                DWORD lowbox_type_bytes = 0;
                if (!GetTokenInformation(lowbox_token.value, TokenType,
                        &lowbox_type, sizeof(lowbox_type), &lowbox_type_bytes)) {
                    lowbox_token_result = "token-type-query-failed-win32-" +
                        std::to_string(GetLastError());
                } else if (lowbox_type_bytes != sizeof(lowbox_type) ||
                        lowbox_type != TokenPrimary) {
                    lowbox_token_result = "created-token-is-not-primary";
                } else {
                    STARTUPINFOW lowbox_startup{};
                    lowbox_startup.cb = sizeof(lowbox_startup);
                    lowbox_startup.lpDesktop =
                        const_cast<LPWSTR>(g_desktop_path.c_str());
                    PROCESS_INFORMATION lowbox_information{};
                    if (CreateProcessAsUserW(lowbox_token.value,
                            g_fixture_path.c_str(), mutable_command.data(),
                            nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                            g_staging_root.c_str(), &lowbox_startup,
                            &lowbox_information)) {
                        information = lowbox_information;
                        impersonated_launch_succeeded = true;
                        lowbox_token_result = "created-primary-token-and-child-suspended";
                        AppendReport(L"system-broker-lowbox-token-launch=created-suspended");
                    } else {
                        lowbox_token_result = "launch-failed-win32-" +
                            std::to_string(GetLastError());
                    }
                }
            }
        }

        if (!impersonated_launch_succeeded && error == ERROR_FILE_NOT_FOUND) {
            // The AppContainer profile is per-user and was provisioned by
            // LocalService. Retry the documented target-token launch while
            // the broker thread impersonates that same LocalService identity,
            // so profile lookup and process creation share the target context.
            if (!ImpersonateLoggedOnUser(local_service_impersonation_token.value)) {
                impersonated_result = "impersonation-failed-win32-" + std::to_string(GetLastError());
            } else {
                PROCESS_INFORMATION impersonated_information{};
                const BOOL created = CreateProcessAsUserW(source_token.value, g_fixture_path.c_str(),
                    mutable_command.data(), nullptr, nullptr, FALSE,
                    CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                    g_staging_root.c_str(), &startup.StartupInfo, &impersonated_information);
                const DWORD launch_error = created ? ERROR_SUCCESS : GetLastError();
                const BOOL reverted = RevertToSelf();
                const DWORD revert_error = reverted ? ERROR_SUCCESS : GetLastError();
                if (!reverted) {
                    if (created) {
                        (void)TerminateProcess(impersonated_information.hProcess, ERROR_PROCESS_ABORTED);
                        (void)WaitForSingleObject(impersonated_information.hProcess, 5000);
                        CloseHandle(impersonated_information.hThread);
                        CloseHandle(impersonated_information.hProcess);
                    }
                    throw std::runtime_error("RevertToSelf after LocalService AppContainer launch failed;win32=" +
                        std::to_string(revert_error));
                }
                if (created) {
                    information = impersonated_information;
                    impersonated_launch_succeeded = true;
                    impersonated_result = "created-and-reverted-suspended";
                    AppendReport(L"system-broker-impersonated-localservice-launch=created-and-reverted");
                } else {
                    impersonated_result = "launch-failed-win32-" + std::to_string(launch_error);
                }
            }
        }
        if (!impersonated_launch_succeeded) {
        std::string baseline_result = "not-run";
        std::string control_result = "not-run";
        if (error == ERROR_FILE_NOT_FOUND) {
            // First isolate ordinary process creation with the exact same
            // restricted LocalService token and fixture, but without the
            // SECURITY_CAPABILITIES attribute. The child is never resumed.
            STARTUPINFOW baseline_startup{};
            baseline_startup.cb = sizeof(baseline_startup);
            std::vector<wchar_t> baseline_command(command.begin(), command.end());
            baseline_command.push_back(L'\0');
            PROCESS_INFORMATION baseline_information{};
            if (CreateProcessAsUserW(source_token.value, g_fixture_path.c_str(),
                    baseline_command.data(), nullptr, nullptr, FALSE,
                    CREATE_SUSPENDED, nullptr, g_staging_root.c_str(),
                    &baseline_startup, &baseline_information)) {
                (void)TerminateProcess(baseline_information.hProcess, ERROR_PROCESS_ABORTED);
                (void)WaitForSingleObject(baseline_information.hProcess, 5000);
                CloseHandle(baseline_information.hThread);
                CloseHandle(baseline_information.hProcess);
                baseline_result = "created-and-terminated-suspended";
            } else {
                baseline_result = "failed-win32-" + std::to_string(GetLastError());
            }

            // Diagnostic control 1: retain SECURITY_CAPABILITIES but use
            // the broker's LocalSystem token instead of the restricted
            // LocalService token. Inherited desktop avoids ACL confounding.
            STARTUPINFOEXW system_token_startup{};
            system_token_startup.StartupInfo.cb = sizeof(system_token_startup);
            system_token_startup.StartupInfo.lpDesktop = nullptr;
            system_token_startup.lpAttributeList = attributes.value;
            std::vector<wchar_t> system_token_command(command.begin(), command.end());
            system_token_command.push_back(L'\0');
            PROCESS_INFORMATION system_token_information{};
            if (CreateProcessAsUserW(own_token.value, g_fixture_path.c_str(),
                    system_token_command.data(), nullptr, nullptr, FALSE,
                    CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                    g_staging_root.c_str(), &system_token_startup.StartupInfo, &system_token_information)) {
                (void)TerminateProcess(system_token_information.hProcess, ERROR_PROCESS_ABORTED);
                (void)WaitForSingleObject(system_token_information.hProcess, 5000);
                CloseHandle(system_token_information.hThread);
                CloseHandle(system_token_information.hProcess);
                control_result = "system-token-created-and-terminated-suspended";
            } else {
                control_result = "system-token-failed-win32-" + std::to_string(GetLastError());
            }

            // Diagnostic control 2: use the documented CreateProcess path
            // from this LocalSystem broker with the same AppContainer
            // attribute. The child is never resumed.
            STARTUPINFOEXW current_token_startup{};
            current_token_startup.StartupInfo.cb = sizeof(current_token_startup);
            current_token_startup.StartupInfo.lpDesktop = nullptr;
            current_token_startup.lpAttributeList = attributes.value;
            std::vector<wchar_t> current_token_command(command.begin(), command.end());
            current_token_command.push_back(L'\0');
            PROCESS_INFORMATION current_token_information{};
            if (CreateProcessW(g_fixture_path.c_str(), current_token_command.data(),
                    nullptr, nullptr, FALSE,
                    CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                    g_staging_root.c_str(), &current_token_startup.StartupInfo, &current_token_information)) {
                (void)TerminateProcess(current_token_information.hProcess, ERROR_PROCESS_ABORTED);
                (void)WaitForSingleObject(current_token_information.hProcess, 5000);
                CloseHandle(current_token_information.hThread);
                CloseHandle(current_token_information.hProcess);
                control_result += ";current-token-created-and-terminated-suspended";
            } else {
                control_result += ";current-token-failed-win32-" + std::to_string(GetLastError());
            }

            // Diagnostic control 3: follow Microsoft's documented AppContainer
            // launch form exactly: CreateProcess with a null application name
            // and the quoted executable path as the command line.
            STARTUPINFOEXW documented_startup{};
            documented_startup.StartupInfo.cb = sizeof(documented_startup);
            documented_startup.lpAttributeList = attributes.value;
            const std::wstring documented_line = L"\"" + g_fixture_path + L"\"";
            std::vector<wchar_t> documented_command(documented_line.begin(), documented_line.end());
            documented_command.push_back(L'\0');
            PROCESS_INFORMATION documented_information{};
            if (CreateProcessW(nullptr, documented_command.data(), nullptr, nullptr, FALSE,
                    CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                    g_staging_root.c_str(), &documented_startup.StartupInfo, &documented_information)) {
                (void)TerminateProcess(documented_information.hProcess, ERROR_PROCESS_ABORTED);
                (void)WaitForSingleObject(documented_information.hProcess, 5000);
                CloseHandle(documented_information.hThread);
                CloseHandle(documented_information.hProcess);
                control_result += ";documented-createprocess-created-and-terminated-suspended";
            } else {
                control_result += ";documented-createprocess-failed-win32-" + std::to_string(GetLastError());
            }

            // Match Microsoft's LaunchAppContainer reference sample's exact
            // process-creation call shape: null token, null application name,
            // and the executable path as the mutable command line.
            STARTUPINFOEXW reference_startup{};
            reference_startup.StartupInfo.cb = sizeof(reference_startup);
            reference_startup.lpAttributeList = attributes.value;
            std::vector<wchar_t> reference_command(g_fixture_path.begin(), g_fixture_path.end());
            reference_command.push_back(L'\0');
            PROCESS_INFORMATION reference_information{};
            if (CreateProcessAsUserW(nullptr, nullptr, reference_command.data(), nullptr, nullptr, FALSE,
                    CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                    g_staging_root.c_str(), &reference_startup.StartupInfo, &reference_information)) {
                (void)TerminateProcess(reference_information.hProcess, ERROR_PROCESS_ABORTED);
                (void)WaitForSingleObject(reference_information.hProcess, 5000);
                CloseHandle(reference_information.hThread);
                CloseHandle(reference_information.hProcess);
                control_result += ";reference-createprocessasuser-created-and-terminated-suspended";
            } else {
                control_result += ";reference-createprocessasuser-failed-win32-" + std::to_string(GetLastError());
            }
        }
        throw std::runtime_error("CreateProcessAsUserW(SECURITY_CAPABILITIES);fixture=" +
            Utf8(g_fixture_path) + ";working-directory=" + Utf8(g_staging_root) +
            ";desktop=" + Utf8(g_desktop_path) + ";win32=" + std::to_string(error) +
            ";baseline-control=" + baseline_result +
            ";inherited-desktop-control=" + control_result +
            ";impersonated-localservice-control=" + impersonated_result +
            ";system-lowbox-token-control=" + lowbox_token_result);
        }
    }
    ChildProcess child_process;
    child_process.value = information.hProcess;
    Handle child_thread;
    child_thread.value = information.hThread;
    VerifyChildToken(child_process.value, source_token.value, package_sid.value);

    Handle job;
    job.value = CreateJobObjectW(nullptr, nullptr);
    Check(job.value != nullptr, "CreateJobObjectW(SYSTEM broker)");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    Check(SetInformationJobObject(job.value, JobObjectExtendedLimitInformation,
        &limits, sizeof(limits)), "SetInformationJobObject(SYSTEM broker)");
    Check(AssignProcessToJobObject(job.value, child_process.value),
        "AssignProcessToJobObject(SYSTEM broker AppContainer child)");
    BOOL in_job = FALSE;
    Check(IsProcessInJob(child_process.value, job.value, &in_job),
        "IsProcessInJob(SYSTEM broker AppContainer child)");
    if (!in_job) throw std::runtime_error("AppContainer child is not contained by the broker Job Object");

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION actual_job_limits{};
    Check(QueryInformationJobObject(job.value, JobObjectExtendedLimitInformation,
        &actual_job_limits, sizeof(actual_job_limits), nullptr),
        "QueryInformationJobObject(actual worker limits)");
    if (actual_job_limits.BasicLimitInformation.LimitFlags != JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE)
        throw std::runtime_error("actual worker Job Object does not have exactly KILL_ON_JOB_CLOSE with breakaway disabled");
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION before_resume_accounting{};
    Check(QueryInformationJobObject(job.value, JobObjectBasicAccountingInformation,
        &before_resume_accounting, sizeof(before_resume_accounting), nullptr),
        "QueryInformationJobObject(actual worker accounting before resume)");
    if (before_resume_accounting.ActiveProcesses != 1 ||
        before_resume_accounting.TotalProcesses != 1)
        throw std::runtime_error("actual worker Job Object process accounting is unexpected before resume");
    AppendReport(L"system-broker-appcontainer-fixture-job-before-resume=kill-on-job-close=1;breakaway-disabled=1;active-processes=1;membership=verified");
    AppendReport(L"system-broker-appcontainer-fixture-launch=inherit-handles-disabled=1;created-suspended=1;assigned-before-resume=1");

    if (ResumeThread(child_thread.value) == static_cast<DWORD>(-1))
        throw std::runtime_error("ResumeThread(SYSTEM broker AppContainer child);win32=" +
            std::to_string(GetLastError()));
    bool worker_marker_ready = false;
    const ULONGLONG worker_marker_deadline = GetTickCount64() + 10000;
    while (GetTickCount64() < worker_marker_deadline) {
        const DWORD marker_attributes = GetFileAttributesW(g_marker_path.c_str());
        if (marker_attributes != INVALID_FILE_ATTRIBUTES &&
            !(marker_attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            worker_marker_ready = true;
            break;
        }
        if (WaitForSingleObject(child_process.value, 0) == WAIT_OBJECT_0)
            throw std::runtime_error("AppContainer worker exited before publishing its staging marker");
        Sleep(10);
    }
    if (!worker_marker_ready)
        throw std::runtime_error("AppContainer worker did not publish its staging marker before timeout");
    VerifyMarker();
    if (WaitForSingleObject(child_process.value, 0) != WAIT_TIMEOUT)
        throw std::runtime_error("AppContainer fixture worker was not alive before its normal fixture Job cleanup");
    Check(CloseHandle(job.value), "CloseHandle(AppContainer fixture Job Object after canary checks)");
    job.value = nullptr;
    const DWORD fixture_worker_wait = WaitForSingleObject(child_process.value, 5000);
    DWORD fixture_worker_exit = STILL_ACTIVE;
    Check(GetExitCodeProcess(child_process.value, &fixture_worker_exit),
        "GetExitCodeProcess(AppContainer fixture after normal Job cleanup)");
    if (fixture_worker_wait != WAIT_OBJECT_0 || fixture_worker_exit == STILL_ACTIVE)
        throw std::runtime_error("AppContainer fixture worker did not terminate after its normal Job Object close");
    child_process.completed = true;
    AppendReport(L"system-broker-appcontainer-fixture-job-close=marker-verified=1;job-handle-closed=1;fixture-terminated=1;exit-not-still-active=1");
    VerifyStagingPathPins(staging_path_pins, L"after-child");
    AppendReport(L"system-broker-appcontainer-canary=read-denied,write-denied;source-localservice-canary=read-allowed;win32=5");
    AppendReport(L"system-broker-appcontainer-registry-canary=read-denied,write-denied;source-localservice-registry-canary=read-allowed;win32=5");
    AppendReport(L"system-broker-appcontainer-event-canary=query-sync-denied,modify-denied;source-localservice-event-canary=allowed;win32=5");
    AppendReport(L"system-broker-appcontainer-section-canary=map-read-denied,map-write-denied;source-localservice-section-canary=allowed;win32=5");
    AppendReport(L"system-broker-appcontainer-mutex-canary=synchronize-denied,modify-denied;source-localservice-mutex-canary=allowed;win32=5");
    AppendReport(L"system-broker-appcontainer-semaphore-canary=synchronize-denied,modify-denied;source-localservice-semaphore-canary=allowed;win32=5");
    AppendReport(L"system-broker-appcontainer-waitable-timer-canary=synchronize-denied,modify-denied;source-localservice-waitable-timer-canary=allowed;win32=5");
    AppendReport(L"system-broker-appcontainer-job-object-canary=query-denied,set-attributes-denied;source-localservice-job-object-canary=allowed;win32=5");
    const LSTATUS registry_delete = RegDeleteKeyW(HKEY_LOCAL_MACHINE, registry_canary.path.c_str());
    if (registry_delete != ERROR_SUCCESS)
        throw std::runtime_error("RegDeleteKeyW(registry canary cleanup) failed;win32=" + std::to_string(registry_delete));
    registry_canary.created = false;
    HKEY registry_check = nullptr;
    const LSTATUS registry_check_status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, registry_canary.path.c_str(), 0, KEY_READ, &registry_check);
    if (registry_check) RegCloseKey(registry_check);
    if (registry_check_status != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("registry canary remained after cleanup;win32=" + std::to_string(registry_check_status));
    AppendReport(L"system-broker-appcontainer-registry-canary-cleanup=verified");
    if (event_canary.handle) {
        Check(CloseHandle(event_canary.handle), "CloseHandle(event canary cleanup)");
        event_canary.handle = nullptr;
    }
    SetLastError(ERROR_SUCCESS);
    HANDLE event_after_close = OpenEventW(0x0001, FALSE, event_canary.name.c_str());
    const DWORD event_cleanup_error = event_after_close ? ERROR_SUCCESS : GetLastError();
    if (event_after_close) CloseHandle(event_after_close);
    if (event_cleanup_error != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("named event canary remained after cleanup;win32=" +
            std::to_string(event_cleanup_error));
    AppendReport(L"system-broker-appcontainer-event-canary-cleanup=verified");
    if (section_canary.handle) {
        Check(CloseHandle(section_canary.handle), "CloseHandle(section canary cleanup)");
        section_canary.handle = nullptr;
    }
    SetLastError(ERROR_SUCCESS);
    HANDLE section_after_close = OpenFileMappingW(FILE_MAP_READ, FALSE, section_canary.name.c_str());
    const DWORD section_cleanup_error = section_after_close ? ERROR_SUCCESS : GetLastError();
    if (section_after_close) CloseHandle(section_after_close);
    if (section_cleanup_error != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("named section canary remained after cleanup;win32=" +
            std::to_string(section_cleanup_error));
    AppendReport(L"system-broker-appcontainer-section-canary-cleanup=verified");
    if (mutex_canary.handle) {
        Check(CloseHandle(mutex_canary.handle), "CloseHandle(mutex canary cleanup)");
        mutex_canary.handle = nullptr;
    }
    SetLastError(ERROR_SUCCESS);
    HANDLE mutex_after_close = OpenMutexW(SYNCHRONIZE, FALSE, mutex_canary.name.c_str());
    const DWORD mutex_cleanup_error = mutex_after_close ? ERROR_SUCCESS : GetLastError();
    if (mutex_after_close) CloseHandle(mutex_after_close);
    if (mutex_cleanup_error != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("named mutex canary remained after cleanup;win32=" +
            std::to_string(mutex_cleanup_error));
    AppendReport(L"system-broker-appcontainer-mutex-canary-cleanup=verified");
    if (semaphore_canary.handle) {
        Check(CloseHandle(semaphore_canary.handle), "CloseHandle(semaphore canary cleanup)");
        semaphore_canary.handle = nullptr;
    }
    SetLastError(ERROR_SUCCESS);
    HANDLE semaphore_after_close = OpenSemaphoreW(SYNCHRONIZE, FALSE, semaphore_canary.name.c_str());
    const DWORD semaphore_cleanup_error = semaphore_after_close ? ERROR_SUCCESS : GetLastError();
    if (semaphore_after_close) CloseHandle(semaphore_after_close);
    if (semaphore_cleanup_error != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("named semaphore canary remained after cleanup;win32=" +
            std::to_string(semaphore_cleanup_error));
    AppendReport(L"system-broker-appcontainer-semaphore-canary-cleanup=verified");
    if (waitable_timer_canary.handle) {
        Check(CloseHandle(waitable_timer_canary.handle), "CloseHandle(waitable timer canary cleanup)");
        waitable_timer_canary.handle = nullptr;
    }
    HANDLE waitable_timer_after_close = OpenWaitableTimerW(SYNCHRONIZE, FALSE, waitable_timer_canary.name.c_str());
    const DWORD waitable_timer_cleanup_error = waitable_timer_after_close ? ERROR_SUCCESS : GetLastError();
    if (waitable_timer_after_close) CloseHandle(waitable_timer_after_close);
    if (waitable_timer_cleanup_error != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("named waitable timer canary remained after cleanup;win32=" +
            std::to_string(waitable_timer_cleanup_error));
    AppendReport(L"system-broker-appcontainer-waitable-timer-canary-cleanup=verified");
    if (job_object_canary.handle) {
        Check(CloseHandle(job_object_canary.handle), "CloseHandle(job object canary cleanup)");
        job_object_canary.handle = nullptr;
    }
    HANDLE job_object_after_close = OpenJobObjectW(JOB_OBJECT_QUERY, FALSE, job_object_canary.name.c_str());
    const DWORD job_object_cleanup_error = job_object_after_close ? ERROR_SUCCESS : GetLastError();
    if (job_object_after_close) CloseHandle(job_object_after_close);
    if (job_object_cleanup_error != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("named job object canary remained after cleanup;win32=" +
            std::to_string(job_object_cleanup_error));
    AppendReport(L"system-broker-appcontainer-job-object-canary-cleanup=verified");
    Check(DeleteFileW(canary_path.c_str()), "DeleteFileW(AppContainer isolation canary cleanup)");
    SetLastError(ERROR_SUCCESS);
    const DWORD canary_attributes = GetFileAttributesW(canary_path.c_str());
    const DWORD canary_attributes_error = canary_attributes == INVALID_FILE_ATTRIBUTES
        ? GetLastError() : ERROR_SUCCESS;
    if (canary_attributes != INVALID_FILE_ATTRIBUTES ||
        canary_attributes_error != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("AppContainer isolation canary remained after cleanup;win32=" +
            std::to_string(canary_attributes_error));
    AppendReport(L"system-broker-appcontainer-canary-cleanup=verified");
    if (!rust_worker_ownership.process.value || !rust_worker_ownership.job.value)
        throw std::runtime_error("Rust Worker ownership was not retained for broker owner-crash proof");
    if (WaitForSingleObject(rust_worker_ownership.process.value, 0) != WAIT_TIMEOUT)
        throw std::runtime_error("Rust AppContainer Worker was not alive at the broker-owner termination boundary");
    BOOL rust_worker_still_in_job = FALSE;
    Check(IsProcessInJob(rust_worker_ownership.process.value, rust_worker_ownership.job.value,
        &rust_worker_still_in_job),
        "IsProcessInJob(Rust Worker at broker-owner termination boundary)");
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION owner_crash_accounting{};
    Check(QueryInformationJobObject(rust_worker_ownership.job.value,
        JobObjectBasicAccountingInformation, &owner_crash_accounting,
        sizeof(owner_crash_accounting), nullptr),
        "QueryInformationJobObject(Rust Worker owner termination boundary)");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION rust_worker_job_limits{};
    Check(QueryInformationJobObject(rust_worker_ownership.job.value,
        JobObjectExtendedLimitInformation, &rust_worker_job_limits,
        sizeof(rust_worker_job_limits), nullptr),
        "QueryInformationJobObject(Rust Worker owner termination limits)");
    if (!rust_worker_still_in_job || owner_crash_accounting.ActiveProcesses == 0 ||
        owner_crash_accounting.TotalProcesses < owner_crash_accounting.ActiveProcesses ||
        rust_worker_job_limits.BasicLimitInformation.LimitFlags != JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE)
        throw std::runtime_error("Rust Worker did not remain in its broker-owned kill-on-close Job Object;in-job=" +
            std::to_string(rust_worker_still_in_job ? 1 : 0) + ";active-processes=" +
            std::to_string(owner_crash_accounting.ActiveProcesses) + ";total-processes=" +
            std::to_string(owner_crash_accounting.TotalProcesses));
    const DWORD rust_worker_pid = GetProcessId(rust_worker_ownership.process.value);
    if (rust_worker_pid == 0)
        throw std::runtime_error("GetProcessId(Rust Worker owner-crash witness) returned zero");
    AppendReport(L"system-broker=passed;caller=LocalSystem;child=LocalService+AppContainer;source-restricting-sids=retained;job-contained;appcontainer-canary-read-write-denied;staging-marker=verified");
    AppendReport(L"system-broker-rust-worker-owner-crash-ready=broker-pid=" +
        std::to_wstring(GetCurrentProcessId()) + L";worker-pid=" +
        std::to_wstring(rust_worker_pid) +
        L";worker-active=1;appcontainer-token-verified=1;job-contained=1;job-active-processes=" +
        std::to_wstring(owner_crash_accounting.ActiveProcesses) + L";job-total-processes=" +
        std::to_wstring(owner_crash_accounting.TotalProcesses) +
        L";job-kill-on-close=1;rust-worker-image=1;explicit-stdio-handle-list=3;broker-owns-final-job-handle=1");
    // The controller has a bounded window to terminate this exact SCM-owned
    // broker process. If it does not, fail closed; RAII closes the Job handle
    // and terminates the disposable Rust Worker during ordinary error unwinding.
    const DWORD owner_crash_wait = WaitForSingleObject(rust_worker_ownership.process.value, 20000);
    if (owner_crash_wait == WAIT_TIMEOUT)
        throw std::runtime_error("controller did not terminate the SYSTEM broker before the Rust Worker owner-crash deadline");
    throw std::runtime_error("Rust AppContainer Worker exited before the controller terminated its SYSTEM broker");
}

DWORD RunPrimaryCallerTokenChild(const wchar_t* package_sid_text,
        const wchar_t* expected_restricting_sid_count_text,
        const wchar_t* expected_user_sid_text, const wchar_t* source_handle_text,
        const wchar_t* service_sid_text, const wchar_t* impersonate_source_text) {
    try {
        if (!service_sid_text || !*service_sid_text)
            return ERROR_INVALID_SID;
        LocalSid expected_service_sid;
        Check(ConvertStringSidToSidW(service_sid_text, &expected_service_sid.value),
            "ConvertStringSidToSidW(primary caller child Restore service SID)");
        g_service_sid = service_sid_text;
        LocalSid package_sid;
        Check(ConvertStringSidToSidW(package_sid_text, &package_sid.value),
            "ConvertStringSidToSidW(primary caller child package SID)");
        SECURITY_CAPABILITIES security{};
        security.AppContainerSid = package_sid.value;
        security.Capabilities = nullptr;
        security.CapabilityCount = 0;

        Handle caller_token;
        Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
            &caller_token.value),
            "OpenProcessToken(primary caller child)");
        if (!expected_user_sid_text ||
            _wcsicmp(TokenUserSid(caller_token.value).c_str(), expected_user_sid_text) != 0)
            return ERROR_INVALID_OWNER;
        TOKEN_TYPE token_type = TokenImpersonation;
        DWORD returned = 0;
        Check(GetTokenInformation(caller_token.value, TokenType, &token_type,
            sizeof(token_type), &returned),
            "GetTokenInformation(primary caller child TokenType)");
        if (returned != sizeof(token_type) || token_type != TokenPrimary)
            return ERROR_BAD_TOKEN_TYPE;

        const auto restricting_sids =
            TokenSidList(caller_token.value, TokenRestrictedSids);
        if (!expected_restricting_sid_count_text) return ERROR_INVALID_DATA;
        const size_t expected_restricting_sid_count = static_cast<size_t>(
            std::stoul(expected_restricting_sid_count_text));
        if (restricting_sids.size() != expected_restricting_sid_count)
            return ERROR_INVALID_DATA;

        HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
        using CreateAppContainerTokenFunction =
            BOOL (WINAPI *)(HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
        auto create_appcontainer_token = kernelbase
            ? reinterpret_cast<CreateAppContainerTokenFunction>(
                GetProcAddress(kernelbase, "CreateAppContainerToken"))
            : nullptr;
        if (!create_appcontainer_token) return ERROR_PROC_NOT_FOUND;

        if (!source_handle_text) return ERROR_INVALID_HANDLE;
        const uintptr_t source_handle_value = static_cast<uintptr_t>(
            std::stoull(source_handle_text));
        HANDLE source_token = source_handle_value
            ? reinterpret_cast<HANDLE>(source_handle_value) : caller_token.value;
        if (source_handle_value) {
            DWORD source_flags = 0;
            if (!GetHandleInformation(source_token, &source_flags))
                return ERROR_INVALID_HANDLE;
            if (_wcsicmp(TokenUserSid(source_token).c_str(), L"S-1-5-19") != 0)
                return ERROR_INVALID_OWNER;
            TOKEN_TYPE source_type = TokenImpersonation;
            DWORD source_type_bytes = 0;
            if (!GetTokenInformation(source_token, TokenType, &source_type,
                    sizeof(source_type), &source_type_bytes) ||
                source_type_bytes != sizeof(source_type) ||
                source_type != TokenPrimary)
                return ERROR_BAD_TOKEN_TYPE;
            const auto source_restricting_sids =
                TokenSidList(source_token, TokenRestrictedSids);
            if (source_restricting_sids.size() != 0 &&
                source_restricting_sids.size() != 4)
                return ERROR_INVALID_DATA;
        }
        const unsigned long impersonation_mode = impersonate_source_text
            ? std::stoul(impersonate_source_text) : 0UL;
        if (impersonation_mode > 7UL) return ERROR_INVALID_PARAMETER;
        Handle source_impersonation_token;
        if (impersonation_mode == 1UL || impersonation_mode == 2UL) {
            HANDLE impersonation_source = impersonation_mode == 1UL
                ? source_token : caller_token.value;
            Check(DuplicateTokenEx(impersonation_source,
                TOKEN_QUERY | TOKEN_IMPERSONATE,
                nullptr, SecurityImpersonation, TokenImpersonation,
                &source_impersonation_token.value),
                impersonation_mode == 1UL
                    ? "DuplicateTokenEx(exact Restore source impersonation token)"
                    : "DuplicateTokenEx(unrestricted LocalService caller impersonation token)");
            const size_t expected_impersonation_restrictions =
                impersonation_mode == 1UL ? 4 : 0;
            if (_wcsicmp(TokenUserSid(source_impersonation_token.value).c_str(),
                    L"S-1-5-19") != 0 ||
                TokenSidList(source_impersonation_token.value,
                    TokenRestrictedSids).size() != expected_impersonation_restrictions)
                return ERROR_INVALID_DATA;
        } else if (impersonation_mode >= 3UL && impersonation_mode <= 7UL) {
            // Derive a disposable impersonation token from the same
            // unrestricted LocalService process caller, adding only one
            // selected Restore-source restricting SID (modes 3-6), or all
            // four as a composition control (mode 7). The API input remains
            // the exact, unchanged SCM Restore source token.
            const auto source_restriction_buffer =
                TokenBuffer(source_token, TokenRestrictedSids);
            if (source_restriction_buffer.size() < offsetof(TOKEN_GROUPS, Groups))
                return ERROR_INVALID_DATA;
            const auto* source_restrictions =
                reinterpret_cast<const TOKEN_GROUPS*>(source_restriction_buffer.data());
            if (source_restrictions->GroupCount != 4 ||
                source_restrictions->GroupCount >
                    (source_restriction_buffer.size() - offsetof(TOKEN_GROUPS, Groups)) /
                        sizeof(SID_AND_ATTRIBUTES))
                return ERROR_INVALID_DATA;
            const size_t first = impersonation_mode == 7UL
                ? 0U : static_cast<size_t>(impersonation_mode - 3UL);
            const size_t count = impersonation_mode == 7UL
                ? 4U : 1U;
            std::vector<SID_AND_ATTRIBUTES> selected_restrictions;
            std::vector<std::wstring> expected_selected_sids;
            selected_restrictions.reserve(count);
            expected_selected_sids.reserve(count);
            for (size_t i = first; i < first + count; ++i) {
                selected_restrictions.push_back(source_restrictions->Groups[i]);
                // CreateRestrictedToken requires Attributes == 0 for every
                // SidsToRestrict entry. TokenRestrictedSids reports the
                // source token's runtime attributes (0x7 here), which must
                // not be copied into this API input structure.
                selected_restrictions.back().Attributes = 0;
                expected_selected_sids.push_back(
                    SidText(source_restrictions->Groups[i].Sid));
            }
            HANDLE restricted_primary_raw = nullptr;
            SetLastError(ERROR_SUCCESS);
            const BOOL restricted_token_created = CreateRestrictedToken(
                caller_token.value, 0, 0, nullptr, 0, nullptr,
                static_cast<DWORD>(selected_restrictions.size()),
                selected_restrictions.data(), &restricted_primary_raw);
            const DWORD restricted_token_error = restricted_token_created
                ? ERROR_SUCCESS : GetLastError();
            if (!restricted_token_created) {
                // 0x41000 + the captured Win32 error identifies the exact
                // CreateRestrictedToken failure without collapsing it into
                // the generic stage marker used by the earlier probe.
                return 0x41000UL + restricted_token_error;
            }
            Handle restricted_primary;
            restricted_primary.value = restricted_primary_raw;
            std::vector<std::wstring> actual_selected_sids;
            try {
                actual_selected_sids =
                    TokenSidList(restricted_primary.value, TokenRestrictedSids);
                if (_wcsicmp(TokenUserSid(restricted_primary.value).c_str(),
                        L"S-1-5-19") != 0 ||
                    actual_selected_sids.size() != expected_selected_sids.size())
                    return 0x40002UL;
                for (const auto& sid : expected_selected_sids) {
                    if (!Contains(actual_selected_sids, sid))
                        return 0x40003UL;
                }
            } catch (...) {
                return 0x40004UL;
            }
            try {
                Check(DuplicateTokenEx(restricted_primary.value,
                    TOKEN_QUERY | TOKEN_IMPERSONATE,
                    nullptr, SecurityImpersonation, TokenImpersonation,
                    &source_impersonation_token.value),
                    "DuplicateTokenEx(LocalService thread impersonation SID subset)");
            } catch (...) {
                return 0x40005UL;
            }
        }
        if (impersonation_mode != 0UL) {
            try {
                Check(SetThreadToken(nullptr, source_impersonation_token.value),
                    "SetThreadToken(LocalService controlled impersonation token)");
            } catch (...) {
                return 0x40006UL;
            }
        }

        HANDLE appcontainer_raw = nullptr;
        SetLastError(ERROR_SUCCESS);
        const BOOL created = create_appcontainer_token(
            source_token, &security, &appcontainer_raw);
        const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
        if (impersonation_mode != 0UL && !RevertToSelf())
            return ERROR_GEN_FAILURE;
        Handle appcontainer_token;
        appcontainer_token.value = appcontainer_raw;
        if (!created) {
            // 0x10000-0x1FFFF identifies a reached API call that failed.
            return 0x10000UL + create_error;
        }

        // A successful BOOL alone is not enough: verify the returned token is
        // actually an AppContainer token for the requested package identity.
        DWORD is_appcontainer = 0;
        DWORD appcontainer_flag_bytes = 0;
        if (!appcontainer_token.value ||
            !GetTokenInformation(appcontainer_token.value, TokenIsAppContainer,
                &is_appcontainer, sizeof(is_appcontainer),
                &appcontainer_flag_bytes) ||
            appcontainer_flag_bytes != sizeof(is_appcontainer) ||
            is_appcontainer != 1)
            return 0x30000UL + (GetLastError() ? GetLastError() : ERROR_INVALID_DATA);

        const auto appcontainer_information =
            TokenBuffer(appcontainer_token.value, TokenAppContainerSid);
        if (appcontainer_information.size() < sizeof(TOKEN_APPCONTAINER_INFORMATION))
            return 0x30000UL + ERROR_INVALID_DATA;
        const auto* appcontainer_sid_information =
            reinterpret_cast<const TOKEN_APPCONTAINER_INFORMATION*>(
                appcontainer_information.data());
        if (!appcontainer_sid_information->TokenAppContainer ||
            !EqualSid(appcontainer_sid_information->TokenAppContainer,
                package_sid.value))
            return 0x30000UL + ERROR_INVALID_SID;

        TOKEN_TYPE appcontainer_type = TokenImpersonation;
        DWORD appcontainer_type_bytes = 0;
        if (!GetTokenInformation(appcontainer_token.value, TokenType,
                &appcontainer_type, sizeof(appcontainer_type),
                &appcontainer_type_bytes) ||
            appcontainer_type_bytes != sizeof(appcontainer_type) ||
            appcontainer_type != TokenPrimary)
            return 0x30000UL + (GetLastError() ? GetLastError() : ERROR_BAD_TOKEN_TYPE);

        // The exact Restore-source control must preserve the service
        // identity and source restrictions, and produce the same low-integrity,
        // capability-free AppContainer shape required by the worker verifier.
        if (source_handle_value) {
            if (_wcsicmp(TokenUserSid(appcontainer_token.value).c_str(),
                    L"S-1-5-19") != 0)
                return 0x30000UL + 1001UL; // validation stage 1: LocalService identity

            const auto output_restricted =
                TokenSidList(appcontainer_token.value, TokenRestrictedSids);
            if (output_restricted.empty())
                return 0x30000UL + 1002UL; // validation stage 2: restricting SID list is nonempty
            const auto source_restricted =
                TokenSidList(source_token, TokenRestrictedSids);
            for (const auto& sid : source_restricted) {
                if (!Contains(output_restricted, sid))
                    return 0x30000UL + 1003UL; // validation stage 3: source restrictions preserved
            }

            const auto output_groups =
                TokenSidList(appcontainer_token.value, TokenGroups);
            if (!Contains(output_groups, g_service_sid)) {
                const auto output_restricted_for_service =
                    TokenSidList(appcontainer_token.value, TokenRestrictedSids);
                const auto output_capabilities_for_service =
                    TokenSidList(appcontainer_token.value, TokenCapabilities);
                // Distinguish whether Windows moved the service SID into another
                // token SID collection or omitted it from the returned token.
                if (Contains(output_restricted_for_service, g_service_sid))
                    return 0x30000UL + 1009UL; // service SID is restricting-only
                if (Contains(output_capabilities_for_service, g_service_sid))
                    return 0x30000UL + 1010UL; // service SID is capability-only
                return 0x30000UL + 1011UL; // service SID absent from all three collections
            }
            if (!TokenSidList(appcontainer_token.value, TokenCapabilities).empty())
                return 0x30000UL + 1005UL; // validation stage 5: no unexpected capabilities

            const auto integrity =
                TokenBuffer(appcontainer_token.value, TokenIntegrityLevel);
            if (integrity.size() < sizeof(TOKEN_MANDATORY_LABEL))
                return 0x30000UL + 1006UL; // validation stage 6: integrity label present
            const auto* mandatory =
                reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(integrity.data());
            if (!mandatory->Label.Sid || !IsValidSid(mandatory->Label.Sid))
                return 0x30000UL + 1007UL; // validation stage 7: integrity SID valid
            const UCHAR* integrity_count =
                GetSidSubAuthorityCount(mandatory->Label.Sid);
            if (!integrity_count || *integrity_count == 0 ||
                *GetSidSubAuthority(mandatory->Label.Sid,
                    *integrity_count - 1) != SECURITY_MANDATORY_LOW_RID)
                return 0x30000UL + 1008UL; // validation stage 8: low integrity

            DWORD ui_access = 1, virtualization = 1, returned = 0;
            if (!GetTokenInformation(appcontainer_token.value, TokenUIAccess,
                    &ui_access, sizeof(ui_access), &returned) ||
                returned != sizeof(ui_access) || ui_access != 0)
                return 0x30000UL + (GetLastError() ? GetLastError() : ERROR_ACCESS_DENIED);
            if (!GetTokenInformation(appcontainer_token.value,
                    TokenVirtualizationEnabled, &virtualization,
                    sizeof(virtualization), &returned) ||
                returned != sizeof(virtualization) || virtualization != 0)
                return 0x30000UL + (GetLastError() ? GetLastError() : ERROR_ACCESS_DENIED);
        }

        // 0x20000 means the API succeeded and its returned token passed
        // AppContainer, package-SID, primary-token and (for the exact Restore
        // source) identity, restrictions, integrity and capability checks.
        // 0x30000-0x3FFFF means API succeeded but output validation failed.
        return 0x20000UL;
    } catch (...) {
        return ERROR_GEN_FAILURE;
    }
}

void WINAPI ServiceMain(DWORD, LPWSTR*) {
    g_status_handle = RegisterServiceCtrlHandlerExW(g_service_name.c_str(),
        [](DWORD, DWORD, LPVOID, LPVOID) -> DWORD { return NO_ERROR; }, nullptr);
    if (!g_status_handle) return;
    SERVICE_STATUS status{};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = SERVICE_START_PENDING;
    status.dwWaitHint = 5000;
    SetServiceStatus(g_status_handle, &status);
    status.dwCurrentState = SERVICE_RUNNING;
    status.dwControlsAccepted = 0;
    SetServiceStatus(g_status_handle, &status);
    DWORD exit_code = NO_ERROR;
    try {
        RunBroker();
    } catch (const std::exception& error) {
        try { AppendReport(L"system-broker=failed;detail=" + Widen(error.what())); } catch (...) {}
        exit_code = ERROR_SERVICE_SPECIFIC_ERROR;
    } catch (...) {
        try { AppendReport(L"system-broker=failed;detail=unknown-exception"); } catch (...) {}
        exit_code = ERROR_SERVICE_SPECIFIC_ERROR;
    }
    status.dwCurrentState = SERVICE_STOPPED;
    status.dwWin32ExitCode = exit_code;
    status.dwServiceSpecificExitCode = exit_code == ERROR_SERVICE_SPECIFIC_ERROR ? 1 : 0;
    status.dwControlsAccepted = 0;
    SetServiceStatus(g_status_handle, &status);
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 8 && std::wstring(argv[1]) == L"--primary-caller-token-child")
        return static_cast<int>(RunPrimaryCallerTokenChild(
            argv[2], argv[3], argv[4], argv[5], argv[6], argv[7]));
    if (argc != 13 || std::wstring(argv[1]) != L"--service") return 2;
    g_service_name = argv[2];
    g_report_path = argv[3];
    g_package_sid = argv[4];
    g_service_sid = argv[5];
    g_fixture_path = argv[6];
    g_staging_root = argv[7];
    g_marker_path = argv[8];
    g_desktop_path = argv[9];
    g_source_service_name = argv[10];
    g_worker_path = argv[11];
    g_bootstrap_token_service_name = argv[12];
    if (g_service_name.empty() || g_report_path.empty() ||
        g_source_service_name.empty() || g_package_sid.empty() ||
        g_service_sid.empty() || g_fixture_path.empty() ||
        g_staging_root.empty() || g_marker_path.empty() || g_desktop_path.empty() ||
        g_bootstrap_token_service_name.empty())
        return 2;
    // Acquire the report file while running as SYSTEM, before any caller
    // impersonation. AppendReport reuses this handle throughout ServiceMain.
    g_report_stream.open(std::filesystem::path(g_report_path), std::ios::app);
    if (!g_report_stream)
        throw std::runtime_error("cannot initialize SYSTEM broker report stream");
    const DWORD worker_attributes = GetFileAttributesW(g_worker_path.c_str());
    if (worker_attributes == INVALID_FILE_ATTRIBUTES || (worker_attributes & FILE_ATTRIBUTE_DIRECTORY))
        throw std::runtime_error("staged Rust Restore Worker executable is missing or is not a regular file;win32=" + std::to_string(GetLastError()));
    AppendReport(L"system-broker-worker-artifact=validated;exists=1;staged=1;stdio-protocol=1");
    AppendReport(L"system-broker-startup-arguments=service-configured;no-client-pid-or-token-handle");
    SERVICE_TABLE_ENTRYW table[] = {
        { const_cast<LPWSTR>(g_service_name.c_str()), ServiceMain },
        { nullptr, nullptr }
    };
    if (!StartServiceCtrlDispatcherW(table)) return static_cast<int>(GetLastError());
    return 0;
}
