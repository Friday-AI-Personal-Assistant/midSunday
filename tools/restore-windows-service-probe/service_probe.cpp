// Disposable Windows SCM/service-token proof for midSunday Restore.
// This executable is both the test harness and the temporary LocalService binary.
// It is test-only: it does not expose a production broker or accept Restore requests.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <sddl.h>
#include <winsvc.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <filesystem>

static std::wstring g_service_name;
static std::wstring g_report_path;
static SERVICE_STATUS_HANDLE g_status_handle = nullptr;
static HANDLE g_stop_event = nullptr;

static void Check(BOOL ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string(what) + " failed with Win32 error " + std::to_string(GetLastError()));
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
    HANDLE token = nullptr;
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token), "OpenProcessToken");
    const auto user = TokenUserSid(token);
    const auto groups = TokenSidList(token, TokenGroups);
    const auto restricted = TokenSidList(token, TokenRestrictedSids);
    CloseHandle(token);

    std::wofstream out(std::filesystem::path(g_report_path), std::ios::trunc);
    if (!out) throw std::runtime_error("cannot create service identity report");
    out << L"user=" << user << L"\n";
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
        WaitForSingleObject(g_stop_event, 20000);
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
static int RunTest(const std::wstring& executable) {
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
    if (report.find(L"user=") == std::wstring::npos) throw std::runtime_error("timed out waiting for service token identity report");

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

    SERVICE_STATUS status{};
    Check(ControlService(cleanup.service, SERVICE_CONTROL_STOP, &status), "ControlService(STOP)");
    bool stopped = false;
    for (int i = 0; i < 100; ++i) {
        Check(QueryServiceStatus(cleanup.service, &status), "QueryServiceStatus(stop wait)");
        if (status.dwCurrentState == SERVICE_STOPPED) { stopped = true; break; }
        Sleep(100);
    }
    if (!stopped) throw std::runtime_error("service did not stop within the bounded 10-second wait");

    std::wcout << L"PASS: disposable service ran as LocalService; SCM retained restricted SID mode; runtime token contained " << expected_service_sid << L" in both groups and restricted SIDs; service stopped cleanly.\n";
    return 0;
}
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc >= 4 && std::wstring(argv[1]) == L"--service") {
            g_service_name = argv[2];
            g_report_path = argv[3];
            return RunService();
        }
        wchar_t module[MAX_PATH]{};
        DWORD length = GetModuleFileNameW(nullptr, module, MAX_PATH);
        if (!length || length == MAX_PATH) throw std::runtime_error("GetModuleFileNameW failed or path was truncated");
        return RunTest(module);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << "\n";
        return 1;
    }
}
