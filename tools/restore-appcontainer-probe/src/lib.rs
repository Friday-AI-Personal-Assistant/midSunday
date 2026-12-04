//! Windows-only, test-only probe for AppContainer profile identity lifecycle.
//!
//! This stage creates/resolves a stable profile and verifies the returned SID.
//! It does not launch a process, configure ACLs, or establish a sandbox.

#![cfg(windows)]

use std::{ffi::OsStr, io, iter::once, os::windows::ffi::OsStrExt, ptr};
use windows_sys::Win32::Security::{
    EqualSid, FreeSid, GetLengthSid, IsValidSid, PSID,
};
use windows_sys::Win32::Security::Isolation::{
    CreateAppContainerProfile, DeriveAppContainerSidFromAppContainerName,
};

const PROFILE_NAME: &str = "com.midsunday.restore.worker.probe.v1";
const HRESULT_ALREADY_EXISTS: i32 = 0x8007_00B7u32 as i32;

struct OwnedSid(PSID);

impl OwnedSid {
    fn new(pointer: PSID) -> io::Result<Self> {
        if pointer.is_null() {
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                "Windows returned a null AppContainer SID",
            ));
        }
        let sid = Self(pointer);
        // SAFETY: pointer is the SID returned by the documented Userenv APIs.
        if unsafe { IsValidSid(sid.0) } == 0 {
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                "Windows returned an invalid AppContainer SID",
            ));
        }
        // SAFETY: the SID has just passed IsValidSid.
        if unsafe { GetLengthSid(sid.0) } == 0 {
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                "Windows returned an AppContainer SID with zero length",
            ));
        }
        Ok(sid)
    }

    fn as_ptr(&self) -> PSID {
        self.0
    }
}

impl Drop for OwnedSid {
    fn drop(&mut self) {
        // SAFETY: CreateAppContainerProfile and DeriveAppContainerSidFromAppContainerName
        // document that their returned SID allocations must be released with FreeSid.
        unsafe {
            FreeSid(self.0);
        }
    }
}

fn wide(value: &str) -> Vec<u16> {
    OsStr::new(value).encode_wide().chain(once(0)).collect()
}

fn create_or_resolve_profile_sid() -> io::Result<OwnedSid> {
    let name = wide(PROFILE_NAME);
    let display = wide("midSunday Restore Worker Probe");
    let description = wide("Test-only AppContainer profile identity probe");
    let mut sid: PSID = ptr::null_mut();

    // SAFETY: all strings are NUL-terminated and remain alive for the call.
    // The initial profile deliberately has zero capabilities.
    let result = unsafe {
        CreateAppContainerProfile(
            name.as_ptr(),
            display.as_ptr(),
            description.as_ptr(),
            ptr::null(),
            0,
            &mut sid,
        )
    };

    if result >= 0 {
        return OwnedSid::new(sid);
    }

    if result != HRESULT_ALREADY_EXISTS {
        return Err(io::Error::new(
            io::ErrorKind::Other,
            format!("CreateAppContainerProfile failed with HRESULT 0x{:08X}", result as u32),
        ));
    }

    // An existing profile is the only failure that permits SID derivation.
    // Any other profile-creation failure remains a hard failure.
    // SAFETY: name is NUL-terminated and sid is a valid output pointer.
    let result = unsafe { DeriveAppContainerSidFromAppContainerName(name.as_ptr(), &mut sid) };
    if result < 0 {
        return Err(io::Error::new(
            io::ErrorKind::Other,
            format!(
                "DeriveAppContainerSidFromAppContainerName failed with HRESULT 0x{:08X}",
                result as u32
            ),
        ));
    }

    OwnedSid::new(sid)
}

fn derive_existing_profile_sid() -> io::Result<OwnedSid> {
    let name = wide(PROFILE_NAME);
    let mut sid: PSID = ptr::null_mut();

    // SAFETY: name is NUL-terminated and sid is a valid output pointer.
    let result = unsafe { DeriveAppContainerSidFromAppContainerName(name.as_ptr(), &mut sid) };
    if result < 0 {
        return Err(io::Error::new(
            io::ErrorKind::Other,
            format!(
                "DeriveAppContainerSidFromAppContainerName failed with HRESULT 0x{:08X}",
                result as u32
            ),
        ));
    }

    OwnedSid::new(sid)
}

#[test]
fn profile_creation_and_derivation_resolve_the_same_valid_sid() {
    let created_or_resolved =
        create_or_resolve_profile_sid().expect("profile creation/resolution must succeed");
    let independently_derived =
        derive_existing_profile_sid().expect("existing profile SID must be derivable");

    // SAFETY: both pointers are owned, validated SIDs and remain alive here.
    assert_ne!(unsafe { GetLengthSid(created_or_resolved.as_ptr()) }, 0);
    assert_ne!(unsafe { GetLengthSid(independently_derived.as_ptr()) }, 0);
    assert_eq!(
        unsafe { EqualSid(created_or_resolved.as_ptr(), independently_derived.as_ptr()) },
        1,
        "profile creation and independent derivation must identify the same AppContainer"
    );
}
