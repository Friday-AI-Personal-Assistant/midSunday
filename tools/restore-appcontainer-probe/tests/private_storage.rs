#![cfg(windows)]

use std::{
    ffi::c_void,
    io,
    mem::{size_of, zeroed},
    os::windows::ffi::{OsStrExt, OsStringExt},
    path::{Path, PathBuf},
    ptr,
};
use windows_sys::Win32::{
    Foundation::{CloseHandle, GetLastError, HANDLE, WAIT_OBJECT_0},
    Security::{
        GetTokenInformation, SECURITY_CAPABILITIES, TokenIsAppContainer, TOKEN_QUERY,
    },
    System::{
        JobObjects::{
            AssignProcessToJobObject, CreateJobObjectW, IsProcessInJob, SetInformationJobObject,
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION, JobObjectExtendedLimitInformation,
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE,
        },
        Threading::{
            CreateProcessW, DeleteProcThreadAttributeList, GetExitCodeProcess,
            InitializeProcThreadAttributeList, OpenProcessToken, ResumeThread,
            UpdateProcThreadAttribute, WaitForSingleObject, TerminateProcess, CREATE_SUSPENDED,
            EXTENDED_STARTUPINFO_PRESENT, PROCESS_INFORMATION,
            PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, STARTUPINFOEXW,
            LPPROC_THREAD_ATTRIBUTE_LIST,
        },
    },
};
use midsunday_restore_appcontainer_probe::create_or_resolve_profile_sid;

const ERROR_ACCESS_DENIED: u32 = 5;
const FILE_SHARE_ALL: u32 = 0x0000_0001 | 0x0000_0002 | 0x0000_0004;
const OPEN_EXISTING: u32 = 3;
const FILE_FLAG_BACKUP_SEMANTICS: u32 = 0x0200_0000;
const WRITE_DAC: u32 = 0x0004_0000;
const INVALID_HANDLE_VALUE: HANDLE = -1isize as HANDLE;

#[link(name = "userenv")]
extern "system" {
    fn GetAppContainerFolderPath(psz_app_container_sid: *const u16, path: *mut *mut u16) -> i32;
}
#[link(name = "advapi32")]
extern "system" {
    fn ConvertSidToStringSidW(sid: *mut c_void, sid_string: *mut *mut u16) -> i32;
}
#[link(name = "ole32")]
extern "system" {
    fn CoTaskMemFree(memory: *const c_void);
}
#[link(name = "kernel32")]
extern "system" {
    fn LocalFree(memory: *mut c_void) -> *mut c_void;
    fn CreateFileW(
        path: *const u16,
        desired_access: u32,
        share_mode: u32,
        security_attributes: *const c_void,
        creation_disposition: u32,
        flags_and_attributes: u32,
        template_file: HANDLE,
    ) -> HANDLE;
}

struct Handle(HANDLE);
impl Handle {
    fn new(raw: HANDLE, label: &str) -> io::Result<Self> {
        if raw.is_null() || raw == INVALID_HANDLE_VALUE {
            Err(io::Error::new(io::ErrorKind::Other, format!("{label} returned an invalid handle")))
        } else {
            Ok(Self(raw))
        }
    }
    fn raw(&self) -> HANDLE { self.0 }
}
impl Drop for Handle {
    fn drop(&mut self) { unsafe { CloseHandle(self.0); } }
}

struct ProcessGuard(Handle);
impl Drop for ProcessGuard {
    fn drop(&mut self) {
        unsafe {
            let _ = TerminateProcess(self.0.raw(), 0xE605);
            let _ = WaitForSingleObject(self.0.raw(), 5_000);
        }
    }
}

struct AttributeList {
    storage: Vec<usize>,
    raw: LPPROC_THREAD_ATTRIBUTE_LIST,
}
impl AttributeList {
    fn new() -> io::Result<Self> {
        let mut required = 0usize;
        unsafe { InitializeProcThreadAttributeList(ptr::null_mut(), 1, 0, &mut required); }
        if required == 0 {
            return Err(io::Error::new(io::ErrorKind::Other, "attribute-list sizing returned zero"));
        }
        let mut storage = vec![0usize; (required + size_of::<usize>() - 1) / size_of::<usize>()];
        let raw = storage.as_mut_ptr() as LPPROC_THREAD_ATTRIBUTE_LIST;
        if unsafe { InitializeProcThreadAttributeList(raw, 1, 0, &mut required) } == 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(Self { storage, raw })
    }
}
impl Drop for AttributeList {
    fn drop(&mut self) {
        let _keep_storage_alive = &self.storage;
        unsafe { DeleteProcThreadAttributeList(self.raw); }
    }
}

