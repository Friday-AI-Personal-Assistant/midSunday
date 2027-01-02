//! Cross-process lifecycle management for sensitive plaintext restore workspaces.
//!
//! The lock is held for the complete restore transaction. Startup cleanup uses
//! the same OS-level exclusive lock, so it never removes a workspace owned by
//! another live midSunday process. Only exact app-generated directories under
//! the dedicated app-data root are eligible for removal.

use cap_std::fs::Dir;
use std::{
    fs::{self, File, OpenOptions},
    ffi::OsString,
    io,
    path::{Path, PathBuf},
};

const LOCK_FILE: &str = ".restore-workspaces.lock";
const INSTANCE_LOCK_FILE: &str = ".midsunday-instance.lock";
const WORKSPACE_ROOT: &str = "restore-workspaces";
const WORKSPACE_PREFIX: &str = "midsunday-restore-transaction-";
const WORKSPACE_CREATE_ATTEMPTS: usize = 32;

/// A uniquely-created workspace whose cleanup remains relative to the pinned root.
pub(crate) struct RestoreWorkspace {
    root: Dir,
    name: OsString,
    path: PathBuf,
    cleaned: bool,
}

impl RestoreWorkspace {
    pub(crate) fn path(&self) -> &Path { &self.path }

    pub(crate) fn close(mut self) -> io::Result<()> {
        self.root.remove_dir_all(&self.name)?;
        self.cleaned = true;
        Ok(())
    }
}

impl Drop for RestoreWorkspace {
    fn drop(&mut self) {
        if !self.cleaned {
            let _ = self.root.remove_dir_all(&self.name);
        }
    }
}

/// Held by the running desktop application for its entire lifetime. This is
/// deliberately separate from the restore-transaction lock so restore work
/// inside the owning application can still acquire its own lock.
pub(crate) struct ApplicationInstanceGuard {
    _lock: File,
}

impl ApplicationInstanceGuard {
    pub(crate) fn acquire(data_dir: &Path) -> Result<Self, String> {
        let lock = open_named_lock_file(data_dir, INSTANCE_LOCK_FILE)
            .map_err(|_| "The application instance lock could not be opened safely.".to_owned())?;
        lock.try_lock()
            .map_err(|_| "Another midSunday instance is already running. Close it before starting another instance.".to_owned())?;
        Ok(Self { _lock: lock })
    }
}

pub(crate) struct RestoreWorkspaceManager {
    _lock: File,
    // Retain the opened directory object for capability-relative startup cleanup.
    _root: Dir,
    root: PathBuf,
}

impl RestoreWorkspaceManager {
    /// Acquires the process-wide restore workspace lock, removes stale plaintext
    /// workspaces left by an earlier terminated process, and owns the lock until
    /// this manager is dropped.
    pub(crate) fn acquire(data_dir: &Path) -> Result<Self, String> {
        let lock = open_lock_file(data_dir)
            .map_err(|_| "The restore workspace lock could not be opened safely.".to_owned())?;
        lock.try_lock()
            .map_err(|_| "Another midSunday process is already using restore workspaces. Close the other instance and try again.".to_owned())?;

        let (root_capability, root) = open_workspace_root(data_dir)
            .map_err(|_| "The private restore workspace directory could not be prepared safely.".to_owned())?;
        cleanup_workspace_root(&root_capability)
            .map_err(|_| "An abandoned plaintext restore workspace could not be cleaned safely. Restore was stopped.".to_owned())?;

        Ok(Self { _lock: lock, _root: root_capability, root })
    }

