use serde::{Deserialize, Serialize};
use std::{
    fs::{self, File, OpenOptions},
    io::{Read, Write},
    path::{Path, PathBuf},
    time::{SystemTime, UNIX_EPOCH},
};

const MARKER_FILE: &str = "midsunday-database-recovery-required.json";
const MARKER_VERSION: u32 = 1;
const MAX_MARKER_BYTES: u64 = 256;
const RECOVERY_REASON: &str = "restore_interrupted_or_rollback_unverified";
const LEGACY_RECOVERY_REASON: &str = "restore_rollback_unverified";

#[derive(Debug, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct RecoveryMarker {
    format_version: u32,
    reason_code: String,
    created_at: u64,
}


/// Opens the recovery marker without following a final-component symlink or
/// Windows reparse point. Metadata is checked on the returned handle.
fn open_marker_for_read(path: &Path) -> std::io::Result<File> {
    #[cfg(unix)]
    let file = {
        use std::os::unix::fs::OpenOptionsExt;
        OpenOptions::new()
            .read(true)
            .custom_flags(libc::O_NOFOLLOW | libc::O_CLOEXEC | libc::O_NONBLOCK)
            .open(path)
    };

    #[cfg(windows)]
    let file = {
        use std::os::windows::fs::{MetadataExt, OpenOptionsExt};
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
        let opened = OpenOptions::new()
            .read(true)
            .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT)
            .open(path)?;
        const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x0000_0400;
        if opened.metadata()?.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
            return Err(std::io::Error::new(
                std::io::ErrorKind::InvalidData,
                "recovery marker is a reparse point",
            ));
        }
        Ok(opened)
    };

    #[cfg(not(any(unix, windows)))]
    let file = File::open(path);

    file
}

#[cfg(unix)]
fn sync_marker_parent_directory(marker_path: &Path) -> Result<(), String> {
    let parent = marker_path.parent()
        .ok_or_else(|| "The database recovery marker location is invalid.".to_owned())?;
    File::open(parent)
        .and_then(|directory| directory.sync_all())
        .map_err(|_| "The recovery marker's directory update could not be confirmed durable.".to_owned())
}

/// Windows does not expose a portable directory-handle sync equivalent here.
/// The clear operation invokes this seam only on Unix; this stub keeps the
/// shared closure type-checking on non-Unix targets without changing behavior.
#[cfg(not(unix))]
fn sync_marker_parent_directory(_marker_path: &Path) -> Result<(), String> {
    Ok(())
}

/// A durable fail-closed marker kept outside SQLite so it remains readable even
/// when the database itself cannot be trusted.
pub(crate) struct RecoveryState {
    marker_path: PathBuf,
}

impl RecoveryState {
    pub(crate) fn in_data_dir(data_dir: &Path) -> Self {
        Self { marker_path: data_dir.join(MARKER_FILE) }
    }

    /// Persist a minimal marker without storing database content, backup paths,
    /// passwords, or arbitrary error strings. create_new prevents overwriting
    /// an earlier recovery record. A partial marker is intentionally fail-closed.
    pub(crate) fn mark_required(&self) -> Result<(), String> {
        fs::create_dir_all(self.marker_path.parent().ok_or_else(|| {
            "The database recovery marker location is invalid.".to_owned()
        })?).map_err(|_| "The database recovery marker directory could not be prepared.".to_owned())?;

        let created_at = SystemTime::now().duration_since(UNIX_EPOCH)
            .map_err(|_| "The system clock is invalid; the database recovery marker was not written.".to_owned())?
            .as_secs();
        let marker = RecoveryMarker {
            format_version: MARKER_VERSION,
            reason_code: RECOVERY_REASON.to_owned(),
            created_at,
        };
        let encoded = serde_json::to_vec(&marker)
            .map_err(|_| "The database recovery marker could not be encoded.".to_owned())?;

        let mut file = match OpenOptions::new().write(true).create_new(true).open(&self.marker_path) {
            Ok(file) => file,
            Err(error) if error.kind() == std::io::ErrorKind::AlreadyExists => {
                // An already-valid marker is an idempotent success for the
                // writer, even though it continues to block normal startup.
                return self.validate_existing_marker();
            }
            Err(_) => return Err("The database recovery marker could not be created. Preserve the encrypted safety archive and do not continue using this database.".to_owned()),
        };
        file.write_all(&encoded)
            .and_then(|_| file.sync_all())
            .map_err(|_| "The database recovery marker could not be durably written. Preserve the encrypted safety archive and do not continue using this database.".to_owned())?;

        // On Unix, syncing the containing directory makes the newly created
        // directory entry durable as well as the marker's file contents.
        #[cfg(unix)]
        if let Some(parent) = self.marker_path.parent() {
            File::open(parent)
                .and_then(|directory| directory.sync_all())
                .map_err(|_| "The database recovery marker was written but its directory entry could not be confirmed durable. Preserve the encrypted safety archive and do not continue using this database.".to_owned())?;
        }
        Ok(())
    }

