//! Private orchestration for the encrypted database-restore safety transaction.
//!
//! This deliberately is not registered as a Tauri command and is not exposed in
//! the UI. Physical-device crash/restart validation remains a release gate.

use crate::{
    backup_encryption,
    conversation_store::ConversationStore,
    recovery_state::RecoveryState,
    runtime_manager::RuntimeManager,
    restore_workspace::RestoreWorkspaceManager,
};
use std::path::Path;

fn validate_safety_destination(path: &Path) -> Result<(), String> {
    let text = path.to_string_lossy();
    if text.is_empty() || text.len() > 4096 || text.chars().any(char::is_control) {
        return Err("Choose a valid destination for the encrypted pre-restore safety archive.".to_owned());
    }
    if !path.extension().and_then(|value| value.to_str())
        .is_some_and(|value| value.eq_ignore_ascii_case("msbackup"))
    {
        return Err("Choose a .msbackup file for the encrypted pre-restore safety archive.".to_owned());
    }
    Ok(())
}

/// Publishes an already verified encrypted archive without replacing an existing file.
/// The hard link makes the destination appear as one complete file, never a partial copy.
fn publish_verified_safety_archive(encrypted_path: &Path, destination: &Path) -> Result<(), String> {
    std::fs::hard_link(encrypted_path, destination).map_err(|error| {
        if error.kind() == std::io::ErrorKind::AlreadyExists {
            "A file already exists at that location. Choose a new filename; existing files are never overwritten.".to_owned()
        } else {
            "The verified encrypted safety archive could not be saved. Check folder permissions and available disk space.".to_owned()
        }
    })?;

    // On Unix, persist the destination directory entry before the restore may
    // begin. Other platforms retain atomic no-replace publication, but this
    // portable implementation makes no power-loss durability claim for them.
    #[cfg(unix)]
    if let Some(parent) = destination.parent().filter(|value| !value.as_os_str().is_empty()) {
        std::fs::File::open(parent)
            .and_then(|directory| directory.sync_all())
            .map_err(|_| "The encrypted safety archive was published, but its directory entry could not be confirmed durable. The live database was not changed; preserve the archive and do not continue.".to_owned())?;
    }
    Ok(())
}

