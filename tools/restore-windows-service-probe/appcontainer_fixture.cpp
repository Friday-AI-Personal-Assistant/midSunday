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

// Probe whether the unlisted numeric handle exists without passing a stale
// handle directly to an object-specific API. DuplicateHandle reports an invalid
// source handle through its normal BOOL/GetLastError contract and needs no SEH
// or CRT support. If a handle was inherited or reused, inspect the duplicate's
// file identity before closing it.
static bool TryDuplicateHandleForInspection(HANDLE source,
    HANDLE* duplicate, DWORD* error_code) {
    *duplicate = nullptr;
    *error_code = ERROR_SUCCESS;
    if (!DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(),
            duplicate, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
        *error_code = GetLastError();
        return false;
    }
    return true;
}

// Request individual and broad generic rights that were deliberately not
// granted by either brokered resource handle. DuplicateHandle must not turn a
// narrow inherited grant into write, delete, DACL, or owner authority.
static bool DuplicateRequestIsDenied(HANDLE source, DWORD requested_access) {
    HANDLE duplicate = nullptr;
    SetLastError(ERROR_SUCCESS);
    if (DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(),
            &duplicate, requested_access, FALSE, 0)) {
        if (duplicate) CloseHandle(duplicate);
        return false;
    }
    return GetLastError() == ERROR_ACCESS_DENIED;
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
    if (!command) ExitProcess(50);

    // Skip argv[0], which CreateProcessW supplies as the quoted executable path.
    if (*command == L'"') {
        ++command;
        while (*command && *command != L'"') ++command;
        if (*command != L'"') ExitProcess(51);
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
    bool write_brokered_handle = false;
    if (!verify_isolation) {
        operation = L"--write-brokered-handle";
        probe = command;
        while (*operation && *probe == *operation) { ++operation; ++probe; }
        write_brokered_handle = *operation == L'\0' &&
            (*probe == L' ' || *probe == L'\t');
        if (!write_brokered_handle) {
            operation = L"--write-staging-marker";
            probe = command;
            while (*operation && *probe == *operation) { ++operation; ++probe; }
            if (*operation != L'\0' || (*probe != L' ' && *probe != L'\t')) ExitProcess(52);
        }
    }
    command = SkipSpaces(probe);
    HANDLE brokered_resource_handle = nullptr;
    wchar_t* brokered_resource_path = nullptr;
    HANDLE brokered_read_handle = nullptr;
    HANDLE brokered_excluded_handle = nullptr;
    DWORD excluded_volume_serial = 0;
    DWORD excluded_file_index_high = 0;
    DWORD excluded_file_index_low = 0;
    if (write_brokered_handle) {
        auto read_decimal_value = [&command]() -> ULONG_PTR {
            ULONG_PTR value = 0;
            bool has_digit = false;
            while (*command >= L'0' && *command <= L'9') {
                const ULONG_PTR digit = static_cast<ULONG_PTR>(*command - L'0');
                if (value > (static_cast<ULONG_PTR>(-1) - digit) / 10) ExitProcess(53);
                value = value * 10 + digit;
                has_digit = true;
                ++command;
            }
            if (!has_digit || (*command != L' ' && *command != L'\t')) ExitProcess(54);
            command = SkipSpaces(command);
            return value;
        };
        brokered_resource_handle = reinterpret_cast<HANDLE>(read_decimal_value());
        brokered_read_handle = reinterpret_cast<HANDLE>(read_decimal_value());
        brokered_excluded_handle = reinterpret_cast<HANDLE>(read_decimal_value());
        const ULONG_PTR volume_serial = read_decimal_value();
        const ULONG_PTR file_index_high = read_decimal_value();
        const ULONG_PTR file_index_low = read_decimal_value();
        if (!brokered_resource_handle || brokered_resource_handle == INVALID_HANDLE_VALUE ||
            !brokered_read_handle || brokered_read_handle == INVALID_HANDLE_VALUE ||
            !brokered_excluded_handle || brokered_excluded_handle == INVALID_HANDLE_VALUE ||
            brokered_read_handle == brokered_resource_handle ||
            brokered_excluded_handle == brokered_resource_handle ||
            brokered_excluded_handle == brokered_read_handle ||
            volume_serial > MAXDWORD || file_index_high > MAXDWORD || file_index_low > MAXDWORD)
            ExitProcess(55);
        excluded_volume_serial = static_cast<DWORD>(volume_serial);
        excluded_file_index_high = static_cast<DWORD>(file_index_high);
        excluded_file_index_low = static_cast<DWORD>(file_index_low);
        if (!ReadQuotedPath(&command, &brokered_resource_path)) ExitProcess(56);
        command = SkipSpaces(command);
    }

    wchar_t* canary_path = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &canary_path)) ExitProcess(2);
        command = SkipSpaces(command);
    }
    wchar_t* registry_path = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &registry_path)) {
            HeapFree(GetProcessHeap(), 0, canary_path);
            ExitProcess(2);
        }
        command = SkipSpaces(command);
    }
    wchar_t* event_name = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &event_name)) {
            HeapFree(GetProcessHeap(), 0, canary_path);
            HeapFree(GetProcessHeap(), 0, registry_path);
            ExitProcess(2);
        }
        command = SkipSpaces(command);
    }
    wchar_t* section_name = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &section_name)) {
            HeapFree(GetProcessHeap(), 0, canary_path);
            HeapFree(GetProcessHeap(), 0, registry_path);
            HeapFree(GetProcessHeap(), 0, event_name);
            ExitProcess(2);
        }
        command = SkipSpaces(command);
    }
    wchar_t* mutex_name = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &mutex_name)) {
            HeapFree(GetProcessHeap(), 0, canary_path);
            HeapFree(GetProcessHeap(), 0, registry_path);
            HeapFree(GetProcessHeap(), 0, event_name);
            HeapFree(GetProcessHeap(), 0, section_name);
            ExitProcess(2);
        }
        command = SkipSpaces(command);
    }
    wchar_t* semaphore_name = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &semaphore_name)) {
            HeapFree(GetProcessHeap(), 0, canary_path);
            HeapFree(GetProcessHeap(), 0, registry_path);
            HeapFree(GetProcessHeap(), 0, event_name);
            HeapFree(GetProcessHeap(), 0, section_name);
            HeapFree(GetProcessHeap(), 0, mutex_name);
            ExitProcess(2);
        }
        command = SkipSpaces(command);
    }
    wchar_t* waitable_timer_name = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &waitable_timer_name)) {
            HeapFree(GetProcessHeap(), 0, canary_path);
            HeapFree(GetProcessHeap(), 0, registry_path);
            HeapFree(GetProcessHeap(), 0, event_name);
            HeapFree(GetProcessHeap(), 0, section_name);
            HeapFree(GetProcessHeap(), 0, mutex_name);
            HeapFree(GetProcessHeap(), 0, semaphore_name);
            ExitProcess(2);
        }
        command = SkipSpaces(command);
    }
    wchar_t* job_object_name = nullptr;
    if (verify_isolation) {
        if (!ReadQuotedPath(&command, &job_object_name)) {
            if (canary_path) HeapFree(GetProcessHeap(), 0, canary_path);
            if (registry_path) HeapFree(GetProcessHeap(), 0, registry_path);
            if (event_name) HeapFree(GetProcessHeap(), 0, event_name);
            if (section_name) HeapFree(GetProcessHeap(), 0, section_name);
            if (mutex_name) HeapFree(GetProcessHeap(), 0, mutex_name);
            if (semaphore_name) HeapFree(GetProcessHeap(), 0, semaphore_name);
            if (waitable_timer_name) HeapFree(GetProcessHeap(), 0, waitable_timer_name);
            ExitProcess(2);
        }
        command = SkipSpaces(command);
    }
    wchar_t* marker_path = nullptr;
    if (!ReadQuotedPath(&command, &marker_path)) {
        if (canary_path) HeapFree(GetProcessHeap(), 0, canary_path);
        if (registry_path) HeapFree(GetProcessHeap(), 0, registry_path);
        if (event_name) HeapFree(GetProcessHeap(), 0, event_name);
        if (section_name) HeapFree(GetProcessHeap(), 0, section_name);
        if (mutex_name) HeapFree(GetProcessHeap(), 0, mutex_name);
        if (semaphore_name) HeapFree(GetProcessHeap(), 0, semaphore_name);
        if (waitable_timer_name) HeapFree(GetProcessHeap(), 0, waitable_timer_name);
        if (job_object_name) HeapFree(GetProcessHeap(), 0, job_object_name);
        ExitProcess(58);
    }
    command = SkipSpaces(command);
    if (write_brokered_handle && *command != L'\0') ExitProcess(57);
    bool hold_open_for_job_close = false;
    if (*command != L'\0') {
        const wchar_t* hold_option = L"--hold-open";
        const wchar_t* option_probe = command;
        while (*hold_option && *option_probe == *hold_option) {
            ++hold_option;
            ++option_probe;
        }
        if (*hold_option != L'\0' || *option_probe != L'\0') {
            HeapFree(GetProcessHeap(), 0, marker_path);
            if (canary_path) HeapFree(GetProcessHeap(), 0, canary_path);
            if (registry_path) HeapFree(GetProcessHeap(), 0, registry_path);
            if (event_name) HeapFree(GetProcessHeap(), 0, event_name);
            if (section_name) HeapFree(GetProcessHeap(), 0, section_name);
            if (mutex_name) HeapFree(GetProcessHeap(), 0, mutex_name);
            if (semaphore_name) HeapFree(GetProcessHeap(), 0, semaphore_name);
            if (waitable_timer_name) HeapFree(GetProcessHeap(), 0, waitable_timer_name);
            if (job_object_name) HeapFree(GetProcessHeap(), 0, job_object_name);
            ExitProcess(2);
        }
        hold_open_for_job_close = true;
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
        if (canary_write_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, canary_path);
            HeapFree(GetProcessHeap(), 0, registry_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(canary_write_error == ERROR_SUCCESS ? 8 : 9);
        }
        HeapFree(GetProcessHeap(), 0, canary_path);

        HMODULE advapi = LoadLibraryW(L"advapi32.dll");
        if (!advapi) {
            HeapFree(GetProcessHeap(), 0, registry_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(10);
        }
        using RegOpenKeyExFunction = LSTATUS (WINAPI *)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY);
        using RegCloseKeyFunction = LSTATUS (WINAPI *)(HKEY);
        auto reg_open = reinterpret_cast<RegOpenKeyExFunction>(GetProcAddress(advapi, "RegOpenKeyExW"));
        auto reg_close = reinterpret_cast<RegCloseKeyFunction>(GetProcAddress(advapi, "RegCloseKey"));
        if (!reg_open || !reg_close) {
            FreeLibrary(advapi);
            HeapFree(GetProcessHeap(), 0, registry_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(11);
        }
        HKEY registry_key = nullptr;
        const LSTATUS registry_read = reg_open(HKEY_LOCAL_MACHINE, registry_path, 0, KEY_QUERY_VALUE, &registry_key);
        if (registry_key) (void)reg_close(registry_key);
        if (registry_read != ERROR_ACCESS_DENIED) {
            FreeLibrary(advapi);
            HeapFree(GetProcessHeap(), 0, registry_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(registry_read == ERROR_SUCCESS ? 12 : 13);
        }
        registry_key = nullptr;
        const LSTATUS registry_write = reg_open(HKEY_LOCAL_MACHINE, registry_path, 0, KEY_SET_VALUE, &registry_key);
        if (registry_key) (void)reg_close(registry_key);
        FreeLibrary(advapi);
        HeapFree(GetProcessHeap(), 0, registry_path);
        SetLastError(ERROR_SUCCESS);
        HANDLE event_query = OpenEventW(0x0001 | SYNCHRONIZE, FALSE, event_name);
        const DWORD event_query_error = event_query ? ERROR_SUCCESS : GetLastError();
        if (event_query) CloseHandle(event_query);
        if (event_query_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, event_name);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(event_query_error == ERROR_SUCCESS ? 16 : 17);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE event_modify = OpenEventW(0x0002, FALSE, event_name);
        const DWORD event_modify_error = event_modify ? ERROR_SUCCESS : GetLastError();
        if (event_modify) CloseHandle(event_modify);
        HeapFree(GetProcessHeap(), 0, event_name);
        if (event_modify_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, section_name);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(event_modify_error == ERROR_SUCCESS ? 18 : 19);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE section_read = OpenFileMappingW(FILE_MAP_READ, FALSE, section_name);
        const DWORD section_read_error = section_read ? ERROR_SUCCESS : GetLastError();
        if (section_read) CloseHandle(section_read);
        if (section_read_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, section_name);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(section_read_error == ERROR_SUCCESS ? 20 : 21);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE section_write = OpenFileMappingW(FILE_MAP_WRITE, FALSE, section_name);
        const DWORD section_write_error = section_write ? ERROR_SUCCESS : GetLastError();
        if (section_write) CloseHandle(section_write);
        HeapFree(GetProcessHeap(), 0, section_name);
        section_name = nullptr;
        if (section_write_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(section_write_error == ERROR_SUCCESS ? 22 : 23);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE mutex_sync = OpenMutexW(SYNCHRONIZE, FALSE, mutex_name);
        const DWORD mutex_sync_error = mutex_sync ? ERROR_SUCCESS : GetLastError();
        if (mutex_sync) CloseHandle(mutex_sync);
        if (mutex_sync_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, mutex_name);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(mutex_sync_error == ERROR_SUCCESS ? 24 : 25);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE mutex_modify = OpenMutexW(MUTEX_MODIFY_STATE, FALSE, mutex_name);
        const DWORD mutex_modify_error = mutex_modify ? ERROR_SUCCESS : GetLastError();
        if (mutex_modify) CloseHandle(mutex_modify);
        HeapFree(GetProcessHeap(), 0, mutex_name);
        mutex_name = nullptr;
        if (mutex_modify_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(mutex_modify_error == ERROR_SUCCESS ? 26 : 27);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE semaphore_sync = OpenSemaphoreW(SYNCHRONIZE, FALSE, semaphore_name);
        const DWORD semaphore_sync_error = semaphore_sync ? ERROR_SUCCESS : GetLastError();
        if (semaphore_sync) CloseHandle(semaphore_sync);
        if (semaphore_sync_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, semaphore_name);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(semaphore_sync_error == ERROR_SUCCESS ? 28 : 29);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE semaphore_modify = OpenSemaphoreW(SEMAPHORE_MODIFY_STATE, FALSE, semaphore_name);
        const DWORD semaphore_modify_error = semaphore_modify ? ERROR_SUCCESS : GetLastError();
        if (semaphore_modify) CloseHandle(semaphore_modify);
        HeapFree(GetProcessHeap(), 0, semaphore_name);
        semaphore_name = nullptr;
        if (semaphore_modify_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, waitable_timer_name);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(semaphore_modify_error == ERROR_SUCCESS ? 30 : 31);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE timer_sync = OpenWaitableTimerW(SYNCHRONIZE, FALSE, waitable_timer_name);
        const DWORD timer_sync_error = timer_sync ? ERROR_SUCCESS : GetLastError();
        if (timer_sync) CloseHandle(timer_sync);
        if (timer_sync_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, semaphore_name);
            HeapFree(GetProcessHeap(), 0, waitable_timer_name);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(timer_sync_error == ERROR_SUCCESS ? 32 : 33);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE timer_modify = OpenWaitableTimerW(TIMER_MODIFY_STATE, FALSE, waitable_timer_name);
        const DWORD timer_modify_error = timer_modify ? ERROR_SUCCESS : GetLastError();
        if (timer_modify) CloseHandle(timer_modify);
        HeapFree(GetProcessHeap(), 0, semaphore_name);
        semaphore_name = nullptr;
        HeapFree(GetProcessHeap(), 0, waitable_timer_name);
        waitable_timer_name = nullptr;
        if (timer_modify_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(timer_modify_error == ERROR_SUCCESS ? 34 : 35);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE job_query = OpenJobObjectW(JOB_OBJECT_QUERY, FALSE, job_object_name);
        const DWORD job_query_error = job_query ? ERROR_SUCCESS : GetLastError();
        if (job_query) CloseHandle(job_query);
        if (job_query_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, job_object_name);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(job_query_error == ERROR_SUCCESS ? 36 : 37);
        }
        SetLastError(ERROR_SUCCESS);
        HANDLE job_set = OpenJobObjectW(JOB_OBJECT_SET_ATTRIBUTES, FALSE, job_object_name);
        const DWORD job_set_error = job_set ? ERROR_SUCCESS : GetLastError();
        if (job_set) CloseHandle(job_set);
        HeapFree(GetProcessHeap(), 0, job_object_name);
        job_object_name = nullptr;
        if (job_set_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(job_set_error == ERROR_SUCCESS ? 38 : 39);
        }
        if (registry_write != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(registry_write == ERROR_SUCCESS ? 14 : 15);
        }
    }

    if (write_brokered_handle) {
        // Positive control: the same DuplicateHandle helper must recognize a
        // known-valid inherited handle before it is used to test the omitted
        // decoy. This prevents an always-failing probe from looking successful.
        HANDLE positive_control_duplicate = nullptr;
        DWORD positive_control_error = ERROR_SUCCESS;
        if (!TryDuplicateHandleForInspection(brokered_read_handle,
                &positive_control_duplicate, &positive_control_error)) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(59);
        }
        if (!CloseHandle(positive_control_duplicate)) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(60);
        }

        // A matching file identity means the deliberately unlisted handle
        // crossed the process boundary despite the explicit handle allow-list.
        HANDLE excluded_handle_duplicate = nullptr;
        DWORD excluded_duplicate_error = ERROR_SUCCESS;
        const bool excluded_handle_present = TryDuplicateHandleForInspection(
            brokered_excluded_handle, &excluded_handle_duplicate,
            &excluded_duplicate_error);
        if (!excluded_handle_present &&
            excluded_duplicate_error != ERROR_INVALID_HANDLE) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(49);
        }
        if (excluded_handle_present) {
            BY_HANDLE_FILE_INFORMATION excluded_handle_info{};
            const BOOL identity_read = GetFileInformationByHandle(
                excluded_handle_duplicate, &excluded_handle_info);
            const DWORD identity_error = identity_read ? ERROR_SUCCESS : GetLastError();
            const BOOL duplicate_closed = CloseHandle(excluded_handle_duplicate);
            if (!identity_read || !duplicate_closed) {
                HeapFree(GetProcessHeap(), 0, brokered_resource_path);
                HeapFree(GetProcessHeap(), 0, marker_path);
                ExitProcess(50);
            }
            if (excluded_handle_info.dwVolumeSerialNumber == excluded_volume_serial &&
                excluded_handle_info.nFileIndexHigh == excluded_file_index_high &&
                excluded_handle_info.nFileIndexLow == excluded_file_index_low) {
                HeapFree(GetProcessHeap(), 0, brokered_resource_path);
                HeapFree(GetProcessHeap(), 0, marker_path);
                ExitProcess(48);
            }
        }

        SetLastError(ERROR_SUCCESS);
        HANDLE direct_open = CreateFileW(brokered_resource_path, FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        const DWORD direct_open_error = direct_open == INVALID_HANDLE_VALUE
            ? GetLastError() : ERROR_SUCCESS;
        if (direct_open != INVALID_HANDLE_VALUE) CloseHandle(direct_open);
        if (direct_open_error != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(direct_open_error == ERROR_SUCCESS ? 40 : 41);
        }

        const char payload[] = "brokered-resource-handle";
        DWORD written = 0;
        if (!WriteFile(brokered_resource_handle, payload,
                static_cast<DWORD>(sizeof(payload) - 1), &written, nullptr) ||
            written != sizeof(payload) - 1) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(42);
        }

        // Verify the append-only grant behaviorally as well as through
        // DuplicateHandle rights checks: it must not permit reading file data.
        char append_read_probe[sizeof(payload)]{};
        DWORD append_read_bytes = 0;
        SetLastError(ERROR_SUCCESS);
        if (ReadFile(brokered_resource_handle, append_read_probe,
                static_cast<DWORD>(sizeof(append_read_probe) - 1),
                &append_read_bytes, nullptr)) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(86);
        }
        if (GetLastError() != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(87);
        }

        char observed[sizeof(payload)]{};
        DWORD read_bytes = 0;
        if (!ReadFile(brokered_read_handle, observed, sizeof(observed) - 1,
                &read_bytes, nullptr) || read_bytes != sizeof(payload) - 1) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(43);
        }
        for (DWORD i = 0; i < read_bytes; ++i) {
            if (observed[i] != payload[i]) {
                HeapFree(GetProcessHeap(), 0, brokered_resource_path);
                HeapFree(GetProcessHeap(), 0, marker_path);
                ExitProcess(43);
            }
        }

        SetLastError(ERROR_SUCCESS);
        if (WriteFile(brokered_read_handle, payload,
                static_cast<DWORD>(sizeof(payload) - 1), &written, nullptr)) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(44);
        }
        if (GetLastError() != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(45);
        }

        SetLastError(ERROR_SUCCESS);
        if (SetEndOfFile(brokered_resource_handle)) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(46);
        }
        if (GetLastError() != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(47);
        }

        // An append-only grant must not permit marking the underlying file
        // for deletion. This uses the disposable fixture file and requires
        // the DELETE right; an unexpected success fails the worker proof.
        FILE_DISPOSITION_INFO disposition_info{};
        disposition_info.DeleteFile = TRUE;
        SetLastError(ERROR_SUCCESS);
        if (SetFileInformationByHandle(brokered_resource_handle,
                FileDispositionInfo, &disposition_info,
                sizeof(disposition_info))) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(48);
        }
        if (GetLastError() != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(49);
        }

        // Re-submit the file's existing basic metadata through the
        // append-only handle. Even a no-op metadata update requires
        // FILE_WRITE_ATTRIBUTES, which this handle must not possess.
        FILE_BASIC_INFO existing_basic_info{};
        if (!GetFileInformationByHandleEx(brokered_read_handle,
                FileBasicInfo, &existing_basic_info,
                sizeof(existing_basic_info))) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(88);
        }
        SetLastError(ERROR_SUCCESS);
        if (SetFileInformationByHandle(brokered_resource_handle,
                FileBasicInfo, &existing_basic_info,
                sizeof(existing_basic_info))) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(89);
        }
        if (GetLastError() != ERROR_ACCESS_DENIED) {
            HeapFree(GetProcessHeap(), 0, brokered_resource_path);
            HeapFree(GetProcessHeap(), 0, marker_path);
            ExitProcess(90);
        }

        // Duplicating an inherited handle with a broader requested access
        // mask must not manufacture rights that the broker never granted.
        // These checks do not mutate the file; an unexpected successful
        // duplicate is immediately closed and fails the fixture.
        const bool append_no_write_data = DuplicateRequestIsDenied(
            brokered_resource_handle, FILE_WRITE_DATA);
        const bool append_no_read_data = DuplicateRequestIsDenied(
            brokered_resource_handle, FILE_READ_DATA);
        const bool append_no_delete = DuplicateRequestIsDenied(
            brokered_resource_handle, DELETE);
        const bool append_no_write_dac = DuplicateRequestIsDenied(
            brokered_resource_handle, WRITE_DAC);
        const bool append_no_write_owner = DuplicateRequestIsDenied(
            brokered_resource_handle, WRITE_OWNER);
        const bool append_no_write_attributes = DuplicateRequestIsDenied(
            brokered_resource_handle, FILE_WRITE_ATTRIBUTES);
        const bool append_no_write_ea = DuplicateRequestIsDenied(
            brokered_resource_handle, FILE_WRITE_EA);
        const bool append_no_generic_write = DuplicateRequestIsDenied(
            brokered_resource_handle, GENERIC_WRITE);
        const bool append_no_generic_all = DuplicateRequestIsDenied(
            brokered_resource_handle, GENERIC_ALL);
        const bool append_no_read_ea = DuplicateRequestIsDenied(
            brokered_resource_handle, FILE_READ_EA);
        const bool append_no_read_control = DuplicateRequestIsDenied(
            brokered_resource_handle, READ_CONTROL);
        const bool append_no_generic_read = DuplicateRequestIsDenied(
            brokered_resource_handle, GENERIC_READ);
        const bool read_no_write_data = DuplicateRequestIsDenied(
            brokered_read_handle, FILE_WRITE_DATA);
        const bool read_no_append_data = DuplicateRequestIsDenied(
            brokered_read_handle, FILE_APPEND_DATA);
        const bool read_no_delete = DuplicateRequestIsDenied(
            brokered_read_handle, DELETE);
        const bool read_no_write_dac = DuplicateRequestIsDenied(
            brokered_read_handle, WRITE_DAC);
        const bool read_no_write_owner = DuplicateRequestIsDenied(
            brokered_read_handle, WRITE_OWNER);
        const bool read_no_write_attributes = DuplicateRequestIsDenied(
            brokered_read_handle, FILE_WRITE_ATTRIBUTES);
        const bool read_no_write_ea = DuplicateRequestIsDenied(
            brokered_read_handle, FILE_WRITE_EA);
        const bool read_no_generic_write = DuplicateRequestIsDenied(
            brokered_read_handle, GENERIC_WRITE);
        const bool read_no_generic_all = DuplicateRequestIsDenied(
            brokered_read_handle, GENERIC_ALL);
        const bool read_no_read_ea = DuplicateRequestIsDenied(
            brokered_read_handle, FILE_READ_EA);
        const bool read_no_read_control = DuplicateRequestIsDenied(
            brokered_read_handle, READ_CONTROL);
        const bool read_no_generic_read = DuplicateRequestIsDenied(
            brokered_read_handle, GENERIC_READ);
        // Keep each assertion's failure distinguishable in the broker's
        // observed child exit code. This is diagnostic-only: every requested
        // right remains required to be denied, and no check is skipped.
        if (!append_no_write_data) ExitProcess(60);
        if (!append_no_read_data) ExitProcess(61);
        if (!append_no_delete) ExitProcess(62);
        if (!append_no_write_dac) ExitProcess(63);
        if (!append_no_write_owner) ExitProcess(64);
        if (!append_no_write_attributes) ExitProcess(65);
        if (!append_no_write_ea) ExitProcess(66);
        if (!append_no_generic_write) ExitProcess(67);
        if (!append_no_generic_all) ExitProcess(68);
        if (!append_no_read_ea) ExitProcess(70);
        if (!append_no_read_control) ExitProcess(71);
        if (!append_no_generic_read) ExitProcess(72);
        if (!read_no_write_data) ExitProcess(73);
        if (!read_no_append_data) ExitProcess(74);
        if (!read_no_delete) ExitProcess(75);
        if (!read_no_write_dac) ExitProcess(76);
        if (!read_no_write_owner) ExitProcess(77);
        if (!read_no_write_attributes) ExitProcess(78);
        if (!read_no_write_ea) ExitProcess(79);
        if (!read_no_generic_write) ExitProcess(80);
        if (!read_no_generic_all) ExitProcess(81);
        if (!read_no_read_ea) ExitProcess(83);
        if (!read_no_read_control) ExitProcess(84);
        if (!read_no_generic_read) ExitProcess(85);
        HeapFree(GetProcessHeap(), 0, brokered_resource_path);
    }

    if (section_name) HeapFree(GetProcessHeap(), 0, section_name);
    if (mutex_name) HeapFree(GetProcessHeap(), 0, mutex_name);
    if (semaphore_name) HeapFree(GetProcessHeap(), 0, semaphore_name);
    if (waitable_timer_name) HeapFree(GetProcessHeap(), 0, waitable_timer_name);
    if (job_object_name) HeapFree(GetProcessHeap(), 0, job_object_name);
    const bool marker_ok = WriteMarker(marker_path);
    HeapFree(GetProcessHeap(), 0, marker_path);
    if (!marker_ok) ExitProcess(4);
    // Only the broker's actual worker receives --hold-open. Other fixture
    // callers (including the LocalService LowBox and diagnostic matrix) must
    // finish normally after publishing their marker.
    if (hold_open_for_job_close) Sleep(INFINITE);
    ExitProcess(0);
}
