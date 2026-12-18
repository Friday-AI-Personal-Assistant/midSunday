// Minimal AppContainer fixture with no C/C++ runtime or CRT entry point.
// The custom entry point uses only Kernel32 APIs so startup does not depend on
// CRT initialization or a dynamically loaded language runtime.
#define UNICODE
#define _UNICODE
#include <windows.h>

static bool EqualText(const wchar_t* left, const wchar_t* right) {
    while (*left && *right) {
        if (*left != *right) return false;
        ++left;
        ++right;
    }
    return *left == L'\\0' && *right == L'\\0';
}

static const wchar_t* SkipSpaces(const wchar_t* value) {
    while (*value == L' ' || *value == L'\\t') ++value;
    return value;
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
        while (*command && *command != L' ' && *command != L'\\t') ++command;
    }
    command = SkipSpaces(command);

    const wchar_t* operation = L"--write-staging-marker";
    const wchar_t* probe = command;
    while (*operation && *probe == *operation) { ++operation; ++probe; }
    if (*operation != L'\\0' || (*probe != L' ' && *probe != L'\\t')) ExitProcess(2);
    command = SkipSpaces(probe);

    if (*command != L'"') ExitProcess(2);
    ++command;
    const wchar_t* path = command;
    while (*command && *command != L'"') ++command;
    if (*command != L'"' || command == path) ExitProcess(2);

    const DWORD path_length = static_cast<DWORD>(command - path);
    // Keep the fixture CRT-free without a 32K-wide-character stack buffer:
    // that allocation triggers the MSVC __chkstk helper, which is intentionally
    // unavailable when linking with /NODEFAULTLIB. Kernel32 heap APIs are enough.
    const SIZE_T marker_capacity = static_cast<SIZE_T>(path_length) + 1;
    auto* marker_path = static_cast<wchar_t*>(
        HeapAlloc(GetProcessHeap(), 0, marker_capacity * sizeof(wchar_t)));
    if (!marker_path) ExitProcess(5);
    for (DWORD i = 0; i < path_length; ++i) marker_path[i] = path[i];
    marker_path[path_length] = L'\\0';

    HANDLE marker = CreateFileW(marker_path, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker == INVALID_HANDLE_VALUE) {
        HeapFree(GetProcessHeap(), 0, marker_path);
        ExitProcess(3);
    }

    const char contents[] = "private AppContainer staging";
    DWORD written = 0;
    const BOOL write_ok = WriteFile(marker, contents,
        static_cast<DWORD>(sizeof(contents) - 1), &written, nullptr);
    const BOOL close_ok = CloseHandle(marker);
    HeapFree(GetProcessHeap(), 0, marker_path);
    ExitProcess(write_ok && close_ok && written == sizeof(contents) - 1 ? 0 : 4);
}
