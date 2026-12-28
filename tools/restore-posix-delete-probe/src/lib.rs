//! Deterministic POSIX check-then-unlink replacement interleaving probe.
//!
//! This is test-only evidence that unlinkat acts on the current directory entry,
//! not on the inode previously inspected with fstatat. It is not safe cleanup.

#![cfg(unix)]

use std::ffi::CString;
use std::fs::{self, File};
use std::os::fd::AsRawFd;
use tempfile::tempdir;

fn identity_at(parent_fd: libc::c_int, name: &CString) -> (libc::dev_t, libc::ino_t) {
    let mut metadata = std::mem::MaybeUninit::<libc::stat>::uninit();
    // SAFETY: parent_fd is an open directory descriptor, name is NUL-terminated,
    // and metadata points to writable storage for struct stat.
    let result = unsafe {
        libc::fstatat(
            parent_fd,
            name.as_ptr(),
            metadata.as_mut_ptr(),
            libc::AT_SYMLINK_NOFOLLOW,
        )
    };
    assert_eq!(result, 0, "fstatat should inspect the current entry");
    // SAFETY: fstatat succeeded and initialized the struct.
    let metadata = unsafe { metadata.assume_init() };
    (metadata.st_dev, metadata.st_ino)
}

fn run_replacement_interleaving_probe(platform: &str) {
    let root = tempdir().expect("temporary directory should be created");
    let original = root.path().join("candidate");
    let moved_original = root.path().join("original-object");
    let replacement_source = root.path().join("replacement-source");
    let sentinel = root.path().join("sentinel");
    fs::write(&original, b"original-object").expect("original should be created");
    fs::write(&replacement_source, b"replacement-object")
        .expect("replacement source should be created");
    fs::write(&sentinel, b"outside-sentinel").expect("sentinel should be created");

    let parent = File::open(root.path()).expect("parent directory should open");
    let parent_fd = parent.as_raw_fd();
    let candidate_name = CString::new("candidate").unwrap();
    let original_identity = identity_at(parent_fd, &candidate_name);

    // Deterministic stand-in for an attacker winning the gap between the
    // metadata check and unlinkat: replace the checked name with another inode.
    fs::rename(&original, &moved_original).expect("original should be moved aside");
    fs::rename(&replacement_source, &original).expect("replacement should take old name");
    let replacement_identity = identity_at(parent_fd, &candidate_name);
    assert_ne!(
        original_identity, replacement_identity,
        "{platform}: replacement must have a different device/inode identity"
    );

    // This is the vulnerable final operation: it is relative to the pinned
    // parent, but it is still name-based and therefore removes the replacement.
    // SAFETY: parent_fd remains valid, candidate_name is NUL-terminated, and
    // flags=0 requests removal of this directory entry without following it.
    let result = unsafe { libc::unlinkat(parent_fd, candidate_name.as_ptr(), 0) };
    assert_eq!(result, 0, "{platform}: unlinkat should remove current entry");

    assert!(
        !original.exists(),
        "{platform}: replacement at the checked name was removed"
    );
    assert_eq!(
        fs::read(&moved_original).expect("previously checked original must remain"),
        b"original-object"
    );
    assert_eq!(
        fs::read(&sentinel).expect("unrelated sentinel must remain"),
        b"outside-sentinel"
    );
}

#[cfg(target_os = "linux")]
#[test]
fn linux_fstatat_then_unlinkat_is_not_identity_atomic() {
    run_replacement_interleaving_probe("Linux");
}

#[cfg(target_os = "macos")]
#[test]
fn macos_fstatat_then_unlinkat_is_not_identity_atomic() {
    run_replacement_interleaving_probe("macOS");
}
