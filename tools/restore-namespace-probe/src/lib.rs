//! Test-only probes for capability-relative restore workspace namespace behaviour.
//!
//! These tests do not establish safe deletion, adversarial race resistance,
//! SQLite locking, WAL support, or crash durability.

use cap_std::fs::Dir;
use std::fs;
use std::io;
use std::path::Path;
use tempfile::tempdir;

fn open_capability(path: &Path) -> io::Result<Dir> {
    Dir::open_ambient_dir(path, cap_std::ambient_authority())
}

#[test]
fn retained_directory_capability_does_not_follow_replacement_path() {
    let parent = tempdir().expect("temporary parent should be created");
    let workspace = parent.path().join("workspace");
    let moved = parent.path().join("workspace-original");

    fs::create_dir(&workspace).expect("workspace should be created");
    fs::write(workspace.join("marker"), b"original").expect("original marker should be written");

    let capability = open_capability(&workspace).expect("workspace capability should open");
    let rename = fs::rename(&workspace, &moved);

    #[cfg(windows)]
    {
        assert!(
            rename.is_err(),
            "the retained directory handle should prevent rename while it is open"
        );
        assert_eq!(
            capability
                .read_to_string("marker")
                .expect("capability should still read original marker"),
            "original"
        );
    }

    #[cfg(unix)]
    {
        rename.expect("Unix-like runner should permit renaming the open directory");
        fs::create_dir(&workspace).expect("replacement workspace should be created");
        fs::write(workspace.join("marker"), b"replacement")
            .expect("replacement marker should be written");

        assert_eq!(
            capability
                .read_to_string("marker")
                .expect("capability should remain attached to the opened directory"),
            "original"
        );
        assert_eq!(
            fs::read_to_string(workspace.join("marker"))
                .expect("ambient path should resolve to replacement"),
            "replacement"
        );
    }
}

#[test]
fn capability_rejects_parent_traversal() {
    let root = tempdir().expect("temporary root should be created");
    let outside = tempdir().expect("separate outside directory should be created");
    fs::write(outside.path().join("sentinel"), b"outside")
        .expect("outside sentinel should be written");

    let capability = open_capability(root.path()).expect("root capability should open");
    assert!(
        capability.open("../sentinel").is_err(),
        "parent traversal must not escape the opened directory"
    );
}

#[cfg(unix)]
#[test]
fn capability_rejects_symlink_escape() {
    use std::os::unix::fs::symlink;

    let root = tempdir().expect("temporary root should be created");
    let outside = tempdir().expect("outside directory should be created");
    fs::write(outside.path().join("sentinel"), b"outside")
        .expect("outside sentinel should be written");
    symlink(outside.path(), root.path().join("escape"))
        .expect("escape symlink should be created");

    let capability = open_capability(root.path()).expect("root capability should open");
    assert!(
        capability.open("escape/sentinel").is_err(),
        "a symlink must not escape the capability root"
    );
}


#[cfg(unix)]
fn opened_file_identity(file: &cap_std::fs::File) -> io::Result<(u64, u64)> {
    use cap_std::fs::MetadataExt;

    let metadata = file.metadata()?;
    Ok((metadata.dev(), metadata.ino()))
}

#[cfg(windows)]
fn opened_file_identity(file: &cap_std::fs::File) -> io::Result<(u32, u64)> {
    use std::mem::MaybeUninit;
    use std::os::windows::io::AsRawHandle;
    use windows_sys::Win32::Storage::FileSystem::{
        GetFileInformationByHandle, BY_HANDLE_FILE_INFORMATION,
    };

    let mut information = MaybeUninit::<BY_HANDLE_FILE_INFORMATION>::zeroed();
    let succeeded = unsafe {
        GetFileInformationByHandle(file.as_raw_handle() as _, information.as_mut_ptr())
    };
    if succeeded == 0 {
        return Err(io::Error::last_os_error());
    }

    let information = unsafe { information.assume_init() };
    let file_index =
        (u64::from(information.nFileIndexHigh) << 32) | u64::from(information.nFileIndexLow);
    Ok((information.dwVolumeSerialNumber, file_index))
}

