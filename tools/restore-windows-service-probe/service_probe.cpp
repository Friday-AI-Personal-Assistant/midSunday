// Disposable Windows SCM/service-token proof for midSunday Restore.
// This executable is both the test harness and the temporary LocalService binary.
// It is test-only: it does not expose a production broker or accept Restore requests.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <winsvc.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <filesystem>
#include <userenv.h>
#pragma comment(lib, "Userenv.lib")

static std::wstring g_service_name;
static std::wstring g_report_path;
static std::wstring g_staging_path;
static SERVICE_STATUS_HANDLE g_status_handle = nullptr;
static HANDLE g_stop_event = nullptr;

static void Check(BOOL ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string(what) + " failed with Win32 error " + std::to_string(GetLastError()));
}
static void EnablePrivilege(const wchar_t* name) {
    HANDLE token = nullptr;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, &token),
        "OpenProcessToken(privilege adjustment)");
    LUID luid{};
    const BOOL looked_up = LookupPrivilegeValueW(nullptr, name, &luid);
    const DWORD lookup_error = GetLastError();
    if (!looked_up) {
        CloseHandle(token);
        throw std::runtime_error("LookupPrivilegeValueW failed with Win32 error " + std::to_string(lookup_error));
    }
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Luid = luid;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    SetLastError(ERROR_SUCCESS);
    const BOOL adjusted = AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges), nullptr, nullptr);
    const DWORD adjust_error = GetLastError();
    CloseHandle(token);
    if (!adjusted || adjust_error != ERROR_SUCCESS)
        throw std::runtime_error("Enabling required process-creation privilege failed with Win32 error " + std::to_string(adjust_error));
}
static void EnableRestorePrivilege() {
    HANDLE token = nullptr;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, &token),
        "OpenProcessToken(SeRestorePrivilege)");
    LUID luid{};
    const BOOL looked_up = LookupPrivilegeValueW(nullptr, SE_RESTORE_NAME, &luid);
    const DWORD lookup_error = GetLastError();
    if (!looked_up) {
        CloseHandle(token);
        throw std::runtime_error("LookupPrivilegeValueW(SeRestorePrivilege) failed with Win32 error " + std::to_string(lookup_error));
    }
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Luid = luid;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    SetLastError(ERROR_SUCCESS);
    const BOOL adjusted = AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges), nullptr, nullptr);
    const DWORD adjust_error = GetLastError();
    CloseHandle(token);
    if (!adjusted || adjust_error != ERROR_SUCCESS)
        throw std::runtime_error("Enabling SeRestorePrivilege failed with Win32 error " + std::to_string(adjust_error));
}
static std::wstring Quote(const std::wstring& value) {
    std::wstring out = L"\"";
    for (wchar_t c : value) { if (c == L'\"') out += L'\\'; out += c; }
    return out + L"\"";
}
static std::wstring SidText(PSID sid) {
    LPWSTR text = nullptr;
    Check(ConvertSidToStringSidW(sid, &text), "ConvertSidToStringSidW");
    std::wstring result(text);
    LocalFree(text);
    return result;
}
static std::wstring LookupServiceSid(const std::wstring& name) {
    const std::wstring account = L"NT SERVICE\\" + name;
    DWORD sid_bytes = 0, domain_chars = 0;
    SID_NAME_USE use{};
    LookupAccountNameW(nullptr, account.c_str(), nullptr, &sid_bytes, nullptr, &domain_chars, &use);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || sid_bytes == 0) throw std::runtime_error("LookupAccountNameW sizing failed for service SID");
    std::vector<BYTE> sid(sid_bytes);
    std::vector<wchar_t> domain(domain_chars ? domain_chars : 1);
    Check(LookupAccountNameW(nullptr, account.c_str(), sid.data(), &sid_bytes, domain.data(), &domain_chars, &use), "LookupAccountNameW");
    return SidText(sid.data());
}
static std::vector<BYTE> TokenBuffer(HANDLE token, TOKEN_INFORMATION_CLASS kind) {
    DWORD needed = 0;
    GetTokenInformation(token, kind, nullptr, 0, &needed);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed == 0) throw std::runtime_error("GetTokenInformation sizing failed");
    std::vector<BYTE> buffer(needed);
    Check(GetTokenInformation(token, kind, buffer.data(), needed, &needed), "GetTokenInformation");
    return buffer;
}
static std::wstring TokenUserSid(HANDLE token) {
    auto buffer = TokenBuffer(token, TokenUser);
    return SidText(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid);
}
static std::vector<std::wstring> TokenSidList(HANDLE token, TOKEN_INFORMATION_CLASS kind) {
    auto buffer = TokenBuffer(token, kind);
    std::vector<std::wstring> result;
    if (kind == TokenGroups) {
        auto groups = reinterpret_cast<TOKEN_GROUPS*>(buffer.data());
        for (DWORD i = 0; i < groups->GroupCount; ++i) result.push_back(SidText(groups->Groups[i].Sid));
    } else {
        auto groups = reinterpret_cast<TOKEN_GROUPS*>(buffer.data());
        for (DWORD i = 0; i < groups->GroupCount; ++i) result.push_back(SidText(groups->Groups[i].Sid));
    }
    return result;
}
static void WriteIdentityReport() {
    const std::wstring marker = g_staging_path + L"\\service-marker.txt";
    HANDLE marker_file = CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(marker_file != INVALID_HANDLE_VALUE, "service CreateFileW(staging marker)");
    const char marker_text[] = "midSunday restricted service staging proof";
    DWORD marker_written = 0;
    const BOOL marker_write_ok = WriteFile(marker_file, marker_text, static_cast<DWORD>(sizeof(marker_text) - 1), &marker_written, nullptr);
    CloseHandle(marker_file);
    Check(marker_write_ok && marker_written == sizeof(marker_text) - 1, "service WriteFile(staging marker)");
    marker_file = CreateFileW(marker.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(marker_file != INVALID_HANDLE_VALUE, "service reopen staging marker");
    char marker_read[96]{};
    DWORD marker_read_bytes = 0;
    const BOOL marker_read_ok = ReadFile(marker_file, marker_read, sizeof(marker_read), &marker_read_bytes, nullptr);
    CloseHandle(marker_file);
    Check(marker_read_ok && marker_read_bytes == sizeof(marker_text) - 1 &&
        std::string(marker_read, marker_read_bytes) == marker_text, "service verify staging marker");
    HANDLE token = nullptr;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token), "OpenProcessToken");
    const auto user = TokenUserSid(token);
    const auto groups = TokenSidList(token, TokenGroups);
    const auto restricted = TokenSidList(token, TokenRestrictedSids);
    CloseHandle(token);

    std::wofstream out(std::filesystem::path(g_report_path), std::ios::trunc);
    if (!out) throw std::runtime_error("cannot create service identity report");
    out << L"user=" << user << L"\n";
    out << L"staging=created-read\n";
    for (const auto& sid : groups) out << L"group=" << sid << L"\n";
    for (const auto& sid : restricted) out << L"restricted=" << sid << L"\n";
    out.flush();
    if (!out) throw std::runtime_error("cannot flush service identity report");
}
static void ReportStatus(DWORD state, DWORD error = NO_ERROR, DWORD hint = 0) {
    if (!g_status_handle) return;
    SERVICE_STATUS status{};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = state;
    status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0;
    status.dwWin32ExitCode = error;
    status.dwWaitHint = hint;
    SetServiceStatus(g_status_handle, &status);
}
static DWORD WINAPI ControlHandler(DWORD control, DWORD, LPVOID, LPVOID) {
    if (control == SERVICE_CONTROL_STOP) {
        ReportStatus(SERVICE_STOP_PENDING, NO_ERROR, 5000);
        if (g_stop_event) SetEvent(g_stop_event);
    }
    return NO_ERROR;
}
static void WINAPI ServiceMain(DWORD, LPWSTR*) {
    g_status_handle = RegisterServiceCtrlHandlerExW(g_service_name.c_str(), ControlHandler, nullptr);
    if (!g_status_handle) return;
    ReportStatus(SERVICE_START_PENDING, NO_ERROR, 10000);
    g_stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_stop_event) { ReportStatus(SERVICE_STOPPED, GetLastError()); return; }
    try {
        WriteIdentityReport();
        ReportStatus(SERVICE_RUNNING);
        WaitForSingleObject(g_stop_event, 60000);
        const std::wstring marker = g_staging_path + L"\\service-marker.txt";
        if (!DeleteFileW(marker.c_str())) throw std::runtime_error("service could not delete its staging marker");
        std::wofstream out(std::filesystem::path(g_report_path), std::ios::app);
        out << L"staging=deleted\n";
        out.flush();
        if (!out) throw std::runtime_error("service could not record staging marker cleanup");
        ReportStatus(SERVICE_STOPPED);
    } catch (...) {
        ReportStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
    }
    CloseHandle(g_stop_event);
    g_stop_event = nullptr;
}
static int RunService() {
    SERVICE_TABLE_ENTRYW table[] = {
        { const_cast<LPWSTR>(g_service_name.c_str()), ServiceMain },
        { nullptr, nullptr }
    };
    if (!StartServiceCtrlDispatcherW(table)) return static_cast<int>(GetLastError());
    return 0;
}

