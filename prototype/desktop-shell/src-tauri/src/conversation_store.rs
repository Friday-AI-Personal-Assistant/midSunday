use rusqlite::{params, Connection, OptionalExtension};
use crate::recovery_state::RecoveryState;
use sha2::{Digest, Sha256};
use serde::{Deserialize, Serialize};
use std::{path::{Path, PathBuf}, sync::{Arc, Mutex}, time::{Duration, SystemTime, UNIX_EPOCH}};

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct UserProfile {
    pub preferred_name: String,
    pub use_name: bool,
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct AwarenessSettings {
    pub enabled: bool,
    pub learn_conversations: bool,
    pub learn_searches: bool,
    #[serde(default)]
    pub use_in_chat: bool,
    #[serde(default)]
    pub excluded_categories: Vec<String>,
}

impl Default for AwarenessSettings {
    fn default() -> Self {
        Self { enabled: false, learn_conversations: false, learn_searches: false, use_in_chat: false, excluded_categories: Vec::new() }
    }
}

#[derive(Clone, Debug, Serialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct AwarenessItem {
    pub id: i64,
    pub content: String,
    pub category: String,
    pub source_type: String,
    pub knowledge_type: String,
    pub confidence: f64,
    pub source_record_id: Option<i64>,
    pub created_at: i64,
    pub updated_at: i64,
}

