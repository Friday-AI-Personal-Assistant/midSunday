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
fn opened_file_identity(metadata: &std::fs::Metadata) -> (u64, u64) {
    use std::os::unix::fs::MetadataExt;
    (metadata.dev(), metadata.ino())
}

#[cfg(windows)]
fn opened_file_identity(metadata: &std::fs::Metadata) -> (u32, u64) {
    use std::os::windows::fs::MetadataExt;
    (
        metadata
            .volume_serial_number()
            .expect("opened file volume identity should be available"),
        metadata
            .file_index()
            .expect("opened file index should be available"),
    )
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
    let original_identity = opened_file_identity(
        &opened.metadata().expect("metadata should come from the opened child handle"),
    );

    // Move the original object out of the old name, then put a different file
    // at that name. The retained handle must continue to identify the original.
    fs::rename(workspace.join("child.txt"), &moved)
        .expect("open child should be renameable on supported CI filesystems");
    fs::write(workspace.join("child.txt"), b"replacement-object")
        .expect("replacement child should be written");

    let still_open_identity = opened_file_identity(
        &opened
            .metadata()
            .expect("identity must be sampled from the already-open handle"),
    );
    assert_eq!(
        still_open_identity, original_identity,
        "metadata from the retained handle must continue to identify the original object"
    );

    let replacement = capability
        .open("child.txt")
        .expect("replacement should open through the same pinned directory capability");
    let replacement_identity = opened_file_identity(
        &replacement
            .metadata()
            .expect("replacement identity should come from its opened handle"),
    );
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