fn profile_local_data_path(
    sid: &midsunday_restore_appcontainer_probe::OwnedSid,
) -> io::Result<PathBuf> {
    let mut sid_string: *mut u16 = ptr::null_mut();
    if unsafe { ConvertSidToStringSidW(sid.as_ptr(), &mut sid_string) } == 0 {
        return Err(io::Error::last_os_error());
    }

    let mut raw_path: *mut u16 = ptr::null_mut();
    let result = unsafe { GetAppContainerFolderPath(sid_string, &mut raw_path) };
    unsafe { LocalFree(sid_string as *mut c_void); }
    if result < 0 {
        return Err(io::Error::new(
            io::ErrorKind::Other,
            format!("GetAppContainerFolderPath failed with HRESULT 0x{:08X}", result as u32),
        ));
    }
    if raw_path.is_null() {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "GetAppContainerFolderPath returned a null path"));
    }

    let mut length = 0usize;
    unsafe {
        while *raw_path.add(length) != 0 { length += 1; }
    }
    let path = unsafe {
        PathBuf::from(std::ffi::OsString::from_wide(std::slice::from_raw_parts(raw_path, length)))
    };
    unsafe { CoTaskMemFree(raw_path as *const c_void); }
    Ok(path)
}

fn launch_fixture_and_wait(
    profile_sid: &midsunday_restore_appcontainer_probe::OwnedSid,
    fixture: &Path,
    mode: &str,
    marker_name: &str,
) -> io::Result<()> {
    let mut security = SECURITY_CAPABILITIES {
        AppContainerSid: profile_sid.as_ptr(),
        Capabilities: ptr::null_mut(),
        CapabilityCount: 0,
        Reserved: 0,
    };
    let attributes = AttributeList::new()?;
    if unsafe {
        UpdateProcThreadAttribute(
            attributes.raw,
            0,
            PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES as usize,
            &mut security as *mut _ as *mut c_void,
            size_of::<SECURITY_CAPABILITIES>(),
            ptr::null_mut(),
            ptr::null(),
        )
    } == 0 {
        return Err(io::Error::last_os_error());
    }

    let application: Vec<u16> = fixture.as_os_str().encode_wide().chain(Some(0)).collect();
    let mut command_line: Vec<u16> = Vec::new();
    command_line.push(b'"' as u16);
    command_line.extend(fixture.as_os_str().encode_wide());
    command_line.push(b'"' as u16);
    command_line.extend(format!(" --{mode} {marker_name}").encode_utf16());
    command_line.push(0);

    let mut startup: STARTUPINFOEXW = unsafe { zeroed() };
    startup.StartupInfo.cb = size_of::<STARTUPINFOEXW>() as u32;
    startup.lpAttributeList = attributes.raw;
    let mut info: PROCESS_INFORMATION = unsafe { zeroed() };
    if unsafe {
        CreateProcessW(
            application.as_ptr(),
            command_line.as_mut_ptr(),
            ptr::null(),
            ptr::null_mut(),
            0,
            CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
            ptr::null(),
            ptr::null(),
            &startup.StartupInfo,
            &mut info,
        )
    } == 0 {
        return Err(io::Error::last_os_error());
    }

    let process = ProcessGuard(Handle::new(info.hProcess, "AppContainer fixture process")?);
    let thread = Handle::new(info.hThread, "AppContainer fixture primary thread")?;
    let job = Handle::new(
        unsafe { CreateJobObjectW(ptr::null(), ptr::null()) },
        "CreateJobObjectW",
    )?;

    let mut limits: JOBOBJECT_EXTENDED_LIMIT_INFORMATION = unsafe { zeroed() };
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if unsafe {
        SetInformationJobObject(
            job.raw(),
            JobObjectExtendedLimitInformation,
            &limits as *const _ as *const c_void,
            size_of::<JOBOBJECT_EXTENDED_LIMIT_INFORMATION>() as u32,
        )
    } == 0 {
        return Err(io::Error::last_os_error());
    }

    if unsafe { AssignProcessToJobObject(job.raw(), process.0.raw()) } == 0 {
        return Err(io::Error::last_os_error());
    }
    let mut in_job = 0i32;
    if unsafe { IsProcessInJob(process.0.raw(), job.raw(), &mut in_job) } == 0 || in_job != 1 {
        return Err(io::Error::new(io::ErrorKind::Other, "fixture was not assigned to its kill-on-close Job Object"));
    }

    let mut raw_token: HANDLE = ptr::null_mut();
    if unsafe { OpenProcessToken(process.0.raw(), TOKEN_QUERY, &mut raw_token) } == 0 {
        return Err(io::Error::last_os_error());
    }
    let token = Handle::new(raw_token, "OpenProcessToken")?;
    let mut is_app_container = 0u32;
    let mut returned = 0u32;
    if unsafe {
        GetTokenInformation(
            token.raw(),
            TokenIsAppContainer,
            &mut is_app_container as *mut _ as *mut c_void,
            size_of::<u32>() as u32,
            &mut returned,
        )
    } == 0 {
        return Err(io::Error::last_os_error());
    }
    if is_app_container != 1 {
        return Err(io::Error::new(io::ErrorKind::PermissionDenied, "fixture token is not an AppContainer"));
    }

    if unsafe { ResumeThread(thread.raw()) } == u32::MAX {
        return Err(io::Error::last_os_error());
    }
    drop(thread);

    if unsafe { WaitForSingleObject(process.0.raw(), 10_000) } != WAIT_OBJECT_0 {
        return Err(io::Error::new(io::ErrorKind::TimedOut, "AppContainer fixture did not finish within ten seconds"));
    }
    let mut exit_code = u32::MAX;
    if unsafe { GetExitCodeProcess(process.0.raw(), &mut exit_code) } == 0 {
        return Err(io::Error::last_os_error());
    }
    if exit_code != 0 {
        return Err(io::Error::new(io::ErrorKind::Other, format!("AppContainer fixture exited with code {exit_code}")));
    }
    Ok(())
}

