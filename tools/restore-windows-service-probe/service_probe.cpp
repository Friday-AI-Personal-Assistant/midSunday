// Disposable Windows SCM/service-token proof for midSunday Restore.
// This executable is both the test harness and the temporary LocalService binary.
// It is test-only: it does not expose a production broker or accept Restore requests.
#define UNICODE
#define _UNICODE
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#include <windows.h>
#include <winternl.h>
#include <aclapi.h>
#include <sddl.h>
#include <winsvc.h>
#include <lm.h>
#include <objbase.h>
#include <string>
#include <cstddef>
#include <cstdint>
#include <atomic>
#include <type_traits>
#include <vector>
#include <algorithm>
#include <climits>
#include <utility>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <filesystem>
#include <userenv.h>
#include <netfw.h>
#include "../restore-native-bridge/include/midsunday_restore_native_bridge.h"
#pragma comment(lib, "Userenv.lib")
#pragma comment(lib, "Netapi32.lib")
#pragma comment(lib, "Ole32.lib")

static std::wstring g_service_name;
static std::wstring g_report_path;
static std::wstring g_staging_path;
static std::wstring g_peer_sid;
static std::wstring g_fixture_path;
static bool g_provision_appcontainer_profile_only = false;
static bool g_prepare_station_dacl_only = false;
static bool g_restore_station_dacl_only = false;
static bool g_hold_localservice_bootstrap_token = false;
// Diagnostic token-composition matrix (see token_matrix.inc). Additive only; 0 = not in matrix mode.
static int g_token_matrix_mode = 0;
static std::wstring g_token_matrix_profile_name;
static void TokenMatrixServiceMain();
static int TokenMatrixOrchestrator(const std::wstring& fixture);
static int TokenMatrixParseMode(const std::wstring& argument);
static std::wstring g_appcontainer_private_root;
static std::wstring g_appcontainer_private_marker;
static std::wstring g_appcontainer_lowbox_marker;
static SERVICE_STATUS_HANDLE g_status_handle = nullptr;
static bool g_system_broker_owner_crash_verified = false;
static void WriteBrokerMarker(const std::wstring& path);

// These helpers are defined later in the translation unit but are used by the
// LocalService AppContainer probe above their definitions.
static bool Contains(const std::vector<std::wstring>& values, const std::wstring& wanted);
static void AppendServiceReport(const std::wstring& line);
static std::wstring ReadFile(const std::wstring& path);
static void ConnectToSystemBrokerPipe();
static BOOL ReportStatus(DWORD state, DWORD error, DWORD hint, DWORD service_specific_error);

struct ServiceStopEvent {
    SRWLOCK lock = SRWLOCK_INIT;
    HANDLE value = nullptr;
    std::atomic<bool> stop_requested{false};

    ServiceStopEvent() = default;
    ServiceStopEvent(const ServiceStopEvent&) = delete;
    ServiceStopEvent& operator=(const ServiceStopEvent&) = delete;

    ~ServiceStopEvent() {
        AcquireSRWLockExclusive(&lock);
        if (value) CloseHandle(value);
        value = nullptr;
        ReleaseSRWLockExclusive(&lock);
    }

    bool Create() {
        HANDLE created = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!created) return false;
        AcquireSRWLockExclusive(&lock);
        if (value) {
            ReleaseSRWLockExclusive(&lock);
            CloseHandle(created);
            SetLastError(ERROR_ALREADY_INITIALIZED);
            return false;
        }
        value = created;
        const BOOL signaled = !stop_requested.load(std::memory_order_acquire) || SetEvent(value);
        const DWORD error = signaled ? ERROR_SUCCESS : GetLastError();
        ReleaseSRWLockExclusive(&lock);
        if (!signaled) SetLastError(error);
        return signaled != FALSE;
    }

    bool Signal() noexcept {
        // Publish the request independently of the handle lock so Create()
        // cannot miss an early STOP. Shared locking also lets SetEvent wake a
        // thread that is currently waiting while preventing concurrent close.
        stop_requested.store(true, std::memory_order_release);
        AcquireSRWLockShared(&lock);
        const BOOL signaled = value ? SetEvent(value) : TRUE;
        const DWORD error = GetLastError();
        ReleaseSRWLockShared(&lock);
        if (!signaled) SetLastError(error);
        return signaled != FALSE;
    }

    DWORD Wait(DWORD timeout) {
        AcquireSRWLockShared(&lock);
        if (!value) {
            ReleaseSRWLockShared(&lock);
            throw std::runtime_error("service stop event is not initialized");
        }
        const DWORD result = WaitForSingleObject(value, timeout);
        const DWORD error = GetLastError();
        ReleaseSRWLockShared(&lock);
        if (result == WAIT_FAILED)
            throw std::runtime_error("WaitForSingleObject(service stop event) failed with Win32 error " + std::to_string(error));
        if (result != WAIT_OBJECT_0 && result != WAIT_TIMEOUT)
            throw std::runtime_error("WaitForSingleObject(service stop event) returned unexpected result " + std::to_string(result));
        return result;
    }

    void CloseChecked(const char* label) {
        AcquireSRWLockExclusive(&lock);
        if (!value) {
            ReleaseSRWLockExclusive(&lock);
            return;
        }
        if (!CloseHandle(value)) {
            const DWORD error = GetLastError();
            ReleaseSRWLockExclusive(&lock);
            throw std::runtime_error(std::string(label) + " failed with Win32 error " + std::to_string(error));
        }
        value = nullptr;
        ReleaseSRWLockExclusive(&lock);
    }
};

static ServiceStopEvent g_stop_event;

static void Check(BOOL ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string(what) + " failed with Win32 error " + std::to_string(GetLastError()));
}
static void SecureClear(std::wstring& value) noexcept {
    if (!value.empty())
        SecureZeroMemory(&value[0], value.size() * sizeof(wchar_t));
    value.clear();
}
struct ScopedPipeHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ScopedPipeHandle() = default;
    ScopedPipeHandle(const ScopedPipeHandle&) = delete;
    ScopedPipeHandle& operator=(const ScopedPipeHandle&) = delete;
    ~ScopedPipeHandle() {
        if (value != INVALID_HANDLE_VALUE) CloseHandle(value);
    }
    void CloseChecked(const char* label) {
        if (value == INVALID_HANDLE_VALUE) return;
        if (!CloseHandle(value))
            throw std::runtime_error(std::string(label) + " failed with Win32 error " + std::to_string(GetLastError()));
        value = INVALID_HANDLE_VALUE;
    }
};
struct ScopedFileHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ScopedFileHandle() = default;
    ScopedFileHandle(const ScopedFileHandle&) = delete;
    ScopedFileHandle& operator=(const ScopedFileHandle&) = delete;
    ~ScopedFileHandle() {
        if (value != INVALID_HANDLE_VALUE) CloseHandle(value);
    }
    void CloseChecked(const char* label) {
        if (value == INVALID_HANDLE_VALUE) return;
        if (!CloseHandle(value))
            throw std::runtime_error(std::string(label) + " failed with Win32 error " + std::to_string(GetLastError()));
        value = INVALID_HANDLE_VALUE;
    }
};
struct ScopedFindHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ScopedFindHandle() = default;
    ScopedFindHandle(const ScopedFindHandle&) = delete;
    ScopedFindHandle& operator=(const ScopedFindHandle&) = delete;
    ~ScopedFindHandle() {
        if (value != INVALID_HANDLE_VALUE) FindClose(value);
    }
    void CloseChecked(const char* label) {
        if (value == INVALID_HANDLE_VALUE) return;
        if (!FindClose(value))
            throw std::runtime_error(std::string(label) + " failed with Win32 error " + std::to_string(GetLastError()));
        value = INVALID_HANDLE_VALUE;
    }
};
template <typename T>
struct ScopedLocalAllocation {
    T value = nullptr;
    ScopedLocalAllocation() = default;
    ScopedLocalAllocation(const ScopedLocalAllocation&) = delete;
    ScopedLocalAllocation& operator=(const ScopedLocalAllocation&) = delete;
    ~ScopedLocalAllocation() {
        if (value) LocalFree(value);
    }
    void CloseChecked(const char* label) {
        if (!value) return;
        if (LocalFree(value) != nullptr)
            throw std::runtime_error(std::string(label) + " failed");
        value = nullptr;
    }
};
struct ScopedSidAllocation {
    PSID value = nullptr;
    ScopedSidAllocation() = default;
    ScopedSidAllocation(const ScopedSidAllocation&) = delete;
    ScopedSidAllocation& operator=(const ScopedSidAllocation&) = delete;
    ~ScopedSidAllocation() {
        if (value) FreeSid(value);
    }
    void CloseChecked(const char* label) {
        if (!value) return;
        if (FreeSid(value) != nullptr)
            throw std::runtime_error(std::string(label) + " failed");
        value = nullptr;
    }
};
struct ScopedNetApiBuffer {
    LPBYTE value = nullptr;
    ScopedNetApiBuffer() = default;
    ScopedNetApiBuffer(const ScopedNetApiBuffer&) = delete;
    ScopedNetApiBuffer& operator=(const ScopedNetApiBuffer&) = delete;
    ~ScopedNetApiBuffer() {
        if (value) NetApiBufferFree(value);
    }
    void CloseChecked(const char* label) {
        if (!value) return;
        const NET_API_STATUS status = NetApiBufferFree(value);
        if (status != NERR_Success)
            throw std::runtime_error(std::string(label) + " failed with NetAPI status " + std::to_string(status));
        value = nullptr;
    }
};

struct ScopedTokenHandle {
    HANDLE value = nullptr;
    ScopedTokenHandle() = default;
    ScopedTokenHandle(const ScopedTokenHandle&) = delete;
    ScopedTokenHandle& operator=(const ScopedTokenHandle&) = delete;
    ~ScopedTokenHandle() {
        // Best-effort fallback if checked closure fails or token inspection throws.
        if (value) CloseHandle(value);
    }
    void CloseChecked(const char* label) {
        if (!value) return;
        if (!CloseHandle(value))
            throw std::runtime_error(std::string(label) + " failed with Win32 error " + std::to_string(GetLastError()));
        value = nullptr;
    }
};
struct ScopedLowBoxChild {
    HANDLE process = nullptr;
    HANDLE thread = nullptr;
    HANDLE job = nullptr;
    bool stopped = false;
    ScopedLowBoxChild() = default;
    ScopedLowBoxChild(const ScopedLowBoxChild&) = delete;
    ScopedLowBoxChild& operator=(const ScopedLowBoxChild&) = delete;
    ~ScopedLowBoxChild() noexcept {
        // Kill-on-close is the primary fail-safe if inspection throws while
        // the child is suspended or before the normal completion path.
        if (job) { CloseHandle(job); job = nullptr; }
        if (process && !stopped) {
            (void)TerminateProcess(process, ERROR_PROCESS_ABORTED);
            if (WaitForSingleObject(process, 5000) == WAIT_OBJECT_0) stopped = true;
        }
        if (thread) CloseHandle(thread);
        if (process) CloseHandle(process);
    }
};
struct ScopedServiceHandle {
    SC_HANDLE value = nullptr;
    ScopedServiceHandle() = default;
    ScopedServiceHandle(const ScopedServiceHandle&) = delete;
    ScopedServiceHandle& operator=(const ScopedServiceHandle&) = delete;
    ~ScopedServiceHandle() {
        // Best-effort fallback if checked closure fails or an error path throws.
        if (value) CloseServiceHandle(value);
    }
    void CloseChecked(const char* label) {
        if (!value) return;
        if (!CloseServiceHandle(value))
            throw std::runtime_error(std::string(label) + " failed with Win32 error " + std::to_string(GetLastError()));
        value = nullptr;
    }
};
struct ScopedWindowStationHandle {
    HWINSTA value = nullptr;
    ScopedWindowStationHandle() = default;
    ScopedWindowStationHandle(const ScopedWindowStationHandle&) = delete;
    ScopedWindowStationHandle& operator=(const ScopedWindowStationHandle&) = delete;
    ~ScopedWindowStationHandle() { if (value) CloseWindowStation(value); }
    void CloseChecked(const char* label) {
        if (!value) return;
        if (!CloseWindowStation(value))
            throw std::runtime_error(std::string(label) + " failed with Win32 error " + std::to_string(GetLastError()));
        value = nullptr;
    }
};
struct ScopedDesktopHandle {
    HDESK value = nullptr;
    ScopedDesktopHandle() = default;
    ScopedDesktopHandle(const ScopedDesktopHandle&) = delete;
    ScopedDesktopHandle& operator=(const ScopedDesktopHandle&) = delete;
    ~ScopedDesktopHandle() { if (value) CloseDesktop(value); }
    void CloseChecked(const char* label) {
        if (!value) return;
        if (!CloseDesktop(value))
            throw std::runtime_error(std::string(label) + " failed with Win32 error " + std::to_string(GetLastError()));
        value = nullptr;
    }
};

// Preserve the shared Session 0 station DACL while the disposable AppContainer
// child is attached to its private desktop. The destructor is a fail-safe for
// exceptional exits; the normal path calls RestoreChecked and reports failure.
struct ScopedUserObjectDaclRestore {
    HWINSTA station = nullptr;
    std::vector<BYTE> original_descriptor;
    SECURITY_INFORMATION restore_information = DACL_SECURITY_INFORMATION;
    bool active = false;

    explicit ScopedUserObjectDaclRestore(HWINSTA target) : station(target) {
        if (!station) throw std::runtime_error("window-station DACL restore guard received a null handle");
        SECURITY_INFORMATION requested = DACL_SECURITY_INFORMATION;
        DWORD required = 0;
        SetLastError(ERROR_SUCCESS);
        const BOOL sized = GetUserObjectSecurity(station, &requested, nullptr, 0, &required);
        const DWORD sizing_error = GetLastError();
        if (sized || sizing_error != ERROR_INSUFFICIENT_BUFFER || required == 0)
            throw std::runtime_error("GetUserObjectSecurity(window-station DACL sizing) failed with Win32 error " +
                std::to_string(sizing_error));
        original_descriptor.resize(required);
        Check(GetUserObjectSecurity(station, &requested,
            reinterpret_cast<PSECURITY_DESCRIPTOR>(original_descriptor.data()),
            static_cast<DWORD>(original_descriptor.size()), &required),
            "GetUserObjectSecurity(original Session 0 station DACL)");
        active = true;
    }

    explicit ScopedUserObjectDaclRestore(HWINSTA target, const std::wstring& saved_descriptor_path)
        : station(target) {
        if (!station) throw std::runtime_error("window-station DACL restore guard received a null handle");
        ScopedFileHandle saved;
        saved.value = CreateFileW(saved_descriptor_path.c_str(), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        Check(saved.value != INVALID_HANDLE_VALUE,
            "CreateFileW(saved original Session 0 station descriptor)");
        BY_HANDLE_FILE_INFORMATION information{};
        Check(GetFileInformationByHandle(saved.value, &information),
            "GetFileInformationByHandle(saved station descriptor)");
        if ((information.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) != 0)
            throw std::runtime_error("saved original station descriptor is a reparse point or device");
        LARGE_INTEGER size{};
        Check(GetFileSizeEx(saved.value, &size), "GetFileSizeEx(saved station descriptor)");
        if (size.QuadPart < static_cast<LONGLONG>(sizeof(SECURITY_DESCRIPTOR)) ||
            size.QuadPart > 65536)
            throw std::runtime_error("saved original station descriptor has an invalid size");
        original_descriptor.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        Check(ReadFile(saved.value, original_descriptor.data(),
            static_cast<DWORD>(original_descriptor.size()), &read, nullptr),
            "ReadFile(saved original station descriptor)");
        if (read != original_descriptor.size())
            throw std::runtime_error("saved original station descriptor was truncated");
        saved.CloseChecked("CloseHandle(saved original station descriptor)");
        if (!IsValidSecurityDescriptor(
            reinterpret_cast<PSECURITY_DESCRIPTOR>(original_descriptor.data())))
            throw std::runtime_error("saved original station descriptor is invalid");
        BOOL present = FALSE, defaulted = FALSE;
        PACL dacl = nullptr;
        Check(GetSecurityDescriptorDacl(
            reinterpret_cast<PSECURITY_DESCRIPTOR>(original_descriptor.data()),
            &present, &dacl, &defaulted), "GetSecurityDescriptorDacl(saved original station DACL)");
        if (!present || !dacl)
            throw std::runtime_error("saved original station descriptor has no explicit DACL");
        active = true;
    }

    void PersistOriginalDescriptor(const std::wstring& path) const {
        if (!active || original_descriptor.empty())
            throw std::runtime_error("cannot persist an inactive original station descriptor");
        ScopedFileHandle output;
        output.value = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_WRITE_THROUGH, nullptr);
        Check(output.value != INVALID_HANDLE_VALUE,
            "CreateFileW(persist original Session 0 station descriptor)");
        size_t offset = 0;
        while (offset < original_descriptor.size()) {
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(
                original_descriptor.size() - offset, 1u << 20));
            DWORD written = 0;
            Check(WriteFile(output.value, original_descriptor.data() + offset,
                chunk, &written, nullptr), "WriteFile(original station descriptor)");
            if (written == 0)
                throw std::runtime_error("WriteFile(original station descriptor) made no progress");
            offset += written;
        }
        Check(FlushFileBuffers(output.value), "FlushFileBuffers(original station descriptor)");
        output.CloseChecked("CloseHandle(persisted original station descriptor)");
    }

    void DisarmAfterHandoff() {
        if (!active) throw std::runtime_error("cannot hand off an inactive station DACL restore guard");
        active = false;
    }

    ScopedUserObjectDaclRestore(const ScopedUserObjectDaclRestore&) = delete;
    ScopedUserObjectDaclRestore& operator=(const ScopedUserObjectDaclRestore&) = delete;

    void RestoreChecked() {
        if (!active) return;
        Check(SetUserObjectSecurity(station, &restore_information,
            reinterpret_cast<PSECURITY_DESCRIPTOR>(original_descriptor.data())),
            "SetUserObjectSecurity(restore original Session 0 station DACL)");
        active = false;
    }

    ~ScopedUserObjectDaclRestore() {
        if (active)
            (void)SetUserObjectSecurity(station, &restore_information,
                reinterpret_cast<PSECURITY_DESCRIPTOR>(original_descriptor.data()));
    }
};

static void EnableRestorePrivilege() {
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, &token.value),
        "OpenProcessToken(SeRestorePrivilege)");
    LUID luid{};
    const BOOL looked_up = LookupPrivilegeValueW(nullptr, SE_RESTORE_NAME, &luid);
    const DWORD lookup_error = GetLastError();
    if (!looked_up)
        throw std::runtime_error("LookupPrivilegeValueW(SeRestorePrivilege) failed with Win32 error " + std::to_string(lookup_error));
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Luid = luid;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    SetLastError(ERROR_SUCCESS);
    const BOOL adjusted = AdjustTokenPrivileges(token.value, FALSE, &privileges, sizeof(privileges), nullptr, nullptr);
    const DWORD adjust_error = GetLastError();
    token.CloseChecked("CloseHandle(SeRestorePrivilege token)");
    if (!adjusted || adjust_error != ERROR_SUCCESS)
        throw std::runtime_error("Enabling SeRestorePrivilege failed with Win32 error " + std::to_string(adjust_error));
}
static DWORD GrowPathBufferCapacity(DWORD current) {
    if (current == 0 || current > MAXDWORD / 2)
        throw std::runtime_error("module path buffer capacity cannot be increased safely");
    return current * 2;
}
static std::wstring Quote(const std::wstring& value) {
    std::wstring out = L"\"";
    for (wchar_t c : value) { if (c == L'\"') out += L'\\'; out += c; }
    return out + L"\"";
}
static std::wstring SidText(PSID sid) {
    ScopedLocalAllocation<LPWSTR> text;
    Check(ConvertSidToStringSidW(sid, &text.value), "ConvertSidToStringSidW");
    std::wstring result(text.value);
    text.CloseChecked("LocalFree(SID text)");
    return result;
}
// Forward declarations: LookupServiceSid uses these validators before their definitions below.
static size_t ValidateReturnedBufferLength(size_t capacity, DWORD returned, const char* label);
static PSID ValidateTokenBufferSid(const std::vector<BYTE>& buffer, PSID sid, const char* label,
        size_t minimum_offset = 0);
static std::wstring LookupServiceSid(const std::wstring& name) {
    const std::wstring account = L"NT SERVICE\\" + name;
    DWORD sid_bytes = 0, domain_chars = 0;
    SID_NAME_USE use{};
    LookupAccountNameW(nullptr, account.c_str(), nullptr, &sid_bytes, nullptr, &domain_chars, &use);
    const DWORD sizing_error = GetLastError();
    if (sizing_error != ERROR_INSUFFICIENT_BUFFER || sid_bytes == 0)
        throw std::runtime_error("LookupAccountNameW sizing failed for service SID with Win32 error " + std::to_string(sizing_error));

    std::vector<BYTE> sid(sid_bytes);
    std::vector<wchar_t> domain(domain_chars ? domain_chars : 1);
    DWORD sid_capacity = static_cast<DWORD>(sid.size());
    DWORD domain_capacity = static_cast<DWORD>(domain.size());
    Check(LookupAccountNameW(nullptr, account.c_str(), sid.data(), &sid_capacity,
        domain.data(), &domain_capacity, &use), "LookupAccountNameW");

    sid.resize(ValidateReturnedBufferLength(sid.size(), sid_capacity, "LookupAccountNameW SID"));
    if (domain_capacity > domain.size())
        throw std::runtime_error("LookupAccountNameW returned a domain length larger than its buffer");
    (void)ValidateTokenBufferSid(sid, reinterpret_cast<PSID>(sid.data()), "LookupAccountNameW SID");
    return SidText(reinterpret_cast<PSID>(sid.data()));
}
static size_t ValidateReturnedBufferLength(size_t capacity, DWORD returned, const char* label) {
    if (returned == 0 || static_cast<size_t>(returned) > capacity)
        throw std::runtime_error(std::string(label) + " returned an invalid byte count");
    return static_cast<size_t>(returned);
}
static std::vector<BYTE> TokenBuffer(HANDLE token, TOKEN_INFORMATION_CLASS kind) {
    DWORD needed = 0;
    GetTokenInformation(token, kind, nullptr, 0, &needed);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed == 0)
        throw std::runtime_error("GetTokenInformation sizing failed");
    std::vector<BYTE> buffer(needed);
    DWORD returned = 0;
    Check(GetTokenInformation(token, kind, buffer.data(), static_cast<DWORD>(buffer.size()), &returned),
        "GetTokenInformation");
    buffer.resize(ValidateReturnedBufferLength(buffer.size(), returned, "GetTokenInformation"));
    return buffer;
}
static size_t ValidateTokenSidDeclaredLength(const std::vector<BYTE>& buffer, PSID sid, const char* label) {
    constexpr size_t minimum_sid_size = offsetof(SID, SubAuthority);
    if (!sid || buffer.empty())
        throw std::runtime_error(std::string(label) + " returned a null SID or empty buffer");
    const uintptr_t begin = reinterpret_cast<uintptr_t>(buffer.data());
    if (buffer.size() > UINTPTR_MAX - begin)
        throw std::runtime_error(std::string(label) + " buffer address range overflowed");
    const uintptr_t end = begin + buffer.size();
    const uintptr_t address = reinterpret_cast<uintptr_t>(sid);
    if (address < begin || address > end || end - address < minimum_sid_size)
        throw std::runtime_error(std::string(label) + " SID pointer is outside the returned token buffer");
    if (address % alignof(DWORD) != 0)
        throw std::runtime_error(std::string(label) + " SID pointer is not DWORD-aligned");
    const auto* header = reinterpret_cast<const SID*>(sid);
    if (header->Revision != SID_REVISION)
        throw std::runtime_error(std::string(label) + " SID revision is unsupported");
    if (header->SubAuthorityCount > SID_MAX_SUB_AUTHORITIES)
        throw std::runtime_error(std::string(label) + " SID has too many subauthorities");
    const size_t declared_length = minimum_sid_size +
        static_cast<size_t>(header->SubAuthorityCount) * sizeof(DWORD);
    if (declared_length > end - address)
        throw std::runtime_error(std::string(label) + " declared SID length extends beyond the returned token buffer");
    return declared_length;
}
static PSID ValidateTokenBufferSid(const std::vector<BYTE>& buffer, PSID sid, const char* label,
        size_t minimum_offset) {
    if (minimum_offset > buffer.size())
        throw std::runtime_error(std::string(label) + " token structure metadata exceeds the returned buffer");
    const uintptr_t begin = reinterpret_cast<uintptr_t>(buffer.data());
    if (buffer.size() > UINTPTR_MAX - begin)
        throw std::runtime_error(std::string(label) + " buffer address range overflowed");
    const uintptr_t address = reinterpret_cast<uintptr_t>(sid);
    if (!sid || address < begin + minimum_offset)
        throw std::runtime_error(std::string(label) + " SID pointer overlaps token structure metadata");
    const size_t declared_length = ValidateTokenSidDeclaredLength(buffer, sid, label);
    if (!IsValidSid(sid))
        throw std::runtime_error(std::string(label) + " returned an invalid SID");
    const DWORD sid_bytes = GetLengthSid(sid);
    if (sid_bytes != declared_length)
        throw std::runtime_error(std::string(label) + " SID length disagrees with its validated header");
    return sid;
}
static std::wstring TokenUserSid(HANDLE token) {
    auto buffer = TokenBuffer(token, TokenUser);
    if (buffer.size() < sizeof(TOKEN_USER))
        throw std::runtime_error("GetTokenInformation(TokenUser) returned a truncated structure");
    PSID sid = reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid;
    return SidText(ValidateTokenBufferSid(buffer, sid, "GetTokenInformation(TokenUser)", sizeof(TOKEN_USER)));
}
static DWORD TokenSessionIdValue(HANDLE token) {
    DWORD session_id = 0;
    DWORD returned = 0;
    Check(GetTokenInformation(token, TokenSessionId, &session_id, sizeof(session_id), &returned),
        "GetTokenInformation(TokenSessionId)");
    if (returned != sizeof(session_id))
        throw std::runtime_error("GetTokenInformation(TokenSessionId) returned an unexpected byte count");
    return session_id;
}
static std::vector<std::wstring> ParseTokenSidListBuffer(const std::vector<BYTE>& buffer) {
    const size_t groups_offset = offsetof(TOKEN_GROUPS, Groups);
    if (buffer.size() < groups_offset)
        throw std::runtime_error("GetTokenInformation(token SID list) returned a truncated header");
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data());
    const size_t available_entries = (buffer.size() - groups_offset) / sizeof(SID_AND_ATTRIBUTES);
    if (groups->GroupCount > available_entries)
        throw std::runtime_error("GetTokenInformation(token SID list) returned a truncated group array");
    const size_t sid_payload_offset = groups_offset +
        static_cast<size_t>(groups->GroupCount) * sizeof(SID_AND_ATTRIBUTES);

    // Validate every extent before converting any SID. Distinct entries may
    // contain equal SID values, but their backing byte ranges must not overlap.
    const uintptr_t buffer_begin = reinterpret_cast<uintptr_t>(buffer.data());
    std::vector<PSID> validated_sids;
    std::vector<std::pair<size_t, size_t>> sid_extents;
    validated_sids.reserve(groups->GroupCount);
    sid_extents.reserve(groups->GroupCount);
    for (DWORD i = 0; i < groups->GroupCount; ++i) {
        PSID sid = ValidateTokenBufferSid(buffer, groups->Groups[i].Sid,
            "GetTokenInformation(token SID list)", sid_payload_offset);
        const size_t offset = static_cast<size_t>(
            reinterpret_cast<uintptr_t>(sid) - buffer_begin);
        const size_t length = ValidateTokenSidDeclaredLength(buffer, sid,
            "GetTokenInformation(token SID list)");
        validated_sids.push_back(sid);
        sid_extents.emplace_back(offset, offset + length);
    }
    std::sort(sid_extents.begin(), sid_extents.end());
    for (size_t i = 1; i < sid_extents.size(); ++i) {
        if (sid_extents[i].first < sid_extents[i - 1].second)
            throw std::runtime_error("GetTokenInformation(token SID list) contains overlapping SID payloads");
    }

    std::vector<std::wstring> result;
    result.reserve(validated_sids.size());
    for (PSID sid : validated_sids)
        result.push_back(SidText(sid));
    return result;
}
static std::vector<std::wstring> TokenSidList(HANDLE token, TOKEN_INFORMATION_CLASS kind) {
    if (kind != TokenGroups && kind != TokenRestrictedSids && kind != TokenCapabilities)
        throw std::invalid_argument("TokenSidList supports only token groups, restricted SIDs, and capabilities");
    return ParseTokenSidListBuffer(TokenBuffer(token, kind));
}
static DWORD TokenIntegrityRid(HANDLE token) {
    const auto buffer = TokenBuffer(token, TokenIntegrityLevel);
    if (buffer.size() < sizeof(TOKEN_MANDATORY_LABEL))
        throw std::runtime_error("GetTokenInformation(TokenIntegrityLevel) returned a truncated structure");
    const auto* label = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buffer.data());
    PSID sid = ValidateTokenBufferSid(buffer, label->Label.Sid,
        "GetTokenInformation(TokenIntegrityLevel)", sizeof(TOKEN_MANDATORY_LABEL));
    const UCHAR* count = GetSidSubAuthorityCount(sid);
    if (!count || *count == 0)
        throw std::runtime_error("token integrity SID has no subauthority RID");
    return *GetSidSubAuthority(sid, *count - 1);
}
static TOKEN_TYPE TokenTypeValue(HANDLE token) {
    TOKEN_TYPE type = TokenImpersonation;
    DWORD returned = 0;
    Check(GetTokenInformation(token, TokenType, &type, sizeof(type), &returned),
        "GetTokenInformation(TokenType)");
    if (returned != sizeof(type))
        throw std::runtime_error("GetTokenInformation(TokenType) returned an unexpected byte count");
    return type;
}

static std::wstring FormatTokenSidAttributesForComparison(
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
        PSID sid = ValidateTokenBufferSid(buffer, groups->Groups[i].Sid,
            "token comparison SID list", offset +
                static_cast<size_t>(groups->GroupCount) * sizeof(SID_AND_ATTRIBUTES));
        std::wstringstream entry;
        entry << SidText(sid) << L":0x" << std::hex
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
static std::wstring FormatTokenPrivilegesForComparison(HANDLE token) {
    const auto buffer = TokenBuffer(token, TokenPrivileges);
    if (buffer.size() < sizeof(DWORD))
        throw std::runtime_error("token comparison privilege header is truncated");
    const auto* privileges = reinterpret_cast<const TOKEN_PRIVILEGES*>(buffer.data());
    if (privileges->PrivilegeCount >
        (buffer.size() - sizeof(DWORD)) / sizeof(LUID_AND_ATTRIBUTES))
        throw std::runtime_error("token comparison privilege count exceeds buffer");
    std::vector<std::wstring> entries;
    entries.reserve(privileges->PrivilegeCount);
    for (DWORD i = 0; i < privileges->PrivilegeCount; ++i) {
        std::wstringstream entry;
        entry << privileges->Privileges[i].Luid.HighPart << L":"
              << privileges->Privileges[i].Luid.LowPart << L":0x"
              << std::hex << privileges->Privileges[i].Attributes << std::dec;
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
static bool TryReadTokenComparisonValue(HANDLE token, TOKEN_INFORMATION_CLASS kind,
        T* value, DWORD* error) {
    DWORD returned = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL ok = GetTokenInformation(token, kind, value,
        static_cast<DWORD>(sizeof(T)), &returned);
    *error = ok ? ERROR_SUCCESS : GetLastError();
    return ok && returned == sizeof(T);
}
static std::wstring FormatTokenExtendedMetadata(HANDLE token) {
    TOKEN_ORIGIN origin{};
    TOKEN_ELEVATION_TYPE elevation_type{};
    TOKEN_ELEVATION elevation{};
    DWORD ui_access = 0;
    TOKEN_MANDATORY_POLICY mandatory_policy{};
    DWORD virtualization_allowed = 0;
    DWORD virtualization_enabled = 0;
    const bool has_restrictions = IsTokenRestricted(token) != FALSE;
    DWORD origin_error = 0, elevation_type_error = 0, elevation_error = 0;
    DWORD ui_access_error = 0, mandatory_policy_error = 0;
    DWORD virtualization_allowed_error = 0, virtualization_enabled_error = 0;
    const bool origin_ok = TryReadTokenComparisonValue(token, TokenOrigin, &origin, &origin_error);
    const bool elevation_type_ok = TryReadTokenComparisonValue(token, TokenElevationType, &elevation_type, &elevation_type_error);
    const bool elevation_ok = TryReadTokenComparisonValue(token, TokenElevation, &elevation, &elevation_error);
    const bool ui_access_ok = TryReadTokenComparisonValue(token, TokenUIAccess, &ui_access, &ui_access_error);
    const bool mandatory_policy_ok = TryReadTokenComparisonValue(token, TokenMandatoryPolicy, &mandatory_policy, &mandatory_policy_error);
    const bool virtualization_allowed_ok = TryReadTokenComparisonValue(token, TokenVirtualizationAllowed, &virtualization_allowed, &virtualization_allowed_error);
    const bool virtualization_enabled_ok = TryReadTokenComparisonValue(token, TokenVirtualizationEnabled, &virtualization_enabled, &virtualization_enabled_error);

    std::wstring default_dacl;
    try {
        default_dacl = FormatTokenDefaultDacl(token);
    } catch (const std::exception&) {
        default_dacl = L"unavailable";
    }
    std::wstringstream result;
    result << L"origin=";
    if (origin_ok) result << origin.OriginatingLogonSession.HighPart << L":" << origin.OriginatingLogonSession.LowPart;
    else result << L"unavailable-win32-" << origin_error;
    result << L";default-dacl=" << default_dacl << L";elevation-type=";
    if (elevation_type_ok) result << static_cast<DWORD>(elevation_type);
    else result << L"unavailable-win32-" << elevation_type_error;
    result << L";elevation=";
    if (elevation_ok) result << elevation.TokenIsElevated;
    else result << L"unavailable-win32-" << elevation_error;
    result << L";ui-access=";
    if (ui_access_ok) result << ui_access;
    else result << L"unavailable-win32-" << ui_access_error;
    result << L";mandatory-policy=";
    if (mandatory_policy_ok) result << mandatory_policy.Policy;
    else result << L"unavailable-win32-" << mandatory_policy_error;
    result << L";virtualization-allowed=";
    if (virtualization_allowed_ok) result << virtualization_allowed;
    else result << L"unavailable-win32-" << virtualization_allowed_error;
    result << L";virtualization-enabled=";
    if (virtualization_enabled_ok) result << virtualization_enabled;
    else result << L"unavailable-win32-" << virtualization_enabled_error;
    result << L";has-restrictions=" << (has_restrictions ? 1 : 0);
    return result.str();
}

static std::wstring FormatTokenComparison(HANDLE token, const wchar_t* label) {
    const auto owner_buffer = TokenBuffer(token, TokenOwner);
    if (owner_buffer.size() < sizeof(TOKEN_OWNER))
        throw std::runtime_error("token comparison owner structure is truncated");
    const auto* owner = reinterpret_cast<const TOKEN_OWNER*>(owner_buffer.data());
    const auto owner_sid = SidText(ValidateTokenBufferSid(owner_buffer, owner->Owner,
        "token comparison owner", sizeof(TOKEN_OWNER)));
    const auto primary_buffer = TokenBuffer(token, TokenPrimaryGroup);
    if (primary_buffer.size() < sizeof(TOKEN_PRIMARY_GROUP))
        throw std::runtime_error("token comparison primary-group structure is truncated");
    const auto* primary = reinterpret_cast<const TOKEN_PRIMARY_GROUP*>(primary_buffer.data());
    const auto primary_sid = SidText(ValidateTokenBufferSid(primary_buffer, primary->PrimaryGroup,
        "token comparison primary group", sizeof(TOKEN_PRIMARY_GROUP)));
    const auto statistics_buffer = TokenBuffer(token, TokenStatistics);
    if (statistics_buffer.size() < sizeof(TOKEN_STATISTICS))
        throw std::runtime_error("token comparison statistics structure is truncated");
    const auto* statistics = reinterpret_cast<const TOKEN_STATISTICS*>(statistics_buffer.data());
    const auto auth = statistics->AuthenticationId;
    DWORD is_appcontainer = 0, returned = 0;
    Check(GetTokenInformation(token, TokenIsAppContainer, &is_appcontainer,
        sizeof(is_appcontainer), &returned), "GetTokenInformation(token comparison AppContainer)");
    if (returned != sizeof(is_appcontainer))
        throw std::runtime_error("token comparison AppContainer field has an unexpected size");
    std::wstringstream line;
    line << L"token-comparison-" << label
         << L"=user=" << TokenUserSid(token)
         << L";type=" << (TokenTypeValue(token) == TokenPrimary ? L"primary" : L"impersonation")
         << L";session=" << TokenSessionIdValue(token)
         << L";integrity-rid=" << TokenIntegrityRid(token)
         << L";owner=" << owner_sid
         << L";primary-group=" << primary_sid
         << L";groups=" << FormatTokenSidAttributesForComparison(token, TokenGroups)
         << L";restricting-sids=" << FormatTokenSidAttributesForComparison(token, TokenRestrictedSids)
         << L";capabilities=" << FormatTokenSidAttributesForComparison(token, TokenCapabilities)
         << L";privileges=" << FormatTokenPrivilegesForComparison(token)
         << L";authentication-id=" << auth.HighPart << L":" << auth.LowPart
         << L";appcontainer=" << is_appcontainer
         << L";" << FormatTokenExtendedMetadata(token);
    return line.str();
}

static std::wstring ReadTokenLogonSid(HANDLE token) {
    const auto buffer = TokenBuffer(token, TokenGroups);
    const size_t groups_offset = offsetof(TOKEN_GROUPS, Groups);
    if (buffer.size() < groups_offset)
        throw std::runtime_error("GetTokenInformation(TokenGroups) returned a truncated logon-SID header");
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data());
    const size_t available_entries = (buffer.size() - groups_offset) / sizeof(SID_AND_ATTRIBUTES);
    if (groups->GroupCount > available_entries)
        throw std::runtime_error("GetTokenInformation(TokenGroups) returned a truncated logon-SID array");
    std::wstring result;
    for (DWORD i = 0; i < groups->GroupCount; ++i) {
        if ((groups->Groups[i].Attributes & SE_GROUP_LOGON_ID) != SE_GROUP_LOGON_ID)
            continue;
        PSID sid = ValidateTokenBufferSid(buffer, groups->Groups[i].Sid,
            "GetTokenInformation(TokenGroups logon SID)", groups_offset +
                static_cast<size_t>(groups->GroupCount) * sizeof(SID_AND_ATTRIBUTES));
        if (!result.empty())
            throw std::runtime_error("client token contains more than one logon SID");
        result = SidText(sid);
    }
    if (result.empty())
        throw std::runtime_error("client token has no logon SID");
    return result;
}
static DWORD TokenGroupAttributesForSid(HANDLE token, const std::wstring& expected_sid) {
    const auto buffer = TokenBuffer(token, TokenGroups);
    const size_t groups_offset = offsetof(TOKEN_GROUPS, Groups);
    if (buffer.size() < groups_offset)
        throw std::runtime_error("GetTokenInformation(TokenGroups) returned a truncated header");
    const auto* groups = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data());
    const size_t available_entries = (buffer.size() - groups_offset) / sizeof(SID_AND_ATTRIBUTES);
    if (groups->GroupCount > available_entries)
        throw std::runtime_error("GetTokenInformation(TokenGroups) returned a truncated group array");
    for (DWORD i = 0; i < groups->GroupCount; ++i) {
        PSID sid = ValidateTokenBufferSid(buffer, groups->Groups[i].Sid,
            "GetTokenInformation(TokenGroups)", groups_offset +
                static_cast<size_t>(groups->GroupCount) * sizeof(SID_AND_ATTRIBUTES));
        if (_wcsicmp(SidText(sid).c_str(), expected_sid.c_str()) == 0)
            return groups->Groups[i].Attributes;
    }
    return 0;
}
static void RunTokenSidListContractSelfTest() {
    constexpr size_t sid_header_size = offsetof(SID, SubAuthority);
    std::vector<BYTE> synthetic_sid(sid_header_size + sizeof(DWORD));
    auto* synthetic_header = reinterpret_cast<SID*>(synthetic_sid.data());
    synthetic_header->Revision = SID_REVISION;
    synthetic_header->SubAuthorityCount = 1;
    synthetic_header->SubAuthority[0] = 42;
    if (ValidateTokenSidDeclaredLength(synthetic_sid, synthetic_header,
            "synthetic SID extent self-test") != synthetic_sid.size())
        throw std::runtime_error("synthetic SID extent self-test calculated an incorrect length");
    std::vector<BYTE> truncated_sid(sid_header_size);
    auto* truncated_header = reinterpret_cast<SID*>(truncated_sid.data());
    truncated_header->Revision = SID_REVISION;
    truncated_header->SubAuthorityCount = 1;
    bool truncated_sid_rejected = false;
    try {
        (void)ValidateTokenSidDeclaredLength(truncated_sid, truncated_header,
            "truncated SID extent self-test");
    } catch (const std::runtime_error&) {
        truncated_sid_rejected = true;
    }
    bool external_sid_rejected = false;
    try {
        (void)ValidateTokenSidDeclaredLength(truncated_sid, synthetic_header,
            "external SID extent self-test");
    } catch (const std::runtime_error&) {
        external_sid_rejected = true;
    }
    if (!truncated_sid_rejected || !external_sid_rejected)
        throw std::runtime_error("SID extent self-test accepted a truncated or external SID pointer");
    constexpr size_t groups_offset = offsetof(TOKEN_GROUPS, Groups);
    const size_t sid_offset = groups_offset + sizeof(SID_AND_ATTRIBUTES);
    std::vector<BYTE> valid_groups(sid_offset + sid_header_size + sizeof(DWORD));
    auto* valid_group_header = reinterpret_cast<TOKEN_GROUPS*>(valid_groups.data());
    valid_group_header->GroupCount = 1;
    valid_group_header->Groups[0].Sid = valid_groups.data() + sid_offset;
    auto* valid_group_sid = reinterpret_cast<SID*>(valid_groups.data() + sid_offset);
    valid_group_sid->Revision = SID_REVISION;
    valid_group_sid->SubAuthorityCount = 1;
    valid_group_sid->IdentifierAuthority.Value[5] = 5;
    valid_group_sid->SubAuthority[0] = 42;
    const auto parsed_groups = ParseTokenSidListBuffer(valid_groups);
    if (parsed_groups.size() != 1 || parsed_groups[0] != L"S-1-5-42")
        throw std::runtime_error("synthetic token SID-list self-test rejected a valid group");

    const size_t two_group_payload_offset = groups_offset + 2 * sizeof(SID_AND_ATTRIBUTES);
    const size_t sid_size = sid_header_size + sizeof(DWORD);
    std::vector<BYTE> duplicate_sid_groups(two_group_payload_offset + 2 * sid_size);
    auto* duplicate_header = reinterpret_cast<TOKEN_GROUPS*>(duplicate_sid_groups.data());
    duplicate_header->GroupCount = 2;
    for (size_t i = 0; i < 2; ++i) {
        auto* duplicate_sid = reinterpret_cast<SID*>(
            duplicate_sid_groups.data() + two_group_payload_offset + i * sid_size);
        duplicate_header->Groups[i].Sid = duplicate_sid;
        duplicate_sid->Revision = SID_REVISION;
        duplicate_sid->SubAuthorityCount = 1;
        duplicate_sid->IdentifierAuthority.Value[5] = 5;
        duplicate_sid->SubAuthority[0] = 42;
    }
    const auto parsed_duplicate_sids = ParseTokenSidListBuffer(duplicate_sid_groups);
    if (parsed_duplicate_sids.size() != 2 ||
        parsed_duplicate_sids[0] != L"S-1-5-42" ||
        parsed_duplicate_sids[1] != L"S-1-5-42")
        throw std::runtime_error("synthetic token SID-list self-test rejected separate duplicate SID values");

    std::vector<BYTE> overlapping_sid_groups(two_group_payload_offset + sid_size + sizeof(DWORD));
    auto* overlapping_header = reinterpret_cast<TOKEN_GROUPS*>(overlapping_sid_groups.data());
    overlapping_header->GroupCount = 2;
    auto* first_overlapping_sid = reinterpret_cast<SID*>(
        overlapping_sid_groups.data() + two_group_payload_offset);
    auto* second_overlapping_sid = reinterpret_cast<SID*>(
        overlapping_sid_groups.data() + two_group_payload_offset + sizeof(DWORD));
    overlapping_header->Groups[0].Sid = first_overlapping_sid;
    overlapping_header->Groups[1].Sid = second_overlapping_sid;
    first_overlapping_sid->Revision = SID_REVISION;
    first_overlapping_sid->SubAuthorityCount = 1;
    second_overlapping_sid->Revision = SID_REVISION;
    second_overlapping_sid->SubAuthorityCount = 1;
    bool overlapping_sid_payloads_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(overlapping_sid_groups);
    } catch (const std::runtime_error&) {
        overlapping_sid_payloads_rejected = true;
    }
    if (!overlapping_sid_payloads_rejected)
        throw std::runtime_error("synthetic token SID-list self-test accepted overlapping SID payloads");

    auto group_header_sid = valid_groups;
    reinterpret_cast<TOKEN_GROUPS*>(group_header_sid.data())->Groups[0].Sid =
        reinterpret_cast<PSID>(group_header_sid.data());
    bool group_header_sid_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(group_header_sid);
    } catch (const std::runtime_error&) {
        group_header_sid_rejected = true;
    }

    auto group_array_sid = valid_groups;
    reinterpret_cast<TOKEN_GROUPS*>(group_array_sid.data())->Groups[0].Sid =
        reinterpret_cast<PSID>(group_array_sid.data() + groups_offset);
    bool group_array_sid_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(group_array_sid);
    } catch (const std::runtime_error&) {
        group_array_sid_rejected = true;
    }

    std::vector<BYTE> token_user_metadata(sizeof(TOKEN_USER) + sid_header_size + sizeof(DWORD));
    auto* synthetic_token_user = reinterpret_cast<TOKEN_USER*>(token_user_metadata.data());
    synthetic_token_user->User.Sid = reinterpret_cast<PSID>(token_user_metadata.data());
    bool token_user_metadata_sid_rejected = false;
    try {
        (void)ValidateTokenBufferSid(token_user_metadata, synthetic_token_user->User.Sid,
            "synthetic TokenUser metadata self-test", sizeof(TOKEN_USER));
    } catch (const std::runtime_error&) {
        token_user_metadata_sid_rejected = true;
    }
    if (!group_header_sid_rejected || !group_array_sid_rejected ||
        !token_user_metadata_sid_rejected)
        throw std::runtime_error("synthetic token SID parser accepted a SID pointer into structure metadata");

    std::vector<BYTE> empty_groups(groups_offset);
    reinterpret_cast<TOKEN_GROUPS*>(empty_groups.data())->GroupCount = 0;
    if (!ParseTokenSidListBuffer(empty_groups).empty())
        throw std::runtime_error("synthetic token SID-list self-test rejected a valid empty list");

    bool truncated_group_header_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(std::vector<BYTE>(groups_offset - 1));
    } catch (const std::runtime_error&) {
        truncated_group_header_rejected = true;
    }
    std::vector<BYTE> truncated_group_array(groups_offset);
    reinterpret_cast<TOKEN_GROUPS*>(truncated_group_array.data())->GroupCount = 1;
    bool truncated_group_array_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(truncated_group_array);
    } catch (const std::runtime_error&) {
        truncated_group_array_rejected = true;
    }
    auto excessive_group_count = valid_groups;
    reinterpret_cast<TOKEN_GROUPS*>(excessive_group_count.data())->GroupCount = 2;
    bool excessive_group_count_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(excessive_group_count);
    } catch (const std::runtime_error&) {
        excessive_group_count_rejected = true;
    }
    auto external_group_sid = valid_groups;
    reinterpret_cast<TOKEN_GROUPS*>(external_group_sid.data())->Groups[0].Sid = valid_group_sid;
    bool external_group_sid_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(external_group_sid);
    } catch (const std::runtime_error&) {
        external_group_sid_rejected = true;
    }
    std::vector<BYTE> truncated_group_sid(sid_offset + sid_header_size);
    auto* truncated_group_header = reinterpret_cast<TOKEN_GROUPS*>(truncated_group_sid.data());
    truncated_group_header->GroupCount = 1;
    auto* truncated_group_sid_header = reinterpret_cast<SID*>(truncated_group_sid.data() + sid_offset);
    truncated_group_header->Groups[0].Sid = truncated_group_sid_header;
    truncated_group_sid_header->Revision = SID_REVISION;
    truncated_group_sid_header->SubAuthorityCount = 1;
    bool truncated_group_sid_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(truncated_group_sid);
    } catch (const std::runtime_error&) {
        truncated_group_sid_rejected = true;
    }
    std::vector<BYTE> misaligned_group_sid(sid_offset + 1 + sid_header_size + sizeof(DWORD));
    auto* misaligned_group_header = reinterpret_cast<TOKEN_GROUPS*>(misaligned_group_sid.data());
    misaligned_group_header->GroupCount = 1;
    misaligned_group_header->Groups[0].Sid = misaligned_group_sid.data() + sid_offset + 1;
    bool misaligned_group_sid_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(misaligned_group_sid);
    } catch (const std::runtime_error&) {
        misaligned_group_sid_rejected = true;
    }

    auto invalid_revision_groups = valid_groups;
    auto* invalid_revision_sid = reinterpret_cast<SID*>(
        invalid_revision_groups.data() + sid_offset);
    invalid_revision_sid->Revision = 0;
    bool invalid_revision_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(invalid_revision_groups);
    } catch (const std::runtime_error&) {
        invalid_revision_rejected = true;
    }

    const size_t excessive_sid_size = sid_header_size +
        (static_cast<size_t>(SID_MAX_SUB_AUTHORITIES) + 1) * sizeof(DWORD);
    std::vector<BYTE> excessive_subauthority_groups(sid_offset + excessive_sid_size);
    auto* excessive_subauthority_header =
        reinterpret_cast<TOKEN_GROUPS*>(excessive_subauthority_groups.data());
    excessive_subauthority_header->GroupCount = 1;
    auto* excessive_subauthority_sid =
        reinterpret_cast<SID*>(excessive_subauthority_groups.data() + sid_offset);
    excessive_subauthority_header->Groups[0].Sid = excessive_subauthority_sid;
    excessive_subauthority_sid->Revision = SID_REVISION;
    excessive_subauthority_sid->SubAuthorityCount = SID_MAX_SUB_AUTHORITIES + 1;
    bool excessive_subauthority_count_rejected = false;
    try {
        (void)ParseTokenSidListBuffer(excessive_subauthority_groups);
    } catch (const std::runtime_error&) {
        excessive_subauthority_count_rejected = true;
    }

    if (!truncated_group_header_rejected || !truncated_group_array_rejected ||
        !excessive_group_count_rejected || !external_group_sid_rejected ||
        !truncated_group_sid_rejected || !misaligned_group_sid_rejected ||
        !invalid_revision_rejected || !excessive_subauthority_count_rejected)
        throw std::runtime_error("synthetic token SID-list self-test accepted malformed group data");

    if (ValidateReturnedBufferLength(16, 8, "token-buffer self-test") != 8 ||
        ValidateReturnedBufferLength(16, 16, "token-buffer self-test") != 16)
        throw std::runtime_error("token-buffer self-test returned an incorrect valid length");
    bool zero_length_rejected = false;
    try {
        (void)ValidateReturnedBufferLength(16, 0, "token-buffer zero-length self-test");
    } catch (const std::runtime_error&) {
        zero_length_rejected = true;
    }
    bool oversized_length_rejected = false;
    try {
        (void)ValidateReturnedBufferLength(16, 17, "token-buffer oversized-length self-test");
    } catch (const std::runtime_error&) {
        oversized_length_rejected = true;
    }
    if (!zero_length_rejected || !oversized_length_rejected)
        throw std::runtime_error("token-buffer self-test did not reject zero or oversized returned lengths");
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value),
        "OpenProcessToken(token SID-list contract self-test)");
    bool unsupported_kind_rejected = false;
    try {
        (void)TokenSidList(token.value, TokenUser);
    } catch (const std::invalid_argument&) {
        unsupported_kind_rejected = true;
    }
    if (!unsupported_kind_rejected)
        throw std::runtime_error("token SID-list self-test accepted unsupported TokenUser information");
    (void)TokenSidList(token.value, TokenGroups);
    (void)TokenSidList(token.value, TokenRestrictedSids);
    token.CloseChecked("CloseHandle(token SID-list contract self-test)");
}
static std::wstring UserObjectName(HANDLE object, const char* label) {
    if (!object) throw std::runtime_error(std::string(label) + " received a null user-object handle");
    DWORD name_bytes = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL sized = GetUserObjectInformationW(object, UOI_NAME, nullptr, 0, &name_bytes);
    const DWORD sizing_error = GetLastError();
    if (sized || sizing_error != ERROR_INSUFFICIENT_BUFFER || name_bytes < sizeof(wchar_t))
        throw std::runtime_error(std::string(label) + " sizing failed with Win32 error " + std::to_string(sizing_error));
    std::vector<wchar_t> name(name_bytes / sizeof(wchar_t) + 1, L'\0');
    Check(GetUserObjectInformationW(object, UOI_NAME, name.data(), name_bytes, &name_bytes), label);
    if (name.front() == L'\0') throw std::runtime_error(std::string(label) + " returned an empty name");
    return name.data();
}

static std::wstring DescribeUserObjectSecurity(HANDLE object, const wchar_t* label) {
    if (!object) return std::wstring(label) + L"=unavailable";
    DWORD name_bytes = 0;
    GetUserObjectInformationW(object, UOI_NAME, nullptr, 0, &name_bytes);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || name_bytes < sizeof(wchar_t))
        return std::wstring(label) + L"=name-query-error-" + std::to_wstring(GetLastError());
    std::vector<wchar_t> name(name_bytes / sizeof(wchar_t) + 1, L'\0');
    if (!GetUserObjectInformationW(object, UOI_NAME, name.data(), name_bytes, &name_bytes))
        return std::wstring(label) + L"=name-query-error-" + std::to_wstring(GetLastError());

    SECURITY_INFORMATION requested = DACL_SECURITY_INFORMATION;
    DWORD descriptor_bytes = 0;
    GetUserObjectSecurity(object, &requested, nullptr, 0, &descriptor_bytes);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || descriptor_bytes == 0)
        return std::wstring(label) + L"=" + name.data() + L";dacl-query-error-" + std::to_wstring(GetLastError());
    std::vector<BYTE> descriptor(descriptor_bytes);
    if (!GetUserObjectSecurity(object, &requested,
            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
            descriptor_bytes, &descriptor_bytes))
        return std::wstring(label) + L"=" + name.data() + L";dacl-query-error-" + std::to_wstring(GetLastError());

    ScopedLocalAllocation<LPWSTR> sddl;
    if (!ConvertSecurityDescriptorToStringSecurityDescriptorW(
            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
            SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &sddl.value, nullptr))
        return std::wstring(label) + L"=" + name.data() + L";sddl-query-error-" + std::to_wstring(GetLastError());
    const std::wstring result = std::wstring(label) + L"=" + name.data() + L";dacl=" + sddl.value;
    sddl.CloseChecked("LocalFree(window-object DACL SDDL)");
    return result;
}

static void WriteIdentityReport() {
    const std::wstring marker = g_staging_path + L"\\service-marker.txt";
    ScopedFileHandle marker_file;
    marker_file.value = CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(marker_file.value != INVALID_HANDLE_VALUE, "service CreateFileW(staging marker)");
    const char marker_text[] = "midSunday restricted service staging proof";
    DWORD marker_written = 0;
    const BOOL marker_write_ok = WriteFile(marker_file.value, marker_text, static_cast<DWORD>(sizeof(marker_text) - 1), &marker_written, nullptr);
    const DWORD marker_write_error = GetLastError();
    marker_file.CloseChecked("CloseHandle(staging marker writer)");
    if (!marker_write_ok || marker_written != sizeof(marker_text) - 1)
        throw std::runtime_error("service WriteFile(staging marker) failed with Win32 error " + std::to_string(marker_write_error));
    marker_file.value = CreateFileW(marker.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(marker_file.value != INVALID_HANDLE_VALUE, "service reopen staging marker");
    char marker_read[96]{};
    DWORD marker_read_bytes = 0;
    const BOOL marker_read_ok = ReadFile(marker_file.value, marker_read, sizeof(marker_read), &marker_read_bytes, nullptr);
    const DWORD marker_read_error = GetLastError();
    marker_file.CloseChecked("CloseHandle(staging marker reader)");
    if (!marker_read_ok)
        throw std::runtime_error("service ReadFile(staging marker) failed with Win32 error " + std::to_string(marker_read_error));
    Check(marker_read_ok && marker_read_bytes == sizeof(marker_text) - 1 &&
        std::string(marker_read, marker_read_bytes) == marker_text, "service verify staging marker");
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value), "OpenProcessToken");
    const auto user = TokenUserSid(token.value);
    const auto groups = TokenSidList(token.value, TokenGroups);
    const auto restricted = TokenSidList(token.value, TokenRestrictedSids);
    const auto privilege_buffer = TokenBuffer(token.value, TokenPrivileges);
    if (privilege_buffer.size() < sizeof(TOKEN_PRIVILEGES))
        throw std::runtime_error("service TokenPrivileges report is truncated");
    const auto* privileges = reinterpret_cast<const TOKEN_PRIVILEGES*>(privilege_buffer.data());
    std::vector<std::pair<std::wstring, bool>> privilege_report;
    for (DWORD i = 0; i < privileges->PrivilegeCount; ++i) {
        wchar_t name[128]{};
        DWORD name_length = 128;
        LUID privilege_luid = privileges->Privileges[i].Luid;
        if (!LookupPrivilegeNameW(nullptr, &privilege_luid, name, &name_length))
            throw std::runtime_error("LookupPrivilegeNameW(service identity report) failed with Win32 error " +
                std::to_string(GetLastError()));
        privilege_report.emplace_back(name,
            (privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED) != 0);
    }
    token.CloseChecked("CloseHandle(service identity token)");

    std::wofstream out(std::filesystem::path(g_report_path), std::ios::app);
    if (!out) throw std::runtime_error("cannot create service identity report");
    out << L"user=" << user << L"\n";
    out << L"staging=created-read\n";
    for (const auto& sid : groups) out << L"group=" << sid << L"\n";
    for (const auto& sid : restricted) out << L"restricted=" << sid << L"\n";
    for (const auto& privilege : privilege_report)
        out << L"privilege=" << privilege.first << L";enabled=" << (privilege.second ? 1 : 0) << L"\n";
    out.flush();
    if (!out) throw std::runtime_error("cannot flush service identity report");
}

static void RunLocalServiceAppContainerStagingProbe() {
    if (g_fixture_path.empty())
        throw std::runtime_error("AppContainer fixture executable path is missing");
    // The harness provisioned this per-user profile in a separate LocalService
    // bootstrap phase. This run tests the previously unresolved configuration:
    // the service SID is restricted, and the exact service SID must therefore
    // authorize the second access check for the child and its private desktop.
    const wchar_t profile_name[] = L"com.midsunday.restore.worker.probe.v1";
    PSID package_sid_raw = nullptr;
    const HRESULT sid_result =
        DeriveAppContainerSidFromAppContainerName(profile_name, &package_sid_raw);
    if (FAILED(sid_result))
        throw std::runtime_error("LocalService registered AppContainer package SID resolution failed with HRESULT " +
            std::to_string(static_cast<unsigned long>(sid_result)));
    ScopedSidAllocation package_sid;
    package_sid.value = package_sid_raw;
    if (!package_sid.value || !IsValidSid(package_sid.value) || GetLengthSid(package_sid.value) == 0)
        throw std::runtime_error("LocalService AppContainer profile returned an invalid package SID");
    const std::wstring package_sid_text = SidText(package_sid.value);
    const std::wstring service_sid = LookupServiceSid(g_service_name);
    ScopedTokenHandle service_token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &service_token.value),
        "OpenProcessToken(restricted LocalService identity)");
    const auto service_groups = TokenSidList(service_token.value, TokenGroups);
    const auto service_restricted_sids = TokenSidList(service_token.value, TokenRestrictedSids);
    if (!Contains(service_groups, service_sid))
        throw std::runtime_error("restricted LocalService token is missing its service SID group");
    if (!Contains(service_restricted_sids, service_sid) ||
        !Contains(service_restricted_sids, L"S-1-1-0") ||
        !Contains(service_restricted_sids, L"S-1-5-33"))
        throw std::runtime_error("restricted LocalService token is missing the service SID, World, or write-restricted SID");
    AppendServiceReport(L"service-sid-mode=restricted-proof");
    service_token.CloseChecked("CloseHandle(restricted LocalService identity token)");
    ScopedLocalAllocation<PSID> service_sid_raw;
    Check(ConvertStringSidToSidW(service_sid.c_str(), &service_sid_raw.value),
        "ConvertStringSidToSidW(restricted service SID for prepared station verification)");
    if (!service_sid_raw.value || !IsValidSid(service_sid_raw.value) ||
        SidText(service_sid_raw.value) != service_sid)
        throw std::runtime_error("SCM service SID could not be validated for prepared station verification");

    g_appcontainer_private_root = g_staging_path + L"\\\\appcontainer-private";
    g_appcontainer_private_marker = g_appcontainer_private_root + L"\\\\worker-marker.bin";
    // Keep the LocalService LowBox execution proof separate from the later
    // SYSTEM-broker proof, which deliberately uses worker-marker.bin.
    g_appcontainer_lowbox_marker = g_appcontainer_private_root + L"\\\\localservice-lowbox-marker.bin";
    const std::wstring sddl = L"O:LSD:P(A;OICI;FA;;;LS)(A;OICI;FA;;;" + service_sid +
        L")(A;OICI;FA;;;" + package_sid_text + L")(A;OICI;FA;;;SY)S:(ML;OICI;NW;;;LW)";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),
        SDDL_REVISION_1, &descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(LocalService AppContainer staging)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor.value;
    attributes.bInheritHandle = FALSE;
    Check(CreateDirectoryW(g_appcontainer_private_root.c_str(), &attributes),
        "CreateDirectoryW(LocalService AppContainer private staging)");
    descriptor.CloseChecked("LocalFree(LocalService AppContainer staging descriptor)");

    SECURITY_CAPABILITIES security{};
    security.AppContainerSid = package_sid.value;
    security.Capabilities = nullptr;
    security.CapabilityCount = 0;

    // Call the documented low-level AppContainer token constructor directly.
    // This separates LowBox token creation from the later process-creation
    // steps inside CreateProcessW. Microsoft documents that the source token
    // must be queryable and the caller must be medium integrity or higher.
    using NtCreateLowBoxTokenFunction = NTSTATUS (NTAPI*)(
        PHANDLE, HANDLE, ACCESS_MASK, PVOID, PSID, ULONG,
        PSID_AND_ATTRIBUTES, ULONG, PHANDLE);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto nt_create_lowbox_token = ntdll
        ? reinterpret_cast<NtCreateLowBoxTokenFunction>(
            GetProcAddress(ntdll, "NtCreateLowBoxToken"))
        : nullptr;
    if (!nt_create_lowbox_token) {
        AppendServiceReport(L"localservice-nt-create-lowbox-token=export-missing");
    } else {
        ScopedTokenHandle lowbox_source_token;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
                &lowbox_source_token.value)) {
            AppendServiceReport(L"localservice-nt-create-lowbox-token=source-token-open-failed;access=query+duplicate;win32=" +
                std::to_wstring(GetLastError()));
        } else {
            const DWORD source_integrity_rid = TokenIntegrityRid(lowbox_source_token.value);
            if (source_integrity_rid < SECURITY_MANDATORY_MEDIUM_RID ||
                TokenTypeValue(lowbox_source_token.value) != TokenPrimary)
                throw std::runtime_error("LocalService LowBox source token must be a primary token at Medium integrity or higher;integrity-rid=" +
                    std::to_string(source_integrity_rid));
            AppendServiceReport(L"localservice-lowbox-source-integrity-rid=" +
                std::to_wstring(source_integrity_rid) +
                L";source-integrity-medium-or-higher=1;source-primary-token=1");
            ScopedTokenHandle lowbox_token;
            const NTSTATUS lowbox_status = nt_create_lowbox_token(
                &lowbox_token.value, lowbox_source_token.value,
                TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
                nullptr, security.AppContainerSid, security.CapabilityCount,
                security.Capabilities, 0, nullptr);
            std::wstringstream status_text;
            status_text << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(lowbox_status);
            if (lowbox_status >= 0 && lowbox_token.value) {
                DWORD is_appcontainer = 0;
                DWORD returned = 0;
                const BOOL query_ok = GetTokenInformation(lowbox_token.value,
                    TokenIsAppContainer, &is_appcontainer, sizeof(is_appcontainer), &returned);
                AppendServiceReport(L"localservice-nt-create-lowbox-token=success;ntstatus=" +
                    status_text.str() + L";is-appcontainer=" +
                    std::to_wstring(query_ok && is_appcontainer ? 1 : 0) +
                    L";query-win32=" + std::to_wstring(query_ok ? ERROR_SUCCESS : GetLastError()));
                // Diagnostic only: isolate CreateProcessAsUserW from the
                // higher-level AppContainer token and namespace setup paths.
                if (query_ok && is_appcontainer) {
                    const std::wstring lowbox_command =
                        L"\"" + g_fixture_path + L"\" --write-staging-marker \"" +
                        g_appcontainer_lowbox_marker + L"\"";
                    std::vector<wchar_t> lowbox_mutable_command(
                        lowbox_command.begin(), lowbox_command.end());
                    lowbox_mutable_command.push_back(L'\0');
                    STARTUPINFOW lowbox_startup{};
                    lowbox_startup.cb = sizeof(lowbox_startup);
                    PROCESS_INFORMATION lowbox_child{};
                    ScopedLowBoxChild child_guard;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL lowbox_created = CreateProcessAsUserW(
                        lowbox_token.value, nullptr, lowbox_mutable_command.data(),
                        nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                        nullptr, g_staging_path.c_str(), &lowbox_startup,
                        &lowbox_child);
                    const DWORD lowbox_create_error = lowbox_created
                        ? ERROR_SUCCESS : GetLastError();
                    if (lowbox_created) {
                        child_guard.process = lowbox_child.hProcess;
                        child_guard.thread = lowbox_child.hThread;
                        lowbox_child.hProcess = nullptr;
                        lowbox_child.hThread = nullptr;
                        // Contain the suspended child before inspecting or
                        // resuming it. Closing this Job Object kills any child
                        // that remains attached on an exceptional path.
                        child_guard.job = CreateJobObjectW(nullptr, nullptr);
                        if (!child_guard.job) {
                            const DWORD error = GetLastError();
                            (void)TerminateProcess(child_guard.process, ERROR_PROCESS_ABORTED);
                            (void)WaitForSingleObject(child_guard.process, 5000);
                            
                            
                            throw std::runtime_error("CreateJobObjectW(LocalService LowBox child) failed;win32=" + std::to_string(error));
                        }
                        JOBOBJECT_EXTENDED_LIMIT_INFORMATION lowbox_job_limits{};
                        lowbox_job_limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                        if (!SetInformationJobObject(child_guard.job, JobObjectExtendedLimitInformation,
                                &lowbox_job_limits, sizeof(lowbox_job_limits)) ||
                            !AssignProcessToJobObject(child_guard.job, child_guard.process)) {
                            const DWORD error = GetLastError();
                            (void)TerminateProcess(child_guard.process, ERROR_PROCESS_ABORTED);
                            (void)WaitForSingleObject(child_guard.process, 5000);
                            throw std::runtime_error("LocalService LowBox child Job Object containment failed;win32=" + std::to_string(error));
                        }
                        BOOL lowbox_child_in_job = FALSE;
                        if (!IsProcessInJob(child_guard.process, child_guard.job, &lowbox_child_in_job) || !lowbox_child_in_job) {
                            const DWORD error = GetLastError();
                            (void)TerminateProcess(child_guard.process, ERROR_PROCESS_ABORTED);
                            (void)WaitForSingleObject(child_guard.process, 5000);
                            throw std::runtime_error("LocalService LowBox child Job Object membership could not be verified;win32=" + std::to_string(error));
                        }
                        ScopedTokenHandle child_token;
                        BOOL child_token_ok = OpenProcessToken(
                            child_guard.process, TOKEN_QUERY, &child_token.value);
                        DWORD child_is_appcontainer = 0;
                        DWORD child_returned = 0;
                        BOOL child_package_sid_ok = FALSE;
                        BOOL child_user_sid_ok = FALSE;
                        BOOL child_primary_token_ok = FALSE;
                        BOOL child_low_integrity_ok = FALSE;
                        BOOL child_no_capabilities_ok = FALSE;
                        BOOL child_restricting_sids_ok = FALSE;
                        if (child_token_ok) {
                            child_primary_token_ok =
                                TokenTypeValue(child_token.value) == TokenPrimary;
                            child_low_integrity_ok =
                                TokenIntegrityRid(child_token.value) == SECURITY_MANDATORY_LOW_RID;
                            child_no_capabilities_ok =
                                TokenSidList(child_token.value, TokenCapabilities).empty();
                            const auto source_restricted_sids =
                                TokenSidList(lowbox_source_token.value, TokenRestrictedSids);
                            const auto child_restricted_sids =
                                TokenSidList(child_token.value, TokenRestrictedSids);
                            child_restricting_sids_ok = std::all_of(
                                source_restricted_sids.begin(), source_restricted_sids.end(),
                                [&child_restricted_sids](const std::wstring& sid) {
                                    return std::find(child_restricted_sids.begin(),
                                        child_restricted_sids.end(), sid) != child_restricted_sids.end();
                                });
                            child_token_ok = GetTokenInformation(
                                child_token.value, TokenIsAppContainer, &child_is_appcontainer,
                                sizeof(child_is_appcontainer), &child_returned);
                            DWORD package_bytes = 0;
                            SetLastError(ERROR_SUCCESS);
                            GetTokenInformation(child_token.value, TokenAppContainerSid,
                                nullptr, 0, &package_bytes);
                            if (GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
                                package_bytes >= sizeof(TOKEN_APPCONTAINER_INFORMATION)) {
                                std::vector<BYTE> package_buffer(package_bytes);
                                if (GetTokenInformation(child_token.value, TokenAppContainerSid,
                                        package_buffer.data(), package_bytes, &package_bytes)) {
                                    const auto* package_info =
                                        reinterpret_cast<const TOKEN_APPCONTAINER_INFORMATION*>(
                                            package_buffer.data());
                                    child_package_sid_ok = package_info->TokenAppContainer &&
                                        EqualSid(package_info->TokenAppContainer,
                                            security.AppContainerSid);
                                }
                            }
                            DWORD user_bytes = 0;
                            SetLastError(ERROR_SUCCESS);
                            GetTokenInformation(child_token.value, TokenUser, nullptr, 0, &user_bytes);
                            if (GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
                                user_bytes >= sizeof(TOKEN_USER)) {
                                std::vector<BYTE> user_buffer(user_bytes);
                                if (GetTokenInformation(child_token.value, TokenUser,
                                        user_buffer.data(), user_bytes, &user_bytes)) {
                                    const auto* user_info =
                                        reinterpret_cast<const TOKEN_USER*>(user_buffer.data());
                                    ScopedLocalAllocation<PSID> local_service_sid;
                                    if (ConvertStringSidToSidW(L"S-1-5-19",
                                            &local_service_sid.value)) {
                                        child_user_sid_ok = EqualSid(user_info->User.Sid,
                                            local_service_sid.value);
                                    }
                                }
                            }
                        }
                        if (!(child_token_ok && child_is_appcontainer == 1 &&
                                child_package_sid_ok && child_user_sid_ok &&
                                child_primary_token_ok && child_low_integrity_ok &&
                                child_no_capabilities_ok && child_restricting_sids_ok)) {
                            (void)TerminateProcess(child_guard.process, ERROR_INVALID_TOKEN);
                            const DWORD cleanup_wait = WaitForSingleObject(child_guard.process, 5000);
                            const DWORD cleanup_error = cleanup_wait == WAIT_OBJECT_0 ? ERROR_SUCCESS : GetLastError();
                            throw std::runtime_error("LocalService LowBox child token validation failed;child-token=" +
                                std::to_string(child_token_ok && child_is_appcontainer == 1 ? 1 : 0) +
                                ";package-sid=" + std::to_string(child_package_sid_ok ? 1 : 0) +
                                ";LocalService-user=" + std::to_string(child_user_sid_ok ? 1 : 0) +
                                ";primary-token=" + std::to_string(child_primary_token_ok ? 1 : 0) +
                                ";low-integrity=" + std::to_string(child_low_integrity_ok ? 1 : 0) +
                                ";no-capabilities=" + std::to_string(child_no_capabilities_ok ? 1 : 0) +
                                ";restricting-sids-preserved=" + std::to_string(child_restricting_sids_ok ? 1 : 0) +
                                ";cleanup-wait=" + std::to_string(cleanup_wait) +
                                ";cleanup-win32=" + std::to_string(cleanup_error));
                        }
                        const DWORD previous_suspend_count = ResumeThread(child_guard.thread);
                        const DWORD resume_error = previous_suspend_count == static_cast<DWORD>(-1)
                            ? GetLastError() : ERROR_SUCCESS;
                        const DWORD wait = previous_suspend_count == 1
                            ? WaitForSingleObject(child_guard.process, 10000) : WAIT_FAILED;
                        DWORD child_exit_code = STILL_ACTIVE;
                        const BOOL exit_code_ok = wait == WAIT_OBJECT_0 &&
                            GetExitCodeProcess(child_guard.process, &child_exit_code);
                        BOOL marker_verified = FALSE;
                        if (exit_code_ok && child_exit_code == ERROR_SUCCESS) {
                            ScopedFileHandle marker;
                            marker.value = CreateFileW(g_appcontainer_lowbox_marker.c_str(),
                                GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
                            if (marker.value != INVALID_HANDLE_VALUE) {
                                const char expected[] = "private AppContainer staging";
                                char actual[sizeof(expected)]{};
                                DWORD bytes_read = 0;
                                if (ReadFile(marker.value, actual,
                                        static_cast<DWORD>(sizeof(actual)), &bytes_read, nullptr) &&
                                    bytes_read == sizeof(expected) - 1) {
                                    marker_verified = TRUE;
                                    for (size_t i = 0; i < sizeof(expected) - 1; ++i) {
                                        if (actual[i] != expected[i]) {
                                            marker_verified = FALSE;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                        const BOOL lowbox_marker_deleted =
                            DeleteFileW(g_appcontainer_lowbox_marker.c_str()) ||
                            GetLastError() == ERROR_FILE_NOT_FOUND;
                        const BOOL child_completed = wait == WAIT_OBJECT_0;
                        BOOL terminated = TRUE;
                        DWORD termination_wait = WAIT_OBJECT_0;
                        if (!child_completed) {
                            terminated = TerminateProcess(
                                child_guard.process, ERROR_PROCESS_ABORTED);
                            termination_wait = WaitForSingleObject(child_guard.process, 5000);
                        }
                        const BOOL child_stopped = child_completed ||
                            (terminated && termination_wait == WAIT_OBJECT_0);
                        child_guard.stopped = child_stopped != FALSE;
                        AppendServiceReport(
                            L"localservice-lowbox-token-createprocessasuser=created;"
                            L"child-token-verified=" +
                            std::to_wstring(child_token_ok && child_is_appcontainer ? 1 : 0) +
                            L";child-package-sid-verified=" +
                            std::to_wstring(child_package_sid_ok ? 1 : 0) +
                            L";child-user-localservice-verified=" +
                            std::to_wstring(child_user_sid_ok ? 1 : 0) +
                            L";child-primary-token-verified=" +
                            std::to_wstring(child_primary_token_ok ? 1 : 0) +
                            L";child-low-integrity-verified=" +
                            std::to_wstring(child_low_integrity_ok ? 1 : 0) +
                            L";child-no-capabilities-verified=" +
                            std::to_wstring(child_no_capabilities_ok ? 1 : 0) +
                            L";child-restricting-sids-preserved=" +
                            std::to_wstring(child_restricting_sids_ok ? 1 : 0) +
                            L";resume=" + std::to_wstring(
                                previous_suspend_count == static_cast<DWORD>(-1) ? 0 : 1) +
                            L";resume-win32=" + std::to_wstring(resume_error) +
                            L";wait=" + std::to_wstring(wait) +
                            L";exit-code=" + std::to_wstring(
                                exit_code_ok ? child_exit_code : MAXDWORD) +
                            L";marker-verified=" + std::to_wstring(marker_verified ? 1 : 0) +
                            L";marker-cleanup=" + std::to_wstring(lowbox_marker_deleted ? 1 : 0) +
                            L";job-contained=1" +
                            L";child-stopped=" + std::to_wstring(child_stopped ? 1 : 0) +
                            L";cleanup-terminate=" + std::to_wstring(terminated ? 1 : 0));
                        if (previous_suspend_count != 1 || !child_stopped ||
                            !exit_code_ok || child_exit_code != ERROR_SUCCESS ||
                            !marker_verified || !lowbox_marker_deleted) {
                            throw std::runtime_error(
                                "LocalService LowBox execution proof did not meet all required outcomes;resume-count=" +
                                std::to_string(previous_suspend_count) +
                                ";child-stopped=" + std::to_string(child_stopped ? 1 : 0) +
                                ";exit-code-ok=" + std::to_string(exit_code_ok ? 1 : 0) +
                                ";exit-code=" + std::to_string(exit_code_ok ? child_exit_code : MAXDWORD) +
                                ";marker-verified=" + std::to_string(marker_verified ? 1 : 0) +
                                ";marker-cleanup=" + std::to_string(lowbox_marker_deleted ? 1 : 0));
                        }
                    } else {
                        AppendServiceReport(
                            L"localservice-lowbox-token-createprocessasuser=failed;win32=" +
                            std::to_wstring(lowbox_create_error));
                    }
                }
            } else {
                AppendServiceReport(L"localservice-nt-create-lowbox-token=failed;ntstatus=" +
                    status_text.str());
            }
        }
        if (lowbox_source_token.value) {
            // Chromium uses this KernelBase helper rather than calling
            // NtCreateLowBoxToken directly because it also prepares the
            // AppContainer object namespace. Probe it separately to identify
            // whether that setup is the LocalService access-denied boundary.
            using CreateAppContainerTokenFunction = BOOL (WINAPI*)(
                HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
            HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
            auto create_appcontainer_token = kernelbase
                ? reinterpret_cast<CreateAppContainerTokenFunction>(
                    GetProcAddress(kernelbase, "CreateAppContainerToken"))
                : nullptr;
            if (!create_appcontainer_token) {
                AppendServiceReport(L"localservice-create-appcontainer-token=export-missing");
            } else {
                // Capture the exact caller and source-token state immediately
                // around the original SCM LocalService API call. These records
                // are observational only: no token, privilege, SID, or ACL is changed.
                ScopedTokenHandle caller_process_token;
                Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY,
                    &caller_process_token.value),
                    "OpenProcessToken(before direct CreateAppContainerToken marker)");
                HANDLE caller_thread_token_raw = nullptr;
                const BOOL caller_has_thread_token = OpenThreadToken(
                    GetCurrentThread(), TOKEN_QUERY, TRUE, &caller_thread_token_raw);
                const DWORD caller_thread_token_error =
                    caller_has_thread_token ? ERROR_SUCCESS : GetLastError();
                if (caller_has_thread_token)
                    Check(CloseHandle(caller_thread_token_raw),
                        "CloseHandle(unexpected thread token before direct API marker)");
                if (!caller_has_thread_token &&
                    caller_thread_token_error != ERROR_NO_TOKEN)
                    throw std::runtime_error(
                        "OpenThreadToken(before direct CreateAppContainerToken marker) failed;win32=" +
                        std::to_string(caller_thread_token_error));
                const auto precise_local_time_text = []() {
                    FILETIME utc_time{};
                    FILETIME local_time{};
                    SYSTEMTIME local_system_time{};
                    GetSystemTimePreciseAsFileTime(&utc_time);
                    if (!FileTimeToLocalFileTime(&utc_time, &local_time) ||
                        !FileTimeToSystemTime(&local_time, &local_system_time)) {
                        return std::wstring(L"unavailable");
                    }
                    ULARGE_INTEGER ticks{};
                    ticks.LowPart = local_time.dwLowDateTime;
                    ticks.HighPart = local_time.dwHighDateTime;
                    std::wostringstream value;
                    value << std::setfill(L'0')
                        << std::setw(2) << local_system_time.wHour << L":"
                        << std::setw(2) << local_system_time.wMinute << L":"
                        << std::setw(2) << local_system_time.wSecond << L"."
                        << std::setw(7) << (ticks.QuadPart % 10000000ULL);
                    return value.str();
                };
                // Persist the large token snapshot before timing the API call.
                // File/report I/O must not sit between the before timestamp and
                // CreateAppContainerToken, otherwise the measured interval
                // includes diagnostic overhead rather than the API boundary.
                AppendServiceReport(
                    L"localservice-create-appcontainer-token-caller-state"
                    L";pid=" + std::to_wstring(GetCurrentProcessId()) +
                    L";tid=" + std::to_wstring(GetCurrentThreadId()) +
                    L";caller-user=" + TokenUserSid(caller_process_token.value) +
                    L";caller-token=" + FormatTokenComparison(
                        caller_process_token.value, L"direct-api-caller") +
                    L";source-token=" + FormatTokenComparison(
                        lowbox_source_token.value, L"direct-api-source") +
                    L";thread-token=" +
                    std::wstring(caller_has_thread_token ? L"present" : L"absent") +
                    L";thread-token-win32=" + std::to_wstring(caller_thread_token_error));
                const std::wstring direct_api_before_time_text = precise_local_time_text();
                HANDLE appcontainer_token = nullptr;
                SetLastError(ERROR_SUCCESS);
                const BOOL created = create_appcontainer_token(
                    lowbox_source_token.value, &security, &appcontainer_token);
                const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
                const std::wstring direct_api_after_time_text = precise_local_time_text();
                // Emit both timestamp records only after the API has returned.
                // This preserves the exact in-memory boundary times without
                // inserting report-file writes into the measured interval.
                const std::wstring direct_api_boundary_prefix =
                    L"localservice-create-appcontainer-token-call";
                AppendServiceReport(
                    direct_api_boundary_prefix + L"=before;pid=" +
                    std::to_wstring(GetCurrentProcessId()) +
                    L";tid=" + std::to_wstring(GetCurrentThreadId()) +
                    L";local-time=" + direct_api_before_time_text);
                AppendServiceReport(
                    direct_api_boundary_prefix + L"=after;pid=" +
                    std::to_wstring(GetCurrentProcessId()) +
                    L";tid=" + std::to_wstring(GetCurrentThreadId()) +
                    L";local-time=" + direct_api_after_time_text +
                    L";result=" + std::wstring(created ? L"success" : L"failure") +
                    L";win32=" + std::to_wstring(create_error) +
                    L";output-handle=" +
                    std::wstring(appcontainer_token ? L"present" : L"null"));
                DWORD is_appcontainer = 0;
                DWORD returned = 0;
                const BOOL query_ok = created && appcontainer_token &&
                    GetTokenInformation(appcontainer_token, TokenIsAppContainer,
                        &is_appcontainer, sizeof(is_appcontainer), &returned);
                AppendServiceReport(L"localservice-create-appcontainer-token=" +
                    std::wstring(created ? L"success" : L"failed") +
                    L";win32=" + std::to_wstring(create_error) +
                    L";is-appcontainer=" +
                    std::to_wstring(query_ok && is_appcontainer ? 1 : 0) +
                    L";query-win32=" + std::to_wstring(query_ok ? ERROR_SUCCESS : GetLastError()));
                if (appcontainer_token) CloseHandle(appcontainer_token);

                // Repeat the helper call while the current thread impersonates
                // an exact duplicate of this process's own LocalService primary
                // token. Identity and restricting SIDs must match before the
                // call. This isolates thread-effective-token handling without
                // elevating the caller, disabling restrictions, or changing ACLs.
                {
                    ScopedTokenHandle same_caller_impersonation;
                    const BOOL duplicate_ok = DuplicateTokenEx(
                        caller_process_token.value,
                        TOKEN_QUERY | TOKEN_IMPERSONATE,
                        nullptr, SecurityImpersonation, TokenImpersonation,
                        &same_caller_impersonation.value);
                    const DWORD duplicate_error = duplicate_ok
                        ? ERROR_SUCCESS : GetLastError();
                    if (!duplicate_ok) {
                        AppendServiceReport(
                            L"localservice-create-appcontainer-token-same-caller-impersonation="
                            L"duplicate-failed;win32=" + std::to_wstring(duplicate_error));
                    } else {
                        const bool same_user =
                            TokenUserSid(same_caller_impersonation.value) ==
                            TokenUserSid(caller_process_token.value);
                        const bool same_restricting_sids =
                            TokenSidList(same_caller_impersonation.value, TokenRestrictedSids) ==
                            TokenSidList(caller_process_token.value, TokenRestrictedSids);
                        DWORD impersonation_restricted = 0;
                        DWORD primary_restricted = 0;
                        DWORD returned = 0;
                        const BOOL impersonation_query = GetTokenInformation(
                            same_caller_impersonation.value, TokenIsRestricted,
                            &impersonation_restricted, sizeof(impersonation_restricted),
                            &returned);
                        const DWORD impersonation_query_error =
                            impersonation_query ? ERROR_SUCCESS : GetLastError();
                        const BOOL primary_query = GetTokenInformation(
                            caller_process_token.value, TokenIsRestricted,
                            &primary_restricted, sizeof(primary_restricted), &returned);
                        const DWORD primary_query_error =
                            primary_query ? ERROR_SUCCESS : GetLastError();
                        const bool same_restriction_state = impersonation_query &&
                            primary_query && impersonation_restricted == primary_restricted;
                        if (!same_user || !same_restricting_sids || !same_restriction_state) {
                            AppendServiceReport(
                                L"localservice-create-appcontainer-token-same-caller-impersonation="
                                L"clone-validation-failed;same-user=" +
                                std::to_wstring(same_user ? 1 : 0) +
                                L";same-restricting-sids=" +
                                std::to_wstring(same_restricting_sids ? 1 : 0) +
                                L";same-restriction-state=" +
                                std::to_wstring(same_restriction_state ? 1 : 0) +
                                L";impersonation-query-win32=" +
                                std::to_wstring(impersonation_query_error) +
                                L";primary-query-win32=" +
                                std::to_wstring(primary_query_error));
                        } else if (!SetThreadToken(nullptr, same_caller_impersonation.value)) {
                            AppendServiceReport(
                                L"localservice-create-appcontainer-token-same-caller-impersonation="
                                L"set-thread-token-failed;win32=" +
                                std::to_wstring(GetLastError()));
                        } else {
                            HANDLE effective_thread_token = nullptr;
                            const BOOL thread_token_opened = OpenThreadToken(
                                GetCurrentThread(), TOKEN_QUERY, TRUE, &effective_thread_token);
                            const DWORD thread_token_error = thread_token_opened
                                ? ERROR_SUCCESS : GetLastError();
                            const bool effective_token_verified = thread_token_opened &&
                                TokenUserSid(effective_thread_token) ==
                                    TokenUserSid(caller_process_token.value) &&
                                TokenSidList(effective_thread_token, TokenRestrictedSids) ==
                                    TokenSidList(caller_process_token.value, TokenRestrictedSids);
                            if (effective_thread_token) CloseHandle(effective_thread_token);
                            HANDLE impersonated_appcontainer_raw = nullptr;
                            BOOL impersonated_created = FALSE;
                            DWORD impersonated_error = ERROR_SUCCESS;
                            if (effective_token_verified) {
                                SetLastError(ERROR_SUCCESS);
                                impersonated_created = create_appcontainer_token(
                                    lowbox_source_token.value, &security,
                                    &impersonated_appcontainer_raw);
                                impersonated_error = impersonated_created
                                    ? ERROR_SUCCESS : GetLastError();
                            }
                            const BOOL reverted = RevertToSelf();
                            const DWORD revert_error = reverted
                                ? ERROR_SUCCESS : GetLastError();
                            ScopedTokenHandle impersonated_appcontainer;
                            impersonated_appcontainer.value = impersonated_appcontainer_raw;
                            DWORD is_appcontainer = 0;
                            DWORD query_bytes = 0;
                            const BOOL query_ok = impersonated_created &&
                                impersonated_appcontainer.value &&
                                GetTokenInformation(impersonated_appcontainer.value,
                                    TokenIsAppContainer, &is_appcontainer,
                                    sizeof(is_appcontainer), &query_bytes);
                            const DWORD query_error = query_ok
                                ? ERROR_SUCCESS : GetLastError();
                            AppendServiceReport(
                                L"localservice-create-appcontainer-token-same-caller-impersonation=" +
                                std::wstring(!effective_token_verified
                                    ? L"thread-token-verification-failed"
                                    : impersonated_created ? L"success" : L"failed") +
                                L";effective-token-verified=" +
                                std::to_wstring(effective_token_verified ? 1 : 0) +
                                L";thread-token-win32=" + std::to_wstring(thread_token_error) +
                                L";win32=" + std::to_wstring(impersonated_error) +
                                L";is-appcontainer=" +
                                std::to_wstring(query_ok && is_appcontainer ? 1 : 0) +
                                L";query-win32=" + std::to_wstring(query_error) +
                                L";revert-to-self=" + std::to_wstring(reverted ? 1 : 0) +
                                L";revert-win32=" + std::to_wstring(revert_error));
                            if (!reverted)
                                throw std::runtime_error(
                                    "RevertToSelf(after same-caller AppContainer diagnostic) failed;win32=" +
                                    std::to_string(revert_error));
                        }
                    }
                }

                // Compare the same SCM source token through a separately opened
                // handle that also grants TOKEN_QUERY_SOURCE, matching the
                // successful bootstrap handle's requested access mask. This is
                // diagnostic only; the service token and its security state are
                // never changed.
                {
                    ScopedTokenHandle query_source_token;
                    if (!OpenProcessToken(GetCurrentProcess(),
                            TOKEN_QUERY | TOKEN_QUERY_SOURCE | TOKEN_DUPLICATE,
                            &query_source_token.value)) {
                        AppendServiceReport(
                            L"localservice-create-appcontainer-token-query-source-handle=open-failed;win32=" +
                            std::to_wstring(GetLastError()));
                    } else {
                        HANDLE query_source_appcontainer_raw = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL query_source_created =
                            create_appcontainer_token(query_source_token.value,
                                &security, &query_source_appcontainer_raw);
                        const DWORD query_source_error = query_source_created
                            ? ERROR_SUCCESS : GetLastError();
                        ScopedTokenHandle query_source_appcontainer;
                        query_source_appcontainer.value = query_source_appcontainer_raw;
                        DWORD query_source_is_appcontainer = 0;
                        DWORD query_source_returned = 0;
                        const BOOL query_source_query_ok = query_source_created &&
                            query_source_appcontainer.value &&
                            GetTokenInformation(query_source_appcontainer.value,
                                TokenIsAppContainer, &query_source_is_appcontainer,
                                sizeof(query_source_is_appcontainer),
                                &query_source_returned);
                        AppendServiceReport(
                            L"localservice-create-appcontainer-token-query-source-handle=" +
                            std::wstring(query_source_created ? L"success" : L"failed") +
                            L";win32=" + std::to_wstring(query_source_error) +
                            L";is-appcontainer=" +
                            std::to_wstring(query_source_query_ok &&
                                query_source_is_appcontainer ? 1 : 0) +
                            L";query-win32=" +
                            std::to_wstring(query_source_query_ok
                                ? ERROR_SUCCESS : GetLastError()));
                    }
                }

                // Diagnostic-only source-token comparison: disable the
                // Write Restricted group on a disposable copy of the actual SCM
                // LocalService source token. The real service token and its
                // groups/restricting SIDs remain untouched. This isolates whether
                // that ordinary-group membership on the SOURCE token contributes
                // to CreateAppContainerToken's access-denied result.
                {
                    ScopedLocalAllocation<PSID> write_restricted_sid;
                    Check(ConvertStringSidToSidW(L"S-1-5-33",
                            &write_restricted_sid.value),
                        "ConvertStringSidToSidW(Write Restricted source-token probe)");
                    SID_AND_ATTRIBUTES disabled_group{};
                    disabled_group.Sid = write_restricted_sid.value;
                    disabled_group.Attributes = 0;
                    ScopedTokenHandle filtered_source;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL filtered_created = CreateRestrictedToken(
                        lowbox_source_token.value, 0, 1, &disabled_group,
                        0, nullptr, 0, nullptr, &filtered_source.value);
                    const DWORD filtered_create_error =
                        filtered_created ? ERROR_SUCCESS : GetLastError();
                    if (!filtered_created) {
                        AppendServiceReport(
                            L"localservice-create-appcontainer-token-source-disable-write-restricted="
                            L"clone-failed;win32=" +
                            std::to_wstring(filtered_create_error));
                    } else {
                        const auto original_restricting_sids =
                            TokenSidList(lowbox_source_token.value, TokenRestrictedSids);
                        const auto filtered_restricting_sids =
                            TokenSidList(filtered_source.value, TokenRestrictedSids);
                        const DWORD filtered_group_attributes =
                            TokenGroupAttributesForSid(filtered_source.value, L"S-1-5-33");
                        const bool identity_preserved =
                            TokenUserSid(filtered_source.value) == L"S-1-5-19";
                        const bool restrictions_preserved =
                            original_restricting_sids == filtered_restricting_sids;
                        const bool write_restricted_disabled =
                            filtered_group_attributes != 0 &&
                            ((filtered_group_attributes & SE_GROUP_ENABLED) == 0 ||
                             (filtered_group_attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0);
                        if (!identity_preserved || !restrictions_preserved ||
                            !write_restricted_disabled) {
                            AppendServiceReport(
                                L"localservice-create-appcontainer-token-source-disable-write-restricted="
                                L"clone-validation-failed;identity-preserved=" +
                                std::to_wstring(identity_preserved ? 1 : 0) +
                                L";restrictions-preserved=" +
                                std::to_wstring(restrictions_preserved ? 1 : 0) +
                                L";group-attributes=" +
                                std::to_wstring(filtered_group_attributes));
                        } else {
                            HANDLE filtered_appcontainer_raw = nullptr;
                            SetLastError(ERROR_SUCCESS);
                            const BOOL filtered_api_created =
                                create_appcontainer_token(filtered_source.value,
                                    &security, &filtered_appcontainer_raw);
                            const DWORD filtered_api_error = filtered_api_created
                                ? ERROR_SUCCESS : GetLastError();
                            ScopedTokenHandle filtered_appcontainer;
                            filtered_appcontainer.value = filtered_appcontainer_raw;
                            DWORD filtered_is_appcontainer = 0;
                            DWORD filtered_returned = 0;
                            const BOOL filtered_query_ok = filtered_api_created &&
                                filtered_appcontainer.value &&
                                GetTokenInformation(filtered_appcontainer.value,
                                    TokenIsAppContainer, &filtered_is_appcontainer,
                                    sizeof(filtered_is_appcontainer), &filtered_returned);
                            AppendServiceReport(
                                L"localservice-create-appcontainer-token-source-disable-write-restricted=" +
                                std::wstring(filtered_api_created ? L"success" : L"failed") +
                                L";win32=" + std::to_wstring(filtered_api_error) +
                                L";is-appcontainer=" +
                                std::to_wstring(filtered_query_ok && filtered_is_appcontainer ? 1 : 0) +
                                L";identity-preserved=1;restrictions-preserved=1"
                                L";write-restricted-disabled=1;group-attributes=" +
                                std::to_wstring(filtered_group_attributes) +
                                L";query-win32=" +
                                std::to_wstring(filtered_query_ok ? ERROR_SUCCESS : GetLastError()));
                        }
                    }
                }

                // Run the same API from a fresh child process that inherits this
                // service's primary LocalService token. This separates process-
                // local state from the token identity without changing the token.
                {
                    std::vector<wchar_t> module_path_buffer(32768, L'\\0');
                    const DWORD module_path_length = GetModuleFileNameW(
                        nullptr, module_path_buffer.data(),
                        static_cast<DWORD>(module_path_buffer.size()));
                    if (!module_path_length ||
                        module_path_length >= module_path_buffer.size()) {
                        throw std::runtime_error(
                            "GetModuleFileNameW(LocalService API child) failed;win32=" +
                            std::to_string(GetLastError()));
                    }
                    const std::wstring module_path(
                        module_path_buffer.data(), module_path_length);
                    std::wstring child_command = L"\"" + module_path +
                        L"\" --localservice-api-child \"" +
                        std::wstring(profile_name) + L"\" \"" +
                        g_report_path + L"\"";
                    struct ChildHandle {
                        HANDLE value = nullptr;
                        ~ChildHandle() { if (value) CloseHandle(value); }
                    };
                    ChildHandle child_job{CreateJobObjectW(nullptr, nullptr)};
                    if (!child_job.value)
                        throw std::runtime_error(
                            "CreateJobObjectW(LocalService API child) failed;win32=" +
                            std::to_string(GetLastError()));
                    JOBOBJECT_EXTENDED_LIMIT_INFORMATION child_job_limits{};
                    child_job_limits.BasicLimitInformation.LimitFlags =
                        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                    Check(SetInformationJobObject(child_job.value,
                        JobObjectExtendedLimitInformation, &child_job_limits,
                        sizeof(child_job_limits)),
                        "SetInformationJobObject(LocalService API child kill-on-close)");
                    STARTUPINFOW child_startup{};
                    child_startup.cb = sizeof(child_startup);
                    PROCESS_INFORMATION child_info{};
                    if (!CreateProcessW(module_path.c_str(), child_command.data(),
                            nullptr, nullptr, FALSE,
                            CREATE_SUSPENDED | CREATE_NO_WINDOW,
                            nullptr, g_staging_path.c_str(),
                            &child_startup, &child_info)) {
                        throw std::runtime_error(
                            "CreateProcessW(LocalService API child) failed;win32=" +
                            std::to_string(GetLastError()));
                    }
                    ChildHandle child_process{child_info.hProcess};
                    ChildHandle child_thread{child_info.hThread};
                    if (!AssignProcessToJobObject(child_job.value,
                            child_process.value)) {
                        const DWORD error = GetLastError();
                        TerminateProcess(child_process.value, ERROR_PROCESS_ABORTED);
                        WaitForSingleObject(child_process.value, 5000);
                        throw std::runtime_error(
                            "AssignProcessToJobObject(LocalService API child) failed;win32=" +
                            std::to_string(error));
                    }
                    BOOL child_in_job = FALSE;
                    Check(IsProcessInJob(child_process.value, child_job.value,
                        &child_in_job) && child_in_job,
                        "IsProcessInJob(LocalService API child)");
                    const DWORD previous_suspend_count =
                        ResumeThread(child_thread.value);
                    if (previous_suspend_count == static_cast<DWORD>(-1)) {
                        const DWORD error = GetLastError();
                        TerminateProcess(child_process.value, ERROR_PROCESS_ABORTED);
                        WaitForSingleObject(child_process.value, 5000);
                        throw std::runtime_error(
                            "ResumeThread(LocalService API child) failed;win32=" +
                            std::to_string(error));
                    }
                    const DWORD child_wait = WaitForSingleObject(
                        child_process.value, 10000);
                    if (child_wait != WAIT_OBJECT_0) {
                        const DWORD error = child_wait == WAIT_FAILED
                            ? GetLastError() : WAIT_TIMEOUT;
                        TerminateProcess(child_process.value, ERROR_PROCESS_ABORTED);
                        WaitForSingleObject(child_process.value, 5000);
                        throw std::runtime_error(
                            "LocalService API child did not exit within its bounded wait;win32=" +
                            std::to_string(error));
                    }
                    DWORD child_exit_code = MAXDWORD;
                    Check(GetExitCodeProcess(child_process.value, &child_exit_code),
                        "GetExitCodeProcess(LocalService API child)");
                    AppendServiceReport(
                        L"localservice-create-appcontainer-token-child-process=completed;pid=" +
                        std::to_wstring(child_info.dwProcessId) +
                        L";job-contained=1;exit-code=" +
                        std::to_wstring(child_exit_code));
                    if (child_exit_code != ERROR_SUCCESS)
                        throw std::runtime_error(
                            "LocalService API child diagnostic failed;exit-code=" +
                            std::to_string(child_exit_code));
                }

                // The SYSTEM broker opens the exact source token with
                // TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY before
                // calling this helper. Repeat the same helper call from the
                // LocalService process with progressively broader source-handle
                // rights. This isolates a possible source-token handle-access
                // requirement from the caller's security context.
                auto probe_appcontainer_source_access = [&](const wchar_t* label,
                        DWORD desired_access) {
                    ScopedTokenHandle candidate_source;
                    SetLastError(ERROR_SUCCESS);
                    if (!OpenProcessToken(GetCurrentProcess(), desired_access,
                            &candidate_source.value)) {
                        AppendServiceReport(L"localservice-create-appcontainer-token-" +
                            std::wstring(label) + L"=source-open-failed;win32=" +
                            std::to_wstring(GetLastError()));
                        return;
                    }
                    HANDLE candidate_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL candidate_created = create_appcontainer_token(
                        candidate_source.value, &security, &candidate_raw);
                    const DWORD candidate_error = candidate_created
                        ? ERROR_SUCCESS : GetLastError();
                    ScopedTokenHandle candidate_appcontainer;
                    candidate_appcontainer.value = candidate_raw;
                    DWORD candidate_is_appcontainer = 0;
                    DWORD candidate_returned = 0;
                    const BOOL candidate_query_ok = candidate_created &&
                        candidate_raw && GetTokenInformation(candidate_raw,
                            TokenIsAppContainer, &candidate_is_appcontainer,
                            sizeof(candidate_is_appcontainer), &candidate_returned);
                    AppendServiceReport(L"localservice-create-appcontainer-token-" +
                        std::wstring(label) + L"=" +
                        std::wstring(candidate_created ? L"success" : L"failed") +
                        L";win32=" + std::to_wstring(candidate_error) +
                        L";is-appcontainer=" +
                        std::to_wstring(candidate_query_ok && candidate_is_appcontainer ? 1 : 0) +
                        L";query-win32=" +
                        std::to_wstring(candidate_query_ok ? ERROR_SUCCESS : GetLastError()));
                };
                probe_appcontainer_source_access(L"assign-primary-handle",
                    TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY);
                probe_appcontainer_source_access(L"all-access-handle", TOKEN_ALL_ACCESS);
            }
        }
    }
    // CreateAppContainerToken also prepares the per-session Object Manager
    // directories. Keep a narrowly scoped package directory handle alive so
    // the subsequent CreateProcessW attempt can test the existing-directory path.
    HANDLE precreated_package_directory = nullptr;
    HANDLE precreated_rpc_control_directory = nullptr;
    using NtOpenDirectoryObjectFunction = NTSTATUS (NTAPI*)(
        PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES);
    using NtCreateDirectoryObjectFunction = NTSTATUS (NTAPI*)(
        PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES);
    using NtQuerySecurityObjectFunction = NTSTATUS (NTAPI*)(
        HANDLE, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR, ULONG, PULONG);
    HMODULE object_ntdll = GetModuleHandleW(L"ntdll.dll");
    auto nt_open_directory = object_ntdll
        ? reinterpret_cast<NtOpenDirectoryObjectFunction>(
            GetProcAddress(object_ntdll, "NtOpenDirectoryObject"))
        : nullptr;
    auto nt_create_directory = object_ntdll
        ? reinterpret_cast<NtCreateDirectoryObjectFunction>(
            GetProcAddress(object_ntdll, "NtCreateDirectoryObject"))
        : nullptr;
    auto nt_query_security = object_ntdll
        ? reinterpret_cast<NtQuerySecurityObjectFunction>(
            GetProcAddress(object_ntdll, "NtQuerySecurityObject"))
        : nullptr;
    if (!nt_open_directory || !nt_create_directory || !nt_query_security) {
        AppendServiceReport(L"localservice-appcontainer-object-namespace=nt-export-missing");
    } else {
        DWORD session_id = 0;
        if (!ProcessIdToSessionId(GetCurrentProcessId(), &session_id)) {
            AppendServiceReport(L"localservice-appcontainer-object-namespace=session-query-failed;win32=" +
                std::to_wstring(GetLastError()));
        } else {
            const std::wstring parent_path = L"\\Sessions\\" +
                std::to_wstring(session_id) + L"\\AppContainerNamedObjects";
            const std::wstring child_path = parent_path + L"\\" + SidText(package_sid.value);
            auto open_object_directory = [&](const std::wstring& object_path, ACCESS_MASK desired_access,
                    HANDLE* output) {
                UNICODE_STRING object_name{};
                object_name.Buffer = const_cast<PWSTR>(object_path.c_str());
                object_name.Length = static_cast<USHORT>(object_path.size() * sizeof(wchar_t));
                object_name.MaximumLength = static_cast<USHORT>(object_name.Length + sizeof(wchar_t));
                OBJECT_ATTRIBUTES object_attributes{};
                object_attributes.Length = sizeof(object_attributes);
                object_attributes.ObjectName = &object_name;
                object_attributes.Attributes = OBJ_CASE_INSENSITIVE;
                return nt_open_directory(output, desired_access, &object_attributes);
            };
            constexpr ACCESS_MASK kDirectoryQuery = 0x0001;
            constexpr ACCESS_MASK kDirectoryTraverse = 0x0002;
            constexpr ACCESS_MASK kDirectoryCreateObject = 0x0004;
            constexpr ACCESS_MASK kDirectoryCreateSubdirectory = 0x0008;
            constexpr ACCESS_MASK kDirectorySpecificAll = 0x000F;
            constexpr ACCESS_MASK kDirectoryFullAccess = 0x000F000F;

            // Evaluate the captured Object Manager DACLs against an impersonation
            // duplicate of this exact SCM LocalService process token. AccessCheck
            // is observational only; it does not open or modify the named objects.
            HANDLE accesscheck_process_token = nullptr;
            HANDLE accesscheck_impersonation_token = nullptr;
            DWORD accesscheck_token_error = ERROR_SUCCESS;
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
                    &accesscheck_process_token)) {
                accesscheck_token_error = GetLastError();
            } else if (!DuplicateTokenEx(accesscheck_process_token, TOKEN_QUERY,
                    nullptr, SecurityImpersonation, TokenImpersonation,
                    &accesscheck_impersonation_token)) {
                accesscheck_token_error = GetLastError();
            }
            if (accesscheck_process_token) CloseHandle(accesscheck_process_token);
            auto report_restricted_dacl_access = [&](const wchar_t* label,
                    PSECURITY_DESCRIPTOR descriptor) {
                if (!descriptor || !accesscheck_impersonation_token) {
                    AppendServiceReport(L"localservice-appcontainer-object-dacl-accesscheck-" +
                        std::wstring(label) + L"=unavailable;win32=" +
                        std::to_wstring(accesscheck_token_error));
                    return;
                }
                // Use the documented generic mapping for Object Manager
                // directories. The prior 0x2000F combined mask covered
                // READ_CONTROL plus directory-specific rights, not the complete
                // STANDARD_RIGHTS_REQUIRED set. Keep each standard right
                // independently visible and add MAXIMUM_ALLOWED as a read-only
                // summary of the DACL's effective grant.
                const ACCESS_MASK desired_accesses[] = {
                    kDirectoryCreateObject,
                    kDirectoryCreateSubdirectory,
                    READ_CONTROL | kDirectoryQuery | kDirectoryTraverse,
                    READ_CONTROL,
                    DELETE,
                    WRITE_DAC,
                    WRITE_OWNER,
                    SYNCHRONIZE,
                    0x000F0000, // STANDARD_RIGHTS_REQUIRED
                    kDirectorySpecificAll,
                    kDirectoryFullAccess,
                    MAXIMUM_ALLOWED,
                    GENERIC_READ,
                    GENERIC_WRITE,
                    GENERIC_EXECUTE,
                    GENERIC_ALL
                };
                const wchar_t* access_labels[] = {
                    L"create-object",
                    L"create-subdirectory",
                    L"read-query-traverse",
                    L"read-control",
                    L"delete",
                    L"write-dac",
                    L"write-owner",
                    L"synchronize",
                    L"standard-rights-required",
                    L"directory-specific-all",
                    L"directory-full-access",
                    L"maximum-allowed",
                    L"generic-read",
                    L"generic-write",
                    L"generic-execute",
                    L"generic-all"
                };
                GENERIC_MAPPING mapping{};
                mapping.GenericRead = READ_CONTROL | kDirectoryQuery;
                mapping.GenericWrite = 0x00020000 | kDirectoryCreateObject |
                    kDirectoryCreateSubdirectory; // STANDARD_RIGHTS_WRITE
                mapping.GenericExecute = 0x00020000 | kDirectoryTraverse; // STANDARD_RIGHTS_EXECUTE
                mapping.GenericAll = kDirectoryFullAccess;
                for (size_t index = 0; index < std::size(desired_accesses); ++index) {
                    // AccessCheck expects generic bits to have been mapped by
                    // the caller. Map a local copy so the generic-right probes
                    // exercise the directory-specific mapping instead of
                    // passing GENERIC_* through as invalid access bits.
                    ACCESS_MASK mapped_desired_access = desired_accesses[index];
                    MapGenericMask(&mapped_desired_access, &mapping);
                    std::vector<ULONG_PTR> privilege_storage(512);
                    DWORD privilege_storage_bytes = static_cast<DWORD>(
                        privilege_storage.size() * sizeof(ULONG_PTR));
                    DWORD granted_access = 0;
                    BOOL access_status = FALSE;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL checked = AccessCheck(descriptor,
                        accesscheck_impersonation_token, mapped_desired_access,
                        &mapping,
                        reinterpret_cast<PPRIVILEGE_SET>(privilege_storage.data()),
                        &privilege_storage_bytes, &granted_access, &access_status);
                    const DWORD check_error = checked ? ERROR_SUCCESS : GetLastError();
                    std::wstringstream result;
                    result << L"api=" << (checked ? L"success" : L"failed")
                           << L";allowed=" << (checked && access_status ? 1 : 0)
                           << L";desired=0x" << std::hex << std::uppercase
                           << desired_accesses[index]
                           << L";mapped=0x" << mapped_desired_access
                           << L";granted=0x" << granted_access
                           << L";win32=" << std::dec << check_error;
                    AppendServiceReport(
                        L"localservice-appcontainer-object-dacl-accesscheck-" +
                        std::wstring(label) + L"-" + access_labels[index] +
                        L"=" + result.str());
                }
            };
            HANDLE parent_create_handle = nullptr;
            const NTSTATUS parent_create_status = open_object_directory(
                parent_path, kDirectoryCreateSubdirectory, &parent_create_handle);
            std::wstringstream parent_create_text;
            parent_create_text << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(parent_create_status);
            AppendServiceReport(L"localservice-appcontainer-object-parent-create-subdirectory=ntstatus=" +
                parent_create_text.str());
            if (parent_create_handle) CloseHandle(parent_create_handle);

            HANDLE parent_read_handle = nullptr;
            const NTSTATUS parent_read_status = open_object_directory(
                parent_path, READ_CONTROL | kDirectoryQuery | kDirectoryTraverse,
                &parent_read_handle);
            std::wstringstream parent_read_text;
            parent_read_text << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(parent_read_status);
            AppendServiceReport(L"localservice-appcontainer-object-parent-read=ntstatus=" +
                parent_read_text.str());
            if (parent_read_handle) {
                constexpr SECURITY_INFORMATION parent_security_information =
                    OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                    DACL_SECURITY_INFORMATION;
                ULONG needed = 0;
                NTSTATUS query_status = nt_query_security(parent_read_handle,
                    parent_security_information, nullptr, 0, &needed);
                if (needed != 0) {
                    std::vector<BYTE> descriptor(needed);
                    query_status = nt_query_security(parent_read_handle,
                        parent_security_information,
                        reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
                        static_cast<ULONG>(descriptor.size()), &needed);
                    if (query_status >= 0) {
                        LPWSTR descriptor_text = nullptr;
                        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                                reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
                                SDDL_REVISION_1, parent_security_information,
                                &descriptor_text, nullptr)) {
                            AppendServiceReport(L"localservice-appcontainer-object-parent-sddl=" +
                                std::wstring(descriptor_text));
                            LocalFree(descriptor_text);
                        }
                        report_restricted_dacl_access(L"parent",
                            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()));
                    }
                }
                std::wstringstream query_text;
                query_text << L"0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(query_status);
                AppendServiceReport(L"localservice-appcontainer-object-parent-query-security=ntstatus=" +
                    query_text.str());
                CloseHandle(parent_read_handle);
            }

            HANDLE parent_all_access_handle = nullptr;
            const NTSTATUS parent_all_access_status = open_object_directory(
                parent_path, kDirectoryFullAccess | READ_CONTROL, &parent_all_access_handle);
            std::wstringstream parent_all_access_text;
            parent_all_access_text << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(parent_all_access_status);
            AppendServiceReport(L"localservice-appcontainer-object-parent-all-access=ntstatus=" +
                parent_all_access_text.str());
            if (parent_all_access_handle) CloseHandle(parent_all_access_handle);

            const std::wstring session_base_path = L"\\Sessions\\" +
                std::to_wstring(session_id) + L"\\BaseNamedObjects";
            const std::wstring base_named_objects_path =
                session_id == 0 ? L"\\BaseNamedObjects" : session_base_path;
            HANDLE base_named_objects_handle = nullptr;
            const NTSTATUS base_named_objects_status = open_object_directory(
                base_named_objects_path, kDirectoryFullAccess | READ_CONTROL,
                &base_named_objects_handle);
            std::wstringstream base_named_objects_text;
            base_named_objects_text << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(base_named_objects_status);
            AppendServiceReport(L"localservice-appcontainer-base-named-objects-all-access=ntstatus=" +
                base_named_objects_text.str());
            if (base_named_objects_handle) {
                ULONG base_needed = 0;
                NTSTATUS base_query_status = nt_query_security(base_named_objects_handle,
                    DACL_SECURITY_INFORMATION, nullptr, 0, &base_needed);
                if (base_needed != 0) {
                    std::vector<BYTE> base_descriptor(base_needed);
                    base_query_status = nt_query_security(base_named_objects_handle,
                        DACL_SECURITY_INFORMATION,
                        reinterpret_cast<PSECURITY_DESCRIPTOR>(base_descriptor.data()),
                        static_cast<ULONG>(base_descriptor.size()), &base_needed);
                    if (base_query_status >= 0) {
                        LPWSTR base_descriptor_text = nullptr;
                        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                                reinterpret_cast<PSECURITY_DESCRIPTOR>(base_descriptor.data()),
                                SDDL_REVISION_1, DACL_SECURITY_INFORMATION,
                                &base_descriptor_text, nullptr)) {
                            AppendServiceReport(L"localservice-appcontainer-base-named-objects-sddl=" +
                                std::wstring(base_descriptor_text));
                            LocalFree(base_descriptor_text);
                        }
                    }
                }
                std::wstringstream base_query_text;
                base_query_text << L"0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(base_query_status);
                AppendServiceReport(L"localservice-appcontainer-base-named-objects-query-security=ntstatus=" +
                    base_query_text.str());
                CloseHandle(base_named_objects_handle);
            }

            UNICODE_STRING package_directory_name{};
            package_directory_name.Buffer = const_cast<PWSTR>(child_path.c_str());
            package_directory_name.Length = static_cast<USHORT>(child_path.size() * sizeof(wchar_t));
            package_directory_name.MaximumLength = static_cast<USHORT>(
                package_directory_name.Length + sizeof(wchar_t));
            const std::wstring service_sid_for_object_directory =
                LookupServiceSid(g_service_name);
            const std::wstring package_sid_for_object_directory = SidText(package_sid.value);
            const std::wstring object_directory_sddl =
                L"D:(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;" +
                service_sid_for_object_directory + L")(A;;GA;;;" +
                package_sid_for_object_directory + L")"
                L"(A;OICI;GA;;;SY)(A;OICI;GA;;;LS)(A;OICI;GA;;;" +
                service_sid_for_object_directory + L")(A;OICI;GA;;;" +
                package_sid_for_object_directory + L")";
            PSECURITY_DESCRIPTOR object_directory_descriptor = nullptr;
            if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
                    object_directory_sddl.c_str(), SDDL_REVISION_1,
                    &object_directory_descriptor, nullptr))
                throw std::runtime_error("ConvertStringSecurityDescriptorToSecurityDescriptorW(AppContainer object directory) failed with Win32 error " +
                    std::to_string(GetLastError()));

            OBJECT_ATTRIBUTES package_directory_attributes{};
            package_directory_attributes.Length = sizeof(package_directory_attributes);
            package_directory_attributes.ObjectName = &package_directory_name;
            package_directory_attributes.Attributes = OBJ_CASE_INSENSITIVE | OBJ_OPENIF;
            package_directory_attributes.SecurityDescriptor = object_directory_descriptor;
            HANDLE package_directory = nullptr;
            const NTSTATUS package_directory_create_status = nt_create_directory(
                &package_directory, kDirectoryFullAccess | READ_CONTROL,
                &package_directory_attributes);
            LocalFree(object_directory_descriptor);
            std::wstringstream package_directory_create_text;
            package_directory_create_text << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(package_directory_create_status);
            AppendServiceReport(L"localservice-appcontainer-object-package-directory-create-or-open=ntstatus=" +
                package_directory_create_text.str());
            if (package_directory) {
                constexpr SECURITY_INFORMATION package_security_information =
                    OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                    DACL_SECURITY_INFORMATION;
                ULONG object_descriptor_bytes = 0;
                NTSTATUS object_query_status = nt_query_security(package_directory,
                    package_security_information, nullptr, 0, &object_descriptor_bytes);
                if (object_descriptor_bytes != 0) {
                    std::vector<BYTE> object_descriptor(object_descriptor_bytes);
                    object_query_status = nt_query_security(package_directory,
                        package_security_information,
                        reinterpret_cast<PSECURITY_DESCRIPTOR>(object_descriptor.data()),
                        static_cast<ULONG>(object_descriptor.size()), &object_descriptor_bytes);
                    if (object_query_status >= 0) {
                        LPWSTR object_descriptor_text = nullptr;
                        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                                reinterpret_cast<PSECURITY_DESCRIPTOR>(object_descriptor.data()),
                                SDDL_REVISION_1, package_security_information,
                                &object_descriptor_text, nullptr)) {
                            AppendServiceReport(L"localservice-appcontainer-object-package-directory-sddl=" +
                                std::wstring(object_descriptor_text));
                            LocalFree(object_descriptor_text);
                        }
                        report_restricted_dacl_access(L"package",
                            reinterpret_cast<PSECURITY_DESCRIPTOR>(object_descriptor.data()));
                    }
                }
                std::wstringstream object_query_text;
                object_query_text << L"0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(object_query_status);
                AppendServiceReport(L"localservice-appcontainer-object-package-directory-query-security=ntstatus=" +
                    object_query_text.str());
            }
            if (package_directory_create_status >= 0 && package_directory) {
                precreated_package_directory = package_directory;
                AppendServiceReport(L"localservice-appcontainer-object-package-directory-held-open=1");
            } else if (package_directory) {
                CloseHandle(package_directory);
            }

            HANDLE package_directory_read = nullptr;
            const NTSTATUS package_directory_status = open_object_directory(
                child_path, kDirectoryFullAccess, &package_directory_read);
            std::wstringstream package_directory_text;
            package_directory_text << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(package_directory_status);
            AppendServiceReport(L"localservice-appcontainer-object-package-directory-open=ntstatus=" +
                package_directory_text.str());
            if (package_directory_read) CloseHandle(package_directory_read);
            if (accesscheck_impersonation_token) {
                CloseHandle(accesscheck_impersonation_token);
                accesscheck_impersonation_token = nullptr;
            }

            HANDLE package_directory_sacl = nullptr;
            const NTSTATUS package_directory_sacl_status = open_object_directory(
                child_path, kDirectoryQuery | ACCESS_SYSTEM_SECURITY,
                &package_directory_sacl);
            std::wstringstream package_directory_sacl_text;
            package_directory_sacl_text << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(package_directory_sacl_status);
            AppendServiceReport(L"localservice-appcontainer-object-package-directory-sacl-access=ntstatus=" +
                package_directory_sacl_text.str());
            if (package_directory_sacl) CloseHandle(package_directory_sacl);

            if (precreated_package_directory) {
                const std::wstring rpc_control_name = L"RPC Control";
                UNICODE_STRING rpc_control_unicode{};
                rpc_control_unicode.Buffer = const_cast<PWSTR>(rpc_control_name.c_str());
                rpc_control_unicode.Length = static_cast<USHORT>(
                    rpc_control_name.size() * sizeof(wchar_t));
                rpc_control_unicode.MaximumLength = static_cast<USHORT>(
                    rpc_control_unicode.Length + sizeof(wchar_t));
                OBJECT_ATTRIBUTES rpc_control_attributes{};
                rpc_control_attributes.Length = sizeof(rpc_control_attributes);
                rpc_control_attributes.RootDirectory = precreated_package_directory;
                rpc_control_attributes.ObjectName = &rpc_control_unicode;
                rpc_control_attributes.Attributes = OBJ_CASE_INSENSITIVE | OBJ_OPENIF;
                const NTSTATUS rpc_control_status = nt_create_directory(
                    &precreated_rpc_control_directory,
                    kDirectoryFullAccess | READ_CONTROL, &rpc_control_attributes);
                std::wstringstream rpc_control_text;
                rpc_control_text << L"0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(rpc_control_status);
                AppendServiceReport(L"localservice-appcontainer-object-rpc-control-create-or-open=ntstatus=" +
                    rpc_control_text.str());
            }

            // Inspect the exact Object Manager handles passed to NtCreateLowBoxToken.
            // This is diagnostic-only: it records object names/types and granted
            // access without changing either handle or its security descriptor.
            using NtQueryObjectFunction = NTSTATUS (NTAPI*)(
                HANDLE, ULONG, PVOID, ULONG, PULONG);
            struct ObjectBasicInformationProbe {
                ULONG Attributes;
                ACCESS_MASK GrantedAccess;
                ULONG HandleCount;
                ULONG PointerCount;
                ULONG PagedPoolCharge;
                ULONG NonPagedPoolCharge;
                ULONG Reserved[3];
                ULONG NameInfoSize;
                ULONG TypeInfoSize;
                ULONG SecurityDescriptorSize;
                LARGE_INTEGER CreationTime;
            };
            struct ObjectNameInformationProbe { UNICODE_STRING Name; };
            HMODULE query_object_ntdll = GetModuleHandleW(L"ntdll.dll");
            auto nt_query_object = query_object_ntdll
                ? reinterpret_cast<NtQueryObjectFunction>(
                    GetProcAddress(query_object_ntdll, "NtQueryObject"))
                : nullptr;
            auto report_object_handle = [&](const wchar_t* label, HANDLE handle) {
                if (!nt_query_object || !handle) {
                    AppendServiceReport(L"localservice-appcontainer-object-handle-" +
                        std::wstring(label) + L"=query-unavailable");
                    return;
                }
                ObjectBasicInformationProbe basic{};
                ULONG returned = 0;
                const NTSTATUS basic_status = nt_query_object(
                    handle, 0, &basic, sizeof(basic), &returned);
                std::wstringstream basic_text;
                basic_text << L"0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(basic_status);
                std::wstring name = L"unavailable";
                std::wstring type = L"unavailable";
                std::vector<BYTE> name_buffer(4096);
                const NTSTATUS name_status = nt_query_object(
                    handle, 1, name_buffer.data(),
                    static_cast<ULONG>(name_buffer.size()), &returned);
                if (name_status >= 0) {
                    const auto* info = reinterpret_cast<const ObjectNameInformationProbe*>(
                        name_buffer.data());
                    if (info->Name.Buffer && info->Name.Length)
                        name.assign(info->Name.Buffer,
                            info->Name.Length / sizeof(wchar_t));
                }
                std::vector<BYTE> type_buffer(4096);
                const NTSTATUS type_status = nt_query_object(
                    handle, 2, type_buffer.data(),
                    static_cast<ULONG>(type_buffer.size()), &returned);
                if (type_status >= 0) {
                    const auto* info = reinterpret_cast<const ObjectNameInformationProbe*>(
                        type_buffer.data());
                    if (info->Name.Buffer && info->Name.Length)
                        type.assign(info->Name.Buffer,
                            info->Name.Length / sizeof(wchar_t));
                }
                std::wstringstream line;
                line << L"localservice-appcontainer-object-handle-" << label
                    << L"=basic-ntstatus=" << basic_text.str()
                    << L";granted-access=0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(basic.GrantedAccess)
                    << L";name-ntstatus=0x" << static_cast<unsigned long>(name_status)
                    << L";name=" << name
                    << L";type-ntstatus=0x" << static_cast<unsigned long>(type_status)
                    << L";type=" << type;
                AppendServiceReport(line.str());
            };
            report_object_handle(L"package-directory", precreated_package_directory);
            report_object_handle(L"rpc-control-directory", precreated_rpc_control_directory);

            // Non-mutating access-right probe: the earlier handle inspection
            // confirmed only the basic directory rights. Check whether the
            // LocalService caller can obtain the standard rights that may be
            // needed when CreateAppContainerToken prepares or secures these
            // namespace directories. No security descriptor is changed.
            auto probe_object_directory_right = [&](const wchar_t* label,
                    const std::wstring& object_path, ACCESS_MASK desired) {
                HANDLE probe_handle = nullptr;
                const NTSTATUS status = open_object_directory(
                    object_path, desired, &probe_handle);
                std::wstringstream status_text;
                status_text << L"0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(status);
                std::wstringstream desired_text;
                desired_text << L"0x" << std::hex << std::uppercase
                    << static_cast<unsigned long>(desired);
                AppendServiceReport(L"localservice-appcontainer-object-right-" +
                    std::wstring(label) + L";desired=" + desired_text.str() +
                    L";ntstatus=" + status_text.str());
                if (probe_handle) CloseHandle(probe_handle);
            };
            const std::wstring rpc_control_path = child_path + L"\\RPC Control";
            for (const auto& target : {
                    std::pair<const wchar_t*, const std::wstring*>{
                        L"parent", &parent_path},
                    std::pair<const wchar_t*, const std::wstring*>{
                        L"package", &child_path},
                    std::pair<const wchar_t*, const std::wstring*>{
                        L"rpc-control", &rpc_control_path}}) {
                probe_object_directory_right(
                    (std::wstring(target.first) + L"-write-dac").c_str(),
                    *target.second, WRITE_DAC);
                probe_object_directory_right(
                    (std::wstring(target.first) + L"-write-owner").c_str(),
                    *target.second, WRITE_OWNER);
                probe_object_directory_right(
                    (std::wstring(target.first) + L"-delete").c_str(),
                    *target.second, DELETE);
                probe_object_directory_right(
                    (std::wstring(target.first) + L"-combined-standard").c_str(),
                    *target.second, WRITE_DAC | WRITE_OWNER | DELETE);
            }

            // Diagnostic: repeat native LowBox construction with the two
            // Object Manager directory handles that CreateAppContainerToken
            // normally prepares and captures (package namespace + RPC Control).
            // The earlier LocalService native-token proof passed zero handles;
            // this distinguishes token creation from namespace-handle capture.
            if (precreated_package_directory && precreated_rpc_control_directory &&
                    nt_create_lowbox_token) {
                ScopedTokenHandle namespace_source_token;
                if (!OpenProcessToken(GetCurrentProcess(),
                        TOKEN_QUERY | TOKEN_DUPLICATE, &namespace_source_token.value)) {
                    AppendServiceReport(L"localservice-nt-lowbox-with-object-handles=source-open-failed;win32=" +
                        std::to_wstring(GetLastError()));
                } else {
                    HANDLE namespace_handles[2] = {
                        precreated_package_directory,
                        precreated_rpc_control_directory
                    };
                    ScopedTokenHandle namespace_lowbox_token;
                    const NTSTATUS namespace_status = nt_create_lowbox_token(
                        &namespace_lowbox_token.value, namespace_source_token.value,
                        TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
                        nullptr, security.AppContainerSid, security.CapabilityCount,
                        security.Capabilities, 2, namespace_handles);
                    std::wstringstream namespace_status_text;
                    namespace_status_text << L"0x" << std::hex << std::uppercase
                        << static_cast<unsigned long>(namespace_status);
                    DWORD namespace_is_appcontainer = 0;
                    DWORD namespace_returned = 0;
                    const BOOL namespace_query_ok =
                        namespace_status >= 0 && namespace_lowbox_token.value &&
                        GetTokenInformation(namespace_lowbox_token.value,
                            TokenIsAppContainer, &namespace_is_appcontainer,
                            sizeof(namespace_is_appcontainer), &namespace_returned);
                    AppendServiceReport(L"localservice-nt-lowbox-with-object-handles=" +
                        std::wstring(namespace_status >= 0 && namespace_lowbox_token.value
                            ? L"created" : L"failed") +
                        L";ntstatus=" + namespace_status_text.str() +
                        L";is-appcontainer=" +
                        std::to_wstring(namespace_query_ok && namespace_is_appcontainer ? 1 : 0) +
                        L";query-win32=" +
                        std::to_wstring(namespace_query_ok ? ERROR_SUCCESS : GetLastError()));
                }
            } else {
                AppendServiceReport(L"localservice-nt-lowbox-with-object-handles=prerequisite-missing");
            }

            if (precreated_package_directory) {
                using CreateAppContainerTokenFunction = BOOL (WINAPI*)(
                    HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
                HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
                auto create_appcontainer_token_retry = kernelbase
                    ? reinterpret_cast<CreateAppContainerTokenFunction>(
                        GetProcAddress(kernelbase, "CreateAppContainerToken"))
                    : nullptr;
                ScopedTokenHandle retry_source_token;
                if (!create_appcontainer_token_retry) {
                    AppendServiceReport(L"localservice-create-appcontainer-token-after-object-precreate=export-missing");
                } else if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
                        &retry_source_token.value)) {
                    AppendServiceReport(L"localservice-create-appcontainer-token-after-object-precreate=source-open-failed;win32=" +
                        std::to_wstring(GetLastError()));
                } else {
                    HANDLE retry_appcontainer_token = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL retry_created = create_appcontainer_token_retry(
                        retry_source_token.value, &security, &retry_appcontainer_token);
                    const DWORD retry_error = retry_created ? ERROR_SUCCESS : GetLastError();
                    AppendServiceReport(L"localservice-create-appcontainer-token-after-object-precreate=" +
                        std::wstring(retry_created ? L"success" : L"failed") +
                        L";win32=" + std::to_wstring(retry_error));
                    if (retry_appcontainer_token) CloseHandle(retry_appcontainer_token);
                }
            }
        }
    }
    SIZE_T attribute_bytes = 0;
    SetLastError(ERROR_SUCCESS);
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_bytes);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || attribute_bytes == 0)
        throw std::runtime_error("InitializeProcThreadAttributeList sizing failed");
    std::vector<BYTE> attribute_storage(attribute_bytes);
    auto* attribute_list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attribute_storage.data());
    Check(InitializeProcThreadAttributeList(attribute_list, 1, 0, &attribute_bytes),
        "InitializeProcThreadAttributeList(LocalService AppContainer)");
    struct AttributeListCleanup {
        LPPROC_THREAD_ATTRIBUTE_LIST value;
        ~AttributeListCleanup() { if (value) DeleteProcThreadAttributeList(value); }
    } attribute_cleanup{attribute_list};
    Check(UpdateProcThreadAttribute(attribute_list, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
        &security, sizeof(security), nullptr, nullptr),
        "UpdateProcThreadAttribute(SECURITY_CAPABILITIES)");

    // LocalService cannot create a named window station: Windows permits
    // only Administrators to supply lpwinsta to CreateWindowStationW. The
    // LocalSystem bootstrap has already installed the temporary Session 0
    // station DACL. SetUserObjectSecurity documents setting the DACL component,
    // but the protection control bit is not preserved on this user object; verify
    // the exact explicit ACE allow-list instead. Do not replace it again from this
    // restricted token: that was the access-denied failure in #1275/#1276.
    HWINSTA service_station = GetProcessWindowStation();
    Check(service_station != nullptr, "GetProcessWindowStation(AppContainer host)");
    AppendServiceReport(DescribeUserObjectSecurity(service_station, L"LocalService-host-window-station-before-validation"));
    ScopedUserObjectDaclRestore station_dacl_restore(
        service_station, g_report_path + L".station-dacl.bin");
    SECURITY_INFORMATION station_security_information = DACL_SECURITY_INFORMATION;
    DWORD station_descriptor_bytes = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL station_sized = GetUserObjectSecurity(
        service_station, &station_security_information, nullptr, 0, &station_descriptor_bytes);
    const DWORD station_sizing_error = GetLastError();
    if (station_sized || station_sizing_error != ERROR_INSUFFICIENT_BUFFER ||
        station_descriptor_bytes == 0 || station_descriptor_bytes > 65536)
        throw std::runtime_error("GetUserObjectSecurity(prepared Session 0 station DACL sizing) failed with Win32 error " +
            std::to_string(station_sizing_error));
    std::vector<BYTE> station_security_descriptor(station_descriptor_bytes);
    Check(GetUserObjectSecurity(service_station, &station_security_information,
        reinterpret_cast<PSECURITY_DESCRIPTOR>(station_security_descriptor.data()),
        static_cast<DWORD>(station_security_descriptor.size()), &station_descriptor_bytes),
        "GetUserObjectSecurity(prepared Session 0 station DACL)");
    auto* prepared_station_descriptor =
        reinterpret_cast<PSECURITY_DESCRIPTOR>(station_security_descriptor.data());
    if (!IsValidSecurityDescriptor(prepared_station_descriptor))
        throw std::runtime_error("LocalService-prepared Session 0 station security descriptor is invalid");
    SECURITY_DESCRIPTOR_CONTROL station_control = 0;
    DWORD station_revision = 0;
    Check(GetSecurityDescriptorControl(prepared_station_descriptor, &station_control, &station_revision),
        "GetSecurityDescriptorControl(prepared Session 0 station DACL)");
    if ((station_control & SE_DACL_PRESENT) == 0)
        throw std::runtime_error("LocalService-prepared Session 0 station descriptor does not report a present DACL");
    BOOL station_dacl_present = FALSE, station_dacl_defaulted = FALSE;
    PACL prepared_station_dacl = nullptr;
    Check(GetSecurityDescriptorDacl(prepared_station_descriptor, &station_dacl_present,
        &prepared_station_dacl, &station_dacl_defaulted),
        "GetSecurityDescriptorDacl(prepared Session 0 station DACL)");
    if (!station_dacl_present || !prepared_station_dacl || !IsValidAcl(prepared_station_dacl))
        throw std::runtime_error("LocalService-prepared Session 0 station DACL is absent or invalid");
    bool package_station_access = false;
    bool service_station_access = false;
    bool local_service_station_access = false;
    bool restricted_code_station_access = false;
    bool administrators_station_access = false;
    bool system_station_access = false;
    for (DWORD ace_index = 0; ace_index < prepared_station_dacl->AceCount; ++ace_index) {
        void* raw_ace = nullptr;
        Check(GetAce(prepared_station_dacl, ace_index, &raw_ace),
            "GetAce(prepared Session 0 station DACL)");
        auto* header = static_cast<ACE_HEADER*>(raw_ace);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || header->AceFlags != 0 ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + 8) {
            std::string ace_details =
                "prepared Session 0 station DACL ACE " + std::to_string(ace_index) +
                " has unexpected metadata: type=" + std::to_string(header->AceType) +
                ", flags=" + std::to_string(header->AceFlags) +
                ", size=" + std::to_string(header->AceSize);
            if (header->AceType == ACCESS_ALLOWED_ACE_TYPE &&
                header->AceSize >= offsetof(ACCESS_ALLOWED_ACE, SidStart) + 8) {
                auto* diagnostic_allow = static_cast<ACCESS_ALLOWED_ACE*>(raw_ace);
                ace_details += ", mask=" + std::to_string(diagnostic_allow->Mask);
                PSID diagnostic_sid = &diagnostic_allow->SidStart;
                if (IsValidSid(diagnostic_sid) && header->AceSize >=
                    offsetof(ACCESS_ALLOWED_ACE, SidStart) + GetLengthSid(diagnostic_sid)) {
                    const std::wstring diagnostic_sid_text = SidText(diagnostic_sid);
                    const int utf8_length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                        diagnostic_sid_text.data(), static_cast<int>(diagnostic_sid_text.size()),
                        nullptr, 0, nullptr, nullptr);
                    if (utf8_length <= 0)
                        throw std::runtime_error("WideCharToMultiByte(ACE SID diagnostic sizing) failed");
                    std::string diagnostic_sid_utf8(static_cast<size_t>(utf8_length), '\0');
                    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                        diagnostic_sid_text.data(), static_cast<int>(diagnostic_sid_text.size()),
                        diagnostic_sid_utf8.data(), utf8_length, nullptr, nullptr) != utf8_length)
                        throw std::runtime_error("WideCharToMultiByte(ACE SID diagnostic) failed");
                    ace_details += ", sid=" + diagnostic_sid_utf8;
                }
            }
            throw std::runtime_error(ace_details);
        }
        auto* allow = static_cast<ACCESS_ALLOWED_ACE*>(raw_ace);
        PSID ace_sid = &allow->SidStart;
        if (!IsValidSid(ace_sid) || header->AceSize <
            offsetof(ACCESS_ALLOWED_ACE, SidStart) + GetLengthSid(ace_sid))
            throw std::runtime_error("prepared Session 0 station DACL contains an invalid or truncated SID");
        if (EqualSid(ace_sid, package_sid.value)) {
            if (package_station_access || allow->Mask != 0x20327)
                throw std::runtime_error("prepared AppContainer station ACE is duplicated or has an unexpected access mask");
            package_station_access = true;
        } else if (EqualSid(ace_sid, service_sid_raw.value)) {
            if (service_station_access || allow->Mask != 0x0006032F)
                throw std::runtime_error("prepared restricted-service station ACE is duplicated or has an unexpected access mask");
            service_station_access = true;
        } else if (IsWellKnownSid(ace_sid, WinLocalServiceSid)) {
            // The LocalService ACE is read back with the exact mask specified
            // in the prepared station SDDL (0x000F037F).
            if (local_service_station_access || allow->Mask != 0x000F037F)
                throw std::runtime_error("prepared LocalService station ACE is duplicated or has an unexpected access mask");
            local_service_station_access = true;
        } else if (IsWellKnownSid(ace_sid, WinRestrictedCodeSid)) {
            if (restricted_code_station_access || allow->Mask != 0x000F037F)
                throw std::runtime_error("prepared Restricted Code station ACE is duplicated or has an unexpected access mask");
            restricted_code_station_access = true;
        } else if (IsWellKnownSid(ace_sid, WinBuiltinAdministratorsSid)) {
            if (administrators_station_access || allow->Mask != 0x00000100)
                throw std::runtime_error("prepared Administrators station ACE is duplicated or has an unexpected access mask");
            administrators_station_access = true;
        } else if (IsWellKnownSid(ace_sid, WinLocalSystemSid)) {
            if (system_station_access || allow->Mask != 0x00000023)
                throw std::runtime_error("prepared LocalSystem station ACE is duplicated or has an unexpected access mask");
            system_station_access = true;
        } else {
            const std::wstring unexpected_sid = SidText(ace_sid);
            throw std::runtime_error(
                "prepared Session 0 station DACL contains unexpected SID " +
                [&]() {
                    if (unexpected_sid.size() > static_cast<size_t>(INT_MAX))
                        throw std::runtime_error("unexpected SID diagnostic is too large");
                    const int input_length = static_cast<int>(unexpected_sid.size());
                    const int output_length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                        unexpected_sid.data(), input_length, nullptr, 0, nullptr, nullptr);
                    if (output_length <= 0)
                        throw std::runtime_error("WideCharToMultiByte(unexpected SID sizing) failed");
                    std::string utf8(static_cast<size_t>(output_length), '\0');
                    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, unexpected_sid.data(),
                        input_length, utf8.data(), output_length, nullptr, nullptr) != output_length)
                        throw std::runtime_error("WideCharToMultiByte(unexpected SID) failed");
                    return utf8;
                }() +
                " at ACE " + std::to_string(ace_index) +
                " with mask " + std::to_string(allow->Mask));
        }
    }
    if (prepared_station_dacl->AceCount != 6 || !package_station_access ||
        !service_station_access || !local_service_station_access ||
        !restricted_code_station_access || !administrators_station_access || !system_station_access)
        throw std::runtime_error("LocalService-prepared station DACL does not match the exact six-ACE allow-list");
    AppendServiceReport(L"station-dacl=verified-prepared-by-LocalService");


    const std::wstring private_desktop_name =
        L"midSunday-AppContainer-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring desktop_sddl =
        L"O:LSG:LSD:P(A;;0xF01FF;;;LS)(A;;0xF01FF;;;" + package_sid_text +
        L")(A;;0xF01FF;;;" + service_sid + L")(A;;0xF01FF;;;RC)(A;;0x00000081;;;SY)S:(ML;;NW;;;LW)";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> desktop_descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(desktop_sddl.c_str(),
        SDDL_REVISION_1, &desktop_descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(private AppContainer desktop)");
    SECURITY_ATTRIBUTES desktop_attributes{};
    desktop_attributes.nLength = sizeof(desktop_attributes);
    desktop_attributes.lpSecurityDescriptor = desktop_descriptor.value;
    desktop_attributes.bInheritHandle = FALSE;
    ScopedDesktopHandle private_desktop;
    private_desktop.value = CreateDesktopW(private_desktop_name.c_str(), nullptr, nullptr, 0,
        0x000F01FF, &desktop_attributes);
    Check(private_desktop.value != nullptr, "CreateDesktopW(private AppContainer desktop)");
    desktop_descriptor.CloseChecked("LocalFree(private AppContainer desktop descriptor)");
    const std::wstring appcontainer_desktop_path = private_desktop_name;
    HWINSTA broker_process_station = GetProcessWindowStation();
    Check(broker_process_station != nullptr, "GetProcessWindowStation(SYSTEM broker target station)");
    const std::wstring broker_station_name = UserObjectName(
        broker_process_station, "GetUserObjectInformationW(SYSTEM broker target station)");
    const std::wstring system_broker_desktop_path = broker_station_name + L"\\" + private_desktop_name;
    AppendServiceReport(L"system-broker-desktop-path=" + system_broker_desktop_path);
    AppendServiceReport(DescribeUserObjectSecurity(private_desktop.value, L"private-appcontainer-desktop"));

    // Microsoft documents CreateProcess from the caller's own security
    // context for SECURITY_CAPABILITIES. Test that exact model directly inside
    // the restricted LocalService process; prior CreateProcessW controls ran
    // from the LocalSystem broker and therefore did not test this caller token.
    STARTUPINFOEXW local_service_startup{};
    local_service_startup.StartupInfo.cb = sizeof(local_service_startup);
    local_service_startup.StartupInfo.lpDesktop =
        const_cast<LPWSTR>(appcontainer_desktop_path.c_str());
    local_service_startup.lpAttributeList = attribute_list;
    const std::wstring local_service_command =
        L"\"" + g_fixture_path + L"\" --write-staging-marker \"" +
        g_appcontainer_private_marker + L"\"";
    std::vector<wchar_t> local_service_mutable_command(
        local_service_command.begin(), local_service_command.end());
    local_service_mutable_command.push_back(L'\0');
    // Isolate the SECURITY_CAPABILITIES launch boundary using the exact
    // SCM-created restricted LocalService caller, executable, command line,
    // working directory, and target desktop. This ordinary child is only
    // created suspended and immediately terminated; it is diagnostic only.
    STARTUPINFOW local_service_baseline_startup{};
    local_service_baseline_startup.cb = sizeof(local_service_baseline_startup);
    local_service_baseline_startup.lpDesktop =
        const_cast<LPWSTR>(appcontainer_desktop_path.c_str());
    std::vector<wchar_t> local_service_baseline_command(
        local_service_command.begin(), local_service_command.end());
    local_service_baseline_command.push_back(L'\0');
    PROCESS_INFORMATION local_service_baseline_child{};
    if (CreateProcessW(nullptr, local_service_baseline_command.data(),
            nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
            g_staging_path.c_str(), &local_service_baseline_startup,
            &local_service_baseline_child)) {
        const BOOL terminated = TerminateProcess(
            local_service_baseline_child.hProcess, ERROR_PROCESS_ABORTED);
        const DWORD wait = WaitForSingleObject(local_service_baseline_child.hProcess, 5000);
        CloseHandle(local_service_baseline_child.hThread);
        CloseHandle(local_service_baseline_child.hProcess);
        if (!terminated || wait != WAIT_OBJECT_0)
            throw std::runtime_error("LocalService ordinary baseline child cleanup failed");
        AppendServiceReport(L"localservice-baseline-same-desktop=create-terminated");
    } else {
        const DWORD baseline_error = GetLastError();
        AppendServiceReport(L"localservice-baseline-same-desktop=failed;win32=" +
            std::to_wstring(baseline_error));
    }

    // Keep the AppContainer attribute unchanged but inherit the service's
    // existing desktop. Comparing this with the authoritative target-desktop
    // attempt isolates desktop selection from AppContainer token creation.
    STARTUPINFOEXW local_service_inherited_desktop_startup{};
    local_service_inherited_desktop_startup.StartupInfo.cb =
        sizeof(local_service_inherited_desktop_startup);
    local_service_inherited_desktop_startup.StartupInfo.lpDesktop = nullptr;
    local_service_inherited_desktop_startup.lpAttributeList = attribute_list;
    std::vector<wchar_t> local_service_inherited_desktop_command(
        local_service_command.begin(), local_service_command.end());
    local_service_inherited_desktop_command.push_back(L'\0');
    PROCESS_INFORMATION local_service_inherited_desktop_child{};
    if (CreateProcessW(nullptr, local_service_inherited_desktop_command.data(),
            nullptr, nullptr, FALSE,
            CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
            nullptr, g_staging_path.c_str(),
            &local_service_inherited_desktop_startup.StartupInfo,
            &local_service_inherited_desktop_child)) {
        const BOOL terminated = TerminateProcess(
            local_service_inherited_desktop_child.hProcess, ERROR_PROCESS_ABORTED);
        const DWORD wait = WaitForSingleObject(
            local_service_inherited_desktop_child.hProcess, 5000);
        CloseHandle(local_service_inherited_desktop_child.hThread);
        CloseHandle(local_service_inherited_desktop_child.hProcess);
        if (!terminated || wait != WAIT_OBJECT_0)
            throw std::runtime_error("LocalService inherited-desktop AppContainer control cleanup failed");
        AppendServiceReport(L"localservice-appcontainer-inherited-desktop=create-terminated");
    } else {
        const DWORD inherited_error = GetLastError();
        AppendServiceReport(L"localservice-appcontainer-inherited-desktop=failed;win32=" +
            std::to_wstring(inherited_error));
    }

    // Compare CreateProcessAsUserW against the direct CreateProcessW
    // SECURITY_CAPABILITIES path while keeping the same restricted LocalService
    // caller, primary token, attribute list, desktop, command and working folder.
    // This is diagnostic only: the child is created suspended and terminated.
    ScopedTokenHandle local_service_asuser_token;
    if (!OpenProcessToken(GetCurrentProcess(),
            TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
            &local_service_asuser_token.value)) {
        AppendServiceReport(L"localservice-asuser-appcontainer-source-token=failed;win32=" +
            std::to_wstring(GetLastError()));
    } else {
        std::vector<wchar_t> local_service_asuser_command(
            local_service_command.begin(), local_service_command.end());
        local_service_asuser_command.push_back(L'\0');
        STARTUPINFOEXW local_service_asuser_startup{};
        local_service_asuser_startup.StartupInfo.cb =
            sizeof(local_service_asuser_startup);
        local_service_asuser_startup.StartupInfo.lpDesktop =
            const_cast<LPWSTR>(appcontainer_desktop_path.c_str());
        local_service_asuser_startup.lpAttributeList = attribute_list;
        PROCESS_INFORMATION local_service_asuser_child{};
        ScopedLowBoxChild local_service_asuser_guard;
        SetLastError(ERROR_SUCCESS);
        const BOOL asuser_created = CreateProcessAsUserW(
            local_service_asuser_token.value, nullptr,
            local_service_asuser_command.data(), nullptr, nullptr, FALSE,
            CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
            nullptr, g_staging_path.c_str(),
            &local_service_asuser_startup.StartupInfo,
            &local_service_asuser_child);
        const DWORD asuser_error = asuser_created ? ERROR_SUCCESS : GetLastError();
        if (asuser_created) {
            local_service_asuser_guard.process = local_service_asuser_child.hProcess;
            local_service_asuser_guard.thread = local_service_asuser_child.hThread;
            local_service_asuser_child.hProcess = nullptr;
            local_service_asuser_child.hThread = nullptr;
            if (!TerminateProcess(local_service_asuser_guard.process,
                    ERROR_PROCESS_ABORTED))
                throw std::runtime_error("TerminateProcess(LocalService CreateProcessAsUserW AppContainer diagnostic) failed with Win32 error " +
                    std::to_string(GetLastError()));
            const DWORD asuser_wait = WaitForSingleObject(
                local_service_asuser_guard.process, 5000);
            if (asuser_wait != WAIT_OBJECT_0)
                throw std::runtime_error("LocalService CreateProcessAsUserW AppContainer diagnostic child did not stop");
            local_service_asuser_guard.stopped = true;
        }
        AppendServiceReport(L"localservice-asuser-appcontainer-create=" +
            std::wstring(asuser_created ? L"created-and-terminated" : L"failed") +
            L";win32=" + std::to_wstring(asuser_error));
        local_service_asuser_token.CloseChecked(
            "CloseHandle(LocalService CreateProcessAsUserW diagnostic token)");
    }

    PROCESS_INFORMATION local_service_child{};
    if (CreateProcessW(nullptr, local_service_mutable_command.data(),
            nullptr, nullptr, FALSE,
            CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
            nullptr, g_staging_path.c_str(),
            &local_service_startup.StartupInfo, &local_service_child)) {
        AppendServiceReport(L"localservice-direct-appcontainer-create=created-suspended");
        (void)TerminateProcess(local_service_child.hProcess, ERROR_PROCESS_ABORTED);
        (void)WaitForSingleObject(local_service_child.hProcess, 5000);
        CloseHandle(local_service_child.hThread);
        CloseHandle(local_service_child.hProcess);
    } else {
        AppendServiceReport(L"localservice-direct-appcontainer-create=failed;win32=" +
            std::to_wstring(GetLastError()));
    }

    // Diagnostic only: test whether the SCM-created restricted token's
    // disabled process-creation privileges explain the AppContainer launch
    // denial. Each attempt restores the exact previous privilege state before
    // the service continues; this is not a proposed production privilege grant.
    auto run_privilege_probe = [&](const wchar_t* label,
            std::initializer_list<const wchar_t*> privilege_names) {
        struct PrivilegeBuffer {
            DWORD PrivilegeCount = 0;
            LUID_AND_ATTRIBUTES Privileges[2]{};
        };
        struct PrivilegeRestore {
            HANDLE token = nullptr;
            PrivilegeBuffer previous{};
            bool active = false;
            ~PrivilegeRestore() {
                if (active && token)
                    (void)AdjustTokenPrivileges(token, FALSE,
                        reinterpret_cast<PTOKEN_PRIVILEGES>(&previous), 0, nullptr, nullptr);
            }
            bool RestoreNow(DWORD* error) {
                if (!active) { if (error) *error = ERROR_SUCCESS; return true; }
                SetLastError(ERROR_SUCCESS);
                const BOOL restored = AdjustTokenPrivileges(token, FALSE,
                    reinterpret_cast<PTOKEN_PRIVILEGES>(&previous), 0, nullptr, nullptr);
                const DWORD result = restored ? GetLastError() : GetLastError();
                if (error) *error = result;
                if (restored && result == ERROR_SUCCESS) active = false;
                return restored && result == ERROR_SUCCESS;
            }
        };

        ScopedTokenHandle adjustment_token;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES,
                &adjustment_token.value)) {
            AppendServiceReport(L"localservice-appcontainer-privilege-probe-" +
                std::wstring(label) + L"=token-open-failed;win32=" +
                std::to_wstring(GetLastError()));
            return;
        }

        PrivilegeBuffer requested{};
        for (const wchar_t* name : privilege_names) {
            if (requested.PrivilegeCount >= 2) {
                AppendServiceReport(L"localservice-appcontainer-privilege-probe-" +
                    std::wstring(label) + L"=too-many-privileges");
                return;
            }
            LUID luid{};
            if (!LookupPrivilegeValueW(nullptr, name, &luid)) {
                AppendServiceReport(L"localservice-appcontainer-privilege-probe-" +
                    std::wstring(label) + L"=lookup-failed;win32=" +
                    std::to_wstring(GetLastError()));
                return;
            }
            requested.Privileges[requested.PrivilegeCount].Luid = luid;
            requested.Privileges[requested.PrivilegeCount].Attributes = SE_PRIVILEGE_ENABLED;
            ++requested.PrivilegeCount;
        }
        if (requested.PrivilegeCount == 0) return;

        PrivilegeRestore restore{};
        restore.token = adjustment_token.value;
        DWORD previous_bytes = sizeof(restore.previous);
        SetLastError(ERROR_SUCCESS);
        const BOOL adjusted = AdjustTokenPrivileges(adjustment_token.value, FALSE,
            reinterpret_cast<PTOKEN_PRIVILEGES>(&requested), sizeof(requested),
            reinterpret_cast<PTOKEN_PRIVILEGES>(&restore.previous), &previous_bytes);
        const DWORD adjust_error = GetLastError();
        restore.active = restore.previous.PrivilegeCount != 0;
        if (!adjusted || adjust_error == ERROR_NOT_ALL_ASSIGNED) {
            DWORD restore_error = ERROR_SUCCESS;
            const bool restored = restore.RestoreNow(&restore_error);
            AppendServiceReport(L"localservice-appcontainer-privilege-probe-" +
                std::wstring(label) + L"=adjust-failed;win32=" +
                std::to_wstring(adjust_error) + L";partial-restore=" +
                std::to_wstring(restored ? 1 : 0) + L";restore-win32=" +
                std::to_wstring(restore_error));
            if (!restored)
                throw std::runtime_error("could not restore partial token privilege adjustment");
            return;
        }

        std::vector<wchar_t> command(local_service_command.begin(), local_service_command.end());
        command.push_back(L'\0');
        PROCESS_INFORMATION child{};
        const BOOL created = CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE,
            CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
            g_staging_path.c_str(), &local_service_startup.StartupInfo, &child);
        const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
        BOOL terminated = TRUE;
        DWORD wait = WAIT_OBJECT_0;
        DWORD cleanup_error = ERROR_SUCCESS;
        if (created) {
            terminated = TerminateProcess(child.hProcess, ERROR_PROCESS_ABORTED);
            cleanup_error = terminated ? ERROR_SUCCESS : GetLastError();
            wait = WaitForSingleObject(child.hProcess, 5000);
            if (wait != WAIT_OBJECT_0 && cleanup_error == ERROR_SUCCESS)
                cleanup_error = GetLastError();
            CloseHandle(child.hThread);
            CloseHandle(child.hProcess);
        }

        DWORD restore_error = ERROR_SUCCESS;
        const bool restored = restore.RestoreNow(&restore_error);
        AppendServiceReport(L"localservice-appcontainer-privilege-probe-" +
            std::wstring(label) + L"=adjusted;create=" +
            std::wstring(created ? L"created-suspended" : L"failed") +
            L";create-win32=" + std::to_wstring(create_error) +
            L";child-cleanup=" + std::to_wstring(terminated && wait == WAIT_OBJECT_0 ? 1 : 0) +
            L";child-cleanup-win32=" + std::to_wstring(cleanup_error) +
            L";restore=" + std::to_wstring(restored ? 1 : 0) +
            L";restore-win32=" + std::to_wstring(restore_error));
        if (!restored)
            throw std::runtime_error("could not restore token privileges after AppContainer launch probe");
        if (created && (!terminated || wait != WAIT_OBJECT_0))
            throw std::runtime_error("AppContainer privilege diagnostic child cleanup failed");
    };
    if (ReadFile(g_report_path).find(L"localservice-direct-appcontainer-create=created-suspended") == std::wstring::npos) {
        run_privilege_probe(L"assign-primary", {SE_ASSIGNPRIMARYTOKEN_NAME});
        run_privilege_probe(L"increase-quota", {SE_INCREASE_QUOTA_NAME});
        run_privilege_probe(L"both", {SE_ASSIGNPRIMARYTOKEN_NAME, SE_INCREASE_QUOTA_NAME});
    } else {
        AppendServiceReport(L"localservice-appcontainer-privilege-probes=skipped-direct-launch-succeeded");
    }

    if (precreated_rpc_control_directory) {
        CloseHandle(precreated_rpc_control_directory);
        precreated_rpc_control_directory = nullptr;
    }
    if (precreated_package_directory) {
        CloseHandle(precreated_package_directory);
        precreated_package_directory = nullptr;
    }

    // The LocalSystem broker obtains the primary token directly from the
    // SCM-identified service process. No token handle value is published
    // through the report file or passed on a service command line.
    AppendServiceReport(L"broker-source-token-handoff=none;broker-opens-scm-process-token");

    // Bounded rendezvous: let the LocalSystem broker attempt the documented
    // CreateProcessAsUserW + SECURITY_CAPABILITIES path with this exact token.
    const std::wstring broker_complete_path = g_staging_path + L"\\appcontainer-broker-complete.txt";
    const std::wstring broker_result_path = g_staging_path + L"\\appcontainer-broker-result.txt";
    if (GetFileAttributesW(broker_complete_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // Finish SCM startup before asking the SYSTEM broker to authenticate
        // this service process. SCM does not publish dwProcessId reliably
        // while a service remains START_PENDING; reporting RUNNING here makes
        // the authoritative process-object binding available without trusting
        // a PID supplied by the service or harness.
        if (!ReportStatus(SERVICE_RUNNING, NO_ERROR, 0, 0))
            throw std::runtime_error("SetServiceStatus(RUNNING before broker authentication) failed;win32=" +
                std::to_string(GetLastError()));
        AppendServiceReport(L"service-status=running-before-broker-authentication");
        AppendServiceReport(L"broker-ready=1");
        ConnectToSystemBrokerPipe();
        bool broker_result_received = false;
        for (int attempt = 0; attempt < 300; ++attempt) {
            const DWORD result_attributes = GetFileAttributesW(broker_result_path.c_str());
            if (result_attributes != INVALID_FILE_ATTRIBUTES && !(result_attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                broker_result_received = true;
                break;
            }
            Sleep(100);
        }
        if (!broker_result_received)
            throw std::runtime_error("timed out waiting for the LocalSystem restricted-token broker probe");
        if (!DeleteFileW(broker_result_path.c_str()))
            throw std::runtime_error("could not remove the consumed LocalSystem broker result marker");
        AppendServiceReport(L"broker-result=received");
    } else {
        AppendServiceReport(L"broker-probe=already-completed");
    }
    const bool system_broker_passed =
        ReadFile(g_report_path).find(L"system-broker=passed") != std::wstring::npos;
    if (!system_broker_passed) {
        AppendServiceReport(L"appcontainer=LocalSystem-broker-failed");
        station_dacl_restore.RestoreChecked();
        AppendServiceReport(L"appcontainer-host-station-dacl=restored");
        private_desktop.CloseChecked("CloseDesktop(private AppContainer desktop after failed SYSTEM broker)");
        throw std::runtime_error("LocalSystem broker failed to create and verify the AppContainer child; see system-broker report");
    }
    AppendServiceReport(L"appcontainer=verified-by-LocalSystem-broker-with-exact-restricted-LocalService-token");
    // Keep the narrowly-scoped station DACL in place through the subsequent
    // crash-recovery restart. The harness restores the saved original DACL
    // after the crash-recovery proof, using the dedicated cleanup service.
    // Restoring here would remove LocalService's WRITE_DAC access and make
    // re-preparation impossible without broadening permissions.
    station_dacl_restore.DisarmAfterHandoff();
    AppendServiceReport(L"appcontainer-host-station-dacl=restoration-deferred-to-harness-cleanup");
    private_desktop.CloseChecked("CloseDesktop(private AppContainer desktop after SYSTEM broker)");
}

static BOOL ReportStatus(DWORD state, DWORD error = NO_ERROR, DWORD hint = 0,
    DWORD service_specific_error = 0) {
    if (!g_status_handle) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    SERVICE_STATUS status{};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = state;
    status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0;
    status.dwWin32ExitCode = error;
    status.dwServiceSpecificExitCode = service_specific_error;
    status.dwWaitHint = hint;
    return SetServiceStatus(g_status_handle, &status);
}
static DWORD WINAPI ControlHandler(DWORD control, DWORD, LPVOID, LPVOID) {
    if (control == SERVICE_CONTROL_STOP) {
        ReportStatus(SERVICE_STOP_PENDING, NO_ERROR, 5000);
        (void)g_stop_event.Signal();
    }
    return NO_ERROR;
}
static void AppendServiceReport(const std::wstring& line) {
    std::wofstream out(std::filesystem::path(g_report_path), std::ios::app);
    if (!out) throw std::runtime_error("cannot append service report");
    out << line << L"\n"; out.flush();
    if (!out) throw std::runtime_error("cannot flush service report");
}
// Keep LocalService handshake observations out of the concurrently appended
// SYSTEM broker report. Separate files avoid cross-process append races while
// preserving the exact three-client closure and zero-response assertions.
static void AppendHandshakeClientReport(const std::wstring& line) {
    const std::wstring path = g_report_path + L".handshake-client";
    std::wofstream out(std::filesystem::path(path), std::ios::app);
    if (!out) throw std::runtime_error("cannot append handshake client report");
    out << line << L"\n";
    out.flush();
    if (!out) throw std::runtime_error("cannot flush handshake client report");
}
static void AppendLifecycleClientReport(const std::wstring& line) {
    const std::wstring path = g_report_path + L".lifecycle-client";
    std::wofstream out(std::filesystem::path(path), std::ios::app);
    if (!out) throw std::runtime_error("cannot append lifecycle client report");
    out << line << L"\n";
    out.flush();
    if (!out) throw std::runtime_error("cannot flush lifecycle client report");
}
static unsigned short ReadU16(const BYTE* p) { return static_cast<unsigned short>(p[0] | (static_cast<unsigned short>(p[1]) << 8)); }
static unsigned int ReadU32(const BYTE* p) {
    return static_cast<unsigned int>(p[0]) | (static_cast<unsigned int>(p[1]) << 8) |
        (static_cast<unsigned int>(p[2]) << 16) | (static_cast<unsigned int>(p[3]) << 24);
}
static unsigned long long ReadU64(const BYTE* p) {
    unsigned long long value = 0; for (int i=7; i>=0; --i) value=(value<<8)|p[i]; return value;
}
static std::vector<PACE_HEADER> ValidateAclAceSequence(PACL acl, const char* label) {
    if (!acl)
        throw std::runtime_error(std::string(label) + " has a null ACL pointer");
    const uintptr_t begin = reinterpret_cast<uintptr_t>(acl);
    if (begin % alignof(DWORD) != 0)
        throw std::runtime_error(std::string(label) + " ACL pointer is not DWORD-aligned");
    if (acl->AclSize < sizeof(ACL))
        throw std::runtime_error(std::string(label) + " has an invalid ACL size");
    if (acl->AclRevision != ACL_REVISION && acl->AclRevision != ACL_REVISION_DS)
        throw std::runtime_error(std::string(label) + " ACL revision is unsupported");
    if (acl->Sbz1 != 0 || acl->Sbz2 != 0)
        throw std::runtime_error(std::string(label) + " ACL reserved fields are nonzero");
    if (acl->AclSize % alignof(DWORD) != 0)
        throw std::runtime_error(std::string(label) + " ACL size is not DWORD-aligned");
    if (static_cast<size_t>(acl->AclSize) > UINTPTR_MAX - begin ||
        begin > UINTPTR_MAX - sizeof(ACL))
        throw std::runtime_error(std::string(label) + " ACL address range overflowed");
    const uintptr_t first_ace = begin + sizeof(ACL);
    const uintptr_t end = begin + acl->AclSize;
    uintptr_t cursor = first_ace;
    const size_t ace_storage_bytes = static_cast<size_t>(end - first_ace);
    const size_t maximum_ace_count = ace_storage_bytes / sizeof(ACE_HEADER);
    if (static_cast<size_t>(acl->AceCount) > maximum_ace_count)
        throw std::runtime_error(std::string(label) + " ACL AceCount cannot fit in its declared ACE storage");
    std::vector<PACE_HEADER> entries;
    entries.reserve(acl->AceCount);
    for (WORD index = 0; index < acl->AceCount; ++index) {
        if (cursor > end || end - cursor < sizeof(ACE_HEADER))
            throw std::runtime_error(std::string(label) + " ACL AceCount exceeds its bounded ACE storage");
        auto* current = reinterpret_cast<PACE_HEADER>(cursor);
        const size_t ace_size = current->AceSize;
        if (ace_size < sizeof(ACE_HEADER) || ace_size % alignof(DWORD) != 0 ||
            ace_size > end - cursor)
            throw std::runtime_error(std::string(label) + " ACL contains a truncated or mis-sized ACE");
        entries.push_back(current);
        cursor += ace_size;
    }
    return entries;
}
static size_t GetAclAceAvailableBytes(PACL acl, PACE_HEADER header, const char* label) {
    if (!header)
        throw std::runtime_error(std::string(label) + " has a null ACE pointer");
    const auto entries = ValidateAclAceSequence(acl, label);
    const uintptr_t begin = reinterpret_cast<uintptr_t>(acl);
    const uintptr_t end = begin + acl->AclSize;
    const uintptr_t address = reinterpret_cast<uintptr_t>(header);
    if (address % alignof(DWORD) != 0)
        throw std::runtime_error(std::string(label) + " ACE pointer is misaligned");
    if (std::find(entries.begin(), entries.end(), header) == entries.end())
        throw std::runtime_error(std::string(label) + " ACE pointer is not a declared ACL entry boundary");
    if (address < begin + sizeof(ACL) || address >= end)
        throw std::runtime_error(std::string(label) + " ACE pointer is outside the ACL extent");
    return static_cast<size_t>(end - address);
}
static bool HasExactAceFlags(PACE_HEADER header, BYTE expected) noexcept {
    return header && header->AceFlags == expected;
}
static PSID ValidateAllowedAceSid(PACE_HEADER header, size_t available, const char* label) {
    constexpr size_t sid_offset = offsetof(ACCESS_ALLOWED_ACE, SidStart);
    constexpr size_t minimum_sid_header = offsetof(SID, SubAuthority);
    if (!header)
        throw std::runtime_error(std::string(label) + " has a null ACE header");
    if (header->AceType != ACCESS_ALLOWED_ACE_TYPE ||
        header->AceSize < sid_offset + minimum_sid_header || header->AceSize > available)
        throw std::runtime_error(std::string(label) + " is not a complete, ACL-bounded simple allow ACE");
    auto* ace = reinterpret_cast<ACCESS_ALLOWED_ACE*>(header);
    PSID sid = &ace->SidStart;
    if (reinterpret_cast<uintptr_t>(sid) % alignof(DWORD) != 0)
        throw std::runtime_error(std::string(label) + " SID is not DWORD-aligned");
    const auto* sid_header = reinterpret_cast<const SID*>(sid);
    if (sid_header->Revision != SID_REVISION ||
        sid_header->SubAuthorityCount > SID_MAX_SUB_AUTHORITIES)
        throw std::runtime_error(std::string(label) + " SID header is invalid");
    const size_t sid_length = minimum_sid_header +
        static_cast<size_t>(sid_header->SubAuthorityCount) * sizeof(DWORD);
    if (sid_length != static_cast<size_t>(header->AceSize) - sid_offset ||
        !IsValidSid(sid) || GetLengthSid(sid) != sid_length)
        throw std::runtime_error(std::string(label) + " SID does not exactly fill its ACE payload or is malformed");
    return sid;
}
static PSID ValidateAllowedAceSid(PACL acl, PACE_HEADER header, const char* label) {
    return ValidateAllowedAceSid(header, GetAclAceAvailableBytes(acl, header, label), label);
}

static void RunAceFlagContractSelfTest() {
    ACE_HEADER header{};
    header.AceFlags = 0;
    if (!HasExactAceFlags(&header, 0) ||
        HasExactAceFlags(&header, OBJECT_INHERIT_ACE|CONTAINER_INHERIT_ACE))
        throw std::runtime_error("non-inheriting ACE flag contract failed");

    const BYTE inherited_flags = OBJECT_INHERIT_ACE|CONTAINER_INHERIT_ACE;
    header.AceFlags = inherited_flags;
    if (!HasExactAceFlags(&header, inherited_flags) ||
        HasExactAceFlags(&header, 0))
        throw std::runtime_error("staging-directory ACE inheritance flag contract failed");

    // Exhaust the complete BYTE domain: only the two exact policy values
    // are accepted, and every other flag combination must fail closed.
    for (unsigned int candidate = 0; candidate <= 0xFF; ++candidate) {
        const BYTE flags = static_cast<BYTE>(candidate);
        header.AceFlags = flags;
        if (HasExactAceFlags(&header, 0) != (flags == 0) ||
            HasExactAceFlags(&header, inherited_flags) != (flags == inherited_flags))
            throw std::runtime_error("ACE flag validator violated the exhaustive byte-domain contract");
    }
    if (HasExactAceFlags(nullptr, 0))
        throw std::runtime_error("ACE flag validator accepted a null header");
}

static void RunAllowedAceSidContractSelfTest() {
    constexpr size_t sid_offset = offsetof(ACCESS_ALLOWED_ACE, SidStart);
    constexpr size_t sid_header_size = offsetof(SID, SubAuthority);
    constexpr size_t sid_size = sid_header_size + sizeof(DWORD);
    constexpr size_t ace_size = sid_offset + sid_size;
    std::vector<BYTE> synthetic_acl(sizeof(ACL) + ace_size + 2 * sizeof(DWORD));
    auto* acl = reinterpret_cast<PACL>(synthetic_acl.data());
    acl->AclRevision = ACL_REVISION;
    acl->Sbz1 = 0;
    acl->AclSize = static_cast<WORD>(synthetic_acl.size());
    acl->AceCount = 1;
    acl->Sbz2 = 0;
    auto* header = reinterpret_cast<PACE_HEADER>(synthetic_acl.data() + sizeof(ACL));
    header->AceType = ACCESS_ALLOWED_ACE_TYPE;
    header->AceFlags = 0;
    header->AceSize = static_cast<WORD>(ace_size);
    auto* ace = reinterpret_cast<ACCESS_ALLOWED_ACE*>(header);
    ace->Mask = FILE_ALL_ACCESS;
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    Check(InitializeSid(&ace->SidStart, &authority, 1), "InitializeSid(allow-ACE self-test)");
    *GetSidSubAuthority(&ace->SidStart, 0) = 42;
    PSID parsed = ValidateAllowedAceSid(acl, header, "valid synthetic allow ACE");
    if (!EqualSid(parsed, &ace->SidStart))
        throw std::runtime_error("valid synthetic allow ACE returned a different SID");

    auto expect_rejected = [&](PACE_HEADER candidate, const char* label) {
        bool rejected = false;
        try { (void)ValidateAllowedAceSid(acl, candidate, label); }
        catch (const std::exception&) { rejected = true; }
        if (!rejected)
            throw std::runtime_error(std::string(label) + " was unexpectedly accepted");
    };
    auto expect_current_rejected = [&](const char* label) {
        expect_rejected(header, label);
    };

    // Both supported ACL revisions are accepted for the simple ACE forms
    // this verifier permits.
    acl->AclRevision = ACL_REVISION_DS;
    (void)ValidateAllowedAceSid(acl, header, "valid DS-revision synthetic ACL");
    acl->AclRevision = ACL_REVISION;

    header->AceType = ACCESS_DENIED_ACE_TYPE;
    expect_current_rejected("deny ACE self-test");
    // Exhaust the complete ACE-type BYTE domain. The parser deliberately
    // supports only the simple ACCESS_ALLOWED_ACE representation.
    for (unsigned int candidate = 0; candidate <= 0xFF; ++candidate) {
        const BYTE type = static_cast<BYTE>(candidate);
        header->AceType = type;
        if (type == ACCESS_ALLOWED_ACE_TYPE) {
            PSID accepted = ValidateAllowedAceSid(
                acl, header, "supported simple allow ACE type");
            if (!EqualSid(accepted, &ace->SidStart))
                throw std::runtime_error("supported ACE type returned an unexpected SID");
        } else {
            expect_current_rejected("unsupported ACE type exhaustive self-test");
        }
    }
    header->AceType = ACCESS_ALLOWED_ACE_TYPE;

    const WORD valid_size = header->AceSize;
    auto* synthetic_sid = reinterpret_cast<SID*>(&ace->SidStart);
    const BYTE valid_count = synthetic_sid->SubAuthorityCount;
    // Exercise the lower-level parser's own null and extent preconditions,
    // independently of the ACL snapshot wrapper.
    bool null_header_rejected = false;
    try { (void)ValidateAllowedAceSid(static_cast<PACE_HEADER>(nullptr), size_t{0},
        "null ACE header self-test"); }
    catch (const std::exception&) { null_header_rejected = true; }
    if (!null_header_rejected)
        throw std::runtime_error("simple allow-ACE SID parser accepted a null header");

    PSID exact_extent_sid = ValidateAllowedAceSid(
        header, valid_size, "exact ACE extent self-test");
    if (!EqualSid(exact_extent_sid, &ace->SidStart))
        throw std::runtime_error("exact ACE extent did not preserve the validated SID");
    bool short_extent_rejected = false;
    try {
        (void)ValidateAllowedAceSid(header, valid_size - sizeof(DWORD),
            "short ACE extent self-test");
    } catch (const std::exception&) {
        short_extent_rejected = true;
    }
    if (!short_extent_rejected)
        throw std::runtime_error("simple allow-ACE SID parser accepted an extent shorter than AceSize");

    // A structurally in-range SID header can still claim more subauthority
    // bytes than the ACE actually contains. Reject that mismatch before
    // calling the Windows SID validation helpers.
    synthetic_sid->SubAuthorityCount = static_cast<BYTE>(valid_count + 1);
    expect_current_rejected("SID-subauthority-payload-overrun self-test");
    synthetic_sid->SubAuthorityCount = 0;
    expect_current_rejected("SID-empty-count-with-nonempty-payload self-test");
    synthetic_sid->SubAuthorityCount = valid_count;

    header->AceSize = static_cast<WORD>(sid_offset + sid_header_size - 1);
    expect_current_rejected("truncated SID-header ACE self-test");
    header->AceSize = valid_size;

    header->AceSize = static_cast<WORD>(valid_size + sizeof(DWORD));
    expect_current_rejected("padded SID-payload ACE self-test");
    header->AceSize = valid_size;

    const BYTE valid_revision = synthetic_sid->Revision;
    synthetic_sid->Revision = static_cast<BYTE>(SID_REVISION + 1);
    expect_current_rejected("invalid SID-revision ACE self-test");
    synthetic_sid->Revision = valid_revision;

    synthetic_sid->SubAuthorityCount = static_cast<BYTE>(SID_MAX_SUB_AUTHORITIES + 1);
    expect_current_rejected("excessive SID-subauthority ACE self-test");
    synthetic_sid->SubAuthorityCount = valid_count;

    // ACL metadata must describe a supported revision and the actual ACE list.
    acl->AclRevision = static_cast<BYTE>(ACL_REVISION + 1);
    expect_current_rejected("unsupported ACL-revision self-test");
    acl->AclRevision = ACL_REVISION;

    const WORD valid_count_entries = acl->AceCount;
    acl->AceCount = 0;
    expect_current_rejected("zero ACL AceCount self-test");
    acl->AceCount = static_cast<WORD>(valid_count_entries + 1);
    expect_current_rejected("excessive ACL AceCount self-test");
    acl->AceCount = valid_count_entries;

    // The snapshot helper must reject impossible counts before reserving a
    // vector based on attacker-controlled metadata.
    const auto valid_snapshot = ValidateAclAceSequence(acl, "valid snapshot self-test");
    if (valid_snapshot.size() != 1 || valid_snapshot[0] != header)
        throw std::runtime_error("valid ACL snapshot did not preserve its declared ACE entry");
    const WORD saved_snapshot_count = acl->AceCount;
    acl->AceCount = static_cast<WORD>(0xFFFF);
    bool impossible_count_rejected = false;
    try { (void)ValidateAclAceSequence(acl, "impossible-count snapshot self-test"); }
    catch (const std::exception&) { impossible_count_rejected = true; }
    acl->AceCount = saved_snapshot_count;
    if (!impossible_count_rejected)
        throw std::runtime_error("ACL snapshot accepted an ACE count larger than its storage can hold");

    const WORD valid_acl_size = acl->AclSize;
    acl->AclSize = static_cast<WORD>(sizeof(ACL) + valid_size - sizeof(DWORD));
    expect_current_rejected("ACE-overruns-ACL self-test");
    acl->AclSize = valid_acl_size;

    header->AceSize = static_cast<WORD>(valid_size + 1);
    expect_current_rejected("misaligned ACE-size self-test");
    header->AceSize = valid_size;

    auto* interior = reinterpret_cast<PACE_HEADER>(
        reinterpret_cast<BYTE*>(header) + sizeof(DWORD));
    expect_rejected(interior, "pointer-inside-ACE-payload self-test");

    auto* unused_acl_space = reinterpret_cast<PACE_HEADER>(
        reinterpret_cast<BYTE*>(header) + valid_size);
    expect_rejected(unused_acl_space, "pointer-in-unused-ACL-space self-test");

    // Even when the requested ACE is first, a malformed later entry makes the
    // declared ACL sequence inconsistent and must fail closed.
    auto* trailing = reinterpret_cast<PACE_HEADER>(
        reinterpret_cast<BYTE*>(header) + valid_size);
    trailing->AceType = ACCESS_ALLOWED_ACE_TYPE;
    trailing->AceFlags = 0;
    trailing->AceSize = 0;
    acl->AceCount = 2;
    expect_current_rejected("malformed-trailing-ACE self-test");
    acl->AceCount = valid_count_entries;
    trailing->AceSize = static_cast<WORD>(sizeof(ACE_HEADER));
}

static void RunAclAceSequenceSnapshotContractSelfTest() {
    constexpr size_t first_size = sizeof(ACE_HEADER);
    constexpr size_t second_size = sizeof(ACE_HEADER) + sizeof(DWORD);
    constexpr size_t third_size = sizeof(ACE_HEADER);
    constexpr size_t used_ace_bytes = first_size + second_size + third_size;
    // Include one DWORD of unused ACL slack to verify that declared ACE
    // entries remain distinct from storage that is not part of the sequence.
    std::vector<BYTE> storage(sizeof(ACL) + used_ace_bytes + sizeof(DWORD));
    auto* acl = reinterpret_cast<PACL>(storage.data());
    acl->AclRevision = ACL_REVISION;
    acl->Sbz1 = 0;
    acl->AclSize = static_cast<WORD>(storage.size());
    acl->AceCount = 3;
    acl->Sbz2 = 0;

    // Exhaust the complete ACL revision byte domain. The structural parser
    // supports exactly the two Windows ACL revisions documented for these
    // layouts; every other byte value must be rejected.
    std::vector<BYTE> revision_storage(sizeof(ACL));
    auto* revision_acl = reinterpret_cast<PACL>(revision_storage.data());
    revision_acl->AclRevision = ACL_REVISION;
    revision_acl->Sbz1 = 0;
    revision_acl->AclSize = static_cast<WORD>(sizeof(ACL));
    revision_acl->AceCount = 0;
    revision_acl->Sbz2 = 0;
    for (unsigned int candidate = 0; candidate <= 0xFF; ++candidate) {
        const BYTE revision = static_cast<BYTE>(candidate);
        revision_acl->AclRevision = revision;
        bool accepted = false;
        try {
            accepted = ValidateAclAceSequence(
                revision_acl, "exhaustive ACL revision byte self-test").empty();
        } catch (const std::exception&) {
            accepted = false;
        }
        const bool expected = revision == ACL_REVISION ||
            revision == ACL_REVISION_DS;
        if (accepted != expected) {
            throw std::runtime_error(
                "ACL sequence validator violated the exhaustive revision byte-domain contract");
        }
    }
    // Restore the fixture used by both exhaustive reserved-field matrices.
    revision_acl->AclRevision = ACL_REVISION;

    // Exhaust both reserved ACL metadata fields. Only zero is valid for
    // every value in the byte-sized Sbz1 and word-sized Sbz2 domains.
    for (unsigned int candidate = 0; candidate <= 0xFF; ++candidate) {
        revision_acl->Sbz1 = static_cast<BYTE>(candidate);
        bool accepted = false;
        try {
            accepted = ValidateAclAceSequence(
                revision_acl, "exhaustive ACL Sbz1 byte self-test").empty();
        } catch (const std::exception&) {
            accepted = false;
        }
        if (accepted != (candidate == 0))
            throw std::runtime_error(
                "ACL sequence validator violated the exhaustive Sbz1 byte-domain contract");
    }
    revision_acl->Sbz1 = 0;
    for (unsigned int candidate = 0; candidate <= 0xFFFF; ++candidate) {
        revision_acl->Sbz2 = static_cast<WORD>(candidate);
        bool accepted = false;
        try {
            accepted = ValidateAclAceSequence(
                revision_acl, "exhaustive ACL Sbz2 word self-test").empty();
        } catch (const std::exception&) {
            accepted = false;
        }
        if (accepted != (candidate == 0))
            throw std::runtime_error(
                "ACL sequence validator violated the exhaustive Sbz2 word-domain contract");
    }
    revision_acl->Sbz2 = 0;

    // Exhaust the complete WORD domain for AclSize using a buffer large
    // enough to keep every candidate extent inside accessible storage.
    // A zero-entry ACL is valid only when its fixed header fits and its
    // declared size is DWORD-aligned.
    std::vector<BYTE> acl_size_storage(0xFFFF);
    auto* acl_size_acl = reinterpret_cast<PACL>(acl_size_storage.data());
    acl_size_acl->AclRevision = ACL_REVISION;
    acl_size_acl->Sbz1 = 0;
    acl_size_acl->AceCount = 0;
    acl_size_acl->Sbz2 = 0;
    for (unsigned int candidate = 0; candidate <= 0xFFFF; ++candidate) {
        acl_size_acl->AclSize = static_cast<WORD>(candidate);
        bool accepted = false;
        try {
            accepted = ValidateAclAceSequence(
                acl_size_acl, "exhaustive ACL size word self-test").empty();
        } catch (const std::exception&) {
            accepted = false;
        }
        const bool expected = candidate >= sizeof(ACL) &&
            candidate % alignof(DWORD) == 0;
        if (accepted != expected)
            throw std::runtime_error(
                "ACL sequence validator violated the exhaustive ACL-size word-domain contract");
    }

    // Exhaust every possible ACE size WORD value against a maximum-sized,
    // DWORD-aligned ACL. Only a complete, aligned ACE extent that fits the
    // remaining ACL storage is structurally valid.
    std::vector<BYTE> ace_size_storage(0xFFFF);
    auto* ace_size_acl = reinterpret_cast<PACL>(ace_size_storage.data());
    ace_size_acl->AclRevision = ACL_REVISION;
    ace_size_acl->Sbz1 = 0;
    ace_size_acl->AclSize = static_cast<WORD>(0xFFFC);
    ace_size_acl->AceCount = 1;
    ace_size_acl->Sbz2 = 0;
    auto* size_domain_header = reinterpret_cast<PACE_HEADER>(
        ace_size_storage.data() + sizeof(ACL));
    size_domain_header->AceType = 0x7F;
    size_domain_header->AceFlags = 0;
    constexpr size_t maximum_ace_extent = 0xFFFC - sizeof(ACL);
    for (unsigned int candidate = 0; candidate <= 0xFFFF; ++candidate) {
        size_domain_header->AceSize = static_cast<WORD>(candidate);
        bool accepted = false;
        try {
            accepted = ValidateAclAceSequence(
                ace_size_acl, "exhaustive ACE size word self-test").size() == 1;
        } catch (const std::exception&) {
            accepted = false;
        }
        const bool expected = candidate >= sizeof(ACE_HEADER) &&
            candidate % alignof(DWORD) == 0 &&
            candidate <= maximum_ace_extent;
        if (accepted != expected)
            throw std::runtime_error(
                "ACL sequence validator violated the exhaustive ACE-size word-domain contract");
    }

    // Reject a misaligned ACL base before reading any typed ACL fields.
    std::vector<BYTE> misaligned_acl_storage(sizeof(ACL) + 1);
    std::copy(storage.begin(), storage.begin() + sizeof(ACL),
        misaligned_acl_storage.begin() + 1);
    bool misaligned_acl_rejected = false;
    try {
        (void)ValidateAclAceSequence(
            reinterpret_cast<PACL>(misaligned_acl_storage.data() + 1),
            "misaligned ACL base self-test");
    } catch (const std::exception&) {
        misaligned_acl_rejected = true;
    }
    if (!misaligned_acl_rejected)
        throw std::runtime_error("ACL validator accepted a misaligned ACL base");

    auto* first = reinterpret_cast<PACE_HEADER>(storage.data() + sizeof(ACL));
    auto* second = reinterpret_cast<PACE_HEADER>(
        reinterpret_cast<BYTE*>(first) + first_size);
    auto* third = reinterpret_cast<PACE_HEADER>(
        reinterpret_cast<BYTE*>(second) + second_size);
    const auto initialize_header = [](PACE_HEADER header, WORD size, BYTE type) {
        header->AceType = type;
        header->AceFlags = 0;
        header->AceSize = size;
    };
    initialize_header(first, static_cast<WORD>(first_size), 0x7F);
    initialize_header(second, static_cast<WORD>(second_size), 0x7E);
    initialize_header(third, static_cast<WORD>(third_size), 0x7D);

    const auto expect_rejected = [&](const char* label) {
        bool rejected = false;
        try { (void)ValidateAclAceSequence(acl, label); }
        catch (const std::exception&) { rejected = true; }
        if (!rejected)
            throw std::runtime_error(std::string(label) + " was unexpectedly accepted");
    };

    bool null_acl_rejected = false;
    try { (void)ValidateAclAceSequence(nullptr, "null ACL self-test"); }
    catch (const std::exception&) { null_acl_rejected = true; }
    if (!null_acl_rejected)
        throw std::runtime_error("ACL validator accepted a null ACL pointer");

    const auto snapshot_with_slack =
        ValidateAclAceSequence(acl, "multi-entry ACL snapshot with slack");
    if (snapshot_with_slack.size() != 3 ||
        snapshot_with_slack[0] != first ||
        snapshot_with_slack[1] != second ||
        snapshot_with_slack[2] != third)
        throw std::runtime_error("multi-entry ACL snapshot changed ACE count, order, or identity");

    // The extent returned for each declared entry is measured from that
    // entry to the ACL end, including any unused trailing ACL slack.
    const size_t slack_bytes = sizeof(DWORD);
    if (GetAclAceAvailableBytes(acl, first, "first multi-entry ACE extent") !=
            used_ace_bytes + slack_bytes ||
        GetAclAceAvailableBytes(acl, second, "second multi-entry ACE extent") !=
            second_size + third_size + slack_bytes ||
        GetAclAceAvailableBytes(acl, third, "third multi-entry ACE extent") !=
            third_size + slack_bytes)
        throw std::runtime_error("multi-entry ACL ACE extents did not match their remaining ACL storage");

    // The declared sequence may end exactly at the ACL boundary.
    acl->AclSize = static_cast<WORD>(sizeof(ACL) + used_ace_bytes);
    const auto exact_boundary =
        ValidateAclAceSequence(acl, "multi-entry ACL snapshot at exact boundary");
    if (exact_boundary.size() != 3 || exact_boundary.back() != third)
        throw std::runtime_error("exact-boundary ACL snapshot did not preserve its final ACE");

    if (GetAclAceAvailableBytes(acl, first, "first exact-boundary ACE extent") != used_ace_bytes ||
        GetAclAceAvailableBytes(acl, second, "second exact-boundary ACE extent") !=
            second_size + third_size ||
        GetAclAceAvailableBytes(acl, third, "final exact-boundary ACE extent") != third_size)
        throw std::runtime_error("exact-boundary ACE extents did not shrink to the declared remaining sequence");

    // A structurally valid empty ACL has no entries; policy verifiers impose
    // their own required principal counts separately.
    acl->AceCount = 0;
    acl->AclSize = static_cast<WORD>(sizeof(ACL));
    if (!ValidateAclAceSequence(acl, "empty ACL snapshot self-test").empty())
        throw std::runtime_error("empty ACL snapshot unexpectedly contained ACE entries");

    // A declared ACL must contain its complete fixed header, even when it
    // declares no ACE entries.
    acl->AclSize = 0;
    expect_rejected("zero-sized ACL header self-test");
    acl->AclSize = static_cast<WORD>(sizeof(ACL) - 1);
    expect_rejected("truncated ACL header self-test");
    acl->AclSize = static_cast<WORD>(sizeof(ACL));

    acl->AceCount = 4;
    acl->AclSize = static_cast<WORD>(sizeof(ACL) + used_ace_bytes);
    expect_rejected("multi-entry ACL count-overrun self-test");
    acl->AceCount = 3;

    // Reserved ACL metadata and the declared ACL size must obey the SDK
    // structural contract before the ACE sequence is inspected.
    acl->Sbz1 = 1;
    expect_rejected("nonzero ACL Sbz1 self-test");
    acl->Sbz1 = 0;
    acl->Sbz2 = 1;
    expect_rejected("nonzero ACL Sbz2 self-test");
    acl->Sbz2 = 0;
    acl->AclSize = static_cast<WORD>(sizeof(ACL) + used_ace_bytes + 1);
    expect_rejected("non-DWORD-aligned ACL size self-test");
    acl->AclSize = static_cast<WORD>(sizeof(ACL) + used_ace_bytes);

    // Exercise the exact physical capacity boundary: every minimum-sized
    // ACE header fits, but one additional declared entry cannot fit.
    constexpr WORD maximum_fit_count = 8;
    std::vector<BYTE> maximum_fit_storage(
        sizeof(ACL) + maximum_fit_count * sizeof(ACE_HEADER));
    auto* maximum_fit_acl = reinterpret_cast<PACL>(maximum_fit_storage.data());
    maximum_fit_acl->AclRevision = ACL_REVISION;
    maximum_fit_acl->Sbz1 = 0;
    maximum_fit_acl->AclSize = static_cast<WORD>(maximum_fit_storage.size());
    maximum_fit_acl->AceCount = maximum_fit_count;
    maximum_fit_acl->Sbz2 = 0;
    for (WORD index = 0; index < maximum_fit_count; ++index) {
        auto* entry = reinterpret_cast<PACE_HEADER>(
            maximum_fit_storage.data() + sizeof(ACL) + index * sizeof(ACE_HEADER));
        entry->AceType = static_cast<BYTE>(0x70 + index);
        entry->AceFlags = 0;
        entry->AceSize = static_cast<WORD>(sizeof(ACE_HEADER));
    }
    const auto maximum_fit_snapshot =
        ValidateAclAceSequence(maximum_fit_acl, "maximum physically fitting ACE count");
    if (maximum_fit_snapshot.size() != maximum_fit_count ||
        maximum_fit_snapshot.front() != reinterpret_cast<PACE_HEADER>(
            maximum_fit_storage.data() + sizeof(ACL)) ||
        maximum_fit_snapshot.back() != reinterpret_cast<PACE_HEADER>(
            maximum_fit_storage.data() + sizeof(ACL) +
            (maximum_fit_count - 1) * sizeof(ACE_HEADER)))
        throw std::runtime_error("maximum physically fitting ACE count changed snapshot identity or order");

    // Exhaust every possible WORD value for AceCount. With exactly eight
    // minimum-sized entries in the declared ACL extent, counts zero through
    // eight are structurally valid; every larger count must fail closed.
    for (unsigned int candidate = 0; candidate <= 0xFFFF; ++candidate) {
        maximum_fit_acl->AceCount = static_cast<WORD>(candidate);
        bool accepted = false;
        try {
            accepted = ValidateAclAceSequence(
                maximum_fit_acl, "exhaustive ACL AceCount word self-test").size() == candidate;
        } catch (const std::exception&) {
            accepted = false;
        }
        const bool expected = candidate <= maximum_fit_count;
        if (accepted != expected)
            throw std::runtime_error(
                "ACL sequence validator violated the exhaustive AceCount word-domain contract");
    }
    maximum_fit_acl->AceCount = maximum_fit_count;
    maximum_fit_acl->AceCount = static_cast<WORD>(maximum_fit_count + 1);
    bool excessive_count_rejected = false;
    try { (void)ValidateAclAceSequence(maximum_fit_acl, "one beyond maximum fitting ACE count"); }
    catch (const std::exception&) { excessive_count_rejected = true; }
    if (!excessive_count_rejected)
        throw std::runtime_error("ACL accepted one ACE beyond its physical storage capacity");

    second->AceSize = static_cast<WORD>(second_size - sizeof(WORD));
    expect_rejected("multi-entry ACL mis-sized middle ACE self-test");
    second->AceSize = static_cast<WORD>(second_size);

    third->AceSize = static_cast<WORD>(third_size + sizeof(DWORD));
    expect_rejected("multi-entry ACL truncated final ACE self-test");
}

static bool HasRequiredProtectedPresentDaclControl(
    SECURITY_DESCRIPTOR_CONTROL control, DWORD revision) noexcept {
    constexpr SECURITY_DESCRIPTOR_CONTROL required_control =
        static_cast<SECURITY_DESCRIPTOR_CONTROL>(
            SE_DACL_PRESENT | SE_DACL_PROTECTED | SE_SELF_RELATIVE);
    return revision == SECURITY_DESCRIPTOR_REVISION &&
        (control & required_control) == required_control;
}

static bool HasProtectedPresentDacl(PSECURITY_DESCRIPTOR descriptor) noexcept {
    if (!descriptor) return false;
    SECURITY_DESCRIPTOR_CONTROL control{};
    DWORD revision = 0;
    if (!GetSecurityDescriptorControl(descriptor, &control, &revision))
        return false;
    return HasRequiredProtectedPresentDaclControl(control, revision);
}

static void RunSecurityDescriptorControlContractSelfTest() {
    SECURITY_DESCRIPTOR descriptor{};
    ACL dacl{};
    Check(InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION),
        "InitializeSecurityDescriptor(control self-test)");
    Check(InitializeAcl(&dacl, sizeof(dacl), ACL_REVISION),
        "InitializeAcl(control self-test)");

    // Exercise every combination of the three mandatory control bits. Only
    // the complete DACL-present, DACL-protected, self-relative combination
    // may pass, independent of the order in which flags are considered.
    constexpr SECURITY_DESCRIPTOR_CONTROL required_bits[] = {
        SE_DACL_PRESENT,
        SE_DACL_PROTECTED,
        SE_SELF_RELATIVE
    };
    for (unsigned int combination = 0; combination < 8; ++combination) {
        SECURITY_DESCRIPTOR_CONTROL candidate = 0;
        for (unsigned int bit = 0; bit < 3; ++bit) {
            if ((combination & (1u << bit)) != 0) {
                candidate = static_cast<SECURITY_DESCRIPTOR_CONTROL>(
                    candidate | required_bits[bit]);
            }
        }
        const bool expected = combination == 7;
        if (HasRequiredProtectedPresentDaclControl(
                candidate, SECURITY_DESCRIPTOR_REVISION) != expected) {
            throw std::runtime_error(
                "security-descriptor control matrix accepted or rejected an invalid flag combination");
        }
    }

    constexpr SECURITY_DESCRIPTOR_CONTROL optional_control =
        static_cast<SECURITY_DESCRIPTOR_CONTROL>(
            SE_DACL_DEFAULTED | SE_DACL_AUTO_INHERIT_REQ | SE_DACL_AUTO_INHERITED);
    constexpr SECURITY_DESCRIPTOR_CONTROL all_required_control =
        static_cast<SECURITY_DESCRIPTOR_CONTROL>(
            SE_DACL_PRESENT | SE_DACL_PROTECTED | SE_SELF_RELATIVE);
    if (!HasRequiredProtectedPresentDaclControl(
            static_cast<SECURITY_DESCRIPTOR_CONTROL>(
                all_required_control | optional_control),
            SECURITY_DESCRIPTOR_REVISION)) {
        throw std::runtime_error(
            "security-descriptor control validator rejected unrelated optional DACL flags");
    }
    if (HasRequiredProtectedPresentDaclControl(
            all_required_control, 0) ||
        HasRequiredProtectedPresentDaclControl(
            all_required_control, SECURITY_DESCRIPTOR_REVISION + 1)) {
        throw std::runtime_error(
            "security-descriptor control validator accepted an unsupported revision");
    }

    if (HasProtectedPresentDacl(nullptr))
        throw std::runtime_error("security-descriptor control validator accepted a null descriptor");
    if (HasProtectedPresentDacl(&descriptor))
        throw std::runtime_error("security-descriptor control validator accepted an absent DACL");

    Check(SetSecurityDescriptorDacl(&descriptor, TRUE, &dacl, FALSE),
        "SetSecurityDescriptorDacl(control self-test)");
    if (HasProtectedPresentDacl(&descriptor))
        throw std::runtime_error("security-descriptor control validator accepted an unprotected DACL");

    Check(SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED),
        "SetSecurityDescriptorControl(protect self-test)");
    if (HasProtectedPresentDacl(&descriptor))
        throw std::runtime_error("security-descriptor control validator accepted an absolute descriptor");

    // Clear protection before creating the self-relative fixture. MakeSelfRelativeSD
    // copies the descriptor's current control bits into the output representation.
    Check(SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED, 0),
        "SetSecurityDescriptorControl(unprotect relative self-test)");
    if (HasProtectedPresentDacl(&descriptor))
        throw std::runtime_error("security-descriptor control validator accepted a cleared protection flag");

    std::vector<BYTE> unprotected_relative_storage(256);
    DWORD unprotected_relative_size = static_cast<DWORD>(unprotected_relative_storage.size());
    Check(MakeSelfRelativeSD(&descriptor,
            reinterpret_cast<PSECURITY_DESCRIPTOR>(unprotected_relative_storage.data()),
            &unprotected_relative_size),
        "MakeSelfRelativeSD(unprotected self-test)");
    auto* unprotected_relative =
        reinterpret_cast<PSECURITY_DESCRIPTOR>(unprotected_relative_storage.data());
    if (HasProtectedPresentDacl(unprotected_relative))
        throw std::runtime_error("security-descriptor control validator accepted an unprotected relative DACL");

    Check(SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED),
        "SetSecurityDescriptorControl(reprotect self-test)");
    std::vector<BYTE> relative_storage(256);
    DWORD relative_size = static_cast<DWORD>(relative_storage.size());
    Check(MakeSelfRelativeSD(&descriptor,
            reinterpret_cast<PSECURITY_DESCRIPTOR>(relative_storage.data()),
            &relative_size),
        "MakeSelfRelativeSD(protected self-test)");
    auto* relative_descriptor =
        reinterpret_cast<PSECURITY_DESCRIPTOR>(relative_storage.data());
    if (!HasProtectedPresentDacl(relative_descriptor))
        throw std::runtime_error("security-descriptor control validator rejected a protected relative DACL");

    reinterpret_cast<BYTE*>(relative_descriptor)[0] =
        static_cast<BYTE>(SECURITY_DESCRIPTOR_REVISION + 1);
    if (HasProtectedPresentDacl(relative_descriptor))
        throw std::runtime_error("security-descriptor control validator accepted an unsupported revision");
}

static void VerifyPipeDacl(HANDLE pipe, const std::wstring& service_sid, const std::wstring& peer_sid) {
    PACL dacl=nullptr;
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    const DWORD result=GetSecurityInfo(pipe,SE_KERNEL_OBJECT,DACL_SECURITY_INFORMATION,nullptr,nullptr,&dacl,nullptr,&descriptor.value);
    if(result!=ERROR_SUCCESS) throw std::runtime_error("GetSecurityInfo(named pipe) failed: "+std::to_string(result));
    const bool protected_dacl = HasProtectedPresentDacl(descriptor.value);
    ScopedLocalAllocation<PSID> system_sid, service_sid_value, peer_sid_value;
    if(!ConvertStringSidToSidW(L"S-1-5-18",&system_sid.value) ||
       !ConvertStringSidToSidW(service_sid.c_str(),&service_sid_value.value) ||
       !ConvertStringSidToSidW(peer_sid.c_str(),&peer_sid_value.value))
        throw std::runtime_error("cannot construct named-pipe allow-list SIDs");
    bool sys=false,svc=false,peer=false,unexpected=!dacl;
    if(dacl) {
        const auto entries = ValidateAclAceSequence(dacl, "named-pipe DACL");
        if(entries.size()!=3) unexpected=true;
        const uintptr_t acl_end = reinterpret_cast<uintptr_t>(dacl) + dacl->AclSize;
        for(size_t i=0;i<entries.size();++i) {
            auto* header=entries[i];
            if(!HasExactAceFlags(header, 0)) {unexpected=true;continue;}
            const size_t available = static_cast<size_t>(acl_end - reinterpret_cast<uintptr_t>(header));
            PSID sid=nullptr;
            try { sid=ValidateAllowedAceSid(header, available,"named-pipe DACL ACE"); }
            catch(const std::exception&) { unexpected=true; continue; }
            auto* ace=reinterpret_cast<ACCESS_ALLOWED_ACE*>(header);
            if(EqualSid(sid,system_sid.value)) {
                if(ace->Mask!=FILE_ALL_ACCESS || sys) unexpected=true;
                sys=true;
            } else if(EqualSid(sid,service_sid_value.value)) {
                if(ace->Mask!=FILE_ALL_ACCESS || svc) unexpected=true;
                svc=true;
            } else if(EqualSid(sid,peer_sid_value.value)) {
                if(ace->Mask!=(FILE_GENERIC_READ|FILE_GENERIC_WRITE) || peer) unexpected=true;
                peer=true;
            } else unexpected=true;
        }
    }
    system_sid.CloseChecked("LocalFree(named-pipe SYSTEM SID)");
    service_sid_value.CloseChecked("LocalFree(named-pipe service SID)");
    peer_sid_value.CloseChecked("LocalFree(named-pipe peer SID)");
    descriptor.CloseChecked("LocalFree(named-pipe security descriptor)");
    if(!dacl||!protected_dacl||!sys||!svc||!peer||unexpected)
        throw std::runtime_error("named-pipe DACL is not the exact protected SYSTEM/service-full, peer-read-write allow-list (file-object generic rights must be compared after mapping)");
}
static void ApplyAndVerifyServiceObjectDacl(SC_HANDLE service) {
    const std::wstring sddl=L"D:P(A;;GA;;;SY)(A;;GA;;;BA)";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> requested;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(),SDDL_REVISION_1,&requested.value,nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(service object)");
    BOOL present=FALSE,defaulted=FALSE;
    PACL requested_dacl=nullptr;
    Check(GetSecurityDescriptorDacl(requested.value,&present,&requested_dacl,&defaulted),
        "GetSecurityDescriptorDacl(service object)");
    if(!present||!requested_dacl) throw std::runtime_error("requested service-object DACL is missing");
    const DWORD set_result=SetSecurityInfo(reinterpret_cast<HANDLE>(service),SE_SERVICE,
        DACL_SECURITY_INFORMATION|PROTECTED_DACL_SECURITY_INFORMATION,
        nullptr,nullptr,requested_dacl,nullptr);
    requested.CloseChecked("LocalFree(requested service-object descriptor)");
    if(set_result!=ERROR_SUCCESS)
        throw std::runtime_error("SetSecurityInfo(service object DACL) failed: "+std::to_string(set_result));

    PACL actual_dacl=nullptr;
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> actual;
    const DWORD query_result=GetSecurityInfo(reinterpret_cast<HANDLE>(service),SE_SERVICE,
        DACL_SECURITY_INFORMATION,nullptr,nullptr,&actual_dacl,nullptr,&actual.value);
    if(query_result!=ERROR_SUCCESS)
        throw std::runtime_error("GetSecurityInfo(service object) failed: "+std::to_string(query_result));
    const bool protected_dacl = HasProtectedPresentDacl(actual.value);
    ScopedLocalAllocation<PSID> system_sid,administrators_sid;
    if(!ConvertStringSidToSidW(L"S-1-5-18",&system_sid.value)||
       !ConvertStringSidToSidW(L"S-1-5-32-544",&administrators_sid.value))
        throw std::runtime_error("cannot construct service-object allow-list SIDs");

    bool system=false,administrators=false,unexpected=!actual_dacl;
    const bool exact_count=actual_dacl&&actual_dacl->AceCount==2;
    if(actual_dacl) {
        const auto entries = ValidateAclAceSequence(actual_dacl, "service-object DACL");
        if(!exact_count) unexpected=true;
        const uintptr_t acl_end = reinterpret_cast<uintptr_t>(actual_dacl) + actual_dacl->AclSize;
        for(size_t i=0;i<entries.size();++i) {
            auto* header=entries[i];
            if(!HasExactAceFlags(header, 0)){unexpected=true;continue;}
            const size_t available = static_cast<size_t>(acl_end - reinterpret_cast<uintptr_t>(header));
            PSID sid=nullptr;
            try { sid=ValidateAllowedAceSid(header, available,"service-object DACL ACE"); }
            catch(const std::exception&) { unexpected=true;continue; }
            auto* ace=reinterpret_cast<ACCESS_ALLOWED_ACE*>(header);
            if(EqualSid(sid,system_sid.value)) {
                if(ace->Mask!=SERVICE_ALL_ACCESS||system) unexpected=true;
                system=true;
            } else if(EqualSid(sid,administrators_sid.value)) {
                if(ace->Mask!=SERVICE_ALL_ACCESS||administrators) unexpected=true;
                administrators=true;
            } else unexpected=true;
        }
    }
    system_sid.CloseChecked("LocalFree(service-object SYSTEM SID)");
    administrators_sid.CloseChecked("LocalFree(service-object Administrators SID)");
    actual.CloseChecked("LocalFree(actual service-object descriptor)");
    if(!actual_dacl||!protected_dacl||!exact_count||!system||!administrators||unexpected)
        throw std::runtime_error("service-object DACL is not the exact protected SYSTEM/Administrators full-control allow-list");
}
static int RunServiceAccessDeniedClient(const std::wstring& service_name,const std::wstring& expected_sid) {
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.value),"OpenProcessToken(service ACL peer)");
    const std::wstring actual=TokenUserSid(token.value);
    token.CloseChecked("CloseHandle(service ACL peer token)");
    if(_wcsicmp(actual.c_str(),expected_sid.c_str())!=0)
        throw std::runtime_error("service ACL peer SID does not match its disposable standard-user account");
    ScopedServiceHandle manager;
    manager.value=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);
    Check(manager.value!=nullptr,"OpenSCManagerW(service ACL peer)");
    const DWORD denied_rights[]={SERVICE_START,SERVICE_STOP,SERVICE_CHANGE_CONFIG,DELETE,WRITE_DAC,WRITE_OWNER};
    const char* labels[]={"SERVICE_START","SERVICE_STOP","SERVICE_CHANGE_CONFIG","DELETE","WRITE_DAC","WRITE_OWNER"};
    for(size_t i=0;i<sizeof(denied_rights)/sizeof(denied_rights[0]);++i) {
        SetLastError(ERROR_SUCCESS);
        ScopedServiceHandle opened;
        opened.value=OpenServiceW(manager.value,service_name.c_str(),denied_rights[i]);
        if(opened.value) {
            opened.CloseChecked("CloseServiceHandle(unexpected service ACL access)");
            throw std::runtime_error(std::string("unrelated standard user unexpectedly opened service with ")+labels[i]);
        }
        const DWORD error=GetLastError();
        if(error!=ERROR_ACCESS_DENIED)
            throw std::runtime_error(std::string("OpenServiceW(")+labels[i]+") returned "+std::to_string(error)+" instead of ERROR_ACCESS_DENIED");
    }
    manager.CloseChecked("CloseServiceHandle(service ACL peer manager)");
    return 0;
}


static int RunBrokerPipeHostileClient(const std::wstring& pipe_name) {
    ScopedPipeHandle pipe;
    bool opened = false;
    const ULONGLONG connect_deadline = GetTickCount64() + 30000;
    while (GetTickCount64() < connect_deadline) {
        if (!WaitNamedPipeW(pipe_name.c_str(), 250)) {
            const DWORD error = GetLastError();
            if (error == ERROR_SEM_TIMEOUT || error == ERROR_FILE_NOT_FOUND ||
                error == ERROR_PIPE_BUSY)
                continue;
            return 31;
        }
        pipe.value = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE,
            0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (pipe.value != INVALID_HANDLE_VALUE) {
            opened = true;
            break;
        }
        const DWORD error = GetLastError();
        if (error == ERROR_PIPE_BUSY || error == ERROR_FILE_NOT_FOUND)
            continue;
        return 32;
    }
    if (!opened) return 31;
    DWORD mode = PIPE_READMODE_MESSAGE;
    if (!SetNamedPipeHandleState(pipe.value, &mode, nullptr, nullptr)) return 33;
    const BYTE request[8] = {'M', 'S', 'B', 'R', 1, 0, 1, 0};
    DWORD written = 0;
    if (!WriteFile(pipe.value, request, sizeof(request), &written, nullptr) ||
        written != sizeof(request)) return 34;
    BYTE response[4]{};
    DWORD received = 0;
    if (ReadFile(pipe.value, response, sizeof(response), &received, nullptr))
        return 35; // An unexpected acknowledgement means the broker accepted the wrong process.
    const DWORD error = GetLastError();
    if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
        return 0; // Expected: broker rejected this different process object.
    return 36;
}

static void ConnectToSystemBrokerPipe() {
    const std::wstring pipe_name =
        L"\\\\.\\pipe\\midSundayRestoreBroker_" + g_service_name;

    // Spawn a child with the same inherited LocalService service token. The
    // broker pipe DACL therefore admits it, but SCM's process object must not.
    DWORD module_capacity = MAX_PATH;
    std::vector<wchar_t> module_buffer(module_capacity);
    DWORD module_length = GetModuleFileNameW(nullptr, module_buffer.data(), module_capacity);
    if (!module_length || module_length >= module_capacity)
        throw std::runtime_error("GetModuleFileNameW(broker hostile child) failed or truncated");
    const std::wstring module_path(module_buffer.data(), module_length);
    std::wstring hostile_command = Quote(module_path) +
        L" --broker-pipe-hostile-client " + Quote(pipe_name);
    std::vector<wchar_t> hostile_command_buffer(hostile_command.begin(), hostile_command.end());
    hostile_command_buffer.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION hostile_process{};
    Check(CreateProcessW(nullptr, hostile_command_buffer.data(), nullptr, nullptr,
        FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &hostile_process),
        "CreateProcessW(same-service-token hostile broker pipe client)");
    const DWORD hostile_wait = WaitForSingleObject(hostile_process.hProcess, 30000);
    DWORD hostile_exit = ERROR_SUCCESS;
    if (hostile_wait == WAIT_OBJECT_0) {
        Check(GetExitCodeProcess(hostile_process.hProcess, &hostile_exit),
            "GetExitCodeProcess(same-service-token hostile broker pipe client)");
    } else {
        (void)TerminateProcess(hostile_process.hProcess, ERROR_PROCESS_ABORTED);
        (void)WaitForSingleObject(hostile_process.hProcess, 5000);
        CloseHandle(hostile_process.hThread);
        CloseHandle(hostile_process.hProcess);
        throw std::runtime_error("same-service-token hostile broker pipe client did not exit before timeout");
    }
    CloseHandle(hostile_process.hThread);
    CloseHandle(hostile_process.hProcess);
    if (hostile_exit != 0)
        throw std::runtime_error("same-service-token hostile broker pipe client was not rejected as expected;exit=" +
            std::to_string(hostile_exit));
    AppendServiceReport(L"broker-pipe-hostile-child=rejected;inherited-service-token;different-process-object");

    const auto open_raw_broker_pipe = [&](ScopedPipeHandle& pipe) {
        bool opened = false;
        const ULONGLONG connect_deadline = GetTickCount64() + 15000;
        while (GetTickCount64() < connect_deadline) {
            if (!WaitNamedPipeW(pipe_name.c_str(), 250)) {
                const DWORD error = GetLastError();
                if (error == ERROR_SEM_TIMEOUT || error == ERROR_FILE_NOT_FOUND ||
                    error == ERROR_PIPE_BUSY)
                    continue;
                throw std::runtime_error("WaitNamedPipeW(raw SYSTEM broker test) failed;win32=" +
                    std::to_string(error));
            }
            pipe.value = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE,
                0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (pipe.value != INVALID_HANDLE_VALUE) {
                opened = true;
                break;
            }
            const DWORD error = GetLastError();
            if (error == ERROR_PIPE_BUSY || error == ERROR_FILE_NOT_FOUND)
                continue;
            throw std::runtime_error("CreateFileW(raw SYSTEM broker test) failed;win32=" +
                std::to_string(error));
        }
        if (!opened)
            throw std::runtime_error("timed out connecting to raw SYSTEM broker test pipe");
        DWORD mode = PIPE_READMODE_MESSAGE;
        Check(SetNamedPipeHandleState(pipe.value, &mode, nullptr, nullptr),
            "SetNamedPipeHandleState(raw SYSTEM broker test)");
    };

    const auto open_authenticated_pipe = [&](ScopedPipeHandle& pipe) {
        bool opened = false;
        const ULONGLONG connect_deadline = GetTickCount64() + 15000;
        while (GetTickCount64() < connect_deadline) {
            if (!WaitNamedPipeW(pipe_name.c_str(), 250)) {
                const DWORD error = GetLastError();
                if (error == ERROR_SEM_TIMEOUT || error == ERROR_FILE_NOT_FOUND ||
                    error == ERROR_PIPE_BUSY)
                    continue;
                throw std::runtime_error("WaitNamedPipeW(SYSTEM broker) failed;win32=" +
                    std::to_string(error));
            }
            pipe.value = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE,
                0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (pipe.value != INVALID_HANDLE_VALUE) {
                opened = true;
                break;
            }
            const DWORD error = GetLastError();
            if (error == ERROR_PIPE_BUSY || error == ERROR_FILE_NOT_FOUND)
                continue;
            throw std::runtime_error("CreateFileW(SYSTEM broker pipe) failed;win32=" +
                std::to_string(error));
        }
        if (!opened)
            throw std::runtime_error("timed out connecting to the LocalSystem broker pipe");

        DWORD mode = PIPE_READMODE_MESSAGE;
        Check(SetNamedPipeHandleState(pipe.value, &mode, nullptr, nullptr),
            "SetNamedPipeHandleState(SYSTEM broker client)");
        const BYTE request[8] = {'M', 'S', 'B', 'R', 1, 0, 1, 0};
        DWORD written = 0;
        Check(WriteFile(pipe.value, request, sizeof(request), &written, nullptr),
            "WriteFile(SYSTEM broker pipe handshake)");
        if (written != sizeof(request))
            throw std::runtime_error("SYSTEM broker pipe handshake request was partially written");

        BYTE response[20]{};
        DWORD received = 0;
        if (!ReadFile(pipe.value, response, sizeof(response), &received, nullptr))
            throw std::runtime_error("ReadFile(SYSTEM broker authenticated session response) failed;win32=" +
                std::to_string(GetLastError()));
        const BYTE expected_response[4] = {'A', 'C', 'K', '!'};
        if (received != sizeof(response) ||
            memcmp(response, expected_response, sizeof(expected_response)) != 0)
            throw std::runtime_error("SYSTEM broker authenticated session response is malformed");
        uint64_t session_id = 0;
        uint64_t nonce = 0;
        for (unsigned index = 0; index < 8; ++index) {
            session_id |= static_cast<uint64_t>(response[4 + index]) << (index * 8);
            nonce |= static_cast<uint64_t>(response[12 + index]) << (index * 8);
        }
        if (session_id == 0 || nonce == 0)
            throw std::runtime_error("SYSTEM broker returned zero Rust protocol session values");
        return std::pair<uint64_t, uint64_t>{session_id, nonce};
    };

    // Handshake framing is checked before the broker authenticates a peer or
    // creates a Rust session. Malformed, short, and transport-oversized setup
    // messages must be disconnected without token creation, Worker launch, or
    // response bytes; the broker must remain available for the next attempt.
    const auto reject_bad_handshake = [&](const BYTE* request, DWORD request_bytes,
            const wchar_t* label) {
        ScopedPipeHandle bad_pipe;
        open_raw_broker_pipe(bad_pipe);
        DWORD written = 0;
        Check(WriteFile(bad_pipe.value, request, request_bytes, &written, nullptr),
            "WriteFile(invalid SYSTEM broker handshake)");
        if (written != request_bytes)
            throw std::runtime_error("invalid SYSTEM broker handshake was partially written");
        bool disconnected = false;
        const ULONGLONG deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(bad_pipe.value, nullptr, 0, nullptr, &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    disconnected = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(invalid broker handshake) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker responded to an invalid handshake");
            Sleep(10);
        }
        if (!disconnected)
            throw std::runtime_error("SYSTEM broker did not disconnect an invalid handshake");
        AppendHandshakeClientReport(std::wstring(L"broker-pipe-client-handshake-negative=") +
            label + L";connection-closed;response-bytes=0");
    };
    const BYTE short_handshake[4] = {'M', 'S', 'B', 'R'};
    reject_bad_handshake(short_handshake, sizeof(short_handshake), L"short-frame");
    const BYTE malformed_handshake[8] = {'B', 'A', 'D', '!', 1, 0, 1, 0};
    reject_bad_handshake(malformed_handshake, sizeof(malformed_handshake), L"malformed-frame");
    const BYTE oversized_handshake[12] = {'M', 'S', 'B', 'R', 1, 0, 1, 0, 0xAA, 0xBB, 0xCC, 0xDD};
    reject_bad_handshake(oversized_handshake, sizeof(oversized_handshake), L"transport-oversized-frame");

    // First, prove the authenticated pipe rejects a well-formed Ping carrying
    // a deliberately incorrect nonce. The broker must close this connection
    // before creating a Worker or writing any response.
    {
        ScopedPipeHandle negative_pipe;
        const auto [negative_session_id, negative_nonce] =
            open_authenticated_pipe(negative_pipe);
        void* negative_client = midsunday_restore_client_create(
            negative_session_id, negative_nonce);
        if (!negative_client)
            throw std::runtime_error("Rust broker negative-test client creation failed");
        struct NegativeClientGuard {
            void* value;
            ~NegativeClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } negative_client_guard{negative_client};
        BYTE invalid_nonce_frame[100]{};
        size_t invalid_nonce_frame_bytes = 0;
        const int32_t negative_status = midsunday_restore_client_create_ping(
            negative_client, invalid_nonce_frame, sizeof(invalid_nonce_frame),
            &invalid_nonce_frame_bytes);
        if (negative_status != midsunday_restore_bridge_status_ok() ||
            invalid_nonce_frame_bytes != 36)
            throw std::runtime_error("Rust broker could not encode the negative-test Ping frame");
        invalid_nonce_frame[28] ^= 0x01;
        DWORD negative_written = 0;
        Check(WriteFile(negative_pipe.value, invalid_nonce_frame,
            static_cast<DWORD>(invalid_nonce_frame_bytes), &negative_written, nullptr),
            "WriteFile(wrong-nonce Ping to authenticated SYSTEM broker)");
        if (negative_written != invalid_nonce_frame_bytes)
            throw std::runtime_error("wrong-nonce Ping frame was partially written");
        bool rejected_without_response = false;
        const ULONGLONG negative_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < negative_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(negative_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    rejected_without_response = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(wrong-nonce rejection) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker wrote a response for the rejected wrong-nonce Ping");
            Sleep(10);
        }
        if (!rejected_without_response)
            throw std::runtime_error("SYSTEM broker did not close the wrong-nonce connection without a response");
        AppendServiceReport(L"broker-pipe-client-protocol-negative=wrong-nonce;connection-closed;response-bytes=0");
    }

    // Next, send a well-formed frame with an unsupported protocol version.
    // It carries the correct session and nonce, isolating version validation.
    {
        ScopedPipeHandle negative_pipe;
        const auto [negative_session_id, negative_nonce] =
            open_authenticated_pipe(negative_pipe);
        void* negative_client = midsunday_restore_client_create(
            negative_session_id, negative_nonce);
        if (!negative_client)
            throw std::runtime_error("Rust broker version-negative client creation failed");
        struct VersionNegativeClientGuard {
            void* value;
            ~VersionNegativeClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } version_negative_client_guard{negative_client};
        BYTE invalid_version_frame[100]{};
        size_t invalid_version_frame_bytes = 0;
        const int32_t negative_status = midsunday_restore_client_create_ping(
            negative_client, invalid_version_frame, sizeof(invalid_version_frame),
            &invalid_version_frame_bytes);
        if (negative_status != midsunday_restore_bridge_status_ok() ||
            invalid_version_frame_bytes != 36)
            throw std::runtime_error("Rust broker could not encode the version-negative Ping frame");
        invalid_version_frame[4] = 2;
        DWORD negative_written = 0;
        Check(WriteFile(negative_pipe.value, invalid_version_frame,
            static_cast<DWORD>(invalid_version_frame_bytes), &negative_written, nullptr),
            "WriteFile(unsupported-version Ping to authenticated SYSTEM broker)");
        if (negative_written != invalid_version_frame_bytes)
            throw std::runtime_error("unsupported-version Ping frame was partially written");
        bool rejected_without_response = false;
        const ULONGLONG negative_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < negative_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(negative_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    rejected_without_response = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(unsupported-version rejection) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker wrote a response for unsupported protocol version");
            Sleep(10);
        }
        if (!rejected_without_response)
            throw std::runtime_error("SYSTEM broker did not close unsupported-version connection without a response");
        AppendServiceReport(L"broker-pipe-client-protocol-negative=unsupported-version;connection-closed;response-bytes=0");
    }

    // A correct-session, correct-nonce frame with an unknown operation must
    // also fail closed before any Worker is launched or response is written.
    {
        ScopedPipeHandle negative_pipe;
        const auto [negative_session_id, negative_nonce] =
            open_authenticated_pipe(negative_pipe);
        void* negative_client = midsunday_restore_client_create(
            negative_session_id, negative_nonce);
        if (!negative_client)
            throw std::runtime_error("Rust broker operation-negative client creation failed");
        struct OperationNegativeClientGuard {
            void* value;
            ~OperationNegativeClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } operation_negative_client_guard{negative_client};
        BYTE invalid_operation_frame[100]{};
        size_t invalid_operation_frame_bytes = 0;
        const int32_t negative_status = midsunday_restore_client_create_ping(
            negative_client, invalid_operation_frame, sizeof(invalid_operation_frame),
            &invalid_operation_frame_bytes);
        if (negative_status != midsunday_restore_bridge_status_ok() ||
            invalid_operation_frame_bytes != 36)
            throw std::runtime_error("Rust broker could not encode the operation-negative Ping frame");
        invalid_operation_frame[6] = 0xFF;
        invalid_operation_frame[7] = 0xFF;
        DWORD negative_written = 0;
        Check(WriteFile(negative_pipe.value, invalid_operation_frame,
            static_cast<DWORD>(invalid_operation_frame_bytes), &negative_written, nullptr),
            "WriteFile(unsupported-operation frame to authenticated SYSTEM broker)");
        if (negative_written != invalid_operation_frame_bytes)
            throw std::runtime_error("unsupported-operation frame was partially written");
        bool rejected_without_response = false;
        const ULONGLONG negative_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < negative_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(negative_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    rejected_without_response = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(unsupported-operation rejection) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker wrote a response for unsupported operation");
            Sleep(10);
        }
        if (!rejected_without_response)
            throw std::runtime_error("SYSTEM broker did not close unsupported-operation connection without a response");
        AppendServiceReport(L"broker-pipe-client-protocol-negative=unsupported-operation;connection-closed;response-bytes=0");
    }

    // STATUS is syntactically valid in the framing crate but has no Worker
    // equivalent in this diagnostic bridge. It must be rejected at the
    // authorization boundary without launching a Worker or writing a response.
    {
        ScopedPipeHandle negative_pipe;
        const auto [negative_session_id, negative_nonce] =
            open_authenticated_pipe(negative_pipe);
        void* negative_client = midsunday_restore_client_create(
            negative_session_id, negative_nonce);
        if (!negative_client)
            throw std::runtime_error("Rust broker STATUS-negative client creation failed");
        struct StatusNegativeClientGuard {
            void* value;
            ~StatusNegativeClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } status_negative_client_guard{negative_client};
        BYTE status_frame[100]{};
        size_t status_frame_bytes = 0;
        const int32_t status = midsunday_restore_client_create_ping(
            negative_client, status_frame, sizeof(status_frame), &status_frame_bytes);
        if (status != midsunday_restore_bridge_status_ok() || status_frame_bytes != 36)
            throw std::runtime_error("Rust broker could not encode the STATUS-negative frame");
        status_frame[6] = 2;
        status_frame[7] = 0;
        DWORD status_written = 0;
        Check(WriteFile(negative_pipe.value, status_frame,
            static_cast<DWORD>(status_frame_bytes), &status_written, nullptr),
            "WriteFile(unauthorized STATUS frame to authenticated SYSTEM broker)");
        if (status_written != status_frame_bytes)
            throw std::runtime_error("unauthorized STATUS frame was partially written");
        bool rejected_without_response = false;
        const ULONGLONG status_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < status_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(negative_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    rejected_without_response = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(unauthorized STATUS rejection) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker wrote a response for unauthorized STATUS operation");
            Sleep(10);
        }
        if (!rejected_without_response)
            throw std::runtime_error("SYSTEM broker did not close unauthorized STATUS connection without a response");
        AppendServiceReport(L"broker-pipe-client-protocol-negative=status-operation;connection-closed;response-bytes=0");
    }

    // A correctly authenticated Ping with request_id zero is malformed and
    // must be rejected before the broker launches a Worker or writes a response.
    {
        ScopedPipeHandle negative_pipe;
        const auto [negative_session_id, negative_nonce] =
            open_authenticated_pipe(negative_pipe);
        void* negative_client = midsunday_restore_client_create(
            negative_session_id, negative_nonce);
        if (!negative_client)
            throw std::runtime_error("Rust broker zero-request-id client creation failed");
        struct ZeroRequestIdClientGuard {
            void* value;
            ~ZeroRequestIdClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } zero_request_id_client_guard{negative_client};
        BYTE zero_request_id_frame[100]{};
        size_t zero_request_id_frame_bytes = 0;
        const int32_t negative_status = midsunday_restore_client_create_ping(
            negative_client, zero_request_id_frame, sizeof(zero_request_id_frame),
            &zero_request_id_frame_bytes);
        if (negative_status != midsunday_restore_bridge_status_ok() ||
            zero_request_id_frame_bytes != 36)
            throw std::runtime_error("Rust broker could not encode the zero-request-id Ping frame");
        memset(zero_request_id_frame + 12, 0, 8);
        DWORD negative_written = 0;
        Check(WriteFile(negative_pipe.value, zero_request_id_frame,
            static_cast<DWORD>(zero_request_id_frame_bytes), &negative_written, nullptr),
            "WriteFile(zero-request-id Ping to authenticated SYSTEM broker)");
        if (negative_written != zero_request_id_frame_bytes)
            throw std::runtime_error("zero-request-id Ping frame was partially written");
        bool rejected_without_response = false;
        const ULONGLONG negative_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < negative_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(negative_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    rejected_without_response = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(zero-request-id rejection) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker wrote a response for zero-request-id Ping");
            Sleep(10);
        }
        if (!rejected_without_response)
            throw std::runtime_error("SYSTEM broker did not close zero-request-id connection without a response");
        AppendServiceReport(L"broker-pipe-client-protocol-negative=zero-request-id;connection-closed;response-bytes=0");
    }

    // A valid-sized frame with a corrupted magic value must be rejected
    // before the broker launches a Worker or writes a protocol response.
    {
        ScopedPipeHandle negative_pipe;
        const auto [negative_session_id, negative_nonce] =
            open_authenticated_pipe(negative_pipe);
        void* negative_client = midsunday_restore_client_create(
            negative_session_id, negative_nonce);
        if (!negative_client)
            throw std::runtime_error("Rust broker malformed-magic client creation failed");
        struct MalformedMagicClientGuard {
            void* value;
            ~MalformedMagicClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } malformed_magic_client_guard{negative_client};
        BYTE malformed_magic_frame[100]{};
        size_t malformed_magic_frame_bytes = 0;
        const int32_t negative_status = midsunday_restore_client_create_ping(
            negative_client, malformed_magic_frame, sizeof(malformed_magic_frame),
            &malformed_magic_frame_bytes);
        if (negative_status != midsunday_restore_bridge_status_ok() ||
            malformed_magic_frame_bytes != 36)
            throw std::runtime_error("Rust broker could not encode the malformed-magic Ping frame");
        malformed_magic_frame[0] ^= 0x01;
        DWORD negative_written = 0;
        Check(WriteFile(negative_pipe.value, malformed_magic_frame,
            static_cast<DWORD>(malformed_magic_frame_bytes), &negative_written, nullptr),
            "WriteFile(malformed-magic frame to authenticated SYSTEM broker)");
        if (negative_written != malformed_magic_frame_bytes)
            throw std::runtime_error("malformed-magic frame was partially written");
        bool rejected_without_response = false;
        const ULONGLONG negative_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < negative_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(negative_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    rejected_without_response = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(malformed-magic rejection) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker wrote a response for malformed-magic frame");
            Sleep(10);
        }
        if (!rejected_without_response)
            throw std::runtime_error("SYSTEM broker did not close malformed-magic connection without a response");
        AppendServiceReport(L"broker-pipe-client-protocol-negative=malformed-magic;connection-closed;response-bytes=0");
    }

    // Reject protocol frames shorter or longer than the fixed 36-byte format.
    // The 64-byte case is above the protocol limit but within the broker's
    // 100-byte read buffer, preserving a single complete pipe message.
    const auto run_frame_length_negative_test = [&](const wchar_t* label, DWORD frame_size) {
        ScopedPipeHandle negative_pipe;
        (void)open_authenticated_pipe(negative_pipe);
        std::vector<BYTE> invalid_frame(frame_size, 0x41);
        DWORD negative_written = 0;
        Check(WriteFile(negative_pipe.value, invalid_frame.data(), frame_size,
            &negative_written, nullptr), "WriteFile(invalid-length frame to authenticated SYSTEM broker)");
        if (negative_written != frame_size)
            throw std::runtime_error("invalid-length protocol frame was partially written");
        // The broker disconnects before appending its rejection record.
        // Wait for that authoritative server-side record rather than flushing
        // the client pipe: FlushFileBuffers can itself return
        // ERROR_PIPE_NOT_CONNECTED after the broker correctly rejects and
        // closes a transport-oversized message (ERROR_MORE_DATA).
        const std::wstring expected_broker_record =
            frame_size > 100
                ? L"system-broker-pipe-protocol-negative=transport-oversized-frame;rejected=1;worker-launches=0;response-bytes=0;read-error=ERROR_MORE_DATA"
                : (frame_size < 36
                    ? L"system-broker-pipe-protocol-negative=short-frame;rejected=1;worker-launches=0;response-bytes=0"
                    : L"system-broker-pipe-protocol-negative=oversized-frame;rejected=1;worker-launches=0;response-bytes=0");
        bool broker_rejection_observed = false;
        const ULONGLONG broker_rejection_deadline = GetTickCount64() + 5000;
        while (GetTickCount64() < broker_rejection_deadline) {
            if (ReadFile(g_report_path).find(expected_broker_record) != std::wstring::npos) {
                broker_rejection_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!broker_rejection_observed)
            throw std::runtime_error(
                "SYSTEM broker did not record invalid-length frame rejection within the bounded wait;frame-bytes=" +
                std::to_string(frame_size));
        bool rejected_without_response = false;
        const ULONGLONG negative_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < negative_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(negative_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    rejected_without_response = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(invalid-length rejection) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker wrote a response for an invalid-length frame");
            Sleep(10);
        }
        if (!rejected_without_response)
            throw std::runtime_error("SYSTEM broker did not close an invalid-length connection without a response");
        AppendServiceReport(std::wstring(L"broker-pipe-client-protocol-negative=") +
            label + L";connection-closed;response-bytes=0");
    };
    run_frame_length_negative_test(L"short-frame", 12);
    run_frame_length_negative_test(L"oversized-frame", 64);
    run_frame_length_negative_test(L"transport-oversized-frame", 128);

    // Authenticate a real LocalService peer but deliberately withhold its
    // protocol frame. The broker must enforce its bounded frame deadline,
    // close only this connection, launch no Worker, and remain available.
    {
        ScopedPipeHandle timeout_pipe;
        (void)open_authenticated_pipe(timeout_pipe);
        const std::wstring expected_timeout_record =
            L"system-broker-pipe-frame-timeout=expired;rejected=1;worker-launches=0;worker-response-bytes=0";
        bool timeout_observed = false;
        const ULONGLONG timeout_record_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < timeout_record_deadline) {
            if (ReadFile(g_report_path).find(expected_timeout_record) != std::wstring::npos) {
                timeout_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!timeout_observed)
            throw std::runtime_error("SYSTEM broker did not record the authenticated protocol-frame timeout within the bounded wait");

        bool connection_closed = false;
        const ULONGLONG timeout_close_deadline = GetTickCount64() + 3000;
        while (GetTickCount64() < timeout_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(timeout_pipe.value, nullptr, 0, nullptr, &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    connection_closed = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(authenticated frame-timeout closure) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker sent data on a timed-out authenticated connection");
            Sleep(10);
        }
        if (!connection_closed)
            throw std::runtime_error("SYSTEM broker did not close the authenticated frame-timeout connection");
        AppendServiceReport(L"broker-pipe-client-frame-timeout=connection-closed;worker-response-bytes=0");
    }

    // Authenticate a second real LocalService peer and again deliberately withhold its
    // protocol frame. The broker must enforce a second bounded frame deadline,
    // close only this connection, launch no Worker, and remain available.
    {
        ScopedPipeHandle timeout_pipe;
        const auto [timeout_session_id, timeout_nonce] = open_authenticated_pipe(timeout_pipe);
        void* late_frame_client = midsunday_restore_client_create(
            timeout_session_id, timeout_nonce);
        if (!late_frame_client)
            throw std::runtime_error("Rust late-frame client creation failed");
        struct LateFrameClientGuard {
            void* value;
            ~LateFrameClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } late_frame_client_guard{late_frame_client};
        BYTE late_ping_frame[100]{};
        size_t late_ping_frame_bytes = 0;
        const int32_t late_ping_status = midsunday_restore_client_create_ping(
            late_frame_client, late_ping_frame, sizeof(late_ping_frame),
            &late_ping_frame_bytes);
        if (late_ping_status != midsunday_restore_bridge_status_ok() ||
            late_ping_frame_bytes != 36)
            throw std::runtime_error("Rust client could not create valid Ping for post-timeout delivery test");
        const std::wstring expected_timeout_record =
            L"system-broker-pipe-frame-timeout=expired;rejected=1;worker-launches=0;worker-response-bytes=0";
        bool two_timeouts_observed = false;
        const ULONGLONG timeout_record_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < timeout_record_deadline) {
            const std::wstring current_report = ReadFile(g_report_path);
            const size_t first_timeout = current_report.find(expected_timeout_record);
            if (first_timeout != std::wstring::npos &&
                current_report.find(expected_timeout_record, first_timeout + expected_timeout_record.size()) != std::wstring::npos) {
                two_timeouts_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!two_timeouts_observed)
            throw std::runtime_error("SYSTEM broker did not record two authenticated protocol-frame timeouts within the bounded wait");

        bool connection_closed = false;
        const ULONGLONG timeout_close_deadline = GetTickCount64() + 3000;
        while (GetTickCount64() < timeout_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(timeout_pipe.value, nullptr, 0, nullptr, &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    connection_closed = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(authenticated frame-timeout closure) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker sent data on a timed-out authenticated connection");
            Sleep(10);
        }
        if (!connection_closed)
            throw std::runtime_error("SYSTEM broker did not close the authenticated frame-timeout connection");

        // A valid Ping created for this authenticated session must not be
        // accepted if the client tries to send it only after the frame deadline
        // has expired and the broker has disconnected the pipe.
        DWORD late_written = 0;
        if (WriteFile(timeout_pipe.value, late_ping_frame,
                static_cast<DWORD>(late_ping_frame_bytes), &late_written, nullptr))
            throw std::runtime_error("SYSTEM broker accepted a valid Ping sent after the authenticated frame timeout");
        const DWORD late_write_error = GetLastError();
        if (late_write_error != ERROR_BROKEN_PIPE &&
            late_write_error != ERROR_PIPE_NOT_CONNECTED &&
            late_write_error != ERROR_NO_DATA)
            throw std::runtime_error("late Ping write failed for an unexpected reason after timeout;win32=" +
                std::to_string(late_write_error));

        DWORD late_response_bytes = 0;
        if (PeekNamedPipe(timeout_pipe.value, nullptr, 0, nullptr,
                &late_response_bytes, nullptr)) {
            if (late_response_bytes != 0)
                throw std::runtime_error("SYSTEM broker sent a response after rejecting a late post-timeout Ping");
        } else {
            const DWORD peek_error = GetLastError();
            if (peek_error != ERROR_BROKEN_PIPE &&
                peek_error != ERROR_PIPE_NOT_CONNECTED &&
                peek_error != ERROR_NO_DATA)
                throw std::runtime_error("PeekNamedPipe(post-timeout late Ping) failed;win32=" +
                    std::to_string(peek_error));
        }
        AppendServiceReport(L"broker-pipe-client-late-frame-after-timeout=rejected;write-error=" +
            std::to_wstring(late_write_error) + L";worker-response-bytes=0");
        AppendServiceReport(L"broker-pipe-client-frame-timeout=second-connection-closed;worker-response-bytes=0");
    }

    // Preserve a valid Ping from a prior authenticated session, then disconnect
    // before sending it. The next authenticated connection must reject this
    // stale session tuple without launching a Worker or fabricating a response.
    BYTE stale_session_ping_frame[100]{};
    size_t stale_session_ping_frame_bytes = 0;
    uint64_t stale_session_id = 0;
    uint64_t stale_session_nonce = 0;
    {
        ScopedPipeHandle disconnect_pipe;
        const auto [old_session_id, old_nonce] = open_authenticated_pipe(disconnect_pipe);
        stale_session_id = old_session_id;
        stale_session_nonce = old_nonce;
        void* replay_source_client = midsunday_restore_client_create(
            old_session_id, old_nonce);
        if (!replay_source_client)
            throw std::runtime_error("Rust stale-session replay source client creation failed");
        struct ReplaySourceClientGuard {
            void* value;
            ~ReplaySourceClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } replay_source_client_guard{replay_source_client};
        const int32_t replay_source_status = midsunday_restore_client_create_ping(
            replay_source_client, stale_session_ping_frame,
            sizeof(stale_session_ping_frame), &stale_session_ping_frame_bytes);
        if (replay_source_status != midsunday_restore_bridge_status_ok() ||
            stale_session_ping_frame_bytes != 36)
            throw std::runtime_error("Rust client could not create the prior-session Ping frame");
        disconnect_pipe.CloseChecked("CloseHandle(pre-frame stale-session source disconnect)");

        // The client-side close is not synchronous with the broker's
        // server-side ReadFile. Wait for its authoritative record before
        // opening the replay connection.
        const std::wstring expected_disconnect_record =
            L"system-broker-pipe-client-disconnect=before-frame;rejected=1;worker-launches=0;worker-response-bytes=0";
        bool disconnect_observed = false;
        const ULONGLONG disconnect_deadline = GetTickCount64() + 5000;
        while (GetTickCount64() < disconnect_deadline) {
            const std::wstring current_report = ReadFile(g_report_path);
            if (current_report.find(expected_disconnect_record) != std::wstring::npos) {
                disconnect_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!disconnect_observed)
            throw std::runtime_error("SYSTEM broker did not observe the authenticated pre-frame client disconnect within the bounded wait");
        AppendServiceReport(L"broker-pipe-client-disconnect=after-session-setup;protocol-frame=not-sent;worker-response-bytes=0");
    }

    {
        ScopedPipeHandle replay_pipe;
        const auto [new_session_id, new_nonce] = open_authenticated_pipe(replay_pipe);
        if (new_session_id == stale_session_id || new_nonce == stale_session_nonce)
            throw std::runtime_error("fresh broker session reused a stale replay correlation value");
        DWORD replay_written = 0;
        Check(WriteFile(replay_pipe.value, stale_session_ping_frame,
            static_cast<DWORD>(stale_session_ping_frame_bytes), &replay_written, nullptr),
            "WriteFile(stale authenticated-session Ping replay)");
        if (replay_written != stale_session_ping_frame_bytes)
            throw std::runtime_error("stale authenticated-session Ping replay was partially written");

        const std::wstring expected_replay_record =
            L"system-broker-pipe-protocol-negative=stale-session-replay;rejected=1;worker-launches=0;response-bytes=0";
        bool replay_observed = false;
        const ULONGLONG replay_record_deadline = GetTickCount64() + 5000;
        while (GetTickCount64() < replay_record_deadline) {
            if (ReadFile(g_report_path).find(expected_replay_record) != std::wstring::npos) {
                replay_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!replay_observed)
            throw std::runtime_error("SYSTEM broker did not record stale-session replay rejection within the bounded wait");

        bool rejected_without_response = false;
        const ULONGLONG replay_close_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < replay_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(replay_pipe.value, nullptr, 0, nullptr, &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    rejected_without_response = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(stale-session replay rejection) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker wrote a response for a stale-session Ping replay");
            Sleep(10);
        }
        if (!rejected_without_response)
            throw std::runtime_error("SYSTEM broker did not close the stale-session replay connection without a response");
        AppendServiceReport(L"broker-pipe-client-protocol-negative=stale-session-replay;connection-closed;response-bytes=0");
    }

    {
        // Replay the response-ACK marker from a prior accepted session as the
        // first message on a fresh authenticated connection. ACKR is not a
        // request frame and must not authenticate, launch a Worker, or elicit
        // a response in this new protocol phase.
        ScopedPipeHandle ack_replay_pipe;
        (void)open_authenticated_pipe(ack_replay_pipe);
        const BYTE replayed_response_ack[] = { 'A', 'C', 'K', 'R' };
        DWORD replayed_ack_written = 0;
        Check(WriteFile(ack_replay_pipe.value, replayed_response_ack,
            sizeof(replayed_response_ack), &replayed_ack_written, nullptr),
            "WriteFile(prior-session response ACKR as fresh request)");
        if (replayed_ack_written != sizeof(replayed_response_ack))
            throw std::runtime_error("cross-session response ACKR replay was partially written");

        const std::wstring expected_ack_replay_record =
            L"system-broker-pipe-protocol-negative=response-ack-replay-as-request;rejected=1;worker-launches=0;response-bytes=0";
        bool ack_replay_observed = false;
        const ULONGLONG ack_replay_record_deadline = GetTickCount64() + 5000;
        while (GetTickCount64() < ack_replay_record_deadline) {
            if (ReadFile(g_report_path).find(expected_ack_replay_record) != std::wstring::npos) {
                ack_replay_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!ack_replay_observed)
            throw std::runtime_error("SYSTEM broker did not classify cross-session ACKR replay as an invalid request");

        bool ack_replay_connection_closed = false;
        const ULONGLONG ack_replay_close_deadline = GetTickCount64() + 5000;
        while (GetTickCount64() < ack_replay_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(ack_replay_pipe.value, nullptr, 0, nullptr, &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    ack_replay_connection_closed = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(cross-session ACKR replay closure) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("SYSTEM broker sent a response after rejecting cross-session ACKR replay");
            Sleep(10);
        }
        if (!ack_replay_connection_closed)
            throw std::runtime_error("SYSTEM broker did not close the cross-session ACKR replay connection");
        AppendServiceReport(L"broker-pipe-client-protocol-negative=response-ack-replay-as-request;connection-closed;response-bytes=0;worker-launches=0");
    }

    {
        // First, send a malformed ACK before any ACK timeout has occurred. This
        // proves malformed input is classified independently of test ordering.
        ScopedPipeHandle malformed_ack_pipe;
        const auto [malformed_ack_session_id, malformed_ack_nonce] =
            open_authenticated_pipe(malformed_ack_pipe);
        void* malformed_ack_client = midsunday_restore_client_create(
            malformed_ack_session_id, malformed_ack_nonce);
        if (!malformed_ack_client)
            throw std::runtime_error("Rust malformed-response-ACK client creation failed");
        struct MalformedAckClientGuard {
            void* value;
            ~MalformedAckClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } malformed_ack_client_guard{malformed_ack_client};

        BYTE malformed_ack_ping[100]{};
        size_t malformed_ack_ping_bytes = 0;
        const int32_t malformed_ack_ping_status =
            midsunday_restore_client_create_ping(malformed_ack_client,
                malformed_ack_ping, sizeof(malformed_ack_ping), &malformed_ack_ping_bytes);
        if (malformed_ack_ping_status != midsunday_restore_bridge_status_ok() ||
            malformed_ack_ping_bytes != 36)
            throw std::runtime_error("Rust client could not create Ping for malformed response-ACK test");
        DWORD malformed_ack_ping_written = 0;
        Check(WriteFile(malformed_ack_pipe.value, malformed_ack_ping,
            static_cast<DWORD>(malformed_ack_ping_bytes), &malformed_ack_ping_written, nullptr),
            "WriteFile(Ping for malformed response-ACK test)");
        if (malformed_ack_ping_written != malformed_ack_ping_bytes)
            throw std::runtime_error("malformed response-ACK Ping frame was partially written");

        BYTE malformed_ack_response[100]{};
        DWORD malformed_ack_response_bytes = 0;
        bool malformed_ack_response_received = false;
        const ULONGLONG malformed_ack_response_deadline = GetTickCount64() + 10000;
        while (GetTickCount64() < malformed_ack_response_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(malformed_ack_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                    throw std::runtime_error("broker closed malformed-ACK connection before sending its response");
                throw std::runtime_error("PeekNamedPipe(malformed response-ACK response) failed;win32=" +
                    std::to_string(error));
            }
            if (available == 0) {
                Sleep(10);
                continue;
            }
            Check(ReadFile(malformed_ack_pipe.value, malformed_ack_response,
                sizeof(malformed_ack_response), &malformed_ack_response_bytes, nullptr),
                "ReadFile(malformed response-ACK broker response)");
            if (malformed_ack_response_bytes == 0)
                throw std::runtime_error("broker returned an empty response in malformed response-ACK test");
            malformed_ack_response_received = true;
            break;
        }
        if (!malformed_ack_response_received)
            throw std::runtime_error("broker did not return response before malformed response-ACK test deadline");
        const int32_t malformed_ack_accept_status =
            midsunday_restore_client_accept_response(malformed_ack_client,
                malformed_ack_response, malformed_ack_response_bytes);
        if (malformed_ack_accept_status != midsunday_restore_bridge_status_ok())
            throw std::runtime_error("Rust client rejected valid response before malformed ACK injection;status=" +
                std::to_string(malformed_ack_accept_status));

        // Send a message larger than the broker's fixed four-byte ACK
        // buffer. ReadFile must report ERROR_MORE_DATA and the broker must
        // reject/close it without draining untrusted trailing message bytes.
        const BYTE malformed_ack[] = { 'N', 'O', 'P', 'E', 'X', 'T', 'R', 'A' };
        DWORD malformed_ack_written = 0;
        Check(WriteFile(malformed_ack_pipe.value, malformed_ack,
            sizeof(malformed_ack), &malformed_ack_written, nullptr),
            "WriteFile(oversized malformed broker response ACK)");
        if (malformed_ack_written != sizeof(malformed_ack))
            throw std::runtime_error("oversized malformed response ACK was partially written");

        const std::wstring malformed_ack_prefix =
            L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-frame=oversized;ack-bytes-at-least=4;retry=0";
        bool malformed_ack_observed = false;
        const ULONGLONG malformed_ack_record_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < malformed_ack_record_deadline) {
            if (ReadFile(g_report_path).find(malformed_ack_prefix) != std::wstring::npos) {
                malformed_ack_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!malformed_ack_observed)
            throw std::runtime_error("broker did not record rejection of malformed response ACK");

        bool malformed_ack_connection_closed = false;
        const ULONGLONG malformed_ack_close_deadline = GetTickCount64() + 3000;
        while (GetTickCount64() < malformed_ack_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(malformed_ack_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    malformed_ack_connection_closed = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(malformed response-ACK closure) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("broker sent unexpected data after malformed response ACK");
            Sleep(10);
        }
        if (!malformed_ack_connection_closed)
            throw std::runtime_error("broker did not close malformed response-ACK connection");
        AppendServiceReport(L"broker-pipe-client-response-ack-malformed=connection-closed;extra-response-bytes=0;worker-terminated=1");
    }

    {
        // Next, send a one-byte ACK after the oversized-ACK rejection. The broker
        // must classify this short frame separately from an ACK timeout.
        ScopedPipeHandle short_ack_pipe;
        const auto [short_ack_session_id, short_ack_nonce] =
            open_authenticated_pipe(short_ack_pipe);
        void* short_ack_client = midsunday_restore_client_create(
            short_ack_session_id, short_ack_nonce);
        if (!short_ack_client)
            throw std::runtime_error("Rust short-response-ACK client creation failed");
        struct ShortAckClientGuard {
            void* value;
            ~ShortAckClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } short_ack_client_guard{short_ack_client};

        BYTE short_ack_ping[100]{};
        size_t short_ack_ping_bytes = 0;
        const int32_t short_ack_ping_status =
            midsunday_restore_client_create_ping(short_ack_client,
                short_ack_ping, sizeof(short_ack_ping), &short_ack_ping_bytes);
        if (short_ack_ping_status != midsunday_restore_bridge_status_ok() ||
            short_ack_ping_bytes != 36)
            throw std::runtime_error("Rust client could not create Ping for short response-ACK test");
        DWORD short_ack_ping_written = 0;
        Check(WriteFile(short_ack_pipe.value, short_ack_ping,
            static_cast<DWORD>(short_ack_ping_bytes), &short_ack_ping_written, nullptr),
            "WriteFile(Ping for short response-ACK test)");
        if (short_ack_ping_written != short_ack_ping_bytes)
            throw std::runtime_error("short response-ACK Ping frame was partially written");

        BYTE short_ack_response[100]{};
        DWORD short_ack_response_bytes = 0;
        bool short_ack_response_received = false;
        const ULONGLONG short_ack_response_deadline = GetTickCount64() + 10000;
        while (GetTickCount64() < short_ack_response_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(short_ack_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                    throw std::runtime_error("broker closed short-ACK connection before sending its response");
                throw std::runtime_error("PeekNamedPipe(short response-ACK response) failed;win32=" +
                    std::to_string(error));
            }
            if (available == 0) {
                Sleep(10);
                continue;
            }
            Check(ReadFile(short_ack_pipe.value, short_ack_response,
                sizeof(short_ack_response), &short_ack_response_bytes, nullptr),
                "ReadFile(short response-ACK broker response)");
            if (short_ack_response_bytes == 0)
                throw std::runtime_error("broker returned an empty response in short response-ACK test");
            short_ack_response_received = true;
            break;
        }
        if (!short_ack_response_received)
            throw std::runtime_error("broker did not return response before short response-ACK test deadline");
        const int32_t short_ack_accept_status =
            midsunday_restore_client_accept_response(short_ack_client,
                short_ack_response, short_ack_response_bytes);
        if (short_ack_accept_status != midsunday_restore_bridge_status_ok())
            throw std::runtime_error("Rust client rejected valid response before short ACK injection;status=" +
                std::to_string(short_ack_accept_status));

        // Send a one-byte ACK. The broker requires exactly four bytes and must
        // reject this short message immediately, without treating it as a timeout.
        const BYTE short_ack[] = { 'N' };
        DWORD short_ack_written = 0;
        Check(WriteFile(short_ack_pipe.value, short_ack,
            sizeof(short_ack), &short_ack_written, nullptr),
            "WriteFile(short broker response ACK)");
        if (short_ack_written != sizeof(short_ack))
            throw std::runtime_error("short response ACK was partially written");

        const std::wstring short_ack_prefix =
            L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=1;retry=0";
        bool short_ack_observed = false;
        const ULONGLONG short_ack_record_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < short_ack_record_deadline) {
            if (ReadFile(g_report_path).find(short_ack_prefix) != std::wstring::npos) {
                short_ack_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!short_ack_observed)
            throw std::runtime_error("broker did not record rejection of the one-byte response ACK");

        bool short_ack_connection_closed = false;
        const ULONGLONG short_ack_close_deadline = GetTickCount64() + 3000;
        while (GetTickCount64() < short_ack_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(short_ack_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    short_ack_connection_closed = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(short response-ACK closure) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("broker sent unexpected data after short response ACK");
            Sleep(10);
        }
        if (!short_ack_connection_closed)
            throw std::runtime_error("broker did not close short response-ACK connection");
        AppendServiceReport(L"broker-pipe-client-response-ack-short=connection-closed;extra-response-bytes=0;worker-terminated=1");
    }

    {
        // Next, send a three-byte ACK after the oversized-ACK rejection. The broker
        // must classify this partial frame separately from an ACK timeout.
        ScopedPipeHandle partial_ack_pipe;
        const auto [partial_ack_session_id, partial_ack_nonce] =
            open_authenticated_pipe(partial_ack_pipe);
        void* partial_ack_client = midsunday_restore_client_create(
            partial_ack_session_id, partial_ack_nonce);
        if (!partial_ack_client)
            throw std::runtime_error("Rust partial-response-ACK client creation failed");
        struct PartialAckClientGuard {
            void* value;
            ~PartialAckClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } partial_ack_client_guard{partial_ack_client};

        BYTE partial_ack_ping[100]{};
        size_t partial_ack_ping_bytes = 0;
        const int32_t partial_ack_ping_status =
            midsunday_restore_client_create_ping(partial_ack_client,
                partial_ack_ping, sizeof(partial_ack_ping), &partial_ack_ping_bytes);
        if (partial_ack_ping_status != midsunday_restore_bridge_status_ok() ||
            partial_ack_ping_bytes != 36)
            throw std::runtime_error("Rust client could not create Ping for partial response-ACK test");
        DWORD partial_ack_ping_written = 0;
        Check(WriteFile(partial_ack_pipe.value, partial_ack_ping,
            static_cast<DWORD>(partial_ack_ping_bytes), &partial_ack_ping_written, nullptr),
            "WriteFile(Ping for partial response-ACK test)");
        if (partial_ack_ping_written != partial_ack_ping_bytes)
            throw std::runtime_error("partial response-ACK Ping frame was partially written");

        BYTE partial_ack_response[100]{};
        DWORD partial_ack_response_bytes = 0;
        bool partial_ack_response_received = false;
        const ULONGLONG partial_ack_response_deadline = GetTickCount64() + 10000;
        while (GetTickCount64() < partial_ack_response_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(partial_ack_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                    throw std::runtime_error("broker closed partial-ACK connection before sending its response");
                throw std::runtime_error("PeekNamedPipe(partial response-ACK response) failed;win32=" +
                    std::to_string(error));
            }
            if (available == 0) {
                Sleep(10);
                continue;
            }
            Check(ReadFile(partial_ack_pipe.value, partial_ack_response,
                sizeof(partial_ack_response), &partial_ack_response_bytes, nullptr),
                "ReadFile(partial response-ACK broker response)");
            if (partial_ack_response_bytes == 0)
                throw std::runtime_error("broker returned an empty response in partial response-ACK test");
            partial_ack_response_received = true;
            break;
        }
        if (!partial_ack_response_received)
            throw std::runtime_error("broker did not return response before partial response-ACK test deadline");
        const int32_t partial_ack_accept_status =
            midsunday_restore_client_accept_response(partial_ack_client,
                partial_ack_response, partial_ack_response_bytes);
        if (partial_ack_accept_status != midsunday_restore_bridge_status_ok())
            throw std::runtime_error("Rust client rejected valid response before partial ACK injection;status=" +
                std::to_string(partial_ack_accept_status));

        // Send a three-byte ACK. The broker requires exactly four bytes and must
        // reject this partial message immediately, without treating it as a timeout.
        const BYTE partial_ack[] = { 'A', 'C', 'K' };
        DWORD partial_ack_written = 0;
        Check(WriteFile(partial_ack_pipe.value, partial_ack,
            sizeof(partial_ack), &partial_ack_written, nullptr),
            "WriteFile(partial broker response ACK)");
        if (partial_ack_written != sizeof(partial_ack))
            throw std::runtime_error("partial response ACK was partially written");

        const std::wstring partial_ack_prefix =
            L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=3;retry=0";
        bool partial_ack_observed = false;
        const ULONGLONG partial_ack_record_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < partial_ack_record_deadline) {
            if (ReadFile(g_report_path).find(partial_ack_prefix) != std::wstring::npos) {
                partial_ack_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!partial_ack_observed)
            throw std::runtime_error("broker did not record rejection of the three-byte response ACK");

        bool partial_ack_connection_closed = false;
        const ULONGLONG partial_ack_close_deadline = GetTickCount64() + 3000;
        while (GetTickCount64() < partial_ack_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(partial_ack_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    partial_ack_connection_closed = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(partial response-ACK closure) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("broker sent unexpected data after partial response ACK");
            Sleep(10);
        }
        if (!partial_ack_connection_closed)
            throw std::runtime_error("broker did not close partial response-ACK connection");
        AppendServiceReport(L"broker-pipe-client-response-ack-partial=connection-closed;extra-response-bytes=0;worker-terminated=1");
    }

    {
        // Next, send a four-byte ACK after the short-ACK rejection. The broker
        // must classify this wrong-content frame separately from an ACK timeout.
        ScopedPipeHandle wrong_content_ack_pipe;
        const auto [wrong_content_ack_session_id, wrong_content_ack_nonce] =
            open_authenticated_pipe(wrong_content_ack_pipe);
        void* wrong_content_ack_client = midsunday_restore_client_create(
            wrong_content_ack_session_id, wrong_content_ack_nonce);
        if (!wrong_content_ack_client)
            throw std::runtime_error("Rust wrong-content-response-ACK client creation failed");
        struct WrongContentAckClientGuard {
            void* value;
            ~WrongContentAckClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } wrong_content_ack_client_guard{wrong_content_ack_client};

        BYTE wrong_content_ack_ping[100]{};
        size_t wrong_content_ack_ping_bytes = 0;
        const int32_t wrong_content_ack_ping_status =
            midsunday_restore_client_create_ping(wrong_content_ack_client,
                wrong_content_ack_ping, sizeof(wrong_content_ack_ping), &wrong_content_ack_ping_bytes);
        if (wrong_content_ack_ping_status != midsunday_restore_bridge_status_ok() ||
            wrong_content_ack_ping_bytes != 36)
            throw std::runtime_error("Rust client could not create Ping for wrong-content response-ACK test");
        DWORD wrong_content_ack_ping_written = 0;
        Check(WriteFile(wrong_content_ack_pipe.value, wrong_content_ack_ping,
            static_cast<DWORD>(wrong_content_ack_ping_bytes), &wrong_content_ack_ping_written, nullptr),
            "WriteFile(Ping for wrong-content response-ACK test)");
        if (wrong_content_ack_ping_written != wrong_content_ack_ping_bytes)
            throw std::runtime_error("wrong-content response-ACK Ping frame was partially written");

        BYTE wrong_content_ack_response[100]{};
        DWORD wrong_content_ack_response_bytes = 0;
        bool wrong_content_ack_response_received = false;
        const ULONGLONG wrong_content_ack_response_deadline = GetTickCount64() + 10000;
        while (GetTickCount64() < wrong_content_ack_response_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(wrong_content_ack_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                    throw std::runtime_error("broker closed wrong-content-ACK connection before sending its response");
                throw std::runtime_error("PeekNamedPipe(wrong-content response-ACK response) failed;win32=" +
                    std::to_string(error));
            }
            if (available == 0) {
                Sleep(10);
                continue;
            }
            Check(ReadFile(wrong_content_ack_pipe.value, wrong_content_ack_response,
                sizeof(wrong_content_ack_response), &wrong_content_ack_response_bytes, nullptr),
                "ReadFile(wrong-content response-ACK broker response)");
            if (wrong_content_ack_response_bytes == 0)
                throw std::runtime_error("broker returned an empty response in wrong-content response-ACK test");
            wrong_content_ack_response_received = true;
            break;
        }
        if (!wrong_content_ack_response_received)
            throw std::runtime_error("broker did not return response before wrong-content response-ACK test deadline");
        const int32_t wrong_content_ack_accept_status =
            midsunday_restore_client_accept_response(wrong_content_ack_client,
                wrong_content_ack_response, wrong_content_ack_response_bytes);
        if (wrong_content_ack_accept_status != midsunday_restore_bridge_status_ok())
            throw std::runtime_error("Rust client rejected valid response before wrong-content ACK injection;status=" +
                std::to_string(wrong_content_ack_accept_status));

        // Send a four-byte ACK. The broker requires the exact ACKR contents and must reject this four-byte invalid value immediately, without treating it as a timeout.
        const BYTE wrong_content_ack[] = { 'N', 'O', 'P', 'E' };
        DWORD wrong_content_ack_written = 0;
        Check(WriteFile(wrong_content_ack_pipe.value, wrong_content_ack,
            sizeof(wrong_content_ack), &wrong_content_ack_written, nullptr),
            "WriteFile(wrong-content broker response ACK)");
        if (wrong_content_ack_written != sizeof(wrong_content_ack))
            throw std::runtime_error("wrong-content response ACK was partially written");

        const std::wstring wrong_content_ack_prefix =
            L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=4;retry=0";
        bool wrong_content_ack_observed = false;
        const ULONGLONG wrong_content_ack_record_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < wrong_content_ack_record_deadline) {
            if (ReadFile(g_report_path).find(wrong_content_ack_prefix) != std::wstring::npos) {
                wrong_content_ack_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!wrong_content_ack_observed)
            throw std::runtime_error("broker did not record rejection of the four-byte response ACK");

        bool wrong_content_ack_connection_closed = false;
        const ULONGLONG wrong_content_ack_close_deadline = GetTickCount64() + 3000;
        while (GetTickCount64() < wrong_content_ack_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(wrong_content_ack_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    wrong_content_ack_connection_closed = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(wrong-content response-ACK closure) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("broker sent unexpected data after wrong-content response ACK");
            Sleep(10);
        }
        if (!wrong_content_ack_connection_closed)
            throw std::runtime_error("broker did not close wrong-content response-ACK connection");
        AppendServiceReport(L"broker-pipe-client-response-ack-wrong-content=connection-closed;extra-response-bytes=0;worker-terminated=1");
    }

    {
        // A client may receive and validate the response, then disappear before
        // acknowledging it. This must be recorded as a disconnect, not a timeout,
        // and the broker must reap the Worker and continue to the next session.
        ScopedPipeHandle ack_disconnect_pipe;
        const auto [ack_disconnect_session_id, ack_disconnect_nonce] =
            open_authenticated_pipe(ack_disconnect_pipe);
        void* ack_disconnect_client = midsunday_restore_client_create(
            ack_disconnect_session_id, ack_disconnect_nonce);
        if (!ack_disconnect_client)
            throw std::runtime_error("Rust response-ACK-disconnect client creation failed");
        struct AckDisconnectClientGuard {
            void* value;
            ~AckDisconnectClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } ack_disconnect_client_guard{ack_disconnect_client};

        BYTE ack_disconnect_ping[100]{};
        size_t ack_disconnect_ping_bytes = 0;
        const int32_t ack_disconnect_ping_status =
            midsunday_restore_client_create_ping(ack_disconnect_client,
                ack_disconnect_ping, sizeof(ack_disconnect_ping), &ack_disconnect_ping_bytes);
        if (ack_disconnect_ping_status != midsunday_restore_bridge_status_ok() ||
            ack_disconnect_ping_bytes != 36)
            throw std::runtime_error("Rust client could not create Ping for response-ACK-disconnect test");
        DWORD ack_disconnect_ping_written = 0;
        Check(WriteFile(ack_disconnect_pipe.value, ack_disconnect_ping,
            static_cast<DWORD>(ack_disconnect_ping_bytes), &ack_disconnect_ping_written, nullptr),
            "WriteFile(Ping for response-ACK-disconnect test)");
        if (ack_disconnect_ping_written != ack_disconnect_ping_bytes)
            throw std::runtime_error("response-ACK-disconnect Ping frame was partially written");

        BYTE ack_disconnect_response[100]{};
        DWORD ack_disconnect_response_bytes = 0;
        bool ack_disconnect_response_received = false;
        const ULONGLONG ack_disconnect_response_deadline = GetTickCount64() + 10000;
        while (GetTickCount64() < ack_disconnect_response_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(ack_disconnect_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                    throw std::runtime_error("broker closed response-ACK-disconnect connection before sending its response");
                throw std::runtime_error("PeekNamedPipe(response-ACK-disconnect response) failed;win32=" +
                    std::to_string(error));
            }
            if (available == 0) {
                Sleep(10);
                continue;
            }
            Check(ReadFile(ack_disconnect_pipe.value, ack_disconnect_response,
                sizeof(ack_disconnect_response), &ack_disconnect_response_bytes, nullptr),
                "ReadFile(response-ACK-disconnect broker response)");
            if (ack_disconnect_response_bytes == 0)
                throw std::runtime_error("broker returned an empty response in response-ACK-disconnect test");
            ack_disconnect_response_received = true;
            break;
        }
        if (!ack_disconnect_response_received)
            throw std::runtime_error("broker did not return response before response-ACK-disconnect test deadline");
        const int32_t ack_disconnect_accept_status =
            midsunday_restore_client_accept_response(ack_disconnect_client,
                ack_disconnect_response, ack_disconnect_response_bytes);
        if (ack_disconnect_accept_status != midsunday_restore_bridge_status_ok())
            throw std::runtime_error("Rust client rejected valid response before intentional disconnect;status=" +
                std::to_string(ack_disconnect_accept_status));

        // Close the client pipe without sending ACKR.
        ack_disconnect_pipe.CloseChecked("CloseHandle(client pipe before response ACK)");
        const std::wstring ack_disconnect_prefix =
            L"system-broker-pipe-response-ack-disconnect=rejected=1;worker-terminated=1;";
        bool ack_disconnect_observed = false;
        const ULONGLONG ack_disconnect_record_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < ack_disconnect_record_deadline) {
            if (ReadFile(g_report_path).find(ack_disconnect_prefix) != std::wstring::npos) {
                ack_disconnect_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!ack_disconnect_observed)
            throw std::runtime_error("broker did not record client disconnect before response ACK");
        AppendServiceReport(L"broker-pipe-client-response-ack-disconnect=connection-closed;response-validated=1;ack-sent=0;worker-terminated=1");
    }

    {
        // A valid Ping may complete and its response may be delivered, but a
        // client that withholds ACKR must not pin the broker or leave a Worker
        // alive. The broker must close this connection and accept the next one.
        ScopedPipeHandle ack_timeout_pipe;
        const auto [ack_timeout_session_id, ack_timeout_nonce] =
            open_authenticated_pipe(ack_timeout_pipe);
        void* ack_timeout_client = midsunday_restore_client_create(
            ack_timeout_session_id, ack_timeout_nonce);
        if (!ack_timeout_client)
            throw std::runtime_error("Rust response-ACK-timeout client creation failed");
        struct AckTimeoutClientGuard {
            void* value;
            ~AckTimeoutClientGuard() {
                if (value) midsunday_restore_client_destroy(value);
            }
        } ack_timeout_client_guard{ack_timeout_client};

        BYTE ack_timeout_ping[100]{};
        size_t ack_timeout_ping_bytes = 0;
        const int32_t ack_timeout_ping_status =
            midsunday_restore_client_create_ping(ack_timeout_client,
                ack_timeout_ping, sizeof(ack_timeout_ping), &ack_timeout_ping_bytes);
        if (ack_timeout_ping_status != midsunday_restore_bridge_status_ok() ||
            ack_timeout_ping_bytes != 36)
            throw std::runtime_error("Rust client could not create Ping for response-ACK-timeout test");
        DWORD ack_timeout_ping_written = 0;
        Check(WriteFile(ack_timeout_pipe.value, ack_timeout_ping,
            static_cast<DWORD>(ack_timeout_ping_bytes), &ack_timeout_ping_written, nullptr),
            "WriteFile(Ping for response-ACK-timeout test)");
        if (ack_timeout_ping_written != ack_timeout_ping_bytes)
            throw std::runtime_error("response-ACK-timeout Ping frame was partially written");

        BYTE ack_timeout_response[100]{};
        DWORD ack_timeout_response_bytes = 0;
        bool ack_timeout_response_received = false;
        const ULONGLONG ack_timeout_response_deadline = GetTickCount64() + 10000;
        while (GetTickCount64() < ack_timeout_response_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(ack_timeout_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                    throw std::runtime_error("broker closed response-ACK-timeout connection before sending its response");
                throw std::runtime_error("PeekNamedPipe(response-ACK-timeout response) failed;win32=" +
                    std::to_string(error));
            }
            if (available == 0) {
                Sleep(10);
                continue;
            }
            Check(ReadFile(ack_timeout_pipe.value, ack_timeout_response,
                sizeof(ack_timeout_response), &ack_timeout_response_bytes, nullptr),
                "ReadFile(response-ACK-timeout broker response)");
            if (ack_timeout_response_bytes == 0)
                throw std::runtime_error("broker returned an empty response in response-ACK-timeout test");
            ack_timeout_response_received = true;
            break;
        }
        if (!ack_timeout_response_received)
            throw std::runtime_error("broker did not return the validated response before the response-ACK-timeout test deadline");
        const int32_t ack_timeout_accept_status =
            midsunday_restore_client_accept_response(ack_timeout_client,
                ack_timeout_response, ack_timeout_response_bytes);
        if (ack_timeout_accept_status != midsunday_restore_bridge_status_ok())
            throw std::runtime_error("Rust client rejected the valid response before deliberately withholding ACKR;status=" +
                std::to_string(ack_timeout_accept_status));
        AppendServiceReport(L"broker-pipe-client=response-ack-timeout;response-accepted=1;ack-sent=0;response-bytes=" +
            std::to_wstring(ack_timeout_response_bytes));

        const std::wstring ack_timeout_prefix =
            L"system-broker-pipe-response-ack-timeout=expired;rejected=1;worker-terminated=1;response-bytes=";
        bool ack_timeout_observed = false;
        const ULONGLONG ack_timeout_record_deadline = GetTickCount64() + 7000;
        while (GetTickCount64() < ack_timeout_record_deadline) {
            if (ReadFile(g_report_path).find(ack_timeout_prefix) != std::wstring::npos) {
                ack_timeout_observed = true;
                break;
            }
            Sleep(25);
        }
        if (!ack_timeout_observed)
            throw std::runtime_error("broker did not record response-ACK timeout and verified Worker termination");

        bool ack_timeout_connection_closed = false;
        const ULONGLONG ack_timeout_close_deadline = GetTickCount64() + 3000;
        while (GetTickCount64() < ack_timeout_close_deadline) {
            DWORD available = 0;
            if (!PeekNamedPipe(ack_timeout_pipe.value, nullptr, 0, nullptr,
                    &available, nullptr)) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    ack_timeout_connection_closed = true;
                    break;
                }
                if (error == ERROR_NO_DATA) {
                    Sleep(10);
                    continue;
                }
                throw std::runtime_error("PeekNamedPipe(response-ACK-timeout closure) failed;win32=" +
                    std::to_string(error));
            }
            if (available != 0)
                throw std::runtime_error("broker sent duplicate response data after the client accepted the response but withheld ACKR");
            Sleep(10);
        }
        if (!ack_timeout_connection_closed)
            throw std::runtime_error("broker did not close the response-ACK-timeout connection");
        AppendServiceReport(L"broker-pipe-client-response-ack-timeout=connection-closed;extra-response-bytes=0;worker-terminated=1");
    }

    ScopedPipeHandle pipe;
    const auto [session_id, nonce] = open_authenticated_pipe(pipe);
    void* native_client = midsunday_restore_client_create(session_id, nonce);
    if (!native_client)
        throw std::runtime_error("Rust broker client bridge session creation failed");
    struct ClientBridgeGuard {
        void* value;
        ~ClientBridgeGuard() { if (value) midsunday_restore_client_destroy(value); }
    } client_bridge_guard{native_client};

    BYTE ping_frame[100]{};
    size_t ping_frame_bytes = 0;
    const int32_t bridge_status = midsunday_restore_client_create_ping(
        native_client, ping_frame, sizeof(ping_frame), &ping_frame_bytes);
    if (bridge_status != midsunday_restore_bridge_status_ok() ||
        ping_frame_bytes != 36 || ping_frame_bytes > sizeof(ping_frame))
        throw std::runtime_error("Rust broker client could not encode one bounded Ping frame;status=" +
            std::to_string(bridge_status));
    DWORD ping_written = 0;
    Check(WriteFile(pipe.value, ping_frame, static_cast<DWORD>(ping_frame_bytes),
        &ping_written, nullptr), "WriteFile(Rust Ping frame to authenticated SYSTEM broker)");
    if (ping_written != ping_frame_bytes)
        throw std::runtime_error("Rust Ping frame was partially written to SYSTEM broker");
    BYTE broker_response[100]{};
    DWORD broker_response_bytes = 0;
    bool broker_response_received = false;
    const ULONGLONG response_deadline = GetTickCount64() + 10000;
    while (GetTickCount64() < response_deadline) {
        DWORD available = 0;
        if (!PeekNamedPipe(pipe.value, nullptr, 0, nullptr, &available, nullptr)) {
            const DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                throw std::runtime_error("SYSTEM broker disconnected before returning its correlated response;win32=" +
                    std::to_string(error));
            throw std::runtime_error("PeekNamedPipe(SYSTEM broker correlated response) failed;win32=" +
                std::to_string(error));
        }
        if (available == 0) {
            Sleep(10);
            continue;
        }
        if (!ReadFile(pipe.value, broker_response, sizeof(broker_response),
                &broker_response_bytes, nullptr)) {
            const DWORD error = GetLastError();
            if (error == ERROR_MORE_DATA)
                throw std::runtime_error("SYSTEM broker response exceeded the 100-byte frame bound");
            throw std::runtime_error("ReadFile(SYSTEM broker correlated response) failed;win32=" +
                std::to_string(error));
        }
        if (broker_response_bytes == 0)
            throw std::runtime_error("SYSTEM broker returned an empty protocol response");
        broker_response_received = true;
        break;
    }
    if (!broker_response_received)
        throw std::runtime_error("SYSTEM broker correlated response timed out");
    const int32_t response_status = midsunday_restore_client_accept_response(
        native_client, broker_response, broker_response_bytes);
    if (response_status != midsunday_restore_bridge_status_ok())
        throw std::runtime_error("Rust broker client rejected the correlated Worker response;status=" +
            std::to_string(response_status));
    const BYTE response_ack[4] = {'A', 'C', 'K', 'R'};
    DWORD ack_written = 0;
    Check(WriteFile(pipe.value, response_ack, sizeof(response_ack), &ack_written, nullptr),
        "WriteFile(acknowledgement for validated broker response)");
    if (ack_written != sizeof(response_ack))
        throw std::runtime_error("LocalService broker response acknowledgement was partially written");

    // A second valid ACKR on the same authenticated session must not be
    // interpreted as another response acknowledgement. The broker accepts
    // only the first ACKR, then closes this one-shot pipe connection.
    DWORD duplicate_ack_written = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL duplicate_ack_write_succeeded = WriteFile(
        pipe.value, response_ack, sizeof(response_ack), &duplicate_ack_written, nullptr);
    const DWORD duplicate_ack_write_error = duplicate_ack_write_succeeded ? ERROR_SUCCESS : GetLastError();
    if (duplicate_ack_write_succeeded) {
        if (duplicate_ack_written != sizeof(response_ack))
            throw std::runtime_error("duplicate valid response ACKR was only partially written");
    } else if (duplicate_ack_write_error != ERROR_BROKEN_PIPE &&
        duplicate_ack_write_error != ERROR_PIPE_NOT_CONNECTED &&
        duplicate_ack_write_error != ERROR_NO_DATA) {
        throw std::runtime_error("duplicate valid response ACKR failed for an unexpected reason;win32=" +
            std::to_string(duplicate_ack_write_error));
    }

    bool duplicate_ack_connection_closed = false;
    const ULONGLONG duplicate_ack_close_deadline = GetTickCount64() + 10000;
    while (GetTickCount64() < duplicate_ack_close_deadline) {
        DWORD available = 0;
        if (!PeekNamedPipe(pipe.value, nullptr, 0, nullptr, &available, nullptr)) {
            const DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                duplicate_ack_connection_closed = true;
                break;
            }
            if (error == ERROR_NO_DATA) {
                Sleep(10);
                continue;
            }
            throw std::runtime_error("PeekNamedPipe(duplicate response-ACK closure) failed;win32=" +
                std::to_string(error));
        }
        if (available != 0)
            throw std::runtime_error("broker sent another response after the duplicate valid ACKR");
        Sleep(10);
    }
    if (!duplicate_ack_connection_closed)
        throw std::runtime_error("broker did not close the one-shot connection after the first valid response ACKR");

    // Only attempt the second valid Ping after observing that the broker has
    // closed the authenticated pipe. It must now be rejected by the transport,
    // not accepted into a buffer where it could be mistaken for another request.
    DWORD second_request_written = 0;
    SetLastError(ERROR_SUCCESS);
    const BOOL second_request_write_succeeded = WriteFile(
        pipe.value, ping_frame, static_cast<DWORD>(ping_frame_bytes),
        &second_request_written, nullptr);
    const DWORD second_request_write_error =
        second_request_write_succeeded ? ERROR_SUCCESS : GetLastError();
    if (second_request_write_succeeded)
        throw std::runtime_error("second valid Ping was accepted after the broker closed the one-request session");
    if (second_request_write_error != ERROR_BROKEN_PIPE &&
        second_request_write_error != ERROR_PIPE_NOT_CONNECTED &&
        second_request_write_error != ERROR_NO_DATA) {
        throw std::runtime_error("second valid Ping after session closure failed for an unexpected reason;win32=" +
            std::to_string(second_request_write_error));
    }
    // Keep final client lifecycle confirmations out of the shared broker
    // report. The SYSTEM broker and LocalService append concurrently, so the
    // two independent records use a dedicated sidecar with strict validation.
    AppendLifecycleClientReport(L"broker-pipe-client-response-ack-duplicate=attempted=1;connection-closed=1;extra-response-bytes=0;ack-accepted-count=1;owner-crash-worker-retained=1;second-write=" +
        std::wstring(duplicate_ack_write_succeeded ? L"accepted-before-close" : L"rejected-after-close"));
    AppendLifecycleClientReport(L"broker-pipe-client-one-request-per-session=second-request-attempted=1;connection-closed=1;extra-response-bytes=0;worker-launches=1;second-write=" +
        std::wstring(second_request_write_succeeded ? L"accepted-before-close" : L"rejected-after-close"));
    AppendServiceReport(L"broker-pipe-client=connected;rust-ping-sent;frame-bytes=36;response-accepted=1;response-acknowledged=1;response-bytes=" +
        std::to_wstring(broker_response_bytes));
}


static void RunPipeServer() {
    if(g_peer_sid.empty())throw std::runtime_error("expected pipe client SID is missing");
    const std::wstring service_sid=LookupServiceSid(g_service_name);
    const std::wstring pipe_name=L"\\\\.\\pipe\\midSundayRestoreProbe_"+g_service_name;
    const std::wstring sddl=L"D:P(A;;GA;;;SY)(A;;GA;;;"+service_sid+L")(A;;GRGW;;;"+g_peer_sid+L")";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),SDDL_REVISION_1,&descriptor.value,nullptr),
    "ConvertStringSecurityDescriptorToSecurityDescriptorW(named pipe)");
    SECURITY_ATTRIBUTES attributes{};attributes.nLength=sizeof(attributes);attributes.lpSecurityDescriptor=descriptor.value;attributes.bInheritHandle=FALSE;
    ScopedPipeHandle pipe_owner;
    pipe_owner.value=CreateNamedPipeW(pipe_name.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
    PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,1,64,64,0,&attributes);
    const DWORD create_error=GetLastError();
    descriptor.CloseChecked("LocalFree(named-pipe security descriptor)");
    if(pipe_owner.value==INVALID_HANDLE_VALUE)throw std::runtime_error("CreateNamedPipeW(explicit DACL) failed: "+std::to_string(create_error));
    VerifyPipeDacl(pipe_owner.value,service_sid,g_peer_sid);
    AppendServiceReport(L"pipe=ready");
    // Publish SCM readiness before notifying the harness. The harness must
    // never infer SERVICE_RUNNING from the earlier pipe-ready checkpoint.
    if (!ReportStatus(SERVICE_RUNNING)) {
        const DWORD error = GetLastError();
        throw std::runtime_error("SetServiceStatus(SERVICE_RUNNING) failed: " + std::to_string(error));
    }
    AppendServiceReport(L"scm=running");
    unsigned accepted=0;
    unsigned rejected=0;
    HANDLE trusted_process = nullptr;
    for(int session=0;session<5&&(accepted<1||rejected<1);++session) {
        bool connected=false;
        const ULONGLONG connect_deadline=GetTickCount64()+15000;
        while(GetTickCount64()<connect_deadline) {
            if(g_stop_event.Wait(50)==WAIT_OBJECT_0)
                throw std::runtime_error("service stop requested before pipe connection");
            if(ConnectNamedPipe(pipe_owner.value,nullptr)){connected=true;break;}
            const DWORD error=GetLastError();
            if(error==ERROR_PIPE_CONNECTED){connected=true;break;}
            if(error!=ERROR_PIPE_LISTENING&&error!=ERROR_NO_DATA)
                throw std::runtime_error("ConnectNamedPipe failed: "+std::to_string(error));
        }
        if(!connected)throw std::runtime_error("named-pipe connection timed out");
        // Use nonblocking message-mode reads. PeekNamedPipe can keep reporting
        // buffered bytes after a peer closes, while a blocking read can wait
        // indefinitely when a short message is abandoned. ReadFile itself
        // distinguishes no-data, a short message, and a broken connection.
        DWORD receive_mode=PIPE_READMODE_MESSAGE|PIPE_NOWAIT;
        Check(SetNamedPipeHandleState(pipe_owner.value,&receive_mode,nullptr,nullptr),"SetNamedPipeHandleState(nonblocking receive)");
        BYTE frame[36]{};DWORD received=0;BOOL read_ok=FALSE;DWORD read_error=ERROR_SUCCESS;
        bool disconnected=false;bool message_received=false;
        const ULONGLONG read_deadline=GetTickCount64()+5000;
        while(GetTickCount64()<read_deadline) {
            received=0;
            read_ok=ReadFile(pipe_owner.value,frame,sizeof(frame),&received,nullptr);
            if(read_ok) {
                if(received>0){message_received=true;break;}
                AppendServiceReport(L"pipe=partial-disconnect-rejected");
                DisconnectNamedPipe(pipe_owner.value);
                DWORD listen_mode=PIPE_READMODE_MESSAGE|PIPE_NOWAIT;
                Check(SetNamedPipeHandleState(pipe_owner.value,&listen_mode,nullptr,nullptr),"SetNamedPipeHandleState(relisten after empty message)");
                disconnected=true;
                break;
            }
            read_error=GetLastError();
            if(read_error==ERROR_NO_DATA) {
                if(g_stop_event.Wait(25)==WAIT_OBJECT_0)
                    throw std::runtime_error("service stop requested while waiting for request frame");
                Sleep(25);
                continue;
            }
            if(read_error==ERROR_BROKEN_PIPE||read_error==ERROR_PIPE_NOT_CONNECTED) {
                disconnected=true;
                break;
            }
            if(read_error==ERROR_MORE_DATA) {
                AppendServiceReport(L"pipe=malformed-frame-rejected");
                DisconnectNamedPipe(pipe_owner.value);
                DWORD listen_mode=PIPE_READMODE_MESSAGE|PIPE_NOWAIT;
                Check(SetNamedPipeHandleState(pipe_owner.value,&listen_mode,nullptr,nullptr),"SetNamedPipeHandleState(relisten after oversized frame)");
                disconnected=true;
                break;
            }
            throw std::runtime_error("nonblocking pipe frame read failed: "+std::to_string(read_error));
        }
        if(disconnected) {
            if(read_error==ERROR_BROKEN_PIPE||read_error==ERROR_PIPE_NOT_CONNECTED)
                AppendServiceReport(L"pipe=partial-disconnect-rejected");
            // A rejected message is one complete session; resume listening.
            continue;
        }
        if(!message_received)throw std::runtime_error("request did not provide a message before its deadline");
        if(received!=sizeof(frame)) {
            AppendServiceReport(L"pipe=partial-disconnect-rejected");
            DisconnectNamedPipe(pipe_owner.value);
            DWORD listen_mode=PIPE_READMODE_MESSAGE|PIPE_NOWAIT;
            Check(SetNamedPipeHandleState(pipe_owner.value,&listen_mode,nullptr,nullptr),"SetNamedPipeHandleState(relisten after short frame)");
            continue;
        }
        const bool valid=frame[0]=='M'&&frame[1]=='S'&&frame[2]=='R'&&frame[3]=='B'&&ReadU16(frame+4)==1&&
            ReadU16(frame+6)==1&&ReadU32(frame+8)==0&&ReadU64(frame+12)!=0&&ReadU64(frame+20)!=0&&ReadU64(frame+28)!=0;
        if(!valid) {
            AppendServiceReport(L"pipe=malformed-frame-rejected");
            DisconnectNamedPipe(pipe_owner.value);
            DWORD listen_mode=PIPE_READMODE_MESSAGE|PIPE_NOWAIT;
            Check(SetNamedPipeHandleState(pipe_owner.value,&listen_mode,nullptr,nullptr),"SetNamedPipeHandleState(relisten after malformed frame)");
            continue;
        }
        // Delay trusted-client registration until a complete, valid request
        // arrives. Earlier malformed/disconnect probes must still be serviced.
        ULONG_PTR trusted_handle_value = 0;
        const ULONGLONG registration_deadline = GetTickCount64() + 30000;
        while (GetTickCount64() < registration_deadline) {
            const std::wstring contents = ReadFile(g_report_path);
            const std::wstring key = L"pipe-trusted-process-handle=";
            const size_t at = contents.find(key);
            if (at != std::wstring::npos) {
                const size_t begin = at + key.size();
                const size_t end = contents.find_first_of(L"\r\n", begin);
                const std::wstring raw = contents.substr(begin, end == std::wstring::npos ? end : end - begin);
                try { trusted_handle_value = static_cast<ULONG_PTR>(std::stoull(raw)); }
                catch (...) { throw std::runtime_error("trusted process handle registration is malformed"); }
                break;
            }
            if (g_stop_event.Wait(50) == WAIT_OBJECT_0)
                throw std::runtime_error("service stopped before trusted process registration");
        }
        if (!trusted_handle_value) throw std::runtime_error("trusted process handle registration timed out");
        trusted_process = reinterpret_cast<HANDLE>(trusted_handle_value);
        HMODULE kernelbase = GetModuleHandleW(L"KernelBase.dll");
        using CompareObjectHandlesFn = BOOL (WINAPI*)(HANDLE, HANDLE);
        auto compare_objects = kernelbase ? reinterpret_cast<CompareObjectHandlesFn>(
            GetProcAddress(kernelbase, "CompareObjectHandles")) : nullptr;
        if (!compare_objects) throw std::runtime_error("CompareObjectHandles is unavailable");
        AppendServiceReport(L"pipe=trusted-process-registered");
        AppendServiceReport(L"pipe-stage=trusted-handle-loaded");
        DWORD client_process_id = 0;
        DWORD pipe_session_id = 0;
        Check(GetNamedPipeClientProcessId(pipe_owner.value, &client_process_id),
            "GetNamedPipeClientProcessId");
        Check(GetNamedPipeClientSessionId(pipe_owner.value, &pipe_session_id),
            "GetNamedPipeClientSessionId");
        AppendServiceReport(L"pipe-stage=client-pid-session-read pid=" + std::to_wstring(client_process_id) + L" session=" + std::to_wstring(pipe_session_id));
        if (client_process_id == 0)
            throw std::runtime_error("named-pipe client process ID is zero");
        AppendServiceReport(L"pipe-stage=client-impersonation-started");
        SetLastError(ERROR_SUCCESS);
        const BOOL impersonation_ok = ImpersonateNamedPipeClient(pipe_owner.value);
        const DWORD impersonation_error = impersonation_ok ? ERROR_SUCCESS : GetLastError();
        if (!impersonation_ok) {
            // A failed impersonation leaves the service thread in its original
            // security context, so service-only diagnostics are safe here.
            AppendServiceReport(L"pipe-stage=client-impersonation-returned result=false error=" +
                std::to_wstring(impersonation_error));
            AppendServiceReport(L"pipe-stage=client-impersonation-failed error=" +
                std::to_wstring(impersonation_error));
            throw std::runtime_error("ImpersonateNamedPipeClient failed: " +
                std::to_string(impersonation_error));
        }
        // Establish the revert guard immediately. No report-file access is
        // permitted while impersonating: the report lives in LocalService-
        // protected staging and the client must not inherit access to it.
        struct ScopedImpersonation {
            bool active = true;
            ScopedImpersonation() = default;
            ScopedImpersonation(const ScopedImpersonation&) = delete;
            ScopedImpersonation& operator=(const ScopedImpersonation&) = delete;
            ~ScopedImpersonation() { if(active) RevertToSelf(); }
            void RevertChecked() {
                if(!active)return;
                if(!RevertToSelf())
                    throw std::runtime_error("RevertToSelf failed with Win32 error "+std::to_string(GetLastError()));
                active=false;
            }
        } impersonation;
        ScopedTokenHandle client_token;
        const BOOL token_ok=OpenThreadToken(GetCurrentThread(),TOKEN_QUERY,TRUE,&client_token.value);
        const DWORD token_error=GetLastError();
        std::wstring client_sid;
        std::wstring client_logon_sid;
        DWORD token_session_id = 0;
        if(token_ok) {
            client_sid=TokenUserSid(client_token.value);
            client_logon_sid=ReadTokenLogonSid(client_token.value);
            token_session_id=TokenSessionIdValue(client_token.value);
        }
        client_token.CloseChecked("CloseHandle(named-pipe client thread token)");
        impersonation.RevertChecked();
        // Only write service-protected diagnostics after reverting to the
        // LocalService identity. This also proves the API returned successfully.
        AppendServiceReport(L"pipe-stage=client-impersonation-returned result=true error=0");
        AppendServiceReport(L"pipe-stage=client-impersonation-succeeded");
        if(!token_ok||_wcsicmp(client_sid.c_str(),g_peer_sid.c_str())!=0)
            throw std::runtime_error("client token SID mismatch; token error "+std::to_string(token_error));
        if (token_session_id != pipe_session_id)
            throw std::runtime_error("named-pipe session ID does not match the impersonated client token session");
        ScopedFileHandle connecting_process;
        connecting_process.value = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, client_process_id);
        if (!connecting_process.value || connecting_process.value == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            AppendServiceReport(L"pipe-stage=open-client-process-failed error=" + std::to_wstring(error));
            throw std::runtime_error("OpenProcess(pipe client identity) failed: " + std::to_string(error));
        }
        AppendServiceReport(L"pipe-stage=open-client-process-succeeded");
        SetLastError(ERROR_SUCCESS);
        const BOOL is_trusted = compare_objects(trusted_process, connecting_process.value);
        const DWORD compare_error = GetLastError();
        AppendServiceReport(std::wstring(L"pipe-stage=compare-object-handles result=") + (is_trusted ? L"true" : L"false") + L" last-error=" + std::to_wstring(compare_error));
        connecting_process.CloseChecked("CloseHandle(pipe client identity)");
        if (!is_trusted) {
            AppendServiceReport(L"pipe-rejected-client-pid=" + std::to_wstring(client_process_id));
            AppendServiceReport(L"pipe=identity-rejected");
            ++rejected;
            Check(DisconnectNamedPipe(pipe_owner.value), "DisconnectNamedPipe(untrusted process)");
            DWORD listen_mode = PIPE_READMODE_MESSAGE | PIPE_NOWAIT;
            Check(SetNamedPipeHandleState(pipe_owner.value, &listen_mode, nullptr, nullptr),
                "SetNamedPipeHandleState(relisten after identity rejection)");
            continue;
        }
        AppendServiceReport(L"pipe-client-pid=" + std::to_wstring(client_process_id));
        AppendServiceReport(L"pipe-client-session=" + std::to_wstring(pipe_session_id));
        AppendServiceReport(L"pipe-client-logon-sid=" + client_logon_sid);
        AppendServiceReport(L"pipe=trusted-process-matched");
        AppendServiceReport(L"pipe-stage=trusted-client-confirmed");
        const char response[]="PONG";DWORD written=0;
        SetLastError(ERROR_SUCCESS);
        const BOOL write_ok = WriteFile(pipe_owner.value,response,4,&written,nullptr);
        const DWORD write_error = write_ok ? ERROR_SUCCESS : GetLastError();
        AppendServiceReport(L"pipe-stage=pong-write result=" + std::wstring(write_ok ? L"true" : L"false") + L" bytes=" + std::to_wstring(written) + L" error=" + std::to_wstring(write_error));
        if(!write_ok || written!=4)
            throw std::runtime_error("fixed PONG response write failed: "+std::to_string(write_error));
        // Flush waits until the intended client has consumed PONG. Record
        // both the flush and disconnect results before advancing the proof.
        AppendServiceReport(L"pipe-stage=pong-flush-started");
        SetLastError(ERROR_SUCCESS);
        const BOOL flushed=FlushFileBuffers(pipe_owner.value);
        const DWORD flush_error=flushed ? ERROR_SUCCESS : GetLastError();
        AppendServiceReport(L"pipe-stage=pong-flush result=" + std::wstring(flushed ? L"true" : L"false") + L" error=" + std::to_wstring(flush_error));
        SetLastError(ERROR_SUCCESS);
        const BOOL disconnected_ok = DisconnectNamedPipe(pipe_owner.value);
        const DWORD disconnect_error = disconnected_ok ? ERROR_SUCCESS : GetLastError();
        AppendServiceReport(L"pipe-stage=trusted-disconnect result=" + std::wstring(disconnected_ok ? L"true" : L"false") + L" error=" + std::to_wstring(disconnect_error));
        if(!flushed)throw std::runtime_error("fixed PONG response flush failed: "+std::to_string(flush_error));
        if(!disconnected_ok)throw std::runtime_error("DisconnectNamedPipe(trusted client) failed: "+std::to_string(disconnect_error));
        AppendServiceReport(L"pipe=accepted");++accepted;
    }
    if (accepted != 1 || rejected != 1)
        throw std::runtime_error("pipe server did not accept one trusted process and reject one same-SID process");
    if (!CloseHandle(trusted_process))
        throw std::runtime_error("CloseHandle(trusted process handle) failed: " + std::to_string(GetLastError()));
    AppendServiceReport(L"pipe=trusted-process-proof-complete");
    pipe_owner.CloseChecked("CloseHandle(named-pipe server)");
}
static void WritePipeClientCheckpoint(const std::wstring& path,const std::wstring& stage) {
    std::wofstream out(std::filesystem::path(path),std::ios::app);
    if(!out)throw std::runtime_error("cannot open pipe-client diagnostic file");
    out<<stage<<L"\n";out.flush();
    if(!out)throw std::runtime_error("cannot flush pipe-client diagnostic file");
}
static void GrantRestrictedLocalServiceProcessQueryAccess(HANDLE process,const std::wstring& service_sid);
static void LaunchSameLogonHostilePeer(const std::wstring& pipe_name,const std::wstring& expected_sid,
    const std::wstring& expected_logon_sid,const std::wstring& service_sid,const std::wstring& progress_path);
static int RunPipeClient(const std::wstring& name,const std::wstring& expected_sid,const std::wstring& progress_path,
    const std::wstring& service_sid=L"",const std::wstring& hostile_progress_path=L"") {
    WritePipeClientCheckpoint(progress_path,L"client-entry");
    WritePipeClientCheckpoint(progress_path,L"client-process-pid="+std::to_wstring(GetCurrentProcessId()));
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.value),"OpenProcessToken(pipe client)");
    const std::wstring actual=TokenUserSid(token.value);
    const std::wstring actual_logon_sid=ReadTokenLogonSid(token.value);
    token.CloseChecked("CloseHandle(pipe client token)");
    if(_wcsicmp(actual.c_str(),expected_sid.c_str())!=0)throw std::runtime_error("pipe client SID is not expected standard user");
    WritePipeClientCheckpoint(progress_path,L"client-token-verified");
    if(!WaitNamedPipeW(name.c_str(),10000))throw std::runtime_error("WaitNamedPipeW failed: "+std::to_string(GetLastError()));
    WritePipeClientCheckpoint(progress_path,L"client-pipe-available");
    ScopedPipeHandle pipe;
    pipe.value=CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(pipe.value==INVALID_HANDLE_VALUE)throw std::runtime_error("CreateFileW(pipe client) failed: "+std::to_string(GetLastError()));
    WritePipeClientCheckpoint(progress_path,L"client-pipe-opened");
    DWORD mode=PIPE_READMODE_MESSAGE;
    if(!SetNamedPipeHandleState(pipe.value,&mode,nullptr,nullptr)){const DWORD e=GetLastError();throw std::runtime_error("client pipe mode failed: "+std::to_string(e));}
    BYTE frame[36]{};frame[0]='M';frame[1]='S';frame[2]='R';frame[3]='B';frame[4]=1;frame[6]=1;frame[12]=1;frame[20]=42;frame[28]=77;
    DWORD written=0;
    if(!WriteFile(pipe.value,frame,sizeof(frame),&written,nullptr)||written!=sizeof(frame)){const DWORD e=GetLastError();throw std::runtime_error("pipe request write failed: "+std::to_string(e));}
    WritePipeClientCheckpoint(progress_path,L"client-request-sent");
    DWORD available=0;const ULONGLONG deadline=GetTickCount64()+5000;
    while(GetTickCount64()<deadline){
        if(!PeekNamedPipe(pipe.value,nullptr,0,nullptr,&available,nullptr)){const DWORD e=GetLastError();throw std::runtime_error("PeekNamedPipe(response) failed: "+std::to_string(e));}
        if(available>=4)break;Sleep(25);
    }
    if(available<4)throw std::runtime_error("PONG response timed out");
    char response[8]{};DWORD received=0;const BOOL read_ok=ReadFile(pipe.value,response,sizeof(response),&received,nullptr);
    const DWORD read_error=GetLastError();
    pipe.CloseChecked("CloseHandle(pipe client)");
    if(!read_ok||received!=4||std::string(response,received)!="PONG")throw std::runtime_error("fixed PONG response invalid: "+std::to_string(read_error));
    WritePipeClientCheckpoint(progress_path,L"client-pong-verified");
    if (!service_sid.empty() || !hostile_progress_path.empty()) {
        if (service_sid.empty() || hostile_progress_path.empty())
            throw std::runtime_error("same-logon hostile proof arguments are incomplete");
        LaunchSameLogonHostilePeer(name, expected_sid, actual_logon_sid, service_sid, hostile_progress_path);
    }
    return 0;
}
static int RunSameLogonHostilePipeClient(const std::wstring& name,const std::wstring& expected_sid,
    const std::wstring& expected_logon_sid,const std::wstring& progress_path) {
    WritePipeClientCheckpoint(progress_path,L"separate-hostile-process-started");
    WritePipeClientCheckpoint(progress_path,L"hostile-process-pid="+std::to_wstring(GetCurrentProcessId()));
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.value),"OpenProcessToken(same-logon hostile client)");
    const std::wstring actual_sid=TokenUserSid(token.value);
    const std::wstring actual_logon_sid=ReadTokenLogonSid(token.value);
    token.CloseChecked("CloseHandle(same-logon hostile client token)");
    if(_wcsicmp(actual_sid.c_str(),expected_sid.c_str())!=0)
        throw std::runtime_error("hostile child user SID differs from trusted client");
    WritePipeClientCheckpoint(progress_path,L"hostile-user-sid-verified");
    if(_wcsicmp(actual_logon_sid.c_str(),expected_logon_sid.c_str())!=0)
        throw std::runtime_error("hostile child logon SID differs from trusted client");
    WritePipeClientCheckpoint(progress_path,L"hostile-logon-sid-verified");
    try {
        (void)RunPipeClient(name, expected_sid, progress_path);
    } catch (const std::exception&) {
        WritePipeClientCheckpoint(progress_path, L"hostile-process-rejected");
        return 0;
    }
    throw std::runtime_error("same-logon hostile process unexpectedly received PONG");
}
static std::string NarrowAsciiLabel(const wchar_t* label) {
    std::string result;
    for (const wchar_t* current = label; *current; ++current) {
        if (*current > 0x7F)
            throw std::runtime_error("pipe-client diagnostic label must be ASCII");
        result.push_back(static_cast<char>(*current));
    }
    return result;
}
static void OpenTestPipeClient(const std::wstring& name,const wchar_t* label,ScopedPipeHandle& pipe) {
    if(!WaitNamedPipeW(name.c_str(),10000))
        throw std::runtime_error(std::string("WaitNamedPipeW(")+NarrowAsciiLabel(label)+") failed: "+std::to_string(GetLastError()));
    pipe.value=CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(pipe.value==INVALID_HANDLE_VALUE)
        throw std::runtime_error(std::string("CreateFileW(")+NarrowAsciiLabel(label)+") failed: "+std::to_string(GetLastError()));
    DWORD mode=PIPE_READMODE_MESSAGE;
    if(!SetNamedPipeHandleState(pipe.value,&mode,nullptr,nullptr)){const DWORD error=GetLastError();throw std::runtime_error("SetNamedPipeHandleState(test client) failed: "+std::to_string(error));}
}
static int RunPipeDisconnectClient(const std::wstring& name,const std::wstring& progress_path) {
    WritePipeClientCheckpoint(progress_path,L"disconnect-client-entry");
    ScopedPipeHandle pipe;
    OpenTestPipeClient(name,L"disconnect client",pipe);
    BYTE partial[8]={'M','S','R','B',1,0,1,0};
    DWORD written=0;
    if(!WriteFile(pipe.value,partial,sizeof(partial),&written,nullptr)||written!=sizeof(partial)) {
        const DWORD error=GetLastError();pipe.CloseChecked("CloseHandle(partial-frame test pipe client)");
        throw std::runtime_error("partial-frame test write failed: "+std::to_string(error));
    }
    WritePipeClientCheckpoint(progress_path,L"partial-frame-sent");
    // A named-pipe client can close while a short message is still buffered.
    // FlushFileBuffers is the delivery barrier: it returns only after the
    // server has consumed the 8-byte message, so the server can reject its
    // short frame deterministically before this client disconnects.
    if(!FlushFileBuffers(pipe.value)) {
        const DWORD error=GetLastError();
        pipe.CloseChecked("CloseHandle(partial-frame test pipe client)");
        throw std::runtime_error("partial-frame delivery flush failed: "+std::to_string(error));
    }
    WritePipeClientCheckpoint(progress_path,L"partial-frame-consumed-by-server");
    pipe.CloseChecked("CloseHandle(disconnect test pipe client)");
    WritePipeClientCheckpoint(progress_path,L"client-disconnected-after-partial-frame");
    return 0;
}
static int RunPipeMalformedClient(const std::wstring& name,const std::wstring& progress_path) {
    WritePipeClientCheckpoint(progress_path,L"malformed-client-entry");
    ScopedPipeHandle pipe;
    OpenTestPipeClient(name,L"malformed client",pipe);
    BYTE frame[36]{};frame[0]='X';frame[1]='S';frame[2]='R';frame[3]='B';
    frame[4]=1;frame[6]=1;frame[12]=1;frame[20]=42;frame[28]=77;
    DWORD written=0;
    if(!WriteFile(pipe.value,frame,sizeof(frame),&written,nullptr)||written!=sizeof(frame)) {
        const DWORD error=GetLastError();pipe.CloseChecked("CloseHandle(malformed test pipe client)");
        throw std::runtime_error("malformed-frame test write failed: "+std::to_string(error));
    }
    WritePipeClientCheckpoint(progress_path,L"malformed-frame-sent");
    // Closing a named-pipe client can discard a message the server has not
    // consumed yet. Wait for the service to read this complete malformed
    // frame before disconnecting, just as the short-frame probe does.
    if(!FlushFileBuffers(pipe.value)) {
        const DWORD error=GetLastError();
        pipe.CloseChecked("CloseHandle(malformed test pipe client)");
        throw std::runtime_error("malformed-frame delivery flush failed: "+std::to_string(error));
    }
    WritePipeClientCheckpoint(progress_path,L"malformed-frame-consumed-by-server");
    pipe.CloseChecked("CloseHandle(malformed test pipe client)");
    return 0;
}
static int RunDeniedPipeClient(const std::wstring& name,const std::wstring& expected_sid,
    const std::wstring& progress_path) {
    WritePipeClientCheckpoint(progress_path,L"denied-client-entry");
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.value),"OpenProcessToken(unrelated pipe client)");
    const std::wstring actual=TokenUserSid(token.value);
    token.CloseChecked("CloseHandle(unrelated pipe client token)");
    if(_wcsicmp(actual.c_str(),expected_sid.c_str())!=0)
        throw std::runtime_error("unrelated pipe client SID does not match its disposable account");
    WritePipeClientCheckpoint(progress_path,L"denied-client-token-verified");
    if(!WaitNamedPipeW(name.c_str(),10000))
        throw std::runtime_error("WaitNamedPipeW(unrelated client) failed: "+std::to_string(GetLastError()));
    ScopedPipeHandle pipe;
    pipe.value=CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(pipe.value!=INVALID_HANDLE_VALUE) {
        pipe.CloseChecked("CloseHandle(unexpected unrelated pipe client)");
        throw std::runtime_error("unrelated local account unexpectedly opened the protected named pipe");
    }
    const DWORD error=GetLastError();
    if(error!=ERROR_ACCESS_DENIED)
        throw std::runtime_error("unrelated local account pipe open returned "+std::to_string(error)+" instead of ERROR_ACCESS_DENIED");
    WritePipeClientCheckpoint(progress_path,L"unrelated-account-access-denied");
    return 0;
}

static void WINAPI ServiceMain(DWORD, LPWSTR*) {
    g_status_handle = RegisterServiceCtrlHandlerExW(g_service_name.c_str(), ControlHandler, nullptr);
    if (!g_status_handle) return;
    ReportStatus(SERVICE_START_PENDING, NO_ERROR, 60000);
    if (g_token_matrix_mode != 0) {
        TokenMatrixServiceMain();
        return;
    }
    if (g_prepare_station_dacl_only) {
        try {
            // Prepare the station from its owning LocalService logon session.
            // The process-station handle is query-only, so reopen the same named
            // object with WRITE_DAC while LocalService is its owner.
            HWINSTA process_station = GetProcessWindowStation();
            Check(process_station != nullptr, "GetProcessWindowStation(LocalService DACL preparation)");
            const std::wstring station_name = UserObjectName(
                process_station, "GetUserObjectInformationW(LocalService station name)");
            ScopedWindowStationHandle station_handle;
            station_handle.value = OpenWindowStationW(
                station_name.c_str(), FALSE,
                READ_CONTROL | WRITE_DAC | WINSTA_READATTRIBUTES);
            Check(station_handle.value != nullptr,
                "OpenWindowStationW(owned LocalService station-DACL preparation)");
            HWINSTA station = station_handle.value;
            ScopedUserObjectDaclRestore original(station);
            const wchar_t profile_name[] = L"com.midsunday.restore.worker.probe.v1";
            PSID package_sid_raw = nullptr;
            const HRESULT sid_result =
                DeriveAppContainerSidFromAppContainerName(profile_name, &package_sid_raw);
            if (FAILED(sid_result))
                throw std::runtime_error("LocalService station-DACL preparation could not resolve the LocalService AppContainer SID; HRESULT " +
                    std::to_string(static_cast<unsigned long>(sid_result)));
            ScopedSidAllocation package_sid;
            package_sid.value = package_sid_raw;
            if (!package_sid.value || !IsValidSid(package_sid.value))
                throw std::runtime_error("LocalService station-DACL preparation received an invalid AppContainer SID");
            const std::wstring service_sid = LookupServiceSid(g_service_name);
            const std::wstring saved_descriptor = g_report_path + L".station-dacl.bin";
            original.PersistOriginalDescriptor(saved_descriptor);
            const std::wstring station_sddl =
                L"O:LSG:LSD:(A;;0xF037F;;;LS)(A;;0x20327;;;" + SidText(package_sid.value) +
                L")(A;;0x0006032F;;;" + service_sid + L")(A;;0xF037F;;;RC)(A;;CR;;;BA)(A;;0x00000023;;;SY)";
            ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
            Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
                station_sddl.c_str(), SDDL_REVISION_1, &descriptor.value, nullptr),
                "ConvertStringSecurityDescriptorToSecurityDescriptorW(LocalService prepared station DACL)");
            SECURITY_INFORMATION information = DACL_SECURITY_INFORMATION;
            Check(SetUserObjectSecurity(station, &information, descriptor.value),
                "SetUserObjectSecurity(LocalService prepare restricted service station DACL)");
            descriptor.CloseChecked("LocalFree(LocalService prepared station descriptor)");

            // Read the station DACL back immediately in the LocalService phase.
            // This distinguishes ACEs introduced by the API/object from changes
            // observed later by the LocalService process.
            SECURITY_INFORMATION readback_information = DACL_SECURITY_INFORMATION;
            DWORD readback_bytes = 0;
            SetLastError(ERROR_SUCCESS);
            const BOOL readback_sized = GetUserObjectSecurity(
                station, &readback_information, nullptr, 0, &readback_bytes);
            const DWORD readback_sizing_error = GetLastError();
            if (readback_sized || readback_sizing_error != ERROR_INSUFFICIENT_BUFFER ||
                readback_bytes == 0 || readback_bytes > 65536)
                throw std::runtime_error("GetUserObjectSecurity(LocalService station-DACL readback sizing) failed with Win32 error " +
                    std::to_string(readback_sizing_error));
            std::vector<BYTE> readback_storage(readback_bytes);
            Check(GetUserObjectSecurity(station, &readback_information,
                reinterpret_cast<PSECURITY_DESCRIPTOR>(readback_storage.data()),
                static_cast<DWORD>(readback_storage.size()), &readback_bytes),
                "GetUserObjectSecurity(LocalService station-DACL readback)");
            auto* readback_descriptor =
                reinterpret_cast<PSECURITY_DESCRIPTOR>(readback_storage.data());
            if (!IsValidSecurityDescriptor(readback_descriptor))
                throw std::runtime_error("LocalService station-DACL readback descriptor is invalid");
            BOOL readback_dacl_present = FALSE, readback_dacl_defaulted = FALSE;
            PACL readback_dacl = nullptr;
            Check(GetSecurityDescriptorDacl(readback_descriptor, &readback_dacl_present,
                &readback_dacl, &readback_dacl_defaulted),
                "GetSecurityDescriptorDacl(LocalService station-DACL readback)");
            if (!readback_dacl_present || !readback_dacl || !IsValidAcl(readback_dacl))
                throw std::runtime_error("LocalService station-DACL readback is absent or invalid");
            std::wofstream report(std::filesystem::path(g_report_path), std::ios::app);
            if (!report) throw std::runtime_error("cannot append LocalService station-DACL readback report");
            report << L"station-dacl-readback-count=" << readback_dacl->AceCount << L"\n";
            for (DWORD index = 0; index < readback_dacl->AceCount; ++index) {
                void* raw_ace = nullptr;
                Check(GetAce(readback_dacl, index, &raw_ace),
                    "GetAce(LocalService station-DACL readback)");
                auto* ace_header = static_cast<ACE_HEADER*>(raw_ace);
                report << L"station-dacl-readback-ace=" << index
                    << L",type=" << static_cast<unsigned>(ace_header->AceType)
                    << L",flags=" << static_cast<unsigned>(ace_header->AceFlags)
                    << L",size=" << ace_header->AceSize;
                if (ace_header->AceType == ACCESS_ALLOWED_ACE_TYPE &&
                    ace_header->AceSize >= offsetof(ACCESS_ALLOWED_ACE, SidStart) + 8) {
                    auto* allow = static_cast<ACCESS_ALLOWED_ACE*>(raw_ace);
                    PSID sid = &allow->SidStart;
                    report << L",mask=" << allow->Mask;
                    if (IsValidSid(sid) && ace_header->AceSize >=
                        offsetof(ACCESS_ALLOWED_ACE, SidStart) + GetLengthSid(sid))
                        report << L",sid=" << SidText(sid);
                }
                report << L"\n";
            }
            report << DescribeUserObjectSecurity(station, L"LocalService-bootstrap-window-station") << L"\n";
            report.flush();
            if (!report) throw std::runtime_error("cannot flush LocalService station-DACL readback report");

            if (!report) throw std::runtime_error("cannot append LocalService station-DACL preparation report");
            report << L"station-dacl=prepared-for-restricted-service\n";
            report.flush();
            if (!report) throw std::runtime_error("cannot flush LocalService station-DACL preparation report");
            if (!ReportStatus(SERVICE_STOPPED))
                throw std::runtime_error("SetServiceStatus(LocalService station-DACL preparation) failed with Win32 error " +
                    std::to_string(GetLastError()));
            original.DisarmAfterHandoff();
        } catch (const std::exception& error) {
            try {
                std::wofstream report(std::filesystem::path(g_report_path), std::ios::app);
                if (report) {
                    report << L"station-dacl-prepare-error=";
                    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(error.what()); *p; ++p)
                        report << static_cast<wchar_t>(*p);
                    report << L"\n";
                    report.flush();
                }
            } catch (...) {}
            ReportStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
        }
        return;
    }
    if (g_restore_station_dacl_only) {
        try {
            // Recovery runs as the LocalService station owner. Reopen its
            // current named station with WRITE_DAC before restoring the saved DACL.
            HWINSTA process_station = GetProcessWindowStation();
            Check(process_station != nullptr, "GetProcessWindowStation(LocalService station-DACL recovery)");
            const std::wstring station_name = UserObjectName(
                process_station, "GetUserObjectInformationW(LocalService recovery station name)");
            ScopedWindowStationHandle station_handle;
            station_handle.value = OpenWindowStationW(
                station_name.c_str(), FALSE,
                READ_CONTROL | WRITE_DAC | WINSTA_READATTRIBUTES);
            Check(station_handle.value != nullptr,
                "OpenWindowStationW(owned LocalService station-DACL recovery)");
            HWINSTA station = station_handle.value;
            ScopedUserObjectDaclRestore restore(station, g_report_path + L".station-dacl.bin");
            restore.RestoreChecked();
            std::wofstream report(std::filesystem::path(g_report_path), std::ios::app);
            if (!report) throw std::runtime_error("cannot append station-DACL recovery report");
            report << L"station-dacl=restored-by-cleanup\n";
            report.flush();
            if (!report) throw std::runtime_error("cannot flush station-DACL recovery report");
            if (!ReportStatus(SERVICE_STOPPED))
                throw std::runtime_error("SetServiceStatus(station-DACL recovery) failed with Win32 error " +
                    std::to_string(GetLastError()));
        } catch (const std::exception& error) {
            try {
                std::wofstream report(std::filesystem::path(g_report_path), std::ios::app);
                if (report) {
                    report << L"station-dacl-restore-error=";
                    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(error.what()); *p; ++p)
                        report << static_cast<wchar_t>(*p);
                    report << L"\n";
                    report.flush();
                }
            } catch (...) {}
            ReportStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
        }
        return;
    }
    if (g_provision_appcontainer_profile_only) {
        try {
            const wchar_t profile_name[] = L"com.midsunday.restore.worker.probe.v1";
            const wchar_t profile_display[] = L"midSunday Restore Worker Probe";
            const wchar_t profile_description[] = L"Disposable LocalService AppContainer provisioning probe";
            PSID package_sid_raw = nullptr;
            HRESULT result = CreateAppContainerProfile(profile_name, profile_display,
                profile_description, nullptr, 0, &package_sid_raw);
            if (result == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
                result = DeriveAppContainerSidFromAppContainerName(profile_name, &package_sid_raw);
            if (FAILED(result))
                throw std::runtime_error("LocalService AppContainer profile provisioning failed with HRESULT " +
                    std::to_string(static_cast<unsigned long>(result)));
            ScopedSidAllocation package_sid;
            package_sid.value = package_sid_raw;
            if (!package_sid.value || !IsValidSid(package_sid.value))
                throw std::runtime_error("LocalService AppContainer profile returned an invalid package SID");

            ScopedSidAllocation local_service_sid;
            Check(ConvertStringSidToSidW(L"S-1-5-19", &local_service_sid.value),
                "ConvertStringSidToSidW(LocalService account SID for profile enumeration)");

            // Cross-check the profile through Windows' documented AppContainer
            // enumeration API. A matching AppContainer SID AND LocalService user
            // SID is positive evidence that the profile is registered to this
            // account; absence is reported as inconclusive, not as proof of absence.
            std::wstring enumeration_report;
            HMODULE firewall_module = LoadLibraryW(L"FirewallAPI.dll");
            if (!firewall_module) {
                enumeration_report = L"appcontainer-enumeration=unavailable;load-win32=" +
                    std::to_wstring(GetLastError());
            } else {
                using EnumerateFn = DWORD (WINAPI *)(DWORD, DWORD*, PINET_FIREWALL_APP_CONTAINER*);
                using FreeFn = DWORD (WINAPI *)(PINET_FIREWALL_APP_CONTAINER);
                auto enumerate = reinterpret_cast<EnumerateFn>(
                    GetProcAddress(firewall_module, "NetworkIsolationEnumAppContainers"));
                auto release = reinterpret_cast<FreeFn>(
                    GetProcAddress(firewall_module, "NetworkIsolationFreeAppContainers"));
                if (!enumerate || !release) {
                    enumeration_report = L"appcontainer-enumeration=unavailable;exports-missing=1";
                } else {
                    DWORD count = 0;
                    PINET_FIREWALL_APP_CONTAINER containers = nullptr;
                    const DWORD status = enumerate(0, &count, &containers);
                    if (status != ERROR_SUCCESS) {
                        enumeration_report = L"appcontainer-enumeration=failed;win32=" +
                            std::to_wstring(status);
                    } else {
                        bool localservice_profile_match = false;
                        std::wstring matched_name;
                        for (DWORD i = 0; i < count; ++i) {
                            const auto& entry = containers[i];
                            if (entry.appContainerSid && entry.userSid &&
                                IsValidSid(entry.appContainerSid) && IsValidSid(entry.userSid) &&
                                EqualSid(entry.appContainerSid, package_sid.value) &&
                                EqualSid(entry.userSid, local_service_sid.value)) {
                                localservice_profile_match = true;
                                matched_name = entry.appContainerName ? entry.appContainerName : L"<unnamed>";
                                break;
                            }
                        }
                        enumeration_report = L"appcontainer-enumeration=success;count=" +
                            std::to_wstring(count) + L";localservice-profile-match=" +
                            (localservice_profile_match ? L"1" : L"0") +
                            (localservice_profile_match ? L";name=" + matched_name : L"");
                    }
                    if (containers) {
                        const DWORD free_status = release(containers);
                        if (free_status != ERROR_SUCCESS)
                            enumeration_report += L";free-win32=" + std::to_wstring(free_status);
                    }
                }
                FreeLibrary(firewall_module);
            }

            // Diagnostic-only comparison: the profile bootstrap service is
            // LocalService with SERVICE_SID_TYPE_NONE. Compare the helper API
            // here against the later SERVICE_SID_TYPE_RESTRICTED phase. This
            // isolates whether the additional service restricting SID is the
            // caller-context boundary; it does not alter either service token.
            std::wstring bootstrap_api_report = L"bootstrap-create-appcontainer-token=not-run";
            std::wstring bootstrap_token_comparison = L"token-comparison-bootstrap-source=not-run";
            // Keep the report alive until the parent service harness can persist it.
            std::wstring bootstrap_matrix_report;
            SECURITY_CAPABILITIES bootstrap_security{};
            bootstrap_security.AppContainerSid = package_sid.value;
            HMODULE bootstrap_kernelbase = GetModuleHandleW(L"kernelbase.dll");
            using BootstrapCreateAppContainerTokenFn =
                BOOL (WINAPI *)(HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
            auto bootstrap_create_appcontainer_token = bootstrap_kernelbase
                ? reinterpret_cast<BootstrapCreateAppContainerTokenFn>(
                    GetProcAddress(bootstrap_kernelbase, "CreateAppContainerToken"))
                : nullptr;
            if (!bootstrap_create_appcontainer_token) {
                bootstrap_api_report = L"bootstrap-create-appcontainer-token=export-missing;win32=" +
                    std::to_wstring(GetLastError());
            } else {
                ScopedTokenHandle bootstrap_source_token;
                if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_QUERY_SOURCE | TOKEN_DUPLICATE,
                        &bootstrap_source_token.value)) {
                    bootstrap_api_report = L"bootstrap-create-appcontainer-token=source-open-failed;win32=" +
                        std::to_wstring(GetLastError());
                } else {
                    const auto bootstrap_restricted_sids =
                        TokenSidList(bootstrap_source_token.value, TokenRestrictedSids);
                    const auto bootstrap_groups =
                        TokenSidList(bootstrap_source_token.value, TokenGroups);
                    bootstrap_token_comparison =
                        FormatTokenComparison(bootstrap_source_token.value, L"bootstrap-source");
                    const auto format_sid_list = [](const std::vector<std::wstring>& sids) {
                        std::wstring value;
                        for (const auto& sid : sids) {
                            if (!value.empty()) value += L",";
                            value += sid;
                        }
                        return value;
                    };
                    HANDLE bootstrap_appcontainer_raw = nullptr;
                    SetLastError(ERROR_SUCCESS);
                    const BOOL bootstrap_created = bootstrap_create_appcontainer_token(
                        bootstrap_source_token.value, &bootstrap_security,
                        &bootstrap_appcontainer_raw);
                    const DWORD bootstrap_create_error =
                        bootstrap_created ? ERROR_SUCCESS : GetLastError();
                    ScopedTokenHandle bootstrap_appcontainer_token;
                    bootstrap_appcontainer_token.value = bootstrap_appcontainer_raw;
                    DWORD bootstrap_is_appcontainer = 0;
                    DWORD bootstrap_returned = 0;
                    const BOOL bootstrap_query_ok = bootstrap_created &&
                        bootstrap_appcontainer_token.value &&
                        GetTokenInformation(bootstrap_appcontainer_token.value,
                            TokenIsAppContainer, &bootstrap_is_appcontainer,
                            sizeof(bootstrap_is_appcontainer), &bootstrap_returned);
                    bootstrap_api_report =
                        L"bootstrap-create-appcontainer-token=" +
                        std::wstring(bootstrap_created ? L"success" : L"failed") +
                        L";win32=" + std::to_wstring(bootstrap_create_error) +
                        L";is-appcontainer=" +
                        std::to_wstring(bootstrap_query_ok && bootstrap_is_appcontainer ? 1 : 0) +
                        L";source-restricting-sid-count=" +
                        std::to_wstring(bootstrap_restricted_sids.size()) +
                        L";source-restricting-sids=[" + format_sid_list(bootstrap_restricted_sids) + L"]" +
                        L";source-groups=[" + format_sid_list(bootstrap_groups) + L"]" +
                        L";source-user=" +
                        (TokenUserSid(bootstrap_source_token.value) == L"S-1-5-19"
                            ? L"LocalService" : TokenUserSid(bootstrap_source_token.value));

                    // Diagnostic-only reconstruction: start from the successful
                    // ordinary LocalService bootstrap token and create disposable
                    // restricted-token copies carrying the same four restricting
                    // SID classes observed on the real Restore service token.
                    // The real SCM service token is never modified or replaced.
                    ScopedLocalAllocation<PSID> matrix_service_sid;
                    ScopedLocalAllocation<PSID> matrix_world_sid;
                    ScopedLocalAllocation<PSID> matrix_logon_sid;
                    ScopedLocalAllocation<PSID> matrix_write_restricted_sid;
                    const std::wstring matrix_service_sid_text = LookupServiceSid(g_service_name);
                    if (matrix_service_sid_text.empty())
                        throw std::runtime_error("LookupServiceSid returned an empty Restore service SID for the bootstrap matrix");
                    // SERVICE_SID_TYPE_NONE intentionally means this bootstrap token
                    // need not carry the Restore service SID as an ordinary group.
                    // CreateRestrictedToken accepts a separately supplied restricting
                    // SID, so group membership here is diagnostic context, not a
                    // prerequisite for reconstructing the SCM restricting-SID list.
                    const bool matrix_service_sid_in_bootstrap_groups =
                        Contains(bootstrap_groups, matrix_service_sid_text);
                    bootstrap_matrix_report =
                        L"bootstrap-restricted-matrix-source=LocalService;restore-service-sid=" +
                        matrix_service_sid_text + L";service-sid-in-bootstrap-groups=" +
                        (matrix_service_sid_in_bootstrap_groups ? L"1" : L"0") + L"\n";
                    Check(ConvertStringSidToSidW(matrix_service_sid_text.c_str(), &matrix_service_sid.value),
                        "ConvertStringSidToSidW(bootstrap matrix Restore service SID)");
                    Check(ConvertStringSidToSidW(L"S-1-1-0", &matrix_world_sid.value),
                        "ConvertStringSidToSidW(bootstrap matrix Everyone SID)");
                    const std::wstring matrix_logon_sid_text = ReadTokenLogonSid(bootstrap_source_token.value);
                    Check(ConvertStringSidToSidW(matrix_logon_sid_text.c_str(), &matrix_logon_sid.value),
                        "ConvertStringSidToSidW(bootstrap matrix logon SID)");
                    Check(ConvertStringSidToSidW(L"S-1-5-33", &matrix_write_restricted_sid.value),
                        "ConvertStringSidToSidW(bootstrap matrix Write Restricted SID)");

                    const std::vector<PSID> matrix_sid_values = {
                        matrix_service_sid.value, matrix_world_sid.value,
                        matrix_logon_sid.value, matrix_write_restricted_sid.value
                    };
                    const std::vector<std::wstring> matrix_sid_names = {
                        L"restore-service", L"everyone", L"logon", L"write-restricted"
                    };
                    auto run_bootstrap_restricted_case = [&](const std::wstring& label,
                        const std::vector<size_t>& selected_indices) {
                        std::vector<SID_AND_ATTRIBUTES> restricting_entries;
                        restricting_entries.reserve(selected_indices.size());
                        for (const size_t index : selected_indices) {
                            if (index >= matrix_sid_values.size())
                                throw std::runtime_error("bootstrap restricted-token matrix SID index is invalid");
                            SID_AND_ATTRIBUTES entry{};
                            entry.Sid = matrix_sid_values[index];
                            entry.Attributes = 0;
                            restricting_entries.push_back(entry);
                        }

                        ScopedTokenHandle diagnostic_restricted_source;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL restricted_created = CreateRestrictedToken(
                            bootstrap_source_token.value, 0, 0, nullptr, 0, nullptr,
                            static_cast<DWORD>(restricting_entries.size()),
                            restricting_entries.empty() ? nullptr : restricting_entries.data(),
                            &diagnostic_restricted_source.value);
                        const DWORD restricted_create_error =
                            restricted_created ? ERROR_SUCCESS : GetLastError();
                        if (!restricted_created) {
                            bootstrap_matrix_report += L"bootstrap-restricted-matrix=" +
                                label + L";create-restricted-token=failed;win32=" +
                                std::to_wstring(restricted_create_error) + L"\n";
                            return;
                        }

                        const auto observed_restricting_sids =
                            TokenSidList(diagnostic_restricted_source.value, TokenRestrictedSids);
                        if (observed_restricting_sids.size() != selected_indices.size())
                            throw std::runtime_error("bootstrap restricted-token matrix returned an unexpected restricting-SID count");
                        for (size_t i = 0; i < selected_indices.size(); ++i) {
                            const std::wstring expected_sid = SidText(matrix_sid_values[selected_indices[i]]);
                            if (_wcsicmp(observed_restricting_sids[i].c_str(), expected_sid.c_str()) != 0)
                                throw std::runtime_error("bootstrap restricted-token matrix returned an unexpected restricting SID");
                        }

                        HANDLE diagnostic_appcontainer_raw = nullptr;
                        SetLastError(ERROR_SUCCESS);
                        const BOOL diagnostic_created = bootstrap_create_appcontainer_token(
                            diagnostic_restricted_source.value, &bootstrap_security,
                            &diagnostic_appcontainer_raw);
                        const DWORD diagnostic_error =
                            diagnostic_created ? ERROR_SUCCESS : GetLastError();
                        ScopedTokenHandle diagnostic_appcontainer;
                        diagnostic_appcontainer.value = diagnostic_appcontainer_raw;
                        DWORD diagnostic_is_appcontainer = 0;
                        DWORD diagnostic_returned = 0;
                        const BOOL diagnostic_query_ok = diagnostic_created &&
                            diagnostic_appcontainer.value &&
                            GetTokenInformation(diagnostic_appcontainer.value,
                                TokenIsAppContainer, &diagnostic_is_appcontainer,
                                sizeof(diagnostic_is_appcontainer), &diagnostic_returned);
                        bootstrap_matrix_report += L"bootstrap-restricted-matrix=" +
                            label + L";restricting-sid-count=" +
                            std::to_wstring(observed_restricting_sids.size()) +
                            L";create-appcontainer-token=" +
                            (diagnostic_created ? L"success" : L"failed") +
                            L";win32=" + std::to_wstring(diagnostic_error) +
                            L";is-appcontainer=" +
                            std::to_wstring(diagnostic_query_ok && diagnostic_is_appcontainer ? 1 : 0) +
                            L"\n";
                    };

                    run_bootstrap_restricted_case(L"all-four",
                        {0, 1, 2, 3});
                    run_bootstrap_restricted_case(L"restore-service-only", {0});
                    run_bootstrap_restricted_case(L"everyone-only", {1});
                    run_bootstrap_restricted_case(L"logon-only", {2});
                    run_bootstrap_restricted_case(L"write-restricted-only", {3});
                    run_bootstrap_restricted_case(L"all-except-restore-service", {1, 2, 3});
                    run_bootstrap_restricted_case(L"all-except-everyone", {0, 2, 3});
                    run_bootstrap_restricted_case(L"all-except-logon", {0, 1, 3});
                    run_bootstrap_restricted_case(L"all-except-write-restricted", {0, 1, 2});
                    if (std::count(bootstrap_matrix_report.begin(), bootstrap_matrix_report.end(), L'\n') != 10)
                        throw std::runtime_error("bootstrap restricted-token matrix did not produce its source record and all nine case records");
                }
            }

            // Resolve the profile folder while running as the same LocalService
            // account that created the AppContainer profile. The SYSTEM harness
            // must not resolve this account-scoped path from its own profile.
            PWSTR profile_folder_raw = nullptr;
            const std::wstring package_sid_text = SidText(package_sid.value);
            const HRESULT profile_folder_result =
                GetAppContainerFolderPath(package_sid_text.c_str(), &profile_folder_raw);
            if (FAILED(profile_folder_result) || !profile_folder_raw)
                throw std::runtime_error("GetAppContainerFolderPath(LocalService profile bootstrap) failed;hr=" +
                    std::to_string(static_cast<unsigned long>(profile_folder_result)));
            const std::wstring profile_folder_path(profile_folder_raw);
            CoTaskMemFree(profile_folder_raw);

            std::wofstream report(std::filesystem::path(g_report_path), std::ios::trunc);
            if (!report) throw std::runtime_error("cannot create LocalService AppContainer profile report");
            report << L"appcontainer-profile=ready\n"
                   << L"appcontainer-profile-sid=" << package_sid_text << L"\n"
                   << L"appcontainer-profile-folder=" << profile_folder_path << L"\n"
                   << enumeration_report << L"\n"
                   << bootstrap_api_report << L"\n"
                   << bootstrap_token_comparison << L"\n"
                   << bootstrap_matrix_report;
            report.flush();
            if (!report) throw std::runtime_error("cannot flush LocalService AppContainer profile report");
            if (!ReportStatus(SERVICE_STOPPED))
                throw std::runtime_error("SetServiceStatus(LocalService profile bootstrap) failed with Win32 error " +
                    std::to_string(GetLastError()));
        } catch (const std::exception& error) {
            try {
                std::wofstream report(std::filesystem::path(g_report_path), std::ios::app);
                if (report) {
                    report << L"appcontainer-profile-error=";
                    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(error.what()); *p; ++p)
                        report << static_cast<wchar_t>(*p);
                    report << L"\n";
                    report.flush();
                }
            } catch (...) {}
            ReportStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
        }
        return;
    }
    if (!g_stop_event.Create()) {
        const DWORD error = GetLastError();
        ReportStatus(SERVICE_STOPPED, error);
        try { g_stop_event.CloseChecked("CloseHandle(service stop event after initialization failure)"); }
        catch (...) {}
        return;
    }
    try {
        if (g_hold_localservice_bootstrap_token) {
            AppendServiceReport(L"bootstrap-token-keeper=ready;user=S-1-5-19;service-sid-type=unrestricted;process-token=real-scm-primary");
            if (!ReportStatus(SERVICE_RUNNING))
                throw std::runtime_error("SetServiceStatus(bootstrap token keeper running) failed;win32=" + std::to_string(GetLastError()));
            const DWORD keeper_wait = g_stop_event.Wait(120000);
            AppendServiceReport(keeper_wait == WAIT_OBJECT_0
                ? L"bootstrap-token-keeper=stopped-by-controller"
                : L"bootstrap-token-keeper=bounded-timeout");
            if (!ReportStatus(SERVICE_STOPPED))
                throw std::runtime_error("SetServiceStatus(bootstrap token keeper stopped) failed;win32=" + std::to_string(GetLastError()));
        } else {
        WriteIdentityReport();
        // This proof includes a separate SYSTEM broker launch and can take longer
        // than the SCM's short default startup window. Refresh the bounded hint
        // before entering the expensive security setup; readiness is still not
        // published until RunPipeServer has created and verified its pipe.
        if (!ReportStatus(SERVICE_START_PENDING, NO_ERROR, 60000))
            throw std::runtime_error("SetServiceStatus(extended AppContainer startup) failed with Win32 error " + std::to_string(GetLastError()));
        RunLocalServiceAppContainerStagingProbe();
        RunPipeServer();
        g_stop_event.Wait(60000);
        if (!g_appcontainer_lowbox_marker.empty() &&
            !DeleteFileW(g_appcontainer_lowbox_marker.c_str()) &&
            GetLastError() != ERROR_FILE_NOT_FOUND)
            throw std::runtime_error("service could not delete LocalService LowBox diagnostic marker");
        if (!g_appcontainer_private_marker.empty() && !DeleteFileW(g_appcontainer_private_marker.c_str()))
            throw std::runtime_error("service could not delete AppContainer worker marker");
        if (!g_appcontainer_private_root.empty() && !RemoveDirectoryW(g_appcontainer_private_root.c_str()))
            throw std::runtime_error("service could not remove AppContainer private staging directory");
        const std::wstring marker = g_staging_path + L"\\service-marker.txt";
        if (!DeleteFileW(marker.c_str())) throw std::runtime_error("service could not delete its staging marker");
        std::wofstream out(std::filesystem::path(g_report_path), std::ios::app);
        out << L"staging=deleted\n";
        out.flush();
        if (!out) throw std::runtime_error("service could not record staging marker cleanup");
        ReportStatus(SERVICE_STOPPED);
        }
    } catch (const std::exception& error) {
        // A failed launch must not strand a protected directory that only the
        // LocalService owner can remove. Clean it here before reporting failure.
        if (!g_appcontainer_lowbox_marker.empty()) {
            SetLastError(ERROR_SUCCESS);
            if (!DeleteFileW(g_appcontainer_lowbox_marker.c_str()) &&
                GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) {}
        }
        if (!g_appcontainer_private_marker.empty()) {
            SetLastError(ERROR_SUCCESS);
            if (!DeleteFileW(g_appcontainer_private_marker.c_str()) &&
                GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) {}
        }
        if (!g_appcontainer_private_root.empty()) {
            SetLastError(ERROR_SUCCESS);
            if (!RemoveDirectoryW(g_appcontainer_private_root.c_str()) &&
                GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) {}
        }
        // Preserve the service-side failure reason for the disposable harness.
        // The SCM status alone only reports ERROR_SERVICE_SPECIFIC_ERROR.
        try {
            std::wofstream diagnostic(std::filesystem::path(g_report_path), std::ios::app);
            if (diagnostic) {
                diagnostic << L"service-error=";
                for (const unsigned char* p = reinterpret_cast<const unsigned char*>(error.what()); *p; ++p)
                    diagnostic << static_cast<wchar_t>(*p);
                diagnostic << L"\n";
                diagnostic.flush();
            }
        } catch (...) {}
        // Publish a nonzero service-specific code as well as the flushed
        // textual exception. SCM otherwise reports only the generic 1066.
        ReportStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR, 0, 1);
    } catch (...) {
        try {
            std::wofstream diagnostic(std::filesystem::path(g_report_path), std::ios::app);
            if (diagnostic) {
                diagnostic << L"service-error=unknown non-standard exception\n";
                diagnostic.flush();
            }
        } catch (...) {}
        ReportStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR, 0, 2);
    }
    try {
        // Exclusive close waits for any control callback or stop-event wait to
        // finish, then prevents later callbacks from touching a closed HANDLE.
        g_stop_event.CloseChecked("CloseHandle(service stop event)");
    } catch (const std::exception& error) {
        try {
            const std::string message = error.what();
            AppendServiceReport(L"stop-event-close-error=" +
                std::wstring(message.begin(), message.end()));
        } catch (...) {}
        ReportStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
    }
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
    ServiceCleanup() = default;
    ServiceCleanup(const ServiceCleanup&) = delete;
    ServiceCleanup& operator=(const ServiceCleanup&) = delete;

    SC_HANDLE manager = nullptr;
    HANDLE crash_process = nullptr;
    std::wstring service_name;
    SC_HANDLE service = nullptr;
    SC_HANDLE system_broker_service = nullptr;
    std::wstring system_broker_service_name;
    SC_HANDLE bootstrap_token_keeper_service = nullptr;
    std::wstring bootstrap_token_keeper_service_name;
    std::wstring system_broker_executable;
    std::wstring executable;
    std::wstring report;
    std::wstring report_directory;
    std::wstring staging_parent;
    std::wstring staging_root;
    std::wstring peer_fixture;
    std::wstring peer_progress;
    std::wstring pipe_progress;
    std::wstring peer_username;
    std::wstring peer_password;
    bool peer_account_created = false;
    std::wstring peer_user_sid;
    std::wstring unrelated_progress;
    std::wstring unrelated_username;
    std::wstring unrelated_password;
    bool unrelated_account_created = false;
    std::wstring unrelated_user_sid;
    std::wstring disconnect_progress;
    std::wstring malformed_progress;
    std::wstring same_sid_progress;
    ~ServiceCleanup() {
        if (bootstrap_token_keeper_service) {
            SERVICE_STATUS keeper_status{};
            if (ControlService(bootstrap_token_keeper_service, SERVICE_CONTROL_STOP, &keeper_status)) {
                for (int i = 0; i < 100; ++i) {
                    if (!QueryServiceStatus(bootstrap_token_keeper_service, &keeper_status) ||
                        keeper_status.dwCurrentState == SERVICE_STOPPED) break;
                    Sleep(100);
                }
            }
            DeleteService(bootstrap_token_keeper_service);
            CloseServiceHandle(bootstrap_token_keeper_service);
        }
        if (system_broker_service) {
            SERVICE_STATUS broker_status{};
            if (ControlService(system_broker_service, SERVICE_CONTROL_STOP, &broker_status)) {
                for (int i = 0; i < 100; ++i) {
                    if (!QueryServiceStatus(system_broker_service, &broker_status) ||
                        broker_status.dwCurrentState == SERVICE_STOPPED) break;
                    Sleep(100);
                }
            }
            DeleteService(system_broker_service);
            CloseServiceHandle(system_broker_service);
        }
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
        if (crash_process) CloseHandle(crash_process);
        if (peer_account_created && !peer_username.empty()) NetUserDel(nullptr, peer_username.c_str());
        if (unrelated_account_created && !unrelated_username.empty()) NetUserDel(nullptr, unrelated_username.c_str());
        if (!report.empty()) { std::error_code ec; std::filesystem::remove(report, ec); }
        if (!report_directory.empty()) { std::error_code ec; std::filesystem::remove(report_directory, ec); }
        if (!staging_root.empty()) { std::error_code ec; std::filesystem::remove_all(staging_root, ec); }
        if (!staging_parent.empty()) { std::error_code ec; std::filesystem::remove_all(staging_parent, ec); }
        if (!peer_fixture.empty()) { std::error_code ec; std::filesystem::remove(peer_fixture, ec); }
        if (!peer_progress.empty()) { std::error_code ec; std::filesystem::remove(peer_progress, ec); }
        if (!pipe_progress.empty()) { std::error_code ec; std::filesystem::remove(pipe_progress, ec); }
        if (!unrelated_progress.empty()) { std::error_code ec; std::filesystem::remove(unrelated_progress, ec); }
        if (!disconnect_progress.empty()) { std::error_code ec; std::filesystem::remove(disconnect_progress, ec); }
        if (!malformed_progress.empty()) { std::error_code ec; std::filesystem::remove(malformed_progress, ec); }
        if (!same_sid_progress.empty()) { std::error_code ec; std::filesystem::remove(same_sid_progress, ec); }
        SecureClear(peer_password);
        SecureClear(unrelated_password);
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
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    const DWORD result = GetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &dacl, nullptr, &descriptor.value);
    if (result != ERROR_SUCCESS)
        return "GetNamedSecurityInfoW error=" + std::to_string(result);
    std::ostringstream out;
    if (owner) {
        if (IsValidSid(owner)) {
            const auto owner_sid = SidText(owner);
            std::string owner_sid_ascii;
            owner_sid_ascii.reserve(owner_sid.size());
            for (wchar_t character : owner_sid) {
                if (character > 0x7F)
                    throw std::runtime_error("SID text unexpectedly contains non-ASCII characters");
                owner_sid_ascii.push_back(static_cast<char>(character));
            }
            out << "owner=" << owner_sid_ascii;
        } else out << "owner=<invalid-sid>";
    } else out << "owner=<null>";
    if (!dacl) out << " dacl=<null>";
    else {
        try {
            // Validate the entire ACE sequence once before diagnostic reads.
            // A malformed ACL must not make error reporting dereference a
            // truncated ACE header or spend quadratic time re-walking it.
            const auto entries = ValidateAclAceSequence(dacl, "directory diagnostic DACL");
            for (size_t i = 0; i < entries.size(); ++i) {
                const auto* header = entries[i];
                out << " ace[" << i << "](type=" << static_cast<unsigned>(header->AceType)
                    << ",flags=0x" << std::hex << static_cast<unsigned>(header->AceFlags)
                    << ",size=" << std::dec << header->AceSize;
                // This routine is diagnostic only. Never dereference an ACE SID:
                // malformed ACE payloads must not turn an error report into a
                // second unsafe SID parse.
                if ((header->AceType == ACCESS_ALLOWED_ACE_TYPE ||
                     header->AceType == ACCESS_DENIED_ACE_TYPE) &&
                    header->AceSize >= offsetof(ACCESS_ALLOWED_ACE, SidStart)) {
                    const auto* ace = reinterpret_cast<const ACCESS_ALLOWED_ACE*>(header);
                    out << ",mask=0x" << std::hex << ace->Mask << std::dec;
                }
                out << ")";
            }
        } catch (const std::exception&) {
            out << " dacl=<malformed>";
        }
    }
    descriptor.CloseChecked("LocalFree(directory ACL descriptor)");
    return out.str();
}
static void CreateProtectedDirectory(const std::wstring& path, const std::wstring& service_sid,
    const std::wstring& harness_sid, bool allow_peer_traverse,
    const std::wstring& appcontainer_sid = L"", bool deny_harness_delete_child = false) {
    // The harness identity is trusted for fixture inspection and cleanup.
    // On the service staging root, omit FILE_DELETE_CHILD while retaining
    // DELETE on individual inherited children. This prevents the harness from
    // deleting a protected child directory through its parent DACL.
    const std::wstring harness_rights = deny_harness_delete_child
        ? L"0x001F01BF" : L"FA";
    std::wstring sddl = L"O:LSD:P(A;OICI;FA;;;LS)(A;OICI;FA;;;" + service_sid +
        L")(A;OICI;FA;;;SY)(A;OICI;" + harness_rights + L";;;" + harness_sid + L")";
    if (allow_peer_traverse) sddl += L"(A;OICI;0x001200A9;;;AU)";
    // The exact AppContainer SID can traverse this root to reach its executable,
    // but cannot enumerate it or inherit access to unrelated staged files.
    if (!appcontainer_sid.empty()) sddl += L"(A;;0x001200A0;;;" + appcontainer_sid + L")";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(staging ACL)");
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor.value;
    attributes.bInheritHandle = FALSE;
    const BOOL created = CreateDirectoryW(path.c_str(), &attributes);
    const DWORD error = GetLastError();
    if (!created) throw std::runtime_error("CreateDirectoryW(protected staging directory) failed with Win32 error " + std::to_string(error));
    descriptor.CloseChecked("LocalFree(staging directory descriptor)");
}
static void VerifyProtectedDirectory(const std::wstring& path, const std::wstring& service_sid,
    const std::wstring& harness_sid, bool allow_peer_traverse,
    const std::wstring& appcontainer_sid = L"", bool deny_harness_delete_child = false) {
    PSID owner = nullptr;
    PACL dacl = nullptr;
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    const DWORD result = GetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &dacl, nullptr, &descriptor.value);
    if (result != ERROR_SUCCESS) throw std::runtime_error("GetNamedSecurityInfoW(staging directory) failed with Win32 error " + std::to_string(result));
    const bool protected_dacl = HasProtectedPresentDacl(descriptor.value);
    ScopedLocalAllocation<PSID> expected_owner, expected_local_service, expected_service,
        expected_harness, expected_system, expected_authenticated, expected_appcontainer;
    const BOOL owner_sid_ok = ConvertStringSidToSidW(L"S-1-5-19", &expected_owner.value);
    const BOOL local_service_sid_ok = ConvertStringSidToSidW(L"S-1-5-19", &expected_local_service.value);
    const BOOL service_sid_ok = ConvertStringSidToSidW(service_sid.c_str(), &expected_service.value);
    const BOOL harness_sid_ok = ConvertStringSidToSidW(harness_sid.c_str(), &expected_harness.value);
    const BOOL system_sid_ok = ConvertStringSidToSidW(L"S-1-5-18", &expected_system.value);
    const BOOL authenticated_sid_ok = ConvertStringSidToSidW(L"S-1-5-11", &expected_authenticated.value);
    const BOOL appcontainer_sid_ok = appcontainer_sid.empty() ||
        ConvertStringSidToSidW(appcontainer_sid.c_str(), &expected_appcontainer.value);
    const bool valid_owner = protected_dacl && owner_sid_ok && owner && EqualSid(owner, expected_owner.value);
    bool service_ace=false, harness_ace=false, system_ace=false, authenticated_ace=false,
        local_service_ace=false, appcontainer_ace=false;
    bool unexpected=!dacl || !service_sid_ok || !harness_sid_ok || !system_sid_ok ||
        !local_service_sid_ok || !appcontainer_sid_ok || (allow_peer_traverse && !authenticated_sid_ok);
    const DWORD expected_count = (allow_peer_traverse ? 5 : 4) + (appcontainer_sid.empty() ? 0 : 1);
    if(dacl) {
        const auto entries = ValidateAclAceSequence(dacl, "staging-directory DACL");
        if(entries.size()!=expected_count) unexpected=true;
        const uintptr_t acl_end = reinterpret_cast<uintptr_t>(dacl) + dacl->AclSize;
        for(size_t i=0;i<entries.size();++i) {
            auto* header=entries[i];
            const size_t available = static_cast<size_t>(acl_end - reinterpret_cast<uintptr_t>(header));
            PSID sid=nullptr;
            try { sid=ValidateAllowedAceSid(header, available,"staging-directory DACL ACE"); }
            catch(const std::exception&) { unexpected=true;continue; }
            auto* ace=reinterpret_cast<ACCESS_ALLOWED_ACE*>(header);
            if(!appcontainer_sid.empty() && EqualSid(sid,expected_appcontainer.value)) {
                if(!HasExactAceFlags(header, 0) || ace->Mask!=0x001200A0 || appcontainer_ace) unexpected=true;
                appcontainer_ace=true;
                continue;
            }
            if(!HasExactAceFlags(header, OBJECT_INHERIT_ACE|CONTAINER_INHERIT_ACE)) {
                unexpected=true;continue;
            }
            if(EqualSid(sid,expected_local_service.value)) {
                if(ace->Mask!=FILE_ALL_ACCESS || local_service_ace) unexpected=true;
                local_service_ace=true;
            } else if(EqualSid(sid,expected_service.value)) {
                if(ace->Mask!=FILE_ALL_ACCESS || service_ace) unexpected=true;
                service_ace=true;
            } else if(EqualSid(sid,expected_harness.value)) {
                const DWORD expected_harness_mask = deny_harness_delete_child
                    ? (FILE_ALL_ACCESS & ~FILE_DELETE_CHILD) : FILE_ALL_ACCESS;
                if(ace->Mask!=expected_harness_mask || harness_ace) unexpected=true;
                harness_ace=true;
            } else if(EqualSid(sid,expected_system.value)) {
                if(ace->Mask!=FILE_ALL_ACCESS || system_ace) unexpected=true;
                system_ace=true;
            } else if(allow_peer_traverse && EqualSid(sid,expected_authenticated.value)) {
                if(ace->Mask!=0x001200A9 || authenticated_ace) unexpected=true;
                authenticated_ace=true;
            } else unexpected=true;
        }
    }
    expected_owner.CloseChecked("LocalFree(expected owner SID)");
    expected_local_service.CloseChecked("LocalFree(expected LocalService SID)");
    expected_service.CloseChecked("LocalFree(expected service SID)");
    expected_harness.CloseChecked("LocalFree(expected harness SID)");
    expected_system.CloseChecked("LocalFree(expected SYSTEM SID)");
    expected_authenticated.CloseChecked("LocalFree(expected authenticated-users SID)");
    if (expected_appcontainer.value)
        expected_appcontainer.CloseChecked("LocalFree(expected AppContainer SID)");
    descriptor.CloseChecked("LocalFree(staging directory descriptor)");
    if (!valid_owner || !local_service_ace || !service_ace || !harness_ace || !system_ace ||
        (allow_peer_traverse && !authenticated_ace) || (!appcontainer_sid.empty() && !appcontainer_ace) ||
        !protected_dacl || !dacl || unexpected)
        throw std::runtime_error("staging directory DACL is not the exact protected service/harness/SYSTEM allow-list with only the optional peer/AppContainer traversal ACEs and configured harness delete-child policy");
}
static void SetAndVerifyAppContainerExecutableFileSecurity(const std::wstring& path,
    const std::wstring& service_sid, const std::wstring& harness_sid, const std::wstring& appcontainer_sid) {
    const std::wstring sddl = L"O:LSD:P(A;;FA;;;LS)(A;;FA;;;" + service_sid +
        L")(A;;FA;;;SY)(A;;FA;;;" + harness_sid + L")(A;;0x001200A9;;;" + appcontainer_sid + L")";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> desired;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1,
        &desired.value, nullptr), "ConvertStringSecurityDescriptorToSecurityDescriptorW(AppContainer executable ACL)");
    Check(SetFileSecurityW(path.c_str(), OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION |
        PROTECTED_DACL_SECURITY_INFORMATION, desired.value),
        "SetFileSecurityW(AppContainer executable ACL)");
    desired.CloseChecked("LocalFree(AppContainer executable descriptor)");

    PSID owner = nullptr;
    PACL dacl = nullptr;
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> actual;
    const DWORD query = GetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &dacl, nullptr, &actual.value);
    if (query != ERROR_SUCCESS)
        throw std::runtime_error("GetNamedSecurityInfoW(AppContainer executable) failed with Win32 error " + std::to_string(query));
    ScopedLocalAllocation<PSID> expected_owner, expected_local_service, expected_service,
        expected_harness, expected_system, expected_appcontainer;
    Check(ConvertStringSidToSidW(L"S-1-5-19", &expected_owner.value), "ConvertStringSidToSidW(LocalService executable owner)");
    Check(ConvertStringSidToSidW(L"S-1-5-19", &expected_local_service.value), "ConvertStringSidToSidW(LocalService executable ACE)");
    Check(ConvertStringSidToSidW(service_sid.c_str(), &expected_service.value), "ConvertStringSidToSidW(service executable SID)");
    Check(ConvertStringSidToSidW(harness_sid.c_str(), &expected_harness.value), "ConvertStringSidToSidW(harness executable SID)");
    Check(ConvertStringSidToSidW(L"S-1-5-18", &expected_system.value), "ConvertStringSidToSidW(SYSTEM executable SID)");
    Check(ConvertStringSidToSidW(appcontainer_sid.c_str(), &expected_appcontainer.value), "ConvertStringSidToSidW(AppContainer executable SID)");
    bool local_service=false, service=false, harness=false, system=false, appcontainer=false, unexpected=false;
    if (!dacl || !HasProtectedPresentDacl(actual.value)) unexpected=true;
    if (dacl) {
        const auto entries=ValidateAclAceSequence(dacl,"AppContainer executable DACL");
        if (entries.size()!=5) unexpected=true;
        const uintptr_t acl_end=reinterpret_cast<uintptr_t>(dacl)+dacl->AclSize;
        for (const auto* header : entries) {
            if (!HasExactAceFlags(const_cast<PACE_HEADER>(header),0)) { unexpected=true; continue; }
            const size_t available=static_cast<size_t>(acl_end-reinterpret_cast<uintptr_t>(header));
            PSID sid=nullptr;
            try { sid=ValidateAllowedAceSid(const_cast<PACE_HEADER>(header),available,"AppContainer executable DACL ACE"); }
            catch(const std::exception&) { unexpected=true; continue; }
            const auto* ace=reinterpret_cast<const ACCESS_ALLOWED_ACE*>(header);
            if(EqualSid(sid,expected_local_service.value)) { if(ace->Mask!=FILE_ALL_ACCESS||local_service) unexpected=true; local_service=true; }
            else if(EqualSid(sid,expected_service.value)) { if(ace->Mask!=FILE_ALL_ACCESS||service) unexpected=true; service=true; }
            else if(EqualSid(sid,expected_harness.value)) { if(ace->Mask!=FILE_ALL_ACCESS||harness) unexpected=true; harness=true; }
            else if(EqualSid(sid,expected_system.value)) { if(ace->Mask!=FILE_ALL_ACCESS||system) unexpected=true; system=true; }
            else if(EqualSid(sid,expected_appcontainer.value)) { if(ace->Mask!=0x001200A9||appcontainer) unexpected=true; appcontainer=true; }
            else unexpected=true;
        }
    }
    const bool valid_owner=owner && EqualSid(owner,expected_owner.value);
    expected_owner.CloseChecked("LocalFree(expected executable owner SID)");
    expected_local_service.CloseChecked("LocalFree(expected executable LocalService SID)");
    expected_service.CloseChecked("LocalFree(expected executable service SID)");
    expected_harness.CloseChecked("LocalFree(expected executable harness SID)");
    expected_system.CloseChecked("LocalFree(expected executable SYSTEM SID)");
    expected_appcontainer.CloseChecked("LocalFree(expected executable AppContainer SID)");
    actual.CloseChecked("LocalFree(AppContainer executable descriptor)");
    if (!valid_owner || !local_service || !service || !harness || !system || !appcontainer || unexpected)
        throw std::runtime_error("AppContainer executable DACL is not the exact LocalService/service/SYSTEM/harness/AppContainer read-execute allow-list");
}
static void CreatePeerProgressFile(const std::wstring& path, const std::wstring& peer_sid) {
    // The peer runs as a different local account. Pre-create its diagnostic
    // file and grant only that account write access; otherwise the child can
    // fail before its first checkpoint because the runner's temp ACL is private.
    ScopedFileHandle file;
    file.value = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(file.value != INVALID_HANDLE_VALUE, "CreateFileW(peer progress file)");
    file.CloseChecked("CloseHandle(peer progress file)");
    const std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;" + peer_sid + L")";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(peer progress ACL)");
    const BOOL applied = SetFileSecurityW(path.c_str(),
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, descriptor.value);
    const DWORD error = GetLastError();
    if (!applied)
        throw std::runtime_error("SetFileSecurityW(peer progress ACL) failed with Win32 error " + std::to_string(error));
    descriptor.CloseChecked("LocalFree(peer progress descriptor)");
}
static void ExpectDenied(const char* operation, BOOL succeeded, DWORD error) {
    if (succeeded) throw std::runtime_error(std::string("same-user peer unexpectedly succeeded at ") + operation);
    if (error != ERROR_ACCESS_DENIED)
        throw std::runtime_error(std::string("same-user peer ") + operation + " returned " + std::to_string(error) + " instead of ERROR_ACCESS_DENIED");
}
static void VerifyResolvedAccountMatchesTokenSid(const std::wstring& resolved_sid,
    const std::wstring& token_sid, const char* label) {
    if (resolved_sid.empty() || token_sid.empty() || _wcsicmp(resolved_sid.c_str(), token_sid.c_str()) != 0)
        throw std::runtime_error(std::string(label) + ": logon token user SID does not match the created account SID");
}
static void VerifyDisposableAccountSidsAreDistinct(const std::wstring& first_sid,
    const std::wstring& second_sid) {
    if (first_sid.empty() || second_sid.empty() || _wcsicmp(first_sid.c_str(), second_sid.c_str()) == 0)
        throw std::runtime_error("disposable standard-user accounts did not resolve to distinct non-empty SIDs");
}
static void RunDisposableAccountIdentitySelfTest() {
    const std::wstring first = L"S-1-5-21-100-200-300-1001";
    const std::wstring second = L"S-1-5-21-100-200-300-1002";
    VerifyResolvedAccountMatchesTokenSid(first, first, "synthetic account identity positive control");
    VerifyDisposableAccountSidsAreDistinct(first, second);
    bool mismatch_rejected = false;
    try {
        VerifyResolvedAccountMatchesTokenSid(first, second, "synthetic account identity mismatch");
    } catch (const std::runtime_error&) {
        mismatch_rejected = true;
    }
    bool duplicate_rejected = false;
    try {
        VerifyDisposableAccountSidsAreDistinct(first, first);
    } catch (const std::runtime_error&) {
        duplicate_rejected = true;
    }
    if (!mismatch_rejected || !duplicate_rejected)
        throw std::runtime_error("disposable account identity self-test failed to reject mismatched or duplicate SIDs");
}
static void CreateDisposableStandardUser(std::wstring& username, std::wstring& password,
    bool& account_created, std::wstring& user_sid, const wchar_t* prefix) {
    const std::wstring candidate = std::wstring(prefix) + std::to_wstring(GetCurrentProcessId()) +
        L"_" + std::to_wstring(GetTickCount64() % 1000000);
    GUID password_nonce{};
    const HRESULT nonce_status=CoCreateGuid(&password_nonce);
    if(FAILED(nonce_status)) throw std::runtime_error("CoCreateGuid(disposable peer password) failed with HRESULT "+std::to_string(static_cast<unsigned long>(nonce_status)));
    wchar_t nonce_text[40]{};
    if(!StringFromGUID2(password_nonce,nonce_text,40)) throw std::runtime_error("StringFromGUID2(disposable peer password) failed");
    std::wstring candidate_password=L"Violet!Copper7#"+std::wstring(nonce_text)+L"zQ9";
    struct CandidatePasswordWiper {
        std::wstring& value;
        ~CandidatePasswordWiper() { SecureClear(value); }
    } candidate_password_wiper{candidate_password};

    // Publish cleanup identity and password ownership before creating the account.
    // If NetUserAdd succeeds and any later setup step throws, ServiceCleanup already
    // knows which account to remove. If NetUserAdd fails, deleting the absent name is safe.
    username=candidate;
    password=candidate_password;
    USER_INFO_1 user{};
    user.usri1_name=const_cast<LPWSTR>(candidate.c_str());
    user.usri1_password=const_cast<LPWSTR>(candidate_password.c_str());
    user.usri1_priv=USER_PRIV_USER;
    user.usri1_flags=UF_SCRIPT|UF_DONT_EXPIRE_PASSWD;
    DWORD parameter_error=0;
    NET_API_STATUS status=NetUserAdd(nullptr,1,reinterpret_cast<LPBYTE>(&user),&parameter_error);
    if(status!=NERR_Success) throw std::runtime_error("NetUserAdd(disposable standard peer) failed: "+std::to_string(status)+", parameter "+std::to_string(parameter_error));
    account_created = true;
    DWORD sid_bytes=0,domain_chars=0; SID_NAME_USE use{};
    LookupAccountNameW(nullptr,username.c_str(),nullptr,&sid_bytes,nullptr,&domain_chars,&use);
    const DWORD peer_sizing_error = GetLastError();
    if(peer_sizing_error!=ERROR_INSUFFICIENT_BUFFER||!sid_bytes)
        throw std::runtime_error("LookupAccountNameW(disposable peer) sizing failed with Win32 error "+std::to_string(peer_sizing_error));
    std::vector<BYTE> sid(sid_bytes); std::vector<wchar_t> domain(domain_chars?domain_chars:1);
    DWORD sid_capacity=static_cast<DWORD>(sid.size());
    DWORD domain_capacity=static_cast<DWORD>(domain.size());
    Check(LookupAccountNameW(nullptr,username.c_str(),sid.data(),&sid_capacity,domain.data(),&domain_capacity,&use),
        "LookupAccountNameW(disposable peer)");
    sid.resize(ValidateReturnedBufferLength(sid.size(),sid_capacity,"LookupAccountNameW disposable peer SID"));
    if(domain_capacity>domain.size())
        throw std::runtime_error("LookupAccountNameW(disposable peer) returned a domain length larger than its buffer");
    if(use!=SidTypeUser)
        throw std::runtime_error("LookupAccountNameW(disposable peer) did not resolve to a user SID");
    (void)ValidateTokenBufferSid(sid,reinterpret_cast<PSID>(sid.data()),"LookupAccountNameW disposable peer SID");
    user_sid=SidText(reinterpret_cast<PSID>(sid.data()));
    LOCALGROUP_MEMBERS_INFO_0 member{sid.data()};
    status=NetLocalGroupAddMembers(nullptr,L"Users",0,reinterpret_cast<LPBYTE>(&member),1);
    if(status!=NERR_Success&&status!=1378) throw std::runtime_error("NetLocalGroupAddMembers(BUILTIN Users) failed: "+std::to_string(status));
    ScopedTokenHandle token;
    Check(LogonUserW(username.c_str(),L".",password.c_str(),LOGON32_LOGON_INTERACTIVE,LOGON32_PROVIDER_DEFAULT,&token.value),"LogonUserW(disposable standard peer)");
    VerifyResolvedAccountMatchesTokenSid(user_sid, TokenUserSid(token.value), "LogonUserW(disposable standard peer)");
    auto groups=TokenSidList(token.value,TokenGroups);
    token.CloseChecked("CloseHandle(disposable standard peer token)");
    if(!Contains(groups,L"S-1-5-32-545")) throw std::runtime_error("disposable peer is not a member of BUILTIN Users");
    if(Contains(groups,L"S-1-5-32-544")) throw std::runtime_error("disposable peer unexpectedly belongs to BUILTIN Administrators");
}
static DWORD LaunchStandardUserPeer(const std::wstring& executable,const std::wstring& command,
    const std::wstring& username,const std::wstring& password,const std::wstring& progress_path=L"",
    const std::wstring& service_sid=L"");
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
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token.value), "OpenProcessToken(peer)");
    if (_wcsicmp(TokenUserSid(token.value).c_str(), expected_user.c_str()) != 0)
        throw std::runtime_error("peer process does not have the original interactive user SID");
    ScopedSidAllocation admin_sid;
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    Check(AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
        0, 0, 0, 0, 0, 0, &admin_sid.value), "AllocateAndInitializeSid(Administrators)");
    // CheckTokenMembership requires an impersonation token. OpenProcessToken
    // returns this process's primary token, so duplicate it at impersonation
    // level before asking Windows to evaluate the Administrators SID.
    ScopedTokenHandle membership_token;
    Check(DuplicateToken(token.value, SecurityImpersonation, &membership_token.value),
        "DuplicateToken(peer membership)");
    BOOL is_admin = TRUE;
    const BOOL membership_ok = CheckTokenMembership(membership_token.value, admin_sid.value, &is_admin);
    const DWORD membership_error = GetLastError();
    membership_token.CloseChecked("CloseHandle(peer membership token)");
    admin_sid.CloseChecked("FreeSid(peer Administrators SID)");
    if (!membership_ok)
        throw std::runtime_error("CheckTokenMembership(peer Administrators) failed with Win32 error " + std::to_string(membership_error));
    if (is_admin)
        throw std::runtime_error("disposable standard-user peer unexpectedly has Administrators membership");
    const auto groups = TokenSidList(token.value, TokenGroups);
    if (!Contains(groups, L"S-1-5-32-545"))
        throw std::runtime_error("disposable peer token is missing BUILTIN Users membership");
    checkpoint(L"token-verified");
    ScopedFileHandle readable;
    readable.value = CreateFileW(fixture.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(readable.value != INVALID_HANDLE_VALUE, "peer positive-control read");
    readable.CloseChecked("CloseHandle(peer positive-control read)");
    WIN32_FIND_DATAW data{};
    ScopedFindHandle parent_find;
    parent_find.value = FindFirstFileW((parent + L"\\*").c_str(), &data);
    Check(parent_find.value != INVALID_HANDLE_VALUE, "peer positive-control parent traversal");
    parent_find.CloseChecked("FindClose(peer positive-control parent traversal)");
    checkpoint(L"positive-controls-passed");
    ScopedFileHandle file;
    file.value = CreateFileW(marker.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ExpectDenied("read staging marker", file.value != INVALID_HANDLE_VALUE, file.value != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError());
    checkpoint(L"marker-read-denied");
    if (file.value != INVALID_HANDLE_VALUE) file.CloseChecked("CloseHandle(peer staging marker read)");
    ScopedFindHandle find;
    find.value = FindFirstFileW((root + L"\\*").c_str(), &data);
    ExpectDenied("enumerate staging root", find.value != INVALID_HANDLE_VALUE,
        find.value != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError());
    checkpoint(L"root-enumeration-denied");
    if (find.value != INVALID_HANDLE_VALUE)
        find.CloseChecked("FindClose(peer staging-root enumeration)");
    file.value = CreateFileW(marker.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ExpectDenied("write staging marker", file.value != INVALID_HANDLE_VALUE, file.value != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError());
    checkpoint(L"marker-write-denied");
    if (file.value != INVALID_HANDLE_VALUE) file.CloseChecked("CloseHandle(peer staging marker write)");
    SetLastError(ERROR_SUCCESS);
    const BOOL delete_ok = DeleteFileW(marker.c_str());
    ExpectDenied("delete staging marker", delete_ok, GetLastError());
    checkpoint(L"marker-delete-denied");
    // Also test handle-based delete intent. Win32 path helpers alone do not
    // cover callers that first request DELETE access on an existing object.
    SetLastError(ERROR_SUCCESS);
    ScopedFileHandle marker_delete;
    marker_delete.value = CreateFileW(marker.c_str(), DELETE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ExpectDenied("open staging marker with DELETE access", marker_delete.value != INVALID_HANDLE_VALUE,
        marker_delete.value != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError());
    if (marker_delete.value != INVALID_HANDLE_VALUE) marker_delete.CloseChecked("CloseHandle(peer staging marker DELETE)");
    checkpoint(L"marker-delete-handle-denied");
    SetLastError(ERROR_SUCCESS);
    ScopedFileHandle root_delete;
    root_delete.value = CreateFileW(root.c_str(), DELETE | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    ExpectDenied("open staging root with DELETE access", root_delete.value != INVALID_HANDLE_VALUE,
        root_delete.value != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError());
    if (root_delete.value != INVALID_HANDLE_VALUE) root_delete.CloseChecked("CloseHandle(peer staging root DELETE)");
    checkpoint(L"root-delete-handle-denied");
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
    auto user_buffer = TokenBuffer(token.value, TokenUser);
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
    // Do not assert that the machine-wide ProgramData root is unwritable:
    // hosted Windows images may intentionally grant standard users limited
    // child-creation rights there. The security boundary under test is the
    // app-owned staging parent/root, whose child-creation denial was verified
    // above and whose ACL/owner are independently checked by the parent.
    token.CloseChecked("CloseHandle(peer process token)");
    checkpoint(L"peer-complete");
    return 0;
}
static int RunPeerDeleteProbe(int argc, wchar_t** argv) {
    if (argc < 4) throw std::runtime_error("peer delete probe arguments are incomplete");
    const std::wstring root = argv[2], expected_user = argv[3];
    ScopedTokenHandle token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value), "OpenProcessToken(peer delete)");
    if (_wcsicmp(TokenUserSid(token.value).c_str(), expected_user.c_str()) != 0)
        throw std::runtime_error("delete peer process does not have the original interactive user SID");
    SetLastError(ERROR_SUCCESS);
    const BOOL removed = RemoveDirectoryW(root.c_str());
    ExpectDenied("delete empty staging root", removed, GetLastError());
    token.CloseChecked("CloseHandle(peer delete token)");
    return 0;
}
static void TerminateServiceProcessForCrashProbe(SC_HANDLE service, HANDLE& tracked_process, const std::wstring& report_path) {
    SERVICE_STATUS_PROCESS status{};
    DWORD needed = 0;
    // The service writes its readiness checkpoint only after SetServiceStatus
    // succeeds, but SCM may briefly return a cached START_PENDING snapshot.
    // Poll SCM itself before trusting the process ID.
    bool running = false;
    for (int attempt = 0; attempt < 600; ++attempt) {
        Check(QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
            reinterpret_cast<BYTE*>(&status), sizeof(status), &needed),
            "QueryServiceStatusEx(wait for crash-probe readiness)");
        if (status.dwCurrentState == SERVICE_RUNNING) {
            running = true;
            break;
        }
        if (status.dwCurrentState == SERVICE_STOPPED) {
            std::string details = "crash probe service stopped before SCM confirmed RUNNING; SCM reported win32 exit=" +
                std::to_string(status.dwWin32ExitCode) + ", service-specific exit=" +
                std::to_string(status.dwServiceSpecificExitCode) + "; service report=";
            const std::wstring service_report = ReadFile(report_path);
            for (wchar_t ch : service_report)
                details.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
            throw std::runtime_error(details);
        }
        Sleep(100);
    }
    if (!running) {
        throw std::runtime_error("timed out waiting for SCM to confirm SERVICE_RUNNING; last state=" +
            std::to_string(status.dwCurrentState) + ", type=" + std::to_string(status.dwServiceType) +
            ", pid=" + std::to_string(status.dwProcessId));
    }
    if (status.dwProcessId == 0 ||
        (status.dwServiceType & SERVICE_WIN32_OWN_PROCESS) == 0 ||
        (status.dwServiceType & SERVICE_WIN32_SHARE_PROCESS) != 0) {
        throw std::runtime_error("crash probe requires a running own-process service; SCM reported state=" +
            std::to_string(status.dwCurrentState) + ", type=" + std::to_string(status.dwServiceType) +
            ", pid=" + std::to_string(status.dwProcessId));
    }
    tracked_process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, status.dwProcessId);
    Check(tracked_process != nullptr, "OpenProcess(disposable service for crash probe)");
    const BOOL terminated = TerminateProcess(tracked_process, 0xE1);
    const DWORD terminate_error = GetLastError();
    if (!terminated)
        throw std::runtime_error("TerminateProcess(disposable service) failed with Win32 error " + std::to_string(terminate_error));
    const DWORD waited = WaitForSingleObject(tracked_process, 10000);
    if (waited != WAIT_OBJECT_0)
        throw std::runtime_error("disposable service process did not exit within the bounded crash-probe wait");
    // Keep ownership in ServiceCleanup until its shared finalizer closes it.
    // Any wait/termination exception also leaves this handle available there.
    bool stopped = false;
    for (int i = 0; i < 100; ++i) {
        Check(QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
            reinterpret_cast<BYTE*>(&status), sizeof(status), &needed),
            "QueryServiceStatusEx(after crash probe)");
        if (status.dwCurrentState == SERVICE_STOPPED) {
            stopped = true;
            break;
        }
        Sleep(100);
    }
    if (!stopped)
        throw std::runtime_error("SCM did not report the terminated disposable service as stopped");
}
static void RemoveTreeAndVerify(const std::wstring& path, const char* label) {
    if (path.empty()) return;
    std::error_code error;
    std::filesystem::remove_all(path, error);
    if (error)
        throw std::runtime_error(std::string("cleanup of ") + label + " failed: " + error.message());
    const bool remains = std::filesystem::exists(path, error);
    if (error || remains)
        throw std::runtime_error(std::string("cleanup verification failed for ") + label +
            (error ? ": " + error.message() : ": path still exists"));
}

static void GrantHarnessCleanupAccessToTree(const std::wstring& path,
    const std::wstring& harness_sid) {
    // Open the object itself rather than following a reparse point. Omitting
    // FILE_SHARE_DELETE prevents the checked path from being renamed/replaced
    // while its security is changed and its immediate children are enumerated.
    ScopedFileHandle object;
    object.value = CreateFileW(path.c_str(),
        READ_CONTROL | WRITE_DAC | WRITE_OWNER | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (object.value == INVALID_HANDLE_VALUE)
        throw std::runtime_error("CreateFileW(cleanup object, no-follow) failed with Win32 error " +
            std::to_string(GetLastError()));

    BY_HANDLE_FILE_INFORMATION information{};
    Check(GetFileInformationByHandle(object.value, &information),
        "GetFileInformationByHandle(cleanup object)");
    if ((information.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
        throw std::runtime_error("refusing crash-fixture cleanup through a reparse point");
    if ((information.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) != 0)
        throw std::runtime_error("refusing crash-fixture cleanup of a device object");
    const bool is_directory = (information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

    // Build owner and DACL independently, then apply them to the opened object
    // handle so a final-component reparse target is never modified.
    ScopedLocalAllocation<PSID> owner_sid;
    Check(ConvertStringSidToSidW(harness_sid.c_str(), &owner_sid.value),
        "ConvertStringSidToSidW(cleanup owner)");
    EXPLICIT_ACCESSW access{};
    access.grfAccessPermissions = FILE_ALL_ACCESS;
    access.grfAccessMode = SET_ACCESS;
    access.grfInheritance = is_directory
        ? SUB_CONTAINERS_AND_OBJECTS_INHERIT
        : NO_INHERITANCE;
    BuildTrusteeWithSidW(&access.Trustee, owner_sid.value);
    ScopedLocalAllocation<PACL> cleanup_acl;
    const DWORD acl_result = SetEntriesInAclW(1, &access, nullptr, &cleanup_acl.value);
    if (acl_result != ERROR_SUCCESS)
        throw std::runtime_error("SetEntriesInAclW(cleanup access) failed with Win32 error " +
            std::to_string(acl_result));

    const DWORD owner_result = SetSecurityInfo(object.value, SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION, owner_sid.value, nullptr, nullptr, nullptr);
    if (owner_result != ERROR_SUCCESS)
        throw std::runtime_error("SetSecurityInfo(cleanup owner) failed with Win32 error " +
            std::to_string(owner_result));
    const DWORD dacl_result = SetSecurityInfo(object.value, SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
        nullptr, nullptr, cleanup_acl.value, nullptr);
    if (dacl_result != ERROR_SUCCESS)
        throw std::runtime_error("SetSecurityInfo(cleanup DACL) failed with Win32 error " +
            std::to_string(dacl_result));

    cleanup_acl.CloseChecked("LocalFree(cleanup ACL)");
    owner_sid.CloseChecked("LocalFree(cleanup owner SID)");
    if (!is_directory) {
        object.CloseChecked("CloseHandle(cleanup file)");
        return;
    }

    std::error_code iteration_error;
    std::filesystem::directory_iterator iterator(
        std::filesystem::path(path), iteration_error);
    if (iteration_error)
        throw std::runtime_error("cannot enumerate crash-fixture directory after taking ownership: " +
            iteration_error.message());
    const std::filesystem::directory_iterator end;
    while (iterator != end) {
        // Each child is independently opened with OPEN_REPARSE_POINT by the
        // recursive call. Links and junctions are rejected, never followed.
        const std::wstring child = iterator->path().wstring();
        GrantHarnessCleanupAccessToTree(child, harness_sid);
        iterator.increment(iteration_error);
        if (iteration_error)
            throw std::runtime_error("cannot continue crash-fixture cleanup enumeration: " +
                iteration_error.message());
    }
    object.CloseChecked("CloseHandle(cleanup directory)");
}

template <typename Action>
static void AttemptCleanupStep(std::vector<std::string>& failures, const char* label, Action&& action) {
    try { action(); }
    catch (const std::exception& error) {
        failures.push_back(std::string(label) + ": " + error.what());
    }
    catch (...) { failures.push_back(std::string(label) + ": unknown exception"); }
}

template <typename RemoveAction>
static void AttemptTrackedPathCleanup(std::vector<std::string>& failures, std::wstring& path,
    const char* label, RemoveAction&& remove_action) {
    if (path.empty()) return;
    AttemptCleanupStep(failures, label, [&]() {
        remove_action(path, label);
        path.clear();
    });
}

template <typename CleanupAction>
static void AttemptTrackedAccountCleanup(std::vector<std::string>& failures, std::wstring& username,
    const char* label, CleanupAction&& cleanup_action) {
    if (username.empty()) return;
    AttemptCleanupStep(failures, label, [&]() {
        cleanup_action(username, label);
        username.clear();
    });
}

template <typename CleanupAction>
static void AttemptTrackedCreatedAccountCleanup(std::vector<std::string>& failures,
    std::wstring& username, bool& account_created, const char* label,
    CleanupAction&& cleanup_action) {
    // A candidate name is recorded before NetUserAdd so successful creation is
    // already trackable. Only delete it after NetUserAdd confirms ownership.
    if (!account_created) return;
    if (username.empty()) {
        failures.emplace_back(std::string(label) + ": created account has no tracked name");
        return;
    }
    AttemptCleanupStep(failures, label, [&]() {
        cleanup_action(username, label);
        username.clear();
        account_created = false;
    });
}

template <typename Handle, typename CloseAction>
static void AttemptTrackedHandleCleanup(std::vector<std::string>& failures, Handle& handle,
    const char* label, CloseAction&& close_action) {
    if (handle == nullptr) return;
    AttemptCleanupStep(failures, label, [&]() {
        close_action(handle, label);
        handle = nullptr;
    });
}

struct ProcessInformationHandleOwner {
    HANDLE process = nullptr;
    HANDLE thread = nullptr;

    ProcessInformationHandleOwner() = default;
    ProcessInformationHandleOwner(const ProcessInformationHandleOwner&) = delete;
    ProcessInformationHandleOwner& operator=(const ProcessInformationHandleOwner&) = delete;

    void Adopt(PROCESS_INFORMATION& information) {
        // Transfer both independent handles immediately after successful process
        // creation. Null the API result so ownership has exactly one destination.
        process = information.hProcess;
        thread = information.hThread;
        information.hProcess = nullptr;
        information.hThread = nullptr;
        if (!process || !thread)
            throw std::runtime_error("CreateProcessWithLogonW returned incomplete process information handles");
    }

    ~ProcessInformationHandleOwner() {
        // Last-resort fallback if the checked shared cleanup callback fails.
        if (thread) CloseHandle(thread);
        if (process) CloseHandle(process);
    }
};

static_assert(!std::is_copy_constructible<ServiceCleanup>::value,
    "ServiceCleanup owns raw SCM/process handles and must not be copied");
static_assert(!std::is_copy_assignable<ServiceCleanup>::value,
    "ServiceCleanup owns raw SCM/process handles and must not be copy-assigned");
static_assert(!std::is_copy_constructible<ProcessInformationHandleOwner>::value,
    "process information handles must have a single owner");
static_assert(!std::is_copy_assignable<ProcessInformationHandleOwner>::value,
    "process information handles must not be duplicated by assignment");

static void GrantRestrictedLocalServiceProcessQueryAccess(HANDLE process,
    const std::wstring& service_sid) {
    if (!process || process == INVALID_HANDLE_VALUE)
        throw std::runtime_error("cannot set process DACL on an invalid client handle");
    // A restricted LocalService token must pass both normal and restricting
    // SID checks. Grant only PROCESS_QUERY_LIMITED_INFORMATION to LocalService
    // and this exact service SID; no other process rights are granted.
    const std::wstring sddl = L"D:P(A;;0x1000;;;LS)(A;;0x1000;;;" + service_sid + L")";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl.c_str(), SDDL_REVISION_1, &descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(pipe client process DACL)");
    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl = nullptr;
    Check(GetSecurityDescriptorDacl(descriptor.value, &present, &dacl, &defaulted),
        "GetSecurityDescriptorDacl(pipe client process)");
    if (!present || !dacl)
        throw std::runtime_error("pipe client process DACL descriptor is missing");
    const DWORD set_result = SetSecurityInfo(process, SE_KERNEL_OBJECT,
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
        nullptr, nullptr, dacl, nullptr);
    descriptor.CloseChecked("LocalFree(pipe client process DACL descriptor)");
    if (set_result != ERROR_SUCCESS)
        throw std::runtime_error("SetSecurityInfo(pipe client process DACL) failed: " +
            std::to_string(set_result));
}

static void LaunchSameLogonHostilePeer(const std::wstring& pipe_name,const std::wstring& expected_sid,
    const std::wstring& expected_logon_sid,const std::wstring& service_sid,const std::wstring& progress_path) {
    DWORD capacity=MAX_PATH;
    std::vector<wchar_t> module_buffer(capacity);
    DWORD length=0;
    for (;;) {
        SetLastError(ERROR_SUCCESS);
        length=GetModuleFileNameW(nullptr,module_buffer.data(),capacity);
        if (!length) throw std::runtime_error("GetModuleFileNameW(same-logon hostile child) failed: "+std::to_string(GetLastError()));
        if (length<capacity) break;
        const DWORD error=GetLastError();
        if (error!=ERROR_INSUFFICIENT_BUFFER)
            throw std::runtime_error("GetModuleFileNameW(same-logon hostile child) returned an ambiguous full buffer");
        capacity=GrowPathBufferCapacity(capacity);
        module_buffer.resize(capacity);
    }
    const std::wstring executable(module_buffer.data(),length);
    const std::wstring command=Quote(executable)+L" --same-logon-hostile-client "+Quote(pipe_name)+L" "+
        Quote(expected_sid)+L" "+Quote(expected_logon_sid)+L" "+Quote(progress_path);
    std::vector<wchar_t> mutable_command(command.begin(),command.end());
    mutable_command.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    PROCESS_INFORMATION process{};
    const std::wstring cwd=std::filesystem::path(executable).parent_path().wstring();
    if (!CreateProcessW(executable.c_str(),mutable_command.data(),nullptr,nullptr,FALSE,
        CREATE_NO_WINDOW|CREATE_SUSPENDED,nullptr,cwd.c_str(),&startup,&process))
        throw std::runtime_error("CreateProcessW(same-logon hostile child) failed: "+std::to_string(GetLastError()));
    ProcessInformationHandleOwner owned;
    owned.Adopt(process);
    try {
        // The child inherits this trusted client's exact token, including its
        // logon SID. Grant only the restricted service's process-query right
        // before allowing the child to connect.
        GrantRestrictedLocalServiceProcessQueryAccess(owned.process,service_sid);
        if (ResumeThread(owned.thread)==static_cast<DWORD>(-1))
            throw std::runtime_error("ResumeThread(same-logon hostile child) failed: "+std::to_string(GetLastError()));
        const DWORD wait=WaitForSingleObject(owned.process,60000);
        if (wait!=WAIT_OBJECT_0) {
            const DWORD error=wait==WAIT_FAILED?GetLastError():ERROR_TIMEOUT;
            TerminateProcess(owned.process,ERROR_TIMEOUT);
            WaitForSingleObject(owned.process,5000);
            throw std::runtime_error("same-logon hostile child wait failed: "+std::to_string(error));
        }
        DWORD exit_code=1;
        Check(GetExitCodeProcess(owned.process,&exit_code),"GetExitCodeProcess(same-logon hostile child)");
        if (exit_code!=0)
            throw std::runtime_error("same-logon hostile child exited with code "+std::to_string(exit_code));
    } catch (...) {
        if (owned.process) {
            TerminateProcess(owned.process,ERROR_TIMEOUT);
            WaitForSingleObject(owned.process,5000);
        }
        throw;
    }
    Check(CloseHandle(owned.thread),"CloseHandle(same-logon hostile child thread)");
    owned.thread=nullptr;
    Check(CloseHandle(owned.process),"CloseHandle(same-logon hostile child process)");
    owned.process=nullptr;
}

static DWORD LaunchTrustedPipePeer(const std::wstring& executable, const std::wstring& command,
    const std::wstring& username, const std::wstring& password, SC_HANDLE service,
    const std::wstring& report_path, const std::wstring& progress_path) {
    std::vector<wchar_t> cmd(command.begin(), command.end());
    cmd.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const std::wstring cwd = std::filesystem::path(executable).parent_path().wstring();
    const BOOL created = CreateProcessWithLogonW(username.c_str(), L".", password.c_str(), 0,
        executable.c_str(), cmd.data(), CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
        cwd.c_str(), &startup, &process);
    if (!created)
        throw std::runtime_error("CreateProcessWithLogonW(suspended trusted peer) failed: " + std::to_string(GetLastError()));
    ProcessInformationHandleOwner owned;
    owned.Adopt(process);
    const std::wstring service_sid = LookupServiceSid(g_service_name);
    GrantRestrictedLocalServiceProcessQueryAccess(owned.process, service_sid);
    SERVICE_STATUS_PROCESS status{};
    DWORD needed = 0;
    Check(QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
        reinterpret_cast<BYTE*>(&status), sizeof(status), &needed),
        "QueryServiceStatusEx(trusted pipe peer registration)");
    if (!status.dwProcessId) throw std::runtime_error("LocalService PID is zero");
    ScopedFileHandle service_process;
    // The failure-boundary liveness probe uses WaitForSingleObject on this handle.
    // SYNCHRONIZE is required for that query; without it WAIT_FAILED/ERROR_ACCESS_DENIED
    // describes our handle rights, not the LocalService process state.
    service_process.value = OpenProcess(PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
        FALSE, status.dwProcessId);
    Check(service_process.value != INVALID_HANDLE_VALUE, "OpenProcess(LocalService trusted peer registration)");
    HANDLE remote_handle = nullptr;
    Check(DuplicateHandle(GetCurrentProcess(), owned.process, service_process.value,
        &remote_handle, 0, FALSE, DUPLICATE_SAME_ACCESS),
        "DuplicateHandle(trusted pipe peer process)");
    {
        std::wofstream out(std::filesystem::path(report_path), std::ios::app);
        if (!out) throw std::runtime_error("cannot publish trusted pipe process handle");
        out << L"pipe-trusted-process-handle=" << reinterpret_cast<ULONG_PTR>(remote_handle) << L"\n";
        out.flush();
        if (!out) throw std::runtime_error("cannot flush trusted pipe process handle");
    }
    if (ResumeThread(owned.thread) == static_cast<DWORD>(-1))
        throw std::runtime_error("ResumeThread(trusted pipe peer) failed: " + std::to_string(GetLastError()));
    const DWORD wait = WaitForSingleObject(owned.process, 60000);
    if (wait != WAIT_OBJECT_0) {
        const DWORD error = wait == WAIT_FAILED ? GetLastError() : ERROR_TIMEOUT;
        TerminateProcess(owned.process, ERROR_TIMEOUT);
        WaitForSingleObject(owned.process, 5000);
        throw std::runtime_error("trusted pipe peer wait failed: " + std::to_string(error));
    }
    DWORD exit_code = 1;
    Check(GetExitCodeProcess(owned.process, &exit_code), "GetExitCodeProcess(trusted pipe peer)");
    std::vector<std::string> failures;
    AttemptTrackedHandleCleanup(failures, owned.thread, "close trusted peer thread",
        [](HANDLE h, const char*) { Check(CloseHandle(h), "CloseHandle(trusted peer thread)"); });
    AttemptTrackedHandleCleanup(failures, owned.process, "close trusted peer process",
        [](HANDLE h, const char*) { Check(CloseHandle(h), "CloseHandle(trusted peer process)"); });
    if (!failures.empty()) throw std::runtime_error(failures.front());
    if (exit_code != 0) {
        const auto diagnostic_text = [](const std::wstring& value, bool pipe_report) {
            std::vector<std::wstring> selected;
            std::wistringstream lines(value);
            std::wstring line;
            while (std::getline(lines, line)) {
                if (!line.empty() && line.back() == L'\r') line.pop_back();
                if (line.empty()) continue;
                if (!pipe_report ||
                    line.find(L"pipe") != std::wstring::npos ||
                    line.find(L"error") != std::wstring::npos ||
                    line.find(L"exception") != std::wstring::npos ||
                    line.find(L"fatal") != std::wstring::npos ||
                    line.find(L"appcontainer") != std::wstring::npos) {
                    selected.push_back(line);
                }
            }
            std::string result;
            constexpr size_t limit = 16000;
            for (const auto& entry : selected) {
                std::string printable;
                printable.reserve(entry.size());
                for (wchar_t ch : entry)
                    printable.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
                if (result.size() + printable.size() + 1 > limit) {
                    result += "\\n...<diagnostics truncated; retained matching lines>...";
                    break;
                }
                if (!result.empty()) result += "\\n";
                result += printable;
            }
            if (result.empty() && !value.empty()) {
                const size_t start = value.size() > limit ? value.size() - limit : 0;
                for (size_t i = start; i < value.size(); ++i) {
                    const wchar_t ch = value[i];
                    result.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
                }
                if (start != 0) result = "...<tail>..." + result;
            }
            return result;
        };
        std::wstring service_report;
        std::wstring client_progress;
        std::string report_read_error;
        std::string progress_read_error;
        try {
            service_report = ReadFile(report_path);
        } catch (const std::exception& error) {
            report_read_error = std::string("service report read failed: ") + error.what();
        }
        try {
            client_progress = ReadFile(progress_path);
        } catch (const std::exception& error) {
            progress_read_error = std::string("client progress read failed: ") + error.what();
        }
        // Sample the LocalService process and SCM state before cleanup. This
        // distinguishes a live service stuck at an API boundary from a service
        // that exited before the client observed the broken pipe.
        std::string service_liveness = "LocalService PID=" + std::to_string(status.dwProcessId);
        DWORD service_wait = WAIT_FAILED;
        DWORD service_wait_error = ERROR_SUCCESS;
        DWORD service_exit_code = 0;
        if (service_process.value && service_process.value != INVALID_HANDLE_VALUE) {
            SetLastError(ERROR_SUCCESS);
            service_wait = WaitForSingleObject(service_process.value, 0);
            if (service_wait == WAIT_FAILED) service_wait_error = GetLastError();
            SetLastError(ERROR_SUCCESS);
            if (!GetExitCodeProcess(service_process.value, &service_exit_code))
                service_liveness += "; process-exit-query-error=" + std::to_string(GetLastError());
            else
                service_liveness += "; process-exit-code=" + std::to_string(service_exit_code);
        } else {
            service_liveness += "; process-handle=unavailable";
        }
        service_liveness += "; process-wait=" + std::to_string(service_wait);
        if (service_wait_error != ERROR_SUCCESS)
            service_liveness += "; process-wait-error=" + std::to_string(service_wait_error);
        SERVICE_STATUS_PROCESS service_status{};
        DWORD service_status_needed = 0;
        if (QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
                reinterpret_cast<BYTE*>(&service_status), sizeof(service_status),
                &service_status_needed)) {
            service_liveness += "; scm-state=" + std::to_string(service_status.dwCurrentState) +
                "; scm-win32-exit=" + std::to_string(service_status.dwWin32ExitCode) +
                "; scm-service-exit=" + std::to_string(service_status.dwServiceSpecificExitCode);
        } else {
            service_liveness += "; scm-query-error=" + std::to_string(GetLastError());
        }
        // Keep the final service exception visible even if earlier pipe and
        // AppContainer diagnostics fill the bounded report excerpt.
        std::string service_exception;
        {
            std::wistringstream report_lines(service_report);
            std::wstring report_line;
            while (std::getline(report_lines, report_line)) {
                if (report_line.rfind(L"service-error=", 0) == 0) {
                    service_exception.clear();
                    for (wchar_t ch : report_line)
                        service_exception.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
                }
            }
        }
        std::string detail = "trusted pipe peer exited " + std::to_string(exit_code) +
            "; service liveness: " + service_liveness +
            "; service exception: " + (service_exception.empty() ? "<not recorded>" : service_exception) +
            "; service report: " + (service_report.empty() ? "<empty>" : diagnostic_text(service_report, true)) +
            "; client progress: " + (client_progress.empty() ? "<empty>" : diagnostic_text(client_progress, false));
        if (!report_read_error.empty()) detail += "; " + report_read_error;
        if (!progress_read_error.empty()) detail += "; " + progress_read_error;
        throw std::runtime_error(detail);
    }
    service_process.CloseChecked("CloseHandle(LocalService process)");
    return exit_code;
}

static DWORD LaunchStandardUserPeer(const std::wstring& executable,const std::wstring& command,
    const std::wstring& username,const std::wstring& password,const std::wstring& progress_path,
    const std::wstring& service_sid) {
    std::vector<wchar_t> cmd(command.begin(),command.end());
    cmd.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    PROCESS_INFORMATION process{};
    const std::wstring cwd=std::filesystem::path(executable).parent_path().wstring();

    // These probes use explicit paths and do not need the disposable account profile.
    // Avoid profile loading so process-startup validation tests only the supplied token
    // and executable, not profile initialization on the hosted runner.
    const DWORD creation_flags = CREATE_NO_WINDOW | (service_sid.empty() ? 0 : CREATE_SUSPENDED);
    const BOOL created=CreateProcessWithLogonW(username.c_str(),L".",password.c_str(),0,
        executable.c_str(),cmd.data(),creation_flags,nullptr,cwd.c_str(),&startup,&process);
    const DWORD create_error=GetLastError();
    if(!created)
        throw std::runtime_error("CreateProcessWithLogonW(standard-user peer) failed with Win32 error "+std::to_string(create_error));

    // PROCESS_INFORMATION transfers two independent kernel handles. Keep both
    // tracked until the shared close wrapper confirms each CloseHandle succeeded.
    ProcessInformationHandleOwner owned;
    owned.Adopt(process);
    if (!service_sid.empty()) {
        GrantRestrictedLocalServiceProcessQueryAccess(owned.process, service_sid);
        if (ResumeThread(owned.thread) == static_cast<DWORD>(-1))
            throw std::runtime_error("ResumeThread(same-SID hostile pipe client) failed: " +
                std::to_string(GetLastError()));
    }
    DWORD exit_code=1;
    std::string primary_failure;
    std::wstring progress;
    try {
        const DWORD wait=WaitForSingleObject(owned.process,60000);
        if(wait!=WAIT_OBJECT_0) {
            const DWORD wait_error=wait==WAIT_FAILED?GetLastError():ERROR_TIMEOUT;
            progress=progress_path.empty()?L"":ReadFile(progress_path);
            if(!TerminateProcess(owned.process,ERROR_TIMEOUT)) {
                const DWORD terminate_error=GetLastError();
                // The process may have exited between the wait result and termination.
                if(WaitForSingleObject(owned.process,0)!=WAIT_OBJECT_0)
                    throw std::runtime_error("standard-user peer wait failed and TerminateProcess failed with Win32 error "+std::to_string(terminate_error));
            }
            const DWORD terminated_wait=WaitForSingleObject(owned.process,5000);
            if(terminated_wait!=WAIT_OBJECT_0)
                throw std::runtime_error("standard-user peer wait failed and process did not exit after termination");

            std::string detail;
            for(wchar_t c:progress) detail+=(c<=0x7f?static_cast<char>(c):'?');
            if(detail.empty()) detail="<no checkpoint recorded>";
            if(wait==WAIT_FAILED)
                throw std::runtime_error("waiting for standard-user peer failed with Win32 error "+std::to_string(wait_error)+"; last checkpoint: "+detail);
            if(wait==WAIT_TIMEOUT)
                throw std::runtime_error("standard-user peer timed out; last checkpoint: "+detail);
            throw std::runtime_error("waiting for standard-user peer returned unexpected status "+std::to_string(wait));
        }
        if(!GetExitCodeProcess(owned.process,&exit_code)) {
            const DWORD error=GetLastError();
            throw std::runtime_error("GetExitCodeProcess(standard-user peer) failed with Win32 error "+std::to_string(error));
        }
    } catch(const std::exception& error) {
        primary_failure=error.what();
    } catch(...) {
        primary_failure="standard-user peer launch/wait raised an unknown exception";
    }

    std::vector<std::string> cleanup_failures;
    AttemptTrackedHandleCleanup(cleanup_failures,owned.thread,"close standard-user peer thread handle",
        [](HANDLE handle,const char*) { Check(CloseHandle(handle),"CloseHandle(standard-user peer thread)"); });
    AttemptTrackedHandleCleanup(cleanup_failures,owned.process,"close standard-user peer process handle",
        [](HANDLE handle,const char*) { Check(CloseHandle(handle),"CloseHandle(standard-user peer process)"); });

    if(!primary_failure.empty()||!cleanup_failures.empty()) {
        std::string message=primary_failure.empty()?"standard-user peer handle cleanup failed":primary_failure;
        for(const auto& failure:cleanup_failures) message+="; "+failure;
        throw std::runtime_error(message);
    }

    if(exit_code!=0) {
        if(progress.empty()) progress=progress_path.empty()?L"":ReadFile(progress_path);
        std::string detail;
        for(wchar_t c:progress) detail+=(c<=0x7f?static_cast<char>(c):'?');
        if(detail.empty()) detail="<no checkpoint recorded; process failed before peer entry point>";
        std::cerr<<"DIAGNOSTIC: standard-user peer exited with "<<exit_code<<"; "<<detail<<"\n";
    }
    return exit_code;
}

static void VerifyPathBufferGrowthContract() {
    if (GrowPathBufferCapacity(1) != 2 ||
        GrowPathBufferCapacity(MAXDWORD / 2) != (MAXDWORD / 2) * 2)
        throw std::runtime_error("path buffer growth returned an incorrect capacity");
    bool zero_capacity_rejected = false;
    try {
        (void)GrowPathBufferCapacity(0);
    } catch (const std::runtime_error&) {
        zero_capacity_rejected = true;
    }
    bool overflow_capacity_rejected = false;
    try {
        (void)GrowPathBufferCapacity(MAXDWORD / 2 + 1);
    } catch (const std::runtime_error&) {
        overflow_capacity_rejected = true;
    }
    if (!zero_capacity_rejected || !overflow_capacity_rejected)
        throw std::runtime_error("path buffer growth accepted a zero or overflowing capacity");
}

static void VerifyCleanupAttemptAggregation() {
    std::vector<std::string> failures;
    int attempted = 0;
    AttemptCleanupStep(failures, "injected first failure", [&]() {
        ++attempted;
        throw std::runtime_error("expected injected failure");
    });
    AttemptCleanupStep(failures, "injected successful step", [&]() {
        ++attempted;
    });
    AttemptCleanupStep(failures, "injected unknown failure", [&]() {
        ++attempted;
        throw 7;
    });
    if (attempted != 3 || failures.size() != 2 ||
        failures[0].find("injected first failure: expected injected failure") == std::string::npos ||
        failures[1].find("injected unknown failure: unknown exception") == std::string::npos) {
        throw std::runtime_error("cleanup fault-injection proof failed: later steps were skipped or failures were not aggregated");
    }
}

static void VerifyTrackedPathCleanupBoundary() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() /
        (L"midSundayCleanupBoundary_" + std::to_wstring(GetCurrentProcessId()) +
            L"_" + std::to_wstring(GetTickCount64()));
    const std::filesystem::path failed_fixture = root / L"injected-failure";
    const std::filesystem::path later_fixture = root / L"later-success";
    std::wstring failed_path = failed_fixture.wstring();
    std::wstring later_path = later_fixture.wstring();
    try {
        std::filesystem::create_directories(failed_fixture);
        std::filesystem::create_directories(later_fixture);

        std::vector<std::string> failures;
        AttemptTrackedPathCleanup(failures, failed_path, "injected filesystem cleanup failure",
            [](const std::wstring&, const char*) {
                throw std::runtime_error("injected remove operation failure");
            });
        AttemptTrackedPathCleanup(failures, later_path, "remove later fixture path",
            [](const std::wstring& path, const char* label) {
                RemoveTreeAndVerify(path, label);
            });

        if (failures.size() != 1 ||
            failures[0].find("injected filesystem cleanup failure: injected remove operation failure") == std::string::npos ||
            failed_path.empty() || !std::filesystem::exists(failed_path) ||
            !later_path.empty() || std::filesystem::exists(later_fixture)) {
            throw std::runtime_error("tracked-path cleanup proof failed: failed path tracking or later real filesystem cleanup was incorrect");
        }

        // The injected failure intentionally leaves one fixture behind. Remove
        // it explicitly after proving the independent later operation succeeded.
        RemoveTreeAndVerify(failed_path, "remove injected-failure fixture after proof");
        failed_path.clear();
        RemoveTreeAndVerify(root.wstring(), "remove cleanup-boundary fixture root");
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        throw;
    }
}

static void VerifyTrackedAccountCleanupBoundary() {
    std::wstring uncreated_username = L"midSundayCandidateNotCreated";
    bool uncreated_account = false;
    std::wstring failed_username = L"midSundayInjectedAccountFailure";
    bool failed_account_created = true;
    std::wstring successful_username = L"midSundaySyntheticAccountSuccess";
    bool successful_account_created = true;
    std::vector<std::string> failures;
    bool uncreated_cleanup_ran = false;
    bool later_cleanup_ran = false;

    AttemptTrackedCreatedAccountCleanup(failures, uncreated_username, uncreated_account,
        "candidate account was never created", [&](const std::wstring&, const char*) {
            uncreated_cleanup_ran = true;
        });
    AttemptTrackedCreatedAccountCleanup(failures, failed_username, failed_account_created,
        "injected account cleanup failure", [](const std::wstring&, const char*) {
            throw std::runtime_error("injected account removal failure");
        });
    AttemptTrackedCreatedAccountCleanup(failures, successful_username, successful_account_created,
        "synthetic account cleanup success", [&](const std::wstring& username, const char*) {
            if (username != L"midSundaySyntheticAccountSuccess")
                throw std::runtime_error("synthetic account name changed before cleanup");
            later_cleanup_ran = true;
        });

    if (failures.size() != 1 ||
        failures[0].find("injected account cleanup failure: injected account removal failure") == std::string::npos ||
        uncreated_username != L"midSundayCandidateNotCreated" || uncreated_account || uncreated_cleanup_ran ||
        failed_username != L"midSundayInjectedAccountFailure" || !failed_account_created ||
        !successful_username.empty() || successful_account_created || !later_cleanup_ran) {
        throw std::runtime_error("tracked-account cleanup proof failed: creation ownership, failed-identity retention, or later cleanup was incorrect");
    }
}

static void VerifyTrackedServiceHandleCleanupBoundary() {
    SC_HANDLE failed_handle = reinterpret_cast<SC_HANDLE>(static_cast<ULONG_PTR>(1));
    SC_HANDLE successful_handle = reinterpret_cast<SC_HANDLE>(static_cast<ULONG_PTR>(2));
    const SC_HANDLE failed_sentinel = failed_handle;
    const SC_HANDLE successful_sentinel = successful_handle;
    std::vector<std::string> failures;
    bool later_close_ran = false;

    AttemptTrackedHandleCleanup(failures, failed_handle, "injected service-handle close failure",
        [&](SC_HANDLE handle, const char*) {
            if (handle != failed_sentinel)
                throw std::runtime_error("synthetic failed handle changed before close");
            throw std::runtime_error("injected close failure");
        });
    AttemptTrackedHandleCleanup(failures, successful_handle, "synthetic service-handle close success",
        [&](SC_HANDLE handle, const char*) {
            if (handle != successful_sentinel)
                throw std::runtime_error("synthetic successful handle changed before close");
            later_close_ran = true;
        });

    if (failures.size() != 1 ||
        failures[0].find("injected service-handle close failure: injected close failure") == std::string::npos ||
        failed_handle != failed_sentinel || successful_handle != nullptr || !later_close_ran) {
        throw std::runtime_error("tracked-handle cleanup proof failed: failed handle was cleared or later close did not complete");
    }
}
static void VerifyTrackedProcessHandleCleanupBoundary() {
    HANDLE failed_handle = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(3));
    HANDLE successful_handle = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(4));
    const HANDLE failed_sentinel = failed_handle;
    const HANDLE successful_sentinel = successful_handle;
    std::vector<std::string> failures;
    bool later_close_ran = false;

    AttemptTrackedHandleCleanup(failures, failed_handle, "injected process-handle close failure",
        [&](HANDLE handle, const char*) {
            if (handle != failed_sentinel)
                throw std::runtime_error("synthetic failed process handle changed before close");
            throw std::runtime_error("injected process-handle close failure");
        });
    AttemptTrackedHandleCleanup(failures, successful_handle, "synthetic process-handle close success",
        [&](HANDLE handle, const char*) {
            if (handle != successful_sentinel)
                throw std::runtime_error("synthetic successful process handle changed before close");
            later_close_ran = true;
        });

    if (failures.size() != 1 ||
        failures[0].find("injected process-handle close failure: injected process-handle close failure") == std::string::npos ||
        failed_handle != failed_sentinel || successful_handle != nullptr || !later_close_ran) {
        throw std::runtime_error("tracked-process-handle cleanup proof failed: failed handle was cleared or later close did not complete");
    }
}
static void RunNetApiBufferOwnershipSelfTest() {
    {
        ScopedNetApiBuffer buffer;
        const NET_API_STATUS allocated = NetApiBufferAllocate(32, reinterpret_cast<LPVOID*>(&buffer.value));
        if (allocated != NERR_Success)
            throw std::runtime_error("NetApiBufferAllocate(explicit-close self-test) failed with NetAPI status " + std::to_string(allocated));
        for (DWORD i = 0; i < 32; ++i) buffer.value[i] = static_cast<BYTE>(i);
        buffer.CloseChecked("NetApiBufferFree(explicit-close self-test)");
        if (buffer.value != nullptr)
            throw std::runtime_error("NetAPI buffer owner retained a pointer after checked closure");
    }
    bool exception_observed = false;
    try {
        ScopedNetApiBuffer buffer;
        const NET_API_STATUS allocated = NetApiBufferAllocate(32, reinterpret_cast<LPVOID*>(&buffer.value));
        if (allocated != NERR_Success)
            throw std::runtime_error("NetApiBufferAllocate(exception-cleanup self-test) failed with NetAPI status " + std::to_string(allocated));
        for (DWORD i = 0; i < 32; ++i) buffer.value[i] = static_cast<BYTE>(0xA5);
        throw std::runtime_error("intentional NetAPI buffer scope-unwind test");
    } catch (const std::runtime_error& error) {
        exception_observed = std::string(error.what()) == "intentional NetAPI buffer scope-unwind test";
        if (!exception_observed) throw;
    }
    if (!exception_observed)
        throw std::runtime_error("NetAPI buffer exception-cleanup self-test did not observe its injected exception");
}
static void RunServiceStopEventLifecycleSelfTest() {
    ServiceStopEvent event;
    if (!event.Signal())
        throw std::runtime_error("service stop-event early-signal self-test could not record STOP");
    if (!event.Create())
        throw std::runtime_error("service stop-event self-test could not create its event");
    if (event.Wait(0) != WAIT_OBJECT_0)
        throw std::runtime_error("service stop-event self-test lost a STOP received before event creation");
    event.CloseChecked("CloseHandle(service stop-event self-test)");
}
static void FinalizeDisposableResources(ServiceCleanup& cleanup) {
    std::vector<std::string> failures;

    AttemptTrackedHandleCleanup(failures, cleanup.crash_process, "close crash-probe process handle",
        [](HANDLE handle, const char*) {
            Check(CloseHandle(handle), "CloseHandle(final crash-probe process)");
        });

    if (cleanup.system_broker_service) {
        AttemptCleanupStep(failures, "terminate disposable LocalSystem AppContainer broker during cleanup", [&]() {
            SERVICE_STATUS_PROCESS process_status{};
            DWORD needed = 0;
            Check(QueryServiceStatusEx(cleanup.system_broker_service, SC_STATUS_PROCESS_INFO,
                reinterpret_cast<BYTE*>(&process_status), sizeof(process_status), &needed),
                "QueryServiceStatusEx(final LocalSystem broker)");
            const bool broker_already_stopped =
                process_status.dwCurrentState == SERVICE_STOPPED;
            if (!broker_already_stopped) {
            if (process_status.dwServiceType != SERVICE_WIN32_OWN_PROCESS ||
                process_status.dwProcessId == 0)
                throw std::runtime_error("SCM did not identify an own-process disposable LocalSystem broker for cleanup");

            ScopedFileHandle process;
            process.value = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE |
                PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_status.dwProcessId);
            Check(process.value != nullptr, "OpenProcess(final SCM-identified LocalSystem broker)");
            std::wstring image_path(32768, L'\0');
            DWORD image_length = static_cast<DWORD>(image_path.size());
            Check(QueryFullProcessImageNameW(process.value, 0, image_path.data(), &image_length),
                "QueryFullProcessImageNameW(final LocalSystem broker)");
            image_path.resize(image_length);
            if (_wcsicmp(image_path.c_str(), cleanup.system_broker_executable.c_str()) != 0)
                throw std::runtime_error("SCM cleanup PID does not identify the disposable SYSTEM broker executable");

            DWORD exit_code = 0;
            Check(GetExitCodeProcess(process.value, &exit_code),
                "GetExitCodeProcess(final LocalSystem broker)");
            if (exit_code == STILL_ACTIVE) {
                Check(TerminateProcess(process.value, ERROR_PROCESS_ABORTED),
                    "TerminateProcess(final disposable LocalSystem broker cleanup)");
            }
            if (WaitForSingleObject(process.value, 5000) != WAIT_OBJECT_0)
                throw std::runtime_error("disposable LocalSystem broker did not exit during bounded cleanup");

            bool stopped = false;
            for (int attempt = 0; attempt < 100; ++attempt) {
                needed = 0;
                Check(QueryServiceStatusEx(cleanup.system_broker_service, SC_STATUS_PROCESS_INFO,
                    reinterpret_cast<BYTE*>(&process_status), sizeof(process_status), &needed),
                    "QueryServiceStatusEx(wait final LocalSystem broker)");
                if (process_status.dwCurrentState == SERVICE_STOPPED) { stopped = true; break; }
                Sleep(100);
            }
            if (!stopped)
                throw std::runtime_error("SCM did not confirm disposable LocalSystem broker STOPPED during cleanup");
            }

            // Release the waiting LocalService fixture even when the broker
            // test aborts before its normal result handoff. Its report decides
            // whether it follows the success or failure cleanup path.
            const std::wstring broker_result_path =
                cleanup.staging_root + L"\\appcontainer-broker-result.txt";
            SetLastError(ERROR_SUCCESS);
            const DWORD result_marker_attributes = GetFileAttributesW(broker_result_path.c_str());
            if (result_marker_attributes == INVALID_FILE_ATTRIBUTES) {
                const DWORD result_marker_error = GetLastError();
                if (result_marker_error == ERROR_FILE_NOT_FOUND) {
                    WriteBrokerMarker(broker_result_path);
                } else if (result_marker_error != ERROR_PATH_NOT_FOUND) {
                    throw std::runtime_error("cannot inspect broker result marker during cleanup;win32=" +
                        std::to_string(result_marker_error));
                }
            } else if (result_marker_attributes & FILE_ATTRIBUTE_DIRECTORY) {
                throw std::runtime_error("broker result marker path unexpectedly names a directory");
            }
        });
        AttemptCleanupStep(failures, "delete disposable LocalSystem AppContainer broker", [&]() {
            if (!DeleteService(cleanup.system_broker_service)) {
                const DWORD error = GetLastError();
                if (error != ERROR_SERVICE_MARKED_FOR_DELETE)
                    throw std::runtime_error("DeleteService(LocalSystem broker) failed with Win32 error " +
                        std::to_string(error));
            }
        });
        AttemptTrackedHandleCleanup(failures, cleanup.system_broker_service,
            "close disposable LocalSystem AppContainer broker handle",
            [](SC_HANDLE handle, const char*) {
                Check(CloseServiceHandle(handle), "CloseServiceHandle(final LocalSystem broker)");
            });
    }

    if (cleanup.service) {
        AttemptCleanupStep(failures, "stop disposable service", [&]() {
            SERVICE_STATUS_PROCESS process_status{};
            DWORD needed = 0;
            Check(QueryServiceStatusEx(cleanup.service, SC_STATUS_PROCESS_INFO,
                reinterpret_cast<BYTE*>(&process_status), sizeof(process_status), &needed),
                "QueryServiceStatusEx(final cleanup)");
            if (process_status.dwCurrentState == SERVICE_STOPPED) return;

            // A service that never completed startup does not accept STOP.
            // This is a disposable CI fixture, so terminate only its SCM-
            // reported own-process PID, then wait for SCM to confirm STOPPED
            // before attempting LocalService station-DACL recovery.
            if (process_status.dwCurrentState == SERVICE_START_PENDING) {
                if (process_status.dwProcessId == 0)
                    throw std::runtime_error("START_PENDING disposable service has no process ID for bounded cleanup");
                ScopedFileHandle process;
                process.value = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE,
                    FALSE, process_status.dwProcessId);
                Check(process.value != INVALID_HANDLE_VALUE,
                    "OpenProcess(stuck disposable service cleanup)");
                if (!TerminateProcess(process.value, 0xE2)) {
                    const DWORD error = GetLastError();
                    if (WaitForSingleObject(process.value, 0) != WAIT_OBJECT_0)
                        throw std::runtime_error("TerminateProcess(stuck disposable service) failed with Win32 error " +
                            std::to_string(error));
                }
                const DWORD process_wait = WaitForSingleObject(process.value, 10000);
                if (process_wait != WAIT_OBJECT_0)
                    throw std::runtime_error("stuck disposable service process did not exit within ten seconds");
                process.CloseChecked("CloseHandle(stuck disposable service process)");
                bool stopped_after_termination = false;
                for (int attempt = 0; attempt < 100; ++attempt) {
                    Check(QueryServiceStatusEx(cleanup.service, SC_STATUS_PROCESS_INFO,
                        reinterpret_cast<BYTE*>(&process_status), sizeof(process_status), &needed),
                        "QueryServiceStatusEx(wait after stuck-service termination)");
                    if (process_status.dwCurrentState == SERVICE_STOPPED) {
                        stopped_after_termination = true;
                        break;
                    }
                    Sleep(100);
                }
                if (!stopped_after_termination)
                    throw std::runtime_error("SCM did not confirm STOPPED after terminating the stuck disposable service");
                return;
            }

            SERVICE_STATUS status{};
            Check(ControlService(cleanup.service, SERVICE_CONTROL_STOP, &status),
                "ControlService(final cleanup)");
            bool stopped = false;
            for (int i = 0; i < 100; ++i) {
                Check(QueryServiceStatus(cleanup.service, &status), "QueryServiceStatus(final stop wait)");
                if (status.dwCurrentState == SERVICE_STOPPED) { stopped = true; break; }
                Sleep(100);
            }
            if (!stopped) throw std::runtime_error("service did not stop within ten seconds");
        });

        // Recover the shared station DACL even if the restricted service
        // failed before constructing its normal RAII restore guard.
        AttemptCleanupStep(failures, "restore original Session 0 station DACL", [&]() {
            const std::wstring saved_descriptor = cleanup.report + L".station-dacl.bin";
            std::error_code exists_error;
            const bool descriptor_exists = std::filesystem::exists(saved_descriptor, exists_error);
            if (exists_error)
                throw std::runtime_error("cannot inspect saved station descriptor: " + exists_error.message());
            if (!descriptor_exists) return;
            SERVICE_SID_INFO no_service_sid{};
            no_service_sid.dwServiceSidType = SERVICE_SID_TYPE_NONE;
            Check(ChangeServiceConfig2W(cleanup.service, SERVICE_CONFIG_SERVICE_SID_INFO, &no_service_sid),
                "ChangeServiceConfig2W(disable service SID for station recovery)");
            // The LocalService account owns the station being recovered;
            // keep recovery in that same logon context rather than switching
            // back to LocalSystem, which is denied WRITE_DAC on this object.
            Check(ChangeServiceConfigW(cleanup.service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
                SERVICE_NO_CHANGE, nullptr, nullptr, nullptr, nullptr,
                L"NT AUTHORITY\\LocalService", nullptr, nullptr),
                "ChangeServiceConfigW(LocalService station recovery account)");
            const std::wstring recovery_binary = Quote(cleanup.executable) + L" --service " +
                Quote(cleanup.service_name) + L" " + Quote(cleanup.report) + L" " +
                Quote(L"") + L" " + Quote(L"") + L" " + Quote(L"") + L" --restore-station-dacl";
            Check(ChangeServiceConfigW(cleanup.service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
                SERVICE_NO_CHANGE, recovery_binary.c_str(), nullptr, nullptr, nullptr,
                nullptr, nullptr, nullptr), "ChangeServiceConfigW(station-DACL recovery)");
            Check(StartServiceW(cleanup.service, 0, nullptr), "StartServiceW(station-DACL recovery)");
            bool restored = false;
            for (int attempt = 0; attempt < 150; ++attempt) {
                const std::wstring report = ReadFile(cleanup.report);
                if (report.find(L"station-dacl=restored-by-cleanup") != std::wstring::npos) {
                    restored = true;
                    break;
                }
                SERVICE_STATUS status{};
                Check(QueryServiceStatus(cleanup.service, &status),
                    "QueryServiceStatus(station-DACL recovery)");
                if (status.dwCurrentState == SERVICE_STOPPED) break;
                Sleep(100);
            }
            if (!restored) {
                const std::wstring report = ReadFile(cleanup.report);
                std::string details = "station-DACL recovery service did not confirm restoration; report=";
                for (wchar_t ch : report)
                    details.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
                throw std::runtime_error(details);
            }
            SERVICE_STATUS status{};
            for (int attempt = 0; attempt < 100; ++attempt) {
                Check(QueryServiceStatus(cleanup.service, &status),
                    "QueryServiceStatus(wait for station-DACL recovery stop)");
                if (status.dwCurrentState == SERVICE_STOPPED) break;
                Sleep(50);
            }
            if (status.dwCurrentState != SERVICE_STOPPED)
                throw std::runtime_error("station-DACL recovery service did not stop");
        });
        AttemptCleanupStep(failures, "delete disposable service", [&]() {
            if (!DeleteService(cleanup.service)) {
                const DWORD error = GetLastError();
                if (error != ERROR_SERVICE_MARKED_FOR_DELETE)
                    throw std::runtime_error("DeleteService failed with Win32 error " + std::to_string(error));
            }
        });
        AttemptTrackedHandleCleanup(failures, cleanup.service, "close disposable service handle",
            [](SC_HANDLE handle, const char*) {
                Check(CloseServiceHandle(handle), "CloseServiceHandle(final service)");
            });
    }

    if (cleanup.manager && !cleanup.service_name.empty()) {
        AttemptCleanupStep(failures, "verify SCM service deletion", [&]() {
            bool deleted = false;
            for (int i = 0; i < 100; ++i) {
                SetLastError(ERROR_SUCCESS);
                ScopedServiceHandle remaining;
                remaining.value = OpenServiceW(cleanup.manager, cleanup.service_name.c_str(), SERVICE_QUERY_STATUS);
                if (remaining.value) {
                    // SCM may briefly allow a fresh query handle while it
                    // propagates the delete-pending state. Close that handle
                    // and keep polling; a leaked handle still causes the
                    // bounded verification below to fail.
                    remaining.CloseChecked("CloseServiceHandle(service deletion poll)");
                    Sleep(100);
                    continue;
                }
                const DWORD error = GetLastError();
                if (error == ERROR_SERVICE_DOES_NOT_EXIST) { deleted = true; break; }
                if (error != ERROR_SERVICE_MARKED_FOR_DELETE)
                    throw std::runtime_error("OpenServiceW returned Win32 error " + std::to_string(error));
                Sleep(100);
            }
            if (!deleted) throw std::runtime_error("SCM did not confirm service deletion within ten seconds");
            cleanup.service_name.clear();
        });
    }
    if (cleanup.manager) {
        AttemptTrackedHandleCleanup(failures, cleanup.manager, "close SCM manager handle",
            [](SC_HANDLE handle, const char*) {
                Check(CloseServiceHandle(handle), "CloseServiceHandle(final manager)");
            });
    }

    auto delete_account = [&](std::wstring& username, bool& account_created, const char* label) {
        AttemptTrackedCreatedAccountCleanup(failures, username, account_created, label,
            [](const std::wstring& account_name, const char*) {
                const NET_API_STATUS status = NetUserDel(nullptr, account_name.c_str());
                if (status != NERR_Success && status != NERR_UserNotFound)
                    throw std::runtime_error("NetUserDel returned status " + std::to_string(status));
                ScopedNetApiBuffer info;
                const NET_API_STATUS verify = NetUserGetInfo(nullptr, account_name.c_str(), 0, &info.value);
                if (verify == NERR_Success) {
                    info.CloseChecked("NetApiBufferFree(account verification)");
                    throw std::runtime_error("account still exists after deletion");
                }
                if (verify != NERR_UserNotFound)
                    throw std::runtime_error("NetUserGetInfo verification returned " + std::to_string(verify));
            });
    };
    delete_account(cleanup.peer_username, cleanup.peer_account_created, "delete intended disposable account");
    delete_account(cleanup.unrelated_username, cleanup.unrelated_account_created, "delete unrelated disposable account");
    // Credentials are no longer needed once account cleanup has been attempted.
    SecureClear(cleanup.peer_password);
    SecureClear(cleanup.unrelated_password);

    auto remove_path = [&](std::wstring& path, const char* label) {
        AttemptTrackedPathCleanup(failures, path, label,
            [](const std::wstring& candidate, const char* cleanup_label) {
                RemoveTreeAndVerify(candidate, cleanup_label);
            });
    };
    remove_path(cleanup.staging_root, "remove staging root");
    remove_path(cleanup.staging_parent, "remove staging parent");
    remove_path(cleanup.peer_fixture, "remove peer fixture");
    remove_path(cleanup.peer_progress, "remove peer progress file");
    remove_path(cleanup.pipe_progress, "remove initial pipe progress file");
    remove_path(cleanup.unrelated_progress, "remove unrelated progress file");
    remove_path(cleanup.disconnect_progress, "remove disconnect progress file");
    remove_path(cleanup.malformed_progress, "remove malformed progress file");
    remove_path(cleanup.same_sid_progress, "remove same-SID progress file");
    remove_path(cleanup.report + L".handshake-client", "remove handshake client report file");
    remove_path(cleanup.report, "remove service report file");
    remove_path(cleanup.report_directory, "remove service report directory");

    if (!failures.empty()) {
        std::ostringstream message;
        message << "one or more disposable-resource cleanup steps failed";
        for (const auto& failure : failures) message << " | " << failure;
        throw std::runtime_error(message.str());
    }
}

static void VerifyPrivateAppContainerStagingDeniedForSameUser(const std::wstring& root,
    const std::wstring& marker) {
    ScopedTokenHandle process_token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &process_token.value),
        "OpenProcessToken(same-user private-staging check)");
    const std::wstring expected_user = TokenUserSid(process_token.value);
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    ScopedSidAllocation administrators_sid;
    Check(AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
        DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &administrators_sid.value),
        "AllocateAndInitializeSid(same-user Administrators)");
    SID_AND_ATTRIBUTES disabled_group{};
    disabled_group.Sid = administrators_sid.value;
    disabled_group.Attributes = 0;
    ScopedTokenHandle restricted_primary;
    Check(CreateRestrictedToken(process_token.value, DISABLE_MAX_PRIVILEGE,
        1, &disabled_group, 0, nullptr, 0, nullptr, &restricted_primary.value),
        "CreateRestrictedToken(same-user standard access check)");
    ScopedTokenHandle restricted_impersonation;
    Check(DuplicateTokenEx(restricted_primary.value, TOKEN_QUERY | TOKEN_IMPERSONATE,
        nullptr, SecurityImpersonation, TokenImpersonation, &restricted_impersonation.value),
        "DuplicateTokenEx(same-user standard access check)");
    if (_wcsicmp(TokenUserSid(restricted_impersonation.value).c_str(), expected_user.c_str()) != 0)
        throw std::runtime_error("restricted access-check token changed the interactive user SID");
    const DWORD administrators_attributes =
        TokenGroupAttributesForSid(restricted_impersonation.value, L"S-1-5-32-544");
    if ((administrators_attributes & SE_GROUP_ENABLED) != 0 ||
        (administrators_attributes & SE_GROUP_USE_FOR_DENY_ONLY) == 0)
        throw std::runtime_error("restricted same-user access-check token did not mark Administrators deny-only");
    Check(SetThreadToken(nullptr, restricted_impersonation.value),
        "SetThreadToken(same-user standard access check)");
    struct RevertImpersonation { ~RevertImpersonation() { RevertToSelf(); } } revert;

    SetLastError(ERROR_SUCCESS);
    ScopedFileHandle marker_read;
    marker_read.value = CreateFileW(marker.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker_read.value != INVALID_HANDLE_VALUE)
        throw std::runtime_error("same-user standard token unexpectedly read private AppContainer marker; " + DescribeDirectoryAcl(root));
    const DWORD read_error = GetLastError();
    if (read_error != ERROR_ACCESS_DENIED)
        throw std::runtime_error("same-user private AppContainer marker read returned Win32 error " +
            std::to_string(read_error) + "; " + DescribeDirectoryAcl(root));

    SetLastError(ERROR_SUCCESS);
    WIN32_FIND_DATAW find_data{};
    ScopedFindHandle listing;
    listing.value = FindFirstFileW((root + L"\\*").c_str(), &find_data);
    if (listing.value != INVALID_HANDLE_VALUE)
        throw std::runtime_error("same-user standard token unexpectedly enumerated private AppContainer staging; " + DescribeDirectoryAcl(root));
    const DWORD list_error = GetLastError();
    if (list_error != ERROR_ACCESS_DENIED)
        throw std::runtime_error("same-user private AppContainer enumeration returned Win32 error " +
            std::to_string(list_error) + "; " + DescribeDirectoryAcl(root));

    SetLastError(ERROR_SUCCESS);
    ScopedFileHandle marker_write;
    marker_write.value = CreateFileW((root + L"\\same-user-write.bin").c_str(), GENERIC_WRITE,
        0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker_write.value != INVALID_HANDLE_VALUE)
        throw std::runtime_error("same-user standard token unexpectedly wrote private AppContainer staging; " + DescribeDirectoryAcl(root));
    const DWORD write_error = GetLastError();
    if (write_error != ERROR_ACCESS_DENIED)
        throw std::runtime_error("same-user private AppContainer write returned Win32 error " +
            std::to_string(write_error) + "; " + DescribeDirectoryAcl(root));
}

static int RunSameUserPrivateStagingChild(const std::wstring& root,
    const std::wstring& marker, const std::wstring& parent,
    const std::wstring& report_path) {
    // Bit flags report access unexpectedly granted to an ordinary process
    // running under the same interactive user token. This is not a restricted
    // token test: Administrators membership and privileges remain unchanged.
    int unexpected_access = 0;
    DWORD read_error = ERROR_SUCCESS;
    DWORD list_error = ERROR_SUCCESS;
    DWORD write_error = ERROR_SUCCESS;
    DWORD marker_delete_error = ERROR_SUCCESS;
    DWORD parent_delete_child_error = ERROR_SUCCESS;
    SetLastError(ERROR_SUCCESS);
    ScopedFileHandle marker_read;
    marker_read.value = CreateFileW(marker.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker_read.value != INVALID_HANDLE_VALUE) unexpected_access |= 1;
    else {
        read_error = GetLastError();
        if (read_error != ERROR_ACCESS_DENIED) unexpected_access |= 32;
    }

    WIN32_FIND_DATAW find_data{};
    ScopedFindHandle listing;
    listing.value = FindFirstFileW((root + L"\\*").c_str(), &find_data);
    if (listing.value != INVALID_HANDLE_VALUE) unexpected_access |= 2;
    else {
        list_error = GetLastError();
        if (list_error != ERROR_ACCESS_DENIED) unexpected_access |= 64;
    }

    ScopedFileHandle marker_write;
    marker_write.value = CreateFileW((root + L"\\same-user-write-probe.bin").c_str(),
        GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (marker_write.value != INVALID_HANDLE_VALUE) {
        unexpected_access |= 4;
        marker_write.CloseChecked("CloseHandle(unexpected same-user staging write)");
        DeleteFileW((root + L"\\same-user-write-probe.bin").c_str());
    } else {
        write_error = GetLastError();
        if (write_error != ERROR_ACCESS_DENIED) unexpected_access |= 128;
    }

    ScopedFileHandle marker_delete;
    marker_delete.value = CreateFileW(marker.c_str(), DELETE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker_delete.value != INVALID_HANDLE_VALUE) unexpected_access |= 8;
    else {
        marker_delete_error = GetLastError();
        if (marker_delete_error != ERROR_ACCESS_DENIED) unexpected_access |= 256;
    }

    // The immediate parent may independently grant FILE_DELETE_CHILD. Report
    // that authority separately: it can permit rename/delete of the protected
    // child directory even when the child's own DACL denies direct access.
    DWORD parent_attributes = GetFileAttributesW(parent.c_str());
    DWORD full_path_length = GetFullPathNameW(parent.c_str(), 0, nullptr, nullptr);
    std::vector<wchar_t> full_parent_path(full_path_length ? full_path_length : 1);
    DWORD full_path_written = full_path_length
        ? GetFullPathNameW(parent.c_str(), full_path_length, full_parent_path.data(), nullptr)
        : 0;
    {
        std::wofstream diagnostic(std::filesystem::path(report_path), std::ios::app);
        if (diagnostic) {
            diagnostic << L"same-user-child-parent-path;length=" << parent.size()
                << L";attributes=" << parent_attributes
                << L";full-path-length=" << full_path_length
                << L";full-path-written=" << full_path_written
                << L";parent=" << parent
                << L";full-parent=" << (full_path_written ? full_parent_path.data() : L"<unavailable>")
                << L"\n";
            diagnostic.flush();
        }
    }
    ScopedFileHandle parent_delete_child;
    parent_delete_child.value = CreateFileW(parent.c_str(), FILE_DELETE_CHILD,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (parent_delete_child.value != INVALID_HANDLE_VALUE) unexpected_access |= 16;
    else {
        parent_delete_child_error = GetLastError();
        // The parent directory is beneath a protected ancestor. When that
        // ancestor denies traversal, Windows may report PATH_NOT_FOUND rather
        // than ACCESS_DENIED for the final component. The harness verifies
        // that the parent exists before launching this ordinary same-user
        // child, so this result means the child cannot reach the parent at all.
        if (parent_delete_child_error != ERROR_ACCESS_DENIED &&
            parent_delete_child_error != ERROR_PATH_NOT_FOUND)
            unexpected_access |= 512;
    }

    // The child stdout handles are not inherited by CreateProcessW, so
    // return the exact parent-open Win32 result in the upper 16 bits. Keep
    // access-result flags in the low bits so the parent retains strict checks.
    std::wcout << L"RESTORE-SAME-USER-CHILD-ERRORS: read=" << read_error
        << L";enumerate=" << list_error << L";create=" << write_error
        << L";marker-delete=" << marker_delete_error
        << L";parent-delete-child=" << parent_delete_child_error
        << L";unexpected-mask=0x" << std::hex << unexpected_access
        << std::dec << std::endl;
    return unexpected_access | ((parent_delete_child_error & 0xffff) << 10);
}

static void VerifyPrivateAppContainerStagingDeniedForSameUserProcess(
    const std::wstring& executable, const std::wstring& root,
    const std::wstring& marker, const std::wstring& parent,
    const std::wstring& report_path) {
    // Launch a distinct ordinary process under the current interactive user.
    // This hosted-runner-safe check proves same-user process isolation; it does
    // not claim that the child has Administrators disabled or privileges removed.
    const DWORD parent_attributes = GetFileAttributesW(parent.c_str());
    if (parent_attributes == INVALID_FILE_ATTRIBUTES ||
        (parent_attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        throw std::runtime_error("same-user staging parent is not an existing directory in the trusted harness;win32=" +
            std::to_string(GetLastError()));
    ScopedTokenHandle process_token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY,
        &process_token.value), "OpenProcessToken(separate same-user staging probe)");
    const std::wstring expected_user = TokenUserSid(process_token.value);

    const std::wstring command = Quote(executable) +
        L" --same-user-private-staging-child " + Quote(root) + L" " +
        Quote(marker) + L" " + Quote(parent) + L" " + Quote(report_path);
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION information{};
    SetLastError(ERROR_SUCCESS);
    const BOOL child_created = CreateProcessW(executable.c_str(),
        mutable_command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, nullptr, &startup, &information);
    const DWORD child_create_error = child_created ? ERROR_SUCCESS : GetLastError();
    if (!child_created)
        throw std::runtime_error("CreateProcessW(separate same-user private-staging probe) failed with Win32 error " +
            std::to_string(child_create_error));

    ScopedFileHandle child_process;
    child_process.value = information.hProcess;
    ScopedFileHandle child_thread;
    child_thread.value = information.hThread;
    const DWORD wait = WaitForSingleObject(child_process.value, 10000);
    if (wait != WAIT_OBJECT_0) {
        TerminateProcess(child_process.value, ERROR_TIMEOUT);
        WaitForSingleObject(child_process.value, 5000);
        throw std::runtime_error("separate same-user private-staging probe timed out");
    }
    const std::wstring child_report = ReadFile(report_path);
    const std::wstring path_marker = L"same-user-child-parent-path;";
    const size_t path_marker_position = child_report.rfind(path_marker);
    if (path_marker_position != std::wstring::npos) {
        const size_t path_marker_end = child_report.find(L'\n', path_marker_position);
        std::wcout << L"RESTORE-SAME-USER-CHILD-PATH: "
            << child_report.substr(path_marker_position,
                path_marker_end == std::wstring::npos ? std::wstring::npos : path_marker_end - path_marker_position)
            << std::endl;
    }
    DWORD result = 0;
    Check(GetExitCodeProcess(child_process.value, &result),
        "GetExitCodeProcess(separate same-user private-staging probe)");
    const DWORD expected_denial_mask = 1 | 2 | 4 | 8;
    std::wcout << L"RESTORE-SAME-USER-SEPARATE-PROCESS: same-user-sid=verified;"
        << L"token=current-user;read=" << ((result & 1) ? L"allowed" : L"denied")
        << L";enumerate=" << ((result & 2) ? L"allowed" : L"denied")
        << L";create=" << ((result & 4) ? L"allowed" : L"denied")
        << L";marker-delete=" << ((result & 8) ? L"allowed" : L"denied")
        << L";parent-delete-child=" << ((result & 16) ? L"allowed" :
            ((((result >> 10) & 0xffff) == ERROR_PATH_NOT_FOUND)
                ? L"ancestor-unreachable" : L"access-denied"))
        << L";unexpected-win32-mask=0x" << std::hex << (result & (32 | 64 | 128 | 256 | 512))
        << std::dec << L";parent-delete-child-win32=" << ((result >> 10) & 0xffff)
        << std::endl;
    if ((result & expected_denial_mask) != 0)
        throw std::runtime_error("separate same-user process accessed protected AppContainer staging contents; " +
            DescribeDirectoryAcl(root));
    if ((result & (32 | 64 | 128 | 256 | 512)) != 0)
        throw std::runtime_error("separate same-user staging probe encountered an unexpected Win32 access result");
    if ((result & 16) != 0)
        std::wcout << L"RESTORE-STAGING-BOUNDARY-WARNING: the same-user process can obtain "
            << L"FILE_DELETE_CHILD on the staging parent; the child directory is not protected "
            << L"against parent-authorized rename/delete." << std::endl;
    child_process.CloseChecked("CloseHandle(separate same-user staging process)");
    child_thread.CloseChecked("CloseHandle(separate same-user staging thread)");
}

static void WriteBrokerMarker(const std::wstring& path) {
    ScopedFileHandle marker;
    marker.value = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(marker.value != INVALID_HANDLE_VALUE, "CreateFileW(harness broker marker)");
    const char contents[] = "complete";
    DWORD written = 0;
    Check(WriteFile(marker.value, contents, static_cast<DWORD>(sizeof(contents) - 1),
        &written, nullptr), "WriteFile(harness broker marker)");
    if (written != sizeof(contents) - 1)
        throw std::runtime_error("harness broker marker was partially written");
    marker.CloseChecked("CloseHandle(harness broker marker)");
}

static bool RunSystemBrokerAppContainerProbe(ServiceCleanup& cleanup,
        const std::wstring& package_sid, const std::wstring& service_sid,
        const std::wstring& staging_root, const std::wstring& desktop_path,
        const std::wstring& worker_path, const std::wstring& bootstrap_token_service_name) {
    cleanup.system_broker_service_name = L"midSundayRestoreSystemBroker_" +
        std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());
    const std::wstring marker_path = staging_root + L"\\appcontainer-private\\worker-marker.bin";
    const std::wstring fixture_path = staging_root + L"\\appcontainer-fixture.exe";
    const std::wstring broker_command = Quote(cleanup.system_broker_executable) + L" --service " +
        Quote(cleanup.system_broker_service_name) + L" " + Quote(cleanup.report) + L" " +
        Quote(package_sid) + L" " + Quote(service_sid) + L" " + Quote(fixture_path) + L" " +
        Quote(staging_root) + L" " + Quote(marker_path) + L" " + Quote(desktop_path) + L" " +
        Quote(cleanup.service_name) + L" " + Quote(worker_path) + L" " +
        Quote(bootstrap_token_service_name);
    cleanup.system_broker_service = CreateServiceW(cleanup.manager,
        cleanup.system_broker_service_name.c_str(), cleanup.system_broker_service_name.c_str(),
        SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE | READ_CONTROL | WRITE_DAC,
        SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
        broker_command.c_str(), nullptr, nullptr, nullptr, L"LocalSystem", nullptr);
    Check(cleanup.system_broker_service != nullptr, "CreateServiceW(LocalSystem AppContainer broker)");
    ApplyAndVerifyServiceObjectDacl(cleanup.system_broker_service);
    Check(StartServiceW(cleanup.system_broker_service, 0, nullptr),
        "StartServiceW(LocalSystem AppContainer broker)");

    // Wait for the broker to publish an independently verifiable live-worker
    // boundary. Do not accept a normal service exit as the owner-crash proof.
    const std::wstring ready_prefix = L"system-broker-rust-worker-owner-crash-ready=";
    std::wstring report;
    std::wstring ready_line;
    SERVICE_STATUS_PROCESS broker_status{};
    bool ready = false;
    for (int attempt = 0; attempt < 300; ++attempt) {
        report = ReadFile(cleanup.report);
        const size_t ready_position = report.find(ready_prefix);
        DWORD needed = 0;
        Check(QueryServiceStatusEx(cleanup.system_broker_service, SC_STATUS_PROCESS_INFO,
            reinterpret_cast<BYTE*>(&broker_status), sizeof(broker_status), &needed),
            "QueryServiceStatusEx(wait for live SYSTEM broker Worker)");
        if (ready_position != std::wstring::npos) {
            const size_t ready_end = report.find_first_of(L"\r\n", ready_position);
            ready_line = report.substr(ready_position,
                ready_end == std::wstring::npos ? std::wstring::npos : ready_end - ready_position);
            ready = true;
            break;
        }
        if (broker_status.dwCurrentState == SERVICE_STOPPED) {
            std::wcout << L"DIAGNOSTIC: SYSTEM broker stopped before publishing its live-worker owner-crash boundary; broker report follows:" << std::endl;
            std::wcout << report << std::endl;
            throw std::runtime_error("SYSTEM broker stopped before publishing its live-worker owner-crash boundary; inspect the broker report above");
        }
        Sleep(100);
    }
    if (!ready)
        throw std::runtime_error("SYSTEM broker did not publish its live-worker owner-crash boundary within 30 seconds");
    if (broker_status.dwCurrentState != SERVICE_RUNNING || broker_status.dwProcessId == 0)
        throw std::runtime_error("SCM did not report a running own-process SYSTEM broker at the owner-crash boundary");

    auto report_pid = [&](const wchar_t* key) -> DWORD {
        const size_t key_position = ready_line.find(key);
        if (key_position == std::wstring::npos)
            throw std::runtime_error("SYSTEM broker owner-crash report is missing a required PID field");
        const size_t value_start = key_position + wcslen(key);
        const size_t value_end = ready_line.find(L';', value_start);
        const std::wstring value = ready_line.substr(value_start,
            value_end == std::wstring::npos ? std::wstring::npos : value_end - value_start);
        size_t parsed = 0;
        const unsigned long parsed_value = std::stoul(value, &parsed, 10);
        if (parsed != value.size() || parsed_value == 0 || parsed_value > MAXDWORD)
            throw std::runtime_error("SYSTEM broker owner-crash report contains an invalid PID");
        return static_cast<DWORD>(parsed_value);
    };
    const DWORD reported_broker_pid = report_pid(L"broker-pid=");
    const DWORD reported_worker_pid = report_pid(L"worker-pid=");
    if (reported_broker_pid != broker_status.dwProcessId)
        throw std::runtime_error("SYSTEM broker report PID does not match the SCM-reported service process");

    ScopedFileHandle broker_process;
    broker_process.value = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE |
        PROCESS_QUERY_LIMITED_INFORMATION, FALSE, reported_broker_pid);
    Check(broker_process.value != nullptr,
        "OpenProcess(SCM-identified disposable SYSTEM broker)");
    ScopedFileHandle worker_process;
    worker_process.value = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
        FALSE, reported_worker_pid);
    Check(worker_process.value != nullptr,
        "OpenProcess(reported Rust AppContainer Worker witness)");

    auto process_image = [&](HANDLE process, const char* label) {
        std::wstring image_path(32768, L'\0');
        DWORD image_length = static_cast<DWORD>(image_path.size());
        Check(QueryFullProcessImageNameW(process, 0, image_path.data(), &image_length), label);
        image_path.resize(image_length);
        return image_path;
    };
    const std::wstring broker_image = process_image(broker_process.value,
        "QueryFullProcessImageNameW(SYSTEM broker)");
    const std::wstring worker_image = process_image(worker_process.value,
        "QueryFullProcessImageNameW(Rust AppContainer Worker)");
    if (_wcsicmp(broker_image.c_str(), cleanup.system_broker_executable.c_str()) != 0)
        throw std::runtime_error("SCM broker PID does not identify the expected disposable broker executable");
    if (_wcsicmp(worker_image.c_str(), worker_path.c_str()) != 0)
        throw std::runtime_error("reported Worker PID does not identify the staged Rust Restore Worker executable");

    DWORD broker_exit_before = 0;
    DWORD worker_exit_before = 0;
    Check(GetExitCodeProcess(broker_process.value, &broker_exit_before),
        "GetExitCodeProcess(SYSTEM broker before forced termination)");
    Check(GetExitCodeProcess(worker_process.value, &worker_exit_before),
        "GetExitCodeProcess(Rust AppContainer Worker before broker termination)");
    if (broker_exit_before != STILL_ACTIVE || worker_exit_before != STILL_ACTIVE)
        throw std::runtime_error("broker or Rust AppContainer Worker was not alive immediately before forced broker termination");

    ScopedTokenHandle worker_token;
    Check(OpenProcessToken(worker_process.value, TOKEN_QUERY, &worker_token.value),
        "OpenProcessToken(Rust AppContainer Worker owner-crash witness)");
    BOOL worker_is_appcontainer = FALSE;
    DWORD worker_token_bytes = 0;
    Check(GetTokenInformation(worker_token.value, TokenIsAppContainer,
        &worker_is_appcontainer, sizeof(worker_is_appcontainer), &worker_token_bytes),
        "GetTokenInformation(TokenIsAppContainer Rust Worker owner-crash witness)");
    if (worker_token_bytes != sizeof(worker_is_appcontainer) || !worker_is_appcontainer)
        throw std::runtime_error("independently opened Rust Worker process does not have an AppContainer token");

    std::wcout << L"DIAGNOSTIC: system-broker-rust-worker-owner-crash-observed=SCM-PID-matched=1;broker-image-verified=1;worker-image-verified=1;worker-appcontainer-token-verified=1;broker-live=1;worker-live=1" << std::endl;
    // The controller owns no Job handle and does not duplicate it. Terminating
    // only the SCM-identified broker must close the broker's final Job handle.
    Check(TerminateProcess(broker_process.value, ERROR_PROCESS_ABORTED),
        "TerminateProcess(disposable SYSTEM broker Rust Worker owner-crash test)");
    const DWORD broker_wait = WaitForSingleObject(broker_process.value, 5000);
    if (broker_wait != WAIT_OBJECT_0)
        throw std::runtime_error("disposable SYSTEM broker did not terminate within five seconds;wait=" +
            std::to_string(broker_wait));

    bool broker_service_stopped = false;
    for (int attempt = 0; attempt < 100; ++attempt) {
        DWORD status_bytes = 0;
        Check(QueryServiceStatusEx(cleanup.system_broker_service, SC_STATUS_PROCESS_INFO,
            reinterpret_cast<BYTE*>(&broker_status), sizeof(broker_status), &status_bytes),
            "QueryServiceStatusEx(wait after forced SYSTEM broker termination)");
        if (broker_status.dwCurrentState == SERVICE_STOPPED) {
            broker_service_stopped = true;
            break;
        }
        Sleep(50);
    }
    if (!broker_service_stopped)
        throw std::runtime_error("SCM did not confirm SYSTEM broker STOPPED after forced process termination");

    const DWORD worker_wait = WaitForSingleObject(worker_process.value, 5000);
    DWORD worker_exit_after = STILL_ACTIVE;
    Check(GetExitCodeProcess(worker_process.value, &worker_exit_after),
        "GetExitCodeProcess(AppContainer Worker after broker termination)");
    if (worker_wait != WAIT_OBJECT_0 || worker_exit_after == STILL_ACTIVE)
        throw std::runtime_error("terminating the actual SYSTEM broker did not terminate its live Rust AppContainer Worker;wait=" +
            std::to_string(worker_wait) + ";exit-code=" + std::to_string(worker_exit_after));
    g_system_broker_owner_crash_verified = true;
    std::wcout << L"DIAGNOSTIC: system-broker-rust-worker-job-close=broker-terminated=1;broker-pid=" +
        std::to_wstring(reported_broker_pid) + L";worker-pid=" +
        std::to_wstring(reported_worker_pid) + L";worker-was-live-before=1;worker-terminated-on-broker-job-close=1;worker-exit=" +
        std::to_wstring(worker_exit_after) + L";controller-held-no-job-handle=1;verified" << std::endl;

    report = ReadFile(cleanup.report);
    for (const wchar_t* marker : {
            L"localservice-direct-appcontainer-create=",
            L"localservice-nt-create-lowbox-token=",
                        L"localservice-create-appcontainer-token-assign-primary-handle=",
            L"localservice-create-appcontainer-token-all-access-handle=",
L"localservice-create-appcontainer-token=",
            L"localservice-appcontainer-object-parent-create-subdirectory=",
            L"localservice-appcontainer-object-parent-read=",
            L"localservice-appcontainer-object-parent-sddl=",
            L"localservice-appcontainer-object-parent-query-security=",
            L"localservice-appcontainer-object-parent-all-access=",
            L"localservice-appcontainer-base-named-objects-all-access=",
            L"localservice-appcontainer-base-named-objects-sddl=",
            L"localservice-appcontainer-base-named-objects-query-security=",
            L"localservice-appcontainer-object-package-directory-create-or-open=",
            L"localservice-appcontainer-object-package-directory-sddl=",
            L"localservice-appcontainer-object-package-directory-query-security=",
            L"localservice-appcontainer-object-package-directory-open=",
            L"localservice-appcontainer-object-package-directory-sacl-access=",
            L"localservice-appcontainer-object-package-directory-held-open=",
            L"localservice-create-appcontainer-token-after-object-precreate=",
            L"localservice-appcontainer-object-rpc-control-create-or-open=",
            L"localservice-appcontainer-privilege-probe-assign-primary=",
            L"localservice-appcontainer-privilege-probe-increase-quota=",
            L"localservice-appcontainer-privilege-probe-both=",
            L"system-broker-worker-artifact=validated;exists=1;staged=1;stdio-protocol=1",
            L"worker-executable-acl=verified;appcontainer-read-execute=1",
            L"system-broker-create-appcontainer-token-write-restricted-disabled=",
            L"system-broker-create-appcontainer-token-impersonated-localservice=",
            L"system-broker-create-appcontainer-token-system-source-under-localservice=",
            L"system-broker-create-appcontainer-token-security-delegation-caller-control=",
            L"system-broker-service-sid-disabled-ordinary-group-clone=",
            L"system-broker-expanded-access-source-token=",
            L"localservice-added-user-sid-restricting-clone=",
        L"APPCONTAINER-DIAGNOSTIC: builtin-users-added-restricting-control=",
            L"system-broker-localservice-appcontainer-registry-hkcu=",
            L"system-broker-localservice-appcontainer-mapping-root=",
            L"system-broker-registry-authz-phase=",
            L"system-broker-registry-canary-phase=",
            L"system-broker-localservice-appcontainer-mapping-root-write=",
            L"system-broker-localservice-appcontainer-registry-read=",
            L"system-broker-localservice-appcontainer-registry-sddl=",
            L"system-broker-localservice-appcontainer-registry-write=",
            L"system-broker-localservice-appcontainer-registry-security-query-win32=",
            L"system-broker-localservice-appcontainer-registry-revert=",
            L"system-broker-profile-folder-localsystem-process=",
            L"system-broker-profile-folder-localservice-thread=",
            L"system-broker-localservice-path-access=",
            L"system-broker-localservice-canary-read=",
            L"system-broker-appcontainer-canary=",
            L"system-broker-appcontainer-canary-cleanup=",
            L"system-broker-rust-worker-owner-crash-ready=",
            L"system-broker-localservice-window-station-open=",
            L"system-broker-localservice-desktop-open="}) {
        size_t marker_position = report.find(marker);
        if (marker_position == std::wstring::npos) {
            std::wcout << L"DIAGNOSTIC: broker access marker missing: " << marker << std::endl;
            continue;
        }
        // Several diagnostic phases share one prefix. Print every matching
        // line instead of hiding all later phases behind the first "begin".
        while (marker_position != std::wstring::npos) {
            const size_t marker_end = report.find_first_of(L"\r\n", marker_position);
            std::wcout << L"DIAGNOSTIC: "
                << report.substr(marker_position, marker_end == std::wstring::npos
                    ? std::wstring::npos : marker_end - marker_position) << std::endl;
            if (marker_end == std::wstring::npos) break;
            marker_position = report.find(marker, marker_end + 1);
        }
    }
    const std::wstring ordinary_group_probe_prefix =
        L"system-broker-service-sid-disabled-ordinary-group-clone=";
    const size_t ordinary_group_probe_start = report.find(ordinary_group_probe_prefix);
    if (ordinary_group_probe_start == std::wstring::npos)
        throw std::runtime_error("SYSTEM broker report omitted the disposable ordinary service-SID group comparison");
    const size_t ordinary_group_probe_end = report.find_first_of(L"\r\n", ordinary_group_probe_start);
    const std::wstring ordinary_group_probe_record = report.substr(
        ordinary_group_probe_start,
        ordinary_group_probe_end == std::wstring::npos
            ? std::wstring::npos : ordinary_group_probe_end - ordinary_group_probe_start);
    const bool ordinary_group_probe_shape_verified =
        ordinary_group_probe_record.find(L";ordinary-group-present=1") != std::wstring::npos &&
        ordinary_group_probe_record.find(L";ordinary-group-enabled=0") != std::wstring::npos &&
        ordinary_group_probe_record.find(L";restricting-sid-present=1") != std::wstring::npos &&
        ordinary_group_probe_record.find(L";restricting-sid-enabled=1") != std::wstring::npos;
    const bool ordinary_group_probe_api_recorded =
        ordinary_group_probe_record.find(L";impersonation=success;create-appcontainer-token=success;win32=") != std::wstring::npos ||
        ordinary_group_probe_record.find(L";impersonation=success;create-appcontainer-token=failed;win32=") != std::wstring::npos;
    const bool ordinary_group_probe_reverted =
        ordinary_group_probe_record.find(L";revert=1;revert-win32=0") != std::wstring::npos;
    if (!ordinary_group_probe_shape_verified || !ordinary_group_probe_api_recorded ||
        !ordinary_group_probe_reverted)
        throw std::runtime_error("disposable ordinary service-SID group comparison did not report the required token shape, API result, and successful impersonation reversion;record=" +
            std::string(ordinary_group_probe_record.begin(), ordinary_group_probe_record.end()));
    std::wcout << L"DIAGNOSTIC: ordinary service-SID group comparison evidence=visible;token-shape-verified=1;api-result-recorded=1;revert-verified=1" << std::endl;
    const bool passed = report.find(L"system-broker=passed") != std::wstring::npos &&
        report.find(L"system-broker-worker-artifact=validated;exists=1;staged=1;stdio-protocol=1") != std::wstring::npos;
    std::wcout << L"DIAGNOSTIC: LocalSystem AppContainer broker="
        << (passed ? L"passed" : L"failed; see system-broker report") << std::endl;

    Check(DeleteService(cleanup.system_broker_service),
        "DeleteService(LocalSystem AppContainer broker)");
    Check(CloseServiceHandle(cleanup.system_broker_service),
        "CloseServiceHandle(LocalSystem AppContainer broker)");
    cleanup.system_broker_service = nullptr;
    for (int attempt = 0; attempt < 100; ++attempt) {
        ScopedServiceHandle remaining;
        remaining.value = OpenServiceW(cleanup.manager,
            cleanup.system_broker_service_name.c_str(), SERVICE_QUERY_STATUS);
        if (!remaining.value) {
            const DWORD error = GetLastError();
            if (error == ERROR_SERVICE_DOES_NOT_EXIST) break;
            if (error != ERROR_SERVICE_MARKED_FOR_DELETE)
                throw std::runtime_error("OpenServiceW(LocalSystem broker deletion verification) returned " +
                    std::to_string(error));
        } else {
            remaining.CloseChecked("CloseServiceHandle(LocalSystem broker deletion poll)");
        }
        if (attempt == 99)
            throw std::runtime_error("SCM did not confirm LocalSystem broker deletion");
        Sleep(100);
    }
    cleanup.system_broker_service_name.clear();

    // Mark the one-shot broker phase complete before releasing LocalService.
    // The service is restarted later by the crash-recovery proof; that second
    // launch must reuse this completed broker result instead of waiting for a
    // broker process that the harness intentionally does not launch again.
    WriteBrokerMarker(staging_root + L"\\appcontainer-broker-complete.txt");
    // Release the waiting LocalService process regardless of the broker result.
    // On failure it continues the existing LocalService-side diagnostic path.
    WriteBrokerMarker(staging_root + L"\\appcontainer-broker-result.txt");
    return passed;
}

static void VerifyLowBoxChildGuardExceptionalCleanup(const std::wstring& executable) {
    // Exercise the same RAII owner used by the LocalService LowBox probe.
    // Stages 1-4 fail during suspended setup, stage 5 fails with a live
    // resumed child, and stage 6 fails after the child exits naturally.
    // An independent observer verifies that every child is stopped.
    for (int stage = 1; stage <= 6; ++stage) {
        std::wstring command = Quote(executable) +
            (stage == 6 ? L" --cleanup-guard-child-exit" : L" --cleanup-guard-child");
        std::vector<wchar_t> mutable_command(command.begin(), command.end());
        mutable_command.push_back(L'\0');
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION child{};
        if (!CreateProcessW(executable.c_str(), mutable_command.data(),
                nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                nullptr, nullptr, &startup, &child)) {
            const DWORD error = GetLastError();
            throw std::runtime_error("CreateProcessW(LowBox cleanup self-test) failed;stage=" +
                std::to_string(stage) + ";win32=" + std::to_string(error));
        }

        HANDLE observer = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), child.hProcess,
                GetCurrentProcess(), &observer, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            const DWORD error = GetLastError();
            (void)TerminateProcess(child.hProcess, ERROR_PROCESS_ABORTED);
            (void)WaitForSingleObject(child.hProcess, 5000);
            CloseHandle(child.hThread);
            CloseHandle(child.hProcess);
            throw std::runtime_error("DuplicateHandle(LowBox cleanup observer) failed;stage=" +
                std::to_string(stage) + ";win32=" + std::to_string(error));
        }

        bool injected = false;
        try {
            auto exercise_guard = [&]() {
                ScopedLowBoxChild guard;
                guard.process = child.hProcess;
                guard.thread = child.hThread;
                child.hProcess = nullptr;
                child.hThread = nullptr;

                if (stage >= 2) {
                    guard.job = CreateJobObjectW(nullptr, nullptr);
                    if (!guard.job)
                        throw std::runtime_error("CreateJobObjectW(LowBox cleanup self-test) failed;win32=" +
                            std::to_string(GetLastError()));
                    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
                    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                    if (!SetInformationJobObject(guard.job, JobObjectExtendedLimitInformation,
                            &limits, sizeof(limits)))
                        throw std::runtime_error("SetInformationJobObject(LowBox cleanup self-test) failed;win32=" +
                            std::to_string(GetLastError()));
                }

                if (stage >= 3) {
                    if (!AssignProcessToJobObject(guard.job, guard.process))
                        throw std::runtime_error("AssignProcessToJobObject(LowBox cleanup self-test) failed;win32=" +
                            std::to_string(GetLastError()));
                    BOOL in_job = FALSE;
                    if (!IsProcessInJob(guard.process, guard.job, &in_job) || !in_job)
                        throw std::runtime_error("IsProcessInJob(LowBox cleanup self-test) failed;win32=" +
                            std::to_string(GetLastError()));
                }

                if (stage == 4 || stage == 5) {
                    ScopedTokenHandle token;
                    Check(OpenProcessToken(guard.process, TOKEN_QUERY, &token.value),
                        "OpenProcessToken(LowBox cleanup self-test)");
                    (void)TokenTypeValue(token.value);
                }

                if (stage >= 5) {
                    const DWORD previous_suspend_count = ResumeThread(guard.thread);
                    if (previous_suspend_count != 1)
                        throw std::runtime_error("ResumeThread(LowBox cleanup self-test) returned an unexpected suspend count;count=" +
                            std::to_string(previous_suspend_count) + ";win32=" + std::to_string(GetLastError()));
                    const DWORD child_wait = WaitForSingleObject(guard.process, stage == 6 ? 5000 : 100);
                    if (stage == 5 && child_wait != WAIT_TIMEOUT)
                        throw std::runtime_error("LowBox cleanup child did not remain running before injected failure;wait=" +
                            std::to_string(child_wait) + ";win32=" + std::to_string(GetLastError()));
                    if (stage == 6 && child_wait != WAIT_OBJECT_0)
                        throw std::runtime_error("LowBox cleanup child did not exit naturally before injected failure;wait=" +
                            std::to_string(child_wait) + ";win32=" + std::to_string(GetLastError()));
                }

                throw std::runtime_error("injected LowBox child cleanup failure;stage=" +
                    std::to_string(stage));
            };
            exercise_guard();
        } catch (const std::exception& error) {
            const std::string expected = "injected LowBox child cleanup failure;stage=" +
                std::to_string(stage);
            if (expected == error.what()) injected = true;
            else {
                CloseHandle(observer);
                if (child.hThread) CloseHandle(child.hThread);
                if (child.hProcess) CloseHandle(child.hProcess);
                throw;
            }
        }

        if (!injected) {
            CloseHandle(observer);
            throw std::runtime_error("LowBox child cleanup self-test did not reach its injected failure;stage=" +
                std::to_string(stage));
        }
        const DWORD wait = WaitForSingleObject(observer, 5000);
        DWORD exit_code = STILL_ACTIVE;
        const BOOL exit_code_ok = wait == WAIT_OBJECT_0 &&
            GetExitCodeProcess(observer, &exit_code);
        CloseHandle(observer);
        if (!exit_code_ok || exit_code == STILL_ACTIVE)
            throw std::runtime_error("LowBox child cleanup self-test left a child running;stage=" +
                std::to_string(stage) + ";wait=" + std::to_string(wait) +
                ";win32=" + std::to_string(GetLastError()));
    }
    std::wcout << L"lowbox-child-guard-cleanup=verified;stages=after-create,after-job-create,after-job-assign,during-token-inspection,after-resume,after-natural-exit\n";
}

static int RunJobOwnerCrashHelper(const std::wstring& ready_path) {
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return static_cast<int>(GetLastError());
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
            &limits, sizeof(limits))) {
        const DWORD error = GetLastError();
        CloseHandle(job);
        return static_cast<int>(error);
    }

    std::vector<wchar_t> module(32768);
    const DWORD module_length = GetModuleFileNameW(nullptr, module.data(),
        static_cast<DWORD>(module.size()));
    if (!module_length || module_length >= module.size()) {
        const DWORD error = GetLastError();
        CloseHandle(job);
        return static_cast<int>(error ? error : ERROR_INSUFFICIENT_BUFFER);
    }
    const std::wstring executable(module.data(), module_length);
    const auto launch_child = [&](bool assign_to_job, PROCESS_INFORMATION& child) -> DWORD {
        std::wstring command = Quote(executable) + L" --cleanup-guard-child";
        std::vector<wchar_t> mutable_command(command.begin(), command.end());
        mutable_command.push_back(L'\0');
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        if (!CreateProcessW(executable.c_str(), mutable_command.data(), nullptr,
                nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr,
                nullptr, &startup, &child))
            return GetLastError();
        if (assign_to_job) {
            if (!AssignProcessToJobObject(job, child.hProcess))
                return GetLastError();
            BOOL in_job = FALSE;
            if (!IsProcessInJob(child.hProcess, job, &in_job) || !in_job)
                return GetLastError() ? GetLastError() : ERROR_INVALID_STATE;
        }
        if (ResumeThread(child.hThread) != 1)
            return GetLastError() ? GetLastError() : ERROR_INVALID_STATE;
        if (WaitForSingleObject(child.hProcess, 100) != WAIT_TIMEOUT)
            return ERROR_PROCESS_ABORTED;
        return ERROR_SUCCESS;
    };

    PROCESS_INFORMATION assigned_child{};
    PROCESS_INFORMATION decoy_child{};
    DWORD result = launch_child(true, assigned_child);
    if (result == ERROR_SUCCESS)
        result = launch_child(false, decoy_child);
    if (result == ERROR_SUCCESS) {
        std::wofstream ready(ready_path, std::ios::trunc);
        if (!ready) result = ERROR_WRITE_FAULT;
        else {
            ready << GetProcessId(assigned_child.hProcess) << L"\n"
                  << GetProcessId(decoy_child.hProcess) << L"\n";
            ready.flush();
            if (!ready) result = ERROR_WRITE_FAULT;
        }
    }
    if (result != ERROR_SUCCESS) {
        if (assigned_child.hProcess) {
            (void)TerminateProcess(assigned_child.hProcess, ERROR_PROCESS_ABORTED);
            (void)WaitForSingleObject(assigned_child.hProcess, 5000);
        }
        if (decoy_child.hProcess) {
            (void)TerminateProcess(decoy_child.hProcess, ERROR_PROCESS_ABORTED);
            (void)WaitForSingleObject(decoy_child.hProcess, 5000);
        }
        if (assigned_child.hThread) CloseHandle(assigned_child.hThread);
        if (assigned_child.hProcess) CloseHandle(assigned_child.hProcess);
        if (decoy_child.hThread) CloseHandle(decoy_child.hThread);
        if (decoy_child.hProcess) CloseHandle(decoy_child.hProcess);
        CloseHandle(job);
        return static_cast<int>(result);
    }

    // Neither child inherits handles. Only the first child belongs to this
    // non-inheritable Job; the second is a live, unrelated decoy.
    CloseHandle(assigned_child.hThread);
    CloseHandle(assigned_child.hProcess);
    CloseHandle(decoy_child.hThread);
    CloseHandle(decoy_child.hProcess);
    Sleep(INFINITE);
    CloseHandle(job);
    return 0;
}

static void VerifyJobOwnerAbruptExitCleanup(const std::wstring& executable) {
    const std::filesystem::path ready_path =
        std::filesystem::temp_directory_path() /
        (L"midSunday-job-owner-ready-" + std::to_wstring(GetCurrentProcessId()) +
            L"-" + std::to_wstring(GetTickCount64()) + L".txt");
    struct ReadyFileCleanup {
        std::filesystem::path path;
        ~ReadyFileCleanup() { (void)DeleteFileW(path.c_str()); }
    } ready_cleanup{ ready_path };
    if (GetFileAttributesW(ready_path.c_str()) != INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("Job-owner readiness file unexpectedly exists before test");

    std::wstring helper_command = Quote(executable) +
        L" --job-owner-crash-helper " + Quote(ready_path.wstring());
    std::vector<wchar_t> mutable_helper_command(
        helper_command.begin(), helper_command.end());
    mutable_helper_command.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION helper{};
    if (!CreateProcessW(executable.c_str(), mutable_helper_command.data(),
            nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
            &startup, &helper)) {
        const DWORD error = GetLastError();
        throw std::runtime_error("CreateProcessW(Job-owner crash helper) failed;win32=" +
            std::to_string(error));
    }

    DWORD assigned_pid = 0;
    DWORD decoy_pid = 0;
    bool ready = false;
    for (int attempt = 0; attempt < 1200; ++attempt) {
        if (GetFileAttributesW(ready_path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            std::wifstream ready_file(ready_path);
            if (ready_file) ready_file >> assigned_pid >> decoy_pid;
            if (assigned_pid != 0 && decoy_pid != 0) {
                ready = true;
                break;
            }
        }
        if (WaitForSingleObject(helper.hProcess, 0) == WAIT_OBJECT_0) break;
        Sleep(25);
    }
    if (!ready) {
        DWORD helper_exit = STILL_ACTIVE;
        (void)GetExitCodeProcess(helper.hProcess, &helper_exit);
        (void)TerminateProcess(helper.hProcess, ERROR_PROCESS_ABORTED);
        (void)WaitForSingleObject(helper.hProcess, 5000);
        CloseHandle(helper.hThread);
        CloseHandle(helper.hProcess);
        throw std::runtime_error("Job-owner helper did not publish both running-child witnesses;helper-exit=" +
            std::to_string(helper_exit));
    }

    HANDLE assigned_witness = OpenProcess(
        SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, assigned_pid);
    HANDLE decoy_witness = OpenProcess(
        SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, decoy_pid);
    if (!assigned_witness || !decoy_witness) {
        const DWORD error = GetLastError();
        (void)TerminateProcess(helper.hProcess, ERROR_PROCESS_ABORTED);
        (void)WaitForSingleObject(helper.hProcess, 5000);
        if (assigned_witness) CloseHandle(assigned_witness);
        if (decoy_witness) CloseHandle(decoy_witness);
        CloseHandle(helper.hThread);
        CloseHandle(helper.hProcess);
        throw std::runtime_error("OpenProcess(Job-owner child witnesses) failed;win32=" +
            std::to_string(error));
    }
    const bool both_running =
        WaitForSingleObject(assigned_witness, 0) == WAIT_TIMEOUT &&
        WaitForSingleObject(decoy_witness, 0) == WAIT_TIMEOUT;
    if (!both_running) {
        (void)TerminateProcess(helper.hProcess, ERROR_PROCESS_ABORTED);
        (void)WaitForSingleObject(helper.hProcess, 5000);
        (void)TerminateProcess(decoy_witness, ERROR_PROCESS_ABORTED);
        (void)WaitForSingleObject(decoy_witness, 5000);
        CloseHandle(assigned_witness);
        CloseHandle(decoy_witness);
        CloseHandle(helper.hThread);
        CloseHandle(helper.hProcess);
        throw std::runtime_error("Job member and unrelated decoy were not both running before helper termination");
    }

    // The controller has no Job handle. Closing the helper's final handle
    // must kill the assigned child, but must not affect the unrelated decoy.
    if (!TerminateProcess(helper.hProcess, ERROR_PROCESS_ABORTED)) {
        const DWORD error = GetLastError();
        (void)TerminateProcess(helper.hProcess, ERROR_PROCESS_ABORTED);
        (void)WaitForSingleObject(helper.hProcess, 5000);
        (void)TerminateProcess(assigned_witness, ERROR_PROCESS_ABORTED);
        (void)TerminateProcess(decoy_witness, ERROR_PROCESS_ABORTED);
        CloseHandle(assigned_witness);
        CloseHandle(decoy_witness);
        CloseHandle(helper.hThread);
        CloseHandle(helper.hProcess);
        throw std::runtime_error("TerminateProcess(Job-owner helper) failed;win32=" +
            std::to_string(error));
    }
    const DWORD helper_wait = WaitForSingleObject(helper.hProcess, 5000);
    const DWORD assigned_wait = WaitForSingleObject(assigned_witness, 5000);
    const DWORD decoy_wait_after_owner_exit = WaitForSingleObject(decoy_witness, 0);
    DWORD assigned_exit = STILL_ACTIVE;
    DWORD decoy_exit_before_cleanup = 0;
    const BOOL assigned_exit_ok = GetExitCodeProcess(assigned_witness, &assigned_exit);
    const BOOL decoy_active_ok = GetExitCodeProcess(decoy_witness, &decoy_exit_before_cleanup);
    if (helper_wait != WAIT_OBJECT_0 || assigned_wait != WAIT_OBJECT_0 ||
        !assigned_exit_ok || assigned_exit == STILL_ACTIVE ||
        decoy_wait_after_owner_exit != WAIT_TIMEOUT || !decoy_active_ok ||
        decoy_exit_before_cleanup != STILL_ACTIVE) {
        (void)TerminateProcess(assigned_witness, ERROR_PROCESS_ABORTED);
        (void)TerminateProcess(decoy_witness, ERROR_PROCESS_ABORTED);
        (void)WaitForSingleObject(assigned_witness, 5000);
        (void)WaitForSingleObject(decoy_witness, 5000);
        CloseHandle(assigned_witness);
        CloseHandle(decoy_witness);
        CloseHandle(helper.hThread);
        CloseHandle(helper.hProcess);
        throw std::runtime_error("Job close did not isolate termination to the assigned child;helper-wait=" +
            std::to_string(helper_wait) + ";assigned-wait=" + std::to_string(assigned_wait) +
            ";decoy-wait=" + std::to_string(decoy_wait_after_owner_exit) +
            ";assigned-exit=" + std::to_string(assigned_exit) +
            ";decoy-exit=" + std::to_string(decoy_exit_before_cleanup));
    }

    // The unrelated decoy must survive Job-owner termination; clean it up
    // explicitly and verify that the controller can reap it.
    if (!TerminateProcess(decoy_witness, ERROR_PROCESS_ABORTED) ||
        WaitForSingleObject(decoy_witness, 5000) != WAIT_OBJECT_0) {
        const DWORD error = GetLastError();
        CloseHandle(assigned_witness);
        CloseHandle(decoy_witness);
        CloseHandle(helper.hThread);
        CloseHandle(helper.hProcess);
        throw std::runtime_error("Explicit cleanup of the unrelated decoy failed;win32=" +
            std::to_string(error));
    }
    CloseHandle(assigned_witness);
    CloseHandle(decoy_witness);
    CloseHandle(helper.hThread);
    CloseHandle(helper.hProcess);
    std::wcout << L"job-owner-abrupt-exit-cleanup=helper-terminated=1;job-handle-not-inherited-or-duplicated=1;assigned-child-was-running=1;assigned-child-killed-on-job-close=1;unassigned-decoy-survived=1;decoy-explicitly-reaped=1;assigned-exit=" <<
        assigned_exit << L";verified\n";
}

static int RunTestBody(const std::wstring& executable, const std::wstring& minimal_peer, const std::wstring& fixture, ServiceCleanup& cleanup) {
    cleanup.executable = executable;
    cleanup.system_broker_executable = (std::filesystem::path(executable).parent_path() / L"midsunday-restore-system-appcontainer-broker.exe").wstring();
    if (GetFileAttributesW(cleanup.system_broker_executable.c_str()) == INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("the isolated LocalSystem AppContainer broker executable is missing");
    g_fixture_path = fixture;
    VerifyPathBufferGrowthContract();
    // Inject standard and unknown exceptions into the shared cleanup wrapper
    // and prove later steps still execute and errors accumulate.
    VerifyCleanupAttemptAggregation();
    // Exercise the tracked-path wrapper with one injected removal failure and
    // a later real filesystem deletion in an isolated temporary fixture.
    VerifyTrackedPathCleanupBoundary();
    // Exercise tracked account-name retention with synthetic identities only.
    VerifyTrackedAccountCleanupBoundary();
    // Exercise tracked SCM-handle retention with opaque synthetic sentinels only.
    // The injected callbacks never pass these values to Windows APIs.
    VerifyTrackedServiceHandleCleanupBoundary();
    // Exercise Win32 process-handle tracking with opaque sentinels only.
    // The injected callbacks never pass these values to Windows APIs.
    VerifyTrackedProcessHandleCleanupBoundary();
    RunAceFlagContractSelfTest();
    RunAllowedAceSidContractSelfTest();
    RunAclAceSequenceSnapshotContractSelfTest();
    RunSecurityDescriptorControlContractSelfTest();
    RunTokenSidListContractSelfTest();
    RunDisposableAccountIdentitySelfTest();
    VerifyLowBoxChildGuardExceptionalCleanup(executable);
    VerifyJobOwnerAbruptExitCleanup(executable);
    // Prove a genuinely separate standard account can launch a no-CRT child.
    CreateDisposableStandardUser(cleanup.peer_username, cleanup.peer_password, cleanup.peer_account_created, cleanup.peer_user_sid, L"msP");
    CreateDisposableStandardUser(cleanup.unrelated_username, cleanup.unrelated_password, cleanup.unrelated_account_created, cleanup.unrelated_user_sid, L"msU");
    VerifyDisposableAccountSidsAreDistinct(cleanup.peer_user_sid, cleanup.unrelated_user_sid);
    const DWORD minimal_exit = LaunchStandardUserPeer(minimal_peer, Quote(minimal_peer),
        cleanup.peer_username, cleanup.peer_password);
    if (minimal_exit != 0)
        throw std::runtime_error("no-CRT executable did not start under the intended standard-user account");
    const DWORD unrelated_minimal_exit = LaunchStandardUserPeer(minimal_peer, Quote(minimal_peer),
        cleanup.unrelated_username, cleanup.unrelated_password);
    if (unrelated_minimal_exit != 0)
        throw std::runtime_error("no-CRT executable did not start under the unrelated standard-user account");
    cleanup.manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    Check(cleanup.manager != nullptr, "OpenSCManagerW");
    const std::wstring unique = L"midSundayRestoreProbe_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());
    cleanup.service_name = unique;
    DWORD temp_capacity=MAX_PATH;
    std::vector<wchar_t> temp_buffer(temp_capacity);
    DWORD temp_length=0;
    for (;;) {
        temp_length=GetTempPathW(temp_capacity,temp_buffer.data());
        if(!temp_length) {
            const DWORD error=GetLastError();
            throw std::runtime_error("GetTempPathW failed with Win32 error "+std::to_string(error));
        }
        if(temp_length<temp_capacity) break;
        if(temp_length==MAXDWORD)
            throw std::runtime_error("GetTempPathW required length overflowed");
        temp_capacity=temp_length+1;
        temp_buffer.resize(temp_capacity);
    }
    const std::wstring temp(temp_buffer.data(),temp_length);
    cleanup.report_directory = temp + unique;
    Check(CreateDirectoryW(cleanup.report_directory.c_str(), nullptr), "CreateDirectoryW(report directory)");
    cleanup.report = cleanup.report_directory + L"\\identity.txt";
    const std::wstring binary = Quote(executable) + L" --service " + Quote(unique) + L" " + Quote(cleanup.report);
    cleanup.service = CreateServiceW(cleanup.manager, unique.c_str(), unique.c_str(),
        SERVICE_CHANGE_CONFIG | SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP | DELETE | READ_CONTROL | WRITE_DAC,
        SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
        binary.c_str(), nullptr, nullptr, nullptr, L"NT AUTHORITY\\LocalService", nullptr);
    Check(cleanup.service != nullptr, "CreateServiceW(LocalService)");
    ApplyAndVerifyServiceObjectDacl(cleanup.service);
    const std::wstring denied_service_command=Quote(executable)+L" --service-access-denied-client "+
        Quote(unique)+L" "+Quote(cleanup.unrelated_user_sid);
    const DWORD denied_service_exit=LaunchStandardUserPeer(executable,denied_service_command,
        cleanup.unrelated_username,cleanup.unrelated_password);
    if(denied_service_exit!=0)
        throw std::runtime_error("unrelated standard user was not denied service-control and security rights");

    // AppContainer profiles are per-user. First provision the profile while
    // LocalService has an UNRESTRICTED service SID: the service SID is present
    // as an ordinary group, but is not added as a restricting SID. This is a
    // diagnostic control between the earlier NONE baseline and the later
    // RESTRICTED phase. It changes only this disposable test service.
    SERVICE_SID_INFO sid_info{};
    sid_info.dwServiceSidType = SERVICE_SID_TYPE_UNRESTRICTED;
    Check(ChangeServiceConfig2W(cleanup.service, SERVICE_CONFIG_SERVICE_SID_INFO, &sid_info),
        "ChangeServiceConfig2W(unrestricted service SID for profile provisioning)");
    const std::wstring service_sid = LookupServiceSid(unique);
    const std::wstring bootstrap_binary = Quote(executable) + L" --service " + Quote(unique) + L" " +
        Quote(cleanup.report) + L" " + Quote(L"") + L" " + Quote(L"") + L" " + Quote(L"") +
        L" --provision-appcontainer-profile";
    Check(ChangeServiceConfigW(cleanup.service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
        bootstrap_binary.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr),
        "ChangeServiceConfigW(LocalService profile bootstrap)");
    const std::wstring report_sddl = L"D:P(A;OICI;FA;;;LS)(A;OICI;FA;;;" + service_sid +
        L")(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> report_descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(report_sddl.c_str(), SDDL_REVISION_1,
        &report_descriptor.value, nullptr), "ConvertStringSecurityDescriptorToSecurityDescriptorW(profile report)");
    Check(SetFileSecurityW(cleanup.report_directory.c_str(),
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, report_descriptor.value),
        "SetFileSecurityW(profile report directory)");
    report_descriptor.CloseChecked("LocalFree(profile report descriptor)");
    Check(StartServiceW(cleanup.service, 0, nullptr), "StartServiceW(LocalService profile bootstrap)");
    std::wstring profile_report;
    bool profile_ready = false;
    for (int i = 0; i < 150; ++i) {
        profile_report = ReadFile(cleanup.report);
        if (profile_report.find(L"appcontainer-profile=ready") != std::wstring::npos) {
            profile_ready = true;
            break;
        }
        SERVICE_STATUS bootstrap_status{};
        if (!QueryServiceStatus(cleanup.service, &bootstrap_status))
            throw std::runtime_error("QueryServiceStatus failed during LocalService profile provisioning");
        if (bootstrap_status.dwCurrentState == SERVICE_STOPPED) break;
        Sleep(100);
    }
    if (!profile_ready) {
        std::string details = "LocalService AppContainer profile bootstrap did not complete; report=";
        for (wchar_t ch : profile_report) details.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
        throw std::runtime_error(details);
    }
    // Preserve the package SID string for the harness-created staging ACLs.
    // The SID itself was validated by CreateAppContainerProfile and is resolved
    // independently again by the LocalService phase; avoid a redundant
    // ConvertStringSidToSidW round-trip in the harness.
    const std::wstring package_sid_key = L"appcontainer-profile-sid=";
    const size_t package_sid_start = profile_report.find(package_sid_key);
    if (package_sid_start == std::wstring::npos)
        throw std::runtime_error("LocalService profile report omitted the AppContainer package SID");
    const size_t package_sid_value_start = package_sid_start + package_sid_key.size();
    const size_t package_sid_end = profile_report.find_first_of(L"\r\n", package_sid_value_start);
    const std::wstring package_sid_text = profile_report.substr(package_sid_value_start,
        package_sid_end == std::wstring::npos ? std::wstring::npos : package_sid_end - package_sid_value_start);
    if (package_sid_text.empty())
        throw std::runtime_error("LocalService profile report contained an empty AppContainer package SID");
    // The bootstrap service validated the SID returned by
    // CreateAppContainerProfile. The next LocalService service phase resolves
    // the profile independently with DeriveAppContainerSidFromAppContainerName
    // and validates that SID before using it. Do not round-trip a SID through
    // a text report here: that adds a second, unrelated serialization failure
    // point and is not needed to establish profile identity.

    // Surface the profile-bootstrap CreateAppContainerToken result beside the
    // restricted-service result. The bootstrap service runs as LocalService
    // without SERVICE_SID_TYPE_RESTRICTED, so this is a controlled caller-token
    // comparison. Preserve the full source-token shape reported by that phase;
    // do not treat the comparison as a fix or alter either service token.
    const std::wstring bootstrap_api_prefix = L"bootstrap-create-appcontainer-token=";
    const size_t bootstrap_api_start = profile_report.find(bootstrap_api_prefix);
    if (bootstrap_api_start == std::wstring::npos)
        throw std::runtime_error("LocalService profile bootstrap report omitted its CreateAppContainerToken comparison");
    const size_t bootstrap_api_end = profile_report.find_first_of(L"\r\n", bootstrap_api_start);
    const std::wstring bootstrap_api_record = profile_report.substr(
        bootstrap_api_start,
        bootstrap_api_end == std::wstring::npos
            ? std::wstring::npos : bootstrap_api_end - bootstrap_api_start);
    const bool bootstrap_source_is_localservice =
        bootstrap_api_record.find(L";source-user=LocalService") != std::wstring::npos ||
        bootstrap_api_record.find(L";source-user=S-1-5-19") != std::wstring::npos;
    if (!bootstrap_source_is_localservice)
        throw std::runtime_error("LocalService profile bootstrap CreateAppContainerToken comparison did not identify the LocalService source token;record=" +
            std::string(bootstrap_api_record.begin(), bootstrap_api_record.end()));
    {
        std::wofstream report(std::filesystem::path(cleanup.report), std::ios::app);
        if (!report) throw std::runtime_error("cannot append LocalService profile bootstrap API comparison");
        report << L"localservice-profile-bootstrap-api-comparison=" << bootstrap_api_record << L"\n";
        report.flush();
        if (!report) throw std::runtime_error("cannot flush LocalService profile bootstrap API comparison");
    }
    // Print the validated comparison at its source. Later service startup and
    // report refreshes may replace or snapshot the shared report file, so relying
    // only on the final report-prefix filter can silently hide this evidence.
    std::wcout << L"APPCONTAINER-DIAGNOSTIC: localservice-profile-bootstrap-api-comparison="
               << bootstrap_api_record << L"\n";

    const std::wstring bootstrap_token_prefix = L"token-comparison-bootstrap-source=";
    const size_t bootstrap_token_start = profile_report.find(bootstrap_token_prefix);
    if (bootstrap_token_start == std::wstring::npos ||
        profile_report.find(bootstrap_token_prefix,
            bootstrap_token_start + bootstrap_token_prefix.size()) != std::wstring::npos)
        throw std::runtime_error("LocalService bootstrap report omitted or duplicated its full token comparison");
    const size_t bootstrap_token_end =
        profile_report.find_first_of(L"\r\n", bootstrap_token_start);
    const std::wstring bootstrap_token_record = profile_report.substr(
        bootstrap_token_start,
        bootstrap_token_end == std::wstring::npos
            ? std::wstring::npos : bootstrap_token_end - bootstrap_token_start);
    if (bootstrap_token_record.find(L"=user=S-1-5-19") == std::wstring::npos)
        throw std::runtime_error("LocalService bootstrap token comparison did not identify LocalService");
    // The bootstrap service and parent share cleanup.report. The record is
    // already persisted there; do not append a second copy. The final
    // diagnostic allowlist prints this single validated record.

    // A Windows service has no attached console: emit matrix evidence from the
    // harness after reading the service's persisted report, not from service stdout.
    size_t bootstrap_matrix_record_count = 0;
    size_t bootstrap_matrix_offset = 0;
    const std::wstring bootstrap_matrix_prefix = L"bootstrap-restricted-matrix=";
    while ((bootstrap_matrix_offset = profile_report.find(bootstrap_matrix_prefix, bootstrap_matrix_offset)) != std::wstring::npos) {
        const size_t record_end = profile_report.find_first_of(L"\r\n", bootstrap_matrix_offset);
        const std::wstring record = profile_report.substr(bootstrap_matrix_offset,
            record_end == std::wstring::npos ? std::wstring::npos : record_end - bootstrap_matrix_offset);
        std::wcout << L"APPCONTAINER-DIAGNOSTIC: " << record << L"\n";
        ++bootstrap_matrix_record_count;
        bootstrap_matrix_offset = record_end == std::wstring::npos ? profile_report.size() : record_end + 1;
    }
    if (bootstrap_matrix_record_count != 9)
        throw std::runtime_error("LocalService profile bootstrap report contained " +
            std::to_string(bootstrap_matrix_record_count) + " restricted-token matrix cases; expected exactly nine");

    // This workflow run owns a disposable LocalService AppContainer profile.
    // Grant only the restricted service SID the exact profile-write rights
    // Windows denied in the earlier read-only diagnostics. Never touch a
    // machine/user profile outside this just-created probe profile.
    ScopedLocalAllocation<PSID> restore_service_sid;
    Check(ConvertStringSidToSidW(service_sid.c_str(), &restore_service_sid.value),
        "ConvertStringSidToSidW(disposable Restore service SID)");
    const std::wstring profile_folder_key = L"appcontainer-profile-folder=";
    const size_t profile_folder_start = profile_report.find(profile_folder_key);
    if (profile_folder_start == std::wstring::npos)
        throw std::runtime_error("LocalService profile report omitted its account-scoped AppContainer folder path");
    const size_t profile_folder_value_start = profile_folder_start + profile_folder_key.size();
    const size_t profile_folder_end = profile_report.find_first_of(L"\r\n", profile_folder_value_start);
    const std::wstring disposable_profile_path = profile_report.substr(profile_folder_value_start,
        profile_folder_end == std::wstring::npos ? std::wstring::npos : profile_folder_end - profile_folder_value_start);
    if (disposable_profile_path.empty())
        throw std::runtime_error("LocalService profile report contained an empty AppContainer folder path");

    EXPLICIT_ACCESSW profile_access{};
    profile_access.grfAccessPermissions = FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY;
    profile_access.grfAccessMode = GRANT_ACCESS;
    profile_access.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    profile_access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    profile_access.Trustee.TrusteeType = TRUSTEE_IS_GROUP;
    profile_access.Trustee.ptstrName = reinterpret_cast<LPWSTR>(restore_service_sid.value);
    PACL existing_profile_dacl = nullptr;
    PSECURITY_DESCRIPTOR existing_profile_descriptor = nullptr;
    const DWORD profile_query_status = GetNamedSecurityInfoW(
        const_cast<LPWSTR>(disposable_profile_path.c_str()), SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &existing_profile_dacl,
        nullptr, &existing_profile_descriptor);
    if (profile_query_status != ERROR_SUCCESS)
        throw std::runtime_error("GetNamedSecurityInfoW(disposable profile DACL) failed;win32=" +
            std::to_string(profile_query_status));
    PACL updated_profile_dacl = nullptr;
    const DWORD profile_acl_status = SetEntriesInAclW(
        1, &profile_access, existing_profile_dacl, &updated_profile_dacl);
    LocalFree(existing_profile_descriptor);
    if (profile_acl_status != ERROR_SUCCESS)
        throw std::runtime_error("SetEntriesInAclW(disposable profile service-SID grant) failed;win32=" +
            std::to_string(profile_acl_status));
    const DWORD profile_set_status = SetNamedSecurityInfoW(
        const_cast<LPWSTR>(disposable_profile_path.c_str()), SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, updated_profile_dacl, nullptr);
    LocalFree(updated_profile_dacl);
    if (profile_set_status != ERROR_SUCCESS)
        throw std::runtime_error("SetNamedSecurityInfoW(disposable profile service-SID grant) failed;win32=" +
            std::to_string(profile_set_status));
    {
        std::wofstream report(std::filesystem::path(cleanup.report), std::ios::app);
        if (!report) throw std::runtime_error("cannot append disposable profile ACL report");
        report << L"disposable-profile-service-sid-grant=directory;sid=" << service_sid
               << L";rights=FILE_ADD_FILE|FILE_ADD_SUBDIRECTORY;status=0\n";
        report.flush();
        if (!report) throw std::runtime_error("cannot flush disposable profile ACL report");
    }

    // The AppContainer mapping root and this package's mapping key live in
    // LocalService's HKU hive. Apply the same narrowly scoped rights there.
    const std::wstring mapping_registry_path =
        L"S-1-5-19\\Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppContainer\\Mappings";
    HKEY disposable_mapping_root = nullptr;
    const LSTATUS mapping_root_open_status = RegOpenKeyExW(HKEY_USERS,
        mapping_registry_path.c_str(), 0,
        READ_CONTROL | WRITE_DAC | KEY_ENUMERATE_SUB_KEYS,
        &disposable_mapping_root);
    if (mapping_root_open_status != ERROR_SUCCESS)
        throw std::runtime_error("RegOpenKeyExW(disposable AppContainer mapping root for ACL) failed with Win32 error " +
            std::to_string(mapping_root_open_status));
    auto grant_registry_service_sid = [&](HKEY key, const wchar_t* label) {
        EXPLICIT_ACCESSW access{};
        access.grfAccessPermissions = KEY_SET_VALUE | KEY_CREATE_SUB_KEY;
        access.grfAccessMode = GRANT_ACCESS;
        access.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        access.Trustee.TrusteeType = TRUSTEE_IS_GROUP;
        access.Trustee.ptstrName = reinterpret_cast<LPWSTR>(restore_service_sid.value);
        PACL existing_dacl = nullptr;
        PSECURITY_DESCRIPTOR existing_descriptor = nullptr;
        const DWORD query_status = GetSecurityInfo(key, SE_REGISTRY_KEY,
            DACL_SECURITY_INFORMATION, nullptr, nullptr, &existing_dacl, nullptr,
            &existing_descriptor);
        if (query_status != ERROR_SUCCESS)
            throw std::runtime_error("GetSecurityInfo(disposable registry DACL) failed;win32=" +
                std::to_string(query_status));
        PACL updated_dacl = nullptr;
        const DWORD acl_status = SetEntriesInAclW(1, &access, existing_dacl, &updated_dacl);
        LocalFree(existing_descriptor);
        if (acl_status != ERROR_SUCCESS)
            throw std::runtime_error("SetEntriesInAclW(disposable registry service-SID grant) failed;win32=" +
                std::to_string(acl_status));
        const DWORD set_status = SetSecurityInfo(key, SE_REGISTRY_KEY,
            DACL_SECURITY_INFORMATION, nullptr, nullptr, updated_dacl, nullptr);
        LocalFree(updated_dacl);
        if (set_status != ERROR_SUCCESS)
            throw std::runtime_error("SetSecurityInfo(disposable registry service-SID grant) failed;win32=" +
                std::to_string(set_status));
        std::wofstream report(std::filesystem::path(cleanup.report), std::ios::app);
        if (!report) throw std::runtime_error("cannot append disposable registry ACL report");
        report << L"disposable-profile-service-sid-grant=" << label
               << L";sid=" << service_sid
               << L";rights=KEY_SET_VALUE|KEY_CREATE_SUB_KEY;status=0\n";
        report.flush();
        if (!report) throw std::runtime_error("cannot flush disposable registry ACL report");
    };
    grant_registry_service_sid(disposable_mapping_root, L"mapping-root");
    HKEY disposable_package_mapping = nullptr;
    const LSTATUS package_mapping_open_status = RegOpenKeyExW(
        disposable_mapping_root, package_sid_text.c_str(), 0,
        READ_CONTROL | WRITE_DAC, &disposable_package_mapping);
    if (package_mapping_open_status != ERROR_SUCCESS)
        throw std::runtime_error("RegOpenKeyExW(disposable package mapping key for ACL) failed with Win32 error " +
            std::to_string(package_mapping_open_status));
    grant_registry_service_sid(disposable_package_mapping, L"package-mapping-key");

    // Diagnostic-only candidate: the exact LocalService token can write the
    // Mappings root and package leaf, but its Children subkey denies
    // KEY_SET_VALUE and KEY_CREATE_SUB_KEY. Test the intersection of the
    // ordinary and restricting SID checks by granting only those two rights
    // to the already-present WRITE_RESTRICTED_CODE SID on this disposable
    // package's Children key. This is a temporary runner profile, not a
    // shipped or system-wide ACL change; no DELETE, WRITE_DAC, or WRITE_OWNER
    // rights are granted.
    ScopedLocalAllocation<PSID> write_restricted_sid;
    Check(ConvertStringSidToSidW(L"S-1-5-33", &write_restricted_sid.value),
        "ConvertStringSidToSidW(WRITE_RESTRICTED_CODE diagnostic SID)");
    HKEY disposable_children = nullptr;
    const LSTATUS children_open_status = RegOpenKeyExW(
        disposable_package_mapping, L"Children", 0,
        READ_CONTROL | WRITE_DAC, &disposable_children);
    if (children_open_status != ERROR_SUCCESS)
        throw std::runtime_error(
            "RegOpenKeyExW(disposable package Children key for diagnostic ACL) failed with Win32 error " +
            std::to_string(children_open_status));
    EXPLICIT_ACCESSW children_access{};
    children_access.grfAccessPermissions = KEY_SET_VALUE | KEY_CREATE_SUB_KEY;
    children_access.grfAccessMode = GRANT_ACCESS;
    children_access.grfInheritance = NO_INHERITANCE;
    children_access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    children_access.Trustee.TrusteeType = TRUSTEE_IS_GROUP;
    children_access.Trustee.ptstrName = reinterpret_cast<LPWSTR>(write_restricted_sid.value);
    PACL children_existing_dacl = nullptr;
    PSECURITY_DESCRIPTOR children_existing_descriptor = nullptr;
    const DWORD children_query_status = GetSecurityInfo(
        disposable_children, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION,
        nullptr, nullptr, &children_existing_dacl, nullptr,
        &children_existing_descriptor);
    if (children_query_status != ERROR_SUCCESS)
        throw std::runtime_error(
            "GetSecurityInfo(disposable Children DACL) failed;win32=" +
            std::to_string(children_query_status));
    PACL children_updated_dacl = nullptr;
    const DWORD children_acl_status = SetEntriesInAclW(
        1, &children_access, children_existing_dacl, &children_updated_dacl);
    LocalFree(children_existing_descriptor);
    if (children_acl_status != ERROR_SUCCESS)
        throw std::runtime_error(
            "SetEntriesInAclW(disposable Children WRITE_RESTRICTED_CODE grant) failed;win32=" +
            std::to_string(children_acl_status));
    const DWORD children_set_status = SetSecurityInfo(
        disposable_children, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION,
        nullptr, nullptr, children_updated_dacl, nullptr);
    LocalFree(children_updated_dacl);
    if (children_set_status != ERROR_SUCCESS)
        throw std::runtime_error(
            "SetSecurityInfo(disposable Children WRITE_RESTRICTED_CODE grant) failed;win32=" +
            std::to_string(children_set_status));
    {
        std::wofstream report(std::filesystem::path(cleanup.report), std::ios::app);
        if (!report) throw std::runtime_error("cannot append disposable Children ACL report");
        report << L"disposable-profile-restricted-sid-grant=package-mapping-children"
               << L";sid=S-1-5-33;rights=KEY_SET_VALUE|KEY_CREATE_SUB_KEY;status=0\\n";
        report.flush();
        if (!report) throw std::runtime_error("cannot flush disposable Children ACL report");
    }
    RegCloseKey(disposable_children);
    RegCloseKey(disposable_package_mapping);
    RegCloseKey(disposable_mapping_root);
    SERVICE_STATUS bootstrap_status{};
    for (int i = 0; i < 100; ++i) {
        Check(QueryServiceStatus(cleanup.service, &bootstrap_status),
            "QueryServiceStatus(after LocalService profile bootstrap)");
        if (bootstrap_status.dwCurrentState == SERVICE_STOPPED) break;
        Sleep(50);
    }
    if (bootstrap_status.dwCurrentState != SERVICE_STOPPED)
        throw std::runtime_error("LocalService profile bootstrap service did not stop before restricted-SID launch");

    // Prepare the LocalService-owned station from its owner context. The
    // bootstrap reopens the named station with WRITE_DAC instead of reusing
    // GetProcessWindowStation's limited-access handle.
    const std::wstring station_prepare_binary = Quote(executable) + L" --service " +
        Quote(unique) + L" " + Quote(cleanup.report) + L" " + Quote(L"") + L" " +
        Quote(L"") + L" " + Quote(L"") + L" --prepare-station-dacl";
    Check(ChangeServiceConfigW(cleanup.service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
        SERVICE_NO_CHANGE, station_prepare_binary.c_str(), nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr),
        "ChangeServiceConfigW(LocalService station-DACL bootstrap command)");
    Check(StartServiceW(cleanup.service, 0, nullptr), "StartServiceW(LocalService station-DACL bootstrap)");
    bool station_prepared = false;
    for (int attempt = 0; attempt < 150; ++attempt) {
        const std::wstring report = ReadFile(cleanup.report);
        if (report.find(L"station-dacl=prepared-for-restricted-service") != std::wstring::npos) {
            station_prepared = true;
            break;
        }
        SERVICE_STATUS status{};
        Check(QueryServiceStatus(cleanup.service, &status),
            "QueryServiceStatus(LocalService station-DACL bootstrap)");
        if (status.dwCurrentState == SERVICE_STOPPED) break;
        Sleep(100);
    }
    if (!station_prepared) {
        const std::wstring report = ReadFile(cleanup.report);
        std::string details = "LocalService station-DACL bootstrap did not confirm preparation; report=";
        for (wchar_t ch : report)
            details.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
        throw std::runtime_error(details);
    }
    for (int attempt = 0; attempt < 100; ++attempt) {
        Check(QueryServiceStatus(cleanup.service, &bootstrap_status),
            "QueryServiceStatus(after LocalService station-DACL bootstrap)");
        if (bootstrap_status.dwCurrentState == SERVICE_STOPPED) break;
        Sleep(50);
    }
    if (bootstrap_status.dwCurrentState != SERVICE_STOPPED)
        throw std::runtime_error("LocalService station-DACL bootstrap did not stop");
    // Return the disposable service to the actual restricted-SID configuration.
    // This is test-only and does not alter any shipped service configuration.
    sid_info.dwServiceSidType = SERVICE_SID_TYPE_RESTRICTED;
    Check(ChangeServiceConfig2W(cleanup.service, SERVICE_CONFIG_SERVICE_SID_INFO, &sid_info),
        "ChangeServiceConfig2W(restricted service SID AppContainer proof)");

    DWORD needed = 0;
    const BOOL sizing_ok = QueryServiceConfig2W(cleanup.service,
        SERVICE_CONFIG_SERVICE_SID_INFO, nullptr, 0, &needed);
    const DWORD sizing_error = GetLastError();
    if (sizing_ok || sizing_error != ERROR_INSUFFICIENT_BUFFER ||
        needed < sizeof(SERVICE_SID_INFO))
        throw std::runtime_error("service SID configuration query sizing failed with Win32 error " +
            std::to_string(sizing_error));
    std::vector<BYTE> config(needed);
    Check(QueryServiceConfig2W(cleanup.service, SERVICE_CONFIG_SERVICE_SID_INFO,
        config.data(), static_cast<DWORD>(config.size()), &needed), "QueryServiceConfig2W");
    if (config.size() < sizeof(SERVICE_SID_INFO))
        throw std::runtime_error("QueryServiceConfig2W returned a buffer too small for SERVICE_SID_INFO");
    auto actual_config = reinterpret_cast<SERVICE_SID_INFO*>(config.data());
    if (actual_config->dwServiceSidType != SERVICE_SID_TYPE_RESTRICTED)
        throw std::runtime_error("SCM did not retain SERVICE_SID_TYPE_RESTRICTED for the AppContainer proof");
    DWORD program_data_required=GetEnvironmentVariableW(L"ProgramData",nullptr,0);
    if(!program_data_required) {
        const DWORD error=GetLastError();
        throw std::runtime_error("ProgramData environment variable is unavailable; Win32 error "+
            std::to_string(error));
    }
    std::vector<wchar_t> program_data_buffer(program_data_required);
    DWORD program_data_length=0;
    for (;;) {
        program_data_length=GetEnvironmentVariableW(L"ProgramData",program_data_buffer.data(),
            static_cast<DWORD>(program_data_buffer.size()));
        if(!program_data_length) {
            const DWORD error=GetLastError();
            throw std::runtime_error("ProgramData environment variable read failed; Win32 error "+
                std::to_string(error));
        }
        if(static_cast<size_t>(program_data_length)<program_data_buffer.size()) break;
        if(program_data_length==MAXDWORD)
            throw std::runtime_error("ProgramData environment variable length overflowed");
        program_data_buffer.resize(static_cast<size_t>(program_data_length)+1);
    }
    const std::wstring program_data(program_data_buffer.data(),program_data_length);
    cleanup.staging_parent = program_data + L"\\midSundayRestoreProbe_" + unique;
    cleanup.staging_root = cleanup.staging_parent + L"\\staging";
    EnableRestorePrivilege();
    ScopedTokenHandle harness_token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &harness_token.value), "OpenProcessToken(harness staging identity)");
    const std::wstring harness_sid = TokenUserSid(harness_token.value);
    harness_token.CloseChecked("CloseHandle(harness staging identity token)");
    // The AppContainer must traverse every protected ancestor on the way to
    // its executable and private staging root. Grant its exact package SID
    // traverse-only access on both levels; do not grant enumeration or inherit
    // access to sibling content.
    CreateProtectedDirectory(cleanup.staging_parent, service_sid, harness_sid, true, package_sid_text);
    CreateProtectedDirectory(cleanup.staging_root, service_sid, harness_sid, false,
        package_sid_text, true);
    VerifyProtectedDirectory(cleanup.staging_parent, service_sid, harness_sid, true, package_sid_text);
    VerifyProtectedDirectory(cleanup.staging_root, service_sid, harness_sid, false,
        package_sid_text, true);

    // The workflow initially places the fixture in the interactive runner's
    // temporary directory. LocalService must not depend on that user's TEMP ACL
    // to open an executable. Copy it into
    // the already-verified service staging root, whose protected DACL grants
    // only LocalService, this service SID, SYSTEM, and the harness.
    const std::wstring service_minimal_peer = cleanup.staging_root + L"\\appcontainer-minimal-peer.exe";
    Check(CopyFileW(minimal_peer.c_str(), service_minimal_peer.c_str(), TRUE),
        "CopyFileW(minimal AppContainer control into protected service staging)");
    SetAndVerifyAppContainerExecutableFileSecurity(service_minimal_peer, service_sid, harness_sid, package_sid_text);
    const std::wstring service_fixture = cleanup.staging_root + L"\\appcontainer-fixture.exe";
    Check(CopyFileW(fixture.c_str(), service_fixture.c_str(), TRUE),
        "CopyFileW(AppContainer fixture into protected service staging)");
    const std::wstring worker_source = (std::filesystem::path(executable).parent_path() / L"midsunday-restore-worker.exe").wstring();
    const std::wstring service_worker = cleanup.staging_root + L"\\restore-worker.exe";
    Check(CopyFileW(worker_source.c_str(), service_worker.c_str(), TRUE),
        "CopyFileW(Rust Restore Worker into protected service staging)");
    SetAndVerifyAppContainerExecutableFileSecurity(service_fixture, service_sid, harness_sid, package_sid_text);
    SetAndVerifyAppContainerExecutableFileSecurity(service_worker, service_sid, harness_sid, package_sid_text);
    {
        // This code runs in the harness process, not inside the LocalService
        // service process. AppendServiceReport uses the service-only
        // g_report_path, which is intentionally unset in this process.
        std::wofstream worker_acl_report(std::filesystem::path(cleanup.report), std::ios::app);
        if (!worker_acl_report)
            throw std::runtime_error("cannot append Worker executable ACL proof to harness report");
        worker_acl_report << L"worker-executable-acl=verified;appcontainer-read-execute=1\n";
        worker_acl_report.flush();
        if (!worker_acl_report)
            throw std::runtime_error("cannot flush Worker executable ACL proof to harness report");
    }
    const std::wstring service_binary = Quote(executable) + L" --service " + Quote(unique) + L" " +
        Quote(cleanup.report) + L" " + Quote(cleanup.staging_root) + L" " + Quote(cleanup.peer_user_sid) + L" " + Quote(service_fixture);
    Check(ChangeServiceConfigW(cleanup.service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
        service_binary.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr),
        "ChangeServiceConfigW(staging path)");
    Check(StartServiceW(cleanup.service, 0, nullptr), "StartServiceW");
    std::wstring report;
    bool broker_ready = false;
    for (int i = 0; i < 300; ++i) {
        report = ReadFile(cleanup.report);
        if (report.find(L"broker-ready=1") != std::wstring::npos) {
            broker_ready = true;
            break;
        }
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(cleanup.service, &status))
            throw std::runtime_error("QueryServiceStatus failed while waiting for broker rendezvous");
        if (status.dwCurrentState == SERVICE_STOPPED) {
            std::string details = "service stopped before harness broker rendezvous; report=";
            for (wchar_t ch : report) details.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
            throw std::runtime_error(details);
        }
        Sleep(100);
    }
    if (!broker_ready)
        throw std::runtime_error("timed out waiting for restricted LocalService broker rendezvous");
    const std::wstring desktop_prefix = L"system-broker-desktop-path=";
    const size_t desktop_position = report.find(desktop_prefix);
    if (desktop_position == std::wstring::npos)
        throw std::runtime_error("LocalService report omitted the exact AppContainer desktop path for the SYSTEM broker");
    const size_t desktop_value_start = desktop_position + desktop_prefix.size();
    const size_t desktop_value_end = report.find_first_of(L"\r\n", desktop_value_start);
    const std::wstring broker_desktop_path = report.substr(desktop_value_start,
        desktop_value_end == std::wstring::npos ? std::wstring::npos :
        desktop_value_end - desktop_value_start);
    // Keep a genuine, unrestricted LocalService service process alive while the
    // SYSTEM broker tests its primary token as the effective caller. This is a
    // separate disposable service; the Restore service token is never altered.
    cleanup.bootstrap_token_keeper_service_name = L"midSundayRestoreBootstrapTokenKeeper_" +
        std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());
    const std::wstring keeper_report = cleanup.report + L".bootstrap-token-keeper";
    const std::wstring keeper_command = Quote(executable) + L" --service " +
        Quote(cleanup.bootstrap_token_keeper_service_name) + L" " + Quote(keeper_report) +
        L" " + Quote(L"") + L" " + Quote(L"") + L" " + Quote(L"") +
        L" --hold-bootstrap-token";
    cleanup.bootstrap_token_keeper_service = CreateServiceW(cleanup.manager,
        cleanup.bootstrap_token_keeper_service_name.c_str(),
        cleanup.bootstrap_token_keeper_service_name.c_str(),
        SERVICE_CHANGE_CONFIG | SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE | READ_CONTROL | WRITE_DAC,
        SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
        keeper_command.c_str(), nullptr, nullptr, nullptr,
        L"NT AUTHORITY\\LocalService", nullptr);
    Check(cleanup.bootstrap_token_keeper_service != nullptr,
        "CreateServiceW(LocalService bootstrap token keeper)");
    SERVICE_SID_INFO keeper_sid_info{};
    keeper_sid_info.dwServiceSidType = SERVICE_SID_TYPE_UNRESTRICTED;
    Check(ChangeServiceConfig2W(cleanup.bootstrap_token_keeper_service,
        SERVICE_CONFIG_SERVICE_SID_INFO, &keeper_sid_info),
        "ChangeServiceConfig2W(unrestricted bootstrap token keeper service SID)");
    ApplyAndVerifyServiceObjectDacl(cleanup.bootstrap_token_keeper_service);
    Check(StartServiceW(cleanup.bootstrap_token_keeper_service, 0, nullptr),
        "StartServiceW(LocalService bootstrap token keeper)");
    bool keeper_ready = false;
    for (int attempt = 0; attempt < 150; ++attempt) {
        const std::wstring keeper_state = ReadFile(keeper_report);
        SERVICE_STATUS_PROCESS keeper_status{};
        DWORD keeper_status_bytes = 0;
        Check(QueryServiceStatusEx(cleanup.bootstrap_token_keeper_service,
            SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE*>(&keeper_status),
            sizeof(keeper_status), &keeper_status_bytes),
            "QueryServiceStatusEx(LocalService bootstrap token keeper)");
        if (keeper_state.find(L"bootstrap-token-keeper=ready;user=S-1-5-19;") != std::wstring::npos &&
            keeper_status.dwCurrentState == SERVICE_RUNNING && keeper_status.dwProcessId != 0) {
            keeper_ready = true;
            break;
        }
        if (keeper_status.dwCurrentState == SERVICE_STOPPED) break;
        Sleep(100);
    }
    if (!keeper_ready)
        throw std::runtime_error("genuine LocalService bootstrap token keeper did not become SCM-verified RUNNING");
    (void)RunSystemBrokerAppContainerProbe(cleanup, package_sid_text, service_sid,
        cleanup.staging_root, broker_desktop_path, service_worker,
        cleanup.bootstrap_token_keeper_service_name);
    SERVICE_STATUS keeper_stop_status{};
    Check(ControlService(cleanup.bootstrap_token_keeper_service, SERVICE_CONTROL_STOP,
        &keeper_stop_status), "ControlService(stop LocalService bootstrap token keeper)");
    bool keeper_stopped = false;
    for (int attempt = 0; attempt < 100; ++attempt) {
        Check(QueryServiceStatus(cleanup.bootstrap_token_keeper_service, &keeper_stop_status),
            "QueryServiceStatus(LocalService bootstrap token keeper stop)");
        if (keeper_stop_status.dwCurrentState == SERVICE_STOPPED) {
            keeper_stopped = true;
            break;
        }
        Sleep(50);
    }
    if (!keeper_stopped)
        throw std::runtime_error("LocalService bootstrap token keeper did not stop after the broker comparison");
    Check(DeleteService(cleanup.bootstrap_token_keeper_service),
        "DeleteService(LocalService bootstrap token keeper)");
    Check(CloseServiceHandle(cleanup.bootstrap_token_keeper_service),
        "CloseServiceHandle(LocalService bootstrap token keeper)");
    cleanup.bootstrap_token_keeper_service = nullptr;
    cleanup.bootstrap_token_keeper_service_name.clear();

    for (int i = 0; i < 150; ++i) {
        report = ReadFile(cleanup.report);
        if (report.find(L"user=") != std::wstring::npos && report.find(L"pipe=ready") != std::wstring::npos) break;
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(cleanup.service, &status)) throw std::runtime_error("QueryServiceStatus failed while waiting for identity report");
        if (status.dwCurrentState == SERVICE_STOPPED) {
            std::string details = "test service stopped before producing identity report; SCM win32 exit=" +
                std::to_string(status.dwWin32ExitCode) + ", service-specific exit=" +
                std::to_string(status.dwServiceSpecificExitCode) + "; report=";
            for (wchar_t ch : report) details.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
            throw std::runtime_error(details);
        }
        Sleep(100);
    }
    if (report.find(L"user=") == std::wstring::npos || report.find(L"staging=created-read") == std::wstring::npos || report.find(L"pipe=ready") == std::wstring::npos)
        throw std::runtime_error("timed out waiting for service identity, staging marker, and pipe readiness");

    // Hosted Windows runners execute the harness elevated. A privileged token
    // can bypass ordinary DACL checks, so test the same user SID with a
    // restricted impersonation token that disables Administrators membership
    // and all privileges. This models an ordinary same-user process.
    const std::wstring appcontainer_private_root = cleanup.staging_root + L"\\appcontainer-private";
    const std::wstring appcontainer_private_marker = appcontainer_private_root + L"\\worker-marker.bin";
    VerifyPrivateAppContainerStagingDeniedForSameUser(
        appcontainer_private_root, appcontainer_private_marker);
    VerifyPrivateAppContainerStagingDeniedForSameUserProcess(
        executable, appcontainer_private_root, appcontainer_private_marker,
        cleanup.staging_root, cleanup.report);
    const std::wstring pipe_name = L"\\\\.\\pipe\\midSundayRestoreProbe_" + unique;
    cleanup.pipe_progress = std::wstring(temp) + unique + L"-pipe-progress.txt";
    CreatePeerProgressFile(cleanup.pipe_progress, cleanup.peer_user_sid);
    cleanup.unrelated_progress = std::wstring(temp) + unique + L"-unrelated-pipe-progress.txt";
    CreatePeerProgressFile(cleanup.unrelated_progress, cleanup.unrelated_user_sid);
    cleanup.disconnect_progress = std::wstring(temp) + unique + L"-disconnect-progress.txt";
    CreatePeerProgressFile(cleanup.disconnect_progress, cleanup.peer_user_sid);
    cleanup.malformed_progress = std::wstring(temp) + unique + L"-malformed-progress.txt";
    CreatePeerProgressFile(cleanup.malformed_progress, cleanup.peer_user_sid);
    cleanup.same_sid_progress = std::wstring(temp) + unique + L"-same-sid-hostile-progress.txt";
    CreatePeerProgressFile(cleanup.same_sid_progress, cleanup.peer_user_sid);
    const std::wstring denied_pipe_command = Quote(executable) + L" --pipe-denied-client " + Quote(pipe_name) + L" " +
        Quote(cleanup.unrelated_user_sid) + L" " + Quote(cleanup.unrelated_progress);
    const DWORD denied_pipe_exit = LaunchStandardUserPeer(executable, denied_pipe_command,
        cleanup.unrelated_username, cleanup.unrelated_password, cleanup.unrelated_progress);
    if (denied_pipe_exit != 0)
        throw std::runtime_error("unrelated local account was not denied by the named-pipe DACL");
    const std::wstring disconnect_command = Quote(executable) + L" --pipe-disconnect-client " + Quote(pipe_name) + L" " + Quote(cleanup.disconnect_progress);
    const DWORD disconnect_exit = LaunchStandardUserPeer(executable, disconnect_command,
        cleanup.peer_username, cleanup.peer_password, cleanup.disconnect_progress);
    if (disconnect_exit != 0) throw std::runtime_error("client disconnect-before-complete-frame probe failed");
    bool disconnect_rejected=false;
    for(int i=0;i<100;++i){report=ReadFile(cleanup.report);if(report.find(L"pipe=partial-disconnect-rejected")!=std::wstring::npos){disconnect_rejected=true;break;}Sleep(50);}
    if(!disconnect_rejected) {
        const std::wstring progress=ReadFile(cleanup.disconnect_progress);
        std::string detail;
        for(wchar_t c:progress)detail+=(c<=0x7f?static_cast<char>(c):'?');
        if(detail.empty())detail="<no disconnect-client checkpoints>";
        std::string service;
        for(wchar_t c:report)service+=(c<=0x7f?static_cast<char>(c):'?');
        if(service.empty())service="<empty service report>";
        throw std::runtime_error("service did not record rejection of the disconnected partial frame; client progress: "+detail+"; service report: "+service);
    }
    const std::wstring malformed_command = Quote(executable) + L" --pipe-malformed-client " + Quote(pipe_name) + L" " + Quote(cleanup.malformed_progress);
    const DWORD malformed_exit = LaunchStandardUserPeer(executable, malformed_command,
        cleanup.peer_username, cleanup.peer_password, cleanup.malformed_progress);
    if (malformed_exit != 0) throw std::runtime_error("malformed-frame client probe failed");
    bool malformed_rejected=false;
    for(int i=0;i<100;++i){report=ReadFile(cleanup.report);if(report.find(L"pipe=malformed-frame-rejected")!=std::wstring::npos){malformed_rejected=true;break;}Sleep(50);}
    if(!malformed_rejected)throw std::runtime_error("service did not record rejection of the malformed frame");
    const std::wstring pipe_service_sid = LookupServiceSid(g_service_name);
    const std::wstring pipe_command = Quote(executable) + L" --pipe-client " + Quote(pipe_name) + L" " +
        Quote(cleanup.peer_user_sid) + L" " + Quote(cleanup.pipe_progress) + L" " +
        Quote(pipe_service_sid) + L" " + Quote(cleanup.same_sid_progress);
    const DWORD pipe_exit = LaunchTrustedPipePeer(executable, pipe_command, cleanup.peer_username,
        cleanup.peer_password, cleanup.service, cleanup.report, cleanup.pipe_progress);
    if (pipe_exit != 0) {
        report = ReadFile(cleanup.report);
        const std::wstring client_progress = ReadFile(cleanup.pipe_progress);
        const auto diagnostic_text = [](const std::wstring& value) {
            std::string result;
            const size_t limit = value.size() < 12000 ? value.size() : 12000;
            for (size_t i = 0; i < limit; ++i) {
                const wchar_t ch = value[i];
                result.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
            }
            if (value.size() > limit) result += "...<truncated>";
            return result;
        };
        throw std::runtime_error("standard-user named-pipe client failed with exit code " +
            std::to_string(pipe_exit) + "; service report: " + diagnostic_text(report) +
            "; client progress: " + diagnostic_text(client_progress));
    }
    bool pipe_accepted=false;
    for(int i=0;i<100;++i){report=ReadFile(cleanup.report);if(report.find(L"pipe=accepted")!=std::wstring::npos){pipe_accepted=true;break;}Sleep(50);}
    if(!pipe_accepted)throw std::runtime_error("service did not confirm the intended pipe client token and ping acceptance");

    // The trusted client spawned this hostile child, so both processes inherit
    // the exact same user token and logon SID while retaining distinct process
    // object identities.
    const std::wstring same_sid_progress = ReadFile(cleanup.same_sid_progress);
    if (same_sid_progress.find(L"separate-hostile-process-started") == std::wstring::npos ||
        same_sid_progress.find(L"hostile-user-sid-verified") == std::wstring::npos ||
        same_sid_progress.find(L"hostile-logon-sid-verified") == std::wstring::npos ||
        same_sid_progress.find(L"client-request-sent") == std::wstring::npos ||
        same_sid_progress.find(L"hostile-process-rejected") == std::wstring::npos ||
        same_sid_progress.find(L"client-pong-verified") != std::wstring::npos)
        throw std::runtime_error("same-logon hostile child was not demonstrably rejected after sending a request");
    report = ReadFile(cleanup.report);
    if (report.find(L"pipe=accepted") == std::wstring::npos ||
        report.find(L"pipe=identity-rejected") == std::wstring::npos ||
        report.find(L"pipe=trusted-process-proof-complete") == std::wstring::npos)
        throw std::runtime_error("service did not prove trusted acceptance and hostile rejection");

    const auto count_report_lines = [&](const std::wstring& prefix) {
        size_t count=0;
        std::wistringstream input(report);
        std::wstring current;
        while (std::getline(input,current)) if (current.rfind(prefix,0)==0) ++count;
        return count;
    };
    if (count_report_lines(L"pipe-stage=compare-object-handles result=true")!=1 ||
        count_report_lines(L"pipe-stage=compare-object-handles result=false")!=1 ||
        count_report_lines(L"pipe=trusted-process-matched")!=1 ||
        count_report_lines(L"pipe=identity-rejected")!=1 ||
        count_report_lines(L"pipe-stage=pong-write result=true bytes=4 error=0")!=1)
        throw std::runtime_error("process-object proof did not record exactly one trusted match, one hostile mismatch, and one successful PONG");
    std::vector<DWORD> accepted_client_pids;
    std::vector<DWORD> rejected_client_pids;
    std::vector<DWORD> accepted_client_sessions;
    std::vector<std::wstring> accepted_client_logon_sids;
    {
        std::wistringstream identity_lines(report);
        std::wstring identity_line;
        while (std::getline(identity_lines, identity_line)) {
            if (identity_line.rfind(L"pipe-client-pid=", 0) == 0) {
                const std::wstring raw = identity_line.substr(16);
                size_t consumed = 0;
                const unsigned long value = std::stoul(raw, &consumed);
                if (consumed != raw.size() || value == 0 || value > MAXDWORD)
                    throw std::runtime_error("named-pipe client PID report is invalid");
                accepted_client_pids.push_back(static_cast<DWORD>(value));
            } else if (identity_line.rfind(L"pipe-client-session=", 0) == 0) {
                const std::wstring raw = identity_line.substr(20);
                size_t consumed = 0;
                const unsigned long value = std::stoul(raw, &consumed);
                if (consumed != raw.size() || value > MAXDWORD)
                    throw std::runtime_error("named-pipe client session report is invalid");
                accepted_client_sessions.push_back(static_cast<DWORD>(value));
            } else if (identity_line.rfind(L"pipe-client-logon-sid=", 0) == 0) {
                const std::wstring value = identity_line.substr(22);
                if (value.empty() || value.rfind(L"S-1-5-5-", 0) != 0)
                    throw std::runtime_error("named-pipe client logon SID report is missing or malformed");
                accepted_client_logon_sids.push_back(value);
            } else if (identity_line.rfind(L"pipe-rejected-client-pid=", 0) == 0) {
                const std::wstring raw = identity_line.substr(25);
                size_t consumed=0;
                const unsigned long value=std::stoul(raw,&consumed);
                if (consumed!=raw.size() || value==0 || value>MAXDWORD)
                    throw std::runtime_error("rejected named-pipe client PID report is invalid");
                rejected_client_pids.push_back(static_cast<DWORD>(value));
            }
        }
    }
    if (accepted_client_pids.size() != 1 || rejected_client_pids.size() != 1 ||
        accepted_client_sessions.size() != 1 || accepted_client_logon_sids.size() != 1 ||
        accepted_client_pids[0] == rejected_client_pids[0])
        throw std::runtime_error("service did not report distinct trusted and hostile process identities");
    const auto read_progress_pid = [](const std::wstring& progress,const std::wstring& key) {
        const size_t at=progress.find(key);
        if (at==std::wstring::npos) {
            std::string key_ascii;
            key_ascii.reserve(key.size());
            for (wchar_t character : key) {
                if (character > 0x7F)
                    throw std::runtime_error("process PID checkpoint key unexpectedly contains non-ASCII characters");
                key_ascii.push_back(static_cast<char>(character));
            }
            throw std::runtime_error("missing process PID checkpoint: " + key_ascii);
        }
        const size_t begin=at+key.size();
        const size_t end=progress.find_first_of(L"\r\n",begin);
        const std::wstring raw=progress.substr(begin,end==std::wstring::npos?end:end-begin);
        size_t consumed=0;
        const unsigned long value=std::stoul(raw,&consumed);
        if (consumed!=raw.size() || value==0 || value>MAXDWORD)
            throw std::runtime_error("invalid process PID checkpoint: "+std::string(key.begin(),key.end()));
        return static_cast<DWORD>(value);
    };
    if (read_progress_pid(ReadFile(cleanup.pipe_progress),L"client-process-pid=")!=accepted_client_pids[0] ||
        read_progress_pid(same_sid_progress,L"hostile-process-pid=")!=rejected_client_pids[0])
        throw std::runtime_error("service pipe-client PIDs do not match the independently recorded trusted and hostile process PIDs");
    std::wcout << L"pipe-intended-logon-sid=" << accepted_client_logon_sids[0] << L"\n";
    std::wcout << L"pipe-trusted-process-accepted=yes\n";
    std::wcout << L"pipe-same-logon-hostile-process-rejected=yes\n";
    std::wcout << L"pipe-proof=complete\n";

    // Surface the real SCM-created LocalService AppContainer diagnostics on
    // successful runs too. Previously these lines were only included in the
    // failure exception, hiding the result of the LowBox-token launch probe.
    const std::vector<std::wstring> appcontainer_diagnostic_prefixes = {
        L"localservice-nt-create-lowbox-token=" ,
        L"localservice-nt-lowbox-with-object-handles=",
        L"localservice-appcontainer-object-handle-package-directory=",
        L"localservice-appcontainer-object-handle-rpc-control-directory=",
        L"localservice-appcontainer-object-right-",
        L"localservice-appcontainer-object-dacl-accesscheck-",
        L"localservice-create-appcontainer-token-after-object-precreate=",
        L"localservice-lowbox-token-createprocessasuser=" ,
        L"localservice-create-appcontainer-token-query-source-handle=",
        L"localservice-create-appcontainer-token-caller-state;",
        L"localservice-create-appcontainer-token-source-disable-write-restricted=",
        L"localservice-create-appcontainer-token=" ,
        L"localservice-direct-appcontainer-create=" ,
        L"localservice-appcontainer-inherited-desktop=",
        L"localservice-added-user-sid-restricting-clone=",
        L"bootstrap-localservice-caller-isolation=",
        L"bootstrap-localservice-restricted-caller-control=",
        L"bootstrap-localservice-single-restricting-sid-control=",
        L"bootstrap-localservice-primary-process-caller-control=",
        L"bootstrap-localservice-primary-path-access=",
        L"bootstrap-create-appcontainer-token=",
        L"token-comparison-bootstrap-source=",
        L"token-comparison-scm-source=",
        L"localservice-asuser-appcontainer-source-token=",
        L"localservice-asuser-appcontainer-create=",
        // Surface the broker's actual source/child token snapshots. The
        // broker success marker alone does not reveal which launch path ran.
        L"token-snapshot-broker-source-scm-token=",
        L"token-snapshot-broker-bootstrap-localservice-caller-primary=",
        L"token-snapshot-broker-bootstrap-localservice-caller-effective-thread=",
        L"token-snapshot-broker-bootstrap-localservice-single-restricting-sid-caller-",
        L"token-snapshot-broker-source-normalized-restricting-sids-clone=",
        L"token-snapshot-broker-effective-caller-system=",
        L"token-snapshot-broker-effective-caller-localservice=",
        L"token-snapshot-broker-effective-caller-system-source=",
        L"token-snapshot-broker-effective-caller-localservice-source=",
        L"token-snapshot-broker-child-appcontainer=",
        L"system-broker-lowbox-token-launch=",
        L"system-broker-impersonated-localservice-launch=",
        L"system-broker-profile-restricted-acl-control=",
        L"system-broker-localservice-registry-canary-read=",
        L"system-broker-appcontainer-registry-canary=",
        L"system-broker-appcontainer-registry-canary-cleanup=",
        L"system-broker-localservice-event-canary=",
        L"system-broker-appcontainer-event-canary=",
        L"system-broker-appcontainer-event-canary-cleanup=",
        L"system-broker-localservice-section-canary=",
        L"system-broker-appcontainer-section-canary=",
        L"system-broker-appcontainer-section-canary-cleanup=",
        L"system-broker-localservice-mutex-canary=",
        L"system-broker-appcontainer-mutex-canary=",
        L"system-broker-appcontainer-mutex-canary-cleanup=",
        L"system-broker-localservice-semaphore-canary=",
        L"system-broker-appcontainer-semaphore-canary=",
        L"system-broker-appcontainer-semaphore-canary-cleanup=",
        L"system-broker-localservice-waitable-timer-canary=",
        L"system-broker-appcontainer-waitable-timer-canary=",
        L"system-broker-appcontainer-waitable-timer-canary-cleanup=",
        L"system-broker-localservice-job-object-canary=",
        L"system-broker-restricted-token-dual-access-canary=",
        L"system-broker-profile-dacl-shape-canary=",
        L"system-broker-profile-object-dacl-canary=",
        L"system-broker-actual-profile-dacl-capture=",
        L"system-broker-profile-object-authz-crosscheck=",
        L"system-broker-profile-object-authz-initialization",
        L"system-broker-profile-registry-accesscheck=",
        L"system-broker-profile-registry-acl-control=",
        L"system-broker-profile-registry-all-access-acl-probe=",
        L"system-broker-profile-registry-authz=",
        L"system-broker-profile-registry-authz-service-sid-comparison=",
        L"system-broker-profile-registry-right=",
        L"system-broker-profile-registry-open-right=",
        L"system-broker-profile-authz-context-user=",
        L"system-broker-profile-authz-context-pre-impersonation=",
        L"system-broker-profile-authz-context-groups=",
        L"system-broker-profile-authz-context-restricted-sids=",
        L"system-broker-registry-authz-phase=",
            L"system-broker-registry-canary-phase=",
        L"system-broker-profile-registry-write-canary=",
        L"system-broker-source-service-identity=",
        L"system-broker-source-token-validation=",
        L"system-broker-source-token-acquisition=",
        L"system-broker-source-process-token-binding=",
        L"system-broker-pipe-dacl=",
        L"system-broker-pipe-peer-authentication=",
        L"system-broker-pipe-negative-counts=",
        L"system-broker-pipe-hostile-process-rejections=",
        L"system-broker-pipe-handshake-negative=",
        L"system-broker-pipe-handshake-negative-count=",
        L"system-broker-pipe-protocol-negative=",
        L"system-broker-pipe-client-disconnect=",
        L"system-broker-pipe-protocol-negative-count=",
        L"system-broker-rust-protocol-transport=",
        L"system-broker-scm-source-service-validation=",
        L"system-broker-startup-argument-validation=",
        L"system-broker-actual-profile-dacl-accesscheck=",
        L"system-broker-appcontainer-job-object-canary=",
        L"system-broker-appcontainer-job-object-canary-cleanup=",
        L"system-broker-staging-path-pin-before-child=",
        L"system-broker-staging-path-pin-after-child=",
        L"system-broker-appcontainer-fixture-job-before-resume=",
        L"system-broker-appcontainer-fixture-launch=",
        L"system-broker-appcontainer-fixture-job-close=",
        L"system-broker-worker-held-open=",
        L"system-broker-rust-worker-owner-crash-ready=",
        L"system-broker-worker-stdio=",
        L"system-broker-worker-stdio-completed=",
        L"system-broker-production-worker-token=",
        L"system-broker-worker-response=validated;",
        L"system-broker-pipe-response=sent;",
        L"system-broker-pipe-response-ack=accepted;",
        L"system-broker-pipe-response-ack-timeout=",
        L"system-broker-pipe-response-ack-malformed=",
        L"system-broker-worker-cleanup=",
        L"system-broker=passed",
        L"system-broker=failed"
    };
    {
        std::wistringstream diagnostic_lines(report);
        std::wstring diagnostic_line;
        while (std::getline(diagnostic_lines, diagnostic_line)) {
            for (const auto& prefix : appcontainer_diagnostic_prefixes) {
                if (diagnostic_line.rfind(prefix, 0) == 0) {
                    std::wcout << L"APPCONTAINER-DIAGNOSTIC: "
                               << diagnostic_line << L"\n";
                    break;
                }
            }
        }
    }

    // The LocalService LowBox route is an authoritative part of this Windows
    // security proof, not optional diagnostic output. Require exactly one
    // successful token-construction record and one complete child-execution
    // record before the broader service/pipe proof can pass.
    const auto find_report_line = [&report](const std::wstring& prefix) {
        std::wistringstream input(report);
        std::wstring current;
        while (std::getline(input, current))
            if (current.rfind(prefix, 0) == 0) return current;
        return std::wstring();
    };
    const std::wstring broker_hostile_rejections =
        find_report_line(L"system-broker-pipe-hostile-process-rejections=");
    if (count_report_lines(L"system-broker-pipe-hostile-process-rejections=") != 1 ||
        broker_hostile_rejections != L"system-broker-pipe-hostile-process-rejections=1")
        throw std::runtime_error("SYSTEM broker did not record exactly one hostile same-token process-object rejection");

    // The broker performs and validates one rejection in each category
    // before writing its aggregate count. Its per-event appends share a report
    // file with the service and may race, so use the broker-authored aggregate
    // as the classification proof rather than requiring every individual
    // broker line to survive concurrent appends.
    if (count_report_lines(L"system-broker-pipe-handshake-negative-count=3") != 1)
        throw std::runtime_error("SYSTEM broker did not confirm exactly three malformed-handshake rejections");

    // The LocalService client writes its three observations to a dedicated
    // sidecar because SYSTEM broker and LocalService otherwise append to the
    // same report concurrently. Keep exact-one checks; do not weaken the proof.
    std::wstring handshake_client_report;
    const auto count_handshake_client_lines = [&handshake_client_report](const std::wstring& prefix) {
        size_t count = 0;
        std::wistringstream input(handshake_client_report);
        std::wstring current;
        while (std::getline(input, current))
            if (current.rfind(prefix, 0) == 0) ++count;
        return count;
    };
    const ULONGLONG handshake_client_deadline = GetTickCount64() + 5000;
    do {
        handshake_client_report = ReadFile(cleanup.report + L".handshake-client");
        if (count_handshake_client_lines(L"broker-pipe-client-handshake-negative=short-frame;connection-closed;response-bytes=0") == 1 &&
            count_handshake_client_lines(L"broker-pipe-client-handshake-negative=malformed-frame;connection-closed;response-bytes=0") == 1 &&
            count_handshake_client_lines(L"broker-pipe-client-handshake-negative=transport-oversized-frame;connection-closed;response-bytes=0") == 1)
            break;
        Sleep(25);
    } while (GetTickCount64() < handshake_client_deadline);
    if (count_handshake_client_lines(L"broker-pipe-client-handshake-negative=short-frame;connection-closed;response-bytes=0") != 1 ||
        count_handshake_client_lines(L"broker-pipe-client-handshake-negative=malformed-frame;connection-closed;response-bytes=0") != 1 ||
        count_handshake_client_lines(L"broker-pipe-client-handshake-negative=transport-oversized-frame;connection-closed;response-bytes=0") != 1)
        throw std::runtime_error("LocalService client did not confirm closure without response bytes for all three malformed handshakes");

    if (count_report_lines(L"system-broker-pipe-client-disconnect=before-frame;rejected=1;worker-launches=0;worker-response-bytes=0") != 1)
        throw std::runtime_error("SYSTEM broker did not reject exactly one authenticated client disconnect before a protocol frame without launching a Worker or sending a response");

    const std::wstring protocol_negative_record =
        find_report_line(L"system-broker-pipe-protocol-negative=");
    const size_t protocol_negative_total =
        count_report_lines(L"system-broker-pipe-protocol-negative=");
    const size_t protocol_wrong_nonce =
        count_report_lines(L"system-broker-pipe-protocol-negative=wrong-nonce;");
    const size_t protocol_unsupported_version =
        count_report_lines(L"system-broker-pipe-protocol-negative=unsupported-version;");
    const size_t protocol_unsupported_operation =
        count_report_lines(L"system-broker-pipe-protocol-negative=unsupported-operation;");
    const size_t protocol_status_operation =
        count_report_lines(L"system-broker-pipe-protocol-negative=status-operation-not-authorized;");
    const size_t protocol_zero_request_id =
        count_report_lines(L"system-broker-pipe-protocol-negative=zero-request-id;");
    const size_t protocol_malformed_magic =
        count_report_lines(L"system-broker-pipe-protocol-negative=malformed-magic;");
    const size_t protocol_short_frame =
        count_report_lines(L"system-broker-pipe-protocol-negative=short-frame;");
    const size_t protocol_oversized_frame =
        count_report_lines(L"system-broker-pipe-protocol-negative=oversized-frame;");
    const size_t protocol_transport_oversized_frame =
        count_report_lines(L"system-broker-pipe-protocol-negative=transport-oversized-frame;");
    const bool protocol_negative_records_valid =
        count_report_lines(L"system-broker-pipe-frame-timeout=expired;rejected=1;worker-launches=0;worker-response-bytes=0") == 2 &&
        protocol_negative_total == 11 &&
        protocol_negative_record ==
            L"system-broker-pipe-protocol-negative=wrong-nonce;rejected=1;worker-launches=0;response-bytes=0" &&
        protocol_wrong_nonce == 1 &&
        count_report_lines(L"system-broker-pipe-protocol-negative=stale-session-replay;rejected=1;worker-launches=0;response-bytes=0") == 1 &&
        protocol_unsupported_version == 1 &&
        protocol_unsupported_operation == 1 &&
        protocol_status_operation == 1 &&
        protocol_zero_request_id == 1 &&
        protocol_malformed_magic == 1 &&
        count_report_lines(L"system-broker-pipe-protocol-negative=response-ack-replay-as-request;rejected=1;worker-launches=0;response-bytes=0") == 1 &&
        protocol_short_frame == 1 &&
        protocol_oversized_frame == 1 &&
        protocol_transport_oversized_frame == 1 &&
        count_report_lines(L"system-broker-pipe-protocol-negative-count=11") == 1;
    if (!protocol_negative_records_valid) {
        throw std::runtime_error(
            "SYSTEM broker protocol-negative report mismatch;total=" +
            std::to_string(protocol_negative_total) +
            ";wrong-nonce=" + std::to_string(protocol_wrong_nonce) +
            ";stale-session-replay=" + std::to_string(count_report_lines(L"system-broker-pipe-protocol-negative=stale-session-replay;")) +
            ";unsupported-version=" + std::to_string(protocol_unsupported_version) +
            ";unsupported-operation=" + std::to_string(protocol_unsupported_operation) +
            ";status-operation=" + std::to_string(protocol_status_operation) +
            ";zero-request-id=" + std::to_string(protocol_zero_request_id) +
            ";malformed-magic=" + std::to_string(protocol_malformed_magic) +
            ";short-frame=" + std::to_string(protocol_short_frame) +
            ";oversized-frame=" + std::to_string(protocol_oversized_frame) +
            ";transport-oversized-frame=" + std::to_string(protocol_transport_oversized_frame) +
            ";frame-timeout=" + std::to_string(count_report_lines(L"system-broker-pipe-frame-timeout=expired;")) +
            ";first-record=" + std::string(protocol_negative_record.begin(), protocol_negative_record.end()));
    }

    const std::wstring rust_transport_record =
        find_report_line(L"system-broker-rust-protocol-transport=");
    const std::wstring rust_transport_prefix =
        L"system-broker-rust-protocol-transport=accepted;operation=ping;frame-bytes=36;worker-request-bytes=";
    if (count_report_lines(L"system-broker-rust-protocol-transport=") != 7 ||
        rust_transport_record.rfind(rust_transport_prefix, 0) != 0 ||
        rust_transport_record.size() <= rust_transport_prefix.size() ||
        rust_transport_record.substr(rust_transport_prefix.size()).find_first_not_of(L"0123456789") != std::wstring::npos ||
        std::stoul(rust_transport_record.substr(rust_transport_prefix.size())) == 0)
        throw std::runtime_error("SYSTEM broker did not accept exactly six Rust-generated Ping frames and produce bounded Worker requests");
    const std::wstring worker_launch_record =
        find_report_line(L"system-broker-worker-native-launch=");
    if (count_report_lines(L"system-broker-worker-native-launch=") != 7 ||
        worker_launch_record != L"system-broker-worker-native-launch=created-suspended;explicit-handle-list=3;job-contained-before-resume=1;kill-on-close=1")
        throw std::runtime_error("Rust Worker was not created suspended with an explicit three-handle list and verified Job Object containment");
    const std::wstring worker_stdio_record =
        find_report_line(L"system-broker-worker-stdio=");
    const std::wstring worker_stdio_prefix =
        L"system-broker-worker-stdio=accepted;request-bytes=";
    if (count_report_lines(L"system-broker-worker-stdio=") != 1 ||
        worker_stdio_record.rfind(worker_stdio_prefix, 0) != 0 ||
        worker_stdio_record.find(L";response-bytes=") == std::wstring::npos ||
        worker_stdio_record.find(L";worker-live=1;hold-open-for-owner-crash=1") == std::wstring::npos)
        throw std::runtime_error("AppContainer Rust Worker did not complete its bounded stdio exchange and remain live for broker owner-crash proof");
    // The AppContainer Worker must use the higher-level token-construction
    // route from the SYSTEM broker, with the authenticated restricted
    // LocalService token as its source. A successful generic broker marker
    // alone is not sufficient evidence for this specific production path.
    const std::wstring production_worker_token_record =
        find_report_line(L"system-broker-production-worker-token=");
    const std::wstring expected_production_worker_token_record =
        L"system-broker-production-worker-token=create-appcontainer-token;caller=LocalSystem;source=restricted-LocalService;security-capabilities=provided;token=primary-appcontainer";
    if (count_report_lines(L"system-broker-production-worker-token=") != 7 ||
        production_worker_token_record != expected_production_worker_token_record)
        throw std::runtime_error(
            "SYSTEM broker did not prove six CreateAppContainerToken Worker tokens from the restricted LocalService source");

    // The service-side one-request client appends its final confirmation
    // independently of the SYSTEM broker's completion marker. Its final
    // duplicate-ACK and second-request checks can finish after the broker has
    // already published its aggregate record. Allow a bounded 60-second
    // handoff window so a loaded Windows runner can finish the duplicate-ACK
    // close observation and publish its final client record.
    // The requirement remains strict: exactly one well-formed client record
    // must be present before lifecycle validation can pass.
    const std::wstring one_request_client_prefix =
        L"broker-pipe-client-one-request-per-session=second-request-attempted=1;connection-closed=1;extra-response-bytes=0;worker-launches=1;";
    const std::wstring duplicate_ack_client_prefix =
        L"broker-pipe-client-response-ack-duplicate=attempted=1;connection-closed=1;extra-response-bytes=0;ack-accepted-count=1;owner-crash-worker-retained=1;";
    std::wstring lifecycle_client_report;
    const auto count_lifecycle_client_lines = [&lifecycle_client_report](const std::wstring& prefix) {
        size_t count = 0;
        std::wistringstream input(lifecycle_client_report);
        std::wstring current;
        while (std::getline(input, current))
            if (current.rfind(prefix, 0) == 0) ++count;
        return count;
    };
    // 1,200 bounded polls at 50 ms provide the documented 60-second
    // handoff window. The isolated sidecar prevents concurrent broker writes
    // from dropping or interleaving either LocalService confirmation.
    for (int attempt = 0; attempt < 1200; ++attempt) {
        lifecycle_client_report = ReadFile(cleanup.report + L".lifecycle-client");
        if (count_lifecycle_client_lines(one_request_client_prefix) == 1 &&
            count_lifecycle_client_lines(duplicate_ack_client_prefix) == 1)
            break;
        Sleep(50);
    }

    const size_t worker_response_validated_count =
        count_report_lines(L"system-broker-worker-response=validated;");
    const size_t pipe_response_sent_count =
        count_report_lines(L"system-broker-pipe-response=sent;");
    const size_t pipe_response_ack_count =
        count_report_lines(L"system-broker-pipe-response-ack=accepted;client-read-and-validated=1");
    const size_t worker_cleanup_count =
        count_report_lines(L"system-broker-worker-cleanup=");
    const size_t malformed_ack_log_position =
        report.find(L"system-broker-pipe-response-ack-malformed=");
    const size_t ack_timeout_log_position =
        report.find(L"system-broker-pipe-response-ack-timeout=");
    if (malformed_ack_log_position == std::wstring::npos ||
        ack_timeout_log_position == std::wstring::npos ||
        malformed_ack_log_position >= ack_timeout_log_position)
        throw std::runtime_error(
            "SYSTEM broker did not classify and log the malformed ACK before the later ACK timeout");
    if (worker_response_validated_count != 7 ||
        pipe_response_sent_count != 7 ||
        pipe_response_ack_count != 1 ||
        worker_cleanup_count != 7 ||
        count_report_lines(L"system-broker-pipe-response-ack-timeout=expired;rejected=1;worker-terminated=1;") != 1 ||
        count_report_lines(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-frame=oversized;ack-bytes-at-least=4;retry=0") != 1 ||
        count_report_lines(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=1;retry=0") != 1 ||
        count_report_lines(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=4;retry=0") != 1 ||
        count_report_lines(L"broker-pipe-client-response-ack-wrong-content=connection-closed;extra-response-bytes=0;worker-terminated=1") != 1 ||
        count_report_lines(L"system-broker-pipe-response-ack-disconnect=rejected=1;worker-terminated=1;") != 1 ||
        count_report_lines(L"broker-pipe-client-response-ack-disconnect=connection-closed;response-validated=1;ack-sent=0;worker-terminated=1") != 1 ||
        count_report_lines(L"broker-pipe-client-response-ack-partial=connection-closed;extra-response-bytes=0;worker-terminated=1") != 1 ||
        count_lifecycle_client_lines(duplicate_ack_client_prefix) != 1 ||
        count_report_lines(L"system-broker-pipe-session=one-request-completed;additional-request-processing=0;connection-closed=1;worker-launches=1") != 1 ||
        count_lifecycle_client_lines(one_request_client_prefix) != 1) {
        throw std::runtime_error(
            "SYSTEM broker response lifecycle counts: validated=" +
            std::to_string(worker_response_validated_count) +
            ";sent=" + std::to_string(pipe_response_sent_count) +
            ";acknowledged=" + std::to_string(pipe_response_ack_count) +
            ";cleanup=" + std::to_string(worker_cleanup_count) +
            ";ack-timeout=" + std::to_string(count_report_lines(L"system-broker-pipe-response-ack-timeout=expired;rejected=1;worker-terminated=1;")) +
            ";ack-oversized=" + std::to_string(count_report_lines(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-frame=oversized;ack-bytes-at-least=4;retry=0")) +
            ";ack-one-byte=" + std::to_string(count_report_lines(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=1;retry=0")) +
            ";ack-three-byte=" + std::to_string(count_report_lines(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=3;retry=0")) +
            ";ack-four-byte=" + std::to_string(count_report_lines(L"system-broker-pipe-response-ack-malformed=rejected=1;worker-terminated=1;ack-bytes=4;retry=0")) +
            ";wrong-content-client=" + std::to_string(count_report_lines(L"broker-pipe-client-response-ack-wrong-content=connection-closed;extra-response-bytes=0;worker-terminated=1")) +
            ";disconnect-broker=" + std::to_string(count_report_lines(L"system-broker-pipe-response-ack-disconnect=rejected=1;worker-terminated=1;")) +
            ";disconnect-client=" + std::to_string(count_report_lines(L"broker-pipe-client-response-ack-disconnect=connection-closed;response-validated=1;ack-sent=0;worker-terminated=1")) +
            ";partial-client=" + std::to_string(count_report_lines(L"broker-pipe-client-response-ack-partial=connection-closed;extra-response-bytes=0;worker-terminated=1")) +
            ";duplicate-client=" + std::to_string(count_lifecycle_client_lines(duplicate_ack_client_prefix)) +
            ";one-request-broker=" + std::to_string(count_report_lines(L"system-broker-pipe-session=one-request-completed;additional-request-processing=0;connection-closed=1;worker-launches=1")) +
            ";one-request-client=" + std::to_string(count_lifecycle_client_lines(one_request_client_prefix)));
    }
    const std::wstring bootstrap_token_comparison_record =
        find_report_line(L"token-comparison-bootstrap-source=");
    const std::wstring scm_token_comparison_record =
        find_report_line(L"token-comparison-scm-source=");
    if (count_report_lines(L"token-comparison-bootstrap-source=") != 1 ||
        count_report_lines(L"token-comparison-scm-source=") != 1 ||
        bootstrap_token_comparison_record.empty() ||
        scm_token_comparison_record.empty())
        throw std::runtime_error("full bootstrap-versus-SCM token comparison evidence is missing or duplicated");
    const auto token_comparison_field = [](const std::wstring& record,
            const std::wstring& field) {
        const std::wstring marker = field + L"=";
        const size_t start = record.find(marker);
        if (start == std::wstring::npos) return std::wstring();
        const size_t value_start = start + marker.size();
        const size_t end = record.find(L";", value_start);
        return record.substr(value_start,
            end == std::wstring::npos ? std::wstring::npos : end - value_start);
    };
    const std::vector<std::wstring> token_comparison_fields = {
        L"user", L"type", L"session", L"integrity-rid", L"owner",
        L"primary-group", L"groups", L"restricting-sids", L"capabilities",
        L"privileges", L"authentication-id", L"appcontainer", L"origin",
        L"default-dacl", L"elevation-type", L"elevation", L"ui-access",
        L"mandatory-policy", L"virtualization-allowed", L"virtualization-enabled",
        L"has-restrictions"
    };
    std::wstringstream token_comparison_result;
    token_comparison_result << L"APPCONTAINER-DIAGNOSTIC: token-comparison-bootstrap-vs-scm";
    for (const auto& field : token_comparison_fields) {
        const std::wstring bootstrap_value =
            token_comparison_field(bootstrap_token_comparison_record, field);
        const std::wstring scm_value =
            token_comparison_field(scm_token_comparison_record, field);
        if (bootstrap_value.empty() || scm_value.empty())
            throw std::runtime_error("token comparison omitted required field: " +
                std::string(field.begin(), field.end()));
        token_comparison_result << L";same-" << field << L"="
            << (bootstrap_value == scm_value ? L"1" : L"0");
    }
    std::wcout << token_comparison_result.str() << L"\n";

    // Registry isolation is a separate resource-class proof from the
    // filesystem canary. Require its positive control, both child denials,
    // and cleanup record explicitly; do not let the overall broker pass hide
    // a skipped or incomplete registry check.
    const std::wstring registry_source_record =
        find_report_line(L"system-broker-localservice-registry-canary-read=");
    const std::wstring registry_child_record =
        find_report_line(L"system-broker-appcontainer-registry-canary=");
    const std::wstring registry_cleanup_record =
        find_report_line(L"system-broker-appcontainer-registry-canary-cleanup=");
    if (count_report_lines(L"system-broker-localservice-registry-canary-read=") != 1 ||
        registry_source_record != L"system-broker-localservice-registry-canary-read=allowed;value-verified=1;win32=0")
        throw std::runtime_error("registry canary LocalService positive-control record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-registry-canary=") != 1 ||
        registry_child_record != L"system-broker-appcontainer-registry-canary=read-denied,write-denied;source-localservice-registry-canary=read-allowed;win32=5")
        throw std::runtime_error("registry canary AppContainer read/write denial record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-registry-canary-cleanup=") != 1 ||
        registry_cleanup_record != L"system-broker-appcontainer-registry-canary-cleanup=verified")
        throw std::runtime_error("registry canary cleanup record is missing or unsuccessful");
    const std::wstring event_source_record =
        find_report_line(L"system-broker-localservice-event-canary=");
    const std::wstring event_child_record =
        find_report_line(L"system-broker-appcontainer-event-canary=");
    const std::wstring event_cleanup_record =
        find_report_line(L"system-broker-appcontainer-event-canary-cleanup=");
    if (count_report_lines(L"system-broker-localservice-event-canary=") != 1 ||
        event_source_record != L"system-broker-localservice-event-canary=opened;query-sync=verified;modify=verified;win32=0")
        throw std::runtime_error("named event canary LocalService positive-control record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-event-canary=") != 1 ||
        event_child_record != L"system-broker-appcontainer-event-canary=query-sync-denied,modify-denied;source-localservice-event-canary=allowed;win32=5")
        throw std::runtime_error("named event canary AppContainer denial record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-event-canary-cleanup=") != 1 ||
        event_cleanup_record != L"system-broker-appcontainer-event-canary-cleanup=verified")
        throw std::runtime_error("named event canary cleanup record is missing or unsuccessful");
    const std::wstring section_source_record =
        find_report_line(L"system-broker-localservice-section-canary=");
    const std::wstring section_child_record =
        find_report_line(L"system-broker-appcontainer-section-canary=");
    const std::wstring section_cleanup_record =
        find_report_line(L"system-broker-appcontainer-section-canary-cleanup=");
    if (count_report_lines(L"system-broker-localservice-section-canary=") != 1 ||
        section_source_record != L"system-broker-localservice-section-canary=opened;map-read-write=verified;value-verified=1;win32=0")
        throw std::runtime_error("named section canary LocalService positive-control record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-section-canary=") != 1 ||
        section_child_record != L"system-broker-appcontainer-section-canary=map-read-denied,map-write-denied;source-localservice-section-canary=allowed;win32=5")
        throw std::runtime_error("named section canary AppContainer denial record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-section-canary-cleanup=") != 1 ||
        section_cleanup_record != L"system-broker-appcontainer-section-canary-cleanup=verified")
        throw std::runtime_error("named section canary cleanup record is missing or unsuccessful");
    const std::wstring mutex_source_record =
        find_report_line(L"system-broker-localservice-mutex-canary=");
    const std::wstring mutex_child_record =
        find_report_line(L"system-broker-appcontainer-mutex-canary=");
    const std::wstring mutex_cleanup_record =
        find_report_line(L"system-broker-appcontainer-mutex-canary-cleanup=");
    // The broker writes its final success marker only after the mutex
    // positive control, AppContainer denial check, and cleanup all complete.
    // Its individual LocalService record shares the report with concurrent
    // service appends and can be absent from this snapshot, so use the
    // broker-authored aggregate as the required positive-control proof.
    const std::wstring mutex_broker_record =
        find_report_line(L"system-broker=passed;");
    if (mutex_broker_record !=
        L"system-broker=passed;caller=LocalSystem;child=LocalService+AppContainer;source-restricting-sids=retained;job-contained;appcontainer-canary-read-write-denied;staging-marker=verified")
        throw std::runtime_error("named mutex positive control lacks the broker-authored aggregate success proof");
    if (count_report_lines(L"system-broker-localservice-mutex-canary=") > 1 ||
        (!mutex_source_record.empty() &&
         mutex_source_record != L"system-broker-localservice-mutex-canary=synchronize=verified;modify=verified;wait-release=verified;win32=0"))
        throw std::runtime_error("named mutex canary LocalService positive-control record is malformed or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-mutex-canary=") != 1 ||
        mutex_child_record != L"system-broker-appcontainer-mutex-canary=synchronize-denied,modify-denied;source-localservice-mutex-canary=allowed;win32=5")
        throw std::runtime_error("named mutex canary AppContainer denial record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-mutex-canary-cleanup=") != 1 ||
        mutex_cleanup_record != L"system-broker-appcontainer-mutex-canary-cleanup=verified")
        throw std::runtime_error("named mutex canary cleanup record is missing or unsuccessful");

    const std::wstring semaphore_source_record = find_report_line(L"system-broker-localservice-semaphore-canary=");
    const std::wstring semaphore_child_record = find_report_line(L"system-broker-appcontainer-semaphore-canary=");
    const std::wstring semaphore_cleanup_record = find_report_line(L"system-broker-appcontainer-semaphore-canary-cleanup=");
    if (count_report_lines(L"system-broker-localservice-semaphore-canary=") != 1 ||
        semaphore_source_record != L"system-broker-localservice-semaphore-canary=synchronize=verified;modify=verified;wait-release=verified;previous-count=0;win32=0")
        throw std::runtime_error("named semaphore canary LocalService positive-control record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-semaphore-canary=") != 1 ||
        semaphore_child_record != L"system-broker-appcontainer-semaphore-canary=synchronize-denied,modify-denied;source-localservice-semaphore-canary=allowed;win32=5")
        throw std::runtime_error("named semaphore canary AppContainer denial record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-semaphore-canary-cleanup=") != 1 ||
        semaphore_cleanup_record != L"system-broker-appcontainer-semaphore-canary-cleanup=verified")
        throw std::runtime_error("named semaphore canary cleanup record is missing or unsuccessful");

    const std::wstring waitable_timer_source_record = find_report_line(L"system-broker-localservice-waitable-timer-canary=");
    const std::wstring waitable_timer_child_record = find_report_line(L"system-broker-appcontainer-waitable-timer-canary=");
    const std::wstring waitable_timer_cleanup_record = find_report_line(L"system-broker-appcontainer-waitable-timer-canary-cleanup=");
    // The broker's checked success marker is authoritative for the LocalService
    // positive control: CreateAndVerifyWaitableTimerCanary throws unless open,
    // modify, SetWaitableTimer, and wait all succeed. The broker and service
    // append to the same report concurrently, so this individual source record
    // can be lost even when the broker's complete canary phase passed.
    const std::wstring waitable_timer_broker_record = find_report_line(L"system-broker=passed;");
    if (waitable_timer_broker_record !=
        L"system-broker=passed;caller=LocalSystem;child=LocalService+AppContainer;source-restricting-sids=retained;job-contained;appcontainer-canary-read-write-denied;staging-marker=verified")
        throw std::runtime_error("named waitable timer positive control lacks the broker-authored aggregate success proof");
    if (!waitable_timer_source_record.empty() &&
        waitable_timer_source_record != L"system-broker-localservice-waitable-timer-canary=synchronize=verified;modify=verified;set-wait=verified;win32=0")
        throw std::runtime_error("named waitable timer canary LocalService positive-control record is malformed or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-waitable-timer-canary=") != 1 ||
        waitable_timer_child_record != L"system-broker-appcontainer-waitable-timer-canary=synchronize-denied,modify-denied;source-localservice-waitable-timer-canary=allowed;win32=5")
        throw std::runtime_error("named waitable timer canary AppContainer denial record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-waitable-timer-canary-cleanup=") != 1 ||
        waitable_timer_cleanup_record != L"system-broker-appcontainer-waitable-timer-canary-cleanup=verified")
        throw std::runtime_error("named waitable timer canary cleanup record is missing or unsuccessful");

    const std::wstring job_object_source_record = find_report_line(L"system-broker-localservice-job-object-canary=");
    const std::wstring job_object_child_record = find_report_line(L"system-broker-appcontainer-job-object-canary=");
    const std::wstring job_object_cleanup_record = find_report_line(L"system-broker-appcontainer-job-object-canary-cleanup=");
    // The broker's aggregate success marker is authoritative for the
    // LocalService positive control: CreateAndVerifyJobObjectCanary throws
    // unless query and set-attributes both succeed. The broker and service
    // append to the same report concurrently, so the individual source record
    // can be lost even when the broker's complete canary phase passed.
    const std::wstring job_object_broker_record = find_report_line(L"system-broker=passed;");
    if (job_object_broker_record !=
        L"system-broker=passed;caller=LocalSystem;child=LocalService+AppContainer;source-restricting-sids=retained;job-contained;appcontainer-canary-read-write-denied;staging-marker=verified")
        throw std::runtime_error("named job object positive control lacks the broker-authored aggregate success proof");
    if (!job_object_source_record.empty() &&
        job_object_source_record != L"system-broker-localservice-job-object-canary=query=verified;set-attributes=verified;win32=0")
        throw std::runtime_error("named job object canary LocalService positive-control record is malformed or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-job-object-canary=") != 1 ||
        job_object_child_record != L"system-broker-appcontainer-job-object-canary=query-denied,set-attributes-denied;source-localservice-job-object-canary=allowed;win32=5")
        throw std::runtime_error("named job object canary AppContainer denial record is missing or unsuccessful");
    if (count_report_lines(L"system-broker-appcontainer-job-object-canary-cleanup=") != 1 ||
        job_object_cleanup_record != L"system-broker-appcontainer-job-object-canary-cleanup=verified")
        throw std::runtime_error("named job object canary cleanup record is missing or unsuccessful");


    const std::wstring worker_job_before =
        find_report_line(L"system-broker-appcontainer-fixture-job-before-resume=");
    if (count_report_lines(L"system-broker-appcontainer-fixture-job-before-resume=") != 1 ||
        worker_job_before != L"system-broker-appcontainer-fixture-job-before-resume=kill-on-job-close=1;breakaway-disabled=1;active-processes=1;membership=verified") {
        throw std::runtime_error("AppContainer fixture Job Object pre-resume proof is missing or unsuccessful");
    }
    const std::wstring worker_launch =
        find_report_line(L"system-broker-appcontainer-fixture-launch=");
    if (count_report_lines(L"system-broker-appcontainer-fixture-launch=") != 1 ||
        worker_launch != L"system-broker-appcontainer-fixture-launch=inherit-handles-disabled=1;created-suspended=1;assigned-before-resume=1")
        throw std::runtime_error("AppContainer fixture Job Object configuration and pre-resume membership proof is missing or unsuccessful");

    const std::wstring worker_owner_crash_ready =
        find_report_line(L"system-broker-rust-worker-owner-crash-ready=");
    if (count_report_lines(L"system-broker-rust-worker-owner-crash-ready=") != 1 ||
        worker_owner_crash_ready.find(L";worker-active=1;appcontainer-token-verified=1;job-contained=1;") == std::wstring::npos ||
        worker_owner_crash_ready.find(L";job-kill-on-close=1;rust-worker-image=1;explicit-stdio-handle-list=3;broker-owns-final-job-handle=1") == std::wstring::npos ||
        !g_system_broker_owner_crash_verified)
        throw std::runtime_error("actual SYSTEM broker owner-termination proof did not verify that its live Rust AppContainer Worker exited on broker Job Object closure");

    const std::wstring resource_handle_grant =
        find_report_line(L"system-broker-resource-handle-grant=");
    if (count_report_lines(L"system-broker-resource-handle-grant=") != 1 ||
        resource_handle_grant != L"system-broker-resource-handle-grant=explicit-two-handles;positive-control=valid-handle-duplicate-verified;unlisted-inheritable-handle=excluded;append=FILE_APPEND_DATA;read=FILE_READ_DATA;path-open=denied;append-write=verified;read-handle-write=denied;truncate=denied;original-object-identity-stable-after-worker=1;replacement-path-identity-stable-after-worker=1;replacement-file-unchanged=1;all-broker-resource-handles-same-object-before-and-after-worker=1;read-attributes=implicit;duplicate-handle-rights-escalation-denied=write-data,read-data,append-data,delete,write-dac,write-owner,write-attributes,write-ea,generic-write,generic-all,read-ea,read-control,generic-read;job-contained=1;cleanup=verified")
        throw std::runtime_error("explicit per-handle AppContainer resource grant proof is missing or unsuccessful");

    const std::wstring resource_exception_cleanup =
        find_report_line(L"system-broker-resource-handle-exception-cleanup=");
    if (count_report_lines(L"system-broker-resource-handle-exception-cleanup=") != 1 ||
        resource_exception_cleanup != L"system-broker-resource-handle-exception-cleanup=partial-acquisition-stages=1,2,3;injected-create-failures-after=1,2;guard-armed-only-after-create;preexisting-sentinel-preserved;handles-closed-before-delete;all-created-files-absent;verified")
        throw std::runtime_error("brokered resource exception-path cleanup proof is missing or unsuccessful");

    const std::wstring resource_launch_failure_cleanup =
        find_report_line(L"system-broker-resource-handle-launch-failure-cleanup=");
    if (count_report_lines(L"system-broker-resource-handle-launch-failure-cleanup=") != 1 ||
        resource_launch_failure_cleanup != L"system-broker-resource-handle-launch-failure-cleanup=created-suspended=1;injected-exception-before-job-assignment=1;child-terminated=1;exit-code=ERROR_PROCESS_ABORTED;marker-absent=1;verified")
        throw std::runtime_error("pre-Job suspended child termination and cleanup proof is missing or unsuccessful");

    const std::wstring resource_post_job_launch_failure_cleanup =
        find_report_line(L"system-broker-resource-handle-post-job-launch-failure-cleanup=");
    if (count_report_lines(L"system-broker-resource-handle-post-job-launch-failure-cleanup=") != 1 ||
        resource_post_job_launch_failure_cleanup != L"system-broker-resource-handle-post-job-launch-failure-cleanup=created-suspended=1;job-assigned-and-verified=1;injected-exception-before-resume=1;job-handle-still-open-during-child-cleanup=1;child-terminated=1;exit-code=ERROR_PROCESS_ABORTED;marker-absent=1;verified")
        throw std::runtime_error("post-Job suspended child termination and cleanup proof is missing or unsuccessful");

    const std::wstring resource_running_child_cleanup =
        find_report_line(L"system-broker-resource-handle-running-child-failure-cleanup=");
    if (count_report_lines(L"system-broker-resource-handle-running-child-failure-cleanup=") != 1 ||
        resource_running_child_cleanup != L"system-broker-resource-handle-running-child-failure-cleanup=created-suspended=1;job-assigned-and-verified=1;resumed=1;readiness-marker-observed=1;child-still-running-before-exception=1;job-handle-still-open-during-child-cleanup=1;child-terminated=1;exit-code=ERROR_PROCESS_ABORTED;marker-removed=1;verified")
        throw std::runtime_error("resumed AppContainer child termination and cleanup proof is missing or unsuccessful");

    const std::wstring staging_pin_before =
        find_report_line(L"system-broker-staging-path-pin-before-child=");
    const std::wstring staging_pin_after =
        find_report_line(L"system-broker-staging-path-pin-after-child=");
    if (count_report_lines(L"system-broker-staging-path-pin-before-child=") != 1 ||
        staging_pin_before != L"system-broker-staging-path-pin-before-child=parent-no-reparse;root-no-reparse;parent-rename-denied;root-rename-denied;identity-unchanged=1")
        throw std::runtime_error("staging parent/root no-reparse and pre-child rename-resistance proof is missing or unsuccessful");
    if (count_report_lines(L"system-broker-staging-path-pin-after-child=") != 1 ||
        staging_pin_after != L"system-broker-staging-path-pin-after-child=parent-no-reparse;root-no-reparse;parent-rename-denied;root-rename-denied;identity-unchanged=1")
        throw std::runtime_error("staging parent/root identity and post-child rename-resistance proof is missing or unsuccessful");

    const std::wstring lowbox_source_integrity_record =
        find_report_line(L"localservice-lowbox-source-integrity-rid=");
    if (count_report_lines(L"localservice-lowbox-source-integrity-rid=") != 1 ||
        lowbox_source_integrity_record.find(L"source-integrity-medium-or-higher=1") == std::wstring::npos ||
        lowbox_source_integrity_record.find(L"source-primary-token=1") == std::wstring::npos)
        throw std::runtime_error("mandatory LocalService LowBox source-token integrity proof is missing or unsuccessful");
    const std::wstring lowbox_token_record =
        find_report_line(L"localservice-nt-create-lowbox-token=");
    const std::wstring lowbox_child_record =
        find_report_line(L"localservice-lowbox-token-createprocessasuser=");
    const std::vector<std::wstring> required_lowbox_child_fields = {
        L"localservice-lowbox-token-createprocessasuser=created",
        L"child-token-verified=1",
        L"child-package-sid-verified=1",
        L"child-user-localservice-verified=1",
        L"child-primary-token-verified=1",
        L"child-low-integrity-verified=1",
        L"child-no-capabilities-verified=1",
        L"child-restricting-sids-preserved=1",
        L"job-contained=1",
        L"resume=1",
        L"resume-win32=0",
        L"wait=0",
        L"exit-code=0",
        L"marker-verified=1",
        L"marker-cleanup=1",
        L"child-stopped=1"
    };
    if (count_report_lines(L"localservice-nt-create-lowbox-token=") != 1 ||
        lowbox_token_record.find(L"localservice-nt-create-lowbox-token=success;") != 0 ||
        lowbox_token_record.find(L"is-appcontainer=1") == std::wstring::npos)
        throw std::runtime_error("mandatory LocalService LowBox token-construction proof is missing or unsuccessful");
    if (count_report_lines(L"localservice-lowbox-token-createprocessasuser=") != 1)
        throw std::runtime_error("mandatory LocalService LowBox child-execution proof is missing or duplicated");
    for (const auto& required : required_lowbox_child_fields) {
        if (lowbox_child_record.find(required) == std::wstring::npos)
            throw std::runtime_error("mandatory LocalService LowBox child proof field failed or is missing: " +
                std::string(required.begin(), required.end()));
    }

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
    // SERVICE_SID_TYPE_RESTRICTED must add the service SID, World, and
    // write-restricted SID to the token's restricting SID list. Windows applies
    // a second access check against this list, so verify the exact mode used.
    if (!Contains(restricted, expected_service_sid) ||
        !Contains(restricted, L"S-1-1-0") ||
        !Contains(restricted, L"S-1-5-33"))
        throw std::runtime_error("restricted runtime token is missing the service SID, World, or write-restricted SID");

    cleanup.peer_fixture = std::wstring(temp) + unique + L"-peer-readable.txt";
    {
        std::ofstream peer_fixture_stream(
            std::filesystem::path(cleanup.peer_fixture), std::ios::binary | std::ios::trunc);
        if (!peer_fixture_stream)
            throw std::runtime_error("cannot create same-user peer positive-control file");
        peer_fixture_stream << "ordinary same-user access control";
    }
    const std::wstring expected_user = cleanup.peer_user_sid;
    // Grant read access to Authenticated Users and the separate peer account.
    const std::wstring fixture_sddl = L"D:P(A;;GR;;;AU)(A;;GR;;;" + expected_user + L")(A;;GA;;;SY)";
    ScopedLocalAllocation<PSECURITY_DESCRIPTOR> fixture_descriptor;
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        fixture_sddl.c_str(), SDDL_REVISION_1, &fixture_descriptor.value, nullptr),
        "ConvertStringSecurityDescriptorToSecurityDescriptorW(peer fixture ACL)");
    const BOOL fixture_acl_ok = SetFileSecurityW(cleanup.peer_fixture.c_str(),
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, fixture_descriptor.value);
    const DWORD fixture_acl_error = GetLastError();
    if (!fixture_acl_ok)
        throw std::runtime_error("SetFileSecurityW(peer positive-control ACL) failed with Win32 error " + std::to_string(fixture_acl_error));
    fixture_descriptor.CloseChecked("LocalFree(peer fixture descriptor)");
    cleanup.peer_progress = std::wstring(temp) + unique + L"-peer-progress.txt";
    CreatePeerProgressFile(cleanup.peer_progress, expected_user);
    const std::wstring peer_command = Quote(executable) + L" --peer " + Quote(cleanup.staging_root) + L" " +
        Quote(cleanup.staging_parent) + L" " + Quote(program_data) + L" " +
        Quote(cleanup.staging_root + L"\\service-marker.txt") + L" " + Quote(cleanup.peer_fixture) + L" " + Quote(expected_user) + L" " + Quote(cleanup.peer_progress);
    const DWORD peer_exit = LaunchStandardUserPeer(executable, peer_command, cleanup.peer_username, cleanup.peer_password, cleanup.peer_progress);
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
    // The service writes these exact boundary records to its private report.
    // Surface them in the Actions log after the service has stopped so the
    // caller/source-token state and API result can be inspected together.
    std::wstring direct_call_caller_state;
    std::wstring direct_call_before;
    std::wstring direct_call_after;
    std::wstring child_call_caller_state;
    std::wstring child_call_result;
    std::wstring child_call_expanded_handle_result;
    std::wstring child_lowbox_result;
    std::wstring child_lowbox_access_matrix;
    std::wstring child_registry_access;
    std::wstring same_caller_impersonation;
    std::vector<std::wstring> known_dll_section_results;
    {
        std::wistringstream report_lines(report);
        std::wstring report_line;
        size_t caller_state_count = 0;
        size_t before_count = 0;
        size_t after_count = 0;
        size_t child_caller_state_count = 0;
        size_t child_result_count = 0;
        size_t child_expanded_handle_result_count = 0;
        size_t child_lowbox_result_count = 0;
        size_t child_lowbox_access_matrix_count = 0;
        size_t child_registry_access_count = 0;
        size_t same_caller_impersonation_count = 0;
        while (std::getline(report_lines, report_line)) {
            if (report_line.rfind(
                    L"localservice-create-appcontainer-token-caller-state;", 0) == 0) {
                direct_call_caller_state = report_line;
                ++caller_state_count;
            } else if (report_line.rfind(
                    L"localservice-create-appcontainer-token-call=before;", 0) == 0) {
                direct_call_before = report_line;
                ++before_count;
            } else if (report_line.rfind(
                           L"localservice-create-appcontainer-token-call=after;", 0) == 0) {
                direct_call_after = report_line;
                ++after_count;
            } else if (report_line.rfind(
                           L"localservice-create-appcontainer-token-child-caller-state;", 0) == 0) {
                child_call_caller_state = report_line;
                ++child_caller_state_count;
            } else if (report_line.rfind(
                           L"localservice-create-appcontainer-token-child-result=", 0) == 0) {
                child_call_result = report_line;
                ++child_result_count;
            } else if (report_line.rfind(
                           L"localservice-create-appcontainer-token-child-expanded-handle-result=", 0) == 0) {
                child_call_expanded_handle_result = report_line;
                ++child_expanded_handle_result_count;
            } else if (report_line.rfind(
                           L"localservice-create-appcontainer-token-child-lowbox-result=", 0) == 0) {
                child_lowbox_result = report_line;
                ++child_lowbox_result_count;
            } else if (report_line.rfind(
                           L"localservice-create-appcontainer-token-child-lowbox-access-matrix;", 0) == 0) {
                child_lowbox_access_matrix = report_line;
                ++child_lowbox_access_matrix_count;
            } else if (report_line.rfind(
                           L"localservice-create-appcontainer-token-child-registry-access;", 0) == 0) {
                child_registry_access = report_line;
                ++child_registry_access_count;
            } else if (report_line.rfind(
                           L"localservice-create-appcontainer-token-same-caller-impersonation=", 0) == 0) {
                same_caller_impersonation = report_line;
                ++same_caller_impersonation_count;
            } else if (
                report_line.rfind(
                    L"known-dll-section-access=case=system-only;", 0) == 0 ||
                report_line.rfind(
                    L"known-dll-section-access=case=system-plus-everyone;", 0) == 0) {
                // Keep the stable 24-row baseline artifact limited to its two
                // original token cases. The additional DACL-ACE candidate
                // experiments use separate case labels and remain visible in
                // the full service report without changing this artifact's
                // established schema or row count.
                known_dll_section_results.push_back(report_line);
            }
        }
        if (same_caller_impersonation_count != 1) {
            throw std::runtime_error(
                "same-caller impersonation API diagnostic must produce exactly one record; observed=" +
                std::to_string(same_caller_impersonation_count));
        }
        if (known_dll_section_results.size() != 24) {
            throw std::runtime_error(
                "KnownDll section diagnostic must produce exactly 24 records (two token cases x three sections x four access masks); observed=" +
                std::to_string(known_dll_section_results.size()));
        }
        wchar_t runner_temp[MAX_PATH]{};
        const DWORD runner_temp_length = GetEnvironmentVariableW(
            L"RUNNER_TEMP", runner_temp, static_cast<DWORD>(MAX_PATH));
        if (runner_temp_length == 0 || runner_temp_length >= MAX_PATH)
            throw std::runtime_error("RUNNER_TEMP is unavailable for the KnownDll diagnostic artifact");
        const auto known_dll_output_path = std::filesystem::path(runner_temp) /
            L"midsunday-known-dll-section-access.txt";
        std::ofstream known_dll_output(known_dll_output_path, std::ios::binary | std::ios::trunc);
        if (!known_dll_output.is_open())
            throw std::runtime_error("could not create dedicated KnownDll diagnostic artifact");
        for (const auto& result : known_dll_section_results) {
            for (wchar_t ch : result) known_dll_output.put(static_cast<char>(ch));
            known_dll_output.put('\n');
        }
        known_dll_output.flush();
        if (!known_dll_output)
            throw std::runtime_error("could not flush dedicated KnownDll diagnostic artifact");
        known_dll_output.close();
        if (caller_state_count != 1 || before_count != 1 || after_count != 1) {
            throw std::runtime_error(
                "direct LocalService CreateAppContainerToken caller/boundary records "
                "were missing or duplicated; caller-state=" +
                std::to_string(caller_state_count) + ";before=" +
                std::to_string(before_count) + ";after=" + std::to_string(after_count));
        }
        if (child_caller_state_count != 1 || child_result_count != 1 ||
            child_expanded_handle_result_count != 1 ||
            child_lowbox_result_count != 1 || child_lowbox_access_matrix_count != 1 ||
            child_registry_access_count != 1) {
            throw std::runtime_error(
                "fresh LocalService child API caller/result/access-matrix records were missing or duplicated; "
                "caller-state=" + std::to_string(child_caller_state_count) +
                ";result=" + std::to_string(child_result_count) +
                ";expanded-handle-result=" +
                std::to_string(child_expanded_handle_result_count) +
                ";lowbox-result=" + std::to_string(child_lowbox_result_count) +
                ";lowbox-access-matrix=" + std::to_string(child_lowbox_access_matrix_count) +
                ";registry-access=" + std::to_string(child_registry_access_count));
        }
    }
    // Surface both the original service caller and the independent fresh child.
    // These records are observational; they do not change either token.
    std::wcout << L"DIAGNOSTIC: " << direct_call_caller_state << L"\n";
    std::wcout << L"DIAGNOSTIC: " << direct_call_before << L"\n";
    std::wcout << L"DIAGNOSTIC: " << direct_call_after << L"\n";
    std::wcout << L"DIAGNOSTIC: " << child_call_caller_state << L"\n";
    std::wcout << L"DIAGNOSTIC: " << child_call_result << L"\n";
    std::wcout << L"DIAGNOSTIC: " << child_call_expanded_handle_result << L"\n";
    std::wcout << L"DIAGNOSTIC: " << child_lowbox_result << L"\n";
    std::wcout << L"DIAGNOSTIC: " << child_lowbox_access_matrix << L"\n";
    std::wcout << L"DIAGNOSTIC: " << child_registry_access << L"\n";
    std::wcout << L"DIAGNOSTIC: " << same_caller_impersonation << L"\n";
    if (report.find(L"staging=deleted") == std::wstring::npos)
        throw std::runtime_error("service did not prove successful staging marker deletion");
    if (std::filesystem::exists(cleanup.staging_root + L"\\service-marker.txt"))
        throw std::runtime_error("service staging marker remains after service shutdown");
    const std::wstring delete_peer_command = Quote(executable) + L" --peer-delete " +
        Quote(cleanup.staging_root) + L" " + Quote(expected_user);
    const DWORD delete_peer_exit = LaunchStandardUserPeer(executable, delete_peer_command, cleanup.peer_username, cleanup.peer_password);
    if (delete_peer_exit != 0) throw std::runtime_error("empty-root delete peer failed with exit code " + std::to_string(delete_peer_exit));
    // The first restricted-service run deliberately hands off the prepared
    // station DACL instead of restoring it. Keep that exact, temporary ACL
    // available for the crash-recovery restart; final cleanup restores the
    // saved original descriptor through the dedicated recovery service.
    const std::wstring saved_station_descriptor = cleanup.report + L".station-dacl.bin";
    std::error_code station_descriptor_error;
    if (!std::filesystem::exists(saved_station_descriptor, station_descriptor_error) ||
        station_descriptor_error)
        throw std::runtime_error("saved original station descriptor is unavailable for crash-recovery cleanup");
    report = ReadFile(cleanup.report);
    if (report.find(L"station-dacl=prepared-for-restricted-service") == std::wstring::npos ||
        report.find(L"appcontainer-host-station-dacl=restoration-deferred-to-harness-cleanup") == std::wstring::npos)
        throw std::runtime_error("prepared station DACL was not retained for crash-recovery restart");
    Check(ChangeServiceConfigW(cleanup.service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
        SERVICE_NO_CHANGE, service_binary.c_str(), nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr),
        "ChangeServiceConfigW(crash-recovery service command)");

    // Restart the disposable service, then terminate its process without sending
    // SERVICE_CONTROL_STOP. The service must leave its marker behind; the harness
    // then performs and verifies bounded cleanup of the abandoned staging tree.
    Check(StartServiceW(cleanup.service, 0, nullptr), "StartServiceW(crash-recovery probe)");
    bool restarted = false;
    for (int i = 0; i < 150; ++i) {
        report = ReadFile(cleanup.report);
        if (report.find(L"user=S-1-5-19") != std::wstring::npos &&
            report.find(L"staging=created-read") != std::wstring::npos &&
            report.find(L"pipe=ready") != std::wstring::npos &&
            report.find(L"scm=running") != std::wstring::npos) {
            restarted = true;
            break;
        }
        SERVICE_STATUS restart_status{};
        if (!QueryServiceStatus(cleanup.service, &restart_status))
            throw std::runtime_error("QueryServiceStatus failed while waiting for crash-probe restart");
        if (restart_status.dwCurrentState == SERVICE_STOPPED) {
            std::string details = "service stopped before crash-probe restart became ready; report=";
            for (wchar_t ch : report)
                details.push_back(ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
            throw std::runtime_error(details);
        }
        Sleep(100);
    }
    if (!restarted)
        throw std::runtime_error("timed out waiting for restarted service and recreated staging marker");
    const std::wstring crash_marker = cleanup.staging_root + L"\\service-marker.txt";
    if (!std::filesystem::exists(crash_marker))
        throw std::runtime_error("restarted service did not recreate its staging marker");
    TerminateServiceProcessForCrashProbe(cleanup.service, cleanup.crash_process, cleanup.report);
    if (!std::filesystem::exists(crash_marker))
        throw std::runtime_error("abrupt service termination unexpectedly removed the staging marker");
    std::ifstream marker_after_crash(std::filesystem::path(crash_marker), std::ios::binary);
    if (!marker_after_crash.is_open())
        throw std::runtime_error("cannot reopen staging marker after abrupt service termination");
    std::string marker_contents;
    std::getline(marker_after_crash, marker_contents);
    if (marker_contents != "midSunday restricted service staging proof")
        throw std::runtime_error("staging marker contents changed after abrupt service termination");
    // std::ifstream keeps the marker open. Windows may deny deletion while
    // that handle is alive, so close it before removing the abandoned tree.
    marker_after_crash.close();
    if (marker_after_crash.is_open())
        throw std::runtime_error("staging marker handle remained open before abandoned-tree cleanup");
    // The service-created AppContainer-private child intentionally has no
    // harness ACE. After proving crash retention, reclaim only this disposable
    // fixture subtree with the already-enabled SeRestorePrivilege.
    GrantHarnessCleanupAccessToTree(appcontainer_private_root, harness_sid);
    RemoveTreeAndVerify(cleanup.staging_root, "abandoned staging root");
    RemoveTreeAndVerify(cleanup.staging_parent, "abandoned staging parent");
    cleanup.staging_root.clear();
    cleanup.staging_parent.clear();
    FinalizeDisposableResources(cleanup);
    std::wcout << L"PASS: SCM LocalService restricted service SID and protected-staging proof; AppContainer broker diagnostic verified while direct LocalService AppContainer launch remains unresolved (Win32 error 5); trusted pipe client accepted by process-object identity; distinct hostile child with the same user SID and logon SID rejected; unrelated standard-user denials; graceful cleanup; abrupt-exit marker retention; verified abandoned-tree cleanup; verified service/account/report/progress-fixture teardown.\n";
    return 0;
}
static int RunTest(const std::wstring& executable, const std::wstring& minimal_peer, const std::wstring& fixture) {
    RunNetApiBufferOwnershipSelfTest();
    RunServiceStopEventLifecycleSelfTest();
    ServiceCleanup cleanup;
    try {
        return RunTestBody(executable, minimal_peer, fixture, cleanup);
    } catch (const std::exception& original) {
        const std::string original_message = original.what();
        try {
            FinalizeDisposableResources(cleanup);
        } catch (const std::exception& cleanup_error) {
            throw std::runtime_error(original_message + "; cleanup also reported: " + cleanup_error.what());
        }
        throw;
    }
}

// Diagnostic token-composition matrix: additive, runs only via --token-matrix.
#include "token_matrix.inc"

static int RunLocalServiceApiCallerChild(
        const std::wstring& profile_name, const std::wstring& report_path) {
    g_report_path = report_path;
    PSID package_sid_raw = nullptr;
    const HRESULT sid_result =
        DeriveAppContainerSidFromAppContainerName(profile_name.c_str(),
            &package_sid_raw);
    if (FAILED(sid_result))
        throw std::runtime_error(
            "DeriveAppContainerSidFromAppContainerName(LocalService API child) failed;hr=" +
            std::to_string(static_cast<unsigned long>(sid_result)));
    ScopedSidAllocation package_sid;
    package_sid.value = package_sid_raw;
    if (!package_sid.value || !IsValidSid(package_sid.value))
        throw std::runtime_error(
            "LocalService API child derived an invalid AppContainer SID");
    SECURITY_CAPABILITIES security{};
    security.AppContainerSid = package_sid.value;
    security.Capabilities = nullptr;
    security.CapabilityCount = 0;
    HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
    using CreateAppContainerTokenFunction = BOOL (WINAPI*)(
        HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
    auto create_appcontainer_token = kernelbase
        ? reinterpret_cast<CreateAppContainerTokenFunction>(
            GetProcAddress(kernelbase, "CreateAppContainerToken"))
        : nullptr;
    if (!create_appcontainer_token)
        throw std::runtime_error(
            "CreateAppContainerToken export is unavailable in LocalService API child");
    ScopedTokenHandle caller_token;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
        &caller_token.value),
        "OpenProcessToken(LocalService API child caller)");
    AppendServiceReport(
        L"localservice-create-appcontainer-token-child-caller-state;pid=" +
        std::to_wstring(GetCurrentProcessId()) +
        L";caller-user=" + TokenUserSid(caller_token.value) +
        L";caller-token=" + FormatTokenComparison(
            caller_token.value, L"fresh-localservice-child"));

    // Read-only registry access probe in the exact fresh LocalService child
    // and token context used by CreateAppContainerToken. The earlier matrix
    // showed phase-level write denials; this captures the precise Mappings
    // root and package-SID leaf open results immediately before the API call.
    HKEY current_user = nullptr;
    const LSTATUS current_user_status = RegOpenCurrentUser(KEY_READ, &current_user);
    LSTATUS root_read = ERROR_INVALID_HANDLE, root_set = ERROR_INVALID_HANDLE;
    LSTATUS root_create = ERROR_INVALID_HANDLE, leaf_read = ERROR_INVALID_HANDLE;
    LSTATUS leaf_set = ERROR_INVALID_HANDLE, leaf_create = ERROR_INVALID_HANDLE;
    LSTATUS leaf_query_info = ERROR_INVALID_HANDLE;
    DWORD leaf_value_count = 0, leaf_subkey_count = 0;
    FILETIME leaf_last_write{};
    std::wstring leaf_value_names;
    std::wstring leaf_subkey_details;
    std::wstring root_individual_rights;
    std::wstring leaf_individual_rights;
    std::wstring children_individual_rights;
    std::wstring children_security_descriptor;
    std::wstring children_accesscheck_results;
    LSTATUS children_security_status = ERROR_INVALID_HANDLE;
    if (current_user_status == ERROR_SUCCESS) {
        const std::wstring mapping_path =
            L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppContainer\\Mappings";
        auto probe_key = [&](HKEY parent, const std::wstring& path,
                             LSTATUS& read_status, LSTATUS& set_status,
                             LSTATUS& create_status) {
            HKEY h = nullptr;
            read_status = RegOpenKeyExW(parent, path.c_str(), 0, KEY_READ, &h);
            if (h) RegCloseKey(h);
            h = nullptr;
            set_status = RegOpenKeyExW(parent, path.c_str(), 0, KEY_SET_VALUE, &h);
            if (h) RegCloseKey(h);
            h = nullptr;
            create_status = RegOpenKeyExW(parent, path.c_str(), 0, KEY_CREATE_SUB_KEY, &h);
            if (h) RegCloseKey(h);
        };
        auto probe_individual_rights = [&](HKEY parent, const std::wstring& path) {
            const std::pair<const wchar_t*, REGSAM> rights[] = {
                {L"query-value", KEY_QUERY_VALUE},
                {L"set-value", KEY_SET_VALUE},
                {L"create-subkey", KEY_CREATE_SUB_KEY},
                {L"enumerate-subkeys", KEY_ENUMERATE_SUB_KEYS},
                {L"notify", KEY_NOTIFY},
                {L"delete", DELETE},
                {L"read-control", READ_CONTROL},
                {L"write-dac", WRITE_DAC},
                {L"write-owner", WRITE_OWNER}
            };
            std::wstring result;
            for (const auto& right : rights) {
                HKEY handle = nullptr;
                const LSTATUS status = RegOpenKeyExW(parent, path.c_str(), 0, right.second, &handle);
                if (handle) RegCloseKey(handle);
                if (!result.empty()) result += L",";
                result += right.first;
                result += L":";
                result += std::to_wstring(status);
            }
            return result;
        };
        probe_key(current_user, mapping_path, root_read, root_set, root_create);
        const std::wstring package_path = mapping_path + L"\\" + SidText(package_sid.value);
        probe_key(current_user, package_path, leaf_read, leaf_set, leaf_create);
        root_individual_rights = probe_individual_rights(current_user, mapping_path);
        leaf_individual_rights = probe_individual_rights(current_user, package_path);
        // The registered package mapping contains a Children subkey. Probe its
        // individual open rights read-only as well, without changing its ACL or data.
        children_individual_rights = probe_individual_rights(
            current_user, package_path + L"\\Children");
        // Read the Children key's owner/DACL as SDDL. READ_CONTROL is
        // independently checked above; this query does not modify the key.
        HKEY children_key = nullptr;
        children_security_status = RegOpenKeyExW(
            current_user, (package_path + L"\\Children").c_str(), 0,
            READ_CONTROL, &children_key);
        if (children_security_status == ERROR_SUCCESS) {
            DWORD descriptor_size = 0;
            children_security_status = RegGetKeySecurity(
                children_key, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                    DACL_SECURITY_INFORMATION, nullptr, &descriptor_size);
            if (children_security_status == ERROR_INSUFFICIENT_BUFFER &&
                descriptor_size != 0) {
                std::vector<BYTE> descriptor(descriptor_size);
                children_security_status = RegGetKeySecurity(
                    children_key, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                        DACL_SECURITY_INFORMATION,
                    reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
                    &descriptor_size);
                if (children_security_status == ERROR_SUCCESS) {
                    LPWSTR descriptor_sddl = nullptr;
                    if (ConvertSecurityDescriptorToStringSecurityDescriptorW(
                            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
                            SDDL_REVISION_1,
                            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                                DACL_SECURITY_INFORMATION,
                            &descriptor_sddl, nullptr)) {
                        children_security_descriptor = descriptor_sddl;
                        LocalFree(descriptor_sddl);

                        // Compare the exact restricted LocalService child token's
                        // Windows AccessCheck result with the real RegOpenKeyEx
                        // probes above. This is read-only and does not alter ACLs.
                        ScopedTokenHandle access_source_token;
                        ScopedTokenHandle access_impersonation_token;
                        if (OpenProcessToken(GetCurrentProcess(),
                                TOKEN_QUERY | TOKEN_DUPLICATE,
                                &access_source_token.value) &&
                            DuplicateTokenEx(access_source_token.value, TOKEN_QUERY,
                                nullptr, SecurityImpersonation, TokenImpersonation,
                                &access_impersonation_token.value)) {
                            GENERIC_MAPPING registry_mapping{};
                            registry_mapping.GenericRead = KEY_READ;
                            registry_mapping.GenericWrite = KEY_WRITE;
                            registry_mapping.GenericExecute = KEY_EXECUTE;
                            registry_mapping.GenericAll = KEY_ALL_ACCESS;
                            const std::pair<std::wstring, DWORD> access_masks[] = {
                                {L"query-value", KEY_QUERY_VALUE},
                                {L"set-value", KEY_SET_VALUE},
                                {L"create-subkey", KEY_CREATE_SUB_KEY},
                                {L"read", KEY_READ},
                                {L"write", KEY_WRITE},
                                {L"all-access", KEY_ALL_ACCESS}
                            };
                            for (const auto& access_mask : access_masks) {
                                PRIVILEGE_SET privileges{};
                                DWORD privilege_bytes = sizeof(privileges);
                                DWORD granted_access = 0;
                                BOOL access_allowed = FALSE;
                                SetLastError(ERROR_SUCCESS);
                                const BOOL access_check_ok = AccessCheck(
                                    reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
                                    access_impersonation_token.value,
                                    access_mask.second, &registry_mapping,
                                    &privileges, &privilege_bytes,
                                    &granted_access, &access_allowed);
                                const DWORD access_check_error = access_check_ok
                                    ? ERROR_SUCCESS : GetLastError();
                                if (!children_accesscheck_results.empty())
                                    children_accesscheck_results += L",";
                                children_accesscheck_results += access_mask.first;
                                children_accesscheck_results +=
                                    L":call=" + std::to_wstring(access_check_ok ? 1 : 0) +
                                    L":allowed=" + std::to_wstring(access_allowed ? 1 : 0) +
                                    L":granted=" + std::to_wstring(granted_access) +
                                    L":error=" + std::to_wstring(access_check_error);
                            }

                            // Counterfactual only: add an allow ACE for the
                            // exact Restore service SID to an in-memory copy of
                            // the Children descriptor. This tests whether the
                            // token's restricting service SID is the missing
                            // matching trustee; the registry ACL is never changed.
                            const auto restricting_sids = TokenSidList(
                                access_impersonation_token.value, TokenRestrictedSids);
                            std::wstring restricting_sid_aces;
                            for (const auto& restricting_sid : restricting_sids) {
                                restricting_sid_aces +=
                                    L"(A;;0x6;;;" + restricting_sid + L")";
                            }
                            std::wstring counterfactual_sddl =
                                children_security_descriptor;
                            const size_t dacl_position = counterfactual_sddl.find(L"D:");
                            const size_t first_dacl_ace = dacl_position == std::wstring::npos
                                ? std::wstring::npos
                                : counterfactual_sddl.find(L"(", dacl_position + 2);
                            if (!restricting_sids.empty() &&
                                !restricting_sid_aces.empty() &&
                                dacl_position != std::wstring::npos &&
                                first_dacl_ace != std::wstring::npos) {
                                // Add the same minimal set-value/create-subkey grant
                                // for every restricting SID. A restricted token must
                                // pass the restricting-SID access check as well as
                                // the ordinary group check. Preserve DACL control
                                // flags (for example PAI) before the first ACE.
                                counterfactual_sddl.insert(first_dacl_ace,
                                    restricting_sid_aces);
                                PSECURITY_DESCRIPTOR counterfactual_descriptor = nullptr;
                                if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
                                        counterfactual_sddl.c_str(), SDDL_REVISION_1,
                                        &counterfactual_descriptor, nullptr)) {
                                    for (const auto& access_mask : access_masks) {
                                        if (access_mask.first != L"set-value" &&
                                            access_mask.first != L"create-subkey")
                                            continue;
                                        PRIVILEGE_SET privileges{};
                                        DWORD privilege_bytes = sizeof(privileges);
                                        DWORD granted_access = 0;
                                        BOOL access_allowed = FALSE;
                                        SetLastError(ERROR_SUCCESS);
                                        const BOOL access_check_ok = AccessCheck(
                                            counterfactual_descriptor,
                                            access_impersonation_token.value,
                                            access_mask.second, &registry_mapping,
                                            &privileges, &privilege_bytes,
                                            &granted_access, &access_allowed);
                                        const DWORD access_check_error = access_check_ok
                                            ? ERROR_SUCCESS : GetLastError();
                                        if (!children_accesscheck_results.empty())
                                            children_accesscheck_results += L",";
                                        children_accesscheck_results +=
                                            L"all-restricting-sids-control-" + access_mask.first +
                                            L":call=" + std::to_wstring(access_check_ok ? 1 : 0) +
                                            L":allowed=" + std::to_wstring(access_allowed ? 1 : 0) +
                                            L":granted=" + std::to_wstring(granted_access) +
                                            L":error=" + std::to_wstring(access_check_error);
                                    }
                                    LocalFree(counterfactual_descriptor);
                                } else {
                                    children_accesscheck_results +=
                                        L",service-sid-ace-control-sddl-error=" +
                                        std::to_wstring(GetLastError());
                                }
                            } else {
                                children_accesscheck_results +=
                                    L",service-sid-ace-control-setup-error=1";
                            }

                            // Disposable control: create a diagnostic-only
                            // restricted-token clone with the AppContainer package
                            // SID added to its restricting SID set. No process is
                            // launched and no registry object is modified.
                            SID_AND_ATTRIBUTES package_restricting_sid{};
                            package_restricting_sid.Sid = package_sid.value;
                            package_restricting_sid.Attributes = 0;
                            ScopedTokenHandle package_restricted_token;
                            SetLastError(ERROR_SUCCESS);
                            const BOOL package_restricted_created = CreateRestrictedToken(
                                access_source_token.value, 0, 0, nullptr, 0, nullptr,
                                1, &package_restricting_sid,
                                &package_restricted_token.value);
                            const DWORD package_restricted_error =
                                package_restricted_created ? ERROR_SUCCESS : GetLastError();
                            std::wstring package_restricted_control =
                                L"create=" + std::to_wstring(package_restricted_created ? 1 : 0) +
                                L":win32=" + std::to_wstring(package_restricted_error);
                            if (package_restricted_created) {
                                const auto observed_restricting_sids = TokenSidList(
                                    package_restricted_token.value, TokenRestrictedSids);
                                package_restricted_control +=
                                    L":restricting-sid-count=" +
                                    std::to_wstring(observed_restricting_sids.size()) +
                                    L":package-sid-present=" +
                                    std::to_wstring(Contains(observed_restricting_sids,
                                        SidText(package_sid.value)) ? 1 : 0);
                                ScopedTokenHandle package_restricted_impersonation;
                                if (DuplicateTokenEx(package_restricted_token.value,
                                        TOKEN_QUERY, nullptr, SecurityImpersonation,
                                        TokenImpersonation,
                                        &package_restricted_impersonation.value)) {
                                    for (const auto& access_mask : access_masks) {
                                        if (access_mask.first != L"set-value" &&
                                            access_mask.first != L"create-subkey" &&
                                            access_mask.first != L"write")
                                            continue;
                                        PRIVILEGE_SET privileges{};
                                        DWORD privilege_bytes = sizeof(privileges);
                                        DWORD granted_access = 0;
                                        BOOL access_allowed = FALSE;
                                        SetLastError(ERROR_SUCCESS);
                                        const BOOL access_check_ok = AccessCheck(
                                            reinterpret_cast<PSECURITY_DESCRIPTOR>(descriptor.data()),
                                            package_restricted_impersonation.value,
                                            access_mask.second, &registry_mapping,
                                            &privileges, &privilege_bytes,
                                            &granted_access, &access_allowed);
                                        const DWORD access_check_error = access_check_ok
                                            ? ERROR_SUCCESS : GetLastError();
                                        package_restricted_control += std::wstring(L":") +
                                            access_mask.first + L"=" +
                                            std::to_wstring(access_check_ok ? 1 : 0) +
                                            L"/" + std::to_wstring(access_allowed ? 1 : 0) +
                                            L"/" + std::to_wstring(granted_access) +
                                            L"/" + std::to_wstring(access_check_error);
                                    }
                                } else {
                                    package_restricted_control +=
                                        L":impersonation-duplicate-failed:" +
                                        std::to_wstring(GetLastError());
                                }
                            }
                            children_accesscheck_results +=
                                L",package-sid-restricting-control=" +
                                package_restricted_control;
                        } else {
                            children_accesscheck_results =
                                L"token-setup-failed:" + std::to_wstring(GetLastError());
                        }
                    } else {
                        children_security_status = GetLastError();
                    }
                }
            }
            RegCloseKey(children_key);
        }

        // Read-only snapshot of the registered package mapping. This checks
        // whether the profile leaf exists and exposes metadata before the API
        // call; it does not create, edit, or delete profile registry state.
        HKEY package_key = nullptr;
        leaf_query_info = RegOpenKeyExW(
            current_user, package_path.c_str(), 0, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS,
            &package_key);
        if (leaf_query_info == ERROR_SUCCESS) {
            leaf_query_info = RegQueryInfoKeyW(
                package_key, nullptr, nullptr, nullptr, &leaf_subkey_count, nullptr,
                nullptr, &leaf_value_count, nullptr, nullptr, nullptr, &leaf_last_write);
            if (leaf_query_info == ERROR_SUCCESS) {
                const DWORD inspect_count = leaf_value_count < static_cast<DWORD>(32) ? leaf_value_count : static_cast<DWORD>(32);
                for (DWORD i = 0; i < inspect_count; ++i) {
                    wchar_t value_name[512]{};
                    DWORD value_name_length = static_cast<DWORD>(std::size(value_name));
                    DWORD value_type = 0;
                    DWORD value_data_size = 0;
                    const LSTATUS enum_status = RegEnumValueW(
                        package_key, i, value_name, &value_name_length,
                        nullptr, &value_type, nullptr, &value_data_size);
                    if (enum_status != ERROR_SUCCESS) {
                        leaf_value_names += L"<enum-error:" + std::to_wstring(enum_status) + L">";
                        break;
                    }
                    if (!leaf_value_names.empty()) leaf_value_names += L",";
                    leaf_value_names += value_name;
                    leaf_value_names += L":";
                    leaf_value_names += std::to_wstring(value_type);
                    leaf_value_names += L":";
                    leaf_value_names += std::to_wstring(value_data_size);
                }
                if (leaf_value_count > inspect_count) leaf_value_names += L",<truncated>";

                // Read-only, one-level inspection of the package leaf's
                // subkeys. Record names, open/query status, counts, and value
                // name/type/size metadata only; never read or change value data.
                const DWORD inspect_subkey_count =
                    leaf_subkey_count < static_cast<DWORD>(16)
                        ? leaf_subkey_count : static_cast<DWORD>(16);
                for (DWORD i = 0; i < inspect_subkey_count; ++i) {
                    wchar_t subkey_name[512]{};
                    DWORD subkey_name_length =
                        static_cast<DWORD>(std::size(subkey_name));
                    const LSTATUS enum_subkey_status = RegEnumKeyExW(
                        package_key, i, subkey_name, &subkey_name_length,
                        nullptr, nullptr, nullptr, nullptr);
                    if (enum_subkey_status != ERROR_SUCCESS) {
                        if (!leaf_subkey_details.empty())
                            leaf_subkey_details += L",";
                        leaf_subkey_details +=
                            L"<enum-error:" +
                            std::to_wstring(enum_subkey_status) + L">";
                        break;
                    }
                    if (!leaf_subkey_details.empty())
                        leaf_subkey_details += L",";
                    leaf_subkey_details += subkey_name;

                    HKEY child_key = nullptr;
                    const LSTATUS child_open_status = RegOpenKeyExW(
                        package_key, subkey_name, 0,
                        KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS, &child_key);
                    leaf_subkey_details +=
                        L":open=" + std::to_wstring(child_open_status);
                    if (child_open_status != ERROR_SUCCESS)
                        continue;

                    DWORD child_value_count = 0;
                    DWORD child_subkey_count = 0;
                    const LSTATUS child_query_status = RegQueryInfoKeyW(
                        child_key, nullptr, nullptr, nullptr,
                        &child_subkey_count, nullptr, nullptr,
                        &child_value_count, nullptr, nullptr, nullptr, nullptr);
                    leaf_subkey_details +=
                        L":query=" + std::to_wstring(child_query_status);
                    if (child_query_status == ERROR_SUCCESS) {
                        leaf_subkey_details +=
                            L":values=" + std::to_wstring(child_value_count) +
                            L":subkeys=" + std::to_wstring(child_subkey_count) +
                            L":value-metadata=";
                        const DWORD child_inspect_count =
                            child_value_count < static_cast<DWORD>(16)
                                ? child_value_count : static_cast<DWORD>(16);
                        for (DWORD value_index = 0;
                             value_index < child_inspect_count; ++value_index) {
                            wchar_t child_value_name[512]{};
                            DWORD child_value_name_length =
                                static_cast<DWORD>(std::size(child_value_name));
                            DWORD child_value_type = 0;
                            DWORD child_value_size = 0;
                            const LSTATUS child_value_status = RegEnumValueW(
                                child_key, value_index, child_value_name,
                                &child_value_name_length, nullptr,
                                &child_value_type, nullptr, &child_value_size);
                            if (value_index != 0)
                                leaf_subkey_details += L"|";
                            if (child_value_status != ERROR_SUCCESS) {
                                leaf_subkey_details +=
                                    L"<enum-error:" +
                                    std::to_wstring(child_value_status) + L">";
                                break;
                            }
                            leaf_subkey_details += child_value_name;
                            leaf_subkey_details += L":" +
                                std::to_wstring(child_value_type) + L":" +
                                std::to_wstring(child_value_size);
                        }
                        if (child_value_count > child_inspect_count)
                            leaf_subkey_details += L"|<truncated>";
                    }
                    RegCloseKey(child_key);
                }
                if (leaf_subkey_count > inspect_subkey_count)
                    leaf_subkey_details += L",<truncated>";
            }
            RegCloseKey(package_key);
        }
        RegCloseKey(current_user);
    }
    AppendServiceReport(
        L"localservice-create-appcontainer-token-child-registry-access;current-user=" +
        std::to_wstring(current_user_status) +
        L";root-read=" + std::to_wstring(root_read) +
        L";root-set-value=" + std::to_wstring(root_set) +
        L";root-create-subkey=" + std::to_wstring(root_create) +
        L";package-leaf-read=" + std::to_wstring(leaf_read) +
        L";package-leaf-set-value=" + std::to_wstring(leaf_set) +
        L";package-leaf-create-subkey=" + std::to_wstring(leaf_create) +
        L";mapping-root-individual-rights=" + root_individual_rights +
        L";package-leaf-individual-rights=" + leaf_individual_rights +
        L";package-children-individual-rights=" + children_individual_rights +
        L";package-children-security-status=" + std::to_wstring(children_security_status) +
        L";package-children-security-sddl=" + children_security_descriptor +
        L";package-children-accesscheck=" + children_accesscheck_results +
        L";package-leaf-query-info=" + std::to_wstring(leaf_query_info) +
        L";package-leaf-value-count=" + std::to_wstring(leaf_value_count) +
        L";package-leaf-subkey-count=" + std::to_wstring(leaf_subkey_count) +
        L";package-leaf-last-write-low=" + std::to_wstring(leaf_last_write.dwLowDateTime) +
        L";package-leaf-last-write-high=" + std::to_wstring(leaf_last_write.dwHighDateTime) +
        L";package-leaf-values=" + leaf_value_names +
        L";package-leaf-subkeys=" + leaf_subkey_details);

    // Keep this timestamp helper local to the child entry point. The similarly
    // named lambda in the main service probe is scoped to that separate block.
    const auto precise_local_time_text = []() {
        FILETIME utc_time{};
        FILETIME local_time{};
        SYSTEMTIME local_system_time{};
        GetSystemTimePreciseAsFileTime(&utc_time);
        if (!FileTimeToLocalFileTime(&utc_time, &local_time) ||
            !FileTimeToSystemTime(&local_time, &local_system_time)) {
            return std::wstring(L"unavailable");
        }
        ULARGE_INTEGER ticks{};
        ticks.LowPart = local_time.dwLowDateTime;
        ticks.HighPart = local_time.dwHighDateTime;
        std::wostringstream value;
        value << std::setfill(L'0')
            << std::setw(2) << local_system_time.wHour << L":"
            << std::setw(2) << local_system_time.wMinute << L":"
            << std::setw(2) << local_system_time.wSecond << L"."
            << std::setw(7) << (ticks.QuadPart % 10000000ULL);
        return value.str();
    };
    // ProcMon's exported wall-clock timestamps did not align reliably with
    // GetSystemTimePreciseAsFileTime at this sub-millisecond scale. Use two
    // flushed, child-owned file-write markers so ProcMon's own CSV event order
    // brackets the API call without relying on cross-clock comparison.
    // Multiple diagnostic children append to the same identity report. Give
    // each child's ProcMon boundary files a PID-qualified name so CREATE_NEW
    // cannot collide with markers left by an earlier child using that report.
    const std::wstring procmon_marker_child_suffix =
        L"." + std::to_wstring(GetCurrentProcessId());
    const std::wstring procmon_before_marker_path =
        report_path + procmon_marker_child_suffix + L".procmon-before";
    const std::wstring procmon_after_marker_path =
        report_path + procmon_marker_child_suffix + L".procmon-after";
    auto write_procmon_boundary_marker = [](
            const std::wstring& marker_path, const std::string& marker_text) {
        ScopedFileHandle marker;
        marker.value = CreateFileW(marker_path.c_str(), GENERIC_WRITE,
            FILE_SHARE_READ, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_WRITE_THROUGH, nullptr);
        Check(marker.value != INVALID_HANDLE_VALUE,
            "CreateFileW(ProcMon API boundary marker)");
        DWORD written = 0;
        Check(WriteFile(marker.value, marker_text.data(),
            static_cast<DWORD>(marker_text.size()), &written, nullptr),
            "WriteFile(ProcMon API boundary marker)");
        if (written != marker_text.size())
            throw std::runtime_error("ProcMon API boundary marker write was incomplete");
        Check(FlushFileBuffers(marker.value),
            "FlushFileBuffers(ProcMon API boundary marker)");
        marker.CloseChecked("CloseHandle(ProcMon API boundary marker)");
    };
    write_procmon_boundary_marker(
        procmon_before_marker_path, "MIDSUNDAY-CHILD-API-BEFORE");
    HANDLE appcontainer_raw = nullptr;
    const std::wstring child_api_before_time_text = precise_local_time_text();
    SetLastError(ERROR_SUCCESS);
    const BOOL created = create_appcontainer_token(
        caller_token.value, &security, &appcontainer_raw);
    const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
    const std::wstring child_api_after_time_text = precise_local_time_text();
    write_procmon_boundary_marker(
        procmon_after_marker_path, "MIDSUNDAY-CHILD-API-AFTER");
    ScopedTokenHandle appcontainer_token;
    appcontainer_token.value = appcontainer_raw;
    DWORD is_appcontainer = 0;
    DWORD returned = 0;
    const BOOL query_ok = created && appcontainer_token.value &&
        GetTokenInformation(appcontainer_token.value, TokenIsAppContainer,
            &is_appcontainer, sizeof(is_appcontainer), &returned);
    // The caller snapshot is emitted exactly once, immediately before the API.
    // Keep the post-call record separate so the parent can enforce one of each.
    AppendServiceReport(
        L"localservice-create-appcontainer-token-child-result=" +
        std::wstring(created ? L"success" : L"failed") +
        L";win32=" + std::to_wstring(create_error) +
        L";pid=" + std::to_wstring(GetCurrentProcessId()) +
        L";tid=" + std::to_wstring(GetCurrentThreadId()) +
        L";before-local-time=" + child_api_before_time_text +
        L";after-local-time=" + child_api_after_time_text +
        L";procmon-before-marker=" + procmon_before_marker_path +
        L";procmon-after-marker=" + procmon_after_marker_path +
        L";is-appcontainer=" +
        std::to_wstring(query_ok && is_appcontainer ? 1 : 0) +
        L";query-win32=" +
        std::to_wstring(query_ok ? ERROR_SUCCESS : GetLastError()));

    // Compare CreateAppContainerToken with a separately opened maximum-rights
    // handle to the exact same unchanged LocalService primary token. No token
    // information is adjusted; this only tests whether the original handle's
    // granted access mask is insufficient for the Win32 API.
    ScopedTokenHandle expanded_access_token;
    SetLastError(ERROR_SUCCESS);
    const BOOL expanded_opened = OpenProcessToken(
        GetCurrentProcess(), TOKEN_ALL_ACCESS, &expanded_access_token.value);
    const DWORD expanded_open_error = expanded_opened
        ? ERROR_SUCCESS : GetLastError();
    BOOL expanded_created = FALSE;
    DWORD expanded_create_error = ERROR_INVALID_HANDLE;
    ScopedTokenHandle expanded_appcontainer_token;
    DWORD expanded_is_appcontainer = 0;
    DWORD expanded_query_error = ERROR_INVALID_HANDLE;
    if (expanded_opened) {
        HANDLE expanded_raw = nullptr;
        SetLastError(ERROR_SUCCESS);
        expanded_created = create_appcontainer_token(
            expanded_access_token.value, &security, &expanded_raw);
        expanded_create_error = expanded_created
            ? ERROR_SUCCESS : GetLastError();
        expanded_appcontainer_token.value = expanded_raw;
        if (expanded_created && expanded_appcontainer_token.value) {
            DWORD expanded_returned = 0;
            if (GetTokenInformation(expanded_appcontainer_token.value,
                    TokenIsAppContainer, &expanded_is_appcontainer,
                    sizeof(expanded_is_appcontainer), &expanded_returned)) {
                expanded_query_error = ERROR_SUCCESS;
            } else {
                expanded_query_error = GetLastError();
            }
        }
    }
    AppendServiceReport(
        L"localservice-create-appcontainer-token-child-expanded-handle-result="
        L"open=" + std::wstring(expanded_opened ? L"success" : L"failed") +
        L";open-win32=" + std::to_wstring(expanded_open_error) +
        L";create=" + std::wstring(expanded_created ? L"success" : L"failed") +
        L";create-win32=" + std::to_wstring(expanded_create_error) +
        L";is-appcontainer=" + std::to_wstring(expanded_is_appcontainer) +
        L";query-win32=" + std::to_wstring(expanded_query_error));

    // Paired same-process control: use the exact same LocalService primary
    // token and AppContainer SID with the native LowBox token constructor.
    // This is diagnostic evidence only, not a replacement for the original API.
    using NtCreateLowBoxTokenFunction = NTSTATUS (NTAPI*)(
        PHANDLE, HANDLE, ACCESS_MASK, PVOID, PSID, ULONG,
        PSID_AND_ATTRIBUTES, ULONG, PHANDLE);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto nt_create_lowbox_token = ntdll
        ? reinterpret_cast<NtCreateLowBoxTokenFunction>(
            GetProcAddress(ntdll, "NtCreateLowBoxToken"))
        : nullptr;
    if (!nt_create_lowbox_token) {
        AppendServiceReport(
            L"localservice-create-appcontainer-token-child-lowbox-result=export-missing");
    } else {
        ScopedTokenHandle lowbox_token;
        const NTSTATUS lowbox_status = nt_create_lowbox_token(
            &lowbox_token.value, caller_token.value,
            TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY,
            nullptr, security.AppContainerSid, security.CapabilityCount,
            security.Capabilities, 0, nullptr);
        std::wstringstream lowbox_status_text;
        lowbox_status_text << L"0x" << std::hex << std::uppercase
            << static_cast<unsigned long>(lowbox_status);
        const bool lowbox_created = lowbox_status >= 0 && lowbox_token.value;
        DWORD lowbox_is_appcontainer = 0;
        DWORD lowbox_returned = 0;
        BOOL lowbox_query_ok = FALSE;
        DWORD lowbox_query_error = ERROR_INVALID_HANDLE;
        if (lowbox_created) {
            lowbox_query_ok = GetTokenInformation(
                lowbox_token.value, TokenIsAppContainer,
                &lowbox_is_appcontainer, sizeof(lowbox_is_appcontainer),
                &lowbox_returned);
            lowbox_query_error = lowbox_query_ok ? ERROR_SUCCESS : GetLastError();
        }
        AppendServiceReport(
            L"localservice-create-appcontainer-token-child-lowbox-result=" +
            std::wstring(lowbox_created ? L"success" : L"failed") +
            L";ntstatus=" + lowbox_status_text.str() +
            L";is-appcontainer=" +
            std::to_wstring(lowbox_query_ok && lowbox_is_appcontainer ? 1 : 0) +
            L";query-win32=" + std::to_wstring(lowbox_query_error));
        if (lowbox_token.value)
            lowbox_token.CloseChecked(
                "CloseHandle(LocalService API child LowBox token)");

        // Diagnostic-only output-handle access matrix. The source token handle,
        // package SID, capabilities, and caller are unchanged; only the
        // requested access on the newly created LowBox token handle varies.
        auto probe_lowbox_access = [&](ACCESS_MASK desired_access) {
            ScopedTokenHandle candidate;
            const NTSTATUS status = nt_create_lowbox_token(
                &candidate.value, caller_token.value, desired_access,
                nullptr, security.AppContainerSid, security.CapabilityCount,
                security.Capabilities, 0, nullptr);
            DWORD candidate_is_appcontainer = 0;
            DWORD candidate_returned = 0;
            BOOL candidate_query_ok = FALSE;
            DWORD candidate_query_error = ERROR_INVALID_HANDLE;
            if (status >= 0 && candidate.value) {
                candidate_query_ok = GetTokenInformation(
                    candidate.value, TokenIsAppContainer,
                    &candidate_is_appcontainer, sizeof(candidate_is_appcontainer),
                    &candidate_returned);
                candidate_query_error = candidate_query_ok ? ERROR_SUCCESS : GetLastError();
            }
            std::wstringstream status_value;
            status_value << L"0x" << std::hex << std::uppercase
                << static_cast<unsigned long>(status);
            std::wstringstream result;
            result << L"ntstatus=" << status_value.str()
                   << L";handle=" << ((status >= 0 && candidate.value) ? L"created" : L"not-created")
                   << L";is-appcontainer="
                   << ((candidate_query_ok && candidate_is_appcontainer) ? 1 : 0)
                   << L";query-win32=" << candidate_query_error;
            if (candidate.value)
                candidate.CloseChecked("CloseHandle(LocalService API child access-matrix token)");
            return result.str();
        };
        const std::wstring all_access_result = probe_lowbox_access(TOKEN_ALL_ACCESS);
        const std::wstring maximum_allowed_result = probe_lowbox_access(MAXIMUM_ALLOWED);
        AppendServiceReport(
            L"localservice-create-appcontainer-token-child-lowbox-access-matrix;"
            L"all-access=" + all_access_result +
            L";maximum-allowed=" + maximum_allowed_result);
    }
    if (appcontainer_token.value)
        appcontainer_token.CloseChecked(
            "CloseHandle(LocalService API child AppContainer token)");
    caller_token.CloseChecked(
        "CloseHandle(LocalService API child caller token)");
    return ERROR_SUCCESS;
}

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 4 && std::wstring(argv[1]) == L"--localservice-api-child")
            return RunLocalServiceApiCallerChild(argv[2], argv[3]);
        if (argc == 6 && std::wstring(argv[1]) == L"--same-user-private-staging-child")
            return RunSameUserPrivateStagingChild(argv[2], argv[3], argv[4], argv[5]);
        // Dedicated child modes let the cleanup test exercise both a live
        // resumed process and one that exits naturally before guard teardown.
        if (argc == 2 && std::wstring(argv[1]) == L"--cleanup-guard-child") {
            Sleep(INFINITE);
            return 0;
        }
        if (argc == 2 && std::wstring(argv[1]) == L"--cleanup-guard-child-exit") {
            Sleep(250);
            return 0;
        }
        if (argc == 3 && std::wstring(argv[1]) == L"--job-owner-crash-helper")
            return RunJobOwnerCrashHelper(argv[2]);
        if (argc == 3 && std::wstring(argv[1]) == L"--broker-pipe-hostile-client")
            return RunBrokerPipeHostileClient(argv[2]);
        if (argc >= 9) {
            // Record argument dispatch before any peer checks. This distinguishes
            // a child command-line parsing problem from a failure inside the probe.
            std::wofstream diagnostic(std::filesystem::path(argv[8]), std::ios::app);
            if (diagnostic) {
                diagnostic << L"dispatch argc=" << argc << L" argv1="
                    << (argc > 1 ? argv[1] : L"<missing>") << L"\n";
                diagnostic.flush();
            }
        }
        if (argc >= 7 && std::wstring(argv[1]) == L"--service") {
            g_service_name=argv[2];g_report_path=argv[3];g_staging_path=argv[4];g_peer_sid=argv[5];g_fixture_path=argv[6];
            g_provision_appcontainer_profile_only = argc >= 8 &&
                std::wstring(argv[7]) == L"--provision-appcontainer-profile";
            g_prepare_station_dacl_only = argc >= 8 &&
                std::wstring(argv[7]) == L"--prepare-station-dacl";
            g_restore_station_dacl_only = argc >= 8 &&
                std::wstring(argv[7]) == L"--restore-station-dacl";
            g_hold_localservice_bootstrap_token = argc >= 8 &&
                std::wstring(argv[7]) == L"--hold-bootstrap-token";
            if (argc == 8) {
                g_token_matrix_mode = TokenMatrixParseMode(argv[7]);
                if (g_token_matrix_mode != 0) g_token_matrix_profile_name = argv[5];
            }
            return RunService();
        }
        if (argc == 4 && std::wstring(argv[1]) == L"--service-access-denied-client") return RunServiceAccessDeniedClient(argv[2],argv[3]);
        if (argc == 4 && std::wstring(argv[1]) == L"--pipe-disconnect-client") return RunPipeDisconnectClient(argv[2],argv[3]);
        if (argc == 4 && std::wstring(argv[1]) == L"--pipe-malformed-client") return RunPipeMalformedClient(argv[2],argv[3]);
        if (argc == 5 && std::wstring(argv[1]) == L"--pipe-denied-client") return RunDeniedPipeClient(argv[2],argv[3],argv[4]);
        if (argc == 5 && std::wstring(argv[1]) == L"--pipe-client") return RunPipeClient(argv[2],argv[3],argv[4]);
        if (argc == 7 && std::wstring(argv[1]) == L"--pipe-client") return RunPipeClient(argv[2],argv[3],argv[4],argv[5],argv[6]);
        if (argc == 6 && std::wstring(argv[1]) == L"--same-logon-hostile-client")
            return RunSameLogonHostilePipeClient(argv[2],argv[3],argv[4],argv[5]);
        if (argc >= 9 && std::wstring(argv[1]) == L"--peer") return RunPeerProbe(argc, argv);
        if (argc >= 4 && std::wstring(argv[1]) == L"--peer-delete") return RunPeerDeleteProbe(argc, argv);
        if (argc == 3 && std::wstring(argv[1]) == L"--token-matrix") return TokenMatrixOrchestrator(argv[2]);
        if (argc != 3)
            throw std::runtime_error("native probe requires the minimal peer and AppContainer fixture executable paths");
        DWORD module_capacity = MAX_PATH;
        std::vector<wchar_t> module_buffer(module_capacity);
        DWORD module_length = 0;
        for (;;) {
            SetLastError(ERROR_SUCCESS);
            module_length = GetModuleFileNameW(nullptr, module_buffer.data(), module_capacity);
            if (!module_length) {
                const DWORD error = GetLastError();
                throw std::runtime_error("GetModuleFileNameW failed with Win32 error " +
                    std::to_string(error));
            }
            if (module_length < module_capacity) break;
            const DWORD error = GetLastError();
            if (error != ERROR_INSUFFICIENT_BUFFER)
                throw std::runtime_error("GetModuleFileNameW returned a full buffer without the expected truncation error");
            module_capacity = GrowPathBufferCapacity(module_capacity);
            module_buffer.resize(module_capacity);
        }
        const std::wstring module_path(module_buffer.data(), module_length);
        return RunTest(module_path, argv[1], argv[2]);
    } catch (const std::exception& error) {
        if (((argc == 5 || argc == 7) && std::wstring(argv[1]) == L"--pipe-client") ||
            (argc == 6 && std::wstring(argv[1]) == L"--same-logon-hostile-client")) {
            try {
                const int progress_index = (argc == 6) ? 5 : 4;
                std::wofstream diagnostic(std::filesystem::path(argv[progress_index]), std::ios::app);
                if (diagnostic) {
                    diagnostic << ((argc == 6) ? L"hostile-error=" : L"client-error=");
                    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(error.what()); *p; ++p)
                        diagnostic << static_cast<wchar_t>(*p);
                    diagnostic << L"\n";
                    diagnostic.flush();
                }
            } catch (...) {}
        }
        if (argc >= 9) {
            // Preserve child-side dispatch and probe errors for the parent process.
            std::wofstream diagnostic(std::filesystem::path(argv[8]), std::ios::app);
            if (diagnostic) {
                diagnostic << L"peer-error=";
                for (const unsigned char* p = reinterpret_cast<const unsigned char*>(error.what()); *p; ++p)
                    diagnostic << static_cast<wchar_t>(*p);
                diagnostic << L"\n";
                diagnostic.flush();
            }
        }
        if (argc == 4 && std::wstring(argv[1]) == L"--localservice-api-child") {
            // Child stderr is not inherited by the service process. Preserve the
            // exact exception in the service report so a nonzero child exit can
            // be diagnosed without guessing from its exit code.
            try {
                std::wofstream diagnostic(std::filesystem::path(argv[3]), std::ios::app);
                if (diagnostic) {
                    diagnostic << L"localservice-api-child-error=";
                    for (const unsigned char* p =
                            reinterpret_cast<const unsigned char*>(error.what()); *p; ++p)
                        diagnostic << static_cast<wchar_t>(*p);
                    diagnostic << L"\n";
                    diagnostic.flush();
                }
            } catch (...) {}
        }
        std::cerr << "FAIL: " << error.what() << "\n";
        return 1;
    }
}
