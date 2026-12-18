// Minimal native AppContainer fixture for the LocalService launch probe.
// Build with /MT so the service test does not depend on Rust's Windows runtime
// or a dynamically loaded C/C++ runtime during AppContainer process startup.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cwchar>

int wmain(int argc, wchar_t** argv) {
    if (argc != 3 || std::wcscmp(argv[1], L"--write-staging-marker") != 0)
        return 2;

    HANDLE marker = CreateFileW(argv[2], GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker == INVALID_HANDLE_VALUE)
        return 3;

    constexpr char contents[] = "private AppContainer staging";
    DWORD written = 0;
    const BOOL write_ok = WriteFile(marker, contents,
        static_cast<DWORD>(sizeof(contents) - 1), &written, nullptr);
    const BOOL close_ok = CloseHandle(marker);
    return write_ok && close_ok && written == sizeof(contents) - 1 ? 0 : 4;
}