#[test]
fn child_file_identity_comes_from_open_handle_not_re_resolved_path() {
    use std::io::Read;

    let parent = tempdir().expect("temporary parent should be created");
    let workspace = parent.path().join("workspace");
    let moved = parent.path().join("workspace-original");
    fs::create_dir(&workspace).expect("workspace should be created");
    fs::write(workspace.join("child.txt"), b"original-object")
        .expect("original child should be written");

    let capability = open_capability(&workspace).expect("workspace capability should open");
    let opened = capability
        .open("child.txt")
        .expect("child should open relative to the retained directory capability");
    let original_identity = opened_file_identity(&opened).expect("native identity should come from the opened handle");

    // Move the original object out of the old name, then put a different file
    // at that name. The retained handle must continue to identify the original.
    fs::rename(workspace.join("child.txt"), &moved)
        .expect("open child should be renameable on supported CI filesystems");
    fs::write(workspace.join("child.txt"), b"replacement-object")
        .expect("replacement child should be written");

    let still_open_identity = opened_file_identity(&opened).expect("identity must be sampled from the retained handle");
    assert_eq!(
        still_open_identity, original_identity,
        "metadata from the retained handle must continue to identify the original object"
    );

    let replacement = capability
        .open("child.txt")
        .expect("replacement should open through the same pinned directory capability");
    let replacement_identity = opened_file_identity(&replacement).expect("replacement identity should come from its opened handle");
    assert_ne!(
        original_identity, replacement_identity,
        "replacement must have a distinct native file identity"
    );

    let mut original_contents = String::new();
    let mut opened = opened;
    opened
        .read_to_string(&mut original_contents)
        .expect("retained handle should still read the original object");
    assert_eq!(original_contents, "original-object");

    let mut replacement_contents = String::new();
    let mut replacement = replacement;
    replacement
        .read_to_string(&mut replacement_contents)
        .expect("replacement handle should read the replacement contents");
    assert_eq!(replacement_contents, "replacement-object");
}


#[test]
fn directory_capability_writes_remain_anchored_after_root_path_substitution() {
    let parent = tempdir().expect("temporary parent should be created");
    let workspace = parent.path().join("workspace");
    let moved = parent.path().join("workspace-original");

    fs::create_dir(&workspace).expect("workspace should be created");
    let capability = open_capability(&workspace).expect("workspace capability should open");

    let rename = fs::rename(&workspace, &moved);

    #[cfg(windows)]
    {
        assert!(
            rename.is_err(),
            "the retained directory handle should prevent replacement while it is open"
        );
        capability
            .create_dir("capability-created")
            .expect("directory should be created relative to the retained capability");
        capability
            .write("capability-created/marker", b"anchored")
            .expect("file should be written relative to the retained capability");
        assert_eq!(
            fs::read(moved.join("capability-created/marker")).unwrap_err().kind(),
            io::ErrorKind::NotFound
        );
        assert_eq!(
            fs::read(workspace.join("capability-created/marker"))
                .expect("the original workspace remains at its path"),
            b"anchored"
        );
    }

    #[cfg(unix)]
    {
        rename.expect("Unix-like runner should permit renaming the open directory");
        fs::create_dir(&workspace).expect("replacement workspace should be created");
        fs::write(workspace.join("replacement-marker"), b"replacement")
            .expect("replacement marker should be written");

        capability
            .create_dir("capability-created")
            .expect("directory should be created inside the originally opened directory");
        capability
            .write("capability-created/marker", b"anchored")
            .expect("file should be written through the retained directory capability");

        assert_eq!(
            fs::read(moved.join("capability-created/marker"))
                .expect("capability write must land in the original directory"),
            b"anchored"
        );
        assert!(
            !workspace.join("capability-created").exists(),
            "the replacement path must not receive capability-relative writes"
        );
        assert_eq!(
            fs::read(workspace.join("replacement-marker")).unwrap(),
            b"replacement"
        );
    }
}


#[cfg(unix)]
#[test]
fn capability_mutations_cannot_escape_through_directory_symlinks() {
    use std::os::unix::fs::symlink;

    let parent = tempdir().expect("temporary parent should be created");
    let workspace = parent.path().join("workspace");
    let outside = parent.path().join("outside");
    fs::create_dir(&workspace).unwrap();
    fs::create_dir(&outside).unwrap();
    fs::write(outside.join("sentinel"), b"untouched").unwrap();
    symlink(&outside, workspace.join("escape")).expect("directory symlink should be created");

    let capability = open_capability(&workspace).expect("workspace capability should open");
    assert!(
        capability.write("escape/sentinel", b"overwritten").is_err(),
        "capability-relative write must not follow a symlink outside the workspace"
    );
    assert!(
        capability.create_dir_all("escape/created").is_err(),
        "directory creation must not traverse a symlink outside the workspace"
    );

    assert_eq!(fs::read(outside.join("sentinel")).unwrap(), b"untouched");
    assert!(!outside.join("created").exists());
}

#[cfg(windows)]
#[test]
fn capability_mutations_cannot_escape_through_directory_reparse_points() {
    let parent = tempdir().expect("temporary parent should be created");
    let workspace = parent.path().join("workspace");
    let outside = parent.path().join("outside");
    fs::create_dir(&workspace).unwrap();
    fs::create_dir(&outside).unwrap();
    fs::write(outside.join("sentinel"), b"untouched").unwrap();
    std::os::windows::fs::symlink_dir(&outside, workspace.join("escape"))
        .expect("Windows CI must permit directory symlink creation");

    let capability = open_capability(&workspace).expect("workspace capability should open");
    assert!(
        capability.write("escape/sentinel", b"overwritten").is_err(),
        "capability-relative write must not follow a directory reparse point outside the workspace"
    );
    assert!(
        capability.create_dir_all("escape/created").is_err(),
        "directory creation must not traverse a directory reparse point outside the workspace"
    );

    assert_eq!(fs::read(outside.join("sentinel")).unwrap(), b"untouched");
    assert!(!outside.join("created").exists());
}