#[derive(Clone, Debug, Serialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct AwarenessSuggestion {
    pub id: i64,
    pub content: String,
    pub category: String,
    pub source_type: String,
    pub knowledge_type: String,
    pub confidence: f64,
    pub source_record_id: Option<i64>,
    pub created_at: i64,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct AwarenessSuppression {
    pub category: Option<String>,
    pub source_type: String,
    pub created_at: i64,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct AwarenessActivityEntry {
    pub id: i64,
    pub source_type: String,
    pub source_record_id: Option<i64>,
    pub activity_type: String,
    pub awareness_item_id: Option<i64>,
    pub occurred_at: i64,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct AwarenessHistoryEntry {
    pub id: i64,
    pub event_type: String,
    pub awareness_item_id: Option<i64>,
    pub category: Option<String>,
    pub occurred_at: i64,
}

impl Default for UserProfile {
    fn default() -> Self {
        Self { preferred_name: String::new(), use_name: false }
    }
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SavedMemory {
    pub id: i64,
    pub content: String,
    pub created_at: i64,
    pub updated_at: i64,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct MemoryExportFile {
    format: &'static str,
    format_version: u32,
    exported_at: i64,
    memories: Vec<SavedMemory>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct MemoryImportFile {
    format: String,
    format_version: u32,
    memories: Vec<MemoryImportEntry>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct MemoryImportEntry {
    id: i64,
    content: String,
    created_at: i64,
    updated_at: i64,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct MemoryImportResult {
    pub imported: usize,
    pub skipped_duplicates: usize,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct MemorySearchPage {
    pub items: Vec<SavedMemory>,
    pub total: usize,
    pub offset: usize,
    pub limit: usize,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ConversationSummary {
    pub id: i64,
    pub title: String,
    pub created_at: i64,
    pub updated_at: i64,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct StoredMessage {
    pub id: i64,
    pub conversation_id: i64,
    pub role: String,
    pub content: String,
    pub created_at: i64,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ConversationExport {
    id: i64,
    title: String,
    created_at: i64,
    updated_at: i64,
    messages: Vec<StoredMessage>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ConversationExportFile {
    format: &'static str,
    format_version: u32,
    exported_at: i64,
    conversations: Vec<ConversationExport>,
}


#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct ConversationImport {
    id: i64,
    title: String,
    created_at: i64,
    updated_at: i64,
    messages: Vec<StoredMessage>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct ConversationImportFile {
    format: String,
    format_version: u32,
    conversations: Vec<ConversationImport>,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ImportResult {
    pub imported: usize,
    pub skipped_duplicates: usize,
}

#[derive(Clone, Debug, Serialize, serde::Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct DatabaseHealth {
    pub status: String,
    pub schema_version: i64,
    pub detail: String,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct DatabaseBackupVerification {
    pub valid: bool,
    pub schema_version: i64,
    pub file_size_bytes: u64,
    pub conversation_count: u64,
    pub message_count: u64,
    pub saved_memory_count: u64,
    pub awareness_item_count: u64,
    pub awareness_activity_count: u64,
    pub awareness_history_count: u64,
    pub awareness_suppression_count: u64,
    pub awareness_suggestion_count: u64,
    pub app_preference_count: u64,
    pub backup_format_version: Option<i64>,
    pub created_at: Option<i64>,
    pub app_version: Option<String>,
    pub detail: String,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct DatabaseContentInventory {
    pub conversation_count: u64,
    pub message_count: u64,
    pub saved_memory_count: u64,
    pub awareness_item_count: u64,
    pub awareness_activity_count: u64,
    pub awareness_history_count: u64,
    pub awareness_suppression_count: u64,
    pub awareness_suggestion_count: u64,
    pub app_preference_count: u64,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct DatabaseRestorePreview {
    pub backup: DatabaseBackupVerification,
    pub current: DatabaseContentInventory,
}

/// A fully copied and re-verified restore candidate held in private temporary storage.
/// The workspace is deleted when this value is dropped. This candidate is deliberately
/// separate from the live ConversationStore connection; preparing it never mutates user data.
pub(crate) struct VerifiedRestoreCandidate {
    workspace: tempfile::TempDir,
    path: PathBuf,
    pub verification: DatabaseBackupVerification,
}

impl VerifiedRestoreCandidate {
    pub(crate) fn path(&self) -> &Path { &self.path }
}

/// Hashes every application-owned record in a stable table/row order. Backup-container
/// metadata and SQLite's internal/FTS implementation tables are intentionally excluded:
/// they are regenerated or maintained by SQLite, not user application records.
fn database_content_fingerprint(connection: &Connection) -> Result<String, String> {
    const TABLES: &[&str] = &[
        "conversations",
        "conversation_messages",
        "saved_memories",
        "awareness_items",
        "awareness_activity",
        "awareness_history",
        "awareness_suppressions",
        "awareness_suggestions",
        "app_preferences",
    ];
    let mut digest = Sha256::new();
    for table in TABLES {
        digest.update((table.len() as u64).to_le_bytes());
        digest.update(table.as_bytes());
        let sql = format!("SELECT * FROM \"{table}\" ORDER BY rowid");
        let mut statement = connection.prepare(&sql)
            .map_err(|_| "An application database table could not be read for exact restore verification.".to_owned())?;
        let column_count = statement.column_count();
        digest.update((column_count as u64).to_le_bytes());
        let mut rows = statement.query([])
            .map_err(|_| "Application database records could not be read for exact restore verification.".to_owned())?;
        let mut row_count = 0u64;
        while let Some(row) = rows.next()
            .map_err(|_| "Application database records could not be read for exact restore verification.".to_owned())?
        {
            row_count += 1;
            digest.update([0xA5]);
            for index in 0..column_count {
                let value = row.get_ref(index)
                    .map_err(|_| "An application database value could not be read for exact restore verification.".to_owned())?;
                match value {
                    rusqlite::types::ValueRef::Null => digest.update([0]),
                    rusqlite::types::ValueRef::Integer(value) => {
                        digest.update([1]);
                        digest.update(value.to_le_bytes());
                    }
                    rusqlite::types::ValueRef::Real(value) => {
                        digest.update([2]);
                        digest.update(value.to_bits().to_le_bytes());
                    }
                    rusqlite::types::ValueRef::Text(value) => {
                        digest.update([3]);
                        digest.update((value.len() as u64).to_le_bytes());
                        digest.update(value);
                    }
                    rusqlite::types::ValueRef::Blob(value) => {
                        digest.update([4]);
                        digest.update((value.len() as u64).to_le_bytes());
                        digest.update(value);
                    }
                }
            }
        }
        digest.update([0x5A]);
        digest.update(row_count.to_le_bytes());
    }
    Ok(digest.finalize().iter().map(|byte| format!("{byte:02x}")).collect())
}

/// An exclusive reservation of the live database connection for a restore transaction.
pub(crate) struct RestoreDatabaseGuard<'a> {
    connection: std::sync::MutexGuard<'a, Connection>,
}

impl std::fmt::Debug for RestoreDatabaseGuard<'_> {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        formatter.write_str("RestoreDatabaseGuard { connection: <locked> }")
    }
}

impl RestoreDatabaseGuard<'_> {
    /// Creates and verifies a pre-restore snapshot without reacquiring the
    /// connection mutex already held by this guard.
    pub(crate) fn backup_to(&self, backup_path: &Path) -> Result<(), String> {
        ConversationStore::backup_connection_to(&self.connection, backup_path)
    }

    /// Copies an already verified, isolated candidate into this existing live
    /// SQLite connection. The caller must retain the runtime gate and this
    /// database guard for the entire transaction and provide rollback protection.
    pub(crate) fn copy_from_candidate(
        &mut self,
        candidate: &VerifiedRestoreCandidate,
    ) -> Result<(), String> {
        let source = Connection::open_with_flags(
            candidate.path(),
            rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY,
        ).map_err(|_| "The verified restore candidate could not be reopened read-only.".to_owned())?;
        let backup = rusqlite::backup::Backup::new(&source, &mut *self.connection)
            .map_err(|_| "SQLite could not initialise the guarded live-database copy.".to_owned())?;
        backup.run_to_completion(64, Duration::from_millis(20), None)
            .map_err(|_| "SQLite could not complete the guarded live-database copy.".to_owned())?;
        drop(backup);

        // The v2 manifest belongs to the backup container, not the live app
        // database. Leaving it in the live connection makes the next VACUUM
        // snapshot fail when backup_to attempts to write a fresh manifest.
        self.connection.execute_batch("DROP TABLE IF EXISTS midsunday_backup_manifest;")
            .map_err(|_| "The backup-only metadata could not be removed from the guarded live database.".to_owned())?;
        Ok(())
    }

    /// Applies a candidate and verifies it. If copying or verification fails, restores
    /// the verified pre-restore candidate and verifies that rollback before returning.
    /// The caller must retain the runtime gate and this database guard throughout.
    pub(crate) fn copy_from_candidate_with_rollback(
        &mut self,
        candidate: &VerifiedRestoreCandidate,
        rollback_candidate: &VerifiedRestoreCandidate,
        recovery_state: &RecoveryState,
    ) -> Result<(), String> {
        self.copy_from_candidate_with_recovery_lifecycle(
            candidate,
            rollback_candidate,
            |guard, source| guard.copy_from_candidate(source),
            |guard, expected| guard.verify_current_matches(expected),
            || recovery_state.mark_required(),
            || recovery_state.clear_after_verified_restore(),
        )
    }

    /// Executes a restore under a persistent startup block. The marker is
    /// created before the first live-database write and removed only after the
    /// requested candidate or verified rollback candidate is confirmed.
    pub(crate) fn copy_from_candidate_with_recovery_lifecycle<C, V, M, CLEAR>(
        &mut self,
        candidate: &VerifiedRestoreCandidate,
        rollback_candidate: &VerifiedRestoreCandidate,
        mut copy: C,
        mut verify: V,
        mut mark_recovery_required: M,
        mut clear_recovery_required: CLEAR,
    ) -> Result<(), String>
    where
        C: FnMut(&mut Self, &VerifiedRestoreCandidate) -> Result<(), String>,
        V: FnMut(&Self, &VerifiedRestoreCandidate) -> Result<(), String>,
        M: FnMut() -> Result<(), String>,
        CLEAR: FnMut() -> Result<(), String>,
    {
        mark_recovery_required().map_err(|error| format!(
            "Restore was not started because the persistent recovery block could not be saved: {error}"
        ))?;

        // Test-only process interruption after the persistent startup block has
        // been written, but before the first live-database copy begins.
        #[cfg(test)]
        if let Ok(signal_path) = std::env::var("MIDSUNDAY_RESTORE_MARKER_PAUSE_SIGNAL") {
            use std::{fs::OpenOptions, io::Write, thread, time::Duration};
            let mut signal = OpenOptions::new().write(true).create_new(true).open(signal_path)
                .map_err(|error| error.to_string())?;
            signal.write_all(b"recovery marker persisted; live database copy not started")
                .and_then(|_| signal.sync_all()).map_err(|error| error.to_string())?;
            loop { thread::sleep(Duration::from_secs(1)); }
        }

        let restore_result = match copy(self, candidate) {
            Ok(()) => {
                // Test-only interruption after the candidate has been copied
                // into the live SQLite connection, but before verification.
                // The persistent recovery marker must keep fresh startup blocked.
                #[cfg(test)]
                let post_copy_pause = (|| -> Result<(), String> {
                    if let Ok(signal_path) = std::env::var("MIDSUNDAY_RESTORE_COPY_PAUSE_SIGNAL") {
                        use std::{fs::OpenOptions, io::Write, thread, time::Duration};
                        let mut signal = OpenOptions::new().write(true).create_new(true)
                            .open(signal_path).map_err(|error| error.to_string())?;
                        signal.write_all(b"restore candidate copied; verification not started")
                            .and_then(|_| signal.sync_all()).map_err(|error| error.to_string())?;
                        loop { thread::sleep(Duration::from_secs(1)); }
                    }
                    Ok(())
                })();
                #[cfg(test)]
                if let Err(error) = post_copy_pause {
                    Err(error)
                } else {
                    verify(self, candidate)
                }
                #[cfg(not(test))]
                {
                    verify(self, candidate)
                }
            }
            Err(error) => Err(error),
        };
        match restore_result {
            Ok(()) => {
                clear_recovery_required().map_err(|error| format!(
                    "The requested database candidate was verified, but the recovery block could not be safely cleared: {error}"
                ))?;
                Ok(())
            }
            Err(restore_error) => {
                let rollback_result = copy(self, rollback_candidate)
                    .and_then(|_| verify(self, rollback_candidate));
                match rollback_result {
                    Ok(()) => {
                        clear_recovery_required().map_err(|error| format!(
                            "The requested database candidate failed ({restore_error}); the original database was restored and verified, but the recovery block could not be safely cleared: {error}"
                        ))?;
                        Err(format!(
                            "The requested database candidate could not be applied and verified ({restore_error}); the pre-restore database candidate was successfully restored and verified."
                        ))
                    }
                    Err(rollback_error) => Err(format!(
                        "CRITICAL: the requested database candidate could not be applied and verified ({restore_error}), and automatic rollback could not be verified ({rollback_error}). The persistent recovery block remains in place. Keep the encrypted pre-restore safety archive and do not continue using this database; recovery is required."
                    )),
                }
            }
        }
    }

    /// Internal verification seam permits deterministic failure-injection tests.
    pub(crate) fn copy_from_candidate_with_rollback_and_check<F>(
        &mut self,
        candidate: &VerifiedRestoreCandidate,
        rollback_candidate: &VerifiedRestoreCandidate,
        verify: F,
    ) -> Result<(), String>
    where
        F: FnMut(&Self, &VerifiedRestoreCandidate) -> Result<(), String>,
    {
        self.copy_from_candidate_with_operations(
            candidate,
            rollback_candidate,
            |guard, source| guard.copy_from_candidate(source),
            verify,
        )
    }

    /// Internal operation seams permit deterministic failures at each copy and
    /// verification boundary, including the rollback path.
    pub(crate) fn copy_from_candidate_with_operations<C, V>(
        &mut self,
        candidate: &VerifiedRestoreCandidate,
        rollback_candidate: &VerifiedRestoreCandidate,
        copy: C,
        verify: V,
    ) -> Result<(), String>
    where
        C: FnMut(&mut Self, &VerifiedRestoreCandidate) -> Result<(), String>,
        V: FnMut(&Self, &VerifiedRestoreCandidate) -> Result<(), String>,
    {
        self.copy_from_candidate_with_operations_and_recovery(
            candidate,
            rollback_candidate,
            copy,
            verify,
            || Ok(()),
        )
    }

    /// Persists the fail-closed recovery marker before returning a critical
    /// rollback error. Production restore code must supply RecoveryState::mark_required.
    pub(crate) fn copy_from_candidate_with_operations_and_recovery<C, V, R>(
        &mut self,
        candidate: &VerifiedRestoreCandidate,
        rollback_candidate: &VerifiedRestoreCandidate,
        mut copy: C,
        mut verify: V,
        mut mark_recovery_required: R,
    ) -> Result<(), String>
    where
        C: FnMut(&mut Self, &VerifiedRestoreCandidate) -> Result<(), String>,
        V: FnMut(&Self, &VerifiedRestoreCandidate) -> Result<(), String>,
        R: FnMut() -> Result<(), String>,
    {
        let restore_result = copy(self, candidate)
            .and_then(|_| verify(self, candidate));
        match restore_result {
            Ok(()) => Ok(()),
            Err(restore_error) => {
                let rollback_result = copy(self, rollback_candidate)
                    .and_then(|_| verify(self, rollback_candidate));
                match rollback_result {
                    Ok(()) => Err(format!(
                        "The requested database candidate could not be applied and verified ({restore_error}); the pre-restore database candidate was successfully restored and verified."
                    )),
                    Err(rollback_error) => {
                        let marker_result = mark_recovery_required();
                        match marker_result {
                            Ok(()) => Err(format!(
                                "CRITICAL: the requested database candidate could not be applied and verified ({restore_error}), and automatic rollback could not be verified ({rollback_error}). A persistent recovery block was saved before returning. Keep the encrypted pre-restore safety archive and do not continue using this database; recovery is required."
                            )),
                            Err(marker_error) => Err(format!(
                                "CRITICAL: the requested database candidate could not be applied and verified ({restore_error}), automatic rollback could not be verified ({rollback_error}), and the persistent recovery block could not be saved ({marker_error}). Keep the encrypted pre-restore safety archive, stop using this database, and seek manual recovery immediately."
                            )),
                        }
                    }
                }
            }
        }
    }

    /// Creates a private, verified snapshot of the guarded live connection and
    /// compares its schema, aggregate inventory, and exact application-record fingerprint with the candidate.
    /// The snapshot contains no personal content in its returned result.
    pub(crate) fn verify_current_matches(
        &self,
        candidate: &VerifiedRestoreCandidate,
    ) -> Result<(), String> {
        let workspace = tempfile::Builder::new()
            .prefix("midsunday-live-restore-check-")
            .tempdir()
            .map_err(|_| "A private workspace could not be created to verify the restored database.".to_owned())?;
        let snapshot = workspace.path().join("live-check.sqlite3");
        let result = (|| -> Result<(), String> {
            ConversationStore::backup_connection_to(&self.connection, &snapshot)?;
            let actual = ConversationStore::verify_backup_file(&snapshot)?;
            let candidate_connection = Connection::open_with_flags(
                candidate.path(),
                rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY,
            ).map_err(|_| "The verified restore candidate could not be reopened for content comparison.".to_owned())?;
            let snapshot_connection = Connection::open_with_flags(
                &snapshot,
                rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY,
            ).map_err(|_| "The private live-database snapshot could not be reopened for content comparison.".to_owned())?;
            let candidate_fingerprint = database_content_fingerprint(&candidate_connection)?;
            let live_fingerprint = database_content_fingerprint(&snapshot_connection)?;
            let matches = actual.valid
                && actual.schema_version == candidate.verification.schema_version
                && actual.conversation_count == candidate.verification.conversation_count
                && actual.message_count == candidate.verification.message_count
                && actual.saved_memory_count == candidate.verification.saved_memory_count
                && actual.awareness_item_count == candidate.verification.awareness_item_count
                && actual.awareness_activity_count == candidate.verification.awareness_activity_count
                && actual.awareness_history_count == candidate.verification.awareness_history_count
                && actual.awareness_suppression_count == candidate.verification.awareness_suppression_count
                && actual.awareness_suggestion_count == candidate.verification.awareness_suggestion_count
                && actual.app_preference_count == candidate.verification.app_preference_count
                && live_fingerprint == candidate_fingerprint;
            if !matches {
                return Err("The live database did not exactly match the verified restore candidate's application records.".to_owned());
            }
            Ok(())
        })();
        let cleanup = workspace.close();
        match (result, cleanup) {
            (Ok(()), Ok(())) => Ok(()),
            (Err(error), Ok(())) => Err(error),
            (Ok(()), Err(_)) => Err("The restored database passed verification, but its private verification workspace could not be removed.".to_owned()),
            (Err(error), Err(_)) => Err(format!("{error} The private verification workspace could not be removed.")),
        }
    }
}

#[derive(Clone)]
pub struct ConversationStore {
    connection: Arc<Mutex<Connection>>,
}

impl ConversationStore {
    /// Validates a previously created local database backup without modifying it.
    pub fn verify_backup_file(backup_path: &Path) -> Result<DatabaseBackupVerification, String> {
        if !backup_path.extension().and_then(|value| value.to_str()).is_some_and(|value| value.eq_ignore_ascii_case("sqlite3")) {
            return Err("Choose a .sqlite3 database backup file.".to_owned());
        }
        let metadata = std::fs::metadata(backup_path)
            .map_err(|_| "The selected backup file could not be found or accessed.".to_owned())?;
        if !metadata.is_file() || metadata.len() == 0 {
            return Err("The selected backup is not a non-empty regular file.".to_owned());
        }
        let backup = Connection::open_with_flags(backup_path, rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY)
            .map_err(|_| "The selected file could not be opened as a read-only SQLite database.".to_owned())?;
        let integrity: String = backup.query_row("PRAGMA integrity_check(1)", [], |row| row.get(0))
            .map_err(|_| "The selected database could not complete its full integrity check.".to_owned())?;
        if integrity != "ok" {
            return Err("SQLite reported an integrity problem in this backup. Do not restore it.".to_owned());
        }
        let mut foreign_key_statement = backup.prepare("PRAGMA foreign_key_check")
            .map_err(|_| "The backup's relationship integrity could not be checked.".to_owned())?;
        let mut foreign_key_rows = foreign_key_statement.query([])
            .map_err(|_| "The backup's relationship integrity could not be checked.".to_owned())?;
        if foreign_key_rows.next()
            .map_err(|_| "The backup's relationship integrity could not be checked.".to_owned())?
            .is_some()
        {
            return Err("The backup contains broken record relationships. Do not restore this file.".to_owned());
        }
        let schema_version: i64 = backup.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|_| "The selected database schema version could not be read.".to_owned())?;
        if schema_version != 8 {
            return Err(format!("This backup uses database schema version {schema_version}; this app currently expects version 8."));
        }
        const REQUIRED_TABLES: &[&str] = &[
            "conversations", "conversation_messages", "saved_memories", "app_preferences",
            "awareness_items", "awareness_activity", "awareness_history",
            "awareness_suppressions", "awareness_suggestions", "saved_memories_fts",
        ];
        for table in REQUIRED_TABLES {
            let present: i64 = backup.query_row(
                "SELECT COUNT(*) FROM sqlite_master WHERE type IN ('table', 'view') AND name = ?1",
                [table],
                |row| row.get(0),
            ).map_err(|_| "The selected backup's database structure could not be inspected.".to_owned())?;
            if present != 1 {
                return Err("The selected file is missing required midSunday database structures. It is not a supported backup.".to_owned());
            }
        }
        let count_rows = |table: &str| -> Result<u64, String> {
            let sql = match table {
                "conversations" => "SELECT COUNT(*) FROM conversations",
                "conversation_messages" => "SELECT COUNT(*) FROM conversation_messages",
                "saved_memories" => "SELECT COUNT(*) FROM saved_memories",
                "awareness_items" => "SELECT COUNT(*) FROM awareness_items",
                "awareness_activity" => "SELECT COUNT(*) FROM awareness_activity",
                "awareness_history" => "SELECT COUNT(*) FROM awareness_history",
                "awareness_suppressions" => "SELECT COUNT(*) FROM awareness_suppressions",
                "awareness_suggestions" => "SELECT COUNT(*) FROM awareness_suggestions",
                "app_preferences" => "SELECT COUNT(*) FROM app_preferences",
                _ => return Err("Unsupported backup summary field.".to_owned()),
            };
            backup.query_row(sql, [], |row| row.get::<_, i64>(0))
                .map(|count| count.max(0) as u64)
                .map_err(|_| "The backup's safe content summary could not be read.".to_owned())
        };
        let conversation_count = count_rows("conversations")?;
        let message_count = count_rows("conversation_messages")?;
        let saved_memory_count = count_rows("saved_memories")?;
        let awareness_item_count = count_rows("awareness_items")?;
        let awareness_activity_count = count_rows("awareness_activity")?;
        let awareness_history_count = count_rows("awareness_history")?;
        let awareness_suppression_count = count_rows("awareness_suppressions")?;
        let awareness_suggestion_count = count_rows("awareness_suggestions")?;
        let app_preference_count = count_rows("app_preferences")?;

        // Manifest metadata is optional only for older backups created before format v1.
        // If a manifest exists, every field and every recorded aggregate must agree.
        let manifest_object: Option<String> = backup.query_row(
            "SELECT type FROM sqlite_master WHERE name = 'midsunday_backup_manifest'",
            [],
            |row| row.get(0),
        ).optional().map_err(|_| "The backup manifest could not be inspected.".to_owned())?;
        let (backup_format_version, created_at, app_version) = if manifest_object.is_none() {
            (None, None, None)
        } else {
            if manifest_object.as_deref() != Some("table") {
                return Err("The backup manifest is not stored as a regular SQLite table. Do not restore this file.".to_owned());
            }
            let manifest_row_count: i64 = backup.query_row(
                "SELECT COUNT(*) FROM midsunday_backup_manifest",
                [],
                |row| row.get(0),
            ).map_err(|_| "The backup manifest could not be inspected.".to_owned())?;
            if manifest_row_count != 1 {
                return Err("The backup manifest must contain exactly one metadata record. Do not restore this file.".to_owned());
            }
            let format_version: i64 = backup.query_row(
                "SELECT format_version FROM midsunday_backup_manifest WHERE id = 1",
                [],
                |row| row.get(0),
            ).map_err(|_| "The backup manifest is missing or malformed. Do not restore this file.".to_owned())?;
            let (created_at, manifest_schema, app_version, base_counts): (i64, i64, String, (i64, i64, i64, i64)) =
                backup.query_row(
                    "SELECT created_at, schema_version, app_version, conversation_count, message_count, saved_memory_count, awareness_item_count FROM midsunday_backup_manifest WHERE id = 1",
                    [],
                    |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?, (row.get(3)?, row.get(4)?, row.get(5)?, row.get(6)?))),
                ).map_err(|_| "The backup manifest is missing or malformed. Do not restore this file.".to_owned())?;
            if !matches!(format_version, 1 | 2) || created_at <= 0 || manifest_schema != schema_version || app_version.trim().is_empty()
                || base_counts.0 < 0 || base_counts.1 < 0 || base_counts.2 < 0 || base_counts.3 < 0
                || base_counts.0 as u64 != conversation_count || base_counts.1 as u64 != message_count
                || base_counts.2 as u64 != saved_memory_count || base_counts.3 as u64 != awareness_item_count {
                return Err("The backup manifest is unsupported or does not match the verified database contents. Do not restore this file.".to_owned());
            }
            if format_version == 2 {
                let extended: (i64, i64, i64, i64, i64) = backup.query_row(
                    "SELECT awareness_activity_count, awareness_history_count, awareness_suppression_count, awareness_suggestion_count, app_preference_count FROM midsunday_backup_manifest WHERE id = 1",
                    [],
                    |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?, row.get(3)?, row.get(4)?)),
                ).map_err(|_| "The version 2 backup manifest is incomplete. Do not restore this file.".to_owned())?;
                if extended.0 < 0 || extended.1 < 0 || extended.2 < 0 || extended.3 < 0 || extended.4 < 0
                    || extended.0 as u64 != awareness_activity_count
                    || extended.1 as u64 != awareness_history_count
                    || extended.2 as u64 != awareness_suppression_count
                    || extended.3 as u64 != awareness_suggestion_count
                    || extended.4 as u64 != app_preference_count {
                    return Err("The version 2 backup inventory does not match the verified database contents. Do not restore this file.".to_owned());
                }
            }
            (Some(format_version), Some(created_at), Some(app_version))
        };

        Ok(DatabaseBackupVerification {
            valid: true,
            schema_version,
            file_size_bytes: metadata.len(),
            conversation_count,
            message_count,
            saved_memory_count,
            awareness_item_count,
            awareness_activity_count,
            awareness_history_count,
            awareness_suppression_count,
            awareness_suggestion_count,
            app_preference_count,
            backup_format_version,
            created_at,
            app_version,
            detail: "Full SQLite integrity, foreign-key relationships, required midSunday structures, and available backup metadata passed read-only verification.".to_owned(),
        })
    }

    /// Copies a previously verified backup into an isolated temporary SQLite database
    /// using SQLite's online-backup API, then performs the complete verifier against the
    /// copied candidate and compares every aggregate/manifest field. The returned object
    /// owns the private workspace. It must never be treated as the live database.
    pub(crate) fn prepare_verified_restore_candidate(backup_path: &Path) -> Result<VerifiedRestoreCandidate, String> {
        let expected = Self::verify_backup_file(backup_path)?;
        if !expected.valid || expected.backup_format_version != Some(2) {
            return Err("The selected backup is not a supported, verified v2 midSunday archive.".to_owned());
        }
        let workspace = tempfile::Builder::new().prefix("midsunday-restore-candidate-").tempdir()
            .map_err(|_| "A private temporary restore-candidate workspace could not be created.".to_owned())?;
        let candidate_path = workspace.path().join("candidate.sqlite3");
        let copy_result = (|| -> Result<(), String> {
            let source = Connection::open_with_flags(backup_path, rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY)
                .map_err(|_| "The verified backup could not be reopened for safe candidate preparation.".to_owned())?;
            let mut destination = Connection::open(&candidate_path)
                .map_err(|_| "A temporary restore candidate database could not be created.".to_owned())?;
            let backup = rusqlite::backup::Backup::new(&source, &mut destination)
                .map_err(|_| "SQLite could not initialise the isolated restore-candidate copy.".to_owned())?;
            backup.run_to_completion(64, Duration::from_millis(20), None)
                .map_err(|_| "SQLite could not complete the isolated restore-candidate copy.".to_owned())?;
            drop(backup);
            drop(destination);
            drop(source);
            Ok(())
        })();
        if let Err(error) = copy_result {
            return match workspace.close() {
                Ok(()) => Err(error),
                Err(_) => Err(format!("{error} The temporary candidate workspace could not be removed; check the temporary folder and keep this device private.")),
            };
        }
        let copied = match Self::verify_backup_file(&candidate_path) {
            Ok(value) => value,
            Err(error) => {
                return match workspace.close() {
                    Ok(()) => Err(format!("The copied restore candidate failed verification: {error}")),
                    Err(_) => Err(format!("The copied restore candidate failed verification: {error} The temporary workspace could not be removed; check the temporary folder and keep this device private.")),
                };
            }
        };
        let same_inventory = copied.schema_version == expected.schema_version
            && copied.conversation_count == expected.conversation_count
            && copied.message_count == expected.message_count
            && copied.saved_memory_count == expected.saved_memory_count
            && copied.awareness_item_count == expected.awareness_item_count
            && copied.awareness_activity_count == expected.awareness_activity_count
            && copied.awareness_history_count == expected.awareness_history_count
            && copied.awareness_suppression_count == expected.awareness_suppression_count
            && copied.awareness_suggestion_count == expected.awareness_suggestion_count
            && copied.app_preference_count == expected.app_preference_count
            && copied.backup_format_version == expected.backup_format_version
            && copied.created_at == expected.created_at
            && copied.app_version == expected.app_version;
        if !copied.valid || !same_inventory {
            return match workspace.close() {
                Ok(()) => Err("The isolated restore candidate did not preserve the verified schema, manifest, and aggregate inventory.".to_owned()),
                Err(_) => Err("The isolated restore candidate did not preserve the verified inventory, and its temporary workspace could not be removed.".to_owned()),
            };
        }
        Ok(VerifiedRestoreCandidate { workspace, path: candidate_path, verification: copied })
    }

    pub fn open(path: &Path) -> Result<Self, String> {
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent).map_err(|error| format!("Could not create local data directory: {error}"))?;
        }
        let connection = Connection::open(path).map_err(|error| format!("Could not open local conversation database: {error}"))?;
        Self::from_connection(connection)
    }

    fn from_connection(connection: Connection) -> Result<Self, String> {
        connection.execute_batch("PRAGMA foreign_keys = ON;")
            .map_err(|error| format!("Could not enable local database constraints: {error}"))?;
        let schema_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|error| format!("Could not read local database version: {error}"))?;
        if schema_version > 8 {
            return Err(format!("This midSunday database uses a newer schema version ({schema_version}) than this app supports."));
        }
        if schema_version == 0 {
            let transaction = connection.unchecked_transaction()
                .map_err(|error| format!("Could not prepare local database migration: {error}"))?;
            transaction.execute_batch(
                "CREATE TABLE IF NOT EXISTS conversations (
                   id INTEGER PRIMARY KEY AUTOINCREMENT,
                   title TEXT NOT NULL,
                   created_at INTEGER NOT NULL,
                   updated_at INTEGER NOT NULL
                 );
                 CREATE TABLE IF NOT EXISTS conversation_messages (
                   id INTEGER PRIMARY KEY AUTOINCREMENT,
                   conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,
                   role TEXT NOT NULL CHECK(role IN ('user', 'assistant')),
                   content TEXT NOT NULL,
                   created_at INTEGER NOT NULL
                 );
                 CREATE INDEX IF NOT EXISTS idx_conversation_messages_order
                   ON conversation_messages(conversation_id, id);
                 CREATE INDEX IF NOT EXISTS idx_conversations_updated
                   ON conversations(updated_at DESC);
                 PRAGMA user_version = 1;"
            ).map_err(|error| format!("Could not apply local database migration 1: {error}"))?;
            transaction.commit().map_err(|error| format!("Could not finish local database migration: {error}"))?;
        }
        let current_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|error| format!("Could not recheck local database version: {error}"))?;
        if current_version == 1 {
            let transaction = connection.unchecked_transaction()
                .map_err(|error| format!("Could not prepare local memory migration: {error}"))?;
            transaction.execute_batch(
                "CREATE TABLE IF NOT EXISTS saved_memories (
                   id INTEGER PRIMARY KEY AUTOINCREMENT,
                   content TEXT NOT NULL,
                   created_at INTEGER NOT NULL,
                   updated_at INTEGER NOT NULL
                 );
                 CREATE INDEX IF NOT EXISTS idx_saved_memories_updated
                   ON saved_memories(updated_at DESC, id DESC);
                 CREATE TABLE IF NOT EXISTS app_preferences (
                   key TEXT PRIMARY KEY,
                   value TEXT NOT NULL
                 );
                 INSERT OR IGNORE INTO app_preferences(key, value) VALUES('memory_enabled', 'false');
                 PRAGMA user_version = 2;"
            ).map_err(|error| format!("Could not apply local memory migration: {error}"))?;
            transaction.commit().map_err(|error| format!("Could not finish local memory migration: {error}"))?;
        }
        let current_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|error| format!("Could not recheck local database version: {error}"))?;
        if current_version == 2 {
            let transaction = connection.unchecked_transaction()
                .map_err(|error| format!("Could not prepare local Awareness migration: {error}"))?;
            transaction.execute_batch(
                "CREATE TABLE IF NOT EXISTS awareness_items (
                   id INTEGER PRIMARY KEY AUTOINCREMENT,
                   content TEXT NOT NULL,
                   category TEXT NOT NULL,
                   source_type TEXT NOT NULL CHECK(source_type IN ('conversation', 'in_app_search', 'user_entered')),
                   knowledge_type TEXT NOT NULL CHECK(knowledge_type IN ('observed', 'inferred')),
                   confidence REAL NOT NULL CHECK(confidence >= 0.0 AND confidence <= 1.0),
                   source_record_id INTEGER,
                   created_at INTEGER NOT NULL,
                   updated_at INTEGER NOT NULL
                 );
                 CREATE INDEX IF NOT EXISTS idx_awareness_items_updated
                   ON awareness_items(updated_at DESC, id DESC);
                 CREATE TABLE IF NOT EXISTS awareness_activity (
                   id INTEGER PRIMARY KEY AUTOINCREMENT,
                   source_type TEXT NOT NULL CHECK(source_type IN ('conversation', 'in_app_search')),
                   source_record_id INTEGER,
                   activity_type TEXT NOT NULL CHECK(activity_type IN ('observed', 'learned', 'excluded', 'blocked')),
                   awareness_item_id INTEGER REFERENCES awareness_items(id) ON DELETE SET NULL,
                   occurred_at INTEGER NOT NULL
                 );
                 CREATE INDEX IF NOT EXISTS idx_awareness_activity_time
                   ON awareness_activity(occurred_at DESC, id DESC);
                 INSERT OR IGNORE INTO app_preferences(key, value)
                   VALUES('awareness_settings', '{\"enabled\":false,\"learnConversations\":false,\"learnSearches\":false}');
                 PRAGMA user_version = 3;"
            ).map_err(|error| format!("Could not apply local Awareness migration: {error}"))?;
            transaction.commit().map_err(|error| format!("Could not finish local Awareness migration: {error}"))?;
        }
        let current_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|error| format!("Could not recheck local database version: {error}"))?;
        if current_version == 3 {
            let transaction = connection.unchecked_transaction()
                .map_err(|error| format!("Could not prepare Awareness history migration: {error}"))?;
            transaction.execute_batch(
                "CREATE TABLE IF NOT EXISTS awareness_history (
                   id INTEGER PRIMARY KEY AUTOINCREMENT,
                   event_type TEXT NOT NULL CHECK(event_type IN ('added', 'updated', 'deleted', 'cleared', 'exported')),
                   awareness_item_id INTEGER,
                   category TEXT,
                   occurred_at INTEGER NOT NULL
                 );
                 CREATE INDEX IF NOT EXISTS idx_awareness_history_time
                   ON awareness_history(occurred_at DESC, id DESC);
                 PRAGMA user_version = 4;"
            ).map_err(|error| format!("Could not apply Awareness history migration: {error}"))?;
            transaction.commit().map_err(|error| format!("Could not finish Awareness history migration: {error}"))?;
        }
        let current_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|error| format!("Could not recheck local database version: {error}"))?;
        if current_version == 4 {
            let transaction = connection.unchecked_transaction()
                .map_err(|error| format!("Could not prepare Awareness suppression migration: {error}"))?;
            transaction.execute_batch(
                "CREATE TABLE IF NOT EXISTS awareness_suppressions (
                   content_hash TEXT PRIMARY KEY CHECK(length(content_hash) = 64),
                   category TEXT,
                   source_type TEXT NOT NULL,
                   created_at INTEGER NOT NULL
                 );
                 CREATE INDEX IF NOT EXISTS idx_awareness_suppressions_time
                   ON awareness_suppressions(created_at DESC);
                 PRAGMA user_version = 5;"
            ).map_err(|error| format!("Could not apply Awareness suppression migration: {error}"))?;
            transaction.commit().map_err(|error| format!("Could not finish Awareness suppression migration: {error}"))?;
        }
        let current_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|error| format!("Could not recheck local database version: {error}"))?;
        if current_version == 5 {
            let transaction = connection.unchecked_transaction()
                .map_err(|error| format!("Could not prepare Awareness review-queue migration: {error}"))?;
            transaction.execute_batch(
                "CREATE TABLE IF NOT EXISTS awareness_suggestions (
                   id INTEGER PRIMARY KEY AUTOINCREMENT,
                   content TEXT NOT NULL,
                   category TEXT NOT NULL,
                   source_type TEXT NOT NULL CHECK(source_type IN ('conversation', 'in_app_search')),
                   knowledge_type TEXT NOT NULL CHECK(knowledge_type IN ('observed', 'inferred')),
                   confidence REAL NOT NULL CHECK(confidence >= 0.0 AND confidence <= 1.0),
                   source_record_id INTEGER,
                   created_at INTEGER NOT NULL
                 );
                 CREATE INDEX IF NOT EXISTS idx_awareness_suggestions_time
                   ON awareness_suggestions(created_at DESC, id DESC);
                 PRAGMA user_version = 6;"
            ).map_err(|error| format!("Could not apply Awareness review-queue migration: {error}"))?;
            transaction.commit().map_err(|error| format!("Could not finish Awareness review-queue migration: {error}"))?;
        }
        let current_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|error| format!("Could not recheck local database version: {error}"))?;
        if current_version == 6 {
            let transaction = connection.unchecked_transaction()
                .map_err(|error| format!("Could not prepare Awareness provenance-index migration: {error}"))?;
            transaction.execute_batch(
                "CREATE INDEX IF NOT EXISTS idx_awareness_items_source
                   ON awareness_items(source_type, source_record_id);
                 CREATE INDEX IF NOT EXISTS idx_awareness_suggestions_source
                   ON awareness_suggestions(source_type, source_record_id);
                 PRAGMA user_version = 7;"
            ).map_err(|error| format!("Could not apply Awareness provenance-index migration: {error}"))?;
            transaction.commit().map_err(|error| format!("Could not finish Awareness provenance-index migration: {error}"))?;
        }
        let current_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|error| format!("Could not recheck local search-index version: {error}"))?;
        if current_version == 7 {
            let transaction = connection.unchecked_transaction()
                .map_err(|error| format!("Could not prepare saved-memory search migration: {error}"))?;
            transaction.execute_batch(
                "CREATE VIRTUAL TABLE IF NOT EXISTS saved_memories_fts
                   USING fts5(content, content='saved_memories', content_rowid='id');
                 CREATE TRIGGER IF NOT EXISTS saved_memories_fts_insert
                   AFTER INSERT ON saved_memories BEGIN
                     INSERT INTO saved_memories_fts(rowid, content) VALUES (new.id, new.content);
                   END;
                 CREATE TRIGGER IF NOT EXISTS saved_memories_fts_delete
                   AFTER DELETE ON saved_memories BEGIN
                     INSERT INTO saved_memories_fts(saved_memories_fts, rowid, content)
                     VALUES ('delete', old.id, old.content);
                   END;
                 CREATE TRIGGER IF NOT EXISTS saved_memories_fts_update
                   AFTER UPDATE OF content ON saved_memories BEGIN
                     INSERT INTO saved_memories_fts(saved_memories_fts, rowid, content)
                     VALUES ('delete', old.id, old.content);
                     INSERT INTO saved_memories_fts(rowid, content) VALUES (new.id, new.content);
                   END;
                 INSERT INTO saved_memories_fts(saved_memories_fts) VALUES ('rebuild');
                 PRAGMA user_version = 8;"
            ).map_err(|error| format!("Could not create saved-memory search index: {error}"))?;
            transaction.commit().map_err(|error| format!("Could not finish saved-memory search migration: {error}"))?;
        }
        Ok(Self { connection: Arc::new(Mutex::new(connection)) })
    }

    /// Performs a read-only SQLite integrity check and reports only schema metadata.
    /// No conversation, memory, or Awareness content is read or returned.
    pub fn health_check(&self) -> Result<DatabaseHealth, String> {
        let connection = self.lock()?;
        let schema_version: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
            .map_err(|_| "Could not read the local database schema version.".to_owned())?;
        let result: String = connection.query_row("PRAGMA quick_check(1)", [], |row| row.get(0))
            .map_err(|_| "The local database integrity check could not complete.".to_owned())?;
        let healthy = result == "ok";
        Ok(DatabaseHealth {
            status: if healthy { "healthy" } else { "warning" }.to_owned(),
            schema_version,
            detail: if healthy {
                "SQLite quick_check completed successfully.".to_owned()
            } else {
                "SQLite reported an integrity issue. Avoid deleting or replacing this database; make a safe backup before attempting recovery.".to_owned()
            },
        })
    }

    /// Creates a consistent, verified SQLite snapshot at a user-selected local path.
    /// The connection mutex prevents concurrent writes; VACUUM INTO includes committed WAL content.
    pub fn backup_to(&self, backup_path: &Path) -> Result<(), String> {
        let connection = self.lock()?;
        Self::backup_connection_to(&connection, backup_path)
    }

    fn backup_connection_to(connection: &Connection, backup_path: &Path) -> Result<(), String> {
        if !backup_path.extension().and_then(|value| value.to_str()).is_some_and(|value| value.eq_ignore_ascii_case("sqlite3")) {
            return Err("Choose a .sqlite3 file for the local database backup.".to_owned());
        }
        let backup_path_text = backup_path.to_str()
            .ok_or_else(|| "The selected backup location is not supported.".to_owned())?;
        let parent = backup_path.parent().filter(|path| !path.as_os_str().is_empty()).unwrap_or_else(|| Path::new("."));
        let file_name = backup_path.file_name().and_then(|value| value.to_str())
            .ok_or_else(|| "The selected backup filename is not supported.".to_owned())?;

        // Reserve a unique temporary name, then let SQLite create its snapshot there.
        // Publishing with hard_link is an atomic no-clobber operation on the same volume.
        use std::sync::atomic::{AtomicU64, Ordering};
        static NEXT_TEMP: AtomicU64 = AtomicU64::new(1);
        let mut temporary_path = None;
        for _ in 0..32 {
            let sequence = NEXT_TEMP.fetch_add(1, Ordering::Relaxed);
            let candidate = parent.join(format!(
                ".{file_name}.{}.{}.tmp.sqlite3",
                std::process::id(),
                sequence
            ));
            match std::fs::OpenOptions::new().write(true).create_new(true).open(&candidate) {
                Ok(file) => {
                    drop(file);
                    std::fs::remove_file(&candidate)
                        .map_err(|_| "Could not prepare a private temporary backup file in the selected folder.".to_owned())?;
                    temporary_path = Some(candidate);
                    break;
                }
                Err(error) if error.kind() == std::io::ErrorKind::AlreadyExists => continue,
                Err(_) => return Err("Could not prepare a temporary backup in the selected folder. Check folder permissions and available disk space.".to_owned()),
            }
        }
        let temporary_path = temporary_path
            .ok_or_else(|| "Could not reserve a unique temporary backup filename. Try again.".to_owned())?;
        let temporary_path_text = temporary_path.to_str()
            .ok_or_else(|| "The temporary backup location is not supported.".to_owned())?;

        let creation = (|| -> Result<(), String> {
            let source_schema: i64 = connection.pragma_query_value(None, "user_version", |row| row.get(0))
                .map_err(|_| "The local database version could not be checked before backup.".to_owned())?;
            connection.execute("VACUUM INTO ?1", [temporary_path_text])
                .map_err(|_| "Could not create the local database backup. Check the selected location and available disk space.".to_owned())?;

            // Add a compact, versioned manifest to the snapshot itself. It contains only
            // compatibility metadata and aggregate counts, never personal text or paths.
            let backup_writer = Connection::open(&temporary_path)
                .map_err(|_| "The temporary backup could not be opened to add its metadata.".to_owned())?;
            let count_rows = |table: &str| -> Result<i64, String> {
                let sql = match table {
                    "conversations" => "SELECT COUNT(*) FROM conversations",
                    "conversation_messages" => "SELECT COUNT(*) FROM conversation_messages",
                    "saved_memories" => "SELECT COUNT(*) FROM saved_memories",
                    "awareness_items" => "SELECT COUNT(*) FROM awareness_items",
                    "awareness_activity" => "SELECT COUNT(*) FROM awareness_activity",
                    "awareness_history" => "SELECT COUNT(*) FROM awareness_history",
                    "awareness_suppressions" => "SELECT COUNT(*) FROM awareness_suppressions",
                    "awareness_suggestions" => "SELECT COUNT(*) FROM awareness_suggestions",
                    "app_preferences" => "SELECT COUNT(*) FROM app_preferences",
                    _ => return Err("Unsupported backup manifest count.".to_owned()),
                };
                backup_writer.query_row(sql, [], |row| row.get::<_, i64>(0))
                    .map_err(|_| "The temporary backup contents could not be summarised safely.".to_owned())
            };
            let counts = (
                count_rows("conversations")?,
                count_rows("conversation_messages")?,
                count_rows("saved_memories")?,
                count_rows("awareness_items")?,
            );
            let created_at = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_secs() as i64;
            backup_writer.execute_batch(
                "CREATE TABLE midsunday_backup_manifest (
                    id INTEGER PRIMARY KEY CHECK(id = 1),
                    format_version INTEGER NOT NULL,
                    created_at INTEGER NOT NULL,
                    schema_version INTEGER NOT NULL,
                    app_version TEXT NOT NULL,
                    conversation_count INTEGER NOT NULL,
                    message_count INTEGER NOT NULL,
                    saved_memory_count INTEGER NOT NULL,
                    awareness_item_count INTEGER NOT NULL,
                    awareness_activity_count INTEGER NOT NULL,
                    awareness_history_count INTEGER NOT NULL,
                    awareness_suppression_count INTEGER NOT NULL,
                    awareness_suggestion_count INTEGER NOT NULL,
                    app_preference_count INTEGER NOT NULL
                );"
            ).map_err(|_| "The backup metadata table could not be created.".to_owned())?;
            backup_writer.execute(
                "INSERT INTO midsunday_backup_manifest (id, format_version, created_at, schema_version, app_version, conversation_count, message_count, saved_memory_count, awareness_item_count, awareness_activity_count, awareness_history_count, awareness_suppression_count, awareness_suggestion_count, app_preference_count) VALUES (1, 2, ?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12)",
                params![created_at, source_schema, env!("CARGO_PKG_VERSION"), counts.0, counts.1, counts.2, counts.3, count_rows("awareness_activity")?, count_rows("awareness_history")?, count_rows("awareness_suppressions")?, count_rows("awareness_suggestions")?, count_rows("app_preferences")?],
            ).map_err(|_| "The backup metadata could not be saved.".to_owned())?;
            drop(backup_writer);

            let verification = Self::verify_backup_file(&temporary_path)?;
            if !verification.valid || verification.schema_version != source_schema || verification.backup_format_version != Some(2) {
                return Err("The new backup did not pass integrity, schema, and manifest verification.".to_owned());
            }

            std::fs::hard_link(&temporary_path, backup_path).map_err(|error| {
                if error.kind() == std::io::ErrorKind::AlreadyExists {
                    "A file already exists at that location. Choose a new filename; existing files are never overwritten.".to_owned()
                } else {
                    "The verified backup could not be safely published at the selected location. Check folder permissions and try again.".to_owned()
                }
            })?;
            Ok(())
        })();

        let cleanup_result = std::fs::remove_file(&temporary_path);
        if let Err(error) = creation {
            let _ = cleanup_result;
            return Err(error);
        }
        if cleanup_result.is_err() {
            // The published backup is complete and verified; a leftover hidden temporary
            // hard-link is harmless, but report it so the user can clean up the extra file.
            return Err(format!("The verified backup was saved, but a temporary file could not be cleaned up in the selected folder ({backup_path_text})."));
        }
        Ok(())
    }

    /// Acquires the database connection exclusively for a future restore transaction.
    ///
    /// This is deliberately non-blocking. A restore must fail fast if a normal
    /// database operation is already in progress, and the returned guard must
    /// remain alive for the entire critical section. Holding this guard prevents
    /// every normal ConversationStore method from acquiring the connection.
    pub(crate) fn try_acquire_restore_lock(&self) -> Result<RestoreDatabaseGuard<'_>, String> {
        let connection = self.connection.try_lock().map_err(|error| match error {
            std::sync::TryLockError::WouldBlock =>
                "The local database is busy. Wait for the current operation to finish before attempting a restore.".to_owned(),
            std::sync::TryLockError::Poisoned(_) =>
                "The local database lock is unavailable. Restart midSunday before attempting a restore.".to_owned(),
        })?;
        Ok(RestoreDatabaseGuard { connection })
    }

    fn lock(&self) -> Result<std::sync::MutexGuard<'_, Connection>, String> {
        self.connection.lock().map_err(|_| "Local conversation database is unavailable.".to_owned())
    }

    /// Reads aggregate counts only; no personal content or identifiers are returned.
    pub fn content_inventory(&self) -> Result<DatabaseContentInventory, String> {
        let connection = self.lock()?;
        let count = |sql: &str| -> Result<u64, String> {
            connection.query_row(sql, [], |row| row.get::<_, i64>(0))
                .map(|value| value.max(0) as u64)
                .map_err(|_| "The current database inventory could not be read safely.".to_owned())
        };
        Ok(DatabaseContentInventory {
            conversation_count: count("SELECT COUNT(*) FROM conversations")?,
            message_count: count("SELECT COUNT(*) FROM conversation_messages")?,
            saved_memory_count: count("SELECT COUNT(*) FROM saved_memories")?,
            awareness_item_count: count("SELECT COUNT(*) FROM awareness_items")?,
            awareness_activity_count: count("SELECT COUNT(*) FROM awareness_activity")?,
            awareness_history_count: count("SELECT COUNT(*) FROM awareness_history")?,
            awareness_suppression_count: count("SELECT COUNT(*) FROM awareness_suppressions")?,
            awareness_suggestion_count: count("SELECT COUNT(*) FROM awareness_suggestions")?,
            app_preference_count: count("SELECT COUNT(*) FROM app_preferences")?,
        })
    }

    pub fn get_awareness_settings(&self) -> Result<AwarenessSettings, String> {
        let connection = self.lock()?;
        let value: Option<String> = connection.query_row(
            "SELECT value FROM app_preferences WHERE key = 'awareness_settings'", [], |row| row.get(0)
        ).optional().map_err(|error| format!("Could not read Awareness settings: {error}"))?;
        match value {
            Some(json) => serde_json::from_str(&json)
                .map_err(|error| format!("Could not decode Awareness settings: {error}")),
            None => Ok(AwarenessSettings::default()),
        }
    }

    pub fn save_awareness_settings(&self, mut settings: AwarenessSettings) -> Result<AwarenessSettings, String> {
        let mut categories = Vec::with_capacity(settings.excluded_categories.len());
        for category in settings.excluded_categories.iter() {
            let cleaned = clean_awareness_category(category)?;
            if !categories.contains(&cleaned) { categories.push(cleaned); }
        }
        categories.sort();
        settings.excluded_categories = categories;
        let json = serde_json::to_string(&settings)
            .map_err(|error| format!("Could not encode Awareness settings: {error}"))?;
        let connection = self.lock()?;
        connection.execute(
            "INSERT INTO app_preferences(key, value) VALUES('awareness_settings', ?1)
             ON CONFLICT(key) DO UPDATE SET value = excluded.value",
            params![json],
        ).map_err(|error| format!("Could not save Awareness settings: {error}"))?;
        Ok(settings)
    }

    /// Store one candidate from an explicitly enabled in-app source. This is a
    /// guarded ingestion boundary for future extractors; it does not itself read
    /// conversations or run automatic extraction.
    pub fn record_learned_awareness_item(
        &self,
        content: &str,
        category: &str,
        source_type: &str,
        source_record_id: Option<i64>,
        knowledge_type: &str,
        confidence: f64,
    ) -> Result<Option<AwarenessItem>, String> {
        let content = clean_awareness_content(content)?;
        let category = clean_awareness_category(category)?;
        if source_type != "conversation" && source_type != "in_app_search" {
            return Err("Automatic Awareness can only use approved in-app sources.".to_owned());
        }
        if knowledge_type != "observed" && knowledge_type != "inferred" {
            return Err("Awareness knowledge type must be observed or inferred.".to_owned());
        }
        if !confidence.is_finite() || !(0.0..=1.0).contains(&confidence) {
            return Err("Awareness confidence must be between 0 and 1.".to_owned());
        }
        if source_record_id.is_some_and(|id| id <= 0) {
            return Err("Invalid Awareness source record identifier.".to_owned());
        }

        let settings = self.get_awareness_settings()?;
        let source_enabled = match source_type {
            "conversation" => settings.learn_conversations,
            "in_app_search" => settings.learn_searches,
            _ => false,
        };
        if !settings.enabled || !source_enabled || settings.excluded_categories.contains(&category) {
            return Ok(None);
        }

        let connection = self.lock()?;
        let transaction = connection.unchecked_transaction().map_err(|error| format!("Could not prepare Awareness learning: {error}"))?;
        validate_awareness_source(&transaction, source_type, source_record_id)?;
        let fingerprint = awareness_content_fingerprint(&content);
        let suppressed: bool = transaction.query_row(
            "SELECT EXISTS(SELECT 1 FROM awareness_suppressions WHERE content_hash = ?1)",
            params![fingerprint], |row| row.get(0),
        ).map_err(|error| format!("Could not check Awareness exclusion: {error}"))?;
        if suppressed { return Ok(None); }

        let now = unix_time();
        transaction.execute(
            "INSERT INTO awareness_items(content, category, source_type, knowledge_type, confidence, source_record_id, created_at, updated_at)
             VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?7)",
            params![content, category, source_type, knowledge_type, confidence, source_record_id, now],
        ).map_err(|error| format!("Could not save learned Awareness item: {error}"))?;
        let id = transaction.last_insert_rowid();
        Self::record_awareness_history(&transaction, "added", Some(id), Some(&category))?;
        Self::record_awareness_activity(&transaction, source_type, source_record_id, "learned", Some(id))?;
        transaction.commit().map_err(|error| format!("Could not commit learned Awareness item: {error}"))?;
        Ok(Some(AwarenessItem {
            id, content, category, source_type: source_type.to_owned(),
            knowledge_type: knowledge_type.to_owned(), confidence, source_record_id,
            created_at: now, updated_at: now,
        }))
    }

    /// Store a screened candidate for explicit user review. Candidates are never
    /// promoted to permanent Awareness without a separate approval action.
    pub fn create_awareness_suggestion(
        &self, content: &str, category: &str, source_type: &str,
        source_record_id: Option<i64>, knowledge_type: &str, confidence: f64,
    ) -> Result<Option<AwarenessSuggestion>, String> {
        let content = clean_awareness_content(content)?;
        let category = clean_awareness_category(category)?;
        if source_type != "conversation" && source_type != "in_app_search" {
            return Err("Awareness suggestions can only use approved in-app sources.".to_owned());
        }
        if knowledge_type != "observed" && knowledge_type != "inferred" {
            return Err("Awareness knowledge type must be observed or inferred.".to_owned());
        }
        if !confidence.is_finite() || !(0.0..=1.0).contains(&confidence) {
            return Err("Awareness confidence must be between 0 and 1.".to_owned());
        }
        if source_record_id.is_some_and(|id| id <= 0) {
            return Err("Invalid Awareness source record identifier.".to_owned());
        }
        let settings = self.get_awareness_settings()?;
        let source_enabled = match source_type {
            "conversation" => settings.learn_conversations,
            "in_app_search" => settings.learn_searches,
            _ => false,
        };
        if !settings.enabled || !source_enabled || settings.excluded_categories.contains(&category) {
            return Ok(None);
        }
        let mut connection = self.lock()?;
        let transaction = connection.transaction().map_err(|error| format!("Could not prepare Awareness suggestion: {error}"))?;
        validate_awareness_source(&transaction, source_type, source_record_id)?;
        let fingerprint = awareness_content_fingerprint(&content);
        let suppressed: bool = transaction.query_row(
            "SELECT EXISTS(SELECT 1 FROM awareness_suppressions WHERE content_hash = ?1)",
            params![fingerprint], |row| row.get(0),
        ).map_err(|error| format!("Could not check Awareness exclusion: {error}"))?;
        if suppressed { return Ok(None); }
        let already_present: bool = transaction.query_row(
            "SELECT EXISTS(SELECT 1 FROM awareness_suggestions WHERE content = ?1 AND category = ?2)
                OR EXISTS(SELECT 1 FROM awareness_items WHERE content = ?1 AND category = ?2)",
            params![content, category], |row| row.get(0),
        ).map_err(|error| format!("Could not check for duplicate Awareness suggestions: {error}"))?;
        if already_present { return Ok(None); }
        let now = unix_time();
        transaction.execute(
            "INSERT INTO awareness_suggestions(content, category, source_type, knowledge_type, confidence, source_record_id, created_at)
             VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7)",
            params![content, category, source_type, knowledge_type, confidence, source_record_id, now],
        ).map_err(|error| format!("Could not save Awareness suggestion: {error}"))?;
        let suggestion_id = transaction.last_insert_rowid();
        Self::record_awareness_activity(&transaction, source_type, source_record_id, "observed", None)?;
        transaction.commit().map_err(|error| format!("Could not commit Awareness suggestion: {error}"))?;
        Ok(Some(AwarenessSuggestion {
            id: suggestion_id, content, category,
            source_type: source_type.to_owned(), knowledge_type: knowledge_type.to_owned(),
            confidence, source_record_id, created_at: now,
        }))
    }

    pub fn list_awareness_suggestions(&self) -> Result<Vec<AwarenessSuggestion>, String> {
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT id, content, category, source_type, knowledge_type, confidence, source_record_id, created_at
             FROM awareness_suggestions ORDER BY created_at DESC, id DESC"
        ).map_err(|error| format!("Could not read Awareness suggestions: {error}"))?;
        let rows = statement.query_map([], |row| Ok(AwarenessSuggestion {
            id: row.get(0)?, content: row.get(1)?, category: row.get(2)?,
            source_type: row.get(3)?, knowledge_type: row.get(4)?, confidence: row.get(5)?,
            source_record_id: row.get(6)?, created_at: row.get(7)?,
        })).map_err(|error| error.to_string())?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())
    }

    pub fn approve_awareness_suggestion(&self, id: i64) -> Result<AwarenessItem, String> {
        if id <= 0 { return Err("Invalid Awareness suggestion identifier.".to_owned()); }
        let settings = self.get_awareness_settings()?;
        let mut connection = self.lock()?;
        let transaction = connection.transaction().map_err(|error| format!("Could not begin Awareness approval: {error}"))?;
        let suggestion = transaction.query_row(
            "SELECT content, category, source_type, knowledge_type, confidence, source_record_id
             FROM awareness_suggestions WHERE id = ?1",
            params![id],
            |row| Ok((
                row.get::<_, String>(0)?, row.get::<_, String>(1)?, row.get::<_, String>(2)?,
                row.get::<_, String>(3)?, row.get::<_, f64>(4)?, row.get::<_, Option<i64>>(5)?,
            )),
        ).optional().map_err(|error| format!("Could not read Awareness suggestion: {error}"))?
         .ok_or_else(|| "This Awareness suggestion no longer exists.".to_owned())?;
        let source_enabled = match suggestion.2.as_str() {
            "conversation" => settings.learn_conversations,
            "in_app_search" => settings.learn_searches,
            _ => false,
        };
        if !settings.enabled || !source_enabled || settings.excluded_categories.contains(&suggestion.1) {
            return Err("Awareness is paused or this suggestion is excluded. It remains in review.".to_owned());
        }
        validate_awareness_source(&transaction, &suggestion.2, suggestion.5)?;
        let fingerprint = awareness_content_fingerprint(&suggestion.0);
        let suppressed: bool = transaction.query_row(
            "SELECT EXISTS(SELECT 1 FROM awareness_suppressions WHERE content_hash = ?1)",
            params![fingerprint], |row| row.get(0),
        ).map_err(|error| format!("Could not recheck Awareness exclusion: {error}"))?;
        if suppressed { return Err("This suggestion has been excluded and cannot be approved.".to_owned()); }
        let content = clean_awareness_content(&suggestion.0)?;
        let category = clean_awareness_category(&suggestion.1)?;
        let now = unix_time();
        transaction.execute(
            "INSERT INTO awareness_items(content, category, source_type, knowledge_type, confidence, source_record_id, created_at, updated_at)
             VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?7)",
            params![content, category, suggestion.2, suggestion.3, suggestion.4, suggestion.5, now],
        ).map_err(|error| format!("Could not approve Awareness suggestion: {error}"))?;
        let item_id = transaction.last_insert_rowid();
        transaction.execute(
            "INSERT INTO awareness_history(event_type, awareness_item_id, category, occurred_at)
             VALUES('added', ?1, ?2, ?3)",
            params![item_id, category, now],
        ).map_err(|error| format!("Could not record Awareness approval history: {error}"))?;
        Self::record_awareness_activity(&transaction, &suggestion.2, suggestion.5, "learned", Some(item_id))?;
        transaction.execute("DELETE FROM awareness_suggestions WHERE id = ?1", params![id])
            .map_err(|error| format!("Could not finish Awareness approval: {error}"))?;
        transaction.commit().map_err(|error| format!("Could not commit Awareness approval: {error}"))?;
        Ok(AwarenessItem {
            id: item_id, content, category, source_type: suggestion.2,
            knowledge_type: suggestion.3, confidence: suggestion.4, source_record_id: suggestion.5,
            created_at: now, updated_at: now,
        })
    }

    pub fn reject_awareness_suggestion(&self, id: i64) -> Result<(), String> {
        if id <= 0 { return Err("Invalid Awareness suggestion identifier.".to_owned()); }
        let mut connection = self.lock()?;
        let transaction = connection.transaction().map_err(|error| format!("Could not begin Awareness rejection: {error}"))?;
        let suggestion = transaction.query_row(
            "SELECT content, category, source_type, source_record_id FROM awareness_suggestions WHERE id = ?1",
            params![id],
            |row| Ok((row.get::<_, String>(0)?, row.get::<_, String>(1)?, row.get::<_, String>(2)?, row.get::<_, Option<i64>>(3)?)),
        ).optional().map_err(|error| format!("Could not read Awareness suggestion: {error}"))?
         .ok_or_else(|| "This Awareness suggestion no longer exists.".to_owned())?;
        let fingerprint = awareness_content_fingerprint(&suggestion.0);
        transaction.execute(
            "INSERT OR IGNORE INTO awareness_suppressions(content_hash, category, source_type, created_at)
             VALUES(?1, ?2, ?3, ?4)",
            params![fingerprint, suggestion.1, suggestion.2, unix_time()],
        ).map_err(|error| format!("Could not protect rejected Awareness information: {error}"))?;
        transaction.execute("DELETE FROM awareness_suggestions WHERE id = ?1", params![id])
            .map_err(|error| format!("Could not remove rejected Awareness suggestion: {error}"))?;
        Self::record_awareness_activity(&transaction, &suggestion.2, suggestion.3, "excluded", None)?;
        transaction.commit().map_err(|error| format!("Could not commit Awareness rejection: {error}"))
    }

    fn record_awareness_history(
        connection: &Connection, event_type: &str, item_id: Option<i64>, category: Option<&str>,
    ) -> Result<(), String> {
        connection.execute(
            "INSERT INTO awareness_history(event_type, awareness_item_id, category, occurred_at)
             VALUES(?1, ?2, ?3, ?4)",
            params![event_type, item_id, category, unix_time()],
        ).map_err(|error| format!("Could not record Awareness history: {error}"))?;
        Ok(())
    }

    fn record_awareness_activity(
        connection: &Connection, source_type: &str, source_record_id: Option<i64>,
        activity_type: &str, awareness_item_id: Option<i64>,
    ) -> Result<(), String> {
        connection.execute(
            "INSERT INTO awareness_activity(source_type, source_record_id, activity_type, awareness_item_id, occurred_at)
             VALUES(?1, ?2, ?3, ?4, ?5)",
            params![source_type, source_record_id, activity_type, awareness_item_id, unix_time()],
        ).map_err(|error| format!("Could not record Awareness learning activity: {error}"))?;
        Ok(())
    }

    pub fn list_awareness_activity(&self) -> Result<Vec<AwarenessActivityEntry>, String> {
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT id, source_type, source_record_id, activity_type, awareness_item_id, occurred_at
             FROM awareness_activity ORDER BY occurred_at DESC, id DESC LIMIT 500"
        ).map_err(|error| format!("Could not read Awareness learning activity: {error}"))?;
        let rows = statement.query_map([], |row| Ok(AwarenessActivityEntry {
            id: row.get(0)?, source_type: row.get(1)?, source_record_id: row.get(2)?,
            activity_type: row.get(3)?, awareness_item_id: row.get(4)?, occurred_at: row.get(5)?,
        })).map_err(|error| error.to_string())?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())
    }

    pub fn clear_awareness_activity(&self) -> Result<usize, String> {
        let connection = self.lock()?;
        connection.execute("DELETE FROM awareness_activity", [])
            .map_err(|error| format!("Could not clear Awareness learning activity: {error}"))
    }

    pub fn list_awareness_history(&self) -> Result<Vec<AwarenessHistoryEntry>, String> {
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT id, event_type, awareness_item_id, category, occurred_at
             FROM awareness_history ORDER BY occurred_at DESC, id DESC LIMIT 500"
        ).map_err(|error| format!("Could not read Awareness history: {error}"))?;
        let rows = statement.query_map([], |row| Ok(AwarenessHistoryEntry {
            id: row.get(0)?, event_type: row.get(1)?, awareness_item_id: row.get(2)?,
            category: row.get(3)?, occurred_at: row.get(4)?,
        })).map_err(|error| error.to_string())?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())
    }

    pub fn clear_awareness_history(&self) -> Result<usize, String> {
        let connection = self.lock()?;
        connection.execute("DELETE FROM awareness_history", [])
            .map_err(|error| format!("Could not clear Awareness history: {error}"))
    }

    pub fn list_awareness_items(&self) -> Result<Vec<AwarenessItem>, String> {
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT id, content, category, source_type, knowledge_type, confidence, source_record_id, created_at, updated_at
             FROM awareness_items ORDER BY updated_at DESC, id DESC"
        ).map_err(|error| format!("Could not read Awareness items: {error}"))?;
        let rows = statement.query_map([], |row| Ok(AwarenessItem {
            id: row.get(0)?, content: row.get(1)?, category: row.get(2)?,
            source_type: row.get(3)?, knowledge_type: row.get(4)?, confidence: row.get(5)?,
            source_record_id: row.get(6)?, created_at: row.get(7)?, updated_at: row.get(8)?,
        })).map_err(|error| error.to_string())?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())
    }

    /// Return a small, query-relevant subset of approved Awareness items.
    /// This local-only feature is disabled unless both switches are enabled.
    pub fn relevant_awareness_context(&self, query: &str) -> Result<String, String> {
        let settings = self.get_awareness_settings()?;
        if !settings.enabled || !settings.use_in_chat {
            return Ok(String::new());
        }
        let terms = awareness_query_terms(query);
        if terms.is_empty() {
            return Ok(String::new());
        }

        let conditions = (1..=terms.len())
            .map(|index| format!("content LIKE ?{index}"))
            .collect::<Vec<_>>()
            .join(" OR ");
        let sql = format!(
            "SELECT content, category, knowledge_type, updated_at
             FROM awareness_items WHERE {conditions}
             ORDER BY updated_at DESC, id DESC LIMIT 250"
        );
        let patterns = terms.iter().map(|term| format!("%{term}%")).collect::<Vec<_>>();
        let connection = self.lock()?;
        let mut statement = connection.prepare(&sql)
            .map_err(|error| format!("Could not prepare relevant Awareness lookup: {error}"))?;
        let rows = statement.query_map(rusqlite::params_from_iter(patterns.iter()), |row| {
            Ok((
                row.get::<_, String>(0)?,
                row.get::<_, String>(1)?,
                row.get::<_, String>(2)?,
                row.get::<_, i64>(3)?,
            ))
        }).map_err(|error| format!("Could not search local Awareness: {error}"))?;
        let candidates = rows.collect::<Result<Vec<_>, _>>()
            .map_err(|error| format!("Could not read relevant Awareness: {error}"))?;

        let mut ranked = candidates.into_iter().filter_map(|(content, category, knowledge_type, updated_at)| {
            let content_terms = awareness_query_terms(&content);
            let score = terms.iter().filter(|term| content_terms.contains(term)).count();
            (score > 0).then_some((score, updated_at, content, category, knowledge_type))
        }).collect::<Vec<_>>();
        ranked.sort_by(|left, right| right.0.cmp(&left.0).then_with(|| right.1.cmp(&left.1)));

        const MAX_CONTEXT_BYTES: usize = 2_048;
        const MAX_CONTEXT_ITEMS: usize = 12;
        let mut context = String::new();
        for (_, _, content, category, knowledge_type) in ranked {
            if context.lines().count() >= MAX_CONTEXT_ITEMS { break; }
            let line = format!("- [{}; {}] {}", category, knowledge_type, content);
            let separator_bytes = if context.is_empty() { 0 } else { 1 };
            if context.len() + line.len() + separator_bytes > MAX_CONTEXT_BYTES { continue; }
            if !context.is_empty() { context.push('\n'); }
            context.push_str(&line);
        }
        Ok(context)
    }

    pub fn create_awareness_item(&self, content: &str, category: &str) -> Result<AwarenessItem, String> {
        let content = clean_awareness_content(content)?;
        let category = clean_awareness_category(category)?;
        let now = unix_time();
        let connection = self.lock()?;
        connection.execute(
            "INSERT INTO awareness_items(content, category, source_type, knowledge_type, confidence, source_record_id, created_at, updated_at)
             VALUES(?1, ?2, 'user_entered', 'observed', 1.0, NULL, ?3, ?3)",
            params![content, category, now],
        ).map_err(|error| format!("Could not save Awareness item: {error}"))?;
        let id = connection.last_insert_rowid();
        Self::record_awareness_history(&connection, "added", Some(id), Some(&category))?;
        Ok(AwarenessItem {
            id, content, category, source_type: "user_entered".to_owned(),
            knowledge_type: "observed".to_owned(), confidence: 1.0, source_record_id: None,
            created_at: now, updated_at: now,
        })
    }

    pub fn update_awareness_item(&self, id: i64, content: &str, category: &str) -> Result<(), String> {
        if id <= 0 { return Err("Invalid Awareness item identifier.".to_owned()); }
        let content = clean_awareness_content(content)?;
        let category = clean_awareness_category(category)?;
        let connection = self.lock()?;
        let transaction = connection.unchecked_transaction()
            .map_err(|error| format!("Could not prepare Awareness update: {error}"))?;
        let previous: Option<(String, String, String)> = transaction.query_row(
            "SELECT content, category, source_type FROM awareness_items WHERE id = ?1",
            params![id], |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
        ).optional().map_err(|error| error.to_string())?;
        let Some((previous_content, previous_category, previous_source)) = previous else {
            return Err("Awareness item was not found.".to_owned());
        };
        if awareness_content_fingerprint(&previous_content) != awareness_content_fingerprint(&content) {
            insert_awareness_suppression(&transaction, &previous_content, &previous_category, &previous_source)?;
        }
        transaction.execute(
            "UPDATE awareness_items SET content = ?1, category = ?2, updated_at = ?3 WHERE id = ?4",
            params![content, category, unix_time(), id],
        ).map_err(|error| format!("Could not update Awareness item: {error}"))?;
        Self::record_awareness_history(&transaction, "updated", Some(id), Some(&category))?;
        transaction.commit().map_err(|error| format!("Could not finish Awareness update: {error}"))?;
        Ok(())
    }

    pub fn delete_awareness_item(&self, id: i64) -> Result<(), String> {
        if id <= 0 { return Err("Invalid Awareness item identifier.".to_owned()); }
        let connection = self.lock()?;
        let transaction = connection.unchecked_transaction()
            .map_err(|error| format!("Could not prepare Awareness deletion: {error}"))?;
        let previous: Option<(String, String, String)> = transaction.query_row(
            "SELECT content, category, source_type FROM awareness_items WHERE id = ?1",
            params![id], |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
        ).optional().map_err(|error| error.to_string())?;
        let Some((content, category, source_type)) = previous else {
            return Err("Awareness item was not found.".to_owned());
        };
        insert_awareness_suppression(&transaction, &content, &category, &source_type)?;
        transaction.execute("DELETE FROM awareness_items WHERE id = ?1", params![id])
            .map_err(|error| format!("Could not delete Awareness item: {error}"))?;
        Self::record_awareness_history(&transaction, "deleted", Some(id), Some(&category))?;
        transaction.commit().map_err(|error| format!("Could not finish Awareness deletion: {error}"))?;
        Ok(())
    }

    /// Delete a conversation-derived Awareness item only when the supplied
    /// source message still matches its stored provenance. The deletion,
    /// suppression fingerprint, and metadata history are atomic.
    pub fn delete_awareness_item_for_source(&self, id: i64, source_message_id: i64) -> Result<(), String> {
        if id <= 0 || source_message_id <= 0 {
            return Err("Invalid Awareness item or source message identifier.".to_owned());
        }
        let connection = self.lock()?;
        let transaction = connection.unchecked_transaction()
            .map_err(|error| format!("Could not prepare source-linked Awareness deletion: {error}"))?;
        let previous: Option<(String, String, String)> = transaction.query_row(
            "SELECT content, category, source_type FROM awareness_items
             WHERE id = ?1 AND source_record_id = ?2",
            params![id, source_message_id],
            |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
        ).optional().map_err(|error| format!("Could not verify Awareness evidence link: {error}"))?;
        let Some((content, category, source_type)) = previous else {
            return Err("This Awareness item is no longer linked to the selected source evidence. Nothing was deleted.".to_owned());
        };
        if source_type != "conversation" {
            return Err("Only conversation-derived Awareness items can be removed from this evidence view.".to_owned());
        }
        let source_exists: bool = transaction.query_row(
            "SELECT EXISTS(SELECT 1 FROM conversation_messages WHERE id = ?1 AND role = 'user')",
            params![source_message_id], |row| row.get(0),
        ).map_err(|error| format!("Could not verify source message: {error}"))?;
        if !source_exists {
            return Err("The original source message no longer exists. Nothing was deleted.".to_owned());
        }
        insert_awareness_suppression(&transaction, &content, &category, &source_type)?;
        let changed = transaction.execute(
            "DELETE FROM awareness_items WHERE id = ?1 AND source_record_id = ?2",
            params![id, source_message_id],
        ).map_err(|error| format!("Could not delete source-linked Awareness item: {error}"))?;
        if changed != 1 {
            return Err("The Awareness item changed before deletion. Nothing was deleted.".to_owned());
        }
        Self::record_awareness_history(&transaction, "deleted", Some(id), Some(&category))?;
        transaction.commit().map_err(|error| format!("Could not finish source-linked Awareness deletion: {error}"))?;
        Ok(())
    }

    pub fn clear_awareness_items(&self) -> Result<usize, String> {
        let connection = self.lock()?;
        let transaction = connection.unchecked_transaction()
            .map_err(|error| format!("Could not prepare Awareness clear: {error}"))?;
        let existing: Vec<(String, String, String)> = {
            let mut statement = transaction.prepare(
                "SELECT content, category, source_type FROM awareness_items"
            ).map_err(|error| error.to_string())?;
            let rows = statement.query_map([], |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)))
                .map_err(|error| error.to_string())?;
            rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())?
        };
        for (content, category, source_type) in &existing {
            insert_awareness_suppression(&transaction, content, category, source_type)?;
        }
        let count = transaction.execute("DELETE FROM awareness_items", [])
            .map_err(|error| format!("Could not clear Awareness items: {error}"))?;
        if count > 0 { Self::record_awareness_history(&transaction, "cleared", None, None)?; }
        transaction.commit().map_err(|error| format!("Could not finish Awareness clear: {error}"))?;
        Ok(count)
    }

    pub fn list_awareness_suppressions(&self) -> Result<Vec<AwarenessSuppression>, String> {
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT category, source_type, created_at FROM awareness_suppressions ORDER BY created_at DESC"
        ).map_err(|error| format!("Could not read Awareness exclusions: {error}"))?;
        let rows = statement.query_map([], |row| Ok(AwarenessSuppression {
            category: row.get(0)?, source_type: row.get(1)?, created_at: row.get(2)?,
        })).map_err(|error| error.to_string())?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())
    }

    pub fn clear_awareness_suppressions(&self) -> Result<usize, String> {
        let connection = self.lock()?;
        connection.execute("DELETE FROM awareness_suppressions", [])
            .map_err(|error| format!("Could not clear Awareness exclusions: {error}"))
    }

    pub fn is_awareness_suppressed(&self, content: &str) -> Result<bool, String> {
        let fingerprint = awareness_content_fingerprint(content);
        let connection = self.lock()?;
        let exists: bool = connection.query_row(
            "SELECT EXISTS(SELECT 1 FROM awareness_suppressions WHERE content_hash = ?1)",
            params![fingerprint], |row| row.get(0),
        ).map_err(|error| format!("Could not check Awareness exclusion: {error}"))?;
        Ok(exists)
    }

    pub fn export_awareness_items(&self) -> Result<String, String> {
        let items = self.list_awareness_items()?;
        let json = serde_json::to_string_pretty(&serde_json::json!({
            "format": "midSunday-awareness-export",
            "formatVersion": 1,
            "exportedAt": unix_time(),
            "items": items,
        })).map_err(|error| format!("Could not export Awareness items: {error}"))?;
        let connection = self.lock()?;
        Self::record_awareness_history(&connection, "exported", None, None)?;
        Ok(json)
    }

    pub fn list_memories(&self) -> Result<Vec<SavedMemory>, String> {
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT id, content, created_at, updated_at FROM saved_memories ORDER BY updated_at DESC, id DESC"
        ).map_err(|error| error.to_string())?;
        let rows = statement.query_map([], |row| Ok(SavedMemory {
            id: row.get(0)?, content: row.get(1)?, created_at: row.get(2)?, updated_at: row.get(3)?,
        })).map_err(|error| error.to_string())?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())
    }

    pub fn search_memories(&self, query: &str, offset: usize) -> Result<MemorySearchPage, String> {
        const PAGE_SIZE: usize = 25;
        const MAX_OFFSET: usize = 1_000_000;
        if offset > MAX_OFFSET {
            return Err("That memory search page is too far ahead.".to_owned());
        }
        let trimmed = query.trim();
        if trimmed.is_empty() || trimmed.chars().count() > 256 {
            return Err("Enter a search of 1 to 256 characters.".to_owned());
        }
        let terms: Vec<String> = trimmed.split(|ch: char| !ch.is_alphanumeric())
            .filter(|term| !term.is_empty())
            .take(12)
            .map(|term| term.chars().take(64).collect::<String>())
            .filter(|term| !term.is_empty())
            .collect();
        if terms.is_empty() {
            return Err("Use at least one letter or number in your search.".to_owned());
        }
        let match_query = terms.iter().map(|term| format!("\"{}\"", term))
            .collect::<Vec<_>>().join(" AND ");
        let connection = self.lock()?;
        let total: i64 = connection.query_row(
            "SELECT COUNT(*) FROM saved_memories_fts WHERE saved_memories_fts MATCH ?1",
            params![match_query], |row| row.get(0),
        ).map_err(|error| format!("Could not search saved memories: {error}"))?;
        let mut statement = connection.prepare(
            "SELECT m.id, m.content, m.created_at, m.updated_at
             FROM saved_memories_fts f JOIN saved_memories m ON m.id = f.rowid
             WHERE saved_memories_fts MATCH ?1
             ORDER BY bm25(saved_memories_fts), m.updated_at DESC, m.id DESC
             LIMIT ?2 OFFSET ?3"
        ).map_err(|error| format!("Could not prepare saved-memory search: {error}"))?;
        let rows = statement.query_map(params![match_query, PAGE_SIZE as i64, offset as i64], |row| Ok(SavedMemory {
            id: row.get(0)?, content: row.get(1)?, created_at: row.get(2)?, updated_at: row.get(3)?,
        })).map_err(|error| format!("Could not read saved-memory search results: {error}"))?;
        let items = rows.collect::<Result<Vec<_>, _>>()
            .map_err(|error| format!("Could not collect saved-memory search results: {error}"))?;
        Ok(MemorySearchPage { items, total: total as usize, offset, limit: PAGE_SIZE })
    }

    pub fn create_memory(&self, content: &str) -> Result<SavedMemory, String> {
        let content = clean_memory(content)?;
        let connection = self.lock()?;
        let now = unix_time();
        connection.execute(
            "INSERT INTO saved_memories(content, created_at, updated_at) VALUES(?1, ?2, ?2)",
            params![content, now],
        ).map_err(|error| format!("Could not save memory: {error}"))?;
        Ok(SavedMemory { id: connection.last_insert_rowid(), content, created_at: now, updated_at: now })
    }

    pub fn update_memory(&self, id: i64, content: &str) -> Result<(), String> {
        if id <= 0 { return Err("Invalid memory identifier.".to_owned()); }
        let content = clean_memory(content)?;
        let connection = self.lock()?;
        let changed = connection.execute(
            "UPDATE saved_memories SET content = ?1, updated_at = ?2 WHERE id = ?3",
            params![content, unix_time(), id],
        ).map_err(|error| error.to_string())?;
        if changed == 0 { return Err("Saved memory was not found.".to_owned()); }
        Ok(())
    }

    pub fn delete_memory(&self, id: i64) -> Result<(), String> {
        if id <= 0 { return Err("Invalid memory identifier.".to_owned()); }
        let connection = self.lock()?;
        let changed = connection.execute("DELETE FROM saved_memories WHERE id = ?1", params![id])
            .map_err(|error| error.to_string())?;
        if changed == 0 { return Err("Saved memory was not found.".to_owned()); }
        Ok(())
    }

    pub fn clear_memories(&self) -> Result<usize, String> {
        let connection = self.lock()?;
        let count = connection.execute("DELETE FROM saved_memories", [])
            .map_err(|error| error.to_string())?;
        Ok(count)
    }

    pub fn memory_enabled(&self) -> Result<bool, String> {
        let connection = self.lock()?;
        let value: Option<String> = connection.query_row(
            "SELECT value FROM app_preferences WHERE key = 'memory_enabled'", [], |row| row.get(0)
        ).optional().map_err(|error| error.to_string())?;
        Ok(value.as_deref() == Some("true"))
    }

    pub fn set_memory_enabled(&self, enabled: bool) -> Result<bool, String> {
        let connection = self.lock()?;
        connection.execute(
            "INSERT INTO app_preferences(key, value) VALUES('memory_enabled', ?1)
             ON CONFLICT(key) DO UPDATE SET value = excluded.value",
            params![if enabled { "true" } else { "false" }],
        ).map_err(|error| format!("Could not save memory preference: {error}"))?;
        Ok(enabled)
    }

    pub fn get_user_profile(&self) -> Result<UserProfile, String> {
        let connection = self.lock()?;
        let value: Option<String> = connection.query_row(
            "SELECT value FROM app_preferences WHERE key = 'user_profile'", [], |row| row.get(0)
        ).optional().map_err(|error| format!("Could not read user profile: {error}"))?;
        match value {
            Some(json) => serde_json::from_str(&json)
                .map_err(|error| format!("Could not decode saved user profile: {error}")),
            None => Ok(UserProfile::default()),
        }
    }

    pub fn save_user_profile(&self, profile: UserProfile) -> Result<UserProfile, String> {
        let preferred_name = profile.preferred_name.trim().to_owned();
        if preferred_name.chars().count() > 48 {
            return Err("Preferred names must be 48 characters or fewer.".to_owned());
        }
        if preferred_name.contains('\0') {
            return Err("Preferred names cannot contain null characters.".to_owned());
        }
        let profile = UserProfile {
            use_name: profile.use_name && !preferred_name.is_empty(),
            preferred_name,
        };
        let json = serde_json::to_string(&profile)
            .map_err(|error| format!("Could not encode user profile: {error}"))?;
        let connection = self.lock()?;
        connection.execute(
            "INSERT INTO app_preferences(key, value) VALUES('user_profile', ?1)
             ON CONFLICT(key) DO UPDATE SET value = excluded.value",
            params![json],
        ).map_err(|error| format!("Could not save user profile: {error}"))?;
        Ok(profile)
    }

    pub fn export_memories(&self) -> Result<String, String> {
        let memories = self.list_memories()?;
        let export = MemoryExportFile {
            format: "midSunday-memory-export",
            format_version: 1,
            exported_at: unix_time(),
            memories,
        };
        serde_json::to_string_pretty(&export)
            .map_err(|error| format!("Could not create memory export: {error}"))
    }

    pub fn import_memories(&self, json: &str) -> Result<MemoryImportResult, String> {
        const MAX_IMPORT_BYTES: usize = 20 * 1024 * 1024;
        const MAX_MEMORIES: usize = 100_000;
        if json.len() > MAX_IMPORT_BYTES {
            return Err("The memory file is larger than the 20 MB import limit.".to_owned());
        }
        let parsed: MemoryImportFile = serde_json::from_str(json)
            .map_err(|error| format!("This is not a valid midSunday memory export: {error}"))?;
        if parsed.format != "midSunday-memory-export" || parsed.format_version != 1 {
            return Err("This memory export format or version is not supported. Nothing was imported.".to_owned());
        }
        if parsed.memories.len() > MAX_MEMORIES {
            return Err("This file contains too many memories (maximum 100,000).".to_owned());
        }

        let mut seen_ids = std::collections::HashSet::new();
        let mut seen_content = std::collections::HashSet::new();
        let mut validated = Vec::with_capacity(parsed.memories.len());
        for item in parsed.memories {
            if item.id <= 0 || !seen_ids.insert(item.id)
                || item.created_at < 0 || item.updated_at < item.created_at
            {
                return Err("The memory file contains an invalid or repeated identifier or timestamp. Nothing was imported.".to_owned());
            }
            let content = clean_memory(&item.content)?;
            if !seen_content.insert(content.clone()) {
                continue;
            }
            validated.push((content, item.created_at, item.updated_at));
        }

        let mut connection = self.lock()?;
        let transaction = connection.transaction()
            .map_err(|error| format!("Could not begin memory import: {error}"))?;
        let mut result = MemoryImportResult { imported: 0, skipped_duplicates: 0 };
        for (content, created_at, updated_at) in validated {
            let exists: bool = transaction.query_row(
                "SELECT EXISTS(SELECT 1 FROM saved_memories WHERE content = ?1)",
                params![content], |row| row.get(0),
            ).map_err(|error| format!("Could not check for an existing memory: {error}"))?;
            if exists {
                result.skipped_duplicates += 1;
                continue;
            }
            transaction.execute(
                "INSERT INTO saved_memories(content, created_at, updated_at) VALUES(?1, ?2, ?3)",
                params![content, created_at, updated_at],
            ).map_err(|error| format!("Could not import saved memory: {error}"))?;
            result.imported += 1;
        }
        transaction.commit().map_err(|error| format!("Could not finish memory import: {error}"))?;
        Ok(result)
    }

    pub fn create(&self, title: &str) -> Result<ConversationSummary, String> {
        let title = clean_title(title)?;
        let now = unix_time();
        let connection = self.lock()?;
        connection.execute(
            "INSERT INTO conversations(title, created_at, updated_at) VALUES(?1, ?2, ?2)",
            params![title, now],
        ).map_err(|error| format!("Could not create conversation: {error}"))?;
        let id = connection.last_insert_rowid();
        Ok(ConversationSummary { id, title, created_at: now, updated_at: now })
    }

    pub fn list(&self) -> Result<Vec<ConversationSummary>, String> {
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT id, title, created_at, updated_at FROM conversations ORDER BY updated_at DESC, id DESC"
        ).map_err(|error| error.to_string())?;
        let rows = statement.query_map([], |row| Ok(ConversationSummary {
            id: row.get(0)?, title: row.get(1)?, created_at: row.get(2)?, updated_at: row.get(3)?,
        })).map_err(|error| error.to_string())?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())
    }

    /// Searches conversation titles and saved message text without returning message content.
    /// Results are bounded and ordered by most recently updated conversations.
    pub fn search(&self, query: &str, limit: usize) -> Result<Vec<ConversationSummary>, String> {
        let query = query.trim();
        if query.chars().count() < 2 || query.chars().count() > 200 {
            return Err("Search terms must contain between 2 and 200 characters.".to_owned());
        }
        let limit = limit.clamp(1, 100);
        let escaped = query.replace('\\', "\\\\").replace('%', "\\%").replace('_', "\\_");
        let pattern = format!("%{escaped}%");
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT c.id, c.title, c.created_at, c.updated_at
             FROM conversations c
             WHERE c.title COLLATE NOCASE LIKE ?1 ESCAPE '\\'
                OR EXISTS (
                    SELECT 1 FROM conversation_messages m
                    WHERE m.conversation_id = c.id AND m.content COLLATE NOCASE LIKE ?1 ESCAPE '\\'
                )
             ORDER BY c.updated_at DESC, c.id DESC LIMIT ?2"
        ).map_err(|error| format!("Could not prepare conversation search: {error}"))?;
        let rows = statement.query_map(params![pattern, limit as i64], |row| Ok(ConversationSummary {
            id: row.get(0)?, title: row.get(1)?, created_at: row.get(2)?, updated_at: row.get(3)?,
        })).map_err(|error| format!("Could not search local conversations: {error}"))?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| format!("Could not read conversation search results: {error}"))
    }

    pub fn messages(&self, conversation_id: i64) -> Result<Vec<StoredMessage>, String> {
        if conversation_id <= 0 { return Err("Invalid conversation identifier.".to_owned()); }
        let connection = self.lock()?;
        let mut statement = connection.prepare(
            "SELECT id, conversation_id, role, content, created_at
             FROM conversation_messages WHERE conversation_id = ?1 ORDER BY id ASC"
        ).map_err(|error| error.to_string())?;
        let rows = statement.query_map(params![conversation_id], |row| Ok(StoredMessage {
            id: row.get(0)?, conversation_id: row.get(1)?, role: row.get(2)?,
            content: row.get(3)?, created_at: row.get(4)?,
        })).map_err(|error| error.to_string())?;
        rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())
    }

    pub fn awareness_source_message(&self, message_id: i64) -> Result<StoredMessage, String> {
        if message_id <= 0 { return Err("Invalid Awareness source message identifier.".to_owned()); }
        let connection = self.lock()?;
        connection.query_row(
            "SELECT id, conversation_id, role, content, created_at FROM conversation_messages WHERE id = ?1 AND role = 'user'",
            params![message_id],
            |row| Ok(StoredMessage {
                id: row.get(0)?, conversation_id: row.get(1)?, role: row.get(2)?,
                content: row.get(3)?, created_at: row.get(4)?,
            }),
        ).optional().map_err(|error| format!("Could not read Awareness source evidence: {error}"))?
         .ok_or_else(|| "The original user message is no longer available.".to_owned())
    }

    pub fn append(&self, conversation_id: i64, role: &str, content: &str) -> Result<(), String> {
        if conversation_id <= 0 { return Err("Invalid conversation identifier.".to_owned()); }
        if role != "user" && role != "assistant" { return Err("Only user and assistant messages can be saved.".to_owned()); }
        if content.trim().is_empty() { return Err("Empty messages cannot be saved.".to_owned()); }
        if content.len() > 32_768 { return Err("Messages must be 32 KB or smaller.".to_owned()); }
        let connection = self.lock()?;
        let transaction = connection.unchecked_transaction().map_err(|error| error.to_string())?;
        let now = unix_time();
        let exists = transaction.query_row(
            "SELECT id FROM conversations WHERE id = ?1", params![conversation_id], |row| row.get::<_, i64>(0)
        ).optional().map_err(|error| error.to_string())?;
        if exists.is_none() { return Err("Conversation was not found.".to_owned()); }
        transaction.execute(
            "INSERT INTO conversation_messages(conversation_id, role, content, created_at) VALUES(?1, ?2, ?3, ?4)",
            params![conversation_id, role, content, now],
        ).map_err(|error| format!("Could not save message: {error}"))?;
        transaction.execute(
            "UPDATE conversations SET updated_at = MAX(updated_at, ?1) WHERE id = ?2",
            params![now, conversation_id],
        ).map_err(|error| error.to_string())?;
        transaction.commit().map_err(|error| format!("Could not commit conversation message: {error}"))
    }

    pub fn rename(&self, conversation_id: i64, title: &str) -> Result<(), String> {
        if conversation_id <= 0 { return Err("Invalid conversation identifier.".to_owned()); }
        let title = clean_title(title)?;
        let connection = self.lock()?;
        let changed = connection.execute(
            "UPDATE conversations SET title = ?1, updated_at = MAX(updated_at, ?2) WHERE id = ?3",
            params![title, unix_time(), conversation_id],
        ).map_err(|error| error.to_string())?;
        if changed == 0 { return Err("Conversation was not found.".to_owned()); }
        Ok(())
    }

    pub fn delete(&self, conversation_id: i64) -> Result<(), String> {
        if conversation_id <= 0 { return Err("Invalid conversation identifier.".to_owned()); }
        let mut connection = self.lock()?;
        let transaction = connection.transaction()
            .map_err(|error| format!("Could not begin conversation deletion: {error}"))?;
        let exists: bool = transaction.query_row(
            "SELECT EXISTS(SELECT 1 FROM conversations WHERE id = ?1)",
            params![conversation_id], |row| row.get(0),
        ).map_err(|error| error.to_string())?;
        if !exists { return Err("Conversation was not found.".to_owned()); }

        // Awareness facts and pending suggestions derived from this conversation
        // are dependent on its messages. Remove them in the same transaction.
        transaction.execute(
            "INSERT INTO awareness_history(event_type, awareness_item_id, category, occurred_at)
             SELECT 'deleted', id, category, ?2 FROM awareness_items
             WHERE source_type = 'conversation'
               AND source_record_id IN (
                 SELECT id FROM conversation_messages WHERE conversation_id = ?1
               )",
            params![conversation_id, unix_time()],
        ).map_err(|error| format!("Could not record source-linked Awareness deletion: {error}"))?;
        transaction.execute(
            "DELETE FROM awareness_items
             WHERE source_type = 'conversation'
               AND source_record_id IN (
                 SELECT id FROM conversation_messages WHERE conversation_id = ?1
               )",
            params![conversation_id],
        ).map_err(|error| format!("Could not remove source-linked Awareness items: {error}"))?;
        transaction.execute(
            "DELETE FROM awareness_suggestions
             WHERE source_type = 'conversation'
               AND source_record_id IN (
                 SELECT id FROM conversation_messages WHERE conversation_id = ?1
               )",
            params![conversation_id],
        ).map_err(|error| format!("Could not remove source-linked Awareness suggestions: {error}"))?;
        transaction.execute("DELETE FROM conversations WHERE id = ?1", params![conversation_id])
            .map_err(|error| error.to_string())?;
        transaction.commit().map_err(|error| format!("Could not finish conversation deletion: {error}"))
    }


    pub fn import_json(&self, json: &str) -> Result<ImportResult, String> {
        const MAX_IMPORT_BYTES: usize = 20 * 1024 * 1024;
        const MAX_CONVERSATIONS: usize = 5_000;
        const MAX_MESSAGES: usize = 100_000;
        if json.len() > MAX_IMPORT_BYTES {
            return Err("The backup is larger than the 20 MB import limit.".to_owned());
        }
        let mut parsed: ConversationImportFile = serde_json::from_str(json)
            .map_err(|error| format!("This is not a valid midSunday backup: {error}"))?;
        if parsed.format != "midSunday-conversation-export" || parsed.format_version != 1 {
            return Err("This backup format or version is not supported. Nothing was imported.".to_owned());
        }
        if parsed.conversations.len() > MAX_CONVERSATIONS {
            return Err("This backup contains too many conversations (maximum 5,000).".to_owned());
        }
        let total_messages: usize = parsed.conversations.iter().map(|item| item.messages.len()).sum();
        if total_messages > MAX_MESSAGES {
            return Err("This backup contains too many messages (maximum 100,000).".to_owned());
        }

        let mut seen_conversation_ids = std::collections::HashSet::new();
        // Message identifiers are globally unique in a real SQLite database,
        // not merely unique within each conversation. Validate that invariant
        // across the complete import before beginning the transaction.
        let mut seen_message_ids = std::collections::HashSet::new();
        for conversation in &mut parsed.conversations {
            if conversation.id <= 0 || !seen_conversation_ids.insert(conversation.id) {
                return Err("The backup contains an invalid or repeated conversation identifier.".to_owned());
            }
            conversation.title = clean_title(&conversation.title)?;
            if conversation.created_at < 0 || conversation.updated_at < conversation.created_at {
                return Err("The backup contains invalid conversation timestamps.".to_owned());
            }
            for message in &conversation.messages {
                if message.id <= 0 || !seen_message_ids.insert(message.id)
                    || message.conversation_id != conversation.id
                    || (message.role != "user" && message.role != "assistant")
                    || message.content.trim().is_empty()
                    || message.content.len() > 32_768
                    || message.created_at < 0
                {
                    return Err("The backup contains an invalid message or repeated message identifier. Nothing was imported.".to_owned());
                }
            }
        }

        let mut connection = self.lock()?;
        let transaction = connection.transaction()
            .map_err(|error| format!("Could not begin conversation import: {error}"))?;
        let mut result = ImportResult { imported: 0, skipped_duplicates: 0 };

        for item in parsed.conversations {
            let mut statement = transaction.prepare(
                "SELECT id FROM conversations WHERE title = ?1 AND created_at = ?2"
            ).map_err(|error| error.to_string())?;
            let candidates = statement.query_map(params![item.title, item.created_at], |row| row.get::<_, i64>(0))
                .map_err(|error| error.to_string())?
                .collect::<Result<Vec<_>, _>>()
                .map_err(|error| error.to_string())?;
            drop(statement);

            let mut duplicate = false;
            for existing_id in candidates {
                let existing_messages = {
                    let mut statement = transaction.prepare(
                        "SELECT role, content, created_at FROM conversation_messages
                         WHERE conversation_id = ?1 ORDER BY id ASC"
                    ).map_err(|error| error.to_string())?;
                    let rows = statement.query_map(params![existing_id], |row| Ok((
                        row.get::<_, String>(0)?, row.get::<_, String>(1)?, row.get::<_, i64>(2)?
                    ))).map_err(|error| error.to_string())?;
                    let collected = rows.collect::<Result<Vec<_>, _>>()
                        .map_err(|error| error.to_string())?;
                    collected
                };
                let imported_messages: Vec<(String, String, i64)> = item.messages.iter()
                    .map(|message| (message.role.clone(), message.content.clone(), message.created_at))
                    .collect();
                if existing_messages == imported_messages {
                    duplicate = true;
                    break;
                }
            }
            if duplicate {
                result.skipped_duplicates += 1;
                continue;
            }

            transaction.execute(
                "INSERT INTO conversations(title, created_at, updated_at) VALUES(?1, ?2, ?3)",
                params![item.title, item.created_at, item.updated_at],
            ).map_err(|error| format!("Could not import conversation: {error}"))?;
            let new_id = transaction.last_insert_rowid();
            for message in item.messages {
                transaction.execute(
                    "INSERT INTO conversation_messages(conversation_id, role, content, created_at)
                     VALUES(?1, ?2, ?3, ?4)",
                    params![new_id, message.role, message.content, message.created_at],
                ).map_err(|error| format!("Could not import conversation messages: {error}"))?;
            }
            result.imported += 1;
        }

        transaction.commit().map_err(|error| format!("Could not finish conversation import: {error}"))?;
        Ok(result)
    }

    pub fn clear_all(&self) -> Result<usize, String> {
        let mut connection = self.lock()?;
        let transaction = connection.transaction().map_err(|error| error.to_string())?;
        let count: usize = transaction.query_row("SELECT COUNT(*) FROM conversations", [], |row| row.get(0))
            .map_err(|error| error.to_string())?;
        transaction.execute(
            "INSERT INTO awareness_history(event_type, awareness_item_id, category, occurred_at)
             SELECT 'deleted', id, category, ?1 FROM awareness_items
             WHERE source_type = 'conversation'
               AND source_record_id IN (SELECT id FROM conversation_messages)",
            params![unix_time()],
        ).map_err(|error| format!("Could not record source-linked Awareness deletion: {error}"))?;
        transaction.execute(
            "DELETE FROM awareness_items
             WHERE source_type = 'conversation'
               AND source_record_id IN (SELECT id FROM conversation_messages)",
            [],
        ).map_err(|error| format!("Could not remove source-linked Awareness items: {error}"))?;
        transaction.execute(
            "DELETE FROM awareness_suggestions
             WHERE source_type = 'conversation'
               AND source_record_id IN (SELECT id FROM conversation_messages)",
            [],
        ).map_err(|error| format!("Could not remove source-linked Awareness suggestions: {error}"))?;
        transaction.execute("DELETE FROM conversations", [])
            .map_err(|error| format!("Could not clear local conversations: {error}"))?;
        transaction.commit().map_err(|error| error.to_string())?;
        Ok(count)
    }

    pub fn export_json(&self) -> Result<String, String> {
        // Hold one read transaction for the entire export so a concurrent write
        // cannot produce a backup with mismatched conversation/message snapshots.
        let mut connection = self.lock()?;
        let transaction = connection.transaction()
            .map_err(|error| format!("Could not begin conversation export: {error}"))?;
        let summaries = {
            let mut statement = transaction.prepare(
                "SELECT id, title, created_at, updated_at
                 FROM conversations ORDER BY updated_at DESC, id DESC"
            ).map_err(|error| error.to_string())?;
            let rows = statement.query_map([], |row| Ok(ConversationSummary {
                id: row.get(0)?, title: row.get(1)?, created_at: row.get(2)?, updated_at: row.get(3)?,
            })).map_err(|error| error.to_string())?;
            rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())?
        };
        let mut conversations = Vec::with_capacity(summaries.len());
        for summary in summaries {
            let messages = {
                let mut statement = transaction.prepare(
                    "SELECT id, conversation_id, role, content, created_at
                     FROM conversation_messages WHERE conversation_id = ?1 ORDER BY id ASC"
                ).map_err(|error| error.to_string())?;
                let rows = statement.query_map(params![summary.id], |row| Ok(StoredMessage {
                    id: row.get(0)?, conversation_id: row.get(1)?, role: row.get(2)?,
                    content: row.get(3)?, created_at: row.get(4)?,
                })).map_err(|error| error.to_string())?;
                rows.collect::<Result<Vec<_>, _>>().map_err(|error| error.to_string())?
            };
            conversations.push(ConversationExport {
                id: summary.id,
                title: summary.title,
                created_at: summary.created_at,
                updated_at: summary.updated_at,
                messages,
            });
        }
        transaction.commit().map_err(|error| format!("Could not finish conversation export: {error}"))?;
        let export = ConversationExportFile {
            format: "midSunday-conversation-export",
            format_version: 1,
            exported_at: unix_time(),
            conversations,
        };
        serde_json::to_string_pretty(&export)
            .map_err(|error| format!("Could not create conversation export: {error}"))
    }
}

