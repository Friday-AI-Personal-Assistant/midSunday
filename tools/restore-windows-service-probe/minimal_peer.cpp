// Minimal process-startup control for the Windows restricted-token probe.
// Deliberately avoids the C/C++ runtime and all non-Kernel32 dependencies.
#include <windows.h>

extern "C" __declspec(noreturn) void PeerEntry() {
    ExitProcess(0);
}