    /// Removes the persistent restore block only after the live database has
    /// been verified as either the requested candidate or the pre-restore
    /// rollback candidate. A missing, damaged, or unsupported marker is never
    /// silently removed.
    pub(crate) fn clear_after_verified_restore(&self) -> Result<(), String> {
        self.clear_after_verified_restore_with_operations(
            || fs::remove_file(&self.marker_path).map_err(|_| "The verified database is ready, but the persistent recovery marker could not be removed. Normal startup must remain blocked until recovery is confirmed.".to_owned()),
            || sync_marker_parent_directory(&self.marker_path),
            || self.mark_required(),
        )
    }

    /// Keeps the startup block fail-closed if the marker unlink succeeds but
    /// the containing-directory durability check fails. The recovery marker
    /// is recreated before this operation returns an error.
    fn clear_after_verified_restore_with_operations<R, S, RESTORE>(
        &self,
        mut remove_marker: R,
        mut sync_directory: S,
        mut restore_marker: RESTORE,
    ) -> Result<(), String>
    where
        R: FnMut() -> Result<(), String>,
        S: FnMut() -> Result<(), String>,
        RESTORE: FnMut() -> Result<(), String>,
    {
        self.validate_existing_marker()?;
        remove_marker()?;

        #[cfg(unix)]
        if let Err(sync_error) = sync_directory() {
            return match restore_marker() {
                Ok(()) => Err(format!(
                    "The recovery marker was removed, but its directory update could not be confirmed durable ({sync_error}); the recovery marker was recreated and normal startup remains blocked."
                )),
                Err(restore_error) => Err(format!(
                    "CRITICAL: the recovery marker was removed, its directory update could not be confirmed durable ({sync_error}), and the recovery marker could not be recreated ({restore_error}). Keep the encrypted safety archive and do not continue using this database."
                )),
            };
        }

        #[cfg(not(unix))]
        let _ = (&mut sync_directory, &mut restore_marker);

        Ok(())
    }

    fn validate_existing_marker(&self) -> Result<(), String> {
        // Open without following the final path component, then validate the
        // opened handle. A separate metadata(path) check followed by File::open
        // would leave a check/open race for symlinks and reparse points.
        let file = open_marker_for_read(&self.marker_path)
            .map_err(|_| "A database recovery marker exists but could not be read safely. Preserve the encrypted safety archive and do not continue using this database.".to_owned())?;
        let metadata = file.metadata()
            .map_err(|_| "The opened database recovery marker could not be inspected. Preserve the encrypted safety archive and do not continue using this database.".to_owned())?;
        if !metadata.is_file() {
            return Err("The database recovery marker is not a regular file. Preserve the encrypted safety archive; normal database startup is blocked.".to_owned());
        }
        if metadata.len() > MAX_MARKER_BYTES {
            return Err("The database recovery marker exceeds the supported size. Preserve the encrypted safety archive; normal database startup is blocked.".to_owned());
        }

        let mut encoded = Vec::new();
        file.take(MAX_MARKER_BYTES + 1).read_to_end(&mut encoded)
            .map_err(|_| "A database recovery marker exists but could not be read. Preserve the encrypted safety archive and do not continue using this database.".to_owned())?;
        if encoded.len() as u64 > MAX_MARKER_BYTES {
            return Err("The database recovery marker exceeds the supported size. Preserve the encrypted safety archive; normal database startup is blocked.".to_owned());
        }

        let marker: RecoveryMarker = serde_json::from_slice(&encoded)
            .map_err(|_| "A database recovery marker is damaged, incomplete, or contains unsupported fields. Preserve the encrypted safety archive; normal database startup is blocked.".to_owned())?;
        if marker.format_version != MARKER_VERSION
            || (marker.reason_code != RECOVERY_REASON && marker.reason_code != LEGACY_RECOVERY_REASON)
            || marker.created_at == 0
        {
            return Err("A database recovery marker has an unsupported or invalid format. Preserve the encrypted safety archive; normal database startup is blocked.".to_owned());
        }
        Ok(())
    }

    fn ensure_required(&self) -> Result<(), String> {
        self.validate_existing_marker()?;
        Err("Database recovery is required because a previous restore may have been interrupted or rollback could not be verified. Preserve the encrypted pre-restore safety archive. midSunday has not opened the database; do not delete the recovery marker or continue using this database.".to_owned())
    }
}