fn awareness_content_fingerprint(content: &str) -> String {
    let normalized = content.split_whitespace().collect::<Vec<_>>().join(" ").to_lowercase();
    let mut hasher = Sha256::new();
    hasher.update(b"midSunday-awareness-suppression-v1:");
    hasher.update(normalized.as_bytes());
    let digest = hasher.finalize();
    digest.iter().fold(String::with_capacity(64), |mut output, byte| {
        output.push_str(&format!("{:02x}", byte));
        output
    })
}

fn insert_awareness_suppression(
    connection: &Connection, content: &str, category: &str, source_type: &str,
) -> Result<(), String> {
    connection.execute(
        "INSERT INTO awareness_suppressions(content_hash, category, source_type, created_at)
         VALUES(?1, ?2, ?3, ?4)
         ON CONFLICT(content_hash) DO UPDATE SET
           category = excluded.category,
           source_type = excluded.source_type,
           created_at = excluded.created_at",
        params![awareness_content_fingerprint(content), category, source_type, unix_time()],
    ).map_err(|error| format!("Could not protect deleted Awareness information: {error}"))?;
    Ok(())
}

fn validate_awareness_source(connection: &Connection, source_type: &str, source_record_id: Option<i64>) -> Result<(), String> {
    if source_type == "conversation" {
        let message_id = source_record_id.ok_or_else(|| "Conversation-derived Awareness must reference a source message.".to_owned())?;
        let exists: bool = connection.query_row(
            "SELECT EXISTS(SELECT 1 FROM conversation_messages WHERE id = ?1)",
            params![message_id], |row| row.get(0),
        ).map_err(|error| format!("Could not verify Awareness source message: {error}"))?;
        if !exists {
            return Err("The source message no longer exists. This Awareness candidate was not saved.".to_owned());
        }
    }
    Ok(())
}

