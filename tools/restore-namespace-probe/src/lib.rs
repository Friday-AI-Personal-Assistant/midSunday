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
