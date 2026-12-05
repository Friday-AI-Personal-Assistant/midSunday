# Restore Windows service identity probe

Windows-only native Stage A test fixture. The cross-platform CI workflow compiles this C++ test executable with the Visual Studio toolchain and runs it on the Windows runner. The same executable is registered as a temporary LocalService service and reports its runtime token identity to the parent test harness.

No production Restore service or IPC endpoint is created.