struct ServiceCleanup {
    SC_HANDLE manager = nullptr;
    SC_HANDLE service = nullptr;
    std::wstring report;
    std::wstring report_directory;
    std::wstring staging_parent;
    std::wstring staging_root;
    std::wstring peer_fixture;
    std::wstring peer_progress;
    ~ServiceCleanup() {
        if (service) {
            SERVICE_STATUS status{};
            if (ControlService(service, SERVICE_CONTROL_STOP, &status)) {
                for (int i = 0; i < 100; ++i) {
                    if (!QueryServiceStatus(service, &status) || status.dwCurrentState == SERVICE_STOPPED) break;
                    Sleep(100);
                }
            }
            DeleteService(service);
            CloseServiceHandle(service);
        }
        if (manager) CloseServiceHandle(manager);
        if (!report.empty()) { std::error_code ec; std::filesystem::remove(report, ec); }
        if (!report_directory.empty()) { std::error_code ec; std::filesystem::remove(report_directory, ec); }
        if (!staging_root.empty()) { std::error_code ec; std::filesystem::remove_all(staging_root, ec); }
        if (!staging_parent.empty()) { std::error_code ec; std::filesystem::remove_all(staging_parent, ec); }
        if (!peer_fixture.empty()) { std::error_code ec; std::filesystem::remove(peer_fixture, ec); }
        if (!peer_progress.empty()) { std::error_code ec; std::filesystem::remove(peer_progress, ec); }
    }
};
static std::wstring ReadFile(const std::wstring& path) {
    std::wifstream in{std::filesystem::path(path)};
    std::wstringstream contents;
    contents << in.rdbuf();
    return contents.str();
}
static bool Contains(const std::vector<std::wstring>& values, const std::wstring& wanted) {
    for (const auto& value : values) if (_wcsicmp(value.c_str(), wanted.c_str()) == 0) return true;
    return false;
}
static std::string DescribeDirectoryAcl(const std::wstring& path) {
    PSID owner = nullptr;
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD result = GetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &dacl, nullptr, &descriptor);
    if (result != ERROR_SUCCESS)
        return "GetNamedSecurityInfoW error=" + std::to_string(result);
    std::ostringstream out;
    if (owner) {
        const auto owner_sid = SidText(owner);
        out << "owner=" << std::string(owner_sid.begin(), owner_sid.end());
    }
    if (!dacl) out << " dacl=<null>";
    else {
        for (DWORD i = 0; i < dacl->AceCount; ++i) {
            void* raw = nullptr;
            if (!GetAce(dacl, i, &raw)) continue;
            auto header = static_cast<ACE_HEADER*>(raw);
            if (header->AceType == ACCESS_ALLOWED_ACE_TYPE) {
                auto ace = static_cast<ACCESS_ALLOWED_ACE*>(raw);
                const auto sid = SidText(&ace->SidStart);
                out << " allow(" << std::string(sid.begin(), sid.end()) << ",0x"
                    << std::hex << ace->Mask << std::dec << ")";
            } else if (header->AceType == ACCESS_DENIED_ACE_TYPE) {
                auto ace = static_cast<ACCESS_DENIED_ACE*>(raw);
                const auto sid = SidText(&ace->SidStart);
                out << " deny(" << std::string(sid.begin(), sid.end()) << ",0x"
                    << std::hex << ace->Mask << std::dec << ")";
            } else out << " ace-type=" << static_cast<unsigned>(header->AceType);
        }
    }
    if (descriptor) LocalFree(descriptor);
    return out.str();
}
static void CreateProtectedDirectory(const std::wstring& path, const std::wstring& service_sid, bool allow_peer_traverse) {
    std::wstring sddl = L"O:LSD:P(A;OICI;FA;;;" + service_sid +
        L")(A;OICI;FA;;;SY)";
    if (allow_peer_traverse) sddl += L"(A;OICI;0x001200A9;;;AU)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(staging ACL)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    attributes.bInheritHandle = FALSE;
    const BOOL created = CreateDirectoryW(path.c_str(), &attributes);
    const DWORD error = GetLastError();
    LocalFree(descriptor);
    if (!created) throw std::runtime_error("CreateDirectoryW(protected staging directory) failed with Win32 error " + std::to_string(error));
}
static void VerifyProtectedDirectory(const std::wstring& path, const std::wstring& service_sid, bool allow_peer_traverse) {
    PSID owner = nullptr;
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const DWORD result = GetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &dacl, nullptr, &descriptor);
    if (result != ERROR_SUCCESS) throw std::runtime_error("GetNamedSecurityInfoW(staging directory) failed with Win32 error " + std::to_string(result));
    SECURITY_DESCRIPTOR_CONTROL control{};
    DWORD revision = 0;
    const BOOL control_ok = GetSecurityDescriptorControl(descriptor, &control, &revision);
    PSID expected_owner = nullptr;
    PSID expected_service = nullptr;
    const BOOL owner_sid_ok = ConvertStringSidToSidW(L"S-1-5-19", &expected_owner);
    const BOOL service_sid_ok = ConvertStringSidToSidW(service_sid.c_str(), &expected_service);
    const bool valid_owner = control_ok && owner_sid_ok && owner && EqualSid(owner, expected_owner);
    const bool protected_dacl = control_ok && (control & SE_DACL_PROTECTED) != 0;
    bool broad_ace = false;
    bool service_ace = false;
    if (dacl) {
        PSID broad_sids[3]{};
        ConvertStringSidToSidW(L"S-1-1-0", &broad_sids[0]);
        ConvertStringSidToSidW(L"S-1-5-11", &broad_sids[1]);
        ConvertStringSidToSidW(L"S-1-5-32-545", &broad_sids[2]);
        for (DWORD i = 0; i < dacl->AceCount; ++i) {
            void* ace = nullptr;
            if (!GetAce(dacl, i, &ace)) continue;
            auto header = static_cast<ACE_HEADER*>(ace);
            if (header->AceType == ACCESS_ALLOWED_ACE_TYPE) {
                auto allowed = static_cast<ACCESS_ALLOWED_ACE*>(ace);
                PSID ace_sid = &allowed->SidStart;
                if (service_sid_ok && expected_service && EqualSid(ace_sid, expected_service)) service_ace = true;
                for (PSID broad : broad_sids) if (broad && EqualSid(ace_sid, broad)) broad_ace = true;
            }
        }
        for (PSID broad : broad_sids) if (broad) LocalFree(broad);
    }
    if (expected_owner) LocalFree(expected_owner);
    if (expected_service) LocalFree(expected_service);
    if (descriptor) LocalFree(descriptor);
    if (!valid_owner || !service_ace || !protected_dacl || !dacl || (!allow_peer_traverse && broad_ace))
        throw std::runtime_error("staging directory owner, protected DACL, or principal allow-list is invalid");
}
static void ExpectDenied(const char* operation, BOOL succeeded, DWORD error) {
    if (succeeded) throw std::runtime_error(std::string("same-user peer unexpectedly succeeded at ") + operation);
    if (error != ERROR_ACCESS_DENIED)
        throw std::runtime_error(std::string("same-user peer ") + operation + " returned " + std::to_string(error) + " instead of ERROR_ACCESS_DENIED");
}
static HANDLE CreatePeerToken(unsigned mode) {
    HANDLE process_token = nullptr;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &process_token), "OpenProcessToken(peer matrix)");
    HANDLE source = process_token;
    HANDLE restricted_token = nullptr;
    if (mode != 0) {
        PSID admin_sid = nullptr;
        SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
        Check(AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
            0, 0, 0, 0, 0, 0, &admin_sid), "AllocateAndInitializeSid(peer Administrators)");
        SID_AND_ATTRIBUTES disabled_admin{admin_sid, 0};
        const bool disable_admin = mode == 1 || mode == 3;
        const bool remove_privileges = mode >= 2;
        PSID authenticated_users_sid = nullptr;
        PSID builtin_users_sid = nullptr;
        std::vector<BYTE> peer_user_buffer;
        std::vector<SID_AND_ATTRIBUTES> restricted_sids;
        if (mode == 4 || mode == 5) {
            Check(ConvertStringSidToSidW(L"S-1-5-11", &authenticated_users_sid),
                "ConvertStringSidToSidW(Authenticated Users restricted SID)");
            restricted_sids.push_back({authenticated_users_sid, 0});
        }
        if (mode == 5 || mode == 6) {
            peer_user_buffer = TokenBuffer(process_token, TokenUser);
            auto peer_user = reinterpret_cast<TOKEN_USER*>(peer_user_buffer.data())->User.Sid;
            restricted_sids.push_back({peer_user, 0});
        }
        if (mode == 6) {
            Check(ConvertStringSidToSidW(L"S-1-5-32-545", &builtin_users_sid),
                "ConvertStringSidToSidW(BUILTIN Users restricted SID)");
            restricted_sids.push_back({builtin_users_sid, 0});
        }
        LUID traverse_luid{};
        Check(LookupPrivilegeValueW(nullptr, SE_CHANGE_NOTIFY_NAME, &traverse_luid),
            "LookupPrivilegeValueW(SeChangeNotifyPrivilege)");
        auto privilege_buffer = TokenBuffer(process_token, TokenPrivileges);
        auto available = reinterpret_cast<TOKEN_PRIVILEGES*>(privilege_buffer.data());
        std::vector<LUID_AND_ATTRIBUTES> delete_privileges;
        if (remove_privileges) {
            for (DWORD i = 0; i < available->PrivilegeCount; ++i) {
                const auto& privilege = available->Privileges[i];
                if (privilege.Luid.LowPart == traverse_luid.LowPart &&
                    privilege.Luid.HighPart == traverse_luid.HighPart) continue;
                delete_privileges.push_back(privilege);
            }
        }
        const BOOL restricted_ok = CreateRestrictedToken(process_token, 0,
            disable_admin ? 1 : 0, disable_admin ? &disabled_admin : nullptr,
            static_cast<DWORD>(delete_privileges.size()),
            delete_privileges.empty() ? nullptr : delete_privileges.data(),
            static_cast<DWORD>(restricted_sids.size()),
            restricted_sids.empty() ? nullptr : restricted_sids.data(), &restricted_token);
        const DWORD restricted_error = GetLastError();
        FreeSid(admin_sid);
        if (authenticated_users_sid) LocalFree(authenticated_users_sid);
        if (builtin_users_sid) LocalFree(builtin_users_sid);
        if (!restricted_ok) {
            CloseHandle(process_token);
            throw std::runtime_error("CreateRestrictedToken(matrix mode " + std::to_string(mode) +
                ") failed with Win32 error " + std::to_string(restricted_error));
        }
        source = restricted_token;
    }
    HANDLE primary = nullptr;
    const DWORD rights = TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT |
        TOKEN_ADJUST_SESSIONID | TOKEN_IMPERSONATE;
    const BOOL duplicate_ok = DuplicateTokenEx(source, rights, nullptr,
        SecurityImpersonation, TokenPrimary, &primary);
    const DWORD duplicate_error = GetLastError();
    if (restricted_token) CloseHandle(restricted_token);
    CloseHandle(process_token);
    if (!duplicate_ok) throw std::runtime_error("DuplicateTokenEx(peer matrix primary) failed with Win32 error " + std::to_string(duplicate_error));
    return primary;
}
static const wchar_t* PeerModeName(unsigned mode) {
    switch (mode) {
        case 0: return L"unmodified same-user token";
        case 1: return L"Administrators group disabled only";
        case 2: return L"privileges removed except SeChangeNotify only";
        case 3: return L"Administrators disabled plus privileges removed";
        case 4: return L"Authenticated-Users-only restricted token with privileges removed";
        case 5: return L"Authenticated Users plus original user SID restricting token";
        default: return L"Authenticated Users, original user, and BUILTIN Users restricting token";
    }
}
static DWORD LaunchRestrictedPeer(const std::wstring& executable, const std::wstring& command, unsigned mode, const std::wstring& progress_path = L"") {
    HANDLE token = CreatePeerToken(mode);
    std::vector<wchar_t> command_buffer(command.begin(), command.end());
    command_buffer.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    // Build an environment block for the exact restricted primary token instead
    // of inheriting the elevated harness environment. Give the child an explicit
    // working directory as well, so loader startup does not depend on ambient
    // process state from the service-proof harness.
    LPVOID environment = nullptr;
    if (!CreateEnvironmentBlock(&environment, token, FALSE)) {
        const DWORD environment_error = GetLastError();
        CloseHandle(token);
        throw std::runtime_error("CreateEnvironmentBlock(restricted peer) failed with Win32 error " + std::to_string(environment_error));
    }
    std::wstring working_directory = std::filesystem::path(executable).parent_path().wstring();
    // CreateProcessAsUserW is the documented primary-token path for a duplicated
    // restricted token. Enable only the quota privilege it requires; do not grant
    // additional rights to the peer token itself.
    EnablePrivilege(SE_INCREASE_QUOTA_NAME);
    const BOOL created = CreateProcessAsUserW(token, executable.c_str(), command_buffer.data(),
        nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
        environment, working_directory.c_str(), &startup, &process);
    const DWORD create_error = GetLastError();
    DestroyEnvironmentBlock(environment);
    CloseHandle(token);
    if (!created) throw std::runtime_error("CreateProcessAsUserW(restricted same-user peer) failed with Win32 error " + std::to_string(create_error));
    CloseHandle(process.hThread);
    const DWORD wait = WaitForSingleObject(process.hProcess, 60000);
    if (wait != WAIT_OBJECT_0) {
        const DWORD wait_error = wait == WAIT_FAILED ? GetLastError() : ERROR_TIMEOUT;
        const std::wstring progress = progress_path.empty() ? L"" : ReadFile(progress_path);
        TerminateProcess(process.hProcess, ERROR_TIMEOUT);
        WaitForSingleObject(process.hProcess, 5000);
        CloseHandle(process.hProcess);
        std::string detail;
        for (wchar_t c : progress) detail += (c <= 0x7f ? static_cast<char>(c) : '?');
        if (detail.empty()) detail = "<no checkpoint recorded>";
        throw std::runtime_error(std::string(wait == WAIT_FAILED ? "waiting for same-user peer failed with Win32 error " : "same-user peer process exceeded 60 seconds; last peer checkpoint: ") +
            (wait == WAIT_FAILED ? std::to_string(wait_error) : detail));
    }
    DWORD exit_code = 1;
    const BOOL exit_ok = GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    if (!exit_ok) throw std::runtime_error("GetExitCodeProcess(peer) failed");
    if (exit_code != 0) {
        const std::wstring progress = progress_path.empty() ? L"" : ReadFile(progress_path);
        std::string detail;
        for (wchar_t c : progress) detail += (c <= 0x7f ? static_cast<char>(c) : '?');
        if (detail.empty()) detail = "<no checkpoint recorded; process failed before peer entry point>";
        std::wcerr << L"DIAGNOSTIC: " << PeerModeName(mode) << L" exited with " << exit_code << L"; " << detail.c_str() << L"\\n";
    }
    return exit_code;
}
static int RunPeerProbe(int argc, wchar_t** argv) {
    if (argc < 9) throw std::runtime_error("peer probe arguments are incomplete");
    const std::wstring root = argv[2], parent = argv[3], program_data = argv[4];
    const std::wstring marker = argv[5], fixture = argv[6], expected_user = argv[7], progress_path = argv[8];
    auto checkpoint = [&](const wchar_t* stage) {
        std::wofstream progress(std::filesystem::path(progress_path), std::ios::app);
        progress << stage << L"\n";
        progress.flush();
        if (!progress) throw std::runtime_error("cannot write peer progress checkpoint");
    };
    checkpoint(L"peer-started");
    HANDLE token = nullptr;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token), "OpenProcessToken(peer)");
    if (_wcsicmp(TokenUserSid(token).c_str(), expected_user.c_str()) != 0)
        throw std::runtime_error("peer process does not have the original interactive user SID");
    PSID admin_sid = nullptr;
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    Check(AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
        0, 0, 0, 0, 0, 0, &admin_sid), "AllocateAndInitializeSid(Administrators)");
    // CheckTokenMembership requires an impersonation token. OpenProcessToken
    // returns this process's primary token, so duplicate it at impersonation
    // level before asking Windows to evaluate the Administrators SID.
    HANDLE membership_token = nullptr;
    const BOOL duplicate_ok = DuplicateToken(token, SecurityImpersonation, &membership_token);
    const DWORD duplicate_error = GetLastError();
    if (!duplicate_ok) {
        FreeSid(admin_sid);
        CloseHandle(token);
        throw std::runtime_error("DuplicateToken(peer membership) failed with Win32 error " + std::to_string(duplicate_error));
    }
    BOOL is_admin = TRUE;
    const BOOL membership_ok = CheckTokenMembership(membership_token, admin_sid, &is_admin);
    const DWORD membership_error = GetLastError();
    CloseHandle(membership_token);
    FreeSid(admin_sid);
    if (!membership_ok) {
        CloseHandle(token);
        throw std::runtime_error("CheckTokenMembership(peer Administrators) failed with Win32 error " + std::to_string(membership_error));
    }
    if (!is_admin) {
        CloseHandle(token);
        throw std::runtime_error("peer token unexpectedly lost the Administrators group; this probe must isolate restricted-SID access checks from group disabling");
    }
    const auto restricted_sids = TokenSidList(token, TokenRestrictedSids);
    if (!Contains(restricted_sids, L"S-1-5-11") ||
        !Contains(restricted_sids, expected_user) ||
        !Contains(restricted_sids, L"S-1-5-32-545")) {
        CloseHandle(token);
        throw std::runtime_error("peer token is missing Authenticated Users, original user, or BUILTIN Users from the restricting SID list");
    }
    checkpoint(L"token-verified");
    HANDLE readable = CreateFileW(fixture.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(readable != INVALID_HANDLE_VALUE, "peer positive-control read");
    CloseHandle(readable);
    WIN32_FIND_DATAW data{};
    HANDLE parent_find = FindFirstFileW((parent + L"\\*").c_str(), &data);
    Check(parent_find != INVALID_HANDLE_VALUE, "peer positive-control parent traversal");
    FindClose(parent_find);
    checkpoint(L"positive-controls-passed");
    HANDLE file = CreateFileW(marker.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ExpectDenied("read staging marker", file != INVALID_HANDLE_VALUE, file != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError());
    checkpoint(L"marker-read-denied");
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    HANDLE find = FindFirstFileW((root + L"\\*").c_str(), &data);
    ExpectDenied("enumerate staging root", find != INVALID_HANDLE_VALUE, find != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError());
    checkpoint(L"root-enumeration-denied");
    if (find != INVALID_HANDLE_VALUE) FindClose(find);
    file = CreateFileW(marker.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ExpectDenied("write staging marker", file != INVALID_HANDLE_VALUE, file != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError());
    checkpoint(L"marker-write-denied");
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    SetLastError(ERROR_SUCCESS);
    const BOOL delete_ok = DeleteFileW(marker.c_str());
    ExpectDenied("delete staging marker", delete_ok, GetLastError());
    checkpoint(L"marker-delete-denied");
    const std::wstring root_child = root + L"\\peer-child";
    SetLastError(ERROR_SUCCESS);
    const BOOL child_ok = CreateDirectoryW(root_child.c_str(), nullptr);
    ExpectDenied("create staging child", child_ok, GetLastError());
    checkpoint(L"child-create-denied");
    ACL empty_acl{};
    Check(InitializeAcl(&empty_acl, sizeof(empty_acl), ACL_REVISION), "InitializeAcl(empty)");
    const DWORD dacl_result = SetNamedSecurityInfoW(const_cast<LPWSTR>(root.c_str()), SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &empty_acl, nullptr);
    ExpectDenied("change staging DACL", dacl_result == ERROR_SUCCESS, dacl_result);
    checkpoint(L"dacl-change-denied");
    auto user_buffer = TokenBuffer(token, TokenUser);
    PSID user_sid = reinterpret_cast<TOKEN_USER*>(user_buffer.data())->User.Sid;
    const DWORD owner_result = SetNamedSecurityInfoW(const_cast<LPWSTR>(root.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION, user_sid, nullptr, nullptr, nullptr);
    ExpectDenied("change staging owner", owner_result == ERROR_SUCCESS, owner_result);
    checkpoint(L"owner-change-denied");
    const std::wstring renamed_root = parent + L"\\peer-renamed-root";
    SetLastError(ERROR_SUCCESS);
    const BOOL rename_ok = MoveFileExW(root.c_str(), renamed_root.c_str(), MOVEFILE_WRITE_THROUGH);
    ExpectDenied("rename staging root", rename_ok, GetLastError());
    checkpoint(L"root-rename-denied");
    const std::wstring parent_child = parent + L"\\peer-child";
    SetLastError(ERROR_SUCCESS);
    const BOOL parent_child_ok = CreateDirectoryW(parent_child.c_str(), nullptr);
    ExpectDenied("create child in protected parent", parent_child_ok, GetLastError());
    checkpoint(L"parent-child-create-denied");
    const std::wstring renamed_parent = parent + L"-peer-renamed";
    SetLastError(ERROR_SUCCESS);
    const BOOL parent_rename_ok = MoveFileExW(parent.c_str(), renamed_parent.c_str(), MOVEFILE_WRITE_THROUGH);
    if (parent_rename_ok) {
        const auto renamed_parent_acl = DescribeDirectoryAcl(renamed_parent);
        const auto program_data_acl = DescribeDirectoryAcl(program_data);
        throw std::runtime_error("same-user peer unexpectedly succeeded at rename protected parent; renamed-parent ACL: " +
            renamed_parent_acl + "; ProgramData ACL: " + program_data_acl);
    }
    ExpectDenied("rename protected parent", parent_rename_ok, GetLastError());
    checkpoint(L"parent-rename-denied");
    const std::wstring program_data_child = program_data + L"\\midSundayPeerMustNotCreate_" + std::to_wstring(GetCurrentProcessId());
    SetLastError(ERROR_SUCCESS);
    const BOOL program_data_ok = CreateDirectoryW(program_data_child.c_str(), nullptr);
    if (program_data_ok) { RemoveDirectoryW(program_data_child.c_str()); throw std::runtime_error("same-user peer unexpectedly created a child in ProgramData"); }
    ExpectDenied("create child in ProgramData parent", FALSE, GetLastError());
    checkpoint(L"programdata-child-create-denied");
    CloseHandle(token);
    checkpoint(L"peer-complete");
    return 0;
}
static int RunPeerDeleteProbe(int argc, wchar_t** argv) {
    if (argc < 4) throw std::runtime_error("peer delete probe arguments are incomplete");
    const std::wstring root = argv[2], expected_user = argv[3];
    HANDLE token = nullptr;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token), "OpenProcessToken(peer delete)");
    if (_wcsicmp(TokenUserSid(token).c_str(), expected_user.c_str()) != 0)
        throw std::runtime_error("delete peer process does not have the original interactive user SID");
    SetLastError(ERROR_SUCCESS);
    const BOOL removed = RemoveDirectoryW(root.c_str());
    ExpectDenied("delete empty staging root", removed, GetLastError());
    CloseHandle(token);
    return 0;
}
static int RunTest(const std::wstring& executable, const std::wstring& minimal_peer) {
    // A no-CRT control distinguishes restricted-token process startup from failures
    // in this harness executable's C/C++ runtime or DLL initialization.
    bool strict_token_started = false;
    bool restricted_sid_token_started = false;
    for (unsigned mode = 0; mode < 7; ++mode) {
        const DWORD control_exit = LaunchRestrictedPeer(minimal_peer, Quote(minimal_peer), mode);
        std::wcout << L"CONTROL: " << PeerModeName(mode) << L" => " << control_exit << L"\\n";
        if (mode == 2 && control_exit == 0) strict_token_started = true;
        if (mode == 6 && control_exit == 0) restricted_sid_token_started = true;
    }
    if (!strict_token_started)
        throw std::runtime_error("no-CRT token matrix completed; privilege-restricted security token still cannot start a process (see CONTROL results)");
    if (!restricted_sid_token_started)
        throw std::runtime_error("no-CRT token matrix completed; Authenticated Users, original-user, and BUILTIN Users restricting token cannot start a process (see CONTROL results)");

    ServiceCleanup cleanup;
    cleanup.manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    Check(cleanup.manager != nullptr, "OpenSCManagerW");
    const std::wstring unique = L"midSundayRestoreProbe_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());
    wchar_t temp[MAX_PATH]{};
    Check(GetTempPathW(MAX_PATH, temp) != 0, "GetTempPathW");
    cleanup.report_directory = std::wstring(temp) + unique;
    Check(CreateDirectoryW(cleanup.report_directory.c_str(), nullptr), "CreateDirectoryW(report directory)");
    cleanup.report = cleanup.report_directory + L"\\identity.txt";
    const std::wstring binary = Quote(executable) + L" --service " + Quote(unique) + L" " + Quote(cleanup.report);
    cleanup.service = CreateServiceW(cleanup.manager, unique.c_str(), unique.c_str(),
        SERVICE_CHANGE_CONFIG | SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP | DELETE,
        SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
        binary.c_str(), nullptr, nullptr, nullptr, L"NT AUTHORITY\\LocalService", nullptr);
    Check(cleanup.service != nullptr, "CreateServiceW(LocalService)");

    SERVICE_SID_INFO sid_info{};
    sid_info.dwServiceSidType = SERVICE_SID_TYPE_RESTRICTED;
    Check(ChangeServiceConfig2W(cleanup.service, SERVICE_CONFIG_SERVICE_SID_INFO, &sid_info), "ChangeServiceConfig2W(restricted service SID)");

    DWORD needed = 0;
    QueryServiceConfig2W(cleanup.service, SERVICE_CONFIG_SERVICE_SID_INFO, nullptr, 0, &needed);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed < sizeof(SERVICE_SID_INFO)) throw std::runtime_error("service SID configuration query sizing failed");
    std::vector<BYTE> config(needed);
    Check(QueryServiceConfig2W(cleanup.service, SERVICE_CONFIG_SERVICE_SID_INFO, config.data(), needed, &needed), "QueryServiceConfig2W");
    auto actual_config = reinterpret_cast<SERVICE_SID_INFO*>(config.data());
    if (actual_config->dwServiceSidType != SERVICE_SID_TYPE_RESTRICTED) throw std::runtime_error("SCM did not retain SERVICE_SID_TYPE_RESTRICTED");

    const std::wstring service_sid = LookupServiceSid(unique);
    wchar_t program_data_buffer[MAX_PATH]{};
    const DWORD program_data_length = GetEnvironmentVariableW(L"ProgramData", program_data_buffer, MAX_PATH);
    if (program_data_length == 0 || program_data_length >= MAX_PATH)
        throw std::runtime_error("ProgramData path is unavailable or truncated");
    const std::wstring program_data(program_data_buffer);
    cleanup.staging_parent = program_data + L"\\midSundayRestoreProbe_" + unique;
    cleanup.staging_root = cleanup.staging_parent + L"\\staging";
    EnableRestorePrivilege();
    CreateProtectedDirectory(cleanup.staging_parent, service_sid, true);
    CreateProtectedDirectory(cleanup.staging_root, service_sid, false);
    VerifyProtectedDirectory(cleanup.staging_parent, service_sid, true);
    VerifyProtectedDirectory(cleanup.staging_root, service_sid, false);
    const std::wstring service_binary = Quote(executable) + L" --service " + Quote(unique) + L" " +
        Quote(cleanup.report) + L" " + Quote(cleanup.staging_root);
    Check(ChangeServiceConfigW(cleanup.service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
        service_binary.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr),
        "ChangeServiceConfigW(staging path)");
    const std::wstring sddl = L"D:P(A;OICI;FA;;;" + service_sid + L")(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr), "ConvertStringSecurityDescriptorToSecurityDescriptorW");
    const BOOL acl_applied = SetFileSecurityW(cleanup.report_directory.c_str(),
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, descriptor);
    LocalFree(descriptor);
    Check(acl_applied, "SetFileSecurityW(report directory)");
    Check(StartServiceW(cleanup.service, 0, nullptr), "StartServiceW");
    std::wstring report;
    for (int i = 0; i < 150; ++i) {
        report = ReadFile(cleanup.report);
        if (report.find(L"user=") != std::wstring::npos) break;
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(cleanup.service, &status)) throw std::runtime_error("QueryServiceStatus failed while waiting for identity report");
        if (status.dwCurrentState == SERVICE_STOPPED) throw std::runtime_error("test service stopped before producing identity report");
        Sleep(100);
    }
    if (report.find(L"user=") == std::wstring::npos || report.find(L"staging=created-read") == std::wstring::npos)
        throw std::runtime_error("timed out waiting for service identity and protected staging marker proof");

    const std::wstring expected_service_sid = service_sid;
    std::wistringstream lines(report);
    std::wstring line, user;
    std::vector<std::wstring> groups, restricted;
    while (std::getline(lines, line)) {
        if (line.rfind(L"user=", 0) == 0) user = line.substr(5);
        else if (line.rfind(L"group=", 0) == 0) groups.push_back(line.substr(6));
        else if (line.rfind(L"restricted=", 0) == 0) restricted.push_back(line.substr(11));
    }
    if (_wcsicmp(user.c_str(), L"S-1-5-19") != 0) throw std::runtime_error("runtime token user is not LocalService (S-1-5-19)");
    if (!Contains(groups, expected_service_sid)) throw std::runtime_error("runtime token does not contain the expected service SID");
    if (!Contains(restricted, expected_service_sid)) throw std::runtime_error("runtime restricted SID list does not contain the service SID");

    cleanup.peer_fixture = std::wstring(temp) + unique + L"-peer-readable.txt";
    {
        std::ofstream fixture(std::filesystem::path(cleanup.peer_fixture), std::ios::binary | std::ios::trunc);
        if (!fixture) throw std::runtime_error("cannot create same-user peer positive-control file");
        fixture << "ordinary same-user access control";
    }
    HANDLE expected_token = nullptr;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &expected_token), "OpenProcessToken(expected user)");
    const std::wstring expected_user = TokenUserSid(expected_token);
    CloseHandle(expected_token);
    // Grant read access to each restricting principal used by mode 6.
    const std::wstring fixture_sddl = L"D:P(A;;GR;;;AU)(A;;GR;;;BU)(A;;GR;;;" + expected_user + L")(A;;GA;;;SY)";
    PSECURITY_DESCRIPTOR fixture_descriptor = nullptr;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        fixture_sddl.c_str(), SDDL_REVISION_1, &fixture_descriptor, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(peer fixture ACL)");
    const BOOL fixture_acl_ok = SetFileSecurityW(cleanup.peer_fixture.c_str(),
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, fixture_descriptor);
    const DWORD fixture_acl_error = GetLastError();
    LocalFree(fixture_descriptor);
    if (!fixture_acl_ok)
        throw std::runtime_error("SetFileSecurityW(peer positive-control ACL) failed with Win32 error " + std::to_string(fixture_acl_error));
    cleanup.peer_progress = std::wstring(temp) + unique + L"-peer-progress.txt";
    const std::wstring peer_command = Quote(executable) + L" --peer " + Quote(cleanup.staging_root) + L" " +
        Quote(cleanup.staging_parent) + L" " + Quote(program_data) + L" " +
        Quote(cleanup.staging_root + L"\\service-marker.txt") + L" " + Quote(cleanup.peer_fixture) + L" " + Quote(expected_user) + L" " + Quote(cleanup.peer_progress);
    const DWORD peer_exit = LaunchRestrictedPeer(executable, peer_command, 6, cleanup.peer_progress);
    if (peer_exit != 0) throw std::runtime_error("restricted same-user peer process failed with exit code " + std::to_string(peer_exit));

    SERVICE_STATUS status{};
    Check(ControlService(cleanup.service, SERVICE_CONTROL_STOP, &status), "ControlService(STOP)");
    bool stopped = false;
    for (int i = 0; i < 100; ++i) {
        Check(QueryServiceStatus(cleanup.service, &status), "QueryServiceStatus(stop wait)");
        if (status.dwCurrentState == SERVICE_STOPPED) { stopped = true; break; }
        Sleep(100);
    }
    if (!stopped) throw std::runtime_error("service did not stop within the bounded 10-second wait");
    report = ReadFile(cleanup.report);
    if (report.find(L"staging=deleted") == std::wstring::npos)
        throw std::runtime_error("service did not prove successful staging marker deletion");
    if (std::filesystem::exists(cleanup.staging_root + L"\\service-marker.txt"))
        throw std::runtime_error("service staging marker remains after service shutdown");
    const std::wstring delete_peer_command = Quote(executable) + L" --peer-delete " +
        Quote(cleanup.staging_root) + L" " + Quote(expected_user);
    const DWORD delete_peer_exit = LaunchRestrictedPeer(executable, delete_peer_command, 6);
    if (delete_peer_exit != 0) throw std::runtime_error("empty-root delete peer failed with exit code " + std::to_string(delete_peer_exit));
    std::wcout << L"PASS: LocalService restricted service SID; LocalService-owned protected ProgramData parent/root with explicit service-SID DACLs; service marker create/read/delete; separate same-user restricted peer positive control and filesystem denials.\n";
    return 0;
}
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc >= 5 && std::wstring(argv[1]) == L"--service") {
            g_service_name = argv[2];
            g_report_path = argv[3];
            g_staging_path = argv[4];
            return RunService();
        }
        if (argc >= 9 && std::wstring(argv[1]) == L"--peer") return RunPeerProbe(argc, argv);
        if (argc >= 4 && std::wstring(argv[1]) == L"--peer-delete") return RunPeerDeleteProbe(argc, argv);
        wchar_t module[MAX_PATH]{};
        DWORD length = GetModuleFileNameW(nullptr, module, MAX_PATH);
        if (!length || length == MAX_PATH) throw std::runtime_error("GetModuleFileNameW failed or path was truncated");
        if (argc < 2) throw std::runtime_error("expected path to the no-CRT restricted-peer control executable");
        return RunTest(module, argv[1]);
    } catch (const std::exception& error) {
        if (argc >= 9 && std::wstring(argv[1]) == L"--peer") {
            // Preserve the child-side failure reason in the progress file because
            // CreateProcessAsUserW does not capture this probe's stderr.
            std::wofstream diagnostic(std::filesystem::path(argv[8]), std::ios::app);
            if (diagnostic) {
                diagnostic << L"peer-error=";
                for (const unsigned char* p = reinterpret_cast<const unsigned char*>(error.what()); *p; ++p)
                    diagnostic << static_cast<wchar_t>(*p);
                diagnostic << L"\n";
                diagnostic.flush();
            }
        }
        std::cerr << "FAIL: " << error.what() << "\n";
        return 1;
    }
}