#[cfg(unix)]
#[test]
fn capability_recursive_cleanup_removes_nested_links_without_following_targets() {
    use std::os::unix::fs::symlink;

    let parent = tempdir().expect("temporary parent should be created");
    let workspace = parent.path().join("workspace");
    let outside_dir = parent.path().join("outside-dir");
    let outside_file = parent.path().join("outside-file.txt");
    fs::create_dir(&workspace).unwrap();
    fs::create_dir(&outside_dir).unwrap();
    fs::write(outside_dir.join("directory-sentinel"), b"outside-directory-data").unwrap();
    fs::write(&outside_file, b"outside-file-data").unwrap();

    let cleanup = workspace.join("cleanup");
    fs::create_dir(&cleanup).unwrap();
    symlink(&outside_dir, cleanup.join("directory-link")).unwrap();
    symlink(&outside_file, cleanup.join("file-link")).unwrap();

    let capability = open_capability(&workspace).expect("workspace capability should open");
    capability
        .remove_dir_all("cleanup")
        .expect("recursive cleanup should remove the tree and its link entries");

    assert!(!cleanup.exists(), "the capability-owned cleanup tree should be removed");
    assert_eq!(fs::read(outside_dir.join("directory-sentinel")).unwrap(), b"outside-directory-data");
    assert_eq!(fs::read(&outside_file).unwrap(), b"outside-file-data");
}

#[cfg(windows)]
#[test]
fn capability_recursive_cleanup_removes_nested_reparse_points_without_following_targets() {
    let parent = tempdir().expect("temporary parent should be created");
    let workspace = parent.path().join("workspace");
    let outside_dir = parent.path().join("outside-dir");
    let outside_file = parent.path().join("outside-file.txt");
    fs::create_dir(&workspace).unwrap();
    fs::create_dir(&outside_dir).unwrap();
    fs::write(outside_dir.join("directory-sentinel"), b"outside-directory-data").unwrap();
    fs::write(&outside_file, b"outside-file-data").unwrap();

    let cleanup = workspace.join("cleanup");
    fs::create_dir(&cleanup).unwrap();
    std::os::windows::fs::symlink_dir(&outside_dir, cleanup.join("directory-link"))
        .expect("Windows CI must permit directory symlink creation");
    std::os::windows::fs::symlink_file(&outside_file, cleanup.join("file-link"))
        .expect("Windows CI must permit file symlink creation");

    let capability = open_capability(&workspace).expect("workspace capability should open");
    capability
        .remove_dir_all("cleanup")
        .expect("recursive cleanup should remove the tree and its reparse-point entries");

    assert!(!cleanup.exists(), "the capability-owned cleanup tree should be removed");
    assert_eq!(fs::read(outside_dir.join("directory-sentinel")).unwrap(), b"outside-directory-data");
    assert_eq!(fs::read(&outside_file).unwrap(), b"outside-file-data");
}


#[test]
fn capability_recursive_cleanup_remains_anchored_after_root_path_substitution() {
    let parent = tempdir().expect("temporary parent should be created");
    let workspace = parent.path().join("workspace");
    let moved = parent.path().join("workspace-original");
    fs::create_dir(&workspace).expect("workspace should be created");
    let cleanup = workspace.join("cleanup");
    fs::create_dir(&cleanup).expect("cleanup subtree should be created");
    fs::write(cleanup.join("marker"), b"original-cleanup")
        .expect("original cleanup marker should be written");

    let capability = open_capability(&workspace).expect("workspace capability should open");
    let rename = fs::rename(&workspace, &moved);

    #[cfg(windows)]
    {
        assert!(
            rename.is_err(),
            "the retained directory handle should prevent root rename while it is open"
        );
        fs::create_dir(workspace.join("replacement-sentinel"))
            .expect("sentinel directory should be created in the still-pinned root");
        capability
            .remove_dir_all("cleanup")
            .expect("cleanup should be removed relative to the retained directory capability");
        assert!(!workspace.join("cleanup").exists());
        assert!(
            workspace.join("replacement-sentinel").is_dir(),
            "unrelated data in the pinned root must remain"
        );
    }

    #[cfg(unix)]
    {
        rename.expect("Unix-like runner should permit renaming the open directory");
        fs::create_dir(&workspace).expect("replacement workspace should be created");
        fs::create_dir(workspace.join("replacement-cleanup"))
            .expect("replacement cleanup directory should be created");
        fs::write(
            workspace.join("replacement-cleanup/marker"),
            b"replacement-must-survive",
        )
        .expect("replacement marker should be written");

        capability
            .remove_dir_all("cleanup")
            .expect("cleanup should be removed inside the originally opened directory");
        assert!(
            !moved.join("cleanup").exists(),
            "the original cleanup subtree should be removed"
        );
        assert_eq!(
            fs::read(workspace.join("replacement-cleanup/marker")).unwrap(),
            b"replacement-must-survive",
            "the replacement path must not be affected by capability-relative deletion"
        );
    }
}