    /// Creates a workspace exclusively beneath the retained root capability.
    /// The returned path is retained for legacy transaction consumers only; those
    /// consumers still re-resolve it and require a separate SQLite/VFS migration.
    pub(crate) fn create_workspace(&self) -> Result<RestoreWorkspace, String> {
        use rand::RngCore;

        for _ in 0..WORKSPACE_CREATE_ATTEMPTS {
            let mut random = [0u8; 16];
            rand::rngs::OsRng.fill_bytes(&mut random);
            let suffix = random.iter().map(|byte| format!("{byte:02x}")).collect::<String>();
            let name = OsString::from(format!("{WORKSPACE_PREFIX}{suffix}"));

            match self._root.create_dir(&name) {
                Ok(()) => {
                    let path = self.root.join(&name);
                    #[cfg(unix)]
                    {
                        use std::os::unix::fs::PermissionsExt;
                        self._root.set_permissions(
                            &name,
                            cap_std::fs::Permissions::from_std(fs::Permissions::from_mode(0o700)),
                        ).map_err(|_| {
                            let _ = self._root.remove_dir_all(&name);
                            "The plaintext restore workspace could not be restricted to its owner. Restore was stopped before writing database data.".to_owned()
                        })?;
                    }

                    let root = self._root.open_dir(".").map_err(|_| {
                        let _ = self._root.remove_dir_all(&name);
                        "The private restore workspace capability could not be retained safely.".to_owned()
                    })?;
                    return Ok(RestoreWorkspace { root, name, path, cleaned: false });
                }
                Err(error) if error.kind() == io::ErrorKind::AlreadyExists => continue,
                Err(_) => return Err("A private temporary workspace could not be created safely for the restore transaction.".to_owned()),
            }
        }

        Err("A unique private restore workspace could not be allocated safely. Restore was stopped.".to_owned())
    }
}

/// Cleans abandoned plaintext workspaces at application startup. If another
/// process currently owns the exclusive lock, cleanup is safely skipped.
pub(crate) fn cleanup_abandoned(data_dir: &Path) -> Result<bool, String> {
    let lock = open_lock_file(data_dir)
        .map_err(|_| "The restore workspace lock could not be opened safely.".to_owned())?;
    match lock.try_lock() {
        Ok(()) => {}
        Err(std::fs::TryLockError::WouldBlock) => return Ok(false),
        Err(std::fs::TryLockError::Error(_)) => {
            return Err("The restore workspace lock could not be acquired safely.".to_owned());
        }
    }

    let (root_capability, _root_path) = open_workspace_root(data_dir)
        .map_err(|_| "The private restore workspace directory could not be inspected safely.".to_owned())?;
    cleanup_workspace_root(&root_capability)
        .map_err(|_| "An abandoned plaintext restore workspace could not be removed safely.".to_owned())?;
    Ok(true)
}

/// Prepares application startup only when no other process owns the restore
/// workspace lock. A busy lock means a restore may be modifying the live
/// database, so the caller must stop before opening SQLite.
pub(crate) fn prepare_startup(data_dir: &Path) -> Result<(), String> {
    if cleanup_abandoned(data_dir)? {
        Ok(())
    } else {
        Err("Another midSunday process is already using restore workspaces. Close the other instance and try again.".to_owned())
    }
}

fn open_lock_file(data_dir: &Path) -> io::Result<File> {
    open_named_lock_file(data_dir, LOCK_FILE)
}

fn open_named_lock_file(data_dir: &Path, file_name: &str) -> io::Result<File> {
    fs::create_dir_all(data_dir)?;
    let path = data_dir.join(file_name);

    if let Ok(metadata) = fs::symlink_metadata(&path) {
        if !metadata.file_type().is_file() {
            return Err(io::Error::new(io::ErrorKind::InvalidData, "restore lock is not a regular file"));
        }
    }

    let mut options = OpenOptions::new();
    options.read(true).write(true).create(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        // O_NOFOLLOW closes the check/open race for the final lock-file path
        // component. The pre-open metadata check remains useful for a clear
        // rejection, but is not relied upon as the security boundary.
        #[cfg(any(target_os = "linux", target_os = "android"))]
        const O_NOFOLLOW: i32 = 0x20000;
        #[cfg(any(target_os = "macos", target_os = "ios", target_os = "freebsd"))]
        const O_NOFOLLOW: i32 = 0x100;
        #[cfg(any(target_os = "linux", target_os = "android"))]
        const O_NONBLOCK: i32 = 0x800;
        #[cfg(any(target_os = "macos", target_os = "ios", target_os = "freebsd"))]
        const O_NONBLOCK: i32 = 0x4;
        #[cfg(not(any(
            target_os = "linux",
            target_os = "android",
            target_os = "macos",
            target_os = "ios",
            target_os = "freebsd"
        )))]
        compile_error!("restore workspace lock opening needs an audited O_NOFOLLOW value for this Unix target");
        // Avoid blocking if an unexpected FIFO/device occupies either lock path.
        // The opened object is still required to be a regular file below.
        options.mode(0o600).custom_flags(O_NOFOLLOW | O_NONBLOCK);
    }
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        // Open the reparse point itself rather than following it. The opened
        // handle is inspected below before it can be used as the lock.
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
        // Do not share delete access: while this handle is alive, another
        // process cannot rename or remove the lock pathname and replace it
        // with a different file that would bypass the process-wide lock.
        const FILE_SHARE_READ_WRITE: u32 = 0x0000_0003;
        options
            .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT)
            .share_mode(FILE_SHARE_READ_WRITE);
    }
    let file = options.open(path)?;
    let opened_metadata = file.metadata()?;
    if opened_metadata.file_type().is_symlink() || !opened_metadata.is_file() {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "opened restore lock is not a regular non-reparse file"));
    }

    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        file.set_permissions(fs::Permissions::from_mode(0o600))?;
    }
    Ok(file)
}

