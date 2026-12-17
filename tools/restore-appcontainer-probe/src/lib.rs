//! Windows-only, test-only probe for AppContainer profile identity lifecycle.
#![cfg(windows)]

use std::{ffi::OsStr, io, iter::once, os::windows::ffi::OsStrExt, ptr};
use windows_sys::Win32::Security::{EqualSid, FreeSid, GetLengthSid, IsValidSid, PSID};
use windows_sys::Win32::Security::Isolation::{CreateAppContainerProfile, DeriveAppContainerSidFromAppContainerName};

pub const PROFILE_NAME: &str = "com.midsunday.restore.worker.probe.v1";
const HRESULT_ALREADY_EXISTS: i32 = 0x8007_00B7u32 as i32;

pub struct OwnedSid(PSID);
impl OwnedSid {
    pub fn new(pointer: PSID) -> io::Result<Self> {
        if pointer.is_null() { return Err(io::Error::new(io::ErrorKind::InvalidData, "Windows returned a null AppContainer SID")); }
        let sid = Self(pointer);
        if unsafe { IsValidSid(sid.0) } == 0 { return Err(io::Error::new(io::ErrorKind::InvalidData, "Windows returned an invalid AppContainer SID")); }
        if unsafe { GetLengthSid(sid.0) } == 0 { return Err(io::Error::new(io::ErrorKind::InvalidData, "Windows returned an AppContainer SID with zero length")); }
        Ok(sid)
    }
    pub fn as_ptr(&self) -> PSID { self.0 }
}
impl Drop for OwnedSid {
    fn drop(&mut self) { unsafe { FreeSid(self.0); } }
}
pub fn wide(value: &str) -> Vec<u16> { OsStr::new(value).encode_wide().chain(once(0)).collect() }

pub fn create_or_resolve_profile_sid() -> io::Result<OwnedSid> {
    let name = wide(PROFILE_NAME);
    let display = wide("midSunday Restore Worker Probe");
    let description = wide("Test-only AppContainer process-launch proof");
    let mut sid: PSID = ptr::null_mut();
    let result = unsafe { CreateAppContainerProfile(name.as_ptr(), display.as_ptr(), description.as_ptr(), ptr::null(), 0, &mut sid) };
    if result >= 0 { return OwnedSid::new(sid); }
    if result != HRESULT_ALREADY_EXISTS {
        return Err(io::Error::new(io::ErrorKind::Other, format!("CreateAppContainerProfile failed with HRESULT 0x{:08X}", result as u32)));
    }
    let result = unsafe { DeriveAppContainerSidFromAppContainerName(name.as_ptr(), &mut sid) };
    if result < 0 {
        return Err(io::Error::new(io::ErrorKind::Other, format!("DeriveAppContainerSidFromAppContainerName failed with HRESULT 0x{:08X}", result as u32)));
    }
    OwnedSid::new(sid)
}
pub fn derive_existing_profile_sid() -> io::Result<OwnedSid> {
    let name = wide(PROFILE_NAME);
    let mut sid: PSID = ptr::null_mut();
    let result = unsafe { DeriveAppContainerSidFromAppContainerName(name.as_ptr(), &mut sid) };
    if result < 0 {
        return Err(io::Error::new(io::ErrorKind::Other, format!("DeriveAppContainerSidFromAppContainerName failed with HRESULT 0x{:08X}", result as u32)));
    }
    OwnedSid::new(sid)
}

#[test]
fn profile_creation_and_derivation_resolve_the_same_valid_sid() {
    let created = create_or_resolve_profile_sid().expect("profile creation/resolution must succeed");
    let derived = derive_existing_profile_sid().expect("existing profile SID must be derivable");
    assert_ne!(unsafe { GetLengthSid(created.as_ptr()) }, 0);
    assert_ne!(unsafe { GetLengthSid(derived.as_ptr()) }, 0);
    assert_eq!(unsafe { EqualSid(created.as_ptr(), derived.as_ptr()) }, 1);
}

#[cfg(windows)]
pub fn profile_local_data_path(sid: &OwnedSid) -> io::Result<std::path::PathBuf> {
    use std::{ffi::c_void, os::windows::ffi::OsStringExt};
    #[link(name = "userenv")]
    extern "system" { fn GetAppContainerFolderPath(psz_app_container_sid: *const u16, path: *mut *mut u16) -> i32; }
    #[link(name = "advapi32")]
    extern "system" { fn ConvertSidToStringSidW(sid: *mut c_void, sid_string: *mut *mut u16) -> i32; }
    #[link(name = "ole32")]
    extern "system" { fn CoTaskMemFree(memory: *const c_void); }
    #[link(name = "kernel32")]
    extern "system" { fn LocalFree(memory: *mut c_void) -> *mut c_void; }
    let mut sid_string: *mut u16 = ptr::null_mut();
    if unsafe { ConvertSidToStringSidW(sid.as_ptr(), &mut sid_string) } == 0 { return Err(io::Error::last_os_error()); }
    let mut raw_path: *mut u16 = ptr::null_mut();
    let result = unsafe { GetAppContainerFolderPath(sid_string, &mut raw_path) };
    unsafe { LocalFree(sid_string as *mut c_void); }
    if result < 0 { return Err(io::Error::new(io::ErrorKind::Other, format!("GetAppContainerFolderPath failed with HRESULT 0x{:08X}", result as u32))); }
    if raw_path.is_null() { return Err(io::Error::new(io::ErrorKind::InvalidData, "GetAppContainerFolderPath returned a null path")); }
    let mut length = 0usize;
    unsafe { while *raw_path.add(length) != 0 { length += 1; } }
    let path = unsafe { std::path::PathBuf::from(std::ffi::OsString::from_wide(std::slice::from_raw_parts(raw_path, length))) };
    unsafe { CoTaskMemFree(raw_path as *const c_void); }
    Ok(path)
}