fn clean_awareness_category(category: &str) -> Result<String, String> {
    let category = category.trim().to_ascii_lowercase();
    match category.as_str() {
        "interests" | "preferences" | "communication" | "projects" | "goals" | "other" => Ok(category),
        _ => Err("Choose a valid Awareness category.".to_owned()),
    }
}

fn awareness_decimal_digit(ch: char) -> bool {
    matches!(
        ch,
        '0'..='9' | '\u{0660}'..='\u{0669}' | '\u{06F0}'..='\u{06F9}'
    )
}

fn contains_grouped_awareness_numeric_identifier(content: &str) -> bool {
    let mut digit_count = 0usize;
    let mut digit_groups = 0usize;
    let mut in_digit_group = false;

    for ch in content.chars() {
        if awareness_decimal_digit(ch) {
            digit_count += 1;
            in_digit_group = true;
        } else if ch.is_whitespace() {
            if in_digit_group {
                digit_groups += 1;
                in_digit_group = false;
            }
        } else {
            if in_digit_group {
                digit_groups += 1;
            }
            if digit_groups >= 2 && digit_count >= 10 {
                return true;
            }
            digit_count = 0;
            digit_groups = 0;
            in_digit_group = false;
        }
    }

    if in_digit_group {
        digit_groups += 1;
    }
    digit_groups >= 2 && digit_count >= 10
}