/// Opens the app-owned workspace root relative to the already-open data
/// directory. The returned capability pins the directory object for cleanup;
/// the path is retained only for the existing tempfile-based workspace creator.
fn open_workspace_root(data_dir: &Path) -> io::Result<(Dir, PathBuf)> {
    fs::create_dir_all(data_dir)?;
    let parent = Dir::open_ambient_dir(data_dir, cap_std::ambient_authority())?;
    let root = match parent.open_dir(WORKSPACE_ROOT) {
        Ok(root) => root,
        Err(error) if error.kind() == io::ErrorKind::NotFound => {
            parent.create_dir(WORKSPACE_ROOT)?;
            parent.open_dir(WORKSPACE_ROOT)?
        }
        Err(error) => return Err(error),
    };

    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        root.set_permissions(
            ".",
            cap_std::fs::Permissions::from_std(fs::Permissions::from_mode(0o700)),
        )?;
    }

    Ok((root, data_dir.join(WORKSPACE_ROOT)))
}

/// Removes only exact app-generated child directories using the retained
/// directory capability. Entry inspection does not follow links, and recursive
/// deletion remains relative to the pinned root rather than its ambient path.
fn cleanup_workspace_root(root: &Dir) -> io::Result<()> {
    for entry in root.read_dir(".")? {
        let entry = entry?;
        let name = entry.file_name();
        if !name.to_string_lossy().starts_with(WORKSPACE_PREFIX) {
            continue;
        }
        if entry.file_type()?.is_dir() {
            root.remove_dir_all(&name)?;
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use tempfile::TempDir;

    #[test]
    fn application_instance_and_restore_transaction_locks_are_independent() {
        let data = TempDir::new().unwrap();
        let _instance = ApplicationInstanceGuard::acquire(data.path()).unwrap();
        let _restore = RestoreWorkspaceManager::acquire(data.path()).unwrap();
        assert!(data.path().join(INSTANCE_LOCK_FILE).is_file());
        assert!(data.path().join(LOCK_FILE).is_file());
    }

    #[test]
    fn startup_cleanup_removes_only_matching_real_workspace_directories() {
        let data = TempDir::new().unwrap();
        let (_root_capability, root) = open_workspace_root(data.path()).unwrap();
        let abandoned = root.join(format!("{WORKSPACE_PREFIX}stale"));
        fs::create_dir(&abandoned).unwrap();
        fs::write(abandoned.join("pre-restore.sqlite3"), b"plaintext").unwrap();
        let unrelated = root.join("user-created-folder");
        fs::create_dir(&unrelated).unwrap();
        fs::write(unrelated.join("keep.txt"), b"keep").unwrap();

        assert!(cleanup_abandoned(data.path()).unwrap());
        assert!(!abandoned.exists());
        assert!(unrelated.join("keep.txt").is_file());
    }

    #[cfg(unix)]
    #[test]
    fn workspace_root_rejects_a_symlink_without_touching_its_target() {
        let data = TempDir::new().unwrap();
        let outside = TempDir::new().unwrap();
        let sentinel = outside.path().join("keep.txt");
        fs::write(&sentinel, b"outside data").unwrap();
        std::os::unix::fs::symlink(outside.path(), data.path().join(WORKSPACE_ROOT)).unwrap();
        assert!(open_workspace_root(data.path()).is_err());
        assert_eq!(fs::read(&sentinel).unwrap(), b"outside data");
    }

    #[cfg(windows)]
    #[test]
    fn workspace_root_rejects_a_directory_reparse_point_without_touching_its_target() {
        let data = TempDir::new().unwrap();
        let outside = TempDir::new().unwrap();
        let sentinel = outside.path().join("keep.txt");
        fs::write(&sentinel, b"outside data").unwrap();
        std::os::windows::fs::symlink_dir(outside.path(), data.path().join(WORKSPACE_ROOT))
            .expect("Windows CI must permit directory symlink creation");
        assert!(open_workspace_root(data.path()).is_err());
        assert_eq!(fs::read(&sentinel).unwrap(), b"outside data");
    }

    #[cfg(unix)]
    #[test]
    fn cleanup_ignores_matching_workspace_symlinks() {
        let data = TempDir::new().unwrap();
        let outside = TempDir::new().unwrap();
        let sentinel = outside.path().join("keep.txt");
        fs::write(&sentinel, b"outside data").unwrap();
        let (root_capability, root) = open_workspace_root(data.path()).unwrap();
        let link = root.join(format!("{WORKSPACE_PREFIX}link"));
        std::os::unix::fs::symlink(outside.path(), &link).unwrap();
        cleanup_workspace_root(&root_capability).unwrap();
        assert_eq!(fs::read(&sentinel).unwrap(), b"outside data");
        assert!(link.is_symlink());
    }

    #[cfg(windows)]
    #[test]
    fn cleanup_ignores_matching_workspace_directory_reparse_points() {
        let data = TempDir::new().unwrap();
        let outside = TempDir::new().unwrap();
        let sentinel = outside.path().join("keep.txt");
        fs::write(&sentinel, b"outside data").unwrap();
        let (root_capability, root) = open_workspace_root(data.path()).unwrap();
        let link = root.join(format!("{WORKSPACE_PREFIX}link"));
        std::os::windows::fs::symlink_dir(outside.path(), &link)
            .expect("Windows CI must permit directory symlink creation");
        cleanup_workspace_root(&root_capability).unwrap();
        assert_eq!(fs::read(&sentinel).unwrap(), b"outside data");
        assert!(fs::symlink_metadata(&link).unwrap().file_type().is_symlink());
    }

    #[cfg(unix)]
    #[test]
    fn lock_file_open_rejects_a_symlink_without_touching_its_target() {
        let data = TempDir::new().unwrap();
        let outside = TempDir::new().unwrap();
        let target = outside.path().join("important.txt");
        fs::write(&target, b"must remain unchanged").unwrap();
        std::os::unix::fs::symlink(&target, data.path().join(LOCK_FILE)).unwrap();

        let result = open_lock_file(data.path());
        assert!(result.is_err(), "a symlink must not be followed as the restore lock");
        assert_eq!(fs::read(&target).unwrap(), b"must remain unchanged");
    }

    #[cfg(unix)]
    #[test]
    fn lock_file_open_rejects_fifo_paths_without_waiting_for_a_peer() {
        use std::{ffi::CString, os::unix::ffi::OsStrExt, os::unix::fs::FileTypeExt};

        let data = TempDir::new().unwrap();
        for lock_name in [LOCK_FILE, INSTANCE_LOCK_FILE] {
            let path = data.path().join(lock_name);
            let encoded_path = CString::new(path.as_os_str().as_bytes())
                .expect("temporary lock path must not contain NUL bytes");
            let result = unsafe { libc::mkfifo(encoded_path.as_ptr(), 0o600) };
            assert_eq!(result, 0, "the FIFO fixture must be created successfully");

            let error = open_named_lock_file(data.path(), lock_name)
                .expect_err("a FIFO must never be accepted as a process lock");
            assert_eq!(error.kind(), io::ErrorKind::InvalidData);
            assert!(
                fs::symlink_metadata(&path).unwrap().file_type().is_fifo(),
                "the rejected FIFO must remain untouched"
            );
        }
    }

    #[cfg(windows)]
    #[test]
    fn lock_file_open_rejects_a_reparse_point_without_touching_its_target() {
        let data = TempDir::new().unwrap();
        let outside = TempDir::new().unwrap();
        let target = outside.path().join("important.txt");
        fs::write(&target, b"must remain unchanged").unwrap();
        std::os::windows::fs::symlink_file(&target, data.path().join(LOCK_FILE))
            .expect("the Windows CI account must be able to create a file symlink");

        let result = open_lock_file(data.path());
        assert!(result.is_err(), "a reparse-point lock must not be followed");
        assert_eq!(fs::read(&target).unwrap(), b"must remain unchanged");
    }

    #[cfg(windows)]
    #[test]
    fn active_lock_handle_prevents_lock_path_replacement() {
        let data = TempDir::new().unwrap();
        let lock_path = data.path().join(LOCK_FILE);
        let replacement_path = data.path().join(".restore-workspaces.lock.replacement");
        let lock = open_lock_file(data.path()).unwrap();

        assert!(fs::remove_file(&lock_path).is_err(), "an active Windows lock handle must prevent deleting its pathname");
        assert!(fs::rename(&lock_path, &replacement_path).is_err(), "an active Windows lock handle must prevent renaming its pathname");

        drop(lock);
        fs::rename(&lock_path, &replacement_path).unwrap();
        assert!(replacement_path.is_file());
    }

    #[test]
    fn startup_cleanup_remains_anchored_after_workspace_root_path_substitution() {
        let data = TempDir::new().unwrap();
        let (root_capability, root) = open_workspace_root(data.path()).unwrap();
        let stale_name = format!("{WORKSPACE_PREFIX}stale");
        let stale = root.join(&stale_name);
        fs::create_dir(&stale).unwrap();
        fs::write(stale.join("marker"), b"original-stale-workspace").unwrap();
        let moved = data.path().join("restore-workspaces-original");
        let rename = fs::rename(&root, &moved);

        #[cfg(windows)]
        {
            assert!(rename.is_err(), "the retained root capability should prevent Windows root replacement");
            cleanup_workspace_root(&root_capability).unwrap();
            assert!(!stale.exists());
        }

        #[cfg(unix)]
        {
            rename.expect("Unix should permit renaming an opened directory");
            fs::create_dir(&root).unwrap();
            let replacement = root.join(&stale_name);
            fs::create_dir(&replacement).unwrap();
            fs::write(replacement.join("marker"), b"replacement-must-survive").unwrap();
            cleanup_workspace_root(&root_capability).unwrap();
            assert!(!moved.join(&stale_name).exists());
            assert_eq!(fs::read(replacement.join("marker")).unwrap(), b"replacement-must-survive");
        }
    }
 
    #[test]
    fn workspace_creation_is_anchored_to_the_retained_root_after_path_substitution() {
        let data = TempDir::new().unwrap();
        let manager = RestoreWorkspaceManager::acquire(data.path()).unwrap();
        let original_root = manager.root.clone();
        let moved_root = data.path().join("restore-workspaces-original");
        let rename = fs::rename(&original_root, &moved_root);

        #[cfg(windows)]
        assert!(rename.is_err(), "the retained Windows root handle should prevent root replacement");

        #[cfg(unix)]
        {
            rename.expect("Unix should permit renaming an opened directory");
            fs::create_dir(&original_root).unwrap();
            fs::write(original_root.join("replacement-sentinel"), b"must-survive").unwrap();
        }

        let workspace = manager.create_workspace().unwrap();
        let workspace_name = workspace.path().file_name().unwrap().to_os_string();
        assert!(workspace.path().starts_with(&original_root));

        #[cfg(unix)]
        {
            assert!(moved_root.join(&workspace_name).is_dir(),
                "capability-relative creation must occur in the moved original root");
            assert!(!original_root.join(&workspace_name).exists(),
                "the replacement root must not receive the workspace");
            assert_eq!(fs::read(original_root.join("replacement-sentinel")).unwrap(), b"must-survive");
        }

        #[cfg(windows)]
        assert!(workspace.path().is_dir(), "the pinned root remains at its original path");

        workspace.close().unwrap();
        #[cfg(unix)]
        assert!(!moved_root.join(&workspace_name).exists(),
            "explicit workspace cleanup must remove the directory through the retained capability");
    }

    #[test]
    fn new_plaintext_workspace_has_owner_only_permissions_on_unix() {
        let data = TempDir::new().unwrap();
        let manager = RestoreWorkspaceManager::acquire(data.path()).unwrap();
        let _instance = ApplicationInstanceGuard::acquire(data.path()).unwrap();
        let workspace = manager.create_workspace().unwrap();
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(fs::metadata(workspace.path()).unwrap().permissions().mode() & 0o777, 0o700);
            assert_eq!(fs::metadata(data.path().join(LOCK_FILE)).unwrap().permissions().mode() & 0o777, 0o600);
            assert_eq!(fs::metadata(data.path().join(INSTANCE_LOCK_FILE)).unwrap().permissions().mode() & 0o777, 0o600);
        }
    }

    #[cfg(unix)]
    #[test]
    fn application_instance_lock_rejects_a_symlink_without_touching_its_target() {
        let data = TempDir::new().unwrap();
        let outside = TempDir::new().unwrap();
        let target = outside.path().join("important.txt");
        fs::write(&target, b"must remain unchanged").unwrap();
        std::os::unix::fs::symlink(&target, data.path().join(INSTANCE_LOCK_FILE)).unwrap();
        assert!(ApplicationInstanceGuard::acquire(data.path()).is_err());
        assert_eq!(fs::read(&target).unwrap(), b"must remain unchanged");
    }

    #[cfg(windows)]
    #[test]
    fn application_instance_lock_rejects_a_reparse_point_without_touching_its_target() {
        let data = TempDir::new().unwrap();
        let outside = TempDir::new().unwrap();
        let target = outside.path().join("important.txt");
        fs::write(&target, b"must remain unchanged").unwrap();
        std::os::windows::fs::symlink_file(&target, data.path().join(INSTANCE_LOCK_FILE))
            .expect("the Windows CI account must be able to create a file symlink");
        assert!(ApplicationInstanceGuard::acquire(data.path()).is_err());
        assert_eq!(fs::read(&target).unwrap(), b"must remain unchanged");
    }

    // Child-process probe: an independent second instance must be rejected
    // while the parent retains the lifetime application lock.
    #[test]
    fn application_instance_lock_child_process_probe() {
        let (Ok(data_dir), Ok(signal)) = (
            std::env::var("MIDSUNDAY_INSTANCE_LOCK_CHILD_DATA_DIR"),
            std::env::var("MIDSUNDAY_INSTANCE_LOCK_CHILD_SIGNAL"),
        ) else {
            return;
        };
        let result = ApplicationInstanceGuard::acquire(Path::new(&data_dir));
        assert!(result.is_err(), "a second process must not acquire the active application instance lock");
        fs::write(signal, b"second instance correctly rejected")
            .expect("the parent should receive the rejection signal");
    }

    // Child-process probe: retain the application-instance lock until the
    // parent terminates this process, proving the OS releases it on process exit.
    #[test]
    fn application_instance_lock_holder_child_process_probe() {
        let (Ok(data_dir), Ok(signal)) = (
            std::env::var("MIDSUNDAY_INSTANCE_LOCK_HOLDER_DATA_DIR"),
            std::env::var("MIDSUNDAY_INSTANCE_LOCK_HOLDER_SIGNAL"),
        ) else {
            return;
        };
        let _guard = ApplicationInstanceGuard::acquire(Path::new(&data_dir))
            .expect("the child should acquire the application-instance lock");
        fs::write(signal, b"application instance lock held")
            .expect("the parent should receive the lock-held signal");
        loop {
            std::thread::sleep(std::time::Duration::from_secs(1));
        }
    }

    // Child-process probe: hold the real workspace lock until the parent kills
    // this process. The environment gate keeps this test inert in normal runs.
    #[test]
    fn restore_lock_child_process_probe() {
        let (Ok(data_dir), Ok(signal)) = (
            std::env::var("MIDSUNDAY_RESTORE_LOCK_CHILD_DATA_DIR"),
            std::env::var("MIDSUNDAY_RESTORE_LOCK_CHILD_SIGNAL"),
        ) else {
            return;
        };
        let _manager = RestoreWorkspaceManager::acquire(Path::new(&data_dir))
            .expect("the child process should acquire the workspace lock");
        fs::write(signal, b"restore workspace lock held")
            .expect("the parent should receive the lock-held signal");
        loop {
            std::thread::sleep(std::time::Duration::from_secs(1));
        }
    }

    #[test]
    fn independent_process_cannot_acquire_second_application_instance_lock() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };

        let data = TempDir::new().unwrap();
        let _guard = ApplicationInstanceGuard::acquire(data.path()).unwrap();
        let signal = data.path().join("second-instance-rejected.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_workspace::tests::application_instance_lock_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_INSTANCE_LOCK_CHILD_DATA_DIR", data.path())
            .env("MIDSUNDAY_INSTANCE_LOCK_CHILD_SIGNAL", &signal)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the independent second-instance process should start");

        let deadline = Instant::now() + Duration::from_secs(30);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                let output = child.wait_with_output().unwrap();
                panic!(
                    "second-instance child exited before proving rejection: {status}; stdout: {} stderr: {}",
                    String::from_utf8_lossy(&output.stdout),
                    String::from_utf8_lossy(&output.stderr),
                );
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "second-instance child did not signal rejection. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }
        let status = child.wait().unwrap();
        assert!(status.success(), "the child should exit successfully after confirming the lock is busy");
    }

    #[test]
    fn application_instance_lock_is_released_after_owner_process_terminates() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };

        let data = TempDir::new().unwrap();
        let signal = data.path().join("instance-lock-held.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_workspace::tests::application_instance_lock_holder_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_INSTANCE_LOCK_HOLDER_DATA_DIR", data.path())
            .env("MIDSUNDAY_INSTANCE_LOCK_HOLDER_SIGNAL", &signal)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the independent lock-holder process should start");

        let deadline = Instant::now() + Duration::from_secs(30);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                let output = child.wait_with_output().unwrap();
                panic!(
                    "instance-lock child exited before acquiring the lock: {status}; stdout: {} stderr: {}",
                    String::from_utf8_lossy(&output.stdout),
                    String::from_utf8_lossy(&output.stderr),
                );
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "instance-lock child did not signal acquisition. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        assert!(
            ApplicationInstanceGuard::acquire(data.path()).is_err(),
            "a second process must be rejected while the owner retains the instance lock"
        );
        child.kill().expect("the parent must terminate the lock-holder process");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the lock-holder should have been forcibly terminated");

        let _restarted = ApplicationInstanceGuard::acquire(data.path())
            .expect("a fresh process should acquire the lock after the previous owner exits");
    }

    #[test]
    fn independent_process_lock_blocks_cleanup_and_is_released_after_process_death() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };

        let data = TempDir::new().unwrap();
        let signal = data.path().join("child-lock-held.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_workspace::tests::restore_lock_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_LOCK_CHILD_DATA_DIR", data.path())
            .env("MIDSUNDAY_RESTORE_LOCK_CHILD_SIGNAL", &signal)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the independent lock-holder process should start");

        let deadline = Instant::now() + Duration::from_secs(30);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("lock-holder child exited before acquiring the lock: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "child did not signal lock acquisition. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        // Create an abandoned workspace only after the child owns the lock.
        let root = data.path().join(WORKSPACE_ROOT);
        let stale = root.join(format!("{WORKSPACE_PREFIX}child-held"));
        fs::create_dir(&stale).unwrap();
        fs::write(stale.join("marker"), b"must survive while child owns lock").unwrap();

        let startup_error = prepare_startup(data.path())
            .expect_err("startup must stop while a separate process owns the restore lock");
        assert!(
            startup_error.contains("Another midSunday process is already using restore workspaces"),
            "startup should explain the active restore lock without exposing internal paths: {startup_error}"
        );
        assert!(
            stale.is_dir(),
            "startup must leave the active restore workspace untouched while the child is alive"
        );

        child.kill().expect("the parent must terminate the lock-holder process");
        let output = child.wait_with_output().unwrap();
        assert!(
            !output.status.success(),
            "the child should have been forcibly terminated"
        );

        assert!(
            prepare_startup(data.path()).is_ok(),
            "startup should proceed after the owning process exits and the lock is released"
        );
        assert!(
            !stale.exists(),
            "startup cleanup should remove the abandoned workspace after lock release"
        );
    }

    #[cfg(windows)]
    #[test]
    fn report_read_only_dacl_for_restore_data_root_and_plaintext_workspace() {
        use std::{io::Write, process::Command};

        // This probe creates an isolated app-data-shaped fixture under the
        // runner's temporary directory. It reads ACLs only; it never changes
        // owners, DACLs, inheritance, or permissions.
        let data = TempDir::new().unwrap();
        let manager = RestoreWorkspaceManager::acquire(data.path()).unwrap();
        let workspace = manager.create_workspace().unwrap();
        let script_dir = TempDir::new().unwrap();
        let script_path = script_dir.path().join("inspect-restore-acl.ps1");
        let script = r#"
$ErrorActionPreference = 'Stop'
$path = $args[0]
$acl = Get-Acl -LiteralPath $path
$entries = @($acl.Access | ForEach-Object {
    $sid = $_.IdentityReference.Translate([System.Security.Principal.SecurityIdentifier]).Value
    [pscustomobject]@{
        Sid = $sid
        Type = [string]$_.AccessControlType
        Rights = [string]$_.FileSystemRights
        IsInherited = [bool]$_.IsInherited
        InheritanceFlags = [string]$_.InheritanceFlags
        PropagationFlags = [string]$_.PropagationFlags
    }
})
$ownerSid = $acl.GetOwner([System.Security.Principal.SecurityIdentifier]).Value
[pscustomobject]@{
    Path = $path
    OwnerSid = $ownerSid
    AreAccessRulesProtected = [bool]$acl.AreAccessRulesProtected
    Sddl = $acl.Sddl
    Access = $entries
} | ConvertTo-Json -Depth 5 -Compress
"#;
        std::fs::File::create(&script_path).unwrap()
            .write_all(script.as_bytes()).unwrap();

        let workspace_root = data.path().join(WORKSPACE_ROOT);
        for (label, path) in [
            ("restore data directory", data.path()),
            ("restore workspace root", workspace_root.as_path()),
            ("plaintext workspace", workspace.path()),
        ] {
            let output = Command::new("pwsh")
                .args(["-NoProfile", "-NonInteractive", "-File"])
                .arg(&script_path)
                .arg(path)
                .output()
                .expect("PowerShell 7 must be available on the Windows CI runner");
            assert!(
                output.status.success(),
                "read-only ACL inspection failed for {label}: {}",
                String::from_utf8_lossy(&output.stderr)
            );
            let report: serde_json::Value = serde_json::from_slice(&output.stdout)
                .expect("PowerShell must return a valid JSON security-descriptor report");
            assert!(report.get("OwnerSid").and_then(|v| v.as_str()).is_some_and(|sid| !sid.is_empty()));
            assert!(report.get("AreAccessRulesProtected").and_then(|v| v.as_bool()).is_some());
            assert!(report.get("Sddl").and_then(|v| v.as_str()).is_some_and(|sddl| !sddl.is_empty()));
            assert!(
                report.get("Access").and_then(|v| v.as_array()).is_some_and(|entries| !entries.is_empty()),
                "Windows must return at least one access-control entry for {label}"
            );
            eprintln!(
                "RESTORE_ACL_PROBE {label}: {}",
                serde_json::to_string(&report).unwrap()
            );
        }

        // A second, ordinary PowerShell process under the same Windows user
        // checks whether the interactive user's inherited rights can reach a
        // disposable plaintext canary. This never touches real app data.
        let canary = workspace.path().join("same-user-access-canary.txt");
        std::fs::write(&canary, "disposable restore ACL probe").unwrap();
        let access_script_path = script_dir.path().join("probe-same-user-access.ps1");
        let access_script = r#"
$ErrorActionPreference = 'Stop'
$directory = $args[0]
$canary = Join-Path $directory 'same-user-access-canary.txt'
$renamed = Join-Path $directory 'same-user-access-canary-renamed.txt'
$identitySid = [System.Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$listed = @(Get-ChildItem -LiteralPath $directory).Count -gt 0
$read = [System.IO.File]::ReadAllText($canary) -eq 'disposable restore ACL probe'
[System.IO.File]::WriteAllText((Join-Path $directory 'same-user-write-canary.txt'), 'write-ok')
$written = Test-Path -LiteralPath (Join-Path $directory 'same-user-write-canary.txt')
Rename-Item -LiteralPath $canary -NewName 'same-user-access-canary-renamed.txt'
$renamedOk = Test-Path -LiteralPath $renamed
Remove-Item -LiteralPath $renamed
Remove-Item -LiteralPath (Join-Path $directory 'same-user-write-canary.txt')
[pscustomobject]@{
    UserSid = $identitySid
    CanList = $listed
    CanRead = $read
    CanWrite = $written
    CanRename = $renamedOk
    CanDelete = -not (Test-Path -LiteralPath $renamed)
} | ConvertTo-Json -Compress
"#;
        std::fs::File::create(&access_script_path).unwrap()
            .write_all(access_script.as_bytes()).unwrap();
        let access_output = Command::new("pwsh")
            .args(["-NoProfile", "-NonInteractive", "-File"])
            .arg(&access_script_path)
            .arg(workspace.path())
            .output()
            .expect("PowerShell 7 must be available for the same-user access probe");
        assert!(
            access_output.status.success(),
            "same-user disposable access probe failed: {}",
            String::from_utf8_lossy(&access_output.stderr)
        );
        let access_report: serde_json::Value = serde_json::from_slice(&access_output.stdout)
            .expect("same-user access probe must return valid JSON");
        for field in ["UserSid", "CanList", "CanRead", "CanWrite", "CanRename", "CanDelete"] {
            assert!(access_report.get(field).is_some(), "same-user report missing {field}");
        }
        eprintln!(
            "RESTORE_SAME_USER_ACCESS_PROBE plaintext workspace: {}",
            serde_json::to_string(&access_report).unwrap()
        );
    }

}