/// Applies a fully verified encrypted backup to the existing live connection.
///
/// The source candidate is prepared before acquiring locks. The operation then
/// acquires the runtime gate followed by the database guard, creates and verifies
/// an encrypted pre-restore safety archive while both are held, stages a rollback
/// candidate from that exact snapshot, and applies the requested candidate with
/// exact verification and fail-closed rollback handling. The safety archive is
/// retained even when restore fails.
///
/// This remains an internal backend primitive until physical Windows, Linux, and
/// macOS crash/restart validation has been completed.
pub(crate) fn restore_encrypted_database_backup(
    manager: &RuntimeManager,
    store: &ConversationStore,
    data_dir: &Path,
    source_path: &str,
    password: &str,
    safety_archive_path: &str,
) -> Result<(), String> {
    let safety_destination = Path::new(safety_archive_path);
    validate_safety_destination(safety_destination)?;

    // Fully authenticate, decrypt, stage, and verify the selected source before
    // taking either application lock. This does not touch the live database.
    let candidate = crate::prepare_encrypted_restore_candidate(source_path, password)?;

    let parent = safety_destination.parent()
        .filter(|value| !value.as_os_str().is_empty())
        .unwrap_or_else(|| Path::new("."));
    // The app-owned workspace manager holds an OS-level exclusive lock for
    // the complete transaction. A later startup can therefore distinguish
    // abandoned plaintext workspaces from a live transaction.
    let workspace_manager = RestoreWorkspaceManager::acquire(data_dir)?;
    let plaintext_dir = workspace_manager.create_workspace()?;
    let output_dir = tempfile::Builder::new()
        .prefix(".midsunday-restore-archive-")
        .tempdir_in(parent)
        .map_err(|_| "A temporary safety-archive workspace could not be created in the selected folder.".to_owned())?;

    // Do not rely on the process umask or tempfile defaults for sensitive
    // restore workspaces. Restrict both directories before writing snapshots.
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        std::fs::set_permissions(plaintext_dir.path(), std::fs::Permissions::from_mode(0o700))
            .map_err(|_| "The plaintext restore workspace could not be restricted to its owner. Restore was stopped before writing database data.".to_owned())?;
        std::fs::set_permissions(output_dir.path(), std::fs::Permissions::from_mode(0o700))
            .map_err(|_| "The encrypted restore workspace could not be restricted to its owner. Restore was stopped before writing archive data.".to_owned())?;
    }

    let snapshot_path = plaintext_dir.path().join("pre-restore.sqlite3");
    let verification_path = plaintext_dir.path().join("safety-verified.sqlite3");
    let encrypted_path = output_dir.path().join("pre-restore.msbackup");

    let result = (|| -> Result<(), String> {
        // Lock order is mandatory: runtime operation gate first, database mutex second.
        let _runtime_guard = manager.try_acquire_restore_gate()?;
        let mut database_guard = store.try_acquire_restore_lock()?;

        // The snapshot, rollback candidate, and encrypted safety archive all
        // represent the same locked pre-restore database state.
        database_guard.backup_to(&snapshot_path)?;
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&snapshot_path)?;

        #[cfg(not(test))]
        backup_encryption::encrypt_file(&snapshot_path, &encrypted_path, password)?;
        #[cfg(test)]
        if let Ok(signal_path) = std::env::var("MIDSUNDAY_RESTORE_ENCRYPTION_PAUSE_SIGNAL") {
            use std::{fs::OpenOptions, io::Write, thread, time::Duration};
            backup_encryption::encrypt_file_with_test_hook(
                &snapshot_path,
                &encrypted_path,
                password,
                || {
                    let mut signal = OpenOptions::new().write(true).create_new(true).open(&signal_path)
                        .map_err(|error| error.to_string())?;
                    signal.write_all(b"restore transaction paused after first authenticated safety-archive chunk")
                        .and_then(|_| signal.sync_all()).map_err(|error| error.to_string())?;
                    loop { thread::sleep(Duration::from_secs(1)); }
                },
            )?;
        } else {
            backup_encryption::encrypt_file(&snapshot_path, &encrypted_path, password)?;
        }
        backup_encryption::decrypt_file(&encrypted_path, &verification_path, password)?;
        let safety_verification = ConversationStore::verify_backup_file(&verification_path)?;
        if !safety_verification.valid || safety_verification.backup_format_version != Some(2) {
            return Err("The encrypted pre-restore safety archive did not pass full database and manifest verification.".to_owned());
        }

        // A test-only pause exercises the boundary after full encryption and
        // authenticated database verification, but before publication.
        #[cfg(test)]
        if let Ok(signal_path) = std::env::var("MIDSUNDAY_RESTORE_VERIFICATION_PAUSE_SIGNAL") {
            use std::{fs::OpenOptions, io::Write, thread, time::Duration};
            let mut signal = OpenOptions::new().write(true).create_new(true).open(signal_path)
                .map_err(|error| error.to_string())?;
            signal.write_all(b"encrypted safety archive fully verified; publication not started")
                .and_then(|_| signal.sync_all()).map_err(|error| error.to_string())?;
            loop { thread::sleep(Duration::from_secs(1)); }
        }

        // Publish without replacement and confirm the directory entry before
        // the first live-database write or recovery-marker creation.
        publish_verified_safety_archive(&encrypted_path, safety_destination)?;

        // Test-only process interruption at the exact boundary after the
        // verified safety archive is visible, but before recovery-marker
        // creation or the first live-database write.
        #[cfg(test)]
        if let Ok(signal_path) = std::env::var("MIDSUNDAY_RESTORE_PUBLICATION_PAUSE_SIGNAL") {
            use std::{fs::OpenOptions, io::Write, thread, time::Duration};
            let mut signal = OpenOptions::new().write(true).create_new(true).open(signal_path)
                .map_err(|error| error.to_string())?;
            signal.write_all(b"verified safety archive published; recovery marker and live database unchanged")
                .and_then(|_| signal.sync_all()).map_err(|error| error.to_string())?;
            loop { thread::sleep(Duration::from_secs(1)); }
        }

        database_guard.copy_from_candidate_with_rollback(
            &candidate,
            &rollback_candidate,
            &RecoveryState::in_data_dir(data_dir),
        )
    })();

    // Drop the source candidate and its private workspace before closing the
    // transaction's temporary directories.
    drop(candidate);
    let output_cleanup = output_dir.close();
    let plaintext_cleanup = plaintext_dir.close();
    let cleanup_failed = output_cleanup.is_err() || plaintext_cleanup.is_err();

    match (result, cleanup_failed) {
        (Ok(()), false) => Ok(()),
        (Err(error), false) => Err(error),
        (Ok(()), true) => Err("The database restore completed and was verified, but a temporary working file could not be removed. Check the temporary folders and keep this device private.".to_owned()),
        (Err(error), true) => Err(format!("{error} A temporary plaintext or working file could not be removed; check the temporary folders and keep this device private.")),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::backup_encryption;
    use std::{fs, path::PathBuf};
    use tempfile::TempDir;

    const TEST_PASSWORD: &str = "midSunday-restore-test-password";

    fn make_store(path: &Path) -> ConversationStore {
        ConversationStore::open(path).unwrap()
    }

    fn make_encrypted_source(root: &Path) -> PathBuf {
        let source_store = make_store(&root.join("source.sqlite3"));
        let conversation = source_store.create("Restored conversation").unwrap();
        source_store.append(conversation.id, "user", "Restored message content").unwrap();
        let plain = root.join("source-backup.sqlite3");
        let encrypted = root.join("source.msbackup");
        source_store.backup_to(&plain).unwrap();
        backup_encryption::encrypt_file(&plain, &encrypted, TEST_PASSWORD).unwrap();
        fs::remove_file(plain).unwrap();
        encrypted
    }

    #[test]
    fn encrypted_restore_publishes_verified_safety_archive_and_replaces_live_records() {
        let root = TempDir::new().unwrap();
        let live = make_store(&root.path().join("live.sqlite3"));
        live.create("Original conversation").unwrap();
        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let manager = RuntimeManager::default();

        restore_encrypted_database_backup(
            &manager,
            &live,
            root.path(),
            source.to_str().unwrap(),
            TEST_PASSWORD,
            safety.to_str().unwrap(),
        ).unwrap();

        assert!(safety.is_file());
        crate::recovery_state::ensure_database_not_blocked(root.path()).unwrap();
        let restored = live.list().unwrap();
        assert_eq!(restored.len(), 1);
        assert_eq!(restored[0].title, "Restored conversation");
        let restored_messages = live.messages(restored[0].id).unwrap();
        assert_eq!(restored_messages.len(), 1);
        assert_eq!(restored_messages[0].role, "user");
        assert_eq!(restored_messages[0].content, "Restored message content");
        assert_eq!(live.content_inventory().unwrap().conversation_count, 1);
        let verified_safety = crate::verify_encrypted_database_backup(
            safety.to_str().unwrap(),
            TEST_PASSWORD,
        ).unwrap();
        assert!(verified_safety.valid);
        assert_eq!(verified_safety.conversation_count, 1);
    }


    // Child probe: publish the verified archive, signal the parent, then pause
    // before the transaction can create its recovery marker or touch live SQLite.
    #[test]
    fn safety_archive_publication_child_process_probe() {
        let (Ok(source), Ok(destination), Ok(signal)) = (
            std::env::var("MIDSUNDAY_SAFETY_PUBLISH_SOURCE"),
            std::env::var("MIDSUNDAY_SAFETY_PUBLISH_DESTINATION"),
            std::env::var("MIDSUNDAY_SAFETY_PUBLISH_SIGNAL"),
        ) else {
            return;
        };
        use std::{thread, time::Duration};
        publish_verified_safety_archive(Path::new(&source), Path::new(&destination)).unwrap();
        let mut signal_file = fs::OpenOptions::new().write(true).create_new(true).open(signal).unwrap();
        use std::io::Write;
        signal_file.write_all(b"complete safety archive published; live database not touched").unwrap();
        signal_file.sync_all().unwrap();
        loop { thread::sleep(Duration::from_secs(1)); }
    }

    #[test]
    fn abrupt_termination_after_safety_archive_publication_keeps_live_database_unchanged() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };
        let root = TempDir::new().unwrap();
        let live = make_store(&root.path().join("live.sqlite3"));
        let original = live.create("Original database before archive-publication interruption").unwrap();
        live.append(original.id, "user", "Original content must survive before restore starts.").unwrap();
        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let signal = root.path().join("published.signal");

        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_transaction::tests::safety_archive_publication_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_SAFETY_PUBLISH_SOURCE", &source)
            .env("MIDSUNDAY_SAFETY_PUBLISH_DESTINATION", &safety)
            .env("MIDSUNDAY_SAFETY_PUBLISH_SIGNAL", &signal)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the archive-publication child process should start");

        let deadline = Instant::now() + Duration::from_secs(30);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("archive-publication child exited before signalling: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "child did not reach the publication boundary. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        child.kill().expect("the parent must terminate the child after publication");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the child should have been forcibly terminated");
        assert_eq!(fs::read(&safety).unwrap(), fs::read(&source).unwrap());
        assert!(!root.path().join("app-data/midsunday-database-recovery-required.json").exists());

        let conversations = live.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Original database before archive-publication interruption");
        let messages = live.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), 1);
        assert_eq!(messages[0].content, "Original content must survive before restore starts.");
        let verified = crate::verify_encrypted_database_backup(safety.to_str().unwrap(), TEST_PASSWORD).unwrap();
        assert!(verified.valid);
        assert_eq!(verified.conversation_count, 1);
    }

    // Child probe runs the actual restore transaction and pauses inside its
    // safety-archive encryption step after the first authenticated chunk.
    #[test]
    fn restore_encryption_child_process_probe() {
        let (Ok(database), Ok(data_dir), Ok(source), Ok(safety)) = (
            std::env::var("MIDSUNDAY_RESTORE_ENCRYPTION_DATABASE"),
            std::env::var("MIDSUNDAY_RESTORE_ENCRYPTION_DATA_DIR"),
            std::env::var("MIDSUNDAY_RESTORE_ENCRYPTION_SOURCE"),
            std::env::var("MIDSUNDAY_RESTORE_ENCRYPTION_SAFETY"),
        ) else { return; };
        let store = make_store(Path::new(&database));
        let manager = RuntimeManager::default();
        let _ = restore_encrypted_database_backup(
            &manager, &store, Path::new(&data_dir), &source, TEST_PASSWORD, &safety,
        );
    }

    #[test]
    fn abrupt_termination_during_transaction_safety_archive_encryption_keeps_live_database_untouched() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };
        let root = TempDir::new().unwrap();
        let database = root.path().join("live.sqlite3");
        let data_dir = root.path().join("app-data");
        fs::create_dir_all(&data_dir).unwrap();
        let live = make_store(&database);
        let original = live.create("Original data before interrupted transaction encryption").unwrap();
        // Keep each message below the store's 32 KiB limit while making
        // the snapshot large enough to cross an authenticated encryption chunk.
        let message = "safety-archive-interruption-fixture".repeat(700);
        let message_count = 64;
        for _ in 0..message_count {
            live.append(original.id, "user", &message).unwrap();
        }
        drop(live);

        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let signal = root.path().join("transaction-encryption.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_transaction::tests::restore_encryption_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATABASE", &database)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SOURCE", &source)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SAFETY", &safety)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_PAUSE_SIGNAL", &signal)
            .env("TMPDIR", root.path())
            .env("TEMP", root.path())
            .env("TMP", root.path())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the transaction-encryption child process should start");

        let deadline = Instant::now() + Duration::from_secs(60);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("restore child exited before reaching safety-archive encryption: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "restore child did not reach the encryption boundary. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        child.kill().expect("parent must terminate the child during safety-archive encryption");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the child must be forcibly terminated");
        assert!(!safety.exists(), "an incomplete safety archive must never be published");
        assert!(
            !data_dir.join("midsunday-database-recovery-required.json").exists(),
            "the recovery marker must not be created before safety-archive publication"
        );

        let reopened = make_store(&database);
        let conversations = reopened.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].id, original.id);
        assert_eq!(conversations[0].title, "Original data before interrupted transaction encryption");
        let messages = reopened.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), message_count);
        assert!(messages.iter().all(|entry| entry.content == message));
        assert_eq!(reopened.content_inventory().unwrap().conversation_count, 1);
        crate::recovery_state::ensure_database_not_blocked(&data_dir).unwrap();
    }

    #[test]
    fn abrupt_termination_after_transaction_safety_archive_verification_keeps_live_database_untouched() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };
        let root = TempDir::new().unwrap();
        let database = root.path().join("live.sqlite3");
        let data_dir = root.path().join("app-data");
        fs::create_dir_all(&data_dir).unwrap();
        let live = make_store(&database);
        let original = live.create("Original data before verified-archive interruption").unwrap();
        let message = "verified-safety-archive-interruption-fixture".repeat(700);
        let message_count = 64;
        for _ in 0..message_count {
            live.append(original.id, "user", &message).unwrap();
        }
        drop(live);

        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let signal = root.path().join("transaction-verification.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_transaction::tests::restore_encryption_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATABASE", &database)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SOURCE", &source)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SAFETY", &safety)
            .env("MIDSUNDAY_RESTORE_VERIFICATION_PAUSE_SIGNAL", &signal)
            .env("TMPDIR", root.path())
            .env("TEMP", root.path())
            .env("TMP", root.path())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the verified-archive child process should start");

        let deadline = Instant::now() + Duration::from_secs(90);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("restore child exited before full safety-archive verification: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "restore child did not reach the verified-archive boundary. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        child.kill().expect("parent must terminate the child after archive verification");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the child must be forcibly terminated");
        assert!(!safety.exists(), "a verified but unpublished archive must not appear at the destination");
        assert!(
            !data_dir.join("midsunday-database-recovery-required.json").exists(),
            "the recovery marker must not be created before archive publication"
        );

        let workspace_root = data_dir.join("restore-workspaces");
        let private_workspace = fs::read_dir(&workspace_root).unwrap()
            .filter_map(Result::ok)
            .map(|entry| entry.path())
            .find(|path| path.file_name().and_then(|name| name.to_str())
                .is_some_and(|name| name.starts_with("midsunday-restore-transaction-")))
            .expect("the interrupted transaction should leave its private plaintext workspace for inspection");
        let archive_workspace = fs::read_dir(root.path()).unwrap()
            .filter_map(Result::ok)
            .map(|entry| entry.path())
            .find(|path| path.file_name().and_then(|name| name.to_str())
                .is_some_and(|name| name.starts_with(".midsunday-restore-archive-")))
            .expect("the interrupted transaction should leave its private encrypted workspace for inspection");
        assert!(private_workspace.join("pre-restore.sqlite3").is_file());
        assert!(private_workspace.join("safety-verified.sqlite3").is_file());
        let encrypted_temporary = archive_workspace.join("pre-restore.msbackup");
        assert!(encrypted_temporary.is_file());
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(fs::metadata(&private_workspace).unwrap().permissions().mode() & 0o777, 0o700);
            assert_eq!(fs::metadata(&archive_workspace).unwrap().permissions().mode() & 0o777, 0o700);
        }
        let orphan_check = root.path().join("orphan-safety-check.sqlite3");
        backup_encryption::decrypt_file(&encrypted_temporary, &orphan_check, TEST_PASSWORD).unwrap();
        let orphan_verification = ConversationStore::verify_backup_file(&orphan_check).unwrap();
        assert!(orphan_verification.valid);
        assert_eq!(orphan_verification.conversation_count, 1);

        let reopened = make_store(&database);
        let conversations = reopened.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].id, original.id);
        assert_eq!(conversations[0].title, "Original data before verified-archive interruption");
        let messages = reopened.messages(original.id).unwrap();
        assert_eq!(messages.len(), message_count);
        assert!(messages.iter().all(|entry| entry.content == message));
        assert_eq!(reopened.content_inventory().unwrap().conversation_count, 1);
        crate::recovery_state::ensure_database_not_blocked(&data_dir).unwrap();

        // The child was forcibly terminated, so its OS file lock is released.
        // Startup cleanup may now remove only its app-owned plaintext workspace.
        assert!(crate::restore_workspace::cleanup_abandoned(&data_dir).unwrap());
        assert!(!private_workspace.exists(), "the abandoned plaintext workspace should be removed");
        assert!(encrypted_temporary.is_file(), "the separately staged encrypted archive remains for its own cleanup policy");
    }

    #[test]
    fn abrupt_termination_after_transaction_archive_publication_keeps_live_database_unchanged() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };
        let root = TempDir::new().unwrap();
        let database = root.path().join("live.sqlite3");
        let data_dir = root.path().join("app-data");
        fs::create_dir_all(&data_dir).unwrap();
        let live = make_store(&database);
        let original = live.create("Original data before post-publication interruption").unwrap();
        let message = "post-publication-interruption-fixture".repeat(700);
        let message_count = 48;
        for _ in 0..message_count {
            live.append(original.id, "user", &message).unwrap();
        }
        drop(live);

        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let signal = root.path().join("transaction-publication.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_transaction::tests::restore_encryption_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATABASE", &database)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SOURCE", &source)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SAFETY", &safety)
            .env("MIDSUNDAY_RESTORE_PUBLICATION_PAUSE_SIGNAL", &signal)
            .env("TMPDIR", root.path())
            .env("TEMP", root.path())
            .env("TMP", root.path())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the post-publication child process should start");

        let deadline = Instant::now() + Duration::from_secs(120);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("restore child exited before the post-publication boundary: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "restore child did not reach the post-publication boundary. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        assert!(safety.is_file(), "the complete safety archive must be published before the signal");
        assert!(crate::verify_encrypted_database_backup(safety.to_str().unwrap(), TEST_PASSWORD).unwrap().valid);
        assert!(!data_dir.join("midsunday-database-recovery-required.json").exists());
        child.kill().expect("parent must terminate the child after archive publication");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the child must be forcibly terminated");

        let reopened = make_store(&database);
        let conversations = reopened.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].id, original.id);
        assert_eq!(conversations[0].title, "Original data before post-publication interruption");
        let messages = reopened.messages(original.id).unwrap();
        assert_eq!(messages.len(), message_count);
        assert!(messages.iter().all(|entry| entry.content == message));
        crate::recovery_state::ensure_database_not_blocked(&data_dir).unwrap();

        let workspace_root = data_dir.join("restore-workspaces");
        let abandoned = fs::read_dir(&workspace_root).unwrap()
            .filter_map(Result::ok)
            .map(|entry| entry.path())
            .find(|path| path.file_name().and_then(|name| name.to_str())
                .is_some_and(|name| name.starts_with("midsunday-restore-transaction-")))
            .expect("the terminated restore should leave an app-owned plaintext workspace");
        assert!(abandoned.join("pre-restore.sqlite3").is_file());
        assert!(crate::restore_workspace::cleanup_abandoned(&data_dir).unwrap());
        assert!(!abandoned.exists(), "startup cleanup should remove the abandoned plaintext workspace");
        assert!(safety.is_file(), "the published safety archive must be retained");
    }

    #[test]
    fn abrupt_termination_after_transaction_recovery_marker_keeps_live_database_unchanged_and_startup_blocked() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };
        let root = TempDir::new().unwrap();
        let database = root.path().join("live.sqlite3");
        let data_dir = root.path().join("app-data");
        fs::create_dir_all(&data_dir).unwrap();
        let live = make_store(&database);
        let original = live.create("Original data before recovery-marker interruption").unwrap();
        let message = "recovery-marker-interruption-fixture".repeat(700);
        let message_count = 48;
        for _ in 0..message_count {
            live.append(original.id, "user", &message).unwrap();
        }
        drop(live);

        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let signal = root.path().join("transaction-marker.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_transaction::tests::restore_encryption_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATABASE", &database)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SOURCE", &source)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SAFETY", &safety)
            .env("MIDSUNDAY_RESTORE_MARKER_PAUSE_SIGNAL", &signal)
            .env("TMPDIR", root.path())
            .env("TEMP", root.path())
            .env("TMP", root.path())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the recovery-marker child process should start");

        let deadline = Instant::now() + Duration::from_secs(120);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("restore child exited before the recovery-marker boundary: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "restore child did not reach the persisted-marker boundary. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        assert!(safety.is_file(), "the verified safety archive must already be published");
        assert!(crate::verify_encrypted_database_backup(safety.to_str().unwrap(), TEST_PASSWORD).unwrap().valid);
        let marker = data_dir.join("midsunday-database-recovery-required.json");
        assert!(marker.is_file(), "the persistent recovery marker must exist before the pause signal");
        assert!(crate::recovery_state::ensure_database_not_blocked(&data_dir).unwrap_err().contains("recovery is required"));

        let startup = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("recovery_state::tests::recovery_marker_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RECOVERY_MARKER_CHILD_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RECOVERY_MARKER_CHILD_EXPECTED", "recovery is required")
            .output()
            .expect("the fresh startup-check process should start");
        assert!(
            startup.status.success(),
            "a fresh process was not blocked by the persisted marker. stdout: {} stderr: {}",
            String::from_utf8_lossy(&startup.stdout),
            String::from_utf8_lossy(&startup.stderr),
        );

        child.kill().expect("parent must terminate the child after marker persistence");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the child must be forcibly terminated");

        let reopened = make_store(&database);
        let conversations = reopened.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].id, original.id);
        assert_eq!(conversations[0].title, "Original data before recovery-marker interruption");
        let messages = reopened.messages(original.id).unwrap();
        assert_eq!(messages.len(), message_count);
        assert!(messages.iter().all(|entry| entry.content == message));
        crate::recovery_state::ensure_database_not_blocked(&data_dir).unwrap_err();

        let workspace_root = data_dir.join("restore-workspaces");
        let abandoned = fs::read_dir(&workspace_root).unwrap()
            .filter_map(Result::ok)
            .map(|entry| entry.path())
            .find(|path| path.file_name().and_then(|name| name.to_str())
                .is_some_and(|name| name.starts_with("midsunday-restore-transaction-")))
            .expect("the terminated restore should leave its app-owned plaintext workspace");
        assert!(abandoned.join("pre-restore.sqlite3").is_file());
        assert!(crate::restore_workspace::cleanup_abandoned(&data_dir).unwrap());
        assert!(!abandoned.exists(), "startup cleanup should remove the abandoned plaintext workspace");
        assert!(safety.is_file(), "the published encrypted safety archive must be retained");
        assert!(marker.is_file(), "startup cleanup must not remove the recovery marker");
    }

    #[test]
    fn abrupt_termination_after_candidate_copy_keeps_fresh_startup_blocked_and_safety_archive() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };
        let root = TempDir::new().unwrap();
        let database = root.path().join("live.sqlite3");
        let data_dir = root.path().join("app-data");
        fs::create_dir_all(&data_dir).unwrap();
        let live = make_store(&database);
        let original = live.create("Original data before post-copy interruption").unwrap();
        live.append(original.id, "user", "Original content before restore").unwrap();
        drop(live);

        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let signal = root.path().join("candidate-copied.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("restore_transaction::tests::restore_encryption_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATABASE", &database)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SOURCE", &source)
            .env("MIDSUNDAY_RESTORE_ENCRYPTION_SAFETY", &safety)
            .env("MIDSUNDAY_RESTORE_COPY_PAUSE_SIGNAL", &signal)
            .env("TMPDIR", root.path())
            .env("TEMP", root.path())
            .env("TMP", root.path())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the post-copy restore child process should start");

        let deadline = Instant::now() + Duration::from_secs(120);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("restore child exited before the post-copy boundary: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }
        if !signal.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "restore child did not reach the post-copy boundary. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        assert!(safety.is_file(), "the encrypted pre-restore archive must be published before replacement");
        assert!(crate::verify_encrypted_database_backup(safety.to_str().unwrap(), TEST_PASSWORD).unwrap().valid);
        let marker = data_dir.join("midsunday-database-recovery-required.json");
        assert!(marker.is_file(), "the recovery marker must remain present before candidate verification");
        assert!(crate::recovery_state::ensure_database_not_blocked(&data_dir).unwrap_err().contains("recovery is required"));

        let startup = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("recovery_state::tests::recovery_marker_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RECOVERY_MARKER_CHILD_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RECOVERY_MARKER_CHILD_EXPECTED", "recovery is required")
            .output()
            .expect("the fresh startup-check process should start");
        assert!(
            startup.status.success(),
            "fresh startup was not blocked after candidate copy. stdout: {} stderr: {}",
            String::from_utf8_lossy(&startup.stdout),
            String::from_utf8_lossy(&startup.stderr),
        );

        child.kill().expect("parent must terminate the child after candidate copy");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the child must be forcibly terminated");

        // The copy completed before the pause, but no fresh process may use
        // this unverified state while the persistent recovery marker exists.
        let reopened = make_store(&database);
        let conversations = reopened.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Restored conversation");
        let messages = reopened.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), 1);
        assert_eq!(messages[0].content, "Restored message content");
        assert!(crate::recovery_state::ensure_database_not_blocked(&data_dir).is_err());

        let workspace_root = data_dir.join("restore-workspaces");
        let abandoned = fs::read_dir(&workspace_root).unwrap()
            .filter_map(Result::ok)
            .map(|entry| entry.path())
            .find(|path| path.file_name().and_then(|name| name.to_str())
                .is_some_and(|name| name.starts_with("midsunday-restore-transaction-")))
            .expect("the terminated restore should leave its private plaintext workspace");
        assert!(abandoned.join("pre-restore.sqlite3").is_file());
        assert!(crate::restore_workspace::cleanup_abandoned(&data_dir).unwrap());
        assert!(!abandoned.exists(), "startup cleanup should remove the abandoned plaintext workspace");
        assert!(marker.is_file(), "workspace cleanup must not clear the recovery marker");
        assert!(safety.is_file(), "the verified encrypted pre-restore archive must be retained");
    }

    #[test]
    fn wrong_password_fails_before_safety_archive_creation_or_live_mutation() {
        let root = TempDir::new().unwrap();
        let live = make_store(&root.path().join("live.sqlite3"));
        let original = live.create("Keep original data").unwrap();
        live.append(original.id, "user", "Original message must survive").unwrap();
        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let manager = RuntimeManager::default();

        let result = restore_encrypted_database_backup(
            &manager,
            &live,
            root.path(),
            source.to_str().unwrap(),
            "incorrect-password",
            safety.to_str().unwrap(),
        );

        assert!(result.is_err());
        assert!(!safety.exists());
        let conversations = live.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Keep original data");
        let messages = live.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), 1);
        assert_eq!(messages[0].content, "Original message must survive");
    }

    #[test]
    fn truncated_encrypted_source_fails_before_safety_archive_creation_or_live_mutation() {
        let root = TempDir::new().unwrap();
        let live = make_store(&root.path().join("live.sqlite3"));
        let original = live.create("Keep original data").unwrap();
        live.append(original.id, "user", "Original message must survive").unwrap();
        let source = make_encrypted_source(root.path());
        fs::write(&source, b"truncated encrypted backup").unwrap();
        let safety = root.path().join("pre-restore.msbackup");
        let manager = RuntimeManager::default();

        let result = restore_encrypted_database_backup(
            &manager,
            &live,
            root.path(),
            source.to_str().unwrap(),
            TEST_PASSWORD,
            safety.to_str().unwrap(),
        );

        assert!(result.is_err());
        assert!(!safety.exists());
        let conversations = live.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Keep original data");
        let messages = live.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), 1);
        assert_eq!(messages[0].content, "Original message must survive");
    }

    #[test]
    fn database_lock_contention_refuses_restore_without_safety_archive_or_live_mutation() {
        let root = TempDir::new().unwrap();
        let live = make_store(&root.path().join("live.sqlite3"));
        let original = live.create("Keep original data").unwrap();
        live.append(original.id, "user", "Original message must survive").unwrap();
        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let manager = RuntimeManager::default();
        let _database_guard = live.try_acquire_restore_lock().unwrap();

        let result = restore_encrypted_database_backup(
            &manager,
            &live,
            root.path(),
            source.to_str().unwrap(),
            TEST_PASSWORD,
            safety.to_str().unwrap(),
        );

        assert!(result.is_err());
        assert!(!safety.exists());
        drop(_database_guard);
        let conversations = live.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Keep original data");
        let messages = live.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), 1);
        assert_eq!(messages[0].content, "Original message must survive");
    }

    #[test]
    fn existing_safety_archive_is_never_overwritten_and_live_database_is_unchanged() {
        let root = TempDir::new().unwrap();
        let live = make_store(&root.path().join("live.sqlite3"));
        live.create("Keep this conversation").unwrap();
        let source = make_encrypted_source(root.path());
        let safety = root.path().join("existing.msbackup");
        fs::write(&safety, b"preserve existing file").unwrap();
        let manager = RuntimeManager::default();

        let result = restore_encrypted_database_backup(
            &manager,
            &live,
            root.path(),
            source.to_str().unwrap(),
            TEST_PASSWORD,
            safety.to_str().unwrap(),
        );

        assert!(result.is_err());
        assert_eq!(fs::read(&safety).unwrap(), b"preserve existing file");
        assert_eq!(live.content_inventory().unwrap().conversation_count, 1);
    }

    #[test]
    fn active_runtime_gate_refuses_restore_before_creating_safety_archive_or_mutating_data() {
        let root = TempDir::new().unwrap();
        let live = make_store(&root.path().join("live.sqlite3"));
        live.create("Keep this conversation").unwrap();
        let source = make_encrypted_source(root.path());
        let safety = root.path().join("pre-restore.msbackup");
        let manager = RuntimeManager::default();
        let _held_gate = manager.try_acquire_restore_gate().unwrap();

        let result = restore_encrypted_database_backup(
            &manager,
            &live,
            root.path(),
            source.to_str().unwrap(),
            TEST_PASSWORD,
            safety.to_str().unwrap(),
        );

        assert!(result.unwrap_err().contains("runtime is busy"));
        assert!(!safety.exists());
        assert_eq!(live.content_inventory().unwrap().conversation_count, 1);
    }
}
