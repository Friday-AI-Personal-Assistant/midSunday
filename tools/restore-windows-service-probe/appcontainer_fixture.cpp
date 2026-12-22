// Minimal AppContainer fixture with no C/C++ runtime or CRT entry point.
// The custom entry point uses only Kernel32 APIs so startup does not depend on
// CRT initialization or a dynamically loaded language runtime.
#define UNICODE
#define _UNICODE
#include <windows.h>

static const wchar_t* SkipSpaces(const wchar_t* value) {
    while (*value == L' ' || *value == L'\t') ++value;
    return value;
}

static bool ReadQuotedPath(const wchar_t** cursor, wchar_t** output) {
    const wchar_t* value = *cursor;
    if (*value != L'"') return false;
    ++value;
    const wchar_t* start = value;
    while (*value && *value != L'"') ++value;
    if (*value != L'"' || value == start) return false;
    const SIZE_T length = static_cast<SIZE_T>(value - start);
    auto* copy = static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(), 0,
        (length + 1) * sizeof(wchar_t)));
    if (!copy) return false;
    for (SIZE_T i = 0; i < length; ++i) copy[i] = start[i];
    copy[length] = L'\0';
    *output = copy;
    *cursor = value + 1;
    return true;
}

static bool WriteMarker(const wchar_t* marker_path) {
    HANDLE marker = CreateFileW(marker_path, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker == INVALID_HANDLE_VALUE) return false;
    const char contents[] = "private AppContainer staging";
    DWORD written = 0;
    const BOOL write_ok = WriteFile(marker, contents,
        static_cast<DWORD>(sizeof(contents) - 1), &written, nullptr);
    const BOOL close_ok = CloseHandle(marker);
    return write_ok && close_ok && written == sizeof(contents) - 1;
}

extern "C" void WINAPI FixtureEntry() {
    const wchar_t* command = GetCommandLineW();
    if (!command) ExitProcess(2);

    // Skip argv[0], which CreateProcessW supplies as the quoted executable path.
    if (*command == L'"') {
        ++command;
        while (*command && *command != L'"') ++command;
        if (*command != L'"') ExitProcess(2);
        ++command;
    } else {
        while (*command && *command != L' ' && *command != L'\t') ++command;
    }
    command = SkipSpaces(command);

    const wchar_t* operation = L"--verify-appcontainer-isolation";
    const wchar_t* probe = command;
    while (*operation && *probe == *operation) { ++operation; ++probe; }
    const bool verify_isolation = *operation == L'\0' &&
        (*probe == L' ' || *probe == L'\t');
    if (!verify_isolation) {
        operation = L"--write-staging-marker";
        probe = command;
        while (*operation && *probe == *operation) { ++operation; ++probe; }
        if (*operation != L'\0' || (*probe != L' ' && *probe != L'\t')) ExitProcess(2);
    }
    command = SkipSpaces(probe);

    wchar_t* canary_path = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &canary_path)) ExitProcess(2);
        command = SkipSpaces(command);
    }
    wchar_t* marker_path = nullptr;
    if (!ReadQuotedPath(&command, &marker_path)) {
        if (canary_path) HeapFree(GetProcessHeap(), 0, canary_path);
        ExitProcess(2);
    }
    command = SkipSpaces(command);
    if (*command != L'\0') {
        HeapFree(GetProcessHeap(), 0, marker_path);
        if (canary_path) HeapFree(GetProcessHeap(), 0, canary_path);
        ExitProcess(2);
    }

    if (verify_isolation) {
        SetLastError(ERROR_SUCCESS);
        HANDLE canary = CreateFileW(canary_path, GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        const DWORD canary_error = canary == INVALID_HANDLE_VALUE
            ? GetLastError() : ERROR_SUCCESS;
        if (canary != INVALID_HANDLE_VALUE) CloseHandle(canary);
        if (canary_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, canary_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(canary_error == ERROR_SUCCESS ? 6 : 7);
        }

        SetLastError(ERROR_SUCCESS);
        HANDLE canary_write = CreateFileW(canary_path, GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        const DWORD canary_write_error = canary_write == INVALID_HANDLE_VALUE
            ? GetLastError() : ERROR_SUCCESS;
        if (canary_write != INVALID_HANDLE_VALUE) CloseHandle(canary_write);
        HeapFree(GetProcessHeap(), 0, canary_path);
        if (canary_write_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(canary_write_error == ERROR_SUCCESS ? 8 : 9);
        }
    }

    const bool marker_ok = WriteMarker(marker_path);
    HeapFree(GetProcessHeap(), 0, marker_path);
    ExitProcess(marker_ok ? 0 : 4);
}