fn clean_awareness_content(content: &str) -> Result<String, String> {
    let content = content.trim();
    if content.is_empty() { return Err("An Awareness item cannot be empty.".to_owned()); }
    if content.len() > 4_096 || content.chars().count() > 2_000 {
        return Err("Awareness items must be 2,000 characters or 4 KiB or smaller.".to_owned());
    }
    if content.chars().any(|ch| ch == '\0') {
        return Err("Awareness items cannot contain null characters.".to_owned());
    }

    let lower = content.to_ascii_lowercase();
    let sensitive_markers = [
        "password", "passcode", "pin code", "one-time password", "one time password",
        "verification code", "authentication code", "security code", "otp",
        "api key", "api_key", "access token", "refresh token", "secret key",
        "private key", "seed phrase", "recovery phrase", "credit card", "debit card",
        "card number", "cvv", "cvc", "bank account", "routing number",
        "private message", "direct message", "dm from ", "home address",
        "residential address", "mailing address", "my address", "date of birth",
        "birth date", "national id", "national identity", "passport number",
        "social security", "driver's license", "driving licence", "medical record",
        "cnic number", "national identity card", "identity card number", "passport id",
        "phone number", "mobile number", "bank account number", "email address",
        "my diagnosis", "my prescription", "my medication", "my medical history",
        "my health record", "my date of birth",
        "پاس ورڈ", "پاسورڈ", "خفیہ کوڈ", "پن کوڈ", "او ٹی پی", "تصدیقی کوڈ",
        "بینک اکاؤنٹ", "کریڈٹ کارڈ", "ڈیبٹ کارڈ", "قومی شناختی کارڈ", "شناختی کارڈ",
        "شناختی نمبر", "پاسپورٹ نمبر", "فون نمبر", "موبائل نمبر", "گھر کا پتہ",
        "رہائشی پتہ", "میرا پتہ", "تاریخ پیدائش", "نجی پیغام", "طبی ریکارڈ",
        "میڈیکل ریکارڈ", "میری دوا", "میری تشخیص",
        "-----begin private key-----", "-----begin rsa private key-----",
    ];
    if sensitive_markers.iter().any(|marker| lower.contains(marker)) {
        return Err("This looks like a credential, private identifier, payment detail, private message, or other sensitive data. It was not saved.".to_owned());
    }

    let secret_prefixes = [
        "sk-", "sk_live_", "sk-proj-", "ghp_", "gho_", "github_pat_", "glpat-",
        "xoxb-", "xoxp-", "xoxa-", "xoxr-", "bearer ", "AIza",
    ];
    if secret_prefixes.iter().any(|marker| lower.contains(&marker.to_ascii_lowercase())) {
        return Err("This looks like an authentication token or secret. It was not saved.".to_owned());
    }

    let total_digits = content.chars().filter(|ch| awareness_decimal_digit(*ch)).count();
    if (13..=19).contains(&total_digits) {
        return Err("This may contain a payment-card or other long numeric identifier. It was not saved.".to_owned());
    }

    if contains_grouped_awareness_numeric_identifier(content) {
        return Err("This may contain a phone number or other grouped numeric identifier. It was not saved.".to_owned());
    }

    for part in content.split_whitespace() {
        let candidate = part.trim_matches(|ch: char| !ch.is_alphanumeric() && ch != '@' && ch != '.' && ch != '_' && ch != '-');
        if let Some((local, domain)) = candidate.split_once('@') {
            if !local.is_empty() && domain.contains('.') && !domain.starts_with('.') && !domain.ends_with('.') {
                return Err("Email addresses are treated as private identifiers and are not saved in Awareness.".to_owned());
            }
        }

        let digits = part.chars().filter(|ch| awareness_decimal_digit(*ch)).count();
        if (7..=19).contains(&digits) {
            return Err("This may contain a phone number, payment-card number, or other numeric identifier. It was not saved.".to_owned());
        }
    }

    Ok(content.to_owned())
}

fn awareness_query_terms(text: &str) -> Vec<String> {
    const STOP_WORDS: &[&str] = &[
        "the", "and", "for", "with", "that", "this", "you", "your", "are", "was",
        "were", "have", "has", "had", "from", "into", "about", "what", "when",
        "where", "who", "how", "why", "can", "could", "would", "should", "will",
        "just", "want", "need", "please", "tell", "me", "my", "i", "we", "our",
        "is", "it", "to", "of", "a", "an", "in", "on", "at", "or", "but", "as",
        "be", "do", "does",
    ];
    let mut terms = Vec::new();
    for part in text.split(|character: char| !character.is_alphanumeric()) {
        let term = part.to_lowercase();
        if term.chars().count() < 2 || STOP_WORDS.contains(&term.as_str()) || terms.contains(&term) {
            continue;
        }
        terms.push(term);
        if terms.len() == 8 { break; }
    }
    terms
}

fn clean_memory(content: &str) -> Result<String, String> {
    let content = content.trim();
    if content.is_empty() { return Err("A saved memory cannot be empty.".to_owned()); }
    if content.len() > 4_096 || content.chars().count() > 2_000 {
        return Err("Saved memories must be 2,000 characters or 4 KiB or smaller.".to_owned());
    }
    if content.chars().any(|ch| ch == '\0') {
        return Err("Saved memories cannot contain null characters.".to_owned());
    }
    Ok(content.to_owned())
}

fn clean_title(title: &str) -> Result<String, String> {
    let title = title.trim();
    if title.is_empty() { return Err("Conversation title cannot be empty.".to_owned()); }
    if title.chars().count() > 120 { return Err("Conversation titles must be 120 characters or fewer.".to_owned()); }
    Ok(title.to_owned())
}

fn unix_time() -> i64 {
    SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_secs() as i64
}

#[cfg(test)]
mod tests {
    use super::*;

    fn store() -> ConversationStore {
        ConversationStore::from_connection(Connection::open_in_memory().unwrap()).unwrap()
    }

    #[test]
    fn awareness_source_evidence_returns_only_existing_user_messages() {
        let store = store();
        let conversation = store.create("Source evidence test").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        store.append(conversation.id, "assistant", "That is interesting.").unwrap();
        let messages = store.messages(conversation.id).unwrap();
        let user_message = messages.iter().find(|message| message.role == "user").unwrap();
        let assistant_message = messages.iter().find(|message| message.role == "assistant").unwrap();

        let evidence = store.awareness_source_message(user_message.id).unwrap();
        assert_eq!(evidence.content, "I enjoy astronomy.");
        assert_eq!(evidence.role, "user");
        assert!(store.awareness_source_message(assistant_message.id).is_err());
        assert!(store.awareness_source_message(i64::MAX).is_err());
        assert!(store.awareness_source_message(0).is_err());
    }

    #[test]
    fn creates_edits_lists_and_deletes_explicit_memories() {
        let store = store();
        let created = store.create_memory("I prefer simple explanations.").unwrap();
        assert_eq!(store.list_memories().unwrap()[0].content, "I prefer simple explanations.");
        store.update_memory(created.id, "I prefer short, simple explanations.").unwrap();
        assert_eq!(store.list_memories().unwrap()[0].content, "I prefer short, simple explanations.");
        store.delete_memory(created.id).unwrap();
        assert!(store.list_memories().unwrap().is_empty());
    }

    #[test]
    fn awareness_screening_rejects_urdu_private_markers_and_non_ascii_numeric_identifiers() {
        let rejected = [
            "میرا پاس ورڈ محفوظ رکھیں",
            "میرے بینک اکاؤنٹ کی تفصیل",
            "میرا موبائل نمبر ۰۹۱۲۳۴۵۶۷۸۹ ہے",
            "میرا فون نمبر +۹۲ ۳۰۰ ۱۲۳ ۴۵۶۷ ہے",
            "شناختی کارڈ نمبر ۱۲۳۴۵-۱۲۳۴۵۶۷-۱",
            "میری تاریخ پیدائش درج ہے",
            "نجی پیغام محفوظ کریں",
            "My CNIC number is recorded here",
            "My mobile number is listed here",
            "My prescription should stay private",
        ];
        for content in rejected {
            assert!(
                clean_awareness_content(content).is_err(),
                "sensitive content unexpectedly passed screening: {content}",
            );
        }
    }

    #[test]
    fn awareness_screening_preserves_ordinary_urdu_and_english_facts() {
        let accepted = [
            "مجھے فلکیات اور ستاروں کے بارے میں پڑھنا پسند ہے۔",
            "مجھے اردو اور ٹیکنالوجی سیکھنا پسند ہے۔",
            "I enjoy astronomy and learning Urdu.",
            "My favourite number is 42.",
            "The project milestones are 2026 12 13.",
        ];
        for content in accepted {
            assert!(
                clean_awareness_content(content).is_ok(),
                "ordinary content was unexpectedly rejected: {content}",
            );
        }
    }

    #[test]
    fn awareness_items_support_local_crud_export_and_sensitive_data_rejection() {
        let store = store();
        assert!(store.list_awareness_items().unwrap().is_empty());
        let item = store.create_awareness_item("I enjoy technology and anime.", "interests").unwrap();
        assert_eq!(item.source_type, "user_entered");
        assert_eq!(item.knowledge_type, "observed");
        assert_eq!(item.confidence, 1.0);
        assert_eq!(store.list_awareness_items().unwrap()[0].content, "I enjoy technology and anime.");

        store.update_awareness_item(item.id, "I enjoy technology, anime, and learning.", "preferences").unwrap();
        let updated = store.list_awareness_items().unwrap();
        assert_eq!(updated[0].category, "preferences");
        assert_eq!(updated[0].content, "I enjoy technology, anime, and learning.");

        assert!(store.create_awareness_item("My password: hunter2", "other").is_err());
        assert!(store.create_awareness_item("My email is person@example.com", "other").is_err());
        assert!(store.create_awareness_item("My card is 4111 1111 1111 1111", "other").is_err());
        assert!(store.create_awareness_item("Token: ghp_abcdefghijklmnopqrstuvwxyz", "other").is_err());
        assert!(store.create_awareness_item("My phone number is +92 300 1234567", "other").is_err());
        assert!(store.create_awareness_item("Contact me at person.name+tag@example.co.uk", "other").is_err());
        assert!(store.create_awareness_item("API_KEY=sk_live_example_secret", "other").is_err());
        assert!(store.create_awareness_item("My home address: 12 Example Road", "other").is_err());
        assert!(store.create_awareness_item("Passport number: AB1234567", "other").is_err());
        assert!(store.create_awareness_item("My date of birth is 1990-01-01", "other").is_err());
        assert!(store.create_awareness_item("A harmless fact", "unknown").is_err());

        let export: serde_json::Value = serde_json::from_str(&store.export_awareness_items().unwrap()).unwrap();
        assert_eq!(export["format"], "midSunday-awareness-export");
        assert_eq!(export["formatVersion"], 1);
        assert_eq!(export["items"].as_array().unwrap().len(), 1);

        store.delete_awareness_item(item.id).unwrap();
        assert!(store.list_awareness_items().unwrap().is_empty());
        assert!(store.delete_awareness_item(item.id).is_err());
    }

    #[test]
    fn clear_awareness_items_does_not_clear_saved_memories_or_conversations() {
        let store = store();
        let item = store.create_awareness_item("I like strategy games.", "interests").unwrap();
        store.create_memory("Keep this separate").unwrap();
        let chat = store.create("Keep this chat").unwrap();
        store.append(chat.id, "user", "Hello").unwrap();

        assert_eq!(store.clear_awareness_items().unwrap(), 1);
        assert!(store.list_awareness_items().unwrap().is_empty());
        assert_eq!(store.list_memories().unwrap()[0].content, "Keep this separate");
        assert_eq!(store.list().unwrap()[0].title, "Keep this chat");
        assert_ne!(item.id, 0);
    }

    #[test]
    fn local_database_backup_is_consistent_verified_and_never_overwrites() {
        use std::sync::atomic::{AtomicU64, Ordering};
        static NEXT: AtomicU64 = AtomicU64::new(1);
        let suffix = format!("{}-{}", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed));
        let source_path = std::env::temp_dir().join(format!("midsunday-source-{suffix}.sqlite3"));
        let backup_path = std::env::temp_dir().join(format!("midsunday-backup-{suffix}.sqlite3"));
        let store = ConversationStore::open(&source_path).unwrap();
        let chat = store.create("Backup verification chat").unwrap();
        store.append(chat.id, "user", "A private conversation entry").unwrap();
        store.create_memory("A saved memory entry").unwrap();
        store.create_awareness_item("I enjoy local-first software.", "interests").unwrap();
        let mut settings = AwarenessSettings::default();
        settings.enabled = true;
        settings.use_in_chat = true;
        store.save_awareness_settings(settings).unwrap();

