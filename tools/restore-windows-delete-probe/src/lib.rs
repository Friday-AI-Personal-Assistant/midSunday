//! Isolated Windows-only experiment for handle-bound regular-file deletion.
//!
//! This does not pin the parent directory, make pathname opening race-free,
//! prove directory cleanup, or implement production restore deletion.

#![cfg(windows)]

use std::ffi::c_void;
use std::fs;
use std::io;
use std::iter::once;
use std::os::windows::ffi::OsStrExt;
use std::path::Path;

type Handle = *mut c_void;

const DELETE_ACCESS: u32 = 0x0001_0000;
const FILE_READ_ATTRIBUTES: u32 = 0x0000_0080;
const FILE_SHARE_READ: u32 = 0x0000_0001;
const FILE_SHARE_WRITE: u32 = 0x0000_0002;
const FILE_SHARE_DELETE: u32 = 0x0000_0004;
const OPEN_EXISTING: u32 = 3;
const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
const FILE_ATTRIBUTE_DIRECTORY: u32 = 0x0000_0010;
const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x0000_0400;
const FILE_DISPOSITION_INFO_EX_CLASS: i32 = 21;
const FILE_DISPOSITION_DELETE: u32 = 0x0000_0001;
const FILE_DISPOSITION_POSIX_SEMANTICS: u32 = 0x0000_0002;
const INVALID_HANDLE_VALUE: Handle = -1isize as Handle;

#[repr(C)]
#[derive(Default)]
struct FileTime {
    low: u32,
    high: u32,
}

#[repr(C)]
#[derive(Default)]
struct ByHandleFileInformation {
    attributes: u32,
    creation_time: FileTime,
    last_access_time: FileTime,
    last_write_time: FileTime,
    volume_serial_number: u32,
    file_size_high: u32,
    file_size_low: u32,
    number_of_links: u32,
    file_index_high: u32,
    file_index_low: u32,
}

#[repr(C)]
struct FileDispositionInfoEx {
    flags: u32,
}

#[link(name = "kernel32")]
unsafe extern "system" {
    fn CreateFileW(
        file_name: *const u16,
        desired_access: u32,
        share_mode: u32,
        security_attributes: *mut c_void,
        creation_disposition: u32,
        flags_and_attributes: u32,
        template_file: Handle,
    ) -> Handle;

    fn GetFileInformationByHandle(
        file: Handle,
        information: *mut ByHandleFileInformation,
    ) -> i32;

    fn SetFileInformationByHandle(
        file: Handle,
        information_class: i32,
        information: *const c_void,
        buffer_size: u32,
    ) -> i32;

    fn CloseHandle(object: Handle) -> i32;
}

struct OwnedHandle(Handle);

impl OwnedHandle {
    fn open_regular_file_for_disposition(path: &Path) -> io::Result<Self> {
        let wide_path: Vec<u16> = path.as_os_str().encode_wide().chain(once(0)).collect();
        // SAFETY: wide_path is NUL-terminated and remains alive for the call.
        let handle = unsafe {
            CreateFileW(
                wide_path.as_ptr(),
                DELETE_ACCESS | FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                std::ptr::null_mut(),
                OPEN_EXISTING,
                FILE_FLAG_OPEN_REPARSE_POINT,
                std::ptr::null_mut(),
            )
        };

        if handle == INVALID_HANDLE_VALUE {
            return Err(io::Error::last_os_error());
        }

        let owned = Self(handle);
        let info = owned.information()?;
        if info.attributes & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "refusing to operate on a reparse point",
            ));
        }
        if info.attributes & FILE_ATTRIBUTE_DIRECTORY != 0 {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "this probe accepts regular files only",
            ));
        }
        Ok(owned)
    }

    fn information(&self) -> io::Result<ByHandleFileInformation> {
        let mut information = ByHandleFileInformation::default();
        // SAFETY: self owns a valid file handle and information is writable.
        let success = unsafe { GetFileInformationByHandle(self.0, &mut information) };
        if success == 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(information)
    }

    fn identity(&self) -> io::Result<(u32, u32, u32)> {
        let info = self.information()?;
        Ok((
            info.volume_serial_number,
            info.file_index_high,
            info.file_index_low,
        ))
    }

    fn request_posix_delete(&self) -> io::Result<()> {
        let info = FileDispositionInfoEx {
            flags: FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS,
        };
        // SAFETY: self owns a valid handle opened with DELETE access; info has
        // the documented FILE_DISPOSITION_INFORMATION_EX layout.
        let success = unsafe {
            SetFileInformationByHandle(
                self.0,
                FILE_DISPOSITION_INFO_EX_CLASS,
                (&info as *const FileDispositionInfoEx).cast(),
                std::mem::size_of::<FileDispositionInfoEx>() as u32,
            )
        };
        if success == 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(())
    }
}

impl Drop for OwnedHandle {
    fn drop(&mut self) {
        // SAFETY: this wrapper uniquely owns the handle.
        unsafe {
            CloseHandle(self.0);
        }
    }
}

#[test]
fn disposition_removes_opened_original_not_same_name_replacement() {
    let root = tempfile::tempdir().expect("temporary root should be created");
    let original_path = root.path().join("workspace-file.sqlite3");
    let moved_original_path = root.path().join("renamed-original.sqlite3");
    let outside_sentinel = root.path().join("outside-sentinel.txt");

    fs::write(&original_path, b"original-object").expect("original file should be written");
    fs::write(&outside_sentinel, b"untouched-sentinel")
        .expect("outside sentinel should be written");

    let original_handle = OwnedHandle::open_regular_file_for_disposition(&original_path)
        .expect("original file should open without following reparse points");
    let original_identity = original_handle.identity().expect("original identity should be readable");

    fs::rename(&original_path, &moved_original_path)
        .expect("share-delete handle should permit renaming the original");
    fs::write(&original_path, b"replacement-object")
        .expect("replacement should be created at the original pathname");

    let replacement_handle = OwnedHandle::open_regular_file_for_disposition(&original_path)
        .expect("replacement should open");
    let replacement_identity = replacement_handle
        .identity()
        .expect("replacement identity should be readable");
    assert_ne!(
        original_identity, replacement_identity,
        "replacement must have a distinct volume/file identity"
    );
    drop(replacement_handle);

    original_handle
        .request_posix_delete()
        .expect("filesystem must support handle-bound POSIX disposition; no path fallback is allowed");
    drop(original_handle);

    assert!(
        !moved_original_path.exists(),
        "the renamed original object should be removed when its disposition handle closes"
    );
    assert_eq!(
        fs::read(&original_path).expect("replacement must remain"),
        b"replacement-object",
        "the replacement at the old name must remain untouched"
    );
    assert_eq!(
        fs::read(&outside_sentinel).expect("outside sentinel must remain"),
        b"untouched-sentinel",
        "the unrelated sentinel must remain untouched"
    );
}