#[test]
fn same_user_peer_can_read_appcontainer_profile_storage_so_it_is_not_private_staging() {
    let profile_sid = create_or_resolve_profile_sid().expect("stable AppContainer profile must resolve");
    let profile_folder = profile_local_data_path(&profile_sid)
        .expect("Windows must resolve the profile local-data folder");
    assert!(profile_folder.is_absolute(), "profile folder must be an absolute path");

    let fixture = PathBuf::from(env!("CARGO_BIN_EXE_appcontainer-fixture"));
    assert!(fixture.is_file(), "separately built fixture executable must exist");
    let marker_name = format!("midsunday-private-staging-{}.probe", std::process::id());
    let marker_path = profile_folder.join(&marker_name);

    launch_fixture_and_wait(&profile_sid, &fixture, "write-marker", &marker_name)
        .expect("AppContainer fixture must create its marker and exit");

    // Characterize the rejected default profile-folder candidate. This test
    // intentionally proves that the ordinary same-user peer can read it.
    let peer_read = std::fs::read(&marker_path)
        .expect("same-user peer should reproduce the observed profile-folder read access");
    let peer_listing_succeeded = std::fs::read_dir(&profile_folder).is_ok();

    let folder_wide: Vec<u16> = profile_folder.as_os_str().encode_wide().chain(Some(0)).collect();
    let write_dac_handle = unsafe {
        CreateFileW(
            folder_wide.as_ptr(),
            WRITE_DAC,
            FILE_SHARE_ALL,
            ptr::null(),
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS,
            ptr::null_mut(),
        )
    };
    let peer_write_dac_succeeded = write_dac_handle != INVALID_HANDLE_VALUE;
    if peer_write_dac_succeeded {
        unsafe { CloseHandle(write_dac_handle); }
    }
    eprintln!(
        "Rejected AppContainer profile-folder candidate: same-user read succeeded; directory enumeration succeeded={peer_listing_succeeded}; WRITE_DAC succeeded={peer_write_dac_succeeded}"
    );

    let cleanup_result = launch_fixture_and_wait(&profile_sid, &fixture, "delete-marker", &marker_name);
    assert!(cleanup_result.is_ok(), "AppContainer identity must be able to remove its own marker: {cleanup_result:?}");

    assert_eq!(
        peer_read,
        b"midSunday private staging probe",
        "the same-user peer must reproduce the observed read access that disqualifies this folder as private staging"
    );
}