        store.backup_to(&backup_path).unwrap();
        let backup = Connection::open_with_flags(&backup_path, rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY).unwrap();
        let integrity: String = backup.query_row("PRAGMA quick_check(1)", [], |row| row.get(0)).unwrap();
        assert_eq!(integrity, "ok");
        let schema: i64 = backup.pragma_query_value(None, "user_version", |row| row.get(0)).unwrap();
        assert_eq!(schema, 8);
        let conversations: i64 = backup.query_row("SELECT COUNT(*) FROM conversations", [], |row| row.get(0)).unwrap();
        let messages: i64 = backup.query_row("SELECT COUNT(*) FROM conversation_messages", [], |row| row.get(0)).unwrap();
        let memories: i64 = backup.query_row("SELECT COUNT(*) FROM saved_memories", [], |row| row.get(0)).unwrap();
        let awareness: i64 = backup.query_row("SELECT COUNT(*) FROM awareness_items", [], |row| row.get(0)).unwrap();
        assert_eq!((conversations, messages, memories, awareness), (1, 1, 1, 1));
        let manifest: (i64, i64, i64, String, i64, i64, i64, i64) = backup.query_row(
            "SELECT format_version, created_at, schema_version, app_version, conversation_count, message_count, saved_memory_count, awareness_item_count FROM midsunday_backup_manifest WHERE id = 1",
            [],
            |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?, row.get(3)?, row.get(4)?, row.get(5)?, row.get(6)?, row.get(7)?)),
        ).unwrap();
        assert_eq!(manifest.0, 2);
        assert!(manifest.1 > 0);
        assert_eq!(manifest.2, 8);
        assert!(!manifest.3.is_empty());
        assert_eq!((manifest.4, manifest.5, manifest.6, manifest.7), (1, 1, 1, 1));
        drop(backup);
        let verified = ConversationStore::verify_backup_file(&backup_path).unwrap();
        assert_eq!(verified.backup_format_version, Some(2));
        assert!(verified.created_at.unwrap() > 0);
        assert_eq!(verified.app_version.as_deref(), Some(env!("CARGO_PKG_VERSION")));
        let original_backup_bytes = std::fs::read(&backup_path).unwrap();
        let overwrite_error = store.backup_to(&backup_path).unwrap_err();
        assert!(overwrite_error.contains("already exists"));
        assert_eq!(
            std::fs::read(&backup_path).unwrap(),
            original_backup_bytes,
            "a pre-existing destination must remain byte-for-byte unchanged"
        );
        assert!(store.backup_to(&backup_path.with_extension("json")).is_err());

        let missing_parent = std::env::temp_dir()
            .join(format!("midsunday-missing-parent-{}", std::process::id()))
            .join("backup.sqlite3");
        assert!(store.backup_to(&missing_parent).is_err());
        assert!(!missing_parent.exists());

        drop(store);
        let _ = std::fs::remove_file(source_path);
        let _ = std::fs::remove_file(backup_path);
    }

    fn backup_test_path(label: &str, extension: &str) -> std::path::PathBuf {
        use std::sync::atomic::{AtomicU64, Ordering};
        static NEXT: AtomicU64 = AtomicU64::new(1);
        let suffix = format!("{}-{}", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed));
        std::env::temp_dir().join(format!("midsunday-{label}-{suffix}.{extension}"))
    }

    #[test]
    fn restore_guard_can_create_verified_safety_snapshot_without_relocking_database() {
        let store = store();
        let chat = store.create("Pre-restore safety snapshot").unwrap();
        store.append(chat.id, "user", "Existing data must remain recoverable.").unwrap();
        let backup_path = backup_test_path("restore-guard-safety", "sqlite3");

        {
            let restore_guard = store.try_acquire_restore_lock().unwrap();
            restore_guard.backup_to(&backup_path).unwrap();
            let verification = ConversationStore::verify_backup_file(&backup_path).unwrap();
            assert!(verification.valid);
            assert_eq!(verification.backup_format_version, Some(2));
            assert_eq!(verification.conversation_count, 1);
            assert_eq!(verification.message_count, 1);
        }

        assert_eq!(store.list().unwrap().len(), 1, "the snapshot operation must not change live data");
        let _ = std::fs::remove_file(backup_path);
    }

    #[test]
    fn verifies_valid_database_backup_without_modifying_file() {
        let store = store();
        let chat = store.create("Verification fixture").unwrap();
        store.append(chat.id, "user", "Private fixture content").unwrap();
        store.create_memory("Private memory fixture").unwrap();
        store.create_awareness_item("Private Awareness fixture", "interests").unwrap();
        let backup_path = backup_test_path("verify-valid", "sqlite3");

        store.backup_to(&backup_path).unwrap();
        let before = std::fs::read(&backup_path).unwrap();
        let verification = ConversationStore::verify_backup_file(&backup_path).unwrap();
        let after = std::fs::read(&backup_path).unwrap();

        assert!(verification.valid);
        assert_eq!(verification.schema_version, 8);
        assert_eq!(verification.file_size_bytes, before.len() as u64);
        assert_eq!(verification.conversation_count, 1);
        assert_eq!(verification.message_count, 1);
        assert_eq!(verification.saved_memory_count, 1);
        assert_eq!(verification.awareness_item_count, 1);
        assert_eq!(verification.awareness_activity_count, 0);
        assert_eq!(verification.awareness_history_count, 1);
        assert_eq!(verification.awareness_suppression_count, 0);
        assert_eq!(verification.awareness_suggestion_count, 0);
        assert_eq!(verification.app_preference_count, 2);
        assert!(verification.detail.contains("read-only"));
        assert_eq!(before, after, "verification must not modify the backup");

        let _ = std::fs::remove_file(backup_path);
    }

    #[test]
    fn rejects_empty_corrupted_and_wrong_extension_backup_files() {
        let empty_path = backup_test_path("verify-empty", "sqlite3");
        let corrupted_path = backup_test_path("verify-corrupt", "sqlite3");
        let wrong_extension_path = backup_test_path("verify-extension", "db");
        std::fs::write(&empty_path, []).unwrap();
        std::fs::write(&corrupted_path, b"this is not a SQLite database").unwrap();
        std::fs::write(&wrong_extension_path, b"not a backup").unwrap();

        assert!(ConversationStore::verify_backup_file(&empty_path).is_err());
        assert!(ConversationStore::verify_backup_file(&corrupted_path).is_err());
        let extension_error = ConversationStore::verify_backup_file(&wrong_extension_path).unwrap_err();
        assert!(extension_error.contains(".sqlite3"));

        let _ = std::fs::remove_file(empty_path);
        let _ = std::fs::remove_file(corrupted_path);
        let _ = std::fs::remove_file(wrong_extension_path);
    }

    #[test]
    fn rejects_incomplete_and_unsupported_schema_database_backups() {
        let incomplete_path = backup_test_path("verify-incomplete", "sqlite3");
        let unsupported_path = backup_test_path("verify-unsupported", "sqlite3");

        let incomplete = Connection::open(&incomplete_path).unwrap();
        incomplete.pragma_update(None, "user_version", 8).unwrap();
        incomplete.execute_batch("CREATE TABLE conversations (id INTEGER PRIMARY KEY);").unwrap();
        drop(incomplete);

        let unsupported = Connection::open(&unsupported_path).unwrap();
        unsupported.pragma_update(None, "user_version", 99).unwrap();
        drop(unsupported);

        let incomplete_error = ConversationStore::verify_backup_file(&incomplete_path).unwrap_err();
        let unsupported_error = ConversationStore::verify_backup_file(&unsupported_path).unwrap_err();
        assert!(incomplete_error.contains("required midSunday database structures"));
        assert!(unsupported_error.contains("schema version 99"));

        let _ = std::fs::remove_file(incomplete_path);
        let _ = std::fs::remove_file(unsupported_path);
    }

    #[test]
    fn rejects_backup_with_broken_foreign_key_relationships() {
        let backup_path = backup_test_path("verify-foreign-key", "sqlite3");
        let store = store();
        let chat = store.create("Foreign key fixture").unwrap();
        store.append(chat.id, "user", "Private fixture").unwrap();
        store.backup_to(&backup_path).unwrap();

        // Deliberately bypass SQLite's write-time FK enforcement to simulate a damaged archive.
        let writer = Connection::open(&backup_path).unwrap();
        // This fixture intentionally creates corruption; normal application connections keep FK checks enabled.
        writer.pragma_update(None, "foreign_keys", "OFF").unwrap();
        writer.execute(
            "UPDATE conversation_messages SET conversation_id = 9223372036854775807",
            [],
        ).unwrap();
        drop(writer);

        let error = ConversationStore::verify_backup_file(&backup_path).unwrap_err();
        assert!(error.contains("broken record relationships"));
        let _ = std::fs::remove_file(backup_path);
    }

    #[test]
    fn accepts_backup_after_full_integrity_and_foreign_key_checks() {
        let store = store();
        let chat = store.create("Integrity fixture").unwrap();
        store.append(chat.id, "user", "Private fixture").unwrap();
        let backup_path = backup_test_path("verify-full-integrity", "sqlite3");
        store.backup_to(&backup_path).unwrap();

        let verification = ConversationStore::verify_backup_file(&backup_path).unwrap();
        assert!(verification.valid);
        assert!(verification.detail.contains("Full SQLite integrity"));
        assert!(verification.detail.contains("foreign-key"));

        let _ = std::fs::remove_file(backup_path);
    }

    #[test]
    fn rejects_backup_manifest_when_aggregate_counts_do_not_match_database() {
        let backup_path = backup_test_path("manifest-count-mismatch", "sqlite3");
        let store = store();
        let chat = store.create("Manifest test").unwrap();
        store.append(chat.id, "user", "Manifest contents stay private").unwrap();
        store.backup_to(&backup_path).unwrap();

        let writer = Connection::open(&backup_path).unwrap();
        writer.execute("UPDATE midsunday_backup_manifest SET conversation_count = 99 WHERE id = 1", []).unwrap();
        drop(writer);

        let error = ConversationStore::verify_backup_file(&backup_path).unwrap_err();
        assert!(error.contains("manifest is unsupported or does not match"));
        let _ = std::fs::remove_file(backup_path);
    }

    #[test]
    fn rejects_v2_backup_manifest_when_extended_inventory_counts_do_not_match() {
        let backup_path = backup_test_path("manifest-v2-count-mismatch", "sqlite3");
        let store = store();
        store.create_awareness_item("A private fixture", "interests").unwrap();
        store.backup_to(&backup_path).unwrap();

        let writer = Connection::open(&backup_path).unwrap();
        writer.execute(
            "UPDATE midsunday_backup_manifest SET awareness_activity_count = awareness_activity_count + 1 WHERE id = 1",
            [],
        ).unwrap();
        drop(writer);

        let error = ConversationStore::verify_backup_file(&backup_path).unwrap_err();
        assert!(error.contains("version 2 backup inventory does not match"));
        let _ = std::fs::remove_file(backup_path);
    }

    #[test]
    fn accepts_legacy_database_backup_without_manifest() {
        let backup_path = backup_test_path("manifest-legacy", "sqlite3");
        let store = store();
        store.backup_to(&backup_path).unwrap();
        let writer = Connection::open(&backup_path).unwrap();
        writer.execute("DROP TABLE midsunday_backup_manifest", []).unwrap();
        drop(writer);

        let verification = ConversationStore::verify_backup_file(&backup_path).unwrap();
        assert!(verification.valid);
        assert_eq!(verification.backup_format_version, None);
        assert_eq!(verification.created_at, None);
        assert_eq!(verification.app_version, None);
        let _ = std::fs::remove_file(backup_path);
    }

    #[test]
    fn rejects_manifest_views_and_multiple_manifest_rows() {
        let view_path = backup_test_path("manifest-view", "sqlite3");
        let rows_path = backup_test_path("manifest-extra-rows", "sqlite3");
        let store = store();
        store.backup_to(&view_path).unwrap();
        store.backup_to(&rows_path).unwrap();

        let view_writer = Connection::open(&view_path).unwrap();
        view_writer.execute_batch(
            "DROP TABLE midsunday_backup_manifest;
             CREATE VIEW midsunday_backup_manifest AS
             SELECT 1 AS id, 1 AS format_version, 1 AS created_at, 8 AS schema_version,
                    'test' AS app_version, 0 AS conversation_count, 0 AS message_count,
                    0 AS saved_memory_count, 0 AS awareness_item_count;"
        ).unwrap();
        drop(view_writer);

        let rows_writer = Connection::open(&rows_path).unwrap();
        rows_writer.execute_batch(
            "DROP TABLE midsunday_backup_manifest;
             CREATE TABLE midsunday_backup_manifest (
                id INTEGER, format_version INTEGER, created_at INTEGER, schema_version INTEGER,
                app_version TEXT, conversation_count INTEGER, message_count INTEGER,
                saved_memory_count INTEGER, awareness_item_count INTEGER
             );
             INSERT INTO midsunday_backup_manifest VALUES (1, 1, 1, 8, 'test', 0, 0, 0, 0);
             INSERT INTO midsunday_backup_manifest VALUES (2, 1, 1, 8, 'test', 0, 0, 0, 0);"
        ).unwrap();
        drop(rows_writer);

        let view_error = ConversationStore::verify_backup_file(&view_path).unwrap_err();
        let rows_error = ConversationStore::verify_backup_file(&rows_path).unwrap_err();
        assert!(view_error.contains("regular SQLite table"));
        assert!(rows_error.contains("exactly one metadata record"));

        let _ = std::fs::remove_file(view_path);
        let _ = std::fs::remove_file(rows_path);
    }

    #[test]
    fn rejects_unsupported_backup_manifest_version() {
        let backup_path = backup_test_path("manifest-unsupported-version", "sqlite3");
        let store = store();
        store.backup_to(&backup_path).unwrap();

        let writer = Connection::open(&backup_path).unwrap();
        writer.execute("UPDATE midsunday_backup_manifest SET format_version = 99 WHERE id = 1", []).unwrap();
        drop(writer);

        let error = ConversationStore::verify_backup_file(&backup_path).unwrap_err();
        assert!(error.contains("manifest is unsupported or does not match"));
        let _ = std::fs::remove_file(backup_path);
    }

    #[test]
    fn database_health_check_reports_integrity_and_schema_without_content() {
        let store = store();
        let health = store.health_check().unwrap();
        assert_eq!(health.status, "healthy");
        assert_eq!(health.schema_version, 8);
        assert!(health.detail.contains("quick_check"));
        assert!(!health.detail.contains("conversation"));
    }

    #[test]
    fn preferred_name_is_local_persistent_and_validated() {
        let store = store();
        assert_eq!(store.get_user_profile().unwrap(), UserProfile::default());
        let saved = store.save_user_profile(UserProfile {
            preferred_name: "  Hasan  ".to_owned(),
            use_name: true,
        }).unwrap();
        assert_eq!(saved.preferred_name, "Hasan");
        assert!(saved.use_name);
        assert_eq!(store.get_user_profile().unwrap(), saved);
        let disabled = store.save_user_profile(UserProfile {
            preferred_name: String::new(),
            use_name: true,
        }).unwrap();
        assert!(!disabled.use_name);
        assert!(store.save_user_profile(UserProfile {
            preferred_name: "H".repeat(49),
            use_name: true,
        }).is_err());
    }

    #[test]
    fn awareness_settings_are_off_by_default_and_each_source_preference_persists() {
        let store = store();
        assert_eq!(store.get_awareness_settings().unwrap(), AwarenessSettings::default());
        let saved = store.save_awareness_settings(AwarenessSettings {
            enabled: true, learn_conversations: true, learn_searches: false, use_in_chat: false, excluded_categories: Vec::new(),
        }).unwrap();
        assert_eq!(store.get_awareness_settings().unwrap(), saved);
        let paused = store.save_awareness_settings(AwarenessSettings {
            enabled: false, learn_conversations: true, learn_searches: false, use_in_chat: false, excluded_categories: Vec::new(),
        }).unwrap();
        assert!(!paused.enabled);
        assert!(paused.learn_conversations);
        assert!(!paused.learn_searches);
        assert_eq!(store.get_awareness_settings().unwrap(), paused);
    }

    #[test]
    fn awareness_schema_stores_activity_metadata_without_raw_activity_content() {
        let store = store();
        let connection = store.lock().unwrap();
        let item_columns: Vec<String> = {
            let mut statement = connection.prepare("PRAGMA table_info(awareness_items)").unwrap();
            statement.query_map([], |row| row.get(1)).unwrap().collect::<Result<Vec<_>, _>>().unwrap()
        };
        let activity_columns: Vec<String> = {
            let mut statement = connection.prepare("PRAGMA table_info(awareness_activity)").unwrap();
            statement.query_map([], |row| row.get(1)).unwrap().collect::<Result<Vec<_>, _>>().unwrap()
        };
        assert!(item_columns.contains(&"content".to_owned()));
        assert!(!activity_columns.contains(&"content".to_owned()));
        assert!(!activity_columns.contains(&"raw_text".to_owned()));
    }

    #[test]
    fn migrates_schema_v2_without_losing_existing_memories() {
        let connection = Connection::open_in_memory().unwrap();
        connection.execute_batch(
            "CREATE TABLE conversations (id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL);
             CREATE TABLE conversation_messages (id INTEGER PRIMARY KEY AUTOINCREMENT, conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE, role TEXT NOT NULL CHECK(role IN ('user', 'assistant')), content TEXT NOT NULL, created_at INTEGER NOT NULL);
             CREATE INDEX idx_conversation_messages_order ON conversation_messages(conversation_id, id);
             CREATE INDEX idx_conversations_updated ON conversations(updated_at DESC);
             CREATE TABLE saved_memories (id INTEGER PRIMARY KEY AUTOINCREMENT, content TEXT NOT NULL, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL);
             CREATE INDEX idx_saved_memories_updated ON saved_memories(updated_at DESC, id DESC);
             CREATE TABLE app_preferences (key TEXT PRIMARY KEY, value TEXT NOT NULL);
             INSERT INTO saved_memories(content, created_at, updated_at) VALUES('Keep my existing fact', 1, 1);
             INSERT INTO app_preferences(key, value) VALUES('memory_enabled', 'true');
             PRAGMA user_version = 2;"
        ).unwrap();
        let store = ConversationStore::from_connection(connection).unwrap();
        assert_eq!(store.list_memories().unwrap()[0].content, "Keep my existing fact");
        assert!(store.memory_enabled().unwrap());
        assert_eq!(store.get_awareness_settings().unwrap(), AwarenessSettings::default());
        let version: i64 = store.lock().unwrap().pragma_query_value(None, "user_version", |row| row.get(0)).unwrap();
        assert_eq!(version, 8);
    }

    #[test]
    fn awareness_history_tracks_management_without_storing_item_text() {
        let store = store();
        let item = store.create_awareness_item("I like strategy games.", "interests").unwrap();
        store.update_awareness_item(item.id, "I like strategy and puzzle games.", "preferences").unwrap();
        store.export_awareness_items().unwrap();
        store.delete_awareness_item(item.id).unwrap();

        let history = store.list_awareness_history().unwrap();
        assert_eq!(history.iter().map(|entry| entry.event_type.as_str()).collect::<Vec<_>>(),
            vec!["deleted", "exported", "updated", "added"]);
        assert_eq!(history[0].awareness_item_id, Some(item.id));
        assert_eq!(history[0].category.as_deref(), Some("preferences"));
        assert_eq!(history[3].category.as_deref(), Some("interests"));

        let connection = store.lock().unwrap();
        let columns: Vec<String> = {
            let mut statement = connection.prepare("PRAGMA table_info(awareness_history)").unwrap();
            statement.query_map([], |row| row.get(1)).unwrap().collect::<Result<Vec<_>, _>>().unwrap()
        };
        assert!(!columns.contains(&"content".to_owned()));
        assert!(!columns.contains(&"raw_text".to_owned()));
    }

    #[test]
    fn clearing_awareness_history_does_not_delete_awareness_items() {
        let store = store();
        store.create_awareness_item("I like science.", "interests").unwrap();
        assert_eq!(store.clear_awareness_history().unwrap(), 1);
        assert!(store.list_awareness_history().unwrap().is_empty());
        assert_eq!(store.list_awareness_items().unwrap().len(), 1);
    }

    #[test]
    fn deleted_awareness_content_is_fingerprint_suppressed_without_retaining_raw_text() {
        let store = store();
        let content = "I enjoy strategy games and science fiction.";
        let item = store.create_awareness_item(content, "interests").unwrap();
        assert!(!store.is_awareness_suppressed(content).unwrap());
        store.delete_awareness_item(item.id).unwrap();
        assert!(store.is_awareness_suppressed("  I ENJOY strategy games and science fiction.  ").unwrap());
        assert!(store.list_awareness_items().unwrap().is_empty());
        assert_eq!(store.list_awareness_suppressions().unwrap().len(), 1);

        let connection = store.lock().unwrap();
        let columns: Vec<String> = {
            let mut statement = connection.prepare("PRAGMA table_info(awareness_suppressions)").unwrap();
            statement.query_map([], |row| row.get(1)).unwrap().collect::<Result<Vec<_>, _>>().unwrap()
        };
        assert!(!columns.contains(&"content".to_owned()));
        assert!(!columns.contains(&"raw_text".to_owned()));
        let stored_hash: String = connection.query_row(
            "SELECT content_hash FROM awareness_suppressions", [], |row| row.get(0)
        ).unwrap();
        assert_eq!(stored_hash.len(), 64);
        assert!(!stored_hash.contains("strategy"));
        drop(connection);

        // Deliberate user entry is always allowed; suppression is for future automatic ingestion.
        store.create_awareness_item(content, "interests").unwrap();
        assert_eq!(store.list_awareness_items().unwrap().len(), 1);
        assert_eq!(store.clear_awareness_suppressions().unwrap(), 1);
        assert!(!store.is_awareness_suppressed(content).unwrap());
    }

    #[test]
    fn editing_and_clearing_awareness_items_suppress_replaced_information() {
        let store = store();
        let item = store.create_awareness_item("I like racing games.", "interests").unwrap();
        store.update_awareness_item(item.id, "I prefer puzzle games.", "preferences").unwrap();
        assert!(store.is_awareness_suppressed("I like racing games.").unwrap());
        assert!(!store.is_awareness_suppressed("I prefer puzzle games.").unwrap());
        assert_eq!(store.clear_awareness_items().unwrap(), 1);
        assert!(store.is_awareness_suppressed("I prefer puzzle games.").unwrap());
        assert_eq!(store.list_awareness_suppressions().unwrap().len(), 2);
    }

    #[test]
    fn memory_is_disabled_by_default_and_preference_persists() {
        let store = store();
        assert!(!store.memory_enabled().unwrap());
        assert!(store.set_memory_enabled(true).unwrap());
        assert!(store.memory_enabled().unwrap());
        assert!(!store.set_memory_enabled(false).unwrap());
        assert!(!store.memory_enabled().unwrap());
    }

    #[test]
    fn imports_memory_export_without_overwriting_and_skips_exact_duplicates() {
        let source = store();
        source.create_memory("Remember my preferred language").unwrap();
        source.create_memory("I enjoy science fiction").unwrap();
        let backup = source.export_memories().unwrap();

        let destination = store();
        destination.create_memory("Existing local fact").unwrap();
        let first = destination.import_memories(&backup).unwrap();
        assert_eq!(first.imported, 2);
        assert_eq!(first.skipped_duplicates, 0);
        let second = destination.import_memories(&backup).unwrap();
        assert_eq!(second.imported, 0);
        assert_eq!(second.skipped_duplicates, 2);
        let memories = destination.list_memories().unwrap();
        assert_eq!(memories.len(), 3);
        assert!(memories.iter().any(|item| item.content == "Existing local fact"));
    }

    #[test]
    fn rejects_invalid_memory_export_without_partial_import() {
        let destination = store();
        let backup = serde_json::json!({
            "format": "midSunday-memory-export",
            "formatVersion": 1,
            "exportedAt": 1,
            "memories": [
                {"id": 1, "content": "A valid fact", "createdAt": 1, "updatedAt": 1},
                {"id": 2, "content": "   ", "createdAt": 1, "updatedAt": 1}
            ]
        }).to_string();
        assert!(destination.import_memories(&backup).is_err());
        assert!(destination.list_memories().unwrap().is_empty());
    }

    #[test]
    fn rejects_unsupported_memory_export_versions_and_repeated_ids() {
        let destination = store();
        let unsupported = serde_json::json!({
            "format": "midSunday-memory-export", "formatVersion": 2,
            "memories": []
        }).to_string();
        assert!(destination.import_memories(&unsupported).is_err());
        let repeated = serde_json::json!({
            "format": "midSunday-memory-export", "formatVersion": 1,
            "memories": [
                {"id": 1, "content": "One", "createdAt": 1, "updatedAt": 1},
                {"id": 1, "content": "Two", "createdAt": 2, "updatedAt": 2}
            ]
        }).to_string();
        assert!(destination.import_memories(&repeated).is_err());
        assert!(destination.list_memories().unwrap().is_empty());
    }

    #[test]
    fn saved_memory_fts_search_supports_paging_and_tracks_changes() {
        let store = store();
        for index in 0..31 {
            store.create_memory(&format!("Astronomy note number {index}")).unwrap();
        }
        store.create_memory("Cooking and family recipes").unwrap();
        let first = store.search_memories("astronomy", 0).unwrap();
        assert_eq!(first.total, 31);
        assert_eq!(first.items.len(), 25);
        let second = store.search_memories("astronomy", 25).unwrap();
        assert_eq!(second.total, 31);
        assert_eq!(second.items.len(), 6);
        let target = first.items[0].clone();
        store.update_memory(target.id, "Gardening and astronomy are interesting").unwrap();
        assert_eq!(store.search_memories("astronomy", 0).unwrap().total, 31);
        store.delete_memory(target.id).unwrap();
        assert_eq!(store.search_memories("astronomy", 0).unwrap().total, 30);
        assert_eq!(store.search_memories("recipes", 0).unwrap().total, 1);
        store.clear_memories().unwrap();
        assert_eq!(store.search_memories("astronomy", 0).unwrap().total, 0);
    }

    #[test]
    fn saved_memory_search_treats_user_query_as_literal_terms() {
        let store = store();
        store.create_memory("I enjoy science fiction and astronomy").unwrap();
        store.create_memory("I enjoy cooking").unwrap();
        assert_eq!(store.search_memories("science AND fiction", 0).unwrap().total, 1);
        assert_eq!(store.search_memories("science OR cooking", 0).unwrap().total, 0);
        assert!(store.search_memories("!!!", 0).is_err());
        assert!(store.search_memories(&"x".repeat(257), 0).is_err());
    }

    #[test]
    fn validates_memory_size_and_exports_without_an_arbitrary_count_limit() {
        let store = store();
        assert!(store.create_memory("  ").is_err());
        assert!(store.create_memory(&"x".repeat(4_097)).is_err());
        for index in 0..125 {
            store.create_memory(&format!("Memory {index}")).unwrap();
        }
        assert_eq!(store.list_memories().unwrap().len(), 125);
        let export: serde_json::Value = serde_json::from_str(&store.export_memories().unwrap()).unwrap();
        assert_eq!(export["format"], "midSunday-memory-export");
        assert_eq!(export["formatVersion"], 1);
        assert_eq!(export["memories"].as_array().unwrap().len(), 125);
        assert_eq!(store.clear_memories().unwrap(), 125);
        assert!(store.list_memories().unwrap().is_empty());
    }

    #[test]
    fn creates_lists_and_renames_conversations() {
        let store = store();
        let created = store.create("A useful conversation").unwrap();
        assert_eq!(store.list().unwrap()[0].title, "A useful conversation");
        store.rename(created.id, "A renamed conversation").unwrap();
        assert_eq!(store.list().unwrap()[0].title, "A renamed conversation");
    }

    #[test]
    fn saves_messages_in_order_and_rejects_invalid_content() {
        let store = store();
        let conversation = store.create("Test").unwrap();
        store.append(conversation.id, "user", "Hello").unwrap();
        store.append(conversation.id, "assistant", "Hi there").unwrap();
        let messages = store.messages(conversation.id).unwrap();
        assert_eq!(messages.iter().map(|message| message.content.as_str()).collect::<Vec<_>>(), vec!["Hello", "Hi there"]);
        assert!(store.append(conversation.id, "system", "not allowed").is_err());
        assert!(store.append(conversation.id, "user", "  ").is_err());
        assert!(store.append(conversation.id, "user", &"x".repeat(32_769)).is_err());
    }

    #[test]
    fn conversation_updated_timestamp_never_moves_backwards() {
        let store = store();
        let conversation = store.create("Clock rollback").unwrap();
        let future_timestamp = 9_999_999_999_i64;
        store.lock().unwrap().execute(
            "UPDATE conversations SET updated_at = ?1 WHERE id = ?2",
            params![future_timestamp, conversation.id],
        ).unwrap();

        store.append(conversation.id, "user", "A new message").unwrap();
        assert_eq!(store.list().unwrap()[0].updated_at, future_timestamp);

        store.rename(conversation.id, "Renamed after clock rollback").unwrap();
        let updated = store.list().unwrap().remove(0);
        assert_eq!(updated.title, "Renamed after clock rollback");
        assert_eq!(updated.updated_at, future_timestamp);
    }

    #[test]
    fn deleting_conversation_cascades_to_messages() {
        let store = store();
        let conversation = store.create("Delete me").unwrap();
        store.append(conversation.id, "user", "Private text").unwrap();
        store.delete(conversation.id).unwrap();
        assert!(store.list().unwrap().is_empty());
        assert!(store.messages(conversation.id).unwrap().is_empty());
    }

    #[test]
    fn conversation_awareness_requires_an_existing_source_message() {
        let store = store();
        store.save_awareness_settings(AwarenessSettings { enabled: true, learn_conversations: true, ..AwarenessSettings::default() }).unwrap();
        assert!(store.create_awareness_suggestion("I enjoy astronomy.", "interests", "conversation", None, "inferred", 0.8).is_err());
        assert!(store.create_awareness_suggestion("I enjoy astronomy.", "interests", "conversation", Some(999), "inferred", 0.8).is_err());
        assert!(store.record_learned_awareness_item("I enjoy astronomy.", "interests", "conversation", Some(999), "inferred", 0.8).is_err());
        assert!(store.list_awareness_suggestions().unwrap().is_empty());
        assert!(store.list_awareness_items().unwrap().is_empty());
    }

    #[test]
    fn awareness_approval_rechecks_settings_and_deleted_sources_without_partial_save() {
        let store = store();
        let conversation = store.create("Source").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let message = store.messages(conversation.id).unwrap().remove(0);
        store.save_awareness_settings(AwarenessSettings { enabled: true, learn_conversations: true, ..AwarenessSettings::default() }).unwrap();
        let suggestion = store.create_awareness_suggestion("I enjoy astronomy.", "interests", "conversation", Some(message.id), "inferred", 0.8).unwrap().unwrap();
        store.save_awareness_settings(AwarenessSettings::default()).unwrap();
        assert!(store.approve_awareness_suggestion(suggestion.id).is_err());
        assert_eq!(store.list_awareness_suggestions().unwrap().len(), 1);
        assert!(store.list_awareness_items().unwrap().is_empty());
        store.save_awareness_settings(AwarenessSettings { enabled: true, learn_conversations: true, ..AwarenessSettings::default() }).unwrap();
        store.delete(conversation.id).unwrap();
        assert!(store.approve_awareness_suggestion(suggestion.id).is_err());
        assert!(store.list_awareness_items().unwrap().is_empty());
    }

    #[test]
    fn rejecting_awareness_suggestion_suppresses_and_removes_it() {
        let store = store();
        let conversation = store.create("Source").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let message = store.messages(conversation.id).unwrap().remove(0);
        store.save_awareness_settings(AwarenessSettings { enabled: true, learn_conversations: true, ..AwarenessSettings::default() }).unwrap();
        let suggestion = store.create_awareness_suggestion("I enjoy astronomy.", "interests", "conversation", Some(message.id), "inferred", 0.8).unwrap().unwrap();
        store.reject_awareness_suggestion(suggestion.id).unwrap();
        assert!(store.list_awareness_suggestions().unwrap().is_empty());
        assert!(store.record_learned_awareness_item("I enjoy astronomy.", "interests", "conversation", Some(message.id), "inferred", 0.8).unwrap().is_none());
    }

    #[test]
    fn deleting_conversation_also_deletes_derived_awareness_and_pending_suggestions() {
        let store = store();
        let conversation = store.create("Source conversation").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let message = store.messages(conversation.id).unwrap().remove(0);
        store.save_awareness_settings(AwarenessSettings {
            enabled: true, learn_conversations: true, ..AwarenessSettings::default()
        }).unwrap();
        let learned = store.record_learned_awareness_item(
            "I enjoy astronomy.", "interests", "conversation", Some(message.id), "inferred", 0.8
        ).unwrap().unwrap();
        let suggestion = store.create_awareness_suggestion(
            "I enjoy looking at stars.", "interests", "conversation", Some(message.id), "inferred", 0.7
        ).unwrap().unwrap();

        store.delete(conversation.id).unwrap();

        assert!(store.messages(conversation.id).unwrap().is_empty());
        assert!(store.list_awareness_items().unwrap().iter().all(|item| item.id != learned.id));
        assert!(store.list_awareness_suggestions().unwrap().iter().all(|item| item.id != suggestion.id));
        assert!(store.list_awareness_history().unwrap().iter().any(|entry|
            entry.event_type == "deleted" && entry.awareness_item_id == Some(learned.id)
        ));
    }

    #[test]
    fn clearing_conversations_removes_all_conversation_derived_awareness() {
        let store = store();
        let conversation = store.create("Source conversation").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let message = store.messages(conversation.id).unwrap().remove(0);
        store.save_awareness_settings(AwarenessSettings {
            enabled: true, learn_conversations: true, ..AwarenessSettings::default()
        }).unwrap();
        store.record_learned_awareness_item(
            "I enjoy astronomy.", "interests", "conversation", Some(message.id), "inferred", 0.8
        ).unwrap().unwrap();

        assert_eq!(store.clear_all().unwrap(), 1);
        assert!(store.list_awareness_items().unwrap().is_empty());
        assert!(store.list_awareness_suggestions().unwrap().is_empty());
    }

    #[test]
    fn searches_titles_and_message_content_with_literal_wildcards_and_a_bounded_limit() {
        let store = store();
        let first = store.create("Astronomy notes").unwrap();
        store.append(first.id, "user", "I enjoy looking at Jupiter.").unwrap();
        let second = store.create("Weekend plans").unwrap();
        store.append(second.id, "assistant", "Remember the 100% complete checklist.").unwrap();
        store.create("Unrelated chat").unwrap();

        assert_eq!(store.search("astronomy", 20).unwrap().iter().map(|item| item.id).collect::<Vec<_>>(), vec![first.id]);
        assert_eq!(store.search("Jupiter", 20).unwrap().iter().map(|item| item.id).collect::<Vec<_>>(), vec![first.id]);
        assert_eq!(store.search("100%", 20).unwrap().iter().map(|item| item.id).collect::<Vec<_>>(), vec![second.id]);
        assert!(store.search("x", 20).is_err());
        assert!(store.search("ok", 0).unwrap().len() <= 1);
    }

    #[test]
    fn rejects_empty_or_overlong_titles() {
        let store = store();
        assert!(store.create("  ").is_err());
        assert!(store.create(&"x".repeat(121)).is_err());
    }

    #[test]
    fn upgrades_existing_unversioned_conversation_database_without_losing_data() {
        let connection = Connection::open_in_memory().unwrap();
        connection.execute_batch(
            "PRAGMA foreign_keys = ON;
             CREATE TABLE conversations (
               id INTEGER PRIMARY KEY AUTOINCREMENT,
               title TEXT NOT NULL,
               created_at INTEGER NOT NULL,
               updated_at INTEGER NOT NULL
             );
             CREATE TABLE conversation_messages (
               id INTEGER PRIMARY KEY AUTOINCREMENT,
               conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,
               role TEXT NOT NULL CHECK(role IN ('user', 'assistant')),
               content TEXT NOT NULL,
               created_at INTEGER NOT NULL
             );
             CREATE INDEX idx_conversation_messages_order ON conversation_messages(conversation_id, id);
             CREATE INDEX idx_conversations_updated ON conversations(updated_at DESC);
             INSERT INTO conversations(title, created_at, updated_at) VALUES('Existing chat', 1, 1);
             INSERT INTO conversation_messages(conversation_id, role, content, created_at) VALUES(1, 'user', 'Keep this', 1);"
        ).unwrap();
        let store = ConversationStore::from_connection(connection).unwrap();
        assert_eq!(store.list().unwrap()[0].title, "Existing chat");
        assert_eq!(store.messages(1).unwrap()[0].content, "Keep this");
        let version: i64 = store.lock().unwrap()
            .pragma_query_value(None, "user_version", |row| row.get(0)).unwrap();
        assert_eq!(version, 8);
        assert!(!store.memory_enabled().unwrap());
        assert_eq!(store.get_awareness_settings().unwrap(), AwarenessSettings::default());
        assert!(store.list_memories().unwrap().is_empty());
        assert!(store.list_memories().unwrap().is_empty());
    }

    #[test]
    fn exports_conversations_with_versioned_metadata_and_messages() {
        let store = store();
        let conversation = store.create("Export me").unwrap();
        store.append(conversation.id, "user", "Hello export").unwrap();
        let json = store.export_json().unwrap();
        let parsed: serde_json::Value = serde_json::from_str(&json).unwrap();
        assert_eq!(parsed["format"], "midSunday-conversation-export");
        assert_eq!(parsed["formatVersion"], 1);
        assert_eq!(parsed["conversations"][0]["title"], "Export me");
        assert_eq!(parsed["conversations"][0]["messages"][0]["content"], "Hello export");
    }


    #[test]
    fn imports_backup_and_remaps_identifiers_without_overwriting_existing_chats() {
        let store = store();
        let existing = store.create("Keep existing").unwrap();
        store.append(existing.id, "user", "Do not replace me").unwrap();
        let backup = serde_json::json!({
            "format": "midSunday-conversation-export",
            "formatVersion": 1,
            "exportedAt": 10,
            "conversations": [{
                "id": 77, "title": "Imported chat", "createdAt": 2, "updatedAt": 3,
                "messages": [{"id": 88, "conversationId": 77, "role": "user", "content": "Imported safely", "createdAt": 3}]
            }]
        }).to_string();
        let result = store.import_json(&backup).unwrap();
        assert_eq!(result.imported, 1);
        assert_eq!(result.skipped_duplicates, 0);
        let items = store.list().unwrap();
        assert_eq!(items.len(), 2);
        let imported = items.iter().find(|item| item.title == "Imported chat").unwrap();
        assert_ne!(imported.id, 77);
        assert_eq!(store.messages(imported.id).unwrap()[0].content, "Imported safely");
        assert_eq!(store.messages(existing.id).unwrap()[0].content, "Do not replace me");
    }

    #[test]
    fn repeated_import_skips_exact_duplicates() {
        let store = store();
        let backup = serde_json::json!({
            "format": "midSunday-conversation-export", "formatVersion": 1, "exportedAt": 10,
            "conversations": [{
                "id": 7, "title": "Same chat", "createdAt": 2, "updatedAt": 3,
                "messages": [{"id": 8, "conversationId": 7, "role": "user", "content": "Same message", "createdAt": 3}]
            }]
        }).to_string();
        assert_eq!(store.import_json(&backup).unwrap().imported, 1);
        let second = store.import_json(&backup).unwrap();
        assert_eq!(second.imported, 0);
        assert_eq!(second.skipped_duplicates, 1);
        assert_eq!(store.list().unwrap().len(), 1);
    }

    #[test]
    fn rejects_invalid_backup_without_partially_importing() {
        let store = store();
        store.create("Already here").unwrap();
        let backup = serde_json::json!({
            "format": "midSunday-conversation-export", "formatVersion": 1, "exportedAt": 10,
            "conversations": [
                {"id": 7, "title": "Would be valid", "createdAt": 2, "updatedAt": 3, "messages": []},
                {"id": 8, "title": "Invalid", "createdAt": 2, "updatedAt": 3,
                 "messages": [{"id": 9, "conversationId": 999, "role": "system", "content": "Bad", "createdAt": 3}]}
            ]
        }).to_string();
        assert!(store.import_json(&backup).is_err());
        assert_eq!(store.list().unwrap().len(), 1);
        assert_eq!(store.list().unwrap()[0].title, "Already here");
    }

    #[test]
    fn rejects_message_identifiers_repeated_across_imported_conversations_without_partial_import() {
        let store = store();
        let backup = serde_json::json!({
            "format": "midSunday-conversation-export", "formatVersion": 1, "exportedAt": 10,
            "conversations": [
                {"id": 7, "title": "First", "createdAt": 2, "updatedAt": 3,
                 "messages": [{"id": 99, "conversationId": 7, "role": "user", "content": "First message", "createdAt": 3}]},
                {"id": 8, "title": "Second", "createdAt": 2, "updatedAt": 3,
                 "messages": [{"id": 99, "conversationId": 8, "role": "assistant", "content": "Second message", "createdAt": 3}]}
            ]
        }).to_string();

        let error = store.import_json(&backup).unwrap_err();
        assert!(error.contains("repeated message identifier"));
        assert!(store.list().unwrap().is_empty());
    }

    #[test]
    fn import_trims_titles_and_round_trips_exported_backups() {
        let source = store();
        let conversation = source.create("Round trip").unwrap();
        source.append(conversation.id, "user", "Keep this message").unwrap();
        let backup = source.export_json().unwrap();

        let destination = store();
        let result = destination.import_json(&backup).unwrap();
        assert_eq!(result.imported, 1);
        assert_eq!(destination.list().unwrap()[0].title, "Round trip");
        assert_eq!(destination.messages(destination.list().unwrap()[0].id).unwrap()[0].content, "Keep this message");

        let padded = serde_json::json!({
            "format": "midSunday-conversation-export", "formatVersion": 1, "exportedAt": 10,
            "conversations": [{
                "id": 42, "title": "  Trim this title  ", "createdAt": 2, "updatedAt": 3,
                "messages": []
            }]
        }).to_string();
        let imported = destination.import_json(&padded).unwrap();
        assert_eq!(imported.imported, 1);
        assert!(destination.list().unwrap().iter().any(|item| item.title == "Trim this title"));
    }

    #[test]
    fn rejects_invalid_conversation_timestamps_and_titles_before_import() {
        let store = store();
        let invalid_timestamp = serde_json::json!({
            "format": "midSunday-conversation-export", "formatVersion": 1, "exportedAt": 10,
            "conversations": [{
                "id": 1, "title": "Valid", "createdAt": 5, "updatedAt": 4, "messages": []
            }]
        }).to_string();
        assert!(store.import_json(&invalid_timestamp).is_err());

        let invalid_title = serde_json::json!({
            "format": "midSunday-conversation-export", "formatVersion": 1, "exportedAt": 10,
            "conversations": [{
                "id": 1, "title": "   ", "createdAt": 1, "updatedAt": 1, "messages": []
            }]
        }).to_string();
        assert!(store.import_json(&invalid_title).is_err());
        assert!(store.list().unwrap().is_empty());
    }

    #[test]
    fn rejects_unsupported_backup_version() {
        let store = store();
        let backup = r#"{"format":"midSunday-conversation-export","formatVersion":99,"exportedAt":1,"conversations":[]}"#;
        assert!(store.import_json(backup).is_err());
        assert!(store.list().unwrap().is_empty());
    }

    #[test]
    fn clearing_history_removes_all_conversations_and_messages() {
        let store = store();
        let first = store.create("First").unwrap();
        let second = store.create("Second").unwrap();
        store.append(first.id, "user", "Private one").unwrap();
        store.append(second.id, "assistant", "Private two").unwrap();
        assert_eq!(store.clear_all().unwrap(), 2);
        assert!(store.list().unwrap().is_empty());
        assert!(store.messages(first.id).unwrap().is_empty());
    }
    #[test]
    fn automatic_awareness_ingestion_obeys_master_source_category_and_suppression_controls() {
        let store = store();
        let conversation = store.create("Learning source").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let source_id = store.messages(conversation.id).unwrap()[0].id;

        // Old and default settings remain opt-in: no learning before consent.
        assert!(store.record_learned_awareness_item(
            "I enjoy astronomy.", "interests", "conversation", Some(source_id), "inferred", 0.7
        ).unwrap().is_none());

        let mut settings = AwarenessSettings::default();
        settings.enabled = true;
        settings.learn_conversations = true;
        settings.learn_searches = false;
        settings.excluded_categories = vec!["goals".to_owned()];
        store.save_awareness_settings(settings).unwrap();

        // A source with its own switch OFF and a category excluded by the user
        // are both rejected without creating an item.
        assert!(store.record_learned_awareness_item(
            "I searched for astronomy.", "interests", "in_app_search", Some(2), "observed", 1.0
        ).unwrap().is_none());
        assert!(store.record_learned_awareness_item(
            "I want to learn astronomy.", "goals", "conversation", Some(3), "inferred", 0.8
        ).unwrap().is_none());
        assert!(store.list_awareness_items().unwrap().is_empty());

        let learned = store.record_learned_awareness_item(
            "I enjoy astronomy.", "interests", "conversation", Some(source_id), "inferred", 0.7
        ).unwrap().unwrap();
        assert_eq!(learned.source_type, "conversation");
        assert_eq!(learned.source_record_id, Some(source_id));
        assert_eq!(learned.knowledge_type, "inferred");

        // Deletion creates a fingerprint; automatic ingestion cannot recreate it.
        store.delete_awareness_item(learned.id).unwrap();
        assert!(store.record_learned_awareness_item(
            "I enjoy astronomy.", "interests", "conversation", Some(source_id), "inferred", 0.7
        ).unwrap().is_none());
        assert!(store.list_awareness_items().unwrap().is_empty());
    }

    #[test]
    fn awareness_suggestions_require_opt_in_and_category_allowance() {
        let store = store();
        let conversation = store.create("Suggestion source").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let source_id = store.messages(conversation.id).unwrap()[0].id;
        assert!(store.create_awareness_suggestion(
            "I enjoy astronomy.", "interests", "conversation", Some(source_id), "inferred", 0.8
        ).unwrap().is_none());
        store.save_awareness_settings(AwarenessSettings {
            enabled: true, learn_conversations: true, learn_searches: false, use_in_chat: false,
            excluded_categories: vec!["goals".to_owned()],
        }).unwrap();
        assert!(store.create_awareness_suggestion(
            "I enjoy astronomy.", "interests", "conversation", Some(source_id), "inferred", 0.8
        ).unwrap().is_some());
        assert!(store.create_awareness_suggestion(
            "I want to learn astronomy.", "goals", "conversation", Some(source_id), "inferred", 0.8
        ).unwrap().is_none());
        assert_eq!(store.list_awareness_suggestions().unwrap().len(), 1);
    }

    #[test]
    fn approving_awareness_suggestion_promotes_only_after_opt_in() {
        let store = store();
        let conversation = store.create("Approval source").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let source_id = store.messages(conversation.id).unwrap()[0].id;
        store.save_awareness_settings(AwarenessSettings {
            enabled: true, learn_conversations: true, ..AwarenessSettings::default()
        }).unwrap();
        let suggestion = store.create_awareness_suggestion(
            "I enjoy astronomy.", "interests", "conversation", Some(source_id), "inferred", 0.8
        ).unwrap().unwrap();
        let item = store.approve_awareness_suggestion(suggestion.id).unwrap();
        assert_eq!(item.content, "I enjoy astronomy.");
        assert!(store.list_awareness_suggestions().unwrap().is_empty());
        assert_eq!(store.list_awareness_items().unwrap().len(), 1);
    }

    #[test]
    fn rejecting_awareness_suggestion_creates_relearning_exclusion() {
        let store = store();
        let conversation = store.create("Rejection source").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let source_id = store.messages(conversation.id).unwrap()[0].id;
        store.save_awareness_settings(AwarenessSettings {
            enabled: true, learn_conversations: true, ..AwarenessSettings::default()
        }).unwrap();
        let suggestion = store.create_awareness_suggestion(
            "I enjoy astronomy.", "interests", "conversation", Some(source_id), "inferred", 0.8
        ).unwrap().unwrap();
        store.reject_awareness_suggestion(suggestion.id).unwrap();
        assert!(store.list_awareness_suggestions().unwrap().is_empty());
        assert_eq!(store.list_awareness_suppressions().unwrap().len(), 1);
        assert!(store.create_awareness_suggestion(
            "I enjoy astronomy.", "interests", "conversation", Some(source_id), "inferred", 0.8
        ).unwrap().is_none());
    }

    #[test]
    fn awareness_learning_activity_tracks_observed_approved_and_rejected_sources() {
        let store = store();
        let conversation = store.create("Awareness activity lifecycle").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy and stargazing.").unwrap();
        store.append(conversation.id, "user", "I prefer concise explanations.").unwrap();
        let sources = store.messages(conversation.id).unwrap();
        store.save_awareness_settings(AwarenessSettings {
            enabled: true,
            learn_conversations: true,
            ..AwarenessSettings::default()
        }).unwrap();

        let approved = store.create_awareness_suggestion(
            "I enjoy astronomy and stargazing.", "interests", "conversation",
            Some(sources[0].id), "observed", 0.95,
        ).unwrap().unwrap();
        let observed = store.list_awareness_activity().unwrap();
        assert_eq!(observed.len(), 1);
        assert_eq!(observed[0].activity_type, "observed");
        assert_eq!(observed[0].source_type, "conversation");
        assert_eq!(observed[0].source_record_id, Some(sources[0].id));
        assert_eq!(observed[0].awareness_item_id, None);

        let item = store.approve_awareness_suggestion(approved.id).unwrap();
        let second = store.create_awareness_suggestion(
            "I prefer concise explanations.", "preferences", "conversation",
            Some(sources[1].id), "observed", 0.9,
        ).unwrap().unwrap();
        store.reject_awareness_suggestion(second.id).unwrap();

        let activity = store.list_awareness_activity().unwrap();
        assert_eq!(activity.len(), 4);
        assert!(activity.iter().any(|entry|
            entry.activity_type == "learned"
                && entry.source_record_id == Some(sources[0].id)
                && entry.awareness_item_id == Some(item.id)
        ));
        assert!(activity.iter().any(|entry|
            entry.activity_type == "excluded"
                && entry.source_record_id == Some(sources[1].id)
                && entry.awareness_item_id.is_none()
        ));
    }

    #[test]
    fn clearing_awareness_learning_activity_preserves_learning_records_and_conversations() {
        let store = store();
        let conversation = store.create("Activity clear isolation").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let source = store.messages(conversation.id).unwrap().remove(0);
        store.save_awareness_settings(AwarenessSettings {
            enabled: true,
            learn_conversations: true,
            ..AwarenessSettings::default()
        }).unwrap();
        let suggestion = store.create_awareness_suggestion(
            "I enjoy astronomy.", "interests", "conversation",
            Some(source.id), "observed", 0.9,
        ).unwrap().unwrap();

        assert_eq!(store.clear_awareness_activity().unwrap(), 1);
        assert!(store.list_awareness_activity().unwrap().is_empty());
        assert_eq!(store.list_awareness_suggestions().unwrap().len(), 1);
        assert_eq!(store.messages(conversation.id).unwrap().len(), 1);
        assert_eq!(store.clear_awareness_activity().unwrap(), 0);

        store.approve_awareness_suggestion(suggestion.id).unwrap();
        assert_eq!(store.list_awareness_items().unwrap().len(), 1);
        assert_eq!(store.messages(conversation.id).unwrap().len(), 1);
    }

    #[test]
    fn awareness_suggestions_do_not_duplicate_pending_or_saved_items() {
        let store = store();
        let conversation = store.create("Duplicate review source").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy.").unwrap();
        let message = store.messages(conversation.id).unwrap().remove(0);
        store.save_awareness_settings(AwarenessSettings { enabled: true, learn_conversations: true, ..AwarenessSettings::default() }).unwrap();
        let first = store.create_awareness_suggestion("I enjoy astronomy.", "interests", "conversation", Some(message.id), "observed", 0.9).unwrap().unwrap();
        assert!(store.create_awareness_suggestion("I enjoy astronomy.", "interests", "conversation", Some(message.id), "observed", 0.9).unwrap().is_none());
        assert_eq!(store.list_awareness_suggestions().unwrap().len(), 1);
        store.approve_awareness_suggestion(first.id).unwrap();
        assert!(store.create_awareness_suggestion("I enjoy astronomy.", "interests", "conversation", Some(message.id), "observed", 0.9).unwrap().is_none());
        assert!(store.list_awareness_suggestions().unwrap().is_empty());
        assert_eq!(store.list_awareness_items().unwrap().len(), 1);
    }
    #[test]
    fn source_evidence_can_delete_only_its_linked_awareness_item_and_block_relearning() {
        let store = store();
        let conversation = store.create("Evidence-linked deletion").unwrap();
        store.append(conversation.id, "user", "I enjoy astronomy and stargazing.").unwrap();
        let source = store.messages(conversation.id).unwrap().remove(0);
        store.save_awareness_settings(AwarenessSettings {
            enabled: true,
            learn_conversations: true,
            ..AwarenessSettings::default()
        }).unwrap();
        let item = store.record_learned_awareness_item(
            "I enjoy astronomy and stargazing.", "interests", "conversation",
            Some(source.id), "observed", 0.9,
        ).unwrap().unwrap();

        assert!(store.delete_awareness_item_for_source(item.id, source.id + 1).is_err());
        assert_eq!(store.list_awareness_items().unwrap().len(), 1);
        assert!(!store.is_awareness_suppressed(&item.content).unwrap());

        store.delete_awareness_item_for_source(item.id, source.id).unwrap();
        assert!(store.list_awareness_items().unwrap().is_empty());
        assert!(store.is_awareness_suppressed(&item.content).unwrap());
        let history = store.list_awareness_history().unwrap();
        assert!(history.iter().any(|entry| entry.event_type == "deleted" && entry.awareness_item_id == Some(item.id)));
    }

    #[test]
    fn awareness_context_is_opt_in_and_returns_only_relevant_items() {
        let store = store();
        store.create_awareness_item("I enjoy anime, manga, and character theories.", "interests").unwrap();
        store.create_awareness_item("I prefer concise explanations in English.", "preferences").unwrap();
        store.create_awareness_item("I enjoy gardening and growing tomatoes.", "interests").unwrap();

        store.save_awareness_settings(AwarenessSettings {
            enabled: true,
            use_in_chat: true,
            ..AwarenessSettings::default()
        }).unwrap();

        let context = store.relevant_awareness_context("Can you recommend an anime series?").unwrap();
        assert!(context.contains("anime, manga"));
        assert!(!context.contains("gardening"));
        assert!(!context.contains("concise explanations"));

        store.save_awareness_settings(AwarenessSettings {
            enabled: true,
            use_in_chat: false,
            ..AwarenessSettings::default()
        }).unwrap();
        assert!(store.relevant_awareness_context("anime").unwrap().is_empty());

        store.save_awareness_settings(AwarenessSettings::default()).unwrap();
        assert!(store.relevant_awareness_context("anime").unwrap().is_empty());
    }

    #[test]
    fn awareness_settings_validate_and_normalize_excluded_categories() {
        let store = store();
        let settings = AwarenessSettings {
            enabled: false,
            learn_conversations: false,
            learn_searches: false,
            use_in_chat: false,
            excluded_categories: vec!["Goals".to_owned(), "goals".to_owned(), "other".to_owned()],
        };
        let saved = store.save_awareness_settings(settings).unwrap();
        assert_eq!(saved.excluded_categories, vec!["goals".to_owned(), "other".to_owned()]);
        let loaded = store.get_awareness_settings().unwrap();
        assert_eq!(loaded.excluded_categories, saved.excluded_categories);
        assert!(store.save_awareness_settings(AwarenessSettings {
            excluded_categories: vec!["medical".to_owned()],
            ..AwarenessSettings::default()
        }).is_err());
    }

    #[test]
    fn awareness_settings_legacy_json_defaults_category_exclusions() {
        let store = store();
        let connection = store.lock().unwrap();
        connection.execute(
            "UPDATE app_preferences SET value = ?1 WHERE key = 'awareness_settings'",
            params![r#"{"enabled":true,"learnConversations":true,"learnSearches":false}"#],
        ).unwrap();
        drop(connection);
        let loaded = store.get_awareness_settings().unwrap();
        assert!(loaded.enabled);
        assert!(loaded.learn_conversations);
        assert!(!loaded.use_in_chat);
        assert!(loaded.excluded_categories.is_empty());
    }

    #[test]
    fn restore_database_lock_fails_fast_when_database_is_busy() {
        let store = store();
        let _normal_operation = store.lock().unwrap();
        let error = store.try_acquire_restore_lock().unwrap_err();
        assert!(error.contains("database is busy"));
    }

    #[test]
    fn restore_database_lock_excludes_normal_database_operations_until_released() {
        use std::sync::mpsc;
        use std::time::Duration;

        let store = store();
        let restore_guard = store.try_acquire_restore_lock().unwrap();
        let worker_store = store.clone();
        let (started_tx, started_rx) = mpsc::channel();
        let (finished_tx, finished_rx) = mpsc::channel();

        let worker = std::thread::spawn(move || {
            started_tx.send(()).unwrap();
            let result = worker_store.content_inventory();
            finished_tx.send(result.is_ok()).unwrap();
        });

        started_rx.recv_timeout(Duration::from_secs(2)).unwrap();
        assert!(finished_rx.try_recv().is_err(), "normal database work must remain blocked by the restore guard");
        drop(restore_guard);
        assert!(finished_rx.recv_timeout(Duration::from_secs(2)).unwrap());
        worker.join().unwrap();
    }

    #[test]
    fn restore_candidate_uses_sqlite_online_backup_and_preserves_verified_inventory() {
        let directory = tempfile::tempdir().unwrap();
        let live_path = directory.path().join("live.sqlite3");
        let backup_path = directory.path().join("source.sqlite3");
        let store = ConversationStore::open(Path::new(&live_path)).unwrap();
        let conversation = store.create("Candidate copy test").unwrap();
        store.append(conversation.id, "user", "A private message stays in the local test database.").unwrap();
        store.create_memory("A user-approved memory").unwrap();
        store.backup_to(&backup_path).unwrap();

        let candidate = ConversationStore::prepare_verified_restore_candidate(&backup_path).unwrap();
        assert!(candidate.path().is_file());
        assert!(candidate.verification.valid);
        assert_eq!(candidate.verification.backup_format_version, Some(2));
        assert_eq!(candidate.verification.conversation_count, 1);
        assert_eq!(candidate.verification.message_count, 1);
        assert_eq!(candidate.verification.saved_memory_count, 1);
        assert_eq!(ConversationStore::verify_backup_file(candidate.path()).unwrap(), candidate.verification);
        assert_eq!(store.content_inventory().unwrap().conversation_count, 1);
        let workspace_path = candidate.path().parent().unwrap().to_path_buf();
        drop(candidate);
        assert!(!workspace_path.exists());
    }

    #[test]
    fn restore_candidate_rejects_invalid_source_without_modifying_it() {
        let directory = tempfile::tempdir().unwrap();
        let invalid_path = directory.path().join("invalid.sqlite3");
        std::fs::write(&invalid_path, b"not a sqlite backup").unwrap();
        assert!(ConversationStore::prepare_verified_restore_candidate(&invalid_path).is_err());
        assert_eq!(std::fs::read(&invalid_path).unwrap(), b"not a sqlite backup");
    }

    #[test]
    fn saved_memories_are_not_limited_to_one_hundred_entries() {
        let store = store();
        for index in 0..125 {
            let content = format!("User-approved memory number {index}.");
            store.create_memory(&content).unwrap();
        }
        let memories = store.list_memories().unwrap();
        assert_eq!(memories.len(), 125);
        assert!(memories.iter().any(|memory| memory.content == "User-approved memory number 124."));
    }


    // Child-process probe: begin a real SQLite online-backup copy into the live
    // database, persist a signal after one page, then remain alive while the
    // parent forcibly terminates this process.
    #[test]
    fn restore_copy_crash_child_process_probe() {
        let (Ok(source_path), Ok(live_path), Ok(signal_path)) = (
            std::env::var("MIDSUNDAY_RESTORE_CRASH_SOURCE"),
            std::env::var("MIDSUNDAY_RESTORE_CRASH_LIVE"),
            std::env::var("MIDSUNDAY_RESTORE_CRASH_SIGNAL"),
        ) else {
            return;
        };

        use std::{fs::OpenOptions, io::Write, thread, time::Duration};

        let source = Connection::open_with_flags(
            source_path,
            rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY,
        ).unwrap();
        let mut destination = Connection::open(live_path).unwrap();
        let journal_mode: String = destination
            .pragma_query_value(None, "journal_mode", |row| row.get(0))
            .unwrap();
        assert_eq!(journal_mode.to_ascii_lowercase(), "delete");

        let mut backup = rusqlite::backup::Backup::new(&source, &mut destination).unwrap();
        assert_eq!(backup.step(1).unwrap(), rusqlite::backup::StepResult::More);

        let mut signal = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(signal_path)
            .unwrap();
        signal.write_all(b"partial SQLite backup is active").unwrap();
        signal.sync_all().unwrap();

        loop {
            thread::sleep(Duration::from_secs(1));
        }
    }

    // Child-process probe: complete the live SQLite copy, then pause at the
    // verification boundary while the persistent recovery marker is still present.
    #[test]
    fn restore_after_copy_crash_child_process_probe() {
        let (Ok(source_backup), Ok(rollback_backup), Ok(live_path), Ok(data_dir), Ok(signal_path)) = (
            std::env::var("MIDSUNDAY_RESTORE_AFTER_COPY_SOURCE"),
            std::env::var("MIDSUNDAY_RESTORE_AFTER_COPY_ROLLBACK"),
            std::env::var("MIDSUNDAY_RESTORE_AFTER_COPY_LIVE"),
            std::env::var("MIDSUNDAY_RESTORE_AFTER_COPY_DATA_DIR"),
            std::env::var("MIDSUNDAY_RESTORE_AFTER_COPY_SIGNAL"),
        ) else {
            return;
        };

        use std::{thread, time::Duration};
        let store = ConversationStore::open(Path::new(&live_path)).unwrap();
        let candidate = ConversationStore::prepare_verified_restore_candidate(Path::new(&source_backup)).unwrap();
        let rollback = ConversationStore::prepare_verified_restore_candidate(Path::new(&rollback_backup)).unwrap();
        let state = RecoveryState::in_data_dir(Path::new(&data_dir));
        let mut guard = store.try_acquire_restore_lock().unwrap();

        let _ = guard.copy_from_candidate_with_recovery_lifecycle(
            &candidate,
            &rollback,
            |current, source| current.copy_from_candidate(source),
            |_current, _expected| {
                let mut signal = std::fs::OpenOptions::new()
                    .write(true)
                    .create_new(true)
                    .open(&signal_path)
                    .unwrap();
                use std::io::Write;
                signal.write_all(b"live copy completed; verification not started").unwrap();
                signal.sync_all().unwrap();
                loop { thread::sleep(Duration::from_secs(1)); }
            },
            || state.mark_required(),
            || state.clear_after_verified_restore(),
        );
        panic!("the crash probe should remain paused until forcibly terminated");
    }

    #[test]
    fn abrupt_process_termination_after_live_copy_keeps_fresh_startup_blocked() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };

        let directory = tempfile::tempdir().unwrap();
        let live_path = directory.path().join("live.sqlite3");
        let source_backup = directory.path().join("requested-source.sqlite3");
        let rollback_backup = directory.path().join("pre-restore.sqlite3");
        let data_dir = directory.path().join("app-data");
        let signal_path = directory.path().join("copy-complete.signal");

        let live = ConversationStore::open(&live_path).unwrap();
        let original = live.create("Original database before interrupted restore").unwrap();
        live.append(original.id, "user", "Original data remains available in the safety candidate.").unwrap();
        live.backup_to(&rollback_backup).unwrap();
        drop(live);

        let requested = ConversationStore::open(&directory.path().join("requested.sqlite3")).unwrap();
        let replacement = requested.create("Requested database copied before crash").unwrap();
        requested.append(replacement.id, "user", "The replacement reached the live database before verification.").unwrap();
        requested.backup_to(&source_backup).unwrap();
        drop(requested);

        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("conversation_store::tests::restore_after_copy_crash_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_AFTER_COPY_SOURCE", &source_backup)
            .env("MIDSUNDAY_RESTORE_AFTER_COPY_ROLLBACK", &rollback_backup)
            .env("MIDSUNDAY_RESTORE_AFTER_COPY_LIVE", &live_path)
            .env("MIDSUNDAY_RESTORE_AFTER_COPY_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RESTORE_AFTER_COPY_SIGNAL", &signal_path)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the post-copy crash-probe child process should start");

        let deadline = Instant::now() + Duration::from_secs(30);
        while !signal_path.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("post-copy child exited before reaching verification: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }

        if !signal_path.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "child did not complete the live copy before the deadline. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        child.kill().expect("the parent must terminate the child before verification");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the child should have been forcibly terminated");

        // A separate test-runner process must observe the marker and refuse startup.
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
            "fresh startup was not blocked as expected. stdout: {} stderr: {}",
            String::from_utf8_lossy(&startup.stdout),
            String::from_utf8_lossy(&startup.stderr),
        );

        assert!(data_dir.join("midsunday-database-recovery-required.json").is_file());
        // Inspecting the database directly here is test-only: application startup
        // must still refuse to open it while the recovery marker remains present.
        let copied = ConversationStore::open(&live_path).unwrap();
        let conversations = copied.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Requested database copied before crash");
        let messages = copied.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), 1);
        assert_eq!(messages[0].content, "The replacement reached the live database before verification.");
    }

    #[test]
    fn abrupt_process_termination_during_sqlite_restore_copy_recovers_original_database() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };

        let directory = tempfile::tempdir().unwrap();
        let live_path = directory.path().join("live.sqlite3");
        let source_path = directory.path().join("large-source.sqlite3");
        let signal_path = directory.path().join("copy-started.signal");

        let live = ConversationStore::open(&live_path).unwrap();
        let original = live.create("Original data survives interrupted restore").unwrap();
        live.append(original.id, "user", "This exact message must survive the process crash.").unwrap();
        drop(live);

        // A multi-megabyte source guarantees that a one-page backup step leaves
        // the SQLite online-backup transaction incomplete.
        let source = Connection::open(&source_path).unwrap();
        source.execute_batch(
            "CREATE TABLE crash_payload (id INTEGER PRIMARY KEY, payload BLOB NOT NULL);"
        ).unwrap();
        source.execute(
            "INSERT INTO crash_payload(payload) VALUES(zeroblob(?1))",
            [32_i64 * 1024 * 1024],
        ).unwrap();
        drop(source);

        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("conversation_store::tests::restore_copy_crash_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_CRASH_SOURCE", &source_path)
            .env("MIDSUNDAY_RESTORE_CRASH_LIVE", &live_path)
            .env("MIDSUNDAY_RESTORE_CRASH_SIGNAL", &signal_path)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the SQLite crash-probe child process should start");

        let deadline = Instant::now() + Duration::from_secs(30);
        while !signal_path.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("crash-probe child exited before the partial-copy boundary: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }

        if !signal_path.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "crash-probe child did not reach the partial-copy boundary. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        child.kill().expect("the parent must forcibly terminate the active copy process");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the child should have been forcibly terminated");

        // Opening the database in a fresh connection invokes SQLite's normal
        // hot-journal recovery. The old application records must remain intact.
        let recovered_connection = Connection::open(&live_path).unwrap();
        let integrity: String = recovered_connection
            .pragma_query_value(None, "integrity_check", |row| row.get(0))
            .unwrap();
        assert_eq!(integrity, "ok");
        drop(recovered_connection);

        let recovered = ConversationStore::open(&live_path).unwrap();
        let conversations = recovered.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Original data survives interrupted restore");
        let messages = recovered.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), 1);
        assert_eq!(messages[0].content, "This exact message must survive the process crash.");
    }


    #[test]
    fn restore_recovery_block_is_present_before_copy_and_cleared_after_verification() {
        use crate::recovery_state::{ensure_database_not_blocked, RecoveryState};
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let source_store = ConversationStore::open(&directory.path().join("source-live.sqlite3")).unwrap();
        let source_conversation = source_store.create("Requested restore").unwrap();
        source_store.append(source_conversation.id, "user", "Requested restored message").unwrap();
        let source_backup = directory.path().join("source.sqlite3");
        source_store.backup_to(&source_backup).unwrap();
        let source_candidate = ConversationStore::prepare_verified_restore_candidate(&source_backup).unwrap();

        let target_store = ConversationStore::open(&directory.path().join("target-live.sqlite3")).unwrap();
        let original_conversation = target_store.create("Original database").unwrap();
        target_store.append(original_conversation.id, "user", "Original message").unwrap();
        let rollback_backup = directory.path().join("rollback.sqlite3");
        target_store.backup_to(&rollback_backup).unwrap();
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&rollback_backup).unwrap();

        let app_data_dir = directory.path().join("app-data");
        let state = RecoveryState::in_data_dir(&app_data_dir);
        let mut guard = target_store.try_acquire_restore_lock().unwrap();
        let copy_calls = Cell::new(0usize);
        guard.copy_from_candidate_with_recovery_lifecycle(
            &source_candidate,
            &rollback_candidate,
            |current, candidate| {
                assert!(ensure_database_not_blocked(&app_data_dir).is_err(),
                    "normal startup must be blocked before the first database copy");
                copy_calls.set(copy_calls.get() + 1);
                current.copy_from_candidate(candidate)
            },
            |current, expected| current.verify_current_matches(expected),
            || state.mark_required(),
            || state.clear_after_verified_restore(),
        ).unwrap();
        drop(guard);

        assert_eq!(copy_calls.get(), 1);
        assert!(ensure_database_not_blocked(&app_data_dir).is_ok());
        let restored = target_store.list().unwrap();
        assert_eq!(restored.len(), 1);
        assert_eq!(restored[0].title, "Requested restore");
        assert_eq!(target_store.messages(restored[0].id).unwrap()[0].content, "Requested restored message");
    }

    #[test]
    fn recovery_marker_persistence_failure_prevents_all_restore_operations() {
        use crate::recovery_state::{ensure_database_not_blocked, RecoveryState};
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let source_store = ConversationStore::open(&directory.path().join("source-live.sqlite3")).unwrap();
        let requested = source_store.create("Requested restore must not be applied").unwrap();
        source_store.append(requested.id, "user", "This content must remain unapplied.").unwrap();
        let source_backup = directory.path().join("source.sqlite3");
        source_store.backup_to(&source_backup).unwrap();
        let source_candidate = ConversationStore::prepare_verified_restore_candidate(&source_backup).unwrap();

        let target_store = ConversationStore::open(&directory.path().join("target-live.sqlite3")).unwrap();
        let original = target_store.create("Original database remains unchanged").unwrap();
        target_store.append(original.id, "user", "Original content must remain intact.").unwrap();
        let rollback_backup = directory.path().join("rollback.sqlite3");
        target_store.backup_to(&rollback_backup).unwrap();
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&rollback_backup).unwrap();

        let app_data_dir = directory.path().join("app-data");
        let _state = RecoveryState::in_data_dir(&app_data_dir);
        let mut guard = target_store.try_acquire_restore_lock().unwrap();
        let copy_calls = Cell::new(0usize);
        let verify_calls = Cell::new(0usize);
        let clear_calls = Cell::new(0usize);

        let error = guard.copy_from_candidate_with_recovery_lifecycle(
            &source_candidate,
            &rollback_candidate,
            |_current, _candidate| {
                copy_calls.set(copy_calls.get() + 1);
                panic!("no candidate copy may begin unless the recovery marker is persisted");
            },
            |_current, _expected| {
                verify_calls.set(verify_calls.get() + 1);
                panic!("verification may not run when marker persistence fails");
            },
            || Err("injected recovery-marker persistence failure".to_owned()),
            || {
                clear_calls.set(clear_calls.get() + 1);
                Err("marker clear must not run after marker persistence failed".to_owned())
            },
        ).unwrap_err();
        drop(guard);

        assert!(error.contains("Restore was not started"));
        assert!(error.contains("injected recovery-marker persistence failure"));
        assert_eq!(copy_calls.get(), 0, "the live database must not be modified");
        assert_eq!(verify_calls.get(), 0, "no candidate may be verified");
        assert_eq!(clear_calls.get(), 0, "there is no persisted marker to clear");
        assert!(ensure_database_not_blocked(&app_data_dir).is_ok());

        let conversations = target_store.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Original database remains unchanged");
        assert_eq!(target_store.messages(conversations[0].id).unwrap()[0].content, "Original content must remain intact.");
    }

    #[test]
    fn verified_requested_restore_keeps_recovery_block_when_marker_clear_fails() {
        use crate::recovery_state::{ensure_database_not_blocked, RecoveryState};

        let directory = tempfile::tempdir().unwrap();
        let source_store = ConversationStore::open(&directory.path().join("source-live.sqlite3")).unwrap();
        let requested = source_store.create("Verified requested restore").unwrap();
        source_store.append(requested.id, "user", "Requested content is verified").unwrap();
        let source_backup = directory.path().join("source.sqlite3");
        source_store.backup_to(&source_backup).unwrap();
        let source_candidate = ConversationStore::prepare_verified_restore_candidate(&source_backup).unwrap();

        let target_store = ConversationStore::open(&directory.path().join("target-live.sqlite3")).unwrap();
        target_store.create("Original database").unwrap();
        let rollback_backup = directory.path().join("rollback.sqlite3");
        target_store.backup_to(&rollback_backup).unwrap();
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&rollback_backup).unwrap();

        let app_data_dir = directory.path().join("app-data");
        let state = RecoveryState::in_data_dir(&app_data_dir);
        let mut guard = target_store.try_acquire_restore_lock().unwrap();
        let error = guard.copy_from_candidate_with_recovery_lifecycle(
            &source_candidate,
            &rollback_candidate,
            |current, candidate| current.copy_from_candidate(candidate),
            |current, expected| current.verify_current_matches(expected),
            || state.mark_required(),
            || Err("injected marker-clear failure".to_owned()),
        ).unwrap_err();
        drop(guard);

        assert!(error.contains("candidate was verified"));
        assert!(error.contains("injected marker-clear failure"));
        assert!(ensure_database_not_blocked(&app_data_dir).unwrap_err().contains("recovery is required"));
        let conversations = target_store.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Verified requested restore");
        assert_eq!(target_store.messages(conversations[0].id).unwrap()[0].content, "Requested content is verified");
    }

    #[test]
    fn verified_rollback_keeps_recovery_block_when_marker_clear_fails() {
        use crate::recovery_state::{ensure_database_not_blocked, RecoveryState};
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let source_store = ConversationStore::open(&directory.path().join("source-live.sqlite3")).unwrap();
        let requested = source_store.create("Requested restore that fails").unwrap();
        source_store.append(requested.id, "user", "This content must be rolled back").unwrap();
        let source_backup = directory.path().join("source.sqlite3");
        source_store.backup_to(&source_backup).unwrap();
        let source_candidate = ConversationStore::prepare_verified_restore_candidate(&source_backup).unwrap();

        let target_store = ConversationStore::open(&directory.path().join("target-live.sqlite3")).unwrap();
        let original = target_store.create("Original database after rollback").unwrap();
        target_store.append(original.id, "user", "Original content must be retained").unwrap();
        let rollback_backup = directory.path().join("rollback.sqlite3");
        target_store.backup_to(&rollback_backup).unwrap();
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&rollback_backup).unwrap();

        let app_data_dir = directory.path().join("app-data");
        let state = RecoveryState::in_data_dir(&app_data_dir);
        let mut guard = target_store.try_acquire_restore_lock().unwrap();
        let copy_calls = Cell::new(0usize);
        let error = guard.copy_from_candidate_with_recovery_lifecycle(
            &source_candidate,
            &rollback_candidate,
            |current, candidate| {
                let call = copy_calls.get();
                copy_calls.set(call + 1);
                if call == 0 {
                    Err("injected requested-candidate copy failure".to_owned())
                } else {
                    current.copy_from_candidate(candidate)
                }
            },
            |current, expected| current.verify_current_matches(expected),
            || state.mark_required(),
            || Err("injected marker-clear failure after verified rollback".to_owned()),
        ).unwrap_err();
        drop(guard);

        assert!(error.contains("original database was restored and verified"));
        assert!(error.contains("injected marker-clear failure"));
        assert!(ensure_database_not_blocked(&app_data_dir).unwrap_err().contains("recovery is required"));
        let conversations = target_store.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Original database after rollback");
        assert_eq!(target_store.messages(conversations[0].id).unwrap()[0].content, "Original content must be retained");
    }

    #[test]
    fn failed_restore_with_verified_rollback_clears_recovery_block() {
        use crate::recovery_state::{ensure_database_not_blocked, RecoveryState};
        use std::cell::Cell;

        let directory = tempfile::tempdir().unwrap();
        let source_store = ConversationStore::open(&directory.path().join("source-live.sqlite3")).unwrap();
        let source_conversation = source_store.create("Requested restore").unwrap();
        source_store.append(source_conversation.id, "user", "Requested message").unwrap();
        let source_backup = directory.path().join("source.sqlite3");
        source_store.backup_to(&source_backup).unwrap();
        let source_candidate = ConversationStore::prepare_verified_restore_candidate(&source_backup).unwrap();

        let target_store = ConversationStore::open(&directory.path().join("target-live.sqlite3")).unwrap();
        let original_conversation = target_store.create("Original database").unwrap();
        target_store.append(original_conversation.id, "user", "Original message").unwrap();
        let rollback_backup = directory.path().join("rollback.sqlite3");
        target_store.backup_to(&rollback_backup).unwrap();
        let rollback_candidate = ConversationStore::prepare_verified_restore_candidate(&rollback_backup).unwrap();

        let app_data_dir = directory.path().join("app-data");
        let state = RecoveryState::in_data_dir(&app_data_dir);
        let mut guard = target_store.try_acquire_restore_lock().unwrap();
        let copy_calls = Cell::new(0usize);
        let error = guard.copy_from_candidate_with_recovery_lifecycle(
            &source_candidate,
            &rollback_candidate,
            |current, candidate| {
                let call = copy_calls.get();
                copy_calls.set(call + 1);
                if call == 0 {
                    assert!(ensure_database_not_blocked(&app_data_dir).is_err());
                    Err("injected requested-candidate copy failure".to_owned())
                } else {
                    current.copy_from_candidate(candidate)
                }
            },
            |current, expected| current.verify_current_matches(expected),
            || state.mark_required(),
            || state.clear_after_verified_restore(),
        ).unwrap_err();
        drop(guard);

        assert!(error.contains("pre-restore database candidate was successfully restored and verified"));
        assert!(ensure_database_not_blocked(&app_data_dir).is_ok());
        let restored = target_store.list().unwrap();
        assert_eq!(restored.len(), 1);
        assert_eq!(restored[0].title, "Original database");
        assert_eq!(target_store.messages(restored[0].id).unwrap()[0].content, "Original message");
    }

    // Child-process probe: force a process exit after the rollback candidate has
    // been copied into the live connection but before rollback verification.
    #[test]
    fn restore_during_rollback_crash_child_process_probe() {
        let (Ok(source_backup), Ok(rollback_backup), Ok(live_path), Ok(data_dir), Ok(signal_path)) = (
            std::env::var("MIDSUNDAY_RESTORE_DURING_ROLLBACK_SOURCE"),
            std::env::var("MIDSUNDAY_RESTORE_DURING_ROLLBACK_SNAPSHOT"),
            std::env::var("MIDSUNDAY_RESTORE_DURING_ROLLBACK_LIVE"),
            std::env::var("MIDSUNDAY_RESTORE_DURING_ROLLBACK_DATA_DIR"),
            std::env::var("MIDSUNDAY_RESTORE_DURING_ROLLBACK_SIGNAL"),
        ) else {
            return;
        };

        use std::{cell::Cell, thread, time::Duration};
        let store = ConversationStore::open(Path::new(&live_path)).unwrap();
        let candidate = ConversationStore::prepare_verified_restore_candidate(Path::new(&source_backup)).unwrap();
        let rollback = ConversationStore::prepare_verified_restore_candidate(Path::new(&rollback_backup)).unwrap();
        let state = RecoveryState::in_data_dir(Path::new(&data_dir));
        let mut guard = store.try_acquire_restore_lock().unwrap();
        let copy_calls = Cell::new(0usize);

        let _ = guard.copy_from_candidate_with_recovery_lifecycle(
            &candidate,
            &rollback,
            |current, source| {
                let call = copy_calls.get();
                copy_calls.set(call + 1);
                current.copy_from_candidate(source)?;
                if call == 1 {
                    let mut signal = std::fs::OpenOptions::new()
                        .write(true)
                        .create_new(true)
                        .open(&signal_path)
                        .unwrap();
                    use std::io::Write;
                    signal.write_all(b"rollback copy completed; rollback verification not started").unwrap();
                    signal.sync_all().unwrap();
                    loop { thread::sleep(Duration::from_secs(1)); }
                }
                Ok(())
            },
            |_current, _expected| Err("injected requested-candidate verification failure".to_owned()),
            || state.mark_required(),
            || state.clear_after_verified_restore(),
        );
        panic!("the rollback crash probe should remain paused until forcibly terminated");
    }

    #[test]
    fn abrupt_process_termination_during_rollback_keeps_startup_blocked_and_restored_data_intact() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };

        let directory = tempfile::tempdir().unwrap();
        let live_path = directory.path().join("live.sqlite3");
        let source_backup = directory.path().join("requested-source.sqlite3");
        let rollback_backup = directory.path().join("pre-restore.sqlite3");
        let data_dir = directory.path().join("app-data");
        let signal_path = directory.path().join("rollback-copy-complete.signal");

        let live = ConversationStore::open(&live_path).unwrap();
        let original = live.create("Original database before interrupted rollback").unwrap();
        live.append(original.id, "user", "Original content must survive interrupted rollback.").unwrap();
        live.backup_to(&rollback_backup).unwrap();
        drop(live);

        let requested = ConversationStore::open(&directory.path().join("requested.sqlite3")).unwrap();
        let replacement = requested.create("Requested database that will fail verification").unwrap();
        requested.append(replacement.id, "user", "This candidate must be rolled back.").unwrap();
        requested.backup_to(&source_backup).unwrap();
        drop(requested);

        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("conversation_store::tests::restore_during_rollback_crash_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_DURING_ROLLBACK_SOURCE", &source_backup)
            .env("MIDSUNDAY_RESTORE_DURING_ROLLBACK_SNAPSHOT", &rollback_backup)
            .env("MIDSUNDAY_RESTORE_DURING_ROLLBACK_LIVE", &live_path)
            .env("MIDSUNDAY_RESTORE_DURING_ROLLBACK_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RESTORE_DURING_ROLLBACK_SIGNAL", &signal_path)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the rollback crash-probe child process should start");

        let deadline = Instant::now() + Duration::from_secs(30);
        while !signal_path.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("rollback child exited before completing the rollback copy: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }

        if !signal_path.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "child did not complete the rollback copy before the deadline. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        child.kill().expect("the parent must terminate the child before rollback verification");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the rollback child should have been forcibly terminated");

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
            "fresh startup was not blocked after interrupted rollback. stdout: {} stderr: {}",
            String::from_utf8_lossy(&startup.stdout),
            String::from_utf8_lossy(&startup.stderr),
        );

        assert!(data_dir.join("midsunday-database-recovery-required.json").is_file());

        // Test-only direct inspection bypasses application startup to confirm
        // SQLite reopened the completed rollback copy; the marker still blocks
        // normal application startup until an explicit recovery flow exists.
        let reopened = ConversationStore::open(&live_path).unwrap();
        let conversations = reopened.list().unwrap();
        assert_eq!(conversations.len(), 1);
        assert_eq!(conversations[0].title, "Original database before interrupted rollback");
        let messages = reopened.messages(conversations[0].id).unwrap();
        assert_eq!(messages.len(), 1);
        assert_eq!(messages[0].content, "Original content must survive interrupted rollback.");
    }

    // Child-process probe: fail requested-candidate verification, then begin
    // the SQLite online-backup rollback and pause after its first page.
    #[test]
    fn restore_during_partial_rollback_copy_crash_child_process_probe() {
        let (Ok(source_backup), Ok(rollback_backup), Ok(live_path), Ok(data_dir), Ok(signal_path)) = (
            std::env::var("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_SOURCE"),
            std::env::var("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_SNAPSHOT"),
            std::env::var("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_LIVE"),
            std::env::var("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_DATA_DIR"),
            std::env::var("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_SIGNAL"),
        ) else {
            return;
        };

        use std::{cell::Cell, fs::OpenOptions, io::Write, thread, time::Duration};
        let store = ConversationStore::open(Path::new(&live_path)).unwrap();
        let candidate = ConversationStore::prepare_verified_restore_candidate(Path::new(&source_backup)).unwrap();
        let rollback = ConversationStore::prepare_verified_restore_candidate(Path::new(&rollback_backup)).unwrap();
        let state = RecoveryState::in_data_dir(Path::new(&data_dir));
        let mut guard = store.try_acquire_restore_lock().unwrap();
        let copy_calls = Cell::new(0usize);

        let _ = guard.copy_from_candidate_with_recovery_lifecycle(
            &candidate,
            &rollback,
            |current, source| {
                let call = copy_calls.get();
                copy_calls.set(call + 1);
                if call == 0 {
                    return current.copy_from_candidate(source);
                }

                let source_connection = Connection::open_with_flags(
                    source.path(),
                    rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY,
                ).unwrap();
                let mut backup = rusqlite::backup::Backup::new(
                    &source_connection,
                    &mut *current.connection,
                ).unwrap();
                assert_eq!(
                    backup.step(1).unwrap(),
                    rusqlite::backup::StepResult::More,
                    "the rollback fixture must span multiple SQLite pages",
                );

                let mut signal = OpenOptions::new()
                    .write(true)
                    .create_new(true)
                    .open(&signal_path)
                    .unwrap();
                signal.write_all(b"rollback online-backup paused after first page").unwrap();
                signal.sync_all().unwrap();
                loop { thread::sleep(Duration::from_secs(1)); }
            },
            |_current, _expected| Err("injected requested-candidate verification failure".to_owned()),
            || state.mark_required(),
            || state.clear_after_verified_restore(),
        );
        panic!("the partial-rollback crash probe should remain paused until forcibly terminated");
    }

    #[test]
    fn abrupt_process_termination_during_partial_rollback_copy_keeps_startup_blocked() {
        use std::{
            process::{Command, Stdio},
            thread,
            time::{Duration, Instant},
        };

        let directory = tempfile::tempdir().unwrap();
        let live_path = directory.path().join("live.sqlite3");
        let source_backup = directory.path().join("requested-source.sqlite3");
        let rollback_backup = directory.path().join("pre-restore.sqlite3");
        let data_dir = directory.path().join("app-data");
        let signal_path = directory.path().join("partial-rollback.signal");

        let live = ConversationStore::open(&live_path).unwrap();
        let original = live.create("Original database before partial rollback").unwrap();
        live.append(original.id, "user", "Original data is retained in the rollback candidate.").unwrap();
        live.backup_to(&rollback_backup).unwrap();
        drop(live);

        // Make the requested candidate large enough that a one-page SQLite
        // backup step cannot finish it in a single operation.
        let requested = ConversationStore::open(&directory.path().join("requested.sqlite3")).unwrap();
        let replacement = requested.create("Requested database before interrupted rollback").unwrap();
        let payload = "large test-only message payload ".repeat(256);
        for index in 0..96 {
            requested.append(replacement.id, "user", &format!("{index}: {payload}")).unwrap();
        }
        requested.backup_to(&source_backup).unwrap();
        drop(requested);

        let mut child = Command::new(std::env::current_exe().unwrap())
            .arg("--exact")
            .arg("conversation_store::tests::restore_during_partial_rollback_copy_crash_child_process_probe")
            .arg("--nocapture")
            .env("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_SOURCE", &source_backup)
            .env("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_SNAPSHOT", &rollback_backup)
            .env("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_LIVE", &live_path)
            .env("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_DATA_DIR", &data_dir)
            .env("MIDSUNDAY_RESTORE_PARTIAL_ROLLBACK_SIGNAL", &signal_path)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("the partial-rollback crash-probe child process should start");

        let deadline = Instant::now() + Duration::from_secs(45);
        while !signal_path.exists() && Instant::now() < deadline {
            if let Some(status) = child.try_wait().unwrap() {
                panic!("partial-rollback child exited before the first page was copied: {status}");
            }
            thread::sleep(Duration::from_millis(20));
        }

        if !signal_path.exists() {
            let _ = child.kill();
            let output = child.wait_with_output().unwrap();
            panic!(
                "child did not pause during partial rollback before the deadline. stdout: {} stderr: {}",
                String::from_utf8_lossy(&output.stdout),
                String::from_utf8_lossy(&output.stderr),
            );
        }

        child.kill().expect("the parent must terminate the child during the partial rollback copy");
        let output = child.wait_with_output().unwrap();
        assert!(!output.status.success(), "the partial-rollback child should have been forcibly terminated");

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
            "fresh startup was not blocked after interrupted partial rollback. stdout: {} stderr: {}",
            String::from_utf8_lossy(&startup.stdout),
            String::from_utf8_lossy(&startup.stderr),
        );
        assert!(data_dir.join("midsunday-database-recovery-required.json").is_file());

        // Test-only direct inspection lets SQLite perform journal recovery.
        // The application remains blocked by the marker regardless of which
        // database image SQLite recovers at this interrupted-copy boundary.
        let recovered = Connection::open(&live_path).unwrap();
        let integrity: String = recovered.query_row("PRAGMA integrity_check(1)", [], |row| row.get(0)).unwrap();
        assert_eq!(integrity, "ok", "SQLite must recover a structurally valid database after process termination");
    }

}
