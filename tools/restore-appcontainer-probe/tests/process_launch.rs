#![cfg(windows)]

use std::{ffi::c_void, io, mem::{size_of, zeroed}, os::windows::ffi::OsStrExt, ptr};
use windows_sys::Win32::{
    Foundation::{CloseHandle, GetLastError, HANDLE, WAIT_OBJECT_0, WAIT_TIMEOUT},
    Security::{
        EqualSid, GetTokenInformation, SECURITY_CAPABILITIES,
        TOKEN_APPCONTAINER_INFORMATION, TokenAppContainerSid, TokenCapabilities,
        TokenIsAppContainer, TOKEN_QUERY,
    },
    System::{
        JobObjects::{
            AssignProcessToJobObject, CreateJobObjectW, IsProcessInJob,
            SetInformationJobObject, JOBOBJECT_EXTENDED_LIMIT_INFORMATION,
            JobObjectExtendedLimitInformation, JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE,
        },
        Threading::{
            CreateProcessW, OpenProcessToken, DeleteProcThreadAttributeList, InitializeProcThreadAttributeList,
            UpdateProcThreadAttribute, WaitForSingleObject, TerminateProcess,
            CREATE_SUSPENDED, EXTENDED_STARTUPINFO_PRESENT, PROCESS_INFORMATION,
            PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, STARTUPINFOEXW,
            LPPROC_THREAD_ATTRIBUTE_LIST,
        },
    },
};
use midsunday_restore_appcontainer_probe::create_or_resolve_profile_sid;

struct Handle(HANDLE);
impl Handle {
    fn new(raw: HANDLE, label: &str) -> io::Result<Self> {
        if raw.is_null() { Err(io::Error::new(io::ErrorKind::Other, format!("{label} returned a null handle"))) } else { Ok(Self(raw)) }
    }
    fn raw(&self) -> HANDLE { self.0 }
}
impl Drop for Handle { fn drop(&mut self) { unsafe { CloseHandle(self.0); } } }

struct ProcessGuard(Handle);
impl Drop for ProcessGuard {
    fn drop(&mut self) {
        unsafe { let _ = TerminateProcess(self.0.raw(), 0xE001); let _ = WaitForSingleObject(self.0.raw(), 5_000); }
    }
}

struct AttributeList { storage: Vec<usize>, raw: LPPROC_THREAD_ATTRIBUTE_LIST }
impl AttributeList {
    fn new() -> io::Result<Self> {
        let mut required = 0usize;
        unsafe { InitializeProcThreadAttributeList(ptr::null_mut(), 1, 0, &mut required); }
        if required == 0 { return Err(io::Error::new(io::ErrorKind::Other, "attribute-list sizing returned zero")); }
        let mut storage = vec![0usize; (required + size_of::<usize>() - 1) / size_of::<usize>()];
        let raw = storage.as_mut_ptr() as *mut c_void;
        if unsafe { InitializeProcThreadAttributeList(raw, 1, 0, &mut required) } == 0 { return Err(io::Error::last_os_error()); }
        Ok(Self { storage, raw })
    }
}
impl Drop for AttributeList {
    fn drop(&mut self) { let _keep_storage_alive = &self.storage; unsafe { DeleteProcThreadAttributeList(self.raw); } }
}

// TokenAppContainerSid and TokenCapabilities return variable-sized token
// information. Query the required size first instead of assuming the fixed
// header alone is sufficient; Windows reports ERROR_INSUFFICIENT_BUFFER (122).
fn token_information_buffer(token: HANDLE, class: windows_sys::Win32::Security::TOKEN_INFORMATION_CLASS, label: &str) -> io::Result<(Vec<usize>, u32)> {
    let mut needed = 0u32;
    let first = unsafe { GetTokenInformation(token, class, ptr::null_mut(), 0, &mut needed) };
    if first != 0 || unsafe { GetLastError() } != 122 {
        return Err(io::Error::new(io::ErrorKind::Other, format!("{label} sizing query did not return ERROR_INSUFFICIENT_BUFFER (result={first}, error={})", unsafe { GetLastError() })));
    }
    if needed < size_of::<u32>() as u32 {
        return Err(io::Error::new(io::ErrorKind::InvalidData, format!("{label} returned an invalid buffer size: {needed}")));
    }
    let words = (needed as usize + size_of::<usize>() - 1) / size_of::<usize>();
    let mut buffer = vec![0usize; words];
    let capacity = (buffer.len() * size_of::<usize>()) as u32;
    let mut returned = 0u32;
    if unsafe { GetTokenInformation(token, class, buffer.as_mut_ptr() as *mut c_void, capacity, &mut returned) } == 0 {
        return Err(io::Error::new(io::ErrorKind::Other, format!("{label} retrieval failed: {}", io::Error::last_os_error())));
    }
    if returned > capacity || returned < size_of::<u32>() as u32 {
        return Err(io::Error::new(io::ErrorKind::InvalidData, format!("{label} returned an invalid data length: {returned}")));
    }
    Ok((buffer, returned))
}

