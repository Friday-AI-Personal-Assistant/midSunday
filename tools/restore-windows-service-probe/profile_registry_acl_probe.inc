// Included inside ReportLocalServiceAppContainerRegistryAccess after RevertToSelf.
AppendReport(L"system-broker-profile-registry-all-access-acl-probe=entered");
// Diagnostic-only: grant only the rights observed denied by ProcMon to this run's
// service SID on the mapping root, package key, and Children key; test, then restore
// every original DACL byte-for-byte. No persistent permission change is permitted.
{
    struct ProbeKey {
        HKEY handle = nullptr;
        std::wstring label;
        std::wstring path;
        std::vector<BYTE> descriptor;
        PACL original_dacl = nullptr;
        PACL modified_dacl = nullptr;
        ACCESS_MASK diagnostic_rights = 0;
        bool changed = false;
    };
    const std::wstring root_path =
        L"S-1-5-19\\Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppContainer\\Mappings";
    ProbeKey keys[3];
    keys[0].label = L"mapping-root";
    keys[0].path = root_path;
    keys[0].diagnostic_rights = DELETE | WRITE_DAC | WRITE_OWNER;
    keys[1].label = L"package-mapping";
    keys[1].path = root_path + L"\\" + g_package_sid;
    keys[1].diagnostic_rights = DELETE | WRITE_DAC | WRITE_OWNER;
    keys[2].label = L"package-children";
    keys[2].path = root_path + L"\\" + g_package_sid + L"\\Children";
    keys[2].diagnostic_rights = KEY_SET_VALUE | KEY_CREATE_SUB_KEY | DELETE | WRITE_DAC | WRITE_OWNER;

    DWORD setup_error = ERROR_SUCCESS;
    bool ready = !g_service_sid.empty() && !g_package_sid.empty();
    if (!ready) setup_error = ERROR_INVALID_PARAMETER;

    for (auto& key : keys) {
        if (!ready) break;
        const LSTATUS open_status = RegOpenKeyExW(HKEY_USERS, key.path.c_str(), 0,
            READ_CONTROL | WRITE_DAC, &key.handle);
        if (open_status != ERROR_SUCCESS) {
            ready = false;
            setup_error = open_status;
            break;
        }
        DWORD needed = 0;
        LSTATUS status = RegGetKeySecurity(key.handle, DACL_SECURITY_INFORMATION,
            nullptr, &needed);
        if (status != ERROR_INSUFFICIENT_BUFFER || needed == 0 || needed > 65536) {
            ready = false;
            setup_error = status == ERROR_SUCCESS ? ERROR_INVALID_DATA : status;
            break;
        }
        key.descriptor.resize(needed);
        status = RegGetKeySecurity(key.handle, DACL_SECURITY_INFORMATION,
            reinterpret_cast<PSECURITY_DESCRIPTOR>(key.descriptor.data()), &needed);
        if (status != ERROR_SUCCESS) {
            ready = false;
            setup_error = status;
            break;
        }
        BOOL present = FALSE, defaulted = FALSE;
        if (!GetSecurityDescriptorDacl(
                reinterpret_cast<PSECURITY_DESCRIPTOR>(key.descriptor.data()),
                &present, &key.original_dacl, &defaulted) || !present || !key.original_dacl) {
            ready = false;
            setup_error = ERROR_INVALID_ACL;
            break;
        }
    }

    PSID service_sid = nullptr;
    if (ready && !ConvertStringSidToSidW(g_service_sid.c_str(), &service_sid)) {
        ready = false;
        setup_error = GetLastError();
    }

    if (ready) {
        for (auto& key : keys) {
            EXPLICIT_ACCESSW entry{};
            entry.grfAccessPermissions = key.diagnostic_rights;
            entry.grfAccessMode = GRANT_ACCESS;
            entry.grfInheritance = NO_INHERITANCE;
            BuildTrusteeWithSidW(&entry.Trustee, service_sid);
            const DWORD acl_status = SetEntriesInAclW(1, &entry,
                key.original_dacl, &key.modified_dacl);
            if (acl_status != ERROR_SUCCESS) {
                ready = false;
                setup_error = acl_status;
                break;
            }
            const DWORD set_status = SetSecurityInfo(key.handle, SE_REGISTRY_KEY,
                DACL_SECURITY_INFORMATION, nullptr, nullptr, key.modified_dacl, nullptr);
            if (set_status != ERROR_SUCCESS) {
                ready = false;
                setup_error = set_status;
                break;
            }
            key.changed = true;
        }
    }

    bool impersonated = false;
    bool duplicate_created = false;
    bool all_access_opened = false;
    bool api_called = false;
    BOOL api_created = FALSE;
    DWORD duplicate_error = ERROR_SUCCESS;
    DWORD api_error = ERROR_SUCCESS;
    Handle primary_duplicate;
    Handle appcontainer_result;
    PSID package_sid = nullptr;

    if (ready) {
        SetLastError(ERROR_SUCCESS);
        // The impersonation token is intentionally opened with only
        // TOKEN_QUERY | TOKEN_IMPERSONATE; it is not a duplication source.
        // Use the separately verified SCM primary-token handle, whose
        // acquisition explicitly includes TOKEN_DUPLICATE, for this disposable
        // primary duplicate. The source token itself remains unchanged.
        const BOOL duplicated = DuplicateTokenEx(source_primary_token, TOKEN_ALL_ACCESS,
            nullptr, SecurityImpersonation, TokenPrimary, &primary_duplicate.value);
        duplicate_created = duplicated && primary_duplicate.value != nullptr;
        duplicate_error = duplicate_created ? ERROR_SUCCESS : GetLastError();

        if (duplicate_created) {
            impersonated = ImpersonateLoggedOnUser(impersonation_token) != FALSE;
            if (impersonated) {
                HKEY root_test = nullptr, profile_test = nullptr, children_test = nullptr;
                const LSTATUS root_status = RegOpenKeyExW(HKEY_USERS,
                    keys[0].path.c_str(), 0, KEY_ALL_ACCESS, &root_test);
                const LSTATUS profile_status = RegOpenKeyExW(HKEY_USERS,
                    keys[1].path.c_str(), 0, KEY_ALL_ACCESS, &profile_test);
                const ACCESS_MASK children_required = KEY_SET_VALUE | KEY_CREATE_SUB_KEY |
                    DELETE | WRITE_DAC | WRITE_OWNER | READ_CONTROL;
                const LSTATUS children_status = RegOpenKeyExW(HKEY_USERS,
                    keys[2].path.c_str(), 0, children_required, &children_test);
                all_access_opened = root_status == ERROR_SUCCESS &&
                    profile_status == ERROR_SUCCESS && children_status == ERROR_SUCCESS;
                if (root_test) RegCloseKey(root_test);
                if (profile_test) RegCloseKey(profile_test);
                if (children_test) RegCloseKey(children_test);

                if (all_access_opened) {
                    if (ConvertStringSidToSidW(g_package_sid.c_str(), &package_sid)) {
                        using CreateAppContainerTokenFunction =
                            BOOL (WINAPI*)(HANDLE, PSECURITY_CAPABILITIES, PHANDLE);
                        HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
                        auto create_appcontainer_token = kernelbase
                            ? reinterpret_cast<CreateAppContainerTokenFunction>(
                                GetProcAddress(kernelbase, "CreateAppContainerToken"))
                            : nullptr;
                        if (create_appcontainer_token) {
                            SECURITY_CAPABILITIES security{};
                            security.AppContainerSid = package_sid;
                            SetLastError(ERROR_SUCCESS);
                            api_called = true;
                            api_created = create_appcontainer_token(
                                primary_duplicate.value, &security, &appcontainer_result.value);
                            api_error = api_created ? ERROR_SUCCESS : GetLastError();
                        } else {
                            api_error = ERROR_PROC_NOT_FOUND;
                        }
                    } else {
                        api_error = GetLastError();
                    }
                } else {
                    api_error = (root_status != ERROR_SUCCESS) ? root_status : profile_status;
                }

                if (RevertToSelf()) {
                    impersonated = false;
                } else if (setup_error == ERROR_SUCCESS) {
                    setup_error = GetLastError();
                }
            } else {
                setup_error = GetLastError();
            }
        } else {
            setup_error = duplicate_error;
        }
    }

    // Always restore every DACL that was successfully changed, then compare
    // the restored ACL bytes with the saved original before closing the key.
    bool restored = true;
    for (auto& key : keys) {
        if (key.changed) {
            const DWORD restore_status = SetSecurityInfo(key.handle, SE_REGISTRY_KEY,
                DACL_SECURITY_INFORMATION, nullptr, nullptr, key.original_dacl, nullptr);
            if (restore_status != ERROR_SUCCESS) {
                restored = false;
            } else {
                DWORD needed = 0;
                LSTATUS query_status = RegGetKeySecurity(key.handle,
                    DACL_SECURITY_INFORMATION, nullptr, &needed);
                std::vector<BYTE> verify_descriptor;
                if (query_status == ERROR_INSUFFICIENT_BUFFER && needed > 0 && needed <= 65536) {
                    verify_descriptor.resize(needed);
                    query_status = RegGetKeySecurity(key.handle, DACL_SECURITY_INFORMATION,
                        reinterpret_cast<PSECURITY_DESCRIPTOR>(verify_descriptor.data()), &needed);
                }
                BOOL present = FALSE, defaulted = FALSE;
                PACL verify_dacl = nullptr;
                bool equal = false;
                if (query_status == ERROR_SUCCESS &&
                    GetSecurityDescriptorDacl(
                        reinterpret_cast<PSECURITY_DESCRIPTOR>(verify_descriptor.data()),
                        &present, &verify_dacl, &defaulted) && present && verify_dacl) {
                    ACL_SIZE_INFORMATION before{}, after{};
                    if (GetAclInformation(key.original_dacl, &before, sizeof(before), AclSizeInformation) &&
                        GetAclInformation(verify_dacl, &after, sizeof(after), AclSizeInformation) &&
                        before.AclBytesInUse == after.AclBytesInUse &&
                        std::memcmp(key.original_dacl, verify_dacl, before.AclBytesInUse) == 0)
                        equal = true;
                }
                if (!equal) restored = false;
            }
        }
        if (key.modified_dacl) LocalFree(key.modified_dacl);
        if (key.handle) RegCloseKey(key.handle);
    }

    if (impersonated) {
        if (RevertToSelf()) impersonated = false;
        else restored = false;
    }
    if (package_sid) LocalFree(package_sid);
    if (service_sid) LocalFree(service_sid);

    std::wstringstream result;
    result << L"system-broker-profile-registry-all-access-acl-probe="
        << L"ready=" << (ready ? 1 : 0)
        << L";setup-win32=" << setup_error
        << L";granted-root-leaf-mask=0x" << std::hex << keys[0].diagnostic_rights
        << L";granted-children-mask=0x" << keys[2].diagnostic_rights << std::dec
        << L";duplicate=" << (duplicate_created ? L"success" : L"failed")
        << L";duplicate-win32=" << duplicate_error
        << L";all-access-opened=" << (all_access_opened ? 1 : 0)
        << L";api-called=" << (api_called ? 1 : 0)
        << L";api=" << (api_created ? L"success" : L"failed")
        << L";api-win32=" << api_error
        << L";dacl-restored-exactly=" << (restored ? 1 : 0);
    AppendReport(result.str());
    AppendReport(L"system-broker-profile-registry-all-access-acl-probe=reported");

    if (!restored)
        throw std::runtime_error("disposable AppContainer registry ACL probe failed exact DACL restoration or thread reversion");
    if (appcontainer_result.value) {
        CloseHandle(appcontainer_result.value);
        appcontainer_result.value = nullptr;
    }
}