/// Call before opening the SQLite database. Any present marker, including a
/// malformed or partially written one, prevents normal database startup.
pub(crate) fn ensure_database_not_blocked(data_dir: &Path) -> Result<(), String> {
    let state = RecoveryState::in_data_dir(data_dir);
    match fs::symlink_metadata(&state.marker_path) {
        Ok(_) => state.ensure_required(),
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(()),
        Err(_) => Err("The database recovery state could not be inspected. Normal database startup is blocked to protect local data.".to_owned()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn startup_is_allowed_when_no_recovery_marker_exists() {
        let directory = tempfile::tempdir().unwrap();
        ensure_database_not_blocked(directory.path()).unwrap();
    }

    #[test]
    fn persistent_marker_blocks_startup_and_is_not_overwritten() {
        let directory = tempfile::tempdir().unwrap();
        let state = RecoveryState::in_data_dir(directory.path());
        state.mark_required().unwrap();
        let path = directory.path().join(MARKER_FILE);
        let original = fs::read(&path).unwrap();
        assert!(ensure_database_not_blocked(directory.path()).unwrap_err().contains("recovery is required"));
        state.mark_required().unwrap();
        assert_eq!(fs::read(path).unwrap(), original);
    }

    #[test]
    fn marking_required_never_replaces_an_existing_damaged_marker() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join(MARKER_FILE);
        let damaged = br#"{\"formatVersion\":1"#;
        fs::write(&path, damaged).unwrap();

        let error = RecoveryState::in_data_dir(directory.path()).mark_required().unwrap_err();

        assert!(error.contains("damaged, incomplete, or contains unsupported fields"));
        assert_eq!(fs::read(path).unwrap(), damaged);
    }

    #[test]
    fn malformed_or_partial_marker_fails_closed() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join(MARKER_FILE);
        fs::write(&path, br#"{"formatVersion":1"#).unwrap();
        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(error.contains("damaged, incomplete, or contains unsupported fields"));
    }

    #[test]
    fn rollback_failure_persists_marker_before_critical_error() {
        use crate::conversation_store::ConversationStore;
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let source_store = ConversationStore::open(&directory.path().join("source-live.sqlite3")).unwrap();
        let source_conversation = source_store.create("Replacement source").unwrap();
        source_store.append(source_conversation.id, "user", "Replacement content").unwrap();
        let source_backup = directory.path().join("source.sqlite3");
        source_store.backup_to(&source_backup).unwrap();
        let source_candidate = ConversationStore::prepare_verified_restore_candidate(&source_backup).unwrap();

        let target_store = ConversationStore::open(&directory.path().join("target-live.sqlite3")).unwrap();
        let original_conversation = target_store.create("Original database").unwrap();
        target_store.append(original_conversation.id, "user", "Original content").unwrap();
        let rollback_backup = directory.path().join("rollback.sqlite3");
        target_store.backup_to(&rollback_backup).unwrap();
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&rollback_backup).unwrap();

        let app_data_dir = directory.path().join("app-data");
        let state = RecoveryState::in_data_dir(&app_data_dir);
        let mut guard = target_store.try_acquire_restore_lock().unwrap();
        let copy_calls = Cell::new(0usize);
        let error = guard.copy_from_candidate_with_operations_and_recovery(
            &source_candidate,
            &rollback_candidate,
            |current, candidate| {
                let call = copy_calls.get();
                copy_calls.set(call + 1);
                if call == 1 {
                    Err("injected rollback copy failure".to_owned())
                } else {
                    current.copy_from_candidate(candidate)
                }
            },
            |_current, _expected| Err("injected requested-candidate verification failure".to_owned()),
            || state.mark_required(),
        ).unwrap_err();

        assert!(error.contains("persistent recovery block was saved"));
        assert!(ensure_database_not_blocked(&app_data_dir)
            .unwrap_err().contains("recovery is required"));
        drop(guard);
    }

    #[test]
    fn rollback_verification_failure_persists_marker() {
        use crate::conversation_store::ConversationStore;
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let source_store = ConversationStore::open(&directory.path().join("source-live.sqlite3")).unwrap();
        let source_conversation = source_store.create("Replacement source").unwrap();
        source_store.append(source_conversation.id, "user", "Replacement content").unwrap();
        let source_backup = directory.path().join("source.sqlite3");
        source_store.backup_to(&source_backup).unwrap();
        let source_candidate = ConversationStore::prepare_verified_restore_candidate(&source_backup).unwrap();

        let target_store = ConversationStore::open(&directory.path().join("target-live.sqlite3")).unwrap();
        let original_conversation = target_store.create("Original database").unwrap();
        target_store.append(original_conversation.id, "user", "Original content").unwrap();
        let rollback_backup = directory.path().join("rollback.sqlite3");
        target_store.backup_to(&rollback_backup).unwrap();
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&rollback_backup).unwrap();

        let app_data_dir = directory.path().join("app-data");
        let state = RecoveryState::in_data_dir(&app_data_dir);
        let mut guard = target_store.try_acquire_restore_lock().unwrap();
        let verify_calls = Cell::new(0usize);
        let error = guard.copy_from_candidate_with_operations_and_recovery(
            &source_candidate,
            &rollback_candidate,
            |current, candidate| current.copy_from_candidate(candidate),
            |_current, _expected| {
                let call = verify_calls.get();
                verify_calls.set(call + 1);
                Err(if call == 0 {
                    "injected requested-candidate verification failure".to_owned()
                } else {
                    "injected rollback verification failure".to_owned()
                })
            },
            || state.mark_required(),
        ).unwrap_err();

        assert!(error.contains("persistent recovery block was saved"));
        assert!(ensure_database_not_blocked(&app_data_dir).unwrap_err().contains("recovery is required"));
        drop(guard);
    }

    #[test]
    fn marker_write_failure_is_reported_as_manual_recovery() {
        use crate::conversation_store::ConversationStore;

        let directory = tempfile::tempdir().unwrap();
        let source_store = ConversationStore::open(&directory.path().join("source-live.sqlite3")).unwrap();
        let source_conversation = source_store.create("Replacement source").unwrap();
        source_store.append(source_conversation.id, "user", "Replacement content").unwrap();
        let source_backup = directory.path().join("source.sqlite3");
        source_store.backup_to(&source_backup).unwrap();
        let source_candidate = ConversationStore::prepare_verified_restore_candidate(&source_backup).unwrap();

        let target_store = ConversationStore::open(&directory.path().join("target-live.sqlite3")).unwrap();
        let original_conversation = target_store.create("Original database").unwrap();
        target_store.append(original_conversation.id, "user", "Original content").unwrap();
        let rollback_backup = directory.path().join("rollback.sqlite3");
        target_store.backup_to(&rollback_backup).unwrap();
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&rollback_backup).unwrap();

        let app_data_dir = directory.path().join("app-data");
        let mut guard = target_store.try_acquire_restore_lock().unwrap();
        let error = guard.copy_from_candidate_with_operations_and_recovery(
            &source_candidate,
            &rollback_candidate,
            |_current, _candidate| Err("injected copy failure".to_owned()),
            |_current, _expected| Err("injected verification failure".to_owned()),
            || Err("injected marker persistence failure".to_owned()),
        ).unwrap_err();

        assert!(error.contains("persistent recovery block could not be saved"));
        assert!(error.contains("injected marker persistence failure"));
        assert!(!app_data_dir.join(MARKER_FILE).exists());
        drop(guard);
    }

    #[test]
    fn marker_at_exact_supported_size_is_parsed_and_blocks_startup() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join(MARKER_FILE);
        let mut encoded = serde_json::to_vec(&RecoveryMarker {
            format_version: MARKER_VERSION,
            reason_code: RECOVERY_REASON.to_owned(),
            created_at: 1,
        }).unwrap();
        assert!(encoded.len() < MAX_MARKER_BYTES as usize);
        encoded.resize(MAX_MARKER_BYTES as usize, b' ');
        fs::write(&path, &encoded).unwrap();

        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(error.contains("recovery is required"));
        assert_eq!(fs::read(path).unwrap(), encoded);
    }

    #[test]
    fn oversized_marker_fails_closed_before_unbounded_read() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join(MARKER_FILE);
        fs::write(&path, vec![b'x'; MAX_MARKER_BYTES as usize + 1]).unwrap();
        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(error.contains("exceeds the supported size"));
    }

    #[test]
    fn marker_with_unknown_fields_fails_closed() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join(MARKER_FILE);
        fs::write(&path, br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":1,"unexpected":"value"}"#).unwrap();
        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(error.contains("unsupported fields"));
    }

    #[test]
    fn non_regular_marker_path_fails_closed() {
        let directory = tempfile::tempdir().unwrap();
        fs::create_dir(directory.path().join(MARKER_FILE)).unwrap();
        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(
            error.contains("not a regular file") || error.contains("could not be read safely"),
            "a directory marker must be rejected on every platform: {error}",
        );
    }

    #[cfg(unix)]
    #[test]
    fn recovery_marker_read_rejects_fifo_without_waiting_for_a_writer() {
        use std::{ffi::CString, os::unix::ffi::OsStrExt};

        let directory = tempfile::tempdir().unwrap();
        let marker_path = directory.path().join(MARKER_FILE);
        let encoded_path = CString::new(marker_path.as_os_str().as_bytes())
            .expect("temporary marker path must not contain NUL bytes");
        let result = unsafe { libc::mkfifo(encoded_path.as_ptr(), 0o600) };
        assert_eq!(result, 0, "the FIFO fixture must be created successfully");

        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(
            error.contains("not a regular file") || error.contains("could not be read safely"),
            "a FIFO marker must be rejected without blocking: {error}",
        );
        assert!(marker_path.exists(), "the rejected FIFO must remain untouched");
    }

    #[cfg(unix)]
    #[test]
    fn recovery_marker_read_rejects_symlink_without_following_its_target() {
        use std::os::unix::fs::symlink;
        let directory = tempfile::tempdir().unwrap();
        let outside = tempfile::tempdir().unwrap();
        let target = outside.path().join("valid-marker.json");
        let encoded = serde_json::to_vec(&RecoveryMarker {
            format_version: MARKER_VERSION,
            reason_code: RECOVERY_REASON.to_owned(),
            created_at: 1,
        }).unwrap();
        fs::write(&target, &encoded).unwrap();
        symlink(&target, directory.path().join(MARKER_FILE)).unwrap();

        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(error.contains("could not be read safely"));
        assert_eq!(fs::read(&target).unwrap(), encoded);
    }

    #[cfg(windows)]
    #[test]
    fn recovery_marker_read_rejects_file_reparse_point_without_following_target() {
        use std::os::windows::fs::symlink_file;
        let directory = tempfile::tempdir().unwrap();
        let outside = tempfile::tempdir().unwrap();
        let target = outside.path().join("valid-marker.json");
        let encoded = serde_json::to_vec(&RecoveryMarker {
            format_version: MARKER_VERSION,
            reason_code: RECOVERY_REASON.to_owned(),
            created_at: 1,
        }).unwrap();
        fs::write(&target, &encoded).unwrap();
        symlink_file(&target, directory.path().join(MARKER_FILE))
            .expect("Windows CI must permit file symlink creation");

        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(error.contains("could not be read safely"));
        assert_eq!(fs::read(&target).unwrap(), encoded);
    }

    #[test]
    fn recovery_marker_parser_rejects_adversarial_document_matrix_without_mutation() {
        let malformed_documents: &[(&str, &[u8])] = &[
            ("empty", b""),
            ("whitespace", b" \n\t "),
            ("null", b"null"),
            ("array", b"[]"),
            ("string", b"\"marker\""),
            ("missing version", br#"{"reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("missing reason", br#"{"formatVersion":1,"createdAt":1}"#),
            ("missing timestamp", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified"}"#),
            ("duplicate version", br#"{"formatVersion":1,"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("duplicate reason", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","reasonCode":"restore_interrupted_or_rollback_unverified","createdAt":1}"#),
            ("duplicate timestamp", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":1,"createdAt":2}"#),
            ("string version", br#"{"formatVersion":"1","reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("floating-point version", br#"{"formatVersion":1.0,"reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("boolean version", br#"{"formatVersion":true,"reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("null version", br#"{"formatVersion":null,"reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("negative version", br#"{"formatVersion":-1,"reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("version overflow", br#"{"formatVersion":4294967296,"reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("escaped duplicate version key", br#"{"formatVersion":1,"format\u0056ersion":1,"reasonCode":"restore_rollback_unverified","createdAt":1}"#),
            ("null reason", br#"{"formatVersion":1,"reasonCode":null,"createdAt":1}"#),
            ("numeric reason", br#"{"formatVersion":1,"reasonCode":7,"createdAt":1}"#),
            ("array reason", br#"{"formatVersion":1,"reasonCode":[],"createdAt":1}"#),
            ("object reason", br#"{"formatVersion":1,"reasonCode":{},"createdAt":1}"#),
            ("empty reason", br#"{"formatVersion":1,"reasonCode":"","createdAt":1}"#),
            ("negative timestamp", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":-1}"#),
            ("floating-point timestamp", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":1.0}"#),
            ("boolean timestamp", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":true}"#),
            ("null timestamp", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":null}"#),
            ("timestamp overflow", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":18446744073709551616}"#),
            ("zero timestamp", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":0}"#),
            ("unknown reason", br#"{"formatVersion":1,"reasonCode":"unknown","createdAt":1}"#),
            ("unknown field", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":1,"extra":true}"#),
            ("trailing document", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":1}{}"#),
            ("trailing garbage", br#"{"formatVersion":1,"reasonCode":"restore_rollback_unverified","createdAt":1}garbage"#),
        ];

        for (label, document) in malformed_documents {
            let directory = tempfile::tempdir().unwrap();
            let path = directory.path().join(MARKER_FILE);
            fs::write(&path, document).unwrap();
            let state = RecoveryState::in_data_dir(directory.path());

            let startup_error = match ensure_database_not_blocked(directory.path()) {
                Err(error) => error,
                Ok(()) => panic!("{label}: malformed marker unexpectedly allowed startup"),
            };
            assert!(
                !startup_error.is_empty(),
                "{label}: malformed marker must fail closed"
            );

            let clear_error = state.clear_after_verified_restore().unwrap_err();
            assert!(!clear_error.is_empty(), "{label}: malformed marker must not be cleared");
            assert_eq!(fs::read(&path).unwrap(), *document, "{label}: rejected marker bytes must remain unchanged");
        }
    }

    #[test]
    fn recovery_marker_accepts_only_the_current_and_supported_legacy_reason_codes() {
        for reason in [RECOVERY_REASON, LEGACY_RECOVERY_REASON] {
            let directory = tempfile::tempdir().unwrap();
            let path = directory.path().join(MARKER_FILE);
            let encoded = serde_json::to_vec(&RecoveryMarker {
                format_version: MARKER_VERSION,
                reason_code: reason.to_owned(),
                created_at: 1,
            }).unwrap();
            fs::write(&path, &encoded).unwrap();

            let state = RecoveryState::in_data_dir(directory.path());
            state.validate_existing_marker().unwrap();
            assert!(ensure_database_not_blocked(directory.path())
                .unwrap_err().contains("recovery is required"));
            assert_eq!(fs::read(path).unwrap(), encoded);
        }
    }

    #[test]
    fn unsupported_marker_version_fails_closed() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join(MARKER_FILE);
        fs::write(&path, br#"{"formatVersion":99,"reasonCode":"unsupported_reason","createdAt":1}"#).unwrap();
        let error = ensure_database_not_blocked(directory.path()).unwrap_err();
        assert!(error.contains("unsupported or invalid format"));
    }

    // Invoked by parent tests in a fresh test-runner process. Keeping this
    // probe inert during the ordinary suite makes it safe to discover normally.
    #[test]
    fn recovery_marker_child_process_probe() {
        let (Ok(data_dir), Ok(expected)) = (
            std::env::var("MIDSUNDAY_RECOVERY_MARKER_CHILD_DATA_DIR"),
            std::env::var("MIDSUNDAY_RECOVERY_MARKER_CHILD_EXPECTED"),
        ) else {
            return;
        };
        let result = ensure_database_not_blocked(Path::new(&data_dir));
        if expected == "allow" {
            assert!(result.is_ok(), "clean data directory was unexpectedly blocked: {result:?}");
        } else {
            let error = result.expect_err("a marked data directory must be blocked in a fresh process");
            assert!(error.contains(&expected), "unexpected startup guard result: {error}");
        }
    }

    fn assert_fresh_process_result(data_dir: &Path, expected: &str) {
        use std::process::Command;

        let output = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("recovery_state::tests::recovery_marker_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RECOVERY_MARKER_CHILD_DATA_DIR", data_dir)
            .env("MIDSUNDAY_RECOVERY_MARKER_CHILD_EXPECTED", expected)
            .output()
            .expect("the recovery-marker child test process should start");

        assert!(
            output.status.success(),
            "fresh process returned an unexpected recovery result. stdout: {} stderr: {}",
            String::from_utf8_lossy(&output.stdout),
            String::from_utf8_lossy(&output.stderr),
        );
    }

    #[test]
    fn clean_data_directory_allows_a_fresh_process() {
        let directory = tempfile::tempdir().unwrap();
        assert_fresh_process_result(directory.path(), "allow");
    }

    #[test]
    fn persisted_marker_blocks_a_fresh_process() {
        let directory = tempfile::tempdir().unwrap();
        RecoveryState::in_data_dir(directory.path()).mark_required().unwrap();
        assert_fresh_process_result(directory.path(), "recovery is required");
    }

    #[test]
    fn verified_restore_can_clear_marker_and_allow_a_fresh_process() {
        let directory = tempfile::tempdir().unwrap();
        let state = RecoveryState::in_data_dir(directory.path());
        state.mark_required().unwrap();
        assert!(ensure_database_not_blocked(directory.path()).unwrap_err().contains("recovery is required"));

        state.clear_after_verified_restore().unwrap();

        assert!(!directory.path().join(MARKER_FILE).exists());
        ensure_database_not_blocked(directory.path()).unwrap();
        assert_fresh_process_result(directory.path(), "allow");
    }

    #[cfg(unix)]
    #[test]
    fn recovery_marker_is_recreated_when_directory_sync_fails_after_unlink() {
        let directory = tempfile::tempdir().unwrap();
        let state = RecoveryState::in_data_dir(directory.path());
        state.mark_required().unwrap();
        let marker_path = directory.path().join(MARKER_FILE);

        let error = state.clear_after_verified_restore_with_operations(
            || fs::remove_file(&marker_path).map_err(|error| error.to_string()),
            || Err("injected directory sync failure".to_owned()),
            || state.mark_required(),
        ).unwrap_err();

        assert!(error.contains("injected directory sync failure"));
        assert!(error.contains("marker was recreated"));
        assert!(marker_path.is_file(), "the recovery marker must be restored before returning");
        assert!(ensure_database_not_blocked(directory.path()).unwrap_err().contains("recovery is required"));
        state.validate_existing_marker().unwrap();
    }

    #[test]
    fn recovery_marker_clear_stops_when_unlink_fails() {
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let state = RecoveryState::in_data_dir(directory.path());
        state.mark_required().unwrap();
        let marker_path = directory.path().join(MARKER_FILE);
        let sync_calls = Cell::new(0usize);
        let restore_calls = Cell::new(0usize);

        let error = state.clear_after_verified_restore_with_operations(
            || Err("injected marker unlink failure".to_owned()),
            || {
                sync_calls.set(sync_calls.get() + 1);
                Ok(())
            },
            || {
                restore_calls.set(restore_calls.get() + 1);
                Ok(())
            },
        ).unwrap_err();

        assert!(error.contains("injected marker unlink failure"));
        assert_eq!(sync_calls.get(), 0, "directory sync must not run when unlink fails");
        assert_eq!(restore_calls.get(), 0, "marker recreation must not run when unlink fails");
        assert!(marker_path.is_file(), "failed unlink must leave the original marker intact");
        state.validate_existing_marker().unwrap();
    }

    #[test]
    fn recovery_marker_clear_validates_before_any_filesystem_mutation() {
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let marker_path = directory.path().join(MARKER_FILE);
        let damaged = br#"{ "formatVersion": 1"#;
        fs::write(&marker_path, damaged).unwrap();
        let state = RecoveryState::in_data_dir(directory.path());
        let unlink_calls = Cell::new(0usize);
        let sync_calls = Cell::new(0usize);
        let restore_calls = Cell::new(0usize);

        let error = state.clear_after_verified_restore_with_operations(
            || {
                unlink_calls.set(unlink_calls.get() + 1);
                Ok(())
            },
            || {
                sync_calls.set(sync_calls.get() + 1);
                Ok(())
            },
            || {
                restore_calls.set(restore_calls.get() + 1);
                Ok(())
            },
        ).unwrap_err();

        assert!(error.contains("damaged, incomplete, or contains unsupported fields"));
        assert_eq!(unlink_calls.get(), 0, "invalid marker must not be unlinked");
        assert_eq!(sync_calls.get(), 0, "invalid marker must not trigger directory sync");
        assert_eq!(restore_calls.get(), 0, "invalid marker must not trigger marker recreation");
        assert_eq!(fs::read(marker_path).unwrap(), damaged);
    }

    #[cfg(unix)]
    #[test]
    fn recovery_marker_reports_critical_error_if_recreation_fails_after_sync_failure() {
        let directory = tempfile::tempdir().unwrap();
        let state = RecoveryState::in_data_dir(directory.path());
        state.mark_required().unwrap();
        let marker_path = directory.path().join(MARKER_FILE);

        let error = state.clear_after_verified_restore_with_operations(
            || fs::remove_file(&marker_path).map_err(|error| error.to_string()),
            || Err("injected directory sync failure".to_owned()),
            || Err("injected marker recreation failure".to_owned()),
        ).unwrap_err();

        assert!(error.contains("CRITICAL"));
        assert!(error.contains("injected directory sync failure"));
        assert!(error.contains("injected marker recreation failure"));
        assert!(error.contains("Keep the encrypted safety archive"));
        assert!(!marker_path.exists(), "failed recreation must not be mistaken for a persistent startup block");
    }

    #[cfg(unix)]
    #[test]
    fn recovery_marker_recreation_error_keeps_written_marker_blocking_startup() {
        let directory = tempfile::tempdir().unwrap();
        let state = RecoveryState::in_data_dir(directory.path());
        state.mark_required().unwrap();
        let marker_path = directory.path().join(MARKER_FILE);

        let error = state.clear_after_verified_restore_with_operations(
            || fs::remove_file(&marker_path).map_err(|error| error.to_string()),
            || Err("injected original directory sync failure".to_owned()),
            || {
                // Model a recreation operation that writes a valid marker but
                // cannot confirm its final durability before reporting failure.
                state.mark_required()?;
                Err("injected recreation durability failure".to_owned())
            },
        ).unwrap_err();

        assert!(error.contains("CRITICAL"));
        assert!(error.contains("injected original directory sync failure"));
        assert!(error.contains("injected recreation durability failure"));
        assert!(marker_path.is_file(), "a marker written before the reported failure must not be assumed absent");
        state.validate_existing_marker().unwrap();
        assert!(ensure_database_not_blocked(directory.path())
            .unwrap_err().contains("recovery is required"));
        assert_fresh_process_result(directory.path(), "recovery is required");
    }

    #[cfg(not(unix))]
    #[test]
    fn non_unix_marker_clear_does_not_run_unix_directory_recovery_callbacks() {
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let state = RecoveryState::in_data_dir(directory.path());
        state.mark_required().unwrap();
        let marker_path = directory.path().join(MARKER_FILE);
        let sync_calls = Cell::new(0usize);
        let restore_calls = Cell::new(0usize);

        state.clear_after_verified_restore_with_operations(
            || fs::remove_file(&marker_path).map_err(|error| error.to_string()),
            || {
                sync_calls.set(sync_calls.get() + 1);
                Ok(())
            },
            || {
                restore_calls.set(restore_calls.get() + 1);
                Ok(())
            },
        ).unwrap();

        assert_eq!(sync_calls.get(), 0, "non-Unix marker clearing must not invoke Unix directory synchronization");
        assert_eq!(restore_calls.get(), 0, "non-Unix marker clearing must not invoke Unix marker recreation");
        assert!(!marker_path.exists());
        ensure_database_not_blocked(directory.path()).unwrap();
        assert_fresh_process_result(directory.path(), "allow");
    }

    #[test]
    fn recovery_marker_clear_refuses_to_remove_damaged_marker() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join(MARKER_FILE);
        let damaged = br#"{ "formatVersion": 1"#;
        fs::write(&path, damaged).unwrap();

        let error = RecoveryState::in_data_dir(directory.path())
            .clear_after_verified_restore()
            .unwrap_err();

        assert!(error.contains("damaged, incomplete, or contains unsupported fields"));
        assert_eq!(fs::read(path).unwrap(), damaged);
    }

    #[test]
    fn malformed_marker_blocks_a_fresh_process() {
        let directory = tempfile::tempdir().unwrap();
        fs::write(directory.path().join(MARKER_FILE), br#"{"formatVersion":1"#).unwrap();
        assert_fresh_process_result(directory.path(), "damaged, incomplete, or contains unsupported fields");
    }

    #[test]
    fn unsupported_marker_blocks_a_fresh_process() {
        let directory = tempfile::tempdir().unwrap();
        fs::write(
            directory.path().join(MARKER_FILE),
            br#"{"formatVersion":99,"reasonCode":"restore_rollback_unverified","createdAt":1}"#,
        ).unwrap();
        assert_fresh_process_result(directory.path(), "unsupported or invalid format");
    }


    // Child probe writes the durable marker, signals the parent, then remains
    // alive until the parent forcibly terminates it. This models an abrupt
    // process exit immediately after the restore-start marker is persisted.
    #[test]
    fn recovery_marker_crash_child_process_probe() {
        let (Ok(data_dir), Ok(signal_path)) = (
            std::env::var("MIDSUNDAY_RECOVERY_CRASH_CHILD_DATA_DIR"),
            std::env::var("MIDSUNDAY_RECOVERY_CRASH_CHILD_SIGNAL"),
        ) else {
            return;
        };

        RecoveryState::in_data_dir(Path::new(&data_dir)).mark_required().unwrap();
        fs::write(signal_path, b"marker-persisted").unwrap();
        loop {
            std::thread::sleep(std::time::Duration::from_secs(1));
        }
    }

    #[test]
    fn abrupt_process_termination_after_marker_write_keeps_fresh_startup_blocked() {
        use std::{process::Command, thread, time::{Duration, Instant}};

        let directory = tempfile::tempdir().unwrap();
        let signal = directory.path().join("child-ready.signal");
        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("recovery_state::tests::recovery_marker_crash_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RECOVERY_CRASH_CHILD_DATA_DIR", directory.path())
            .env("MIDSUNDAY_RECOVERY_CRASH_CHILD_SIGNAL", &signal)
            .spawn()
            .expect("the crash-simulation child process should start");

        let deadline = Instant::now() + Duration::from_secs(15);
        while !signal.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("crash-simulation child exited before persisting its marker: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }

        if !signal.exists() {
            let _ = child.kill();
            let _ = child.wait();
            panic!("crash-simulation child did not persist its marker before the deadline");
        }

        child.kill().expect("the parent should forcibly terminate the child");
        let _ = child.wait();

        assert!(directory.path().join(MARKER_FILE).is_file());
        assert_fresh_process_result(directory.path(), "recovery is required");
    }

}