fn verify_child_token(process: HANDLE, expected_sid: &midsunday_restore_appcontainer_probe::OwnedSid) -> io::Result<()> {
    let mut raw_token: HANDLE = ptr::null_mut();
    if unsafe { OpenProcessToken(process, TOKEN_QUERY, &mut raw_token) } == 0 { return Err(io::Error::last_os_error()); }
    let token = Handle::new(raw_token, "OpenProcessToken")?;

    let mut is_app_container = 0u32;
    let mut returned = 0u32;
    if unsafe { GetTokenInformation(token.raw(), TokenIsAppContainer, &mut is_app_container as *mut _ as *mut c_void, size_of::<u32>() as u32, &mut returned) } == 0 {
        return Err(io::Error::new(io::ErrorKind::Other, format!("TokenIsAppContainer query failed: {}", io::Error::last_os_error())));
    }
    if is_app_container != 1 { return Err(io::Error::new(io::ErrorKind::PermissionDenied, "child token is not an AppContainer")); }

    let (app_buffer, app_returned) = token_information_buffer(token.raw(), TokenAppContainerSid, "TokenAppContainerSid")?;
    if app_returned < size_of::<TOKEN_APPCONTAINER_INFORMATION>() as u32 {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "TokenAppContainerSid returned a truncated structure"));
    }
    let app_info = unsafe { ptr::read_unaligned(app_buffer.as_ptr() as *const TOKEN_APPCONTAINER_INFORMATION) };
    if app_info.TokenAppContainer.is_null() || unsafe { EqualSid(app_info.TokenAppContainer, expected_sid.as_ptr()) } == 0 {
        return Err(io::Error::new(io::ErrorKind::PermissionDenied, "child AppContainer SID does not match the expected profile"));
    }

    let (capability_buffer, capability_returned) = token_information_buffer(token.raw(), TokenCapabilities, "TokenCapabilities")?;
    if capability_returned < size_of::<u32>() as u32 {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "TokenCapabilities returned a truncated group count"));
    }
    let group_count = unsafe { *(capability_buffer.as_ptr() as *const u32) };
    if group_count != 0 { return Err(io::Error::new(io::ErrorKind::PermissionDenied, format!("expected zero capabilities, found {group_count}"))); }
    Ok(())
}

#[test]
fn suspended_child_has_expected_appcontainer_token_and_job_before_execution() {
    let profile_sid = create_or_resolve_profile_sid().expect("stable AppContainer profile must resolve");
    let fixture = std::path::PathBuf::from(env!("CARGO_BIN_EXE_appcontainer-fixture"));
    assert!(fixture.is_file(), "separately built fixture executable must exist");

    let mut security = SECURITY_CAPABILITIES { AppContainerSid: profile_sid.as_ptr(), Capabilities: ptr::null_mut(), CapabilityCount: 0, Reserved: 0 };
    let attributes = AttributeList::new().expect("attribute list must initialize");
    if unsafe {
        UpdateProcThreadAttribute(attributes.raw, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES as usize,
            &mut security as *mut _ as *mut c_void, size_of::<SECURITY_CAPABILITIES>(), ptr::null_mut(), ptr::null())
    } == 0 { panic!("security-capabilities attribute failed: {}", unsafe { GetLastError() }); }

    let mut startup: STARTUPINFOEXW = unsafe { zeroed() };
    startup.StartupInfo.cb = size_of::<STARTUPINFOEXW>() as u32;
    startup.lpAttributeList = attributes.raw;
    let application: Vec<u16> = fixture.as_os_str().encode_wide().chain(Some(0)).collect();
    let mut process_info: PROCESS_INFORMATION = unsafe { zeroed() };
    if unsafe {
        CreateProcessW(application.as_ptr(), ptr::null_mut(), ptr::null(), ptr::null_mut(), 0,
            CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, ptr::null(), ptr::null(),
            &startup.StartupInfo, &mut process_info)
    } == 0 { panic!("CreateProcessW(AppContainer, CREATE_SUSPENDED) failed: {}", unsafe { GetLastError() }); }

    let process = ProcessGuard(Handle::new(process_info.hProcess, "process").unwrap());
    let primary_thread = Handle::new(process_info.hThread, "primary thread").unwrap();
    let job = Handle::new(unsafe { CreateJobObjectW(ptr::null(), ptr::null()) }, "CreateJobObjectW").unwrap();
    let mut limits: JOBOBJECT_EXTENDED_LIMIT_INFORMATION = unsafe { zeroed() };
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    assert_ne!(unsafe { SetInformationJobObject(job.raw(), JobObjectExtendedLimitInformation,
        &limits as *const _ as *const c_void, size_of::<JOBOBJECT_EXTENDED_LIMIT_INFORMATION>() as u32) }, 0);

    verify_child_token(process.0.raw(), &profile_sid).expect("suspended child token must match expected AppContainer");
    assert_ne!(unsafe { AssignProcessToJobObject(job.raw(), process.0.raw()) }, 0, "suspended child must be assigned to Job Object");
    let mut in_job = 0i32;
    assert_ne!(unsafe { IsProcessInJob(process.0.raw(), job.raw(), &mut in_job) }, 0);
    assert_eq!(in_job, 1, "child must be in Job Object before resume");

    assert_eq!(unsafe { WaitForSingleObject(process.0.raw(), 100) }, WAIT_TIMEOUT, "fixture must not run while suspended");
    assert_ne!(unsafe { windows_sys::Win32::System::Threading::ResumeThread(primary_thread.raw()) }, u32::MAX);
    assert_eq!(unsafe { WaitForSingleObject(process.0.raw(), 100) }, WAIT_TIMEOUT, "fixture should remain alive after resume");

    drop(job);
    assert_eq!(unsafe { WaitForSingleObject(process.0.raw(), 5_000) }, WAIT_OBJECT_0, "kill-on-close must terminate the worker");
}
