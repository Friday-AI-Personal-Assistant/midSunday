# midSunday Backup & Restore — Safety Design

**Status:** Restore design and implementation gates  
**Last updated:** 2026-12-04  
**Scope:** Local SQLite database backups in `.sqlite3` and authenticated encrypted `.msbackup` containers. This document does not enable restore.

## 1. Current verified behaviour

The desktop app can create a consistent local SQLite snapshot, add and verify its versioned manifest, run full SQLite integrity and foreign-key checks, and report aggregate content counts. It can also create password-protected `.msbackup` files using Argon2id key derivation and XChaCha20-Poly1305 authenticated encryption, decrypt them into a temporary workspace for verification, and show a read-only restore-impact preview.

The encrypted backup password is not stored. Encrypted backups remain local-only. The backup contains the SQLite database; model files and separate JSON settings are not included. The app currently has no restore command or restore button.

## 2. Non-negotiable safety requirements

1. **No blind file replacement.** The live SQLite file must never be renamed, deleted, or overwritten while its connection may still be open.
2. **Explicit consent.** Restore must require a clear final confirmation that current conversations, memories, Awareness data, and database preferences will be replaced by the selected backup.
3. **Verified source.** Authenticate and decrypt the encrypted container, then run the complete SQLite integrity check, foreign-key check, schema check, required-object checks, and manifest/inventory comparison before touching live data.
4. **Pre-restore safety copy.** Create and verify a separate encrypted copy of the current database before restore begins. The user must choose where it is saved. Never overwrite an existing file.
5. **Preserve the live connection.** The current `ConversationStore` owns a single `Arc<Mutex<Connection>>`. The preferred implementation candidate is SQLite's online backup API to copy a verified source into that existing connection while holding the store lock. Do not replace the database file underneath the connection.
6. **Serialize database activity.** All normal reads and writes use the same connection mutex. Restore must hold the same lock throughout the critical operation so no application database operation can interleave with the replacement.
7. **Coordinate the local model runtime.** Restore must be refused while the runtime is starting, ready, or generating. It must also prevent a new runtime operation from starting during restore; a status check alone is not sufficient to close this race.
8. **Verify the destination.** After copying, run full integrity and foreign-key checks against the live connection and compare its aggregate inventory with the verified source backup.
9. **Rollback on failure.** If post-copy validation fails, restore the verified pre-restore safety copy before releasing the database lock. If rollback also fails, preserve the safety archive, stop further database mutations, and present a clear recovery error. Never silently continue.
10. **Crash recovery must be demonstrated.** SQLite transaction/journal behaviour must be validated with failure injection and restart tests before claiming that interrupted restores leave a usable old or new database.
11. **Temporary plaintext is short-lived.** Decrypted source and safety work files must be created in private temporary storage, never logged or uploaded, and explicitly cleaned up. Cleanup failures must be reported.
12. **No silent compatibility conversion.** The first restore implementation should accept only the exact supported schema and manifest versions. No automatic downgrade or destructive migration.

## 3. Proposed restore sequence

1. User selects an encrypted `.msbackup` archive and enters its password.
2. App authenticates/decrypts to a private temporary directory and performs the same full verifier used by the existing verification and preview actions.
3. App displays the backup inventory and the current-device inventory. The preview clearly states that restore replaces the current database.
4. User explicitly chooses a destination for a new encrypted pre-restore safety archive. Existing destinations are rejected. The safety archive is encrypted with the password the user has supplied for this restore operation, and the UI must explain this before proceeding.
5. User confirms the destructive restore in a separate confirmation step.
6. App acquires the restore/runtime coordination gate, refuses if the model runtime is active, then acquires the database connection lock.
7. While holding the lock, app creates and verifies the pre-restore safety snapshot. It must represent the exact current database state immediately before replacement.
8. App copies the verified source database into the existing live connection using the SQLite online backup API. The operation must complete before any success state is shown.
9. App validates live database integrity, foreign keys, schema version, required structures, and all aggregate inventory counts against the selected source.
10. If validation fails, app restores the safety snapshot into the same live connection and validates the rollback. The safety archive is retained regardless of outcome.
11. Only after successful validation does the app release the lock and report success. The UI refreshes conversation, memory, and Awareness views from the restored database.
12. The user retains the encrypted pre-restore safety archive and can later verify it independently or delete it manually.

## 4. Runtime coordination design

A simple `RuntimeManager::snapshot()` check is not sufficient: another command could start the model between the check and the database replacement. Before implementation, introduce a shared operation gate used by runtime start/recovery/generation and restore. Restore takes exclusive access; normal runtime operations must either wait or return a clear busy result. Stop/status operations must not deadlock behind a long-running restore.

The database mutex remains the final serialization boundary for all `ConversationStore` methods. Batch #285 adds a non-blocking `ConversationStore::try_acquire_restore_lock` that returns an exclusive guard over this same mutex. Batch #286 gives that guard a dedicated safety-snapshot method: it creates the same manifest-bearing SQLite snapshot directly from the already-locked connection, without trying to reacquire the mutex. The ordinary backup path and guarded path share one implementation, and the guarded snapshot is fully verified before publication. Restore must hold the guard throughout the critical operation so no application database operation can interleave with the database copy. If another database operation is already active, restore fails fast with a user-safe busy message. The runtime gate prevents new model work from racing the restore; the database mutex prevents reads/writes from interleaving with the database copy. The guard API does not itself copy, validate, or roll back database contents.

## 5. Required automated tests

- Valid encrypted archive restores the expected conversations, messages, memories, Awareness records, settings, and manifest counts.
- Wrong password, truncated ciphertext, altered header, trailing data, invalid SQLite, broken foreign keys, unsupported schema, and manifest mismatch all fail before live data changes.
- Existing safety-archive destinations are never overwritten.
- Safety archive is verified and decryptable before the first live-database write.
- Database operations are serialized for the entire restore.
- Restore is refused while runtime is starting, ready, or generating; a concurrent start cannot pass the restore gate.
- Injected failure before copy leaves the current database unchanged.
- Injected copy failure leaves the old database usable.
- Injected post-copy validation failure triggers rollback and restores the exact pre-restore inventory.
- Injected rollback failure preserves the safety archive and blocks further writes with a clear recovery state.
- Interruption/restart tests demonstrate the actual SQLite journal behaviour at each critical boundary.
- Successful restore refreshes frontend data and does not leave stale conversation or memory selections.
- Temporary plaintext is removed on success and every ordinary error path; cleanup failure is surfaced.
- Tests prove no password, plaintext content, user file path, or personal record content is written to logs or status messages.

## 6. Physical validation gate

CI compilation and unit tests are necessary but not sufficient. Before enabling restore in a release, test on physical Windows 10/11, Linux, and macOS systems with representative database sizes. Include low disk space, read-only folders, interrupted process, forced shutdown during copy, restart recovery, active chat/runtime, and repeated restore/rollback cycles.

Until these tests pass, the UI must continue to label restore as unavailable. A successful preview is not a restore test and must never be described as proof of recoverability.

## 7. Explicit exclusions

This milestone does not restore model files, separate JSON settings, application binaries, or in-memory System Monitor history. It does not upload backups to Google Drive or any other cloud service. Cloud backup remains a separate future feature requiring least-privilege provider permissions and explicit consent.

## 8. Encrypted safety-archive preparation milestone (Batch #290)

The backend now has a separately callable operation that prepares the user-selected encrypted pre-restore safety archive without performing a restore. It acquires the shared runtime operation gate first, then the same database mutex used by all ConversationStore operations. While both guards are held, it creates the guarded SQLite snapshot, encrypts it using the existing authenticated .msbackup format, decrypts it into a private verification workspace, and requires full SQLite integrity, foreign-key, schema, and v2 manifest verification before publishing with an atomic no-overwrite hard link. Temporary plaintext cleanup failures are surfaced. Regression tests cover successful verification, existing-destination preservation, and fail-fast database/runtime contention.

This is a backend preparation primitive only. It is not exposed in the UI, is not part of the restore preview, and does not modify the live database. The actual restore transaction, rollback, crash recovery, and physical-device validation remain incomplete; restore stays unavailable.


## 9. Isolated restore-candidate staging milestone (Batch #291)

The backend now has a private staging primitive that first verifies a v2 SQLite backup, copies it into a separate temporary SQLite database with rusqlite's SQLite online-backup API, and then runs the full backup verifier against the copied candidate. It compares schema version, every aggregate content count, and all available manifest metadata with the original. The candidate owns its temporary workspace and removes it when dropped. The helper does not open or mutate the live ConversationStore connection and is not registered as a restore command. This validates the SQLite copy mechanism in isolation; it does not prove live restore, rollback, or crash recovery.


## 10. Encrypted restore-candidate staging milestone (Batch #292)

A user-selected encrypted `.msbackup` can now be decrypted into a private temporary workspace and passed through the isolated SQLite candidate staging path. The source is fully verified, copied using SQLite's online-backup API, and the candidate is fully re-verified against its source schema, manifest, and aggregate inventory. The decrypted source workspace is explicitly removed before the candidate is returned; cleanup failure aborts staging and discards the candidate. Wrong passwords and invalid encrypted sources fail without modifying the encrypted source or live database. This is preparation only: no live restore, rollback, crash recovery, or UI enablement is included.


## 11. Guarded live-connection copy and verification primitives (Batch #293)

The restore guard now exposes two private backend primitives. The first copies a previously staged and verified candidate into the existing live SQLite connection using SQLite's online-backup API while the exclusive database mutex is held. The second snapshots that guarded connection into a private temporary workspace, runs the full backup verifier, and compares schema version and every aggregate inventory count against the candidate. Temporary verification storage is explicitly closed and cleanup failures are surfaced.

Automated tests exercise the copy while holding the runtime gate and database guard, confirm the target database reflects the candidate inventory after the guard is released, and prove that a mismatched live inventory is rejected without mutation. These primitives are not registered as a command and are not connected to UI. They do not yet provide the complete encrypted safety-archive + rollback transaction, crash recovery, or physical-device validation; restore remains unavailable.


## 12. Batch #293 regression correction

The v2 `midsunday_backup_manifest` is backup-container metadata and must not remain in the live application database after a candidate is copied into the existing connection. The guarded copy now explicitly closes the SQLite online-backup handle and removes that backup-only table before any destination verification snapshot is generated. This keeps the live schema clean and allows the normal backup writer to create a fresh manifest in the verification snapshot.

The aggregate mismatch test now deliberately uses a target database with two conversations against a one-conversation candidate. The earlier version used different text but identical aggregate counts, which could not be expected to fail an inventory-only comparison. Restore remains disabled pending the complete safety archive, rollback, and crash-recovery transaction.


## 13. Exact application-record destination verification (Batch #300)

The guarded destination check now compares a SHA-256 fingerprint of every row and typed column value across the application-owned tables, in addition to the full SQLite verifier, schema version, and aggregate inventory. Table and row ordering is stable, values are encoded with explicit SQLite type tags and lengths, and the digest remains internal: no conversation text, memory content, identifiers, or fingerprint is exposed in UI or logs. Backup manifest metadata and SQLite-managed FTS implementation tables are excluded because they are container/derived data rather than source application records.

The regression test now deliberately gives the candidate and live database equal aggregate counts but different conversation content. Verification must reject this same-count mismatch without mutating the target. This strengthens only the private verification primitive; it does not add rollback, crash recovery, a restore command, or UI enablement. Restore remains unavailable.


## 14. Guarded rollback primitive and injected verification failure (Batch #302)

The guarded database layer now provides a rollback-aware candidate application primitive. It attempts the requested candidate copy and exact destination verification while the caller retains the runtime-operation gate and database mutex. If copying or verification fails, it copies the separately staged pre-restore candidate back into the existing live connection and verifies that rollback with the full integrity, schema, inventory, and application-record fingerprint checks.

A deterministic regression test injects a post-copy verification failure, confirms that the pre-restore candidate is copied back, and verifies that the original conversation content survives. If rollback itself cannot be verified, the helper returns an explicit critical recovery error and instructs the caller to preserve the encrypted safety archive and stop using the database.

This is still a private transaction building block, not a complete restore workflow. The caller must create and retain the encrypted safety archive and both verified candidates, keep the runtime/database guards for the entire operation, and handle a critical rollback failure with a persistent recovery-blocked state. Crash/restart recovery, transaction-boundary failure injection, and physical-device validation remain outstanding. No restore command or UI is enabled.

## 15. Rollback failure-boundary regression coverage (Batch #304)

The guarded rollback helper now routes both candidate copies and both verification steps through private operation seams. Production calls still use the real SQLite online-backup copy and exact destination verifier; the seams exist only to inject deterministic test failures. Regression coverage now includes an initial candidate-copy failure followed by a verified rollback, a rollback-copy failure that produces the critical recovery error, and a rollback-verification failure that produces the same critical error. The latter test performs a separate exact verification afterward to confirm the rollback copy restored the original records even though the injected verifier intentionally reported failure.

These tests exercise additional in-process failure boundaries only. They do not persist a recovery-blocked state, simulate abrupt process termination, prove journal recovery after a crash, or enable restore. Those requirements and physical Windows/Linux/macOS validation remain release gates.

## 18. Recovery marker idempotence and failure coverage (Batch #307)

Writing a marker is now idempotent when a valid marker already exists: the writer validates it and reports success without overwriting the original record. This does not weaken startup protection; normal startup still rejects any valid, malformed, or unsupported marker.

Regression tests now cover rollback-verification failure persisting a marker and blocking startup, plus marker-write failure returning a distinct critical manual-recovery warning without falsely claiming that a marker exists. Restore remains private and unavailable; recovery-only startup, crash/restart testing, and physical platform validation are still outstanding.

## 17. Rollback failure persists the recovery block (Batch #306)

The guarded restore transaction now accepts a recovery-state writer and invokes it whenever rollback copying or rollback verification fails. The marker is written before the critical error is returned. If marker creation succeeds, the error explicitly reports that normal startup will be blocked; if marker creation fails, the error escalates to a manual-recovery warning while instructing the user to preserve the encrypted safety archive and stop using the database.

A regression test injects an initial destination-verification failure followed by rollback-copy failure, then confirms that the marker exists and the normal-startup guard rejects the application data directory. The production transaction entry point supplies the persistent marker writer. This remains a private transaction primitive: no restore command or UI is enabled, and abrupt process termination/restart recovery and physical-device validation remain outstanding.

## 16. Persistent recovery marker and fail-closed startup (Batch #305)

A small versioned recovery marker now lives in the application data directory, outside SQLite. It contains only a fixed reason code, format version, and timestamp; it never stores conversation content, database paths, backup paths, passwords, or arbitrary error strings. Marker creation uses exclusive create semantics and flushes the file. Existing markers are never overwritten. If a marker is present but malformed, incomplete, unreadable, or from an unsupported version, startup fails closed.

Application setup checks this marker before opening the SQLite database. A valid marker also blocks normal startup and instructs the user to preserve the encrypted pre-restore safety archive. The marker writer is currently an internal primitive with regression tests; it is not yet wired into the rollback failure path, and there is intentionally no command to clear it. A future explicit recovery flow must verify the recovered database before clearing the marker. This milestone does not provide crash/restart transaction recovery or enable restore.


## 19. Strict and bounded recovery-marker validation (Batch #308)

Recovery-marker parsing now accepts only a regular file no larger than 256 bytes. The parser caps the actual read as well as checking the reported file size, so a marker that grows between inspection and reading cannot trigger an unbounded allocation. The v1 JSON structure rejects unknown fields rather than silently accepting an unexpected marker shape. Directories and other non-regular marker paths fail closed. Regression tests cover oversized content, unknown fields, and a non-regular path. Normal startup remains blocked for any present invalid marker; this batch adds no marker-clearing mechanism, recovery UI, or restore entry point.


## 20. Recovery-marker process-restart verification (Batch #310)

A regression test now writes the persistent recovery marker in the parent test process and launches the current Rust test binary as a separate child process. The child invokes the same startup guard used by application setup and must reject the marked data directory. The probe is inert during normal test-suite execution unless its test-only environment variable is present. This demonstrates persistence across a process restart, but it is not a power-loss durability test, does not simulate interruption inside a restore transaction, and does not prove SQLite journal recovery. Marker clearing, a recovery-only startup interface, and restore remain unavailable.


## 20. Fresh-process recovery guard matrix (Batch #311)

The child-process regression probe now accepts an explicit test-only expected outcome. The suite verifies that a clean application-data directory remains eligible for normal startup in a fresh process, while valid, malformed/partial, and unsupported-version recovery markers all fail closed in an independent process. The probe remains inert during ordinary test execution unless both private test-only environment variables are present.

This is process-boundary validation of startup-marker interpretation only. It does not simulate power loss, validate SQLite journal recovery, clear a marker, expose a recovery UI, or enable restore. Those remain separate safety gates.


## 21. Persistent restore-in-progress startup block (Batch #497)

The private restore transaction now creates the persistent recovery marker after the encrypted pre-restore safety archive has been published and immediately before the first live-database write. Normal application startup checks this marker before opening SQLite and therefore remains blocked if the process exits unexpectedly during the copy or verification phase.

The marker is cleared only after the requested candidate has been verified, or after a failed request has been rolled back and the original candidate has been verified. If marker creation fails, the live database is not changed. If marker removal cannot be confirmed, the transaction reports a critical recovery condition rather than claiming a clean completion. Existing legacy rollback-failure markers remain recognized.

Regression coverage verifies that the marker is present before the copy callback runs, successful restore clears it after exact verification, and a failed restore with verified rollback clears it only after the original database is confirmed. Separate child-process tests cover marker interpretation after restart. This is stronger fail-closed process-restart protection, not power-loss testing or physical-device validation. Restore remains unavailable.

## 19. Restore preflight failure-path regression coverage

The private encrypted restore transaction now has explicit regression coverage for three additional refusal paths: an incorrect archive password, a truncated encrypted source, and contention on the live database mutex. Each test confirms that no pre-restore safety archive is published and that the original live conversation title and message content remain unchanged. The successful transaction test also checks the restored conversation and message contents rather than relying only on aggregate counts.

These are in-process preflight and serialization tests. They do not simulate abrupt process termination, prove SQLite journal recovery across a crash, or satisfy physical-device validation. The restore command and UI remain disabled.


## 22. Interrupted rollback process-boundary test

A child-process regression test now exercises the rollback side of the persistent recovery lifecycle. It creates the recovery marker, applies the requested candidate, injects a requested-candidate verification failure, copies the pre-restore candidate back into the live SQLite connection, and pauses before rollback verification. The parent forcibly terminates that process. A separate fresh test-runner process must still refuse normal startup because the recovery marker remains present. Test-only direct inspection also confirms that SQLite can reopen the completed rollback copy and that the original conversation and message are intact.

This proves process-termination handling at the completed-rollback-copy / pre-verification boundary. It does not simulate power loss, storage-controller cache loss, interruption during the SQLite copy itself, or physical Windows/Linux/macOS shutdown behaviour. The persistent marker remains in place after interruption, and restore remains disabled pending further boundary tests and physical-device validation.


## 23. Process termination during a partial rollback copy

A new child-process regression test injects failure of requested-candidate verification, begins the SQLite online-backup operation that copies the pre-restore candidate back into the live database, advances exactly one page, and then pauses. The parent forcibly terminates the child while the rollback backup operation is still active. A separate process must continue to refuse normal application startup because the persistent recovery marker remains. Test-only direct inspection then lets SQLite perform its journal recovery and checks that the resulting database passes an integrity check.

This test does not assert which complete database image survives the interrupted online-backup operation; it asserts SQLite structural integrity and the fail-closed startup block. It does not simulate power loss, storage-controller cache loss, or physical device shutdown. Restore remains unavailable pending broader validation and physical testing.


## 24. Safety-archive publication interruption boundary

The private restore transaction now routes publication through one shared helper that creates the destination with an atomic no-replace hard link. On Unix platforms, it also syncs the destination's containing directory before the transaction is allowed to create the recovery marker or write to the live database. If that directory sync fails, the archive is left in place and the restore stops before touching live SQLite. On Windows, publication remains atomic and no-replace, but this portable implementation does not claim that the directory entry is power-loss durable.

A child-process regression test publishes a complete encrypted safety archive, signals the parent, and pauses before any recovery marker or live-database write. The parent forcibly terminates the child and confirms that the published archive is complete and authentic, the original live conversation remains unchanged, and no recovery marker was created. This tests process termination immediately after publication, not power loss, storage-cache loss, or physical shutdown. Restore remains unavailable.


## 25. Interrupted encrypted safety-archive creation

The encryption writer now has a test-only chunk boundary hook. A child-process regression test writes one authenticated encryption chunk into the private temporary output, pauses before finalization/publication, and is forcibly terminated. The destination archive must remain absent; the only orphaned output is the unpublished temporary encrypted file. On Unix, that file is verified to have owner-only permissions before the test removes it. The transaction's live-database mutation and recovery-marker steps remain strictly after successful encryption, decryption, full verification, and publication.

This validates process termination during encrypted-file creation and the absence of a partial published archive. It does not test power loss, storage-cache loss, automated cleanup of temporary files after an ungraceful process exit, or physical device shutdown. A temporary encrypted file can remain after abrupt termination and should be cleaned up only through a separately validated safe cleanup policy. Restore remains unavailable.
\n\n## 26. Integrated interruption during restore safety-archive encryption\n\nThe earlier encryption-writer interruption test remains useful for the file-format boundary, but transaction-level coverage now exercises the actual private restore orchestration. A child process opens the live database, prepares the requested encrypted restore candidate, acquires the restore/runtime and database guards, snapshots the live database, stages its rollback candidate, and pauses after writing the first authenticated chunk of the pre-restore safety archive. The parent forcibly terminates the child before encryption finalization, archive publication, recovery-marker creation, or any live-database write.\n\nThe parent then reopens the live database and verifies the original conversation and full message content remain unchanged, confirms no safety archive was published, and confirms no recovery marker exists. The test-only pause is selected by a private environment variable and is absent from production builds. This is process-termination coverage only: it does not simulate power loss, storage-cache loss, or physical shutdown. Restore remains unavailable pending further boundary tests and physical Windows/Linux/macOS validation.

## 27. Integrated interruption after safety-archive verification and before publication

The private restore transaction now has a test-only pause after the complete pre-restore safety archive has been encrypted, decrypted, and fully verified as a valid database backup, but before the atomic no-replace publication step. A child process runs the actual restore orchestration and is forcibly terminated at this exact boundary.

The parent confirms that the destination archive and recovery marker were never created, then reopens the original live database and verifies every original message. It also inspects the abandoned temporary workspaces: the encrypted temporary archive remains decryptable and valid, while both temporary workspaces are explicitly restricted to owner-only (mode 0700) on Unix before any snapshot data is written. The restriction is applied by the restore implementation rather than relying on the process umask or temporary-directory defaults. This explicitly records that abrupt termination can leave a plaintext snapshot and a verified encrypted temporary archive behind; private directory permissions reduce exposure to other local users but do not remove the data or protect it from the same account. Automatic orphan cleanup remains a separate security milestone.

This is process-termination coverage only. It does not simulate power loss, storage-cache loss, or physical shutdown, and it does not make restore available. Physical Windows/Linux/macOS validation remains required.

## 28. Explicit permissions for restore workspaces

Restore workspace creation now explicitly sets both the plaintext snapshot workspace and encrypted archive workspace to owner-only mode 0700 on Unix before any database snapshot or encrypted archive bytes are written. If either permission change fails, the transaction stops before writing sensitive data. This avoids depending on the process umask or library defaults. On non-Unix platforms, the implementation still relies on the platform's temporary-directory security model; Windows ACL behaviour and macOS/Linux physical-device behaviour require validation. This does not solve orphan cleanup after abrupt termination.
## 29. Restore workspace path-race investigation and implementation decision (2026-12-02)

**Status: investigation recorded; production implementation not yet approved. Restore remains unavailable.**

The current restore workspace manager holds a cross-process lock, but its workspace-root preparation, enumeration, deletion, and temporary-directory creation still use ordinary path-based filesystem operations. The restore transaction also passes ordinary filesystem paths to encryption/decryption and rusqlite snapshot, candidate, and verification operations. A capability-backed cleanup implementation alone would therefore not close the transaction's full path-substitution boundary.

### Findings

- cap-std's filesystem Dir represents an already-open directory and provides directory-relative file and child-directory operations. On Windows, constructing a Dir from a standard file requires that the handle was opened without FILE_SHARE_DELETE; this is relevant to pinning the workspace root.
- The Dir API documentation explicitly warns that even handle-oriented remove_open_dir and remove_open_dir_all are not guaranteed atomic against a concurrent rename. Cleanup must not treat a directory handle as a universal atomic-delete guarantee.
- The current rusqlite connection-opening and backup APIs accept filesystem paths. They do not provide a safe, portable way to pass an already-open directory-relative file handle directly to SQLite.
- SQLite's VFS boundary is the technically appropriate integration point if SQLite must open, create, delete, lock, and sync files relative to pinned capabilities. A correct implementation must cover the database file and SQLite sidecars/journal/temp files, not only the primary database pathname.
- The available Rust VFS candidates need a dedicated compatibility and security proof. In particular, rsqlite-vfs is a low-level VFS implementation toolkit with limited documented API coverage in its current published documentation, and its documented dev dependency on libsqlite3-sys does not itself establish compatibility with this repository's rusqlite/libsqlite3-sys versions. The older sqlite-vfs project describes itself as a prototype, lacks WAL support in its stated limitations, and is not suitable as an assumed production solution.

### Decision

1. Do not add either VFS crate as a production dependency based only on its existence or a successful compile.
2. Build an isolated proof of concept against the exact SQLite and rusqlite versions selected by this repository. The prototype must demonstrate the required file operations and locking semantics on Windows, Linux, and macOS.
3. Before any production integration, document and test handling for the main database, rollback journal or WAL/SHM files as configured, temporary files, file deletion/access checks, directory syncing, lock transitions, and crash/restart behaviour.
4. In parallel, refactor workspace-root ownership and workspace lifecycle around pinned directory capabilities, with adversarial rename/reparse-point/symlink tests. This is defence in depth, not a substitute for SQLite VFS integration.
5. If a portable, auditable VFS cannot be demonstrated without unacceptable unsafe-code or maintenance risk, keep restore unavailable and reconsider the restore staging architecture rather than weakening the path-safety requirement.

### Acceptance gates

- A malicious concurrent rename or replacement cannot redirect any plaintext snapshot, candidate, verification, journal, or cleanup operation outside the pinned app-owned workspace.
- All SQLite-required file operations and lock semantics are covered by integration tests on all three desktop operating systems.
- Adversarial tests verify that symlinks/reparse points and path traversal are rejected and that unrelated files outside the workspace remain unchanged.
- Forced process termination at each transaction boundary leaves the live database structurally recoverable and the persistent recovery marker blocks normal startup where required.
- The implementation has a reviewed dependency/license/maintenance assessment and introduces no required network service or paid component.
- Physical Windows 10/11, Linux, and macOS crash/restart validation is completed before restore can be enabled.

**Scope note:** This record is an engineering decision and research checkpoint. It does not claim that the race is fixed, does not enable restore, and does not authorize a new restore command or UI.


## 30. SQLite VFS proof-of-concept compatibility gate (2026-12-02)

**Status: candidate API investigated; no VFS dependency or production code added. Restore remains unavailable.**

The first candidate review has narrowed the work but has not yet established that a custom VFS can safely serve this application's existing rusqlite connection and backup flow.

### Repository baseline

- The desktop shell currently declares `rusqlite = 0.32` with `bundled` and `backup`.
- No `Cargo.lock` is present at `prototype/desktop-shell/src-tauri/Cargo.lock`. Therefore, the exact resolved transitive SQLite binding is not pinned in the repository and must be established by a controlled dependency-resolution step before claiming ABI compatibility.
- The published rusqlite 0.32 line uses the libsqlite3-sys 0.30 generation. This is materially different from treating the current VFS toolkit's development dependency on libsqlite3-sys 0.38.2 as proof of compatibility.

### Candidate review: rsqlite-vfs 0.2.0

The current published `rsqlite-vfs` crate is a low-level toolkit, not a ready-made capability-backed filesystem. It exposes a `VfsStore` abstraction and callback traits, including operations for open, delete, access checks, sync, and locking. Its implementation uses unsafe SQLite C callbacks and its public documentation has limited coverage. The crate's own API warns that WAL requires shared-memory overrides; the memory VFS is explicitly single-threaded and is not a persistence backend.

This means a real proof must implement an OS-backed store that opens every file relative to a retained directory capability, holds opened handles, rejects traversal/reparse points, and supplies correct SQLite lock and shared-memory behaviour. A pathname-prefix check followed by ordinary `std::fs` calls would reproduce the original weakness and is not acceptable.

The VFS crate's internal SQLite FFI declarations and callback registration must be proven to operate against the exact SQLite library linked by rusqlite. A successful Rust compile alone is insufficient: duplicate SQLite linkage, ABI mismatch, incompatible SQLite compile options, or registration against a different SQLite instance would invalidate the result.

### Decision and next experiment

1. Do not add `rsqlite-vfs`, `sqlite-vfs`, or a second SQLite binding to production dependencies in this checkpoint.
2. Establish and pin the exact resolved `rusqlite` / `libsqlite3-sys` / bundled SQLite versions for the experiment. Review whether adding a lockfile is appropriate for this desktop application and its cross-platform CI.
3. Create an isolated, non-production experiment that registers a custom VFS against the same linked SQLite instance used by rusqlite, then opens a database through rusqlite's explicit VFS selection API.
4. Prove the VFS receives the primary database and every required rollback-journal or WAL/SHM, temporary-file, delete, access, sync, and lock operation. Force rollback-journal and WAL modes separately; do not infer WAL correctness from a journal-mode default.
5. Implement the backend with pinned directory capabilities and OS-native handle-relative operations. Add adversarial concurrent rename/replacement tests and verify an outside sentinel is never modified.
6. Run the experiment on Windows, Linux, and macOS. Review unsafe callback boundaries, dependency maintenance, licenses, and exact SQLite compile options before considering production integration.

### Stop conditions

Stop and reject this candidate if it requires two independently linked SQLite libraries, cannot share the exact SQLite instance with rusqlite, lacks a correct cross-platform WAL/shared-memory and lock implementation, or needs unauditable unsafe pathname handling. If rejected, evaluate a small application-owned VFS layer against the same test contract or redesign restore staging; do not weaken the path-race acceptance criteria.

**Scope note:** This is a compatibility and experiment plan, not a completed VFS, not a path-race fix, and not authorization to expose or enable restore.


## 31. rsqlite-vfs upstream example review (2026-12-02)

**Status: API example reviewed; candidate is not yet compatible with the application's production requirements. No dependency added. Restore remains unavailable.**

The upstream `implement-a-vfs` example was reviewed rather than relying only on the crate summary. It demonstrates the trait surface, but it is a tutorial memory VFS and must not be mistaken for a filesystem-backed implementation.

### What the example actually proves

- It registers a VFS and opens a database using raw `libsqlite3_sys::sqlite3_open_v2`; it does not demonstrate opening the VFS through this application's `rusqlite::Connection`.
- Its file store is an in-memory `HashMap` of byte vectors, not an OS filesystem backend and not a pinned-directory capability implementation.
- Its lock and unlock callbacks are no-ops, and its comments explicitly state that they do not coordinate transactions between SQLite connections.
- Its storage sync callback is a no-op because the example is memory-only.
- The example demonstrates ordinary named-file operations, but does not establish a persistent, cross-process locking, WAL/shared-memory, crash-consistent backend.

These are reasonable tutorial choices for a single-threaded memory VFS; they are disqualifying assumptions for restore staging.

### Revised proof-of-concept order

1. First build a tiny compatibility smoke test that uses the same `rusqlite 0.32` connection API and the same linked bundled SQLite instance as the desktop shell. Register a uniquely named test VFS and prove that `Connection::open_with_flags_and_vfs` actually reaches its callbacks.
2. Record the resolved `libsqlite3-sys` package and SQLite source version from Cargo's dependency graph/build output. Do not infer runtime identity from crate version strings alone.
3. Instrument and assert callbacks for database open, journal creation/deletion, access checks, sync, and locking in rollback-journal mode. Then separately force WAL mode and assert shared-memory and WAL callbacks.
4. Only after that smoke test succeeds, implement a persistent OS-backed test store using directory-relative handles. Keep the test backend independent of restore transaction code until it meets the adversarial path-race contract.
5. Reject any design that routes rusqlite through one SQLite instance while registering the VFS with a different instance, or that uses tutorial no-op lock/sync implementations.

### Compatibility caveat

The upstream example's use of a raw `libsqlite3_sys` API is not proof that its VFS registration can be safely shared with the SQLite instance bundled by rusqlite. The crate's low-level registration API is unsafe and its safety contract requires matching VFS callback layouts, application data, threading, and resource lifetimes. This boundary needs an executable integration test and code review before any dependency can be approved.

**Scope note:** This review narrows the experiment and explicitly excludes the tutorial memory VFS as a restore backend. It does not implement or fix the restore path race.

## 32. SQLite VFS FFI boundary review (2026-12-02)

**Status: source-level FFI review completed; executable rusqlite compatibility remains unproven. No dependency or production code added. Restore remains unavailable.**

The published `rsqlite-vfs 0.2.0` source was inspected beyond its README and example. It defines its own public `ffi` module containing SQLite C types and uses those declarations throughout its VFS callback and registration implementation. The crate is `no_std` and its published normal dependency list is limited to `thiserror`; `libsqlite3-sys ^0.38.2` is listed as a development dependency, not a normal runtime dependency.

### What this changes—and what it does not

- The earlier version-number comparison alone does not prove that rsqlite-vfs necessarily links a second SQLite library: its FFI module declares the C interface itself, while the repository's rusqlite dependency supplies the bundled SQLite library symbols.
- Conversely, this source layout does not prove that the VFS registration calls and rusqlite connections reach the same linked SQLite instance in the final application binary. That must be shown by an executable integration test and link/dependency inspection on each target.
- The crate's registration API is explicitly unsafe. Its documented contract requires matching C layouts, callback tables, app-data types, pointer/resource lifetimes, and SQLite/backend threading and aliasing rules. The registration handle must remain alive while SQLite can call the VFS; explicit unregistration is unsafe and requires all connections/files and callback references to be retired first.
- The built-in memory VFS remains unsuitable as a restore backend: its own source states that sync and lock operations are no-ops and that it does not coordinate separate connections. It can only be considered as a disposable test fixture for registration/callback routing, never as evidence of persistence, locking, or crash safety.

### Updated smoke-test requirements

1. Build a separate test-only crate or isolated integration target that depends on the exact repository `rusqlite 0.32` configuration and the candidate VFS crate. Do not add the candidate to the desktop shell's production dependency graph.
2. Register a uniquely named VFS, keep its registration owner alive for the complete connection lifetime, and open the database using `rusqlite::Connection::open_with_flags_and_vfs`.
3. Use an instrumented test VFS/store and assert that rusqlite-triggered SQL operations reach its callbacks. A memory-only fixture may establish callback routing but must not be reported as an OS filesystem, locking, WAL, or durability test.
4. Capture the resolved Cargo dependency graph, the final link inputs, and SQLite runtime/source version. Fail the experiment if the registration and connection are not demonstrably using one compatible SQLite instance.
5. After callback routing is proven, separately test a real capability-backed store, rollback-journal locking, WAL/SHM behaviour, sync semantics, process restart, and adversarial path replacement on Windows, Linux, and macOS.

### Decision

The FFI review removes one overly broad assumption: the VFS crate's dev-dependency version is not by itself proof of a duplicate runtime SQLite library. However, its own raw FFI and unsafe registration surface make the integration proof more important, not less. Proceed with the isolated smoke test only; do not add the crate to production or relax any restore acceptance gate.

**Scope note:** This is a source-level compatibility checkpoint. It does not prove same-instance integration, implement a filesystem backend, fix the workspace path race, or enable restore.

## 33. Isolated rusqlite/VFS registration smoke test (2026-12-02)

**Status: test harness added; result pending cross-platform CI. The harness is non-production and uses only the candidate crate's memory VFS. Restore remains unavailable.**

A small isolated Rust package now tests the integration question that source review could not settle: can the candidate VFS register itself in SQLite such that a connection opened through this application's rusqlite 0.32 API can select that registered VFS by name?

### Test design

- The package lives under `tools/sqlite-vfs-compat` and is not a dependency of the desktop application.
- It pins the direct experiment dependencies to `rusqlite = 0.32`, `rsqlite-vfs = 0.2.0`, and `rand = 0.8`.
- It installs the candidate's built-in `memvfs` on the test thread, then calls `Connection::open_with_flags_and_vfs` with the registered VFS name.
- It executes a create/insert/read SQL round trip and reports SQLite's runtime version. Successful named-VFS selection is evidence that registration and rusqlite's connection share a usable SQLite VFS registry in this test binary.
- CI prints the resolved `libsqlite3-sys` dependency tree and runs the same test on Windows, Linux, and macOS.

### Strict interpretation

This is only a registration/callback-routing smoke test. The built-in memory VFS is volatile, single-threaded, and has no-op locks and sync. It does not validate a filesystem backend, durability, crash recovery, cross-process locking, WAL/shared memory, or capability-relative path safety. It is not a restore implementation and must never be used for user backup data.

### Next gates

1. Confirm the smoke test passes on all three CI operating systems and inspect the resolved SQLite dependency graph.
2. If it fails due to linkage, ABI, or registration visibility, reject this candidate integration and investigate without changing production dependencies.
3. If it passes, design a separate persistent OS-backed test store with pinned directory handles and real locking/sync semantics. Test rollback-journal and WAL modes independently.
4. Keep the test package isolated from the shipping app until the full security, durability, and physical-device acceptance criteria are met.

**Scope note:** Adding this harness does not prove it passes yet, does not fix the workspace path race, and does not enable or expose restore.
## 34. Persistent capability-backed VFS feasibility review (2026-12-02)

**Status: interface feasibility reviewed; no persistent backend implemented and no production dependency added. Restore remains unavailable.**

The #538 cross-platform smoke test passed on Windows, Linux, and macOS. Its CI dependency graph resolved `rusqlite 0.32.1 -> libsqlite3-sys 0.30.1`; the isolated test selected the registered `memvfs` and completed its SQL round trip on all three targets. This establishes a usable registration path in the test binary. It does not establish filesystem persistence, cross-process locks, or durability.

### Candidate API surface

The published `rsqlite-vfs 0.2.0` traits provide a plausible separation between SQLite callbacks and a platform storage backend:

- `VfsStore::open_file`, `access`, `full_pathname`, and `delete_file` own the named-file namespace and open/close lifecycle.
- `VfsFile` owns per-open-handle reads, writes, truncation, sync, SQLite lock transitions, and reserved-lock checks.
- The file handle remains the I/O authority after open; I/O is not supposed to resolve the filename again.
- The delete callback receives SQLite's directory-sync request. The backend must honor it rather than treating file-data sync as sufficient.
- `VfsFilesManager` is a separate synchronous namespace-management interface and must not be confused with the callbacks needed by the SQLite pager.

These traits define obligations, not implementations. In particular, the crate does not supply a production OS-backed file store or cross-platform lock manager.

### First scope: rollback-journal mode only

The default `SQLiteIoMethods` table advertises I/O method version 1. Its documented default does not supply WAL shared-memory callbacks; raising the version number without implementing the callbacks is invalid.

A narrowly scoped first experiment may therefore target SQLite rollback-journal mode only, provided executable tests prove all of the following:

1. The VFS is explicitly configured and opened in rollback-journal mode.
2. A request to switch to WAL is refused or remains in the supported journal mode; it must never silently proceed without required shared-memory coordination.
3. Main database, rollback journal, temporary files, hot-journal recovery, and journal deletion all use the capability-backed store.
4. The VFS reports only storage guarantees it actually provides.

This is a research boundary, not a claim that version 1 automatically makes WAL safe or impossible. WAL remains unsupported until a separately reviewed shared-memory implementation exists.

### Required backend architecture

1. **Pinned namespace authority:** acquire and retain an open directory capability for the private restore workspace. Every named open, existence check, delete, and directory sync must be relative to that retained capability. Do not turn a checked pathname back into an ordinary `std::fs` operation.
2. **Strict logical-name validation:** accept only the exact generated database/journal/temp names allowed by the restore transaction. Reject absolute paths, parent traversal, unexpected separators, alternate streams, URI surprises, symlinks, and reparse-point escapes. SQLite's canonical-name and journal-suffix behaviour must be tested, not guessed.
3. **Handle-bound I/O:** retain the opened OS file handle from `xOpen` through `xClose`. Reads, writes, truncation, and sync operate on that handle, even if an attacker renames or replaces the directory entry.
4. **Identity-safe deletion:** DELETEONCLOSE must remove the originally opened object, not a same-name replacement. Directory-entry operations need explicit platform-specific race analysis.
5. **Real lock manager:** implement SQLite's SHARED, RESERVED, PENDING, and EXCLUSIVE protocol across threads, processes, and all supported operating systems. A process-local mutex is not a substitute. POSIX process-associated lock semantics, Windows byte-range locking, macOS behaviour, handle lifetime, and lock cleanup after process termination all require dedicated tests.
6. **Durability:** implement file sync for SQLite's requested sync modes and directory sync after namespace changes when requested. Map each platform's APIs explicitly; do not advertise atomic-write or power-loss guarantees without evidence.
7. **Failure discipline:** convert recoverable backend errors to SQLite VFS errors, never unwind through C callbacks, and ensure partially completed opens/locks/deletes remain recoverable and observable.

### Required test programme before production consideration

- Callback instrumentation proves every database, journal, temporary, access, delete, and sync operation reaches the custom backend.
- SQL integration tests cover create, update, commit, rollback, reopen, hot-journal recovery, and journal deletion.
- A WAL-mode request is explicitly tested and rejected as unsupported for this first backend.
- Cross-process tests prove each lock transition, contention result, reserved-lock check, process-exit cleanup, and absence of lock leakage.
- Adversarial tests race directory rename/replacement, symlink/reparse-point insertion, path traversal, and same-name file replacement; an outside sentinel must never be read, changed, or deleted.
- Fault injection covers short writes, disk-full, sync failure, delete failure, and interruption at every transaction boundary.
- Crash/restart tests verify that the durability claims match observed rollback-journal recovery.
- Windows, Linux, and macOS CI runs are required, followed by physical-device testing on each OS before any restore exposure.

### Decision and next engineering gate

Proceed with a **test-only rollback-journal backend prototype** only after the namespace and locking primitives are selected and their OS semantics are documented. Keep it outside the desktop application's shipping dependency graph. Do not add WAL support in this prototype. If reliable cross-process locking or identity-safe directory operations cannot be implemented on any supported OS, reject the backend or redesign restore staging rather than weakening the security contract.

The existing `cap_std::fs::Dir` is a useful pinned-directory abstraction, including an important Windows requirement that its underlying handle not share delete access. Its own documentation also warns that handle-oriented recursive directory removal is not guaranteed atomic against concurrent rename. Therefore it is not, by itself, proof that the workspace cleanup race is solved.

**Scope note:** This review maps the candidate interfaces and defines the next proof. It does not implement a persistent VFS, prove a locking or durability backend, fix the restore workspace path race, or authorize restore to be enabled or exposed.


## 35. Cross-platform namespace, deletion, and lock primitive audit (2026-12-02)

**Status: platform constraints documented; no persistent VFS backend or production code added. Restore remains unavailable.**

The next experiment must not begin by wrapping ordinary path operations in a directory-capability type. The existing restore workspace code still performs cleanup and temporary-directory creation through ordinary paths after checking the root. The VFS prototype needs a stronger, explicitly tested contract.

### Directory capabilities: useful but incomplete

The `cap-std 4.x` API provides a useful pinned directory handle. Its documentation states that `Dir::from_std_file` must receive a Windows handle opened without `FILE_SHARE_DELETE`, and its relative open/create/remove operations are rooted at that handle. However, the same API explicitly says that `remove_open_dir` and `remove_open_dir_all` are not guaranteed atomic against a concurrent rename.

Consequences:

- A retained `cap_std::fs::Dir` is a candidate namespace authority for opening and operating on children, not a complete proof of race-free workspace cleanup.
- Windows directory handles must retain the no-delete-sharing property for the lifetime required by the design.
- The prototype must not claim that handle-relative recursive removal is identity-safe under concurrent rename.
- The exact operation used to remove a file or directory entry must be reviewed separately on Unix and Windows. A pre-delete identity check followed by a name-based delete is not acceptable unless the race between those operations is closed by the platform primitive.

Reference: https://docs.rs/cap-std/latest/cap_std/fs/struct.Dir.html

### Required platform-specific deletion proof

Before implementing `VfsStore::delete_file` or `DELETEONCLOSE`, produce and test a platform-specific operation that removes the originally opened object or safely refuses:

| Platform | Required proof | Current decision |
| --- | --- | --- |
| Linux | Directory-relative open and namespace operations; demonstrate how deletion remains bound to the intended object under same-name replacement and concurrent rename | Not yet selected |
| macOS | Equivalent directory-relative operations and a demonstrated identity-safe deletion strategy; do not assume Linux-specific primitives are available | Not yet selected |
| Windows | Retain a directory handle without delete sharing; demonstrate deletion of the intended opened object without dropping into a vulnerable path-based remove/reopen sequence | Not yet selected |

The test must race rename/replacement and symlink or reparse-point insertion while checking an outside sentinel. It must also cover deletion when SQLite has already closed the file handle, because the VFS delete callback is name-based and cannot assume a live file handle is always available.

### SQLite locking is a separate backend

The `rsqlite-vfs 0.2.0` `VfsFile` contract requires real `lock`, `unlock`, and `check_reserved_lock` behaviour. It explicitly requires reserved-lock checks to account for other connections and, where relevant, other processes. A process-local mutex is insufficient.

The prototype must implement and test SQLite's complete rollback-journal lock transitions (SHARED, RESERVED, PENDING, EXCLUSIVE), including contention, failed upgrades, downgrade, process exit, and reserved-lock queries. A generic Rust file-lock crate must not be accepted merely because it compiles: its exact OS primitive and semantics must be inspected for each target, including whether locks are process-associated or open-handle-associated and how duplicate handles, fork/process exit, and concurrent connections interact.

The test harness must launch separate processes. Thread-only tests cannot establish cross-process correctness. Until a single lock design is demonstrated on Windows, Linux, and macOS, the VFS backend must not advertise multi-process safety.

References:
- https://docs.rs/rsqlite-vfs/0.2.0/rsqlite_vfs/trait.VfsFile.html
- https://docs.rs/rsqlite-vfs/0.2.0/rsqlite_vfs/trait.VfsStore.html
- https://www.sqlite.org/lockingv3.html

### Required next experiment order

1. Write a small platform probe for directory-handle acquisition and child-file open, recording the actual opened-file identity without resolving the path again.
2. Separately prototype identity-safe deletion on each OS. Include both an open-file case and a closed-file/name-only case.
3. Separately prototype SQLite rollback-journal byte-range lock transitions across two processes and multiple connections on each OS.
4. Add fault injection for failed open, partial write, failed sync, failed delete, and process termination while locks are held.
5. Only after all three operating systems pass the namespace and lock probes, combine them behind the `VfsStore`/`VfsFile` traits and begin SQLite SQL integration tests.
6. Keep WAL unsupported. Do not raise the SQLite I/O-method version or claim shared-memory support until a separately reviewed WAL implementation exists.

### Stop conditions

If any supported OS cannot provide identity-safe namespace deletion or correct cross-process SQLite locking through an auditable implementation, stop the persistent VFS approach for that OS and redesign the restore staging architecture. Do not substitute path-prefix checks, process-local mutexes, no-op locks, or best-effort cleanup.

**Scope note:** This is a platform primitive audit and experiment order. It does not fix the existing restore workspace path race, implement a VFS, establish durability, or authorize restore to be enabled or exposed.


## 36. Test-only capability namespace probe (2026-12-02)

**Status: isolated experiment added to CI; not a deletion proof and not a restore implementation.**

A separate package at `tools/restore-namespace-probe` exercises two narrow properties of the current `cap-std` candidate on the same Windows, Linux, and macOS runners used by the desktop build:

1. A retained directory capability continues to address the directory object it opened after the parent namespace is renamed (where the OS permits that rename), rather than silently following a replacement at the old pathname.
2. Relative access rejects parent traversal and, on Unix-like platforms, a symlink that points outside the capability root.

The rename test records the platform's observable behaviour rather than pretending the platforms are identical: on Linux/macOS it renames the opened directory, creates a replacement at the original name, and checks that the capability still reads the original marker; on Windows it verifies that the rename is refused while the directory handle remains open. The Windows result is evidence about this particular handle/share-mode scenario only.

The test intentionally does **not** remove entries, race concurrent attackers, inspect native file identifiers, implement SQLite locks, exercise WAL, or prove crash durability. It must not be described as identity-safe deletion or as closing the restore workspace cleanup race. The next experiments still need separate, adversarial deletion and cross-process lock probes on all three operating systems.

CI runs this package independently of the shipping Tauri crate. It is not added to the application's dependency graph.


## 37. Identity-safe deletion feasibility and adversary boundary (2026-12-02)

**Status: candidate primitives reviewed; no deletion implementation accepted. Restore remains unavailable.**

This review evaluates whether a cleanup or SQLite VFS delete operation can remove the intended object rather than a same-name replacement. The relevant threat includes another process running as the same user and able to mutate the private workspace while cleanup is in progress. A pre-delete metadata check followed by an ordinary path-based removal is not acceptable.

### POSIX: directory-relative deletion still has a residual race

A plausible POSIX pattern is:

1. Retain an open parent-directory descriptor.
2. Open and retain the target file without following a final symlink; capture its identity using the open descriptor.
3. Use `fstatat` with no-follow semantics to inspect the current directory entry.
4. Compare its device/inode identity with the retained file.
5. Call `unlinkat` relative to the retained parent descriptor.
6. If durability is required, sync that same parent directory descriptor and report failure if the sync fails.

This is materially stronger than resolving a path again: parent-directory rename does not redirect descriptor-relative operations to a different parent, and retaining the original open file description prevents its inode number from being recycled during the comparison window.

It is nevertheless **not an identity-atomic unlink**. The directory entry can be replaced after the identity check and before `unlinkat`. POSIX does not provide a generally available unlink-by-open-file-descriptor primitive that closes this final name-resolution window. Therefore the pattern narrows the race but does not prove deletion of the previously checked inode under a concurrent same-user attacker.

The reviewed `fmmap 0.5.0` documentation describes this exact residual race and explicitly advises against relying on identity-checked deletion when an active local adversary is in scope. Its implementation is useful research material, not an accepted restore dependency or a security proof for this project.

Linux and macOS must not be treated as interchangeable merely because both expose POSIX-style descriptor-relative operations. Their exact supported flags, filesystem behaviour, and tested guarantees must be recorded independently. No Linux-only extension may be silently assumed to exist on macOS.

### Windows: handle-bound deletion is a candidate, not yet an acceptance

Windows exposes `SetFileInformationByHandle` with `FileDispositionInfo` and, on supported systems/filesystems, `FileDispositionInfoEx`. The extended form supports POSIX-style deletion semantics and an option to ignore the read-only attribute. The operation is issued against an already-open handle with DELETE access, so it is a stronger candidate than closing a handle and calling a path-based delete.

The Windows experiment must still prove all of the following:

- The target is opened with the correct access and sharing flags and with reparse-point traversal prevented.
- The identity is captured and validated from that same handle; reparse points and unexpected object types are rejected.
- The disposition request applies to that exact opened object.
- Unsupported OS/filesystem behaviour is reported as unsupported; there is no fallback to a path-based delete.
- Directory deletion and recursive cleanup are analysed separately from regular-file deletion.
- The name-only SQLite delete callback case opens and validates the entry at the time of deletion; it must not claim knowledge of an earlier object identity when no earlier handle/identity was retained.
- Tests cover open and closed handles, rename/replacement, reparse-point insertion, read-only files, sharing conflicts, and outside sentinels.

The existence of the API is not proof that every supported filesystem or Windows version honours the required semantics. Unsupported behaviour must fail closed.

### Decision

1. **Do not adopt `fmmap` as a restore cleanup solution.** Its documented POSIX residual race conflicts with the current active-local-adversary requirement.
2. **Do not implement POSIX check-then-unlink as if it were race-free.** It may be reconsidered only if the threat model is deliberately narrowed and the remaining race is explicitly accepted by product/security review. That is not the current decision.
3. **Continue with a Windows-only, isolated handle-disposition probe** to establish the exact behaviour and failure modes. Keep it test-only and outside the shipping dependency graph.
4. **Investigate whether the workspace can be made non-mutable by an attacker through a real isolation boundary**, rather than relying only on same-user filesystem permissions. A mode-0700 directory does not isolate processes running as the same user.
5. If no auditable solution protects the restore namespace on Linux or macOS under the agreed threat model, stop the persistent VFS approach for those platforms or redesign restore staging. Do not weaken the guarantee to achieve feature parity.

### Required next tests

- Windows: open target by handle with reparse-point protection, capture file identity from that handle, apply handle-bound disposition, and verify the original entry disappears while an outside sentinel and replacement entry remain untouched.
- Windows: repeat for a file whose ordinary application handle has been closed before the delete callback, and distinguish what can and cannot be proven in that name-only case.
- Linux: build a deliberately instrumented check/unlink experiment to demonstrate and document the residual replacement window; do not label it safe deletion.
- macOS: independently confirm available descriptor-relative primitives and document whether the same residual race remains; do not infer from Linux tests.
- All platforms: add deterministic replacement-before-check tests, symlink/reparse-point tests, open/closed-handle cases, and explicit refusal tests for unsupported operations.

References reviewed:
- Rust `fmmap 0.5.0` design and documented residual races: https://docs.rs/fmmap/0.5.0/fmmap/
- Windows `FILE_DISPOSITION_INFORMATION_EX` semantics: https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntddk/ns-ntddk-_file_disposition_information_ex
- Windows handle-based `FILE_DISPOSITION_INFO`: https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-file_disposition_info
- Apple Secure Coding Guide, race conditions: https://developer.apple.com/library/archive/documentation/Security/Conceptual/SecureCodingGuide/Articles/RaceConditions.html

**Scope note:** This is a feasibility and threat-boundary decision. It does not implement deletion, fix the existing workspace cleanup race, provide a persistent VFS, establish crash durability, or authorize restore to be enabled or exposed.


## 38. Isolated Windows handle-bound deletion probe (2026-12-02)

**Status: Windows-only test harness added; acceptance depends on the Windows CI result. It is not a production cleanup primitive. Restore remains unavailable.**

A test-only package at `tools/restore-windows-delete-probe` exercises a narrow Windows property using the Win32 APIs directly:

1. Open an existing regular file with `DELETE` and `FILE_READ_ATTRIBUTES` access, share read/write/delete, and `FILE_FLAG_OPEN_REPARSE_POINT`.
2. Query the file identity from that same handle using `GetFileInformationByHandle` (volume serial number plus file-index high/low parts).
3. Rename the opened file while retaining its handle, then create a replacement at the original pathname and independently query its identity.
4. Require the identities to differ.
5. Call `SetFileInformationByHandle` with `FileDispositionInfoEx`, `FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS`, against the retained original handle.
6. Close the handle and assert that the renamed original entry is gone, the replacement at the old pathname remains unchanged, and an outside sentinel remains unchanged.

The harness deliberately does not fall back to path-based deletion if the extended disposition request fails. Such a failure is a failed probe and must be investigated; it is not permission to use a weaker API.

### What this can establish

On the Windows CI runner and filesystem used by the test, a successful run is evidence that the tested handle-based disposition operation removes the opened original object after it has been renamed, without deleting the replacement now occupying its former pathname.

The test also uses the reparse-point-open flag and rejects a handle whose attributes identify a reparse point or directory. This is only a regular-file test. It does not prove directory deletion, recursive cleanup, arbitrary reparse-point safety, network-share behaviour, or support on every Windows filesystem.

### What this cannot establish

- It does not pin the parent directory or make the initial pathname open race-free.
- It does not prove that a SQLite name-only delete callback can identify an earlier object if no handle/identity was retained from its earlier open.
- It does not prove behaviour on FAT/FAT32, ReFS, SMB, removable media, or other filesystems not used by the runner.
- It does not prove that all supported Windows 10/11 configurations implement `FileDispositionInfoEx`.
- It does not solve Linux or macOS deletion races.
- It does not implement the restore workspace cleanup algorithm or authorize the VFS integration.

### API constraints recorded

Microsoft documents that `SetFileInformationByHandle` requires the appropriate access rights; the disposition operation requires `DELETE` access on the handle. The extended disposition flags include delete and POSIX semantics. The POSIX-style form removes the name from the visible namespace while existing handles may continue to access the file's data. The file identity query combines the volume serial number and file index to compare handles on a local computer. The create/open flags used by the probe open the reparse point itself rather than following it.

The Rust standard library's Windows implementation also documents that POSIX-style disposition requires Windows 10 version 1607 or later and may be unsupported by filesystem drivers such as FAT32. Therefore unsupported responses must remain visible and must never trigger a weaker fallback.

References:
- `SetFileInformationByHandle` and required access: https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-setfileinformationbyhandle
- `FILE_DISPOSITION_INFORMATION_EX` flags and POSIX semantics: https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntddk/ns-ntddk-_file_disposition_information_ex
- `BY_HANDLE_FILE_INFORMATION` identity fields and limitations: https://learn.microsoft.com/en-us/windows/desktop/api/fileapi/ns-fileapi-by_handle_file_information
- `CreateFileW` reparse-point open behaviour: https://learn.microsoft.com/en-us/windows/desktop/api/fileapi/nf-fileapi-createfilew
- Rust standard library Windows POSIX-delete support notes: https://github.com/rust-lang/rust/blob/main/library/std/src/sys/fs/windows.rs

**Scope note:** This is a Windows-only regular-file experiment. It does not establish namespace-safe opening, directory cleanup, SQLite VFS deletion safety, Linux/macOS safety, crash durability, or production restore readiness.


## 39. POSIX descriptor-relative replacement interleaving probe (2026-12-02)

**Status: deterministic test-only experiment added to Linux and macOS CI. It demonstrates a limitation; it is not a deletion solution. Restore remains unavailable.**

A separate package at `tools/restore-posix-delete-probe` exercises the exact distinction between a pinned parent directory and an identity-bound unlink:

1. Open and retain the parent directory descriptor.
2. Create an original entry and a separate replacement entry in that directory.
3. Use `fstatat(parent_fd, name, ..., AT_SYMLINK_NOFOLLOW)` to capture the original entry's device/inode identity.
4. Deterministically interleave a namespace mutation: move the original entry to another name and move the replacement entry into the original name.
5. Confirm the entry now at the original name has a different device/inode identity.
6. Call `unlinkat(parent_fd, original_name, 0)` using the retained parent descriptor.
7. Confirm that the replacement entry was removed, while the original object at its moved name and an unrelated sentinel remain.

The interleaving is deliberately controlled and sequential; it does not depend on winning a probabilistic thread race. It demonstrates that even when the parent directory is pinned and the entry identity was checked, a later name-based `unlinkat` acts on the entry currently occupying that name, not on the previously checked inode.

### Platform evidence

The same test package is run independently by the Linux and macOS CI jobs. Each result is evidence only for the runner kernel and filesystem used by that job. The test does not establish that all Linux distributions, macOS releases, or filesystems behave identically. It also does not use Linux-only `openat2` or assume that such extensions exist on macOS.

### Security conclusion

- A directory descriptor protects the choice of parent directory against a rename/replacement of its pathname.
- `AT_SYMLINK_NOFOLLOW` can prevent a final symlink from being followed during the metadata lookup.
- Neither property makes the later `unlinkat` conditional on the identity observed by `fstatat`.
- This controlled result is not a claim that an outside symlink target is deleted: `unlinkat` removes the directory entry itself. The demonstrated failure is deletion of a different same-directory replacement object.
- Do not implement POSIX cleanup as check-then-`unlinkat` and describe it as race-free under the active same-user adversary model.

### Next gate

Keep Linux and macOS namespace cleanup blocked unless an actual isolation boundary prevents an untrusted same-user process from mutating the workspace, or the product/security threat model is deliberately revised and approved. Continue separate cross-process SQLite locking probes; passing this namespace experiment does not establish SQLite locking, WAL, or crash durability.

**Scope note:** This test does not change the production restore code, repair the existing workspace cleanup race, implement a VFS, or authorize restore to be enabled or exposed.


## 40. Cross-process SQLite rollback-journal locking probe plan (2026-12-02)

**Status: test design only. No custom SQLite VFS lock implementation has been accepted. Restore remains unavailable.**

The next isolated experiment will test the locking contract SQLite actually requires before any persistent VFS work is attempted. It must use independent OS processes, not only threads or multiple connections inside one process. A process-local mutex is not evidence of cross-process correctness.

### Scope and mode

- Start with SQLite rollback-journal mode only. Explicitly set and verify `PRAGMA journal_mode=DELETE`; record the effective mode in every test.
- Use the exact dependency line resolved by the desktop project (currently rusqlite 0.32.1 with bundled SQLite and libsqlite3-sys 0.30.1). CI must print the resolved dependency tree and SQLite runtime/source version used by the probe.
- Do not enable WAL. WAL shared-memory coordination is a separate design and test gate.
- Use a fresh local temporary directory and database per test. Do not treat network filesystems or arbitrary removable media as covered.
- Launch a helper executable as a separate child process and coordinate deterministic phases through pipes or explicit ready/release files. Avoid timing-only sleeps as the synchronization mechanism.
- Use zero/short busy timeouts where contention is the subject of the test. A timeout result must be distinguished from an unexpected I/O or corruption error.

### Required lock behaviour matrix

The harness must observe SQLite's lock state using SQLite's own supported test/diagnostic interface where available, and must not infer lock states solely from whether a SQL statement happened to block.

1. **SHARED:** one process holds a read transaction; another reader can also obtain a shared read lock.
2. **RESERVED:** one writer has begun a write transaction while existing readers remain able to read; a second writer cannot also obtain the reserved writer slot.
3. **PENDING:** a writer attempting to become exclusive prevents new readers while waiting for already-existing readers to finish. The test must establish whether the selected SQLite build exposes this state reliably; otherwise document the observability limitation instead of fabricating a passing assertion.
4. **EXCLUSIVE:** after readers release their shared locks, the writer obtains exclusive access and commits; competing readers/writers cannot enter the protected interval.
5. **Upgrade contention:** a reader attempting to upgrade while another connection owns RESERVED must receive the expected busy/locked result without corrupting or silently committing partial work.
6. **Downgrade/release:** commit, rollback, and connection close release the expected locks; a later process can acquire the required locks.
7. **Process termination:** terminate a lock-owning child at each held-lock phase and verify the OS/SQLite lock is released after process exit and the database remains readable and passes integrity checks.
8. **Repeated contention:** repeat interleavings across fresh processes and connections; ensure no test relies on a single lucky scheduling order.
9. **Same-process controls:** include a comparison test with two connections in one process, but never use it as a substitute for the cross-process cases.
10. **Failure classification:** distinguish SQLITE_BUSY, SQLITE_LOCKED, SQLITE_IOERR, SQLITE_CORRUPT, and child-process crashes. Unexpected I/O/corruption must fail the probe.

### VFS acceptance requirements

- Prefer delegating to SQLite's established platform VFS locking implementation unless there is a concrete, documented reason it cannot satisfy the capability-based namespace design.
- If a custom VFS is proposed, specify and test the full lock state machine, lock ownership per open file, reserved-lock checks, unlock/downgrade rules, pending-lock reader exclusion, and process-death cleanup.
- A Rust mutex, in-process map, or no-op lock callback is categorically insufficient.
- Test duplicated file handles, multiple database connections, separate processes, and process exit on Windows, Linux, and macOS independently.
- Do not implement WAL until the VFS separately implements and validates the shared-memory methods and WAL lock protocol.
- Passing the probe does not prove namespace-safe deletion, crash/power-loss durability, directory cleanup, or production restore readiness.

### Exit gate

Only after all three OS jobs pass the same rollback-journal matrix should the project decide whether to build a VFS file/locking adapter or redesign restore storage. Any platform-specific failure blocks that platform; do not weaken the test or silently substitute process-local synchronization to preserve feature parity.

**Scope note:** This section records the next experiment's acceptance criteria. It adds no runtime code, does not change SQLite settings in the app, and does not authorize restore or WAL.


## 41. Isolated cross-process SQLite rollback-journal probe (2026-12-02)

**Status: test harness added; platform acceptance is pending the Windows, Linux, and macOS Actions results. It is not a custom VFS and does not enable Restore.**

A standalone package at `tools/sqlite-lock-probe` exercises SQLite's existing bundled platform VFS through the same rusqlite 0.32 dependency line used by the desktop application. A helper executable owns locks in a genuinely separate operating-system process; the integration tests coordinate readiness and release through stdin/stdout pipes rather than timing-only sleeps.

The harness creates a fresh local database for each case, explicitly selects and verifies rollback-journal `DELETE` mode, uses a zero busy timeout for contention cases, and checks the SQLite runtime version. It uses `SQLITE_FCNTL_LOCKSTATE` where the selected VFS exposes it; an unavailable diagnostic is reported rather than treated as a guessed lock state.

### Implemented cases

- Two independent processes hold compatible SHARED read locks.
- A RESERVED writer coexists with readers but excludes a second writer.
- An EXCLUSIVE writer excludes readers until release.
- A reader-to-writer upgrade while another process owns RESERVED returns SQLITE_BUSY.
- Forced termination of a lock-owning child releases its OS-owned lock; the database remains readable and passes `PRAGMA integrity_check`.
- Same-process two-connection control, plus eight repeated independent-process contention cycles.
- A post-contention lock-state sample is recorded for an EXCLUSIVE-upgrade attempt, but it is explicitly not treated as proof that the transient PENDING state was observed.

### Boundaries and next decision

This experiment tests the established SQLite platform VFS, not a proposed custom VFS. Passing demonstrates only the tested runner OS/filesystem and tested rollback-journal interleavings. It does not validate a custom VFS lock state machine, WAL shared-memory coordination, crash/power-loss durability, namespace-safe deletion, directory cleanup, or arbitrary filesystems. The PENDING lock remains a distinct observability question: the diagnostic is sampled after the failed operation and may miss a transient state.

All three platform jobs must pass before comparing their results and deciding the next design experiment. Do not enable WAL, connect this harness to production restore code, or expose Restore. Namespace safety remains independently blocked, especially on POSIX systems under the active same-user adversary model.

**Scope note:** Test-only probe package and CI step. No production SQLite settings or restore behaviour are changed.


## 42. Cross-process SQLite probe harness compile correction (2026-12-02)

The first CI attempt for the isolated lock probe did not reach any locking assertions. Windows, Linux, and macOS all exposed the same two harness packaging errors: the integration-test target used `tempfile` without declaring it as a dev-dependency, and it attempted to read Cargo's `CARGO_BIN_EXE_sqlite-lock-child` value with the compile-time `env!` macro. The package now declares `tempfile = "3"` under `[dev-dependencies]` and resolves the child executable path using `std::env::var` at test runtime, as Cargo documents for this integration-test context.

Gitleaks passed in the failed run. No lock-behaviour test executed, so no cross-process locking conclusion can be drawn from that attempt. The corrected harness must pass independently on Windows, Linux, and macOS before its results are interpreted. This correction remains test-only and does not change Restore availability, production SQLite configuration, or WAL policy.


## 43. SQLite lock helper executable discovery correction (2026-12-02)

**Status: corrected test harness submitted for cross-platform CI. No locking result is accepted until all three operating-system jobs execute the assertions successfully. Restore remains unavailable.**

The #548 run showed that the integration-test process did not receive `CARGO_BIN_EXE_sqlite-lock-child` at runtime on Windows, Linux, or macOS. The previous correction therefore fixed the compile-time macro error but still left the child process unlaunchable; seven cross-process cases failed before entering their lock assertions, while the same-process control passed.

The harness now explicitly builds the `sqlite-lock-child` binary before running the integration tests. The integration test locates that binary relative to its own Cargo `target/<profile>/deps` executable, using the platform executable suffix. This avoids relying on an environment variable that was absent in the actual runner context.

The next CI run must demonstrate that the helper starts as a separate process and that all lock cases reach their assertions on each platform. A successful helper build alone is not evidence of correct locking. If the next run reveals lock-behaviour failures, those must be investigated independently; do not weaken assertions to make the matrix green.

**Scope note:** This is a test harness and workflow correction only. It does not change production SQLite behaviour, implement a custom VFS, establish WAL or crash durability, resolve namespace cleanup risks, or authorize Restore to be enabled or exposed.


## 44. SQLite lock helper target-name correction (2026-12-02)

**Status: corrected Cargo target reference submitted for CI. Cross-process locking remains untested until the helper builds and all assertions execute on each platform. Restore remains unavailable.**

The #549 run failed before the lock tests. Cargo reported that no binary target named `sqlite-lock-child` exists and listed the actual binary target as `lock-child`. The workflow build command and integration-test executable lookup both used the incorrect name.

Both references now use the declared Cargo target name, `lock-child`, while retaining the platform-specific executable suffix and target-profile-relative lookup. The next run must first build this helper and then execute the cross-process test assertions on Windows, Linux, and macOS.

This is a test-harness correction only. It provides no evidence yet about SQLite locking, WAL, crash durability, restore namespace safety, or Restore readiness.

## 45. SQLite lock helper stable target-path correction (2026-12-02)

**Status: corrected executable discovery submitted for CI. The seven cross-process lock assertions have still not executed; Restore remains unavailable.**

The #550 run exposed a second path assumption in the test harness. Cargo placed the integration-test executable under a package-specific `target/debug/build/.../out` directory, so walking up from `current_exe()` did not reach the normal package profile directory. The helper itself is built explicitly by the preceding workflow step and is expected at the package's normal `target/debug/lock-child` path (with the platform executable suffix).

The test now resolves the helper from `CARGO_MANIFEST_DIR/target/debug/lock-child`, rather than inferring its location from the integration-test executable. An optional `MID_SUNDAY_SQLITE_LOCK_CHILD` environment override is supported for environments that deliberately customize the helper location. The workflow's existing explicit `cargo build --bin lock-child` step remains in place.

The #550 failure was still a harness discovery failure: seven cross-process tests could not launch the helper, while the same-process control passed. No cross-process lock behavior was established on Windows or Linux, and macOS was cancelled. The next run must confirm helper launch and all lock assertions independently on all three operating systems. Do not weaken assertions or interpret a successful helper build as locking evidence.

**Scope note:** Test-harness path correction only. No production code, SQLite VFS, WAL policy, Restore availability, or namespace-safety guarantee is changed.

## 46. SQLite lock probe transaction-state sampling correction (2026-12-02)

**Status: test-only correction submitted for CI. Cross-process lock results remain provisional until all eight tests pass on Windows, Linux, and macOS. Restore remains unavailable.**

The #551 and #552 runs successfully launched the helper process on all three operating systems. Six of eight tests passed on each platform. Two failures had test-harness causes:

- `open_connection()` issued `PRAGMA journal_mode` before the EXCLUSIVE-reader assertion. Under an active EXCLUSIVE lock, that pragma itself returned `SQLITE_BUSY`, so the test failed before attempting its intended `SELECT`. The connection helper now only opens the connection and configures a zero busy timeout; the fixture already establishes DELETE journal mode before any child is started.
- The shared-lock diagnostic sampled `SQLITE_FCNTL_LOCKSTATE` after `query_row()` had finalized its statement. That can release the transient SHARED lock, correctly yielding lock state NONE (`0`). The test now explicitly begins a deferred read transaction and keeps it open while sampling the lock state.

The child helper now reads `PRAGMA journal_mode` without assigning `=DELETE`, avoiding an unnecessary journal-mode change while another process may already hold a shared lock. The parent fixture remains responsible for establishing DELETE mode before process contention begins.

These changes preserve the intended assertions: the exclusive writer must exclude a reader, and two independent processes must be able to retain compatible SHARED locks. No assertion was weakened. The next run must verify all eight tests independently on all three platforms and retain the other existing checks.

**Scope note:** Test harness only. No production SQLite VFS, WAL behaviour, durability, restore namespace guarantees, or Restore availability changes.

## 47. SQLite rollback-journal commit, rollback, close, and termination release probe (2026-12-02)

**Status: expanded test-only acceptance matrix submitted for Windows, Linux, and macOS CI. No production VFS or Restore behaviour changes.**

The cross-process probe now extends beyond contention acquisition to verify how locks and uncommitted work are released:

- **Commit:** a separate child process updates the fixture while holding RESERVED; a competing writer is excluded until the child commits; the committed value must then be visible.
- **Rollback:** the child performs the same update but rolls back; the competing writer must become eligible afterward and the original value must remain.
- **Connection close:** closing a child connection with an uncommitted RESERVED transaction must release its lock and discard its update. Closing a child SHARED reader connection must allow a competing writer to obtain EXCLUSIVE.
- **Process termination:** the probe forcibly terminates child processes while they hold SHARED, RESERVED, and EXCLUSIVE locks. After each child exits, a fresh connection must obtain the corresponding lock/read access and the database must pass the integrity check.

The helper command protocol now distinguishes explicit COMMIT, explicit ROLLBACK, and connection close. A close is not reported as a successful commit: SQLite connection destruction is expected to roll back an active transaction. The process-termination cases use a fresh parent connection for the post-exit assertion so the deliberately failed pre-termination contention attempt cannot contaminate the retry.

The acceptance criterion remains exact SQLITE_BUSY for expected contention, successful lock acquisition after the relevant release path, correct committed/rolled-back row values, and a successful integrity check. Any unexpected I/O, corruption, child crash outside the intentional kill case, or platform-specific failure blocks the probe; assertions must not be weakened to obtain a green matrix.

**Scope note:** Test harness only. This does not prove crash/power-loss durability, transient PENDING-state observability, WAL/shared-memory behaviour, namespace-safe cleanup, custom VFS correctness, or production Restore readiness. Restore remains internal and unavailable.


## 48. Hot rollback-journal recovery after process termination (2026-12-02)

**Status: isolated recovery probe submitted for Windows, Linux, and macOS CI. This is process-crash recovery evidence only; it is not power-loss durability evidence. Restore remains unavailable.**

The cross-process SQLite probe now includes a controlled uncommitted-write termination case. A separate child process begins an IMMEDIATE transaction, updates the fixture row, and remains alive while holding the RESERVED lock. The helper explicitly selects FULL synchronous mode. Before termination, the parent confirms that a non-empty rollback-journal sidecar exists and that a concurrent reader still sees the previous committed value.

The test then forcibly terminates the writer process without COMMIT or ROLLBACK. A fresh SQLite connection must recover the hot rollback journal, expose the original committed value, pass `PRAGMA integrity_check`, and remove the recovered journal. The test repeats this sequence three times per platform and reopens each recovered database a second time to check recovery idempotence.

### Evidence boundary

This demonstrates SQLite's rollback-journal recovery after abrupt process termination on the tested CI runner OS/filesystem. It does **not** simulate power loss, kernel failure, torn writes, storage-controller cache loss, interruption at every commit/fsync boundary, WAL recovery, or arbitrary filesystems. It does not validate the proposed custom VFS, namespace-safe temporary cleanup, production restore transaction, or physical-device recovery. Those remain separate gates; Restore stays internal and unavailable.

**Scope note:** Test helper and isolated probe only. No production database settings, restore code, or UI behaviour are changed.

## 49. Hot-journal recovery after forced cache spill (2026-12-03)

**Status: test-only acceptance probe added for Windows, Linux, and macOS CI. Restore remains internal and unavailable.**

The previous interrupted-write test established process-termination behaviour around an uncommitted RESERVED writer, but it did not independently prove that modified database pages had been spilled to disk under a valid rollback-journal header before termination. This probe closes that evidence gap without changing production SQLite configuration.

A dedicated fixture creates 128 payload rows, each spanning approximately one SQLite page. The child process sets a one-page cache with cache spilling enabled, begins an EXCLUSIVE transaction, and updates every payload to random data. The parent waits until the child reports that the transaction is active, then verifies the rollback-journal magic header while the writer is alive. It forcibly terminates the child without COMMIT or ROLLBACK and verifies that the valid journal header remains.

A fresh connection must recover the journal before exposing data. The test checks the original committed value, confirms every payload equals its pre-transaction zero-filled content, runs SQLite integrity_check, and confirms the journal header is invalidated. A second open repeats the data and integrity checks. The complete sequence runs three times per CI operating system.

**Evidence boundary:** This demonstrates rollback-journal recovery after process termination when SQLite has been forced to spill modified pages while holding EXCLUSIVE on the tested CI runner OS/filesystem. It does not simulate power loss, kernel failure, torn writes, storage-controller cache loss, WAL/shared-memory recovery, arbitrary filesystems, the proposed custom VFS, or physical-device recovery. It does not change production database settings, modify live user data, or authorize Restore to be enabled or exposed.

## 50. Pending-lock reader exclusion under cross-process contention (2026-12-03)

**Status: deterministic behavioural probe added for Windows, Linux, and macOS CI. Restore remains unavailable.**

The earlier lock matrix intentionally did not claim that a post-call `SQLITE_FCNTL_LOCKSTATE` sample observed the transient PENDING state. This experiment instead tests the externally required behaviour while a writer is blocked from obtaining EXCLUSIVE.

A separate process holds a SHARED read transaction. A second process obtains RESERVED, modifies the fixture, and is instructed to COMMIT with a bounded busy timeout. It emits a pipe signal immediately before entering the COMMIT call. While the existing reader remains active and the writer is waiting, the parent attempts a fresh read from another connection. That new reader must receive SQLITE_BUSY. After the original reader releases SHARED, the writer must complete COMMIT, and a fresh connection must observe the committed value and pass integrity_check.

**Interpretation boundary:** This verifies the observable reader-exclusion behaviour required during a pending exclusive upgrade; it does not claim direct sampling of SQLite internal PENDING state or prove every platform VFS implementation detail. If a platform does not retain the exclusion during the controlled wait, its job must fail and the VFS design must be revisited. The test uses the established bundled SQLite platform VFS, not the proposed custom VFS. No production SQLite settings, WAL behaviour, restore code, or Restore availability are changed.


## 51. Native identity sampling from a capability-opened child file (2026-12-03)

**Status: isolated identity probe submitted for Windows, Linux, and macOS CI. It is not an identity-safe deletion implementation. Restore remains unavailable.**

The namespace probe now opens a child file through a retained directory capability and obtains native identity from metadata on that already-open file handle:

- On Linux and macOS, record the opened file's device and inode values.
- On Windows, record the opened file's volume serial number and file index.
- Rename the original child to another name and create a replacement at the original relative name.
- Sample identity again from the retained original handle, open the replacement through the same directory capability, and require distinct identities.
- Read both handles and verify that the retained handle still addresses the original contents while the new handle addresses the replacement contents.

The probe deliberately avoids re-resolving the original pathname to obtain the original object's identity. It tests handle-derived identity and capability-relative child opening on the three CI operating systems.

**Evidence boundary:** This establishes that the tested Rust/platform APIs can report distinct native identities from the opened handles in this controlled rename/replacement scenario. It does not make a later name-based delete atomic, prove identity stability across filesystems or remounts, solve parent-directory replacement, implement SQLite VFS operations, or establish power-loss durability. The existing POSIX check-then-unlink race remains unresolved, and Windows handle-bound deletion remains a separate candidate requiring broader filesystem and name-only callback analysis. Restore remains unavailable.


### Batch #568 correction — stable handle identity APIs

The first CI attempt exposed two compile-time API mismatches in the probe: `cap_std::fs::File::metadata()` returns `cap_std::fs::Metadata`, not `std::fs::Metadata`, and the selected Windows standard-library metadata accessors are unstable on the pinned stable toolchain.

The corrected probe now:
- Uses `cap_std::fs::MetadataExt` on Unix to read device and inode from metadata returned by the already-open capability file.
- Uses the stable Win32 `GetFileInformationByHandle` API on the already-open file handle to obtain volume serial number and file index on Windows.
- Treats native identity lookup failure as a test failure; it does not substitute path-based metadata.

This is an implementation correction to the same Batch #568 test, not a reduction in its assertions or evidence boundary.


## 52. Directory-capability writes after workspace-root path substitution (2026-12-03)

**Status: test-only acceptance probe submitted for Windows, Linux, and macOS CI. Restore remains unavailable.**

The existing namespace probe established that a retained directory capability continues to read from the originally opened directory after its Unix pathname is renamed and replaced. This follow-up exercises mutating operations without resolving the replaced ambient path:

- Open the workspace directory as a capability.
- On Unix, rename the original directory and create a different directory at its former path.
- Create a child directory and write a marker using capability-relative operations.
- Verify that the marker appears under the moved original directory and that the replacement directory remains untouched.
- On Windows, require the retained directory handle to prevent the rename/replacement while the same capability-relative creation and write operations succeed.

**Evidence boundary:** This demonstrates capability-relative directory creation and file writing in the controlled CI scenario. It does not prove the production restore workspace manager is capability-based, establish safe deletion or cleanup, eliminate the POSIX check-then-unlink race, validate SQLite VFS sidecars/locking, or establish physical-device/crash durability. Restore remains internal and unavailable.


## 53. Capability-relative mutation rejection for directory-link escapes (2026-12-03)

**Status: test-only acceptance probe submitted for Windows, Linux, and macOS CI. Restore remains unavailable.**

The earlier capability escape probe checked that opening a file through a directory symlink did not escape the capability root. This follow-up applies the same boundary to mutating operations:

- Create a workspace capability and an outside directory containing a sentinel file.
- Place a directory symlink/reparse point inside the workspace that targets the outside directory.
- Attempt to overwrite the outside sentinel through the capability-relative path.
- Attempt to create a new directory through the same link.
- Require both operations to fail and verify that the sentinel and outside directory remain unchanged.

**Evidence boundary:** A passing test demonstrates rejection by the exercised cap-std mutation APIs in this controlled setup. It does not prove race-free behaviour under concurrent namespace mutation, establish safe recursive deletion, validate the production restore workspace manager, cover every filesystem/reparse-point type, validate SQLite VFS sidecars/locking, or establish physical-device durability. Restore remains unavailable.


## 54. Capability-relative recursive cleanup does not follow nested links (2026-12-03)

**Status: isolated test-only acceptance probe submitted for Windows, Linux, and macOS CI. Restore remains unavailable.**

The capability probe now exercises deletion semantics separately from the earlier read/write/create tests:

- Create a cleanup directory beneath an opened directory capability.
- Place a directory symlink/reparse point to an outside directory and a file symlink/reparse point to an outside sentinel file inside that cleanup tree.
- Invoke recursive removal through the retained capability.
- Require the cleanup tree and both link entries to disappear.
- Verify that the outside directory and file targets remain present and unchanged.

**Evidence boundary:** A passing test demonstrates the selected cap-std recursive-removal behaviour for these controlled nested-link cases. It does not establish race-free deletion under concurrent namespace mutation, make the production path-based cleanup implementation safe, cover every filesystem/reparse-point type, validate SQLite VFS sidecars/locking, or establish physical-device durability. Restore remains unavailable.



## 55. Capability-relative recursive cleanup remains anchored after root-path substitution (2026-12-03)

**Status: isolated test-only acceptance probe submitted for Windows, Linux, and macOS CI. Restore remains unavailable.**

The probe exercises recursive deletion through a retained directory capability after the original workspace root's ambient pathname is challenged:

- Create a cleanup subtree with a marker beneath a workspace root and open a directory capability to that root.
- On Unix, rename the original root and create a replacement directory at the old pathname with its own sentinel subtree.
- Invoke recursive removal only through the retained capability.
- Require the cleanup subtree to disappear from the moved original directory while the replacement sentinel remains unchanged.
- On Windows, require the retained directory handle to prevent root rename/replacement, then verify capability-relative removal and preservation of a separate sentinel in the original root.

**Evidence boundary:** A passing test demonstrates that the exercised capability-relative recursive-removal operation remains anchored in these controlled path-substitution scenarios. It does not establish race-free deletion under concurrent namespace mutation, make the production path-based cleanup implementation safe, validate all filesystem semantics, validate SQLite VFS sidecars/locking, or establish physical-device durability. Restore remains unavailable.



## 56. Production restore-workspace cleanup uses a pinned directory capability (2026-12-03)

**Status: implementation submitted for Windows, Linux, and macOS CI. Restore remains unavailable.**

The startup cleanup path is being changed from ambient path traversal to a retained cap-std directory capability:

- Open the app-owned data directory, then open or create the dedicated workspace root relative to that directory capability.
- Keep the opened workspace-root capability alive for the manager lifetime.
- Enumerate immediate children relative to the retained root.
- Inspect each directory entry without following a symbolic link/reparse point.
- Remove only exact app-generated workspace-prefix directories through capability-relative recursive deletion.
- Add an integration regression that renames the opened root and creates a replacement at the old pathname on Unix; cleanup must remove the stale workspace from the moved original root and preserve the replacement sentinel. On Windows, the retained directory handle must prevent root replacement during the operation.

**Evidence boundary:** This change targets abandoned-workspace startup cleanup only. The existing tempfile-based workspace creator still receives the ambient root pathname, and the restore transaction still passes ordinary filesystem paths to SQLite, encryption, and verification. Those operations can re-resolve pathnames and sidecars; this batch does not establish capability-safe workspace creation, custom SQLite VFS correctness, race-free deletion under a concurrent same-user adversary, power-loss durability, or physical-device validation. Restore remains unavailable.


## 57. Capability-relative creation and cleanup of plaintext restore workspaces (2026-12-03)

**Status: implementation submitted for Windows, Linux, and macOS CI. Restore remains unavailable.**

The plaintext workspace creator no longer asks tempfile to create a directory through the ambient workspace-root pathname. It now:

- Generates a 128-bit unpredictable suffix using the existing OS-backed random dependency.
- Creates the directory exclusively through the retained workspace-root capability, with a bounded retry count for name collisions.
- Applies Unix owner-only permissions through that same capability before returning the workspace.
- Returns an RAII workspace handle whose explicit close and drop cleanup remove the directory relative to a retained root capability.
- Exercises root-path substitution: on Unix, creation must land in the moved original root and leave the replacement root untouched; on Windows, the retained directory handle must prevent root replacement.

**Evidence boundary:** The workspace directory's creation and RAII removal are capability-relative in the controlled tests. The transaction still receives an ordinary path for SQLite, encryption, and verification; those consumers can re-resolve it. This does not validate a custom SQLite VFS, protect against every concurrent same-user namespace attack, establish power-loss durability, or enable Restore.


## 58. Candidate persistent SQLite VFS feasibility audit and stop gate (2026-12-04)

**Status: API/source audit complete. No persistent VFS prototype accepted. Production SQLite and Restore are unchanged.**

The repository pins `rsqlite-vfs = 0.2.0` in the isolated compatibility package. The crate supplies low-level traits and a single-threaded memory VFS; it does not supply a ready-made persistent filesystem backend.

The source/API review establishes the following:

- The bundled `MemChunksFile` is in-memory only. Its `sync`, `lock`, and `unlock` operations are no-ops, and `check_reserved_lock` always reports false. It is a registration/learning fixture, not a persistent or concurrent backend.
- A real `VfsStore` must open and retain a distinct backend handle for each SQLite open, implement namespace access and canonical names, close handles, and implement file deletion.
- Each `VfsFile` must implement complete reads/writes, truncation, synchronization, logical size, lock upgrades/downgrades, and reserved-lock checks. The backend owns all synchronization; a Rust mutex or process-local map cannot satisfy cross-process SQLite locking.
- The crate's `delete_file` callback receives a filename rather than an already-open file handle. Its `close_file` contract separately requires `DELETEONCLOSE` to remove the opened resource, not a same-name replacement. This is a material design constraint: a POSIX identity-check followed by name-based unlink still has a race window and cannot be described as handle-bound deletion.
- The default I/O method table leaves the shared-memory callbacks absent. WAL must remain disabled for this candidate unless a separate implementation and acceptance matrix proves shared-memory mapping, WAL locks, barriers, and cleanup.
- The C callback layer is explicitly unsafe and requires the backend to satisfy SQLite pointer/lifetime rules, keep VFS registration and app data alive, prevent panics crossing C callbacks, and provide its own threading discipline.

**Decision:** Do not write or integrate a persistent SQLite VFS by filling the lock callbacks with no-ops, process-local synchronization, or a pathname fallback. First isolate and prove native process-shared lock semantics and deletion semantics on each supported OS. If POSIX cannot provide the required handle-bound deletion against the selected same-user namespace threat model, stop and redesign the restore storage boundary rather than silently weakening the guarantee.

**Next acceptance gates:**

1. Windows: test handle-bound deletion/replacement behaviour and process-shared byte-range locking across independent processes, including process termination and handle duplication.
2. Linux and macOS: separately test the selected native lock protocol, process-death cleanup, and deletion semantics. Do not treat an inode check followed by `unlinkat` as atomic.
3. Only after those primitives pass, implement the persistent rollback-journal VFS and run the existing cross-process lock matrix against it, including database and journal files.
4. Keep WAL disabled until shared-memory methods and the WAL lock protocol pass a separate test matrix.

**Evidence boundary:** This section is a source/API audit and design stop gate. It adds no runtime code and provides no new evidence of persistent storage, namespace-safe deletion, SQLite lock correctness, crash/power-loss durability, WAL behaviour, or physical-device validation. Restore remains unavailable.


## 59. Cross-process restore-workspace lock lifecycle probe (Batch #582)

The restore-workspace lock is now exercised from an independent operating-system process rather than only through two managers in one test process.

The regression test launches the current Rust test executable as a child. The child acquires RestoreWorkspaceManager, which opens the real lock file and holds the existing OS-backed File::try_lock guard for its lifetime. It then creates a test-only signal file. Only after receiving that signal does the parent create a stale workspace and call the same cleanup_abandoned entry point used by application startup.

The parent must observe all of the following:

- Startup cleanup reports that it did not acquire the lock while the child is alive.
- The stale workspace and its marker remain untouched during that contention.
- The parent forcibly terminates the child process.
- After the child exits, startup cleanup acquires the lock and removes the abandoned workspace.

The child probe is inert during ordinary test-suite execution unless both private test-only environment variables are supplied. It does not use a process-local mutex as a substitute for the OS lock.

**Evidence boundary:** A passing Windows/Linux/macOS CI matrix demonstrates cross-process exclusion and operating-system lock release after process termination for the tested environments. It does not prove SQLite byte-range locking, Windows handle duplication, lock behaviour on every filesystem/network mount, custom VFS correctness, POSIX handle-bound deletion, power-loss durability, or physical-device behaviour. Restore remains unavailable.


## 60. POSIX handle-bound deletion feasibility decision (Batch #583, 2026-12-04)

### Evidence reviewed

Run #582 executed the isolated deletion probes as part of the ordinary platform jobs:

- **Linux:** `linux_fstatat_then_unlinkat_is_not_identity_atomic` passed. The deterministic interleaving inspected the original `(device, inode)`, moved that object aside, installed a different object at the checked name, then called `unlinkat` relative to the still-open parent directory. The replacement at that name was removed; the previously inspected object remained. This demonstrates that a pinned parent directory and a prior identity comparison do not make the final name-based unlink identity-atomic.
- **macOS:** `macos_fstatat_then_unlinkat_is_not_identity_atomic` passed with the same result and evidence boundary.
- **Windows:** `disposition_removes_opened_original_not_same_name_replacement` passed on the hosted Windows CI filesystem. The test retained a handle to a regular file, renamed the opened object, created a different file at its former pathname, requested `FILE_DISPOSITION_INFO_EX` with POSIX deletion semantics on the retained handle, and verified that the opened original was removed while the replacement and unrelated sentinel survived. If the filesystem rejects the disposition request, the test fails; there is no pathname fallback.

### Decision

Do not implement a POSIX persistent SQLite VFS deletion callback by performing `fstatat`/identity comparison followed by `unlinkat`, even when `unlinkat` is relative to a retained directory descriptor. The controlled interleaving proves that the final unlink acts on the current directory entry, not the inode previously inspected. Do not disguise this as handle-bound deletion, and do not fall back to ordinary pathname deletion when a stronger operation is unavailable.

The Windows result is a promising, narrowly scoped regular-file primitive, not cross-platform acceptance. It does not yet prove directory-tree deletion, every supported Windows filesystem, network-share behaviour, handle duplication, physical-device behaviour, or the complete SQLite VFS delete-on-close contract. A future implementation must fail closed where the required native operation is unsupported.

### Required redesign before proceeding

The POSIX result closes the current approach, not every conceivable POSIX storage architecture. Before a persistent VFS can proceed, design and test a different restore storage/trust boundary that meets the stated same-user namespace threat model without relying on a check-then-unlink race or silently weakening the guarantee. Reassess Linux and macOS independently. Only after the deletion design and native process-shared SQLite lock protocol pass their own acceptance gates may a persistent rollback-journal VFS be prototyped. WAL remains separately out of scope until shared-memory callbacks and WAL lock semantics are implemented and tested.

**Production status:** This batch changes documentation and roadmap evidence only. It does not modify workspace cleanup, SQLite, backups, restore transactions, or application UI. Restore remains unavailable on Windows, Linux, and macOS.


## 61. Cross-platform isolation feasibility study for Restore (Batch #584, 2026-12-04)

**Status: design study complete. No isolation mechanism selected or accepted. No production code, SQLite VFS, restore transaction, installer, or Restore availability changed.**

### Why this study is required

Batch #583 rejected the current POSIX check-then-unlink approach under the existing same-user namespace threat model. A private directory mode such as Unix 0700 is useful against other user accounts, but it is not a security boundary against another process running with the same user identity. A retained directory capability protects which directory an operation addresses; it does not make a later name-based unlink conditional on the identity previously inspected.

The next design must establish a real operating-system isolation boundary or keep Restore unavailable. It must not relabel ordinary permissions, a process-local mutex, a helper process running with the same unrestricted identity, or a pathname convention as isolation.

### Current packaging baseline inspected

The current Tauri configuration and workflow establish this packaging baseline:

- Windows installer output is NSIS.
- Linux CI produces AppImage and DEB packages.
- macOS CI produces a DMG.
- The Tauri configuration does not currently declare MSIX packaging.
- The checked-in macOS Info.plist contains the microphone usage description; no App Sandbox entitlement configuration was found in the inspected application bundle configuration.
- No application-wide sandbox, restore-specific sandbox identity, or isolated restore worker is currently implemented.

This is a repository configuration observation, not a claim about every possible downstream packaging or signing configuration. A future isolation design must be validated against the actual signed release artifacts, not only a development build.

### Platform feasibility comparison

#### Windows — AppContainer candidate

Microsoft documents AppContainer as a process-isolation boundary with a distinct application package identity and capability SIDs. Access to protected files is governed by the intersection of the user's permissions and the AppContainer/capability permissions. Packaged MSIX applications are the straightforward path, but Microsoft also documents launching AppContainer processes without relying on MSIX packaging.

Potential design:
- Run a narrowly scoped restore worker under a dedicated AppContainer identity.
- Create its private workspace with an ACL granting access to the intended AppContainer SID and no broad same-user write permission.
- Grant only the exact source, destination, and application data access required by the restore protocol.
- Use authenticated, bounded IPC and pass only explicitly authorised resources.
- Fail closed if the required AppContainer identity, ACL, or file access cannot be established.

Open questions:
- Can the existing NSIS distribution create and launch the required AppContainer worker reliably on every supported Windows 10 22H2 and Windows 11 target?
- Can the worker access the required database and user-selected archive without broadening access to the ordinary medium-integrity user process?
- Does the chosen design preserve the intended access boundary when another process runs as the same Windows user?
- How are worker identity, ACLs, process lifetime, crash cleanup, and installer upgrades handled?
- Does the design work on supported filesystems, and does it still avoid pathname fallback for delete-on-close?

The existence of AppContainer APIs is not proof that this application has configured or validated such a boundary.

#### macOS — App Sandbox candidate

Apple documents App Sandbox as a kernel-enforced restriction on an app's access to files, network resources, and other protected resources. A sandboxed app receives access to its container; access to user-selected documents and folders is granted through explicit system-mediated mechanisms. Apple also documents sandbox-related handling for helper tools, app groups, and security-scoped bookmarks.

Potential design:
- Evaluate a sandboxed restore helper or a sandboxed application architecture whose private container is inaccessible to an unrelated same-user process.
- Keep user-selected backup access explicit and narrowly scoped.
- Evaluate whether an XPC/helper boundary can own sensitive staging and cleanup without granting the ordinary app process broad access to the helper's private workspace.
- Treat code-signing identity, entitlements, helper packaging, app-group access, and release updates as part of the security design.

Open questions:
- Which helper type and signing identity provide an actual separate access boundary rather than simply another process sharing the same user's file permissions?
- Can the helper receive the selected backup and the required application data without granting a broad security-scoped folder?
- Does the helper's private workspace remain inaccessible to an unrelated process running as the same user?
- Can the current Tauri DMG distribution be signed and packaged with the required entitlements and helper relationship?
- How are development builds, upgrades, and changed signing identities handled?

A security-scoped bookmark is an explicit resource-access mechanism; it is not, by itself, proof that the helper's own workspace is protected from every same-user process.

#### Linux — user and mount namespace candidate

Linux user namespaces can isolate user and group identifiers and capabilities within a namespace. Mount namespaces provide a distinct view of the mount hierarchy. These primitives may support a restricted restore worker, but a namespace alone must not be assumed to protect a file from a host process with the same effective outer user identity.

Potential design:
- Evaluate a dedicated worker using an unprivileged user namespace, a deliberately mapped identity, and a private mount namespace.
- Determine whether the workspace can be created with ownership and access controls that prevent an ordinary host-side process running as the desktop user from reading, replacing, or deleting it.
- Expose only the required input/output resources to the worker, and keep the rest of the host filesystem unavailable.
- Detect unavailable or administratively disabled namespace features and fail closed rather than silently running without isolation.

Open questions:
- Which supported Linux distributions and configurations permit the required unprivileged user-namespace setup?
- Can a subordinate or otherwise distinct mapped identity be established without requiring root, administrator intervention, or a privileged daemon?
- What ownership and permission values are visible from the host namespace, and can a same-user host process still access the worker's files?
- Can the worker safely receive user-selected backup files and interact with the app-owned database while preserving the boundary?
- How are AppImage and DEB launches, desktop portals, process cleanup, and distribution-specific security policies handled?

A mount namespace changes the worker's view of mounts; it does not automatically establish a separate file owner or prevent host-side access. User-namespace support and mapping behaviour must be tested on real target distributions.

### Candidate architectures — not yet selected

1. **Application-wide sandbox:** The complete desktop application runs inside an OS-enforced sandbox. This may provide the clearest boundary, but it has broad consequences for local model execution, PC Control, user-selected files, microphone access, and cross-platform packaging.
2. **Dedicated isolated restore worker:** A narrowly privileged worker owns sensitive staging and cleanup, with an explicit IPC protocol and narrowly granted file access. This is more targeted, but must prove that the worker's private storage is inaccessible to the ordinary same-user process and that the live-database transaction can be completed without bypassing the boundary.
3. **Platform-specific Restore availability:** If a platform cannot provide the required isolation, Restore remains unavailable on that platform. Cross-platform feature parity is not a reason to weaken the security requirement.
4. **Threat-model revision:** Excluding an active same-user process from the threat model would materially weaken the current promise. This is not approved and must not be implemented without an explicit product-owner decision and updated user-facing security documentation.

No candidate is accepted by this study. A helper process that merely runs under the same unrestricted user identity is not an isolation solution.

### Required acceptance tests for any future candidate

A candidate must be tested using the actual packaged application and an independent hostile test process running as the same ordinary user:

- The hostile process cannot list, read, modify, rename, replace, or delete the worker's private plaintext workspace.
- The worker cannot access files outside its explicitly granted inputs, outputs, and required application resources.
- A path-replacement attempt cannot redirect a database, journal, temporary file, or cleanup operation to an attacker-controlled object.
- The worker fails closed if its sandbox, identity, ACL, entitlement, namespace, or required native operation is unavailable.
- Process termination releases the worker's locks; subsequent startup cleanup removes only verified abandoned resources.
- The protocol handles malformed IPC, unexpected worker exit, duplicate requests, and partial output without exposing plaintext or modifying the live database prematurely.
- The same-user hostile-process tests run on Windows, Linux, and macOS, with supported OS versions and representative filesystems documented separately.
- Release signing, installer upgrades, and the actual NSIS, AppImage/DEB, and DMG artifacts are included in the validation plan.
- No administrator/root requirement, paid service, or broad persistent file permission is introduced silently. Any unavoidable requirement needs explicit product review.

### Decision and next gate

Do not implement a persistent SQLite VFS, alter the same-user threat model, or enable Restore as a result of this research alone. First choose a candidate architecture only after its packaging, permissions, and data-flow consequences are understood. Then build a minimal isolated-worker proof on each target OS and run the same-user hostile-process acceptance tests. Reassess each platform independently.

Only after an isolation boundary and native process-shared rollback-journal locking are independently accepted may the project revisit a persistent rollback-journal VFS. WAL remains a separate future gate requiring shared-memory callbacks and WAL lock tests.

**Evidence boundary:** This study compares documented OS facilities with the repository's current packaging configuration. It does not create an OS sandbox, prove isolation on any platform, validate physical devices, or change Restore availability. Restore remains unavailable on Windows, Linux, and macOS.

### Primary platform references

- Apple, Accessing files from the macOS App Sandbox: https://developer.apple.com/documentation/security/accessing-files-from-the-macos-app-sandbox
- Apple, Configuring the macOS App Sandbox: https://developer.apple.com/documentation/xcode/configuring-the-macos-app-sandbox
- Apple, App Sandbox overview: https://developer.apple.com/documentation/security/app-sandbox
- Microsoft, AppContainer isolation: https://learn.microsoft.com/en-us/windows/win32/secauthz/appcontainer-isolation
- Microsoft, Launch an AppContainer: https://learn.microsoft.com/en-us/windows/win32/secauthz/implementing-an-appcontainer
- Microsoft, Application isolation in the Windows security book: https://learn.microsoft.com/en-us/windows/security/book/application-security-application-isolation
- Linux man-pages, user_namespaces(7): https://man7.org/linux/man-pages/man7/user_namespaces.7.html
- Linux man-pages, mount_namespaces(7): https://man7.org/linux/man-pages/man7/mount_namespaces.7.html


## 62. Isolated Restore Worker — candidate architecture and protocol (Batch #585, 2026-12-04)

**Decision:** Select a dedicated, OS-isolated Restore Worker as the lead architecture to prototype. This is an architecture direction, not platform acceptance or production approval. If a platform cannot prove the required isolation with its supported packaging and without silently requiring administrator/root privileges, Restore remains unavailable on that platform. The same-user threat model is unchanged.

### Why this candidate leads

The application-wide sandbox candidate would affect the whole midSunday product: local model access, PC Control, microphone access, user-selected files, and existing desktop packaging. A dedicated worker is a narrower experiment: keep the normal desktop application outside the restore trust boundary, and move sensitive restore staging, validation, and database mutation into a worker whose private storage and process identity are restricted by the operating system.

This is a lead candidate because it limits the scope of the experiment, not because it is already proven easier or safer. A helper process running as the same unrestricted user with ordinary file permissions is explicitly rejected.

### Trust boundaries and responsibilities

**Desktop application (untrusted with respect to worker-private staging):**
- Presents the restore UI and obtains explicit user consent.
- Quiesces the application database and closes every application-owned SQLite connection before the worker starts mutating it.
- Sends one bounded, versioned request and only the explicitly authorised input/output resources.
- Does not receive or retain the worker's private staging path.
- Reopens the database only after an authenticated success/failure response and a completed worker shutdown/ownership handoff.
- Never silently retries through the existing in-process or pathname-based restore implementation.

**Isolated Restore Worker (sole owner of the restore operation):**
- Starts under a platform-specific OS-enforced identity/sandbox.
- Creates and owns its private plaintext staging workspace.
- Validates archive format, authentication, integrity, size limits, and destination compatibility before touching the live database.
- Owns the complete restore transaction, including journal/sidecar handling and final commit/rollback.
- Performs cleanup using resources it owns and native operations accepted for that platform.
- Returns a bounded result code and non-sensitive diagnostic identifier, not plaintext, database contents, passwords, or staging paths.
- Fails closed if isolation, required file access, locking, or cleanup guarantees cannot be established.

**Same-user hostile process:** Must be unable to list, read, modify, rename, replace, or delete worker-private plaintext staging while the worker is active, and must not be able to redirect worker operations by mutating its private namespace. The worker must not gain ambient access to unrelated user files.

### Proposed request lifecycle

1. **Consent and preflight:** The UI explains that Restore replaces application data, obtains explicit confirmation, checks available disk space, and validates the selected archive's basic metadata without extracting plaintext.
2. **Quiesce:** The app stops background writers, memory/awareness persistence, and any service that may hold the database. It closes all SQLite connections and confirms no app-owned connection remains.
3. **Establish isolation:** The launcher creates or derives the worker identity, private workspace, ACL/entitlements/namespace, and IPC channel. Any missing capability is a hard failure; no ordinary-user fallback is permitted.
4. **Authorise resources:** The app grants only the selected backup input and exact database resources needed for the transaction. The worker does not accept arbitrary filesystem paths supplied in request text.
5. **Stage and validate:** The worker copies/reads the input into its private boundary, authenticates and decrypts only inside that boundary, validates all database structures and limits, and prepares the replacement without exposing plaintext to the app.
6. **Commit or rollback:** The worker applies the restore using a transaction design that has passed native locking, deletion, crash-recovery, and same-user interference tests. On any uncertainty it preserves the original database and reports failure.
7. **Handoff:** The worker closes all handles, completes cleanup, and sends a bounded result. The app verifies worker exit and the expected database state before reopening its own connections.
8. **Recovery:** After a crash, startup recovery may clean only resources whose ownership and isolation state can be proven. Unknown or ambiguous resources are preserved for safe manual recovery rather than deleted by name.

This lifecycle is a target protocol. The current implementation does not yet meet it.

### IPC contract — proposed, versioned, and deny-by-default

The first implementation must define a small typed protocol with:
- A protocol version and explicit operation enum; no arbitrary command or shell execution.
- A cryptographically random request nonce and unique request identifier to reject stale/replayed responses.
- Strict maximum message size, bounded strings, bounded resource count, and explicit timeouts/cancellation semantics.
- A one-shot user authorisation signal tied to the exact selected backup and destination.
- Explicit resource transfer through OS-supported handles/file descriptors or narrowly scoped system grants; never trust a path string as proof of object identity.
- A one-time secret handoff for an archive password through a protected IPC mechanism, never command-line arguments, environment variables, logs, crash reports, or persistent settings. Secret buffers must be zeroized where practical and never echoed in diagnostics.
- A bounded response enum (success, validation failure, authentication failure, insufficient space, unsupported format, isolation unavailable, lock unavailable, transaction failure, cancelled, internal failure) and a non-sensitive diagnostic ID.
- No worker-controlled arbitrary path, URL, plugin, model, or PC Control request.
- Protocol rejection for unknown versions, unknown enum values, oversized fields, duplicate requests, invalid handles, unexpected message order, and responses from the wrong worker instance.

A path may be used internally by a platform launcher only after it has been resolved into a specific OS-authorised resource. It is not an IPC authority token.

### Platform-specific transport and isolation hypotheses

These are hypotheses to test, not accepted implementation instructions:

- **Windows / NSIS:** A dedicated AppContainer identity with restrictive ACLs is the candidate boundary. Test whether the worker can receive the selected backup and the exact database resources using supported handle transfer/duplication and access rights, while an unrelated same-user process is denied access to private staging. Confirm the design works without converting the installer to MSIX and across supported Windows 10 22H2/Windows 11 configurations. If NSIS cannot establish and maintain the required identity/ACL safely, stop this platform path.
- **macOS / DMG:** A signed sandboxed helper/XPC service with a dedicated container and narrowly scoped resource grants is the candidate boundary. Test the actual signed helper, entitlements, security-scoped input access, helper update identity, and whether an unrelated same-user process is denied access to private staging. A bookmark or a second process alone is not sufficient.
- **Linux / AppImage and DEB:** A dedicated worker with a distinct mapped identity plus private mount namespace is the candidate boundary. Test whether unprivileged user namespaces and subordinate UID/GID mappings are available on supported distributions without root or a privileged daemon, and whether host-side same-user processes are actually denied access to worker-owned staging. A mount namespace alone, or a namespace mapping files to the invoking user's host UID, is not sufficient.

No platform-specific transport or isolation hypothesis is accepted until the actual packaged build passes hostile same-user tests. Platform availability may differ.

### Non-negotiable transaction constraints

- The worker must own the full database mutation interval; the desktop app must not keep a live SQLite connection open concurrently.
- No persistent SQLite VFS is implied by this architecture decision. The existing default VFS and path-based transaction code cannot be assumed safe merely because a worker process exists.
- Native process-shared rollback-journal lock semantics, delete-on-close behaviour, sidecar handling, and crash recovery remain separate acceptance gates.
- WAL remains out of scope until shared-memory callbacks and WAL lock semantics are independently implemented and tested.
- If a worker cannot safely access the live database without exposing its private staging or granting broad same-user access, this candidate fails and must be redesigned.
- No fallback to in-process restore, pathname deletion, weakened permissions, or a relaxed same-user threat model is allowed.

### Prototype phases and stop conditions

**Phase A — launcher and identity only:** Create the worker under the candidate OS identity, establish a private directory, and exchange a versioned ping/nonce over bounded IPC. Do not open archives or databases. An independent same-user hostile process attempts list/read/write/rename/replace/delete operations. Verify worker access is restricted to its declared resources.

**Phase B — resource handoff:** Transfer a harmless test file using the platform's supported handle/grant mechanism. Verify the worker can read only the intended resource and the host process cannot access the worker-private copy. Test invalid, duplicated, stale, and revoked resources.

**Phase C — lifecycle:** Exercise cancellation, worker crash, parent crash, timeout, duplicate requests, malformed IPC, and startup recovery. Do not delete ambiguous resources.

**Phase D — database integration design:** Only after A–C pass on a platform, evaluate database access and transaction ownership. Do not implement a production VFS until all independent lock/deletion gates pass.

Stop a platform path if it requires silent root/admin elevation, broad user-folder permissions, an unrestricted same-user helper, an unsafe path fallback, or any relaxation of the product's stated privacy promise. Record a platform-specific no-go rather than forcing parity.

### Acceptance evidence required

- Actual NSIS, AppImage/DEB, and signed DMG artifacts tested; development-only tests are insufficient.
- Independent same-user hostile-process denial tests for list/read/write/rename/replace/delete.
- Worker-only access to explicitly authorised resources, including negative tests for every ungranted resource.
- IPC fuzz/negative tests for malformed, oversized, stale, replayed, duplicate, and out-of-order messages.
- Secret-handling tests confirming no password in argv, environment, logs, crash reports, or persistent storage.
- Parent/worker crash and cancellation tests proving safe handoff and no premature database reopen.
- Native database lock, sidecar, deletion, rollback, and recovery evidence on each platform.
- Fail-closed behaviour when sandboxing, identity mapping, entitlements, ACLs, or resource transfer is unavailable.
- Explicitly documented supported OS versions, filesystem types, packaging/signing requirements, and platform-specific limitations.

### Decision boundary

Batch #585 chooses the isolated worker as the lead prototype architecture only. It does not implement a worker, create an IPC endpoint, change packaging, alter production database access, create a SQLite VFS, or enable Restore. Each OS remains independently unaccepted until its packaged hostile-process and resource-handoff tests pass. Restore remains unavailable on Windows, Linux, and macOS.


## 63. Restore Worker protocol core — bounded Phase-A contract (Batch #586, 2026-12-04)

**Purpose:** Implement the first executable slice of the selected worker architecture: a small, versioned, deny-by-default message contract that can be tested independently on Windows, Linux, and macOS before any OS-specific launcher or sandbox is introduced.

### Protocol core

A standalone Rust crate, `tools/restore-worker-protocol`, defines:
- Protocol version 1 and a strict 4 KiB maximum encoded message size.
- A deliberately narrow operation enum containing only `ping` and `shutdown`; no shell, arbitrary command, URL, plugin, model, or restore operation.
- A fixed 128-bit request identifier and 256-bit nonce generated from the operating system's secure random source.
- Typed bounded response codes; no arbitrary diagnostic strings.
- Strict JSON decoding that rejects unknown fields, unknown operations, malformed messages, unsupported versions, and oversized messages.
- Response correlation against both the active request identifier and nonce.
- No filesystem paths, passwords, archive bytes, database contents, or worker staging location in the protocol types.

### Required next work

- Implement a real child process and bounded transport around this contract.
- Establish and verify a platform-specific OS identity and worker-private directory.
- Prove that an independent hostile process running as the same user cannot list/read/write/rename/replace/delete the private directory.
- Add worker lifecycle, timeout, cancellation, replay, malformed-message, and crash tests.
- Keep platform acceptance independent and fail closed where a supported isolation primitive is unavailable.

### Evidence boundary

Batch #586 implements protocol data types, encoding/decoding, and unit tests only. It does not start a worker process, create an IPC endpoint, establish an OS identity, create a private worker directory, prove nonce freshness across a process boundary, enforce message timeouts, transfer resources, or configure any sandbox. No production Restore code, database transaction, SQLite VFS, installer, or UI is changed. The same-user threat model is unchanged and Restore remains unavailable on Windows, Linux, and macOS.


## 64. Restore Worker child-process transport — Phase-A process boundary (Batch #587, 2026-12-04)

**Purpose:** Move the bounded protocol from in-process unit tests to a real child process, while keeping the transport small enough to audit and portable across the existing Windows, Linux, and macOS CI matrix.

### Implemented transport

- A dedicated `restore-worker` executable accepts exactly one bounded request from stdin and emits one bounded response to stdout.
- The parent launches the executable directly (no shell), sends one encoded request, closes stdin, waits for process completion, decodes the bounded response, and checks both request ID and nonce.
- Stderr is not part of the protocol channel; malformed input and oversized input fail closed with a non-zero child exit and no protocol response.
- The initial operation set remains limited to ping and shutdown.
- The parent reports spawn, write, wait, unsuccessful-child, and invalid-response failures without falling back to another executable or transport.

### Tests

Real child-process tests cover ping, shutdown, malformed input, oversized input, response correlation, and a missing executable. The existing CI job runs these tests on Windows, Linux, and macOS.

### Evidence boundary and remaining gates

The child runs under the same OS identity and permissions as its parent. This is **not** an OS sandbox and does not protect private staging from a hostile process running as the same user. No worker-private directory, distinct identity, AppContainer, macOS sandbox/XPC entitlement, Linux namespace, resource-handle transfer, timeout enforcement, cancellation, crash recovery, database access, VFS, installer, or production Restore integration is implemented. The process transport is a prototype boundary only. Restore remains unavailable on all platforms.


## 65. Bounded Restore Worker child output — transport resource guard (Batch #588, 2026-12-04)

**Purpose:** Ensure the parent process never accumulates an unbounded child stdout response before applying the protocol's 4 KiB limit.

### Implemented guard

- The parent drains stdout concurrently with child execution so a full pipe does not block the worker.
- The reader retains at most MAX_MESSAGE_BYTES + 1 bytes. The extra byte is sufficient to classify an oversized response; any remaining bytes are drained and discarded.
- The parent waits for process completion and the reader, rejects non-zero child exit, and rejects oversized output before JSON decoding.
- A regression test feeds a stream much larger than the protocol limit and verifies the retained buffer stays at the fixed maximum-plus-one bound.

### Evidence boundary and remaining gates

This protects parent memory from unbounded stdout accumulation and avoids pipe back-pressure deadlock caused solely by the parent not reading. It does **not** impose a deadline or terminate a hung worker: a child that never exits or never closes stdout can still keep the exchange waiting. Timeout, cancellation, child termination on parent-side I/O errors, and crash recovery remain separate lifecycle work. No OS identity, sandbox, private worker directory, resource transfer, database access, VFS, installer, or production Restore integration is implemented. Restore remains unavailable on all platforms.


## 66. Restore Worker execution deadline — direct-child lifecycle guard (Batch #589, 2026-12-04)

**Purpose:** Prevent a non-responsive direct worker process from holding the parent exchange open indefinitely.

### Implemented lifecycle guard

- The transport has a finite 10-second default deadline and an explicit timeout-capable entry point for tests and controlled callers.
- The parent polls direct-child completion using nonblocking process status checks.
- If the deadline expires, the parent kills and reaps the direct child, joins the stdout reader, and returns a typed timeout error.
- If request delivery fails, the parent attempts to kill and reap the child and joins the output reader before returning the write error.
- A cross-platform integration test launches the test harness itself as a deliberately sleeping child and verifies a short deadline returns promptly.

### Evidence boundary and remaining gates

This deadline governs the direct worker process after it has been spawned. It does not supervise or terminate descendants, and it is not a sandbox or OS identity boundary. It does not yet provide user-driven cancellation, a parent-shutdown supervisor, crash recovery, resource handoff, private staging, database ownership, VFS integration, or production Restore behaviour. Restore remains unavailable on all platforms.



## 67. Restore Worker parent-side cleanup hardening (Batch #590, 2026-12-04)

**Purpose:** Ensure ordinary parent-side failures after spawning a Restore Worker do not abandon the direct child or its stdout-draining thread.

### Implemented guard

- Reject a timeout duration that cannot be represented by the monotonic clock before creating a child process.
- Use one cleanup routine for missing piped handles, request-write failures, deadline expiry, and child-status polling errors.
- The cleanup routine attempts to kill and reap the direct child before joining the stdout reader.
- Preserve the original typed transport error when cleanup is attempted.
- Add a regression test proving an unrepresentable deadline is rejected before worker launch.

### Evidence boundary and remaining gates

Cleanup is best-effort: an operating-system failure that prevents termination or reaping cannot be converted into a guarantee. The helper manages only the direct child and its stdout reader; it does not supervise descendants or provide user-driven cancellation, parent-shutdown supervision, crash recovery, an OS identity, a sandbox, a private worker directory, resource handoff, database ownership, VFS integration, or production Restore behaviour. Restore remains unavailable on all platforms.


## 68. Restore Worker caller-driven cancellation (Batch #591, 2026-12-04)

**Purpose:** Give the owning application a controlled way to stop a running direct Restore Worker exchange before its maximum deadline.

### Implemented guard

- Add a cloneable cancellation signal backed by a thread-safe atomic flag.
- Add a cancellable transport entry point while preserving the existing default and timeout-only entry points.
- Poll the cancellation signal during child supervision; on cancellation, attempt to kill and reap the direct child and join the stdout reader.
- Return a typed cancellation error distinct from timeout.
- Compute the monotonic deadline once before spawning, so deadline arithmetic cannot fail after a child exists.
- Add a cross-platform integration test using a deliberately sleeping child and a separate cancellation thread.

### Evidence boundary and remaining gates

Cancellation is cooperative at the parent polling boundary. It does not interrupt a blocked synchronous request write, supervise descendants, guarantee process-tree termination, or create an OS identity, sandbox, private worker directory, resource handoff, database ownership, VFS integration, or production Restore behaviour. Restore remains unavailable on all platforms.


## 69. Restore Worker cancellation setup-window hardening (Batch #593, 2026-12-04)

**Purpose:** Make cancellation authoritative before any exchange work and close the race where a caller cancels while the operating system is creating the direct worker or the parent is wiring its pipes.

### Implemented guard

- Check the cancellation token before request encoding and deadline calculation. A pre-cancelled call returns the typed cancellation error without trying to resolve or launch the executable.
- Check again after spawn and pipe setup but before writing request bytes. If cancellation arrived during startup, drop the request pipe, kill and reap the direct child, join the stdout reader, and return the typed cancellation error.
- Add a regression test combining a pre-cancelled token, a nonexistent executable, and an unrepresentable timeout. The expected cancellation result proves cancellation is handled before spawn/deadline errors.

### Evidence boundary and remaining gates

This closes cancellation windows before request delivery. It does not interrupt a synchronous request write already in progress, supervise descendants, guarantee process-tree termination, provide parent-shutdown supervision or crash recovery, establish an OS identity or sandbox, transfer resources, access the database, or enable production Restore. Restore remains unavailable on all platforms.


## 70. Cancellable Restore Worker request delivery (Batch #594, 2026-12-04)

**Purpose:** Remove the remaining synchronous request-write interval from the parent thread's cancellation and deadline supervision loop.

### Implemented guard

- Move the already-bounded stdin payload to a dedicated writer thread and close stdin after the write attempt.
- Keep the parent thread polling direct-child completion, caller cancellation, and the existing monotonic deadline while request delivery is pending.
- On cancellation, timeout, or child-status polling failure, attempt to kill and reap the direct child first, then join both the request writer and stdout reader.
- Preserve a typed write error and add a distinct typed error if the writer thread panics.
- Reuse the existing hanging-child cancellation fixture, which deliberately does not read stdin, to exercise cancellation while the child is alive and the writer lifecycle is supervised.

### Evidence boundary and remaining gates

The parent no longer performs a synchronous stdin write that prevents it from checking cancellation or the deadline. The request remains bounded by the protocol's 4 KiB maximum. Terminating the direct child is expected to close its pipe endpoint and release the writer, but cleanup remains best-effort under OS-level failures. This does not supervise descendants, guarantee process-tree termination, establish an OS identity or sandbox, implement private worker staging or resource handoff, access the database, or enable production Restore. Restore remains unavailable on every platform.


## 71. Restore Worker descendant and inherited-pipe lifecycle stop gate (Batch #595, 2026-12-04)

**Finding:** The current 10-second deadline and cancellation loop supervise the direct child while it is running. When `try_wait()` reports that the direct child has exited, the transport then joins the stdout-reader thread. A descendant that inherited the child's stdout handle can keep the pipe open after the direct child exits, leaving that join waiting beyond the deadline. The current cleanup helper also kills/reaps only the direct child; it does not establish process-tree containment.

### Required design outcome

- Establish an OS-level containment boundary before the worker is allowed to execute untrusted or complex restore work.
- Windows must use a Job Object configured for kill-on-close and must prevent a worker from creating descendants before job assignment (or prove an equivalent race-free launch sequence).
- Linux and macOS must use an audited process-group/session or stronger containment mechanism, with explicit treatment of descendants that change groups, create sessions, or otherwise detach. A process group alone must not be described as a sandbox or as protection from a hostile same-user process.
- The parent deadline must cover both direct-child completion and complete protocol-pipe EOF/reader completion. A direct-child exit is not sufficient evidence that the exchange has finished.
- On cancellation, timeout, parent shutdown, or protocol failure, cleanup must terminate the contained process tree and reap the direct child; failure to establish or clean up containment must fail closed.
- Tests must include a direct worker that exits while a descendant deliberately retains stdout, plus cancellation/timeout cleanup and checks that no fixture descendants remain.

### Evidence boundary

This is a documented stop gate, not an implementation. The current worker still runs as the same OS user as midSunday, process descendants are not supervised, and stdout-reader joining can outlive the direct-child deadline when a descendant retains the pipe. No AppContainer, macOS sandbox/XPC entitlement, Linux user/mount namespace, worker-private staging, resource handoff, database access, or production Restore integration is established. Restore remains unavailable on all platforms.


## 72. Cross-platform process-group containment primitive probe (Batch #596, 2026-12-04)

**Decision:** Use the pinned `command-group` crate as the first process-tree supervision candidate for a narrowly scoped cross-platform probe. Its standard-library command wrapper creates a Windows Job Object on Windows and a process group on Unix; its group handle exposes group-aware wait and termination operations.

### Probe contract

- Launch a direct child through the group API rather than spawning with `std::process::Command::spawn` directly.
- Have the direct child launch a grandchild that inherits stdout and then exit.
- Prove that the group remains live after the leader exits while the grandchild retains the pipe.
- Terminate and wait for the group, then prove the inherited stdout reader reaches EOF.
- Run this exact fixture on Windows, Linux, and macOS in CI.
- Pin the dependency version so changes to its process-creation and cleanup implementation require an explicit audit.

### Platform limits

- Windows uses a Job Object. The dependency source creates the child suspended, assigns it to the job, and resumes its threads after assignment; this is the required ordering to prevent a fast-spawning child from escaping before assignment. The job's kill-on-close behaviour is part of the dependency implementation and must remain under audit.
- Linux and macOS use Unix process-group semantics. Ordinary descendants inherit the group, but a descendant that successfully calls `setsid` or changes process group can escape. The process-group primitive is therefore not an unbreakable boundary against hostile same-user code and is not a sandbox.
- A passing probe demonstrates the inherited-pipe case for descendants that remain in the group. It does not prove cleanup of escaped descendants or full hostile same-user isolation.

### Evidence boundary and remaining gates

This is a dependency and primitive probe only. Production Restore Worker transport still uses direct-child supervision until a later integration batch replaces it. The probe does not establish AppContainer, macOS sandbox/XPC, Linux user/mount namespaces, worker-private staging, resource handoff, database ownership, VFS integration, or production Restore. Restore remains unavailable on all platforms.


## 73. Restore Worker process-group transport integration (Batch #597, 2026-12-04)

**Purpose:** Replace direct-child-only supervision in the prototype with the pinned cross-platform process-group primitive while ensuring inherited pipes cannot hold the parent indefinitely.

### Implemented lifecycle

- Launch through the pinned command-group API, using a Windows Job Object or Unix process group.
- Take stdin/stdout handles before invoking group lifecycle methods.
- Deliver the bounded request on a dedicated writer thread while the parent supervises cancellation, deadline, and group completion.
- Accept a response only after group exit, writer completion, and stdout EOF.
- On cancellation, timeout, or transport failure, terminate the group and bound cleanup. If stdout remains open after the group is gone, detach the reader rather than joining indefinitely and return a typed containment-cleanup failure.

### Platform limits

Windows Job Object assignment-before-execution and kill-on-close behaviour remain dependent on the pinned crate implementation and must be audited when the dependency changes. Unix process groups contain ordinary descendants but can be escaped by a descendant that successfully calls setsid or changes process group. Bounded reader detachment prevents the parent from hanging; it does not kill an escaped process and may leave a reader thread and pipe handle alive until that process closes the pipe.

### Evidence boundary

This batch integrates process-group lifecycle supervision into the prototype transport and tests the inherited-stdout descendant deadline on all CI platforms. It does not establish a hostile-same-user sandbox, AppContainer, macOS sandbox/XPC entitlement, Linux user/mount namespace, worker-private staging, resource handoff, database ownership, VFS integration, or production Restore. Restore remains unavailable on all platforms.


## 74. Escaped-descendant cleanup regression (Batch #598, 2026-12-04)

### Test objective

Exercise the explicit process-group escape limitation rather than treating it as a theoretical caveat. The worker fixture starts a grandchild that inherits stdout and, on Unix, creates a separate process group before the worker leader exits.

### Expected behaviour

- On Linux and macOS, the worker's original process-group termination must not be represented as successful cleanup while the escaped grandchild still owns stdout. The bounded cleanup path must detach the reader and return `ContainmentCleanupFailed`, not hang the parent or misreport a normal timeout.
- On Windows, the grandchild remains in the Job Object even if it has a distinct console/process group; the Job Object should terminate it and the transport should return the ordinary `Timeout`.
- The escaped fixture has a short finite lifetime to avoid leaving long-running orphan processes in hosted CI.

### Evidence boundary

This regression tests the known platform difference and the fail-closed response to incomplete Unix cleanup. It does not kill escaped Unix descendants, prove protection against a hostile same-user process, establish an OS sandbox, or enable production Restore. Restore remains unavailable.


## 75. Stronger platform isolation candidates and acceptance gates (Batch #599, 2026-12-04)

**Purpose:** Move beyond process-group lifecycle management and evaluate concrete OS-enforced containment paths for the dedicated Restore Worker. Process-tree termination and protection of worker-private staging are separate properties; each platform must prove both. The hostile same-user threat model is unchanged.

### Windows — AppContainer plus Job Object

**Candidate:** Launch the worker in a dedicated AppContainer identity with an explicit minimum capability set and private staging ACLs that grant access to the AppContainer SID, not the interactive user's broad identity. Combine this with a Job Object configured for kill-on-close and no breakaway. The worker must be created suspended, assigned to the Job Object, and only then resumed; AppContainer identity and filesystem access must already be in force at process creation.

Microsoft documents AppContainer process creation for packaged and unpackaged processes using a profile, capability SIDs, STARTUPINFOEX, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, and CreateProcess. AppContainer is the filesystem/security boundary candidate; the Job Object is the descendant-lifecycle mechanism. Neither property substitutes for the other.

**Stop conditions:** Do not accept a normal same-user child with only a Job Object. Verify the actual token/package SID, deny access from an unrelated process running as the interactive user, deny unapproved network/filesystem access, prove descendants remain in the Job Object, prove kill-on-close, and prove assignment occurs before any worker code executes. Audit the pinned process-launch implementation rather than inferring these properties from command-group.

### macOS — signed XPC service with its own App Sandbox

**Candidate:** Package the Restore Worker as a signed XPC service with its own minimal App Sandbox entitlements and service-private container. Use XPC for the narrow request/response boundary and explicit, narrowly scoped resource grants for the selected archive and restore destination. Keep sensitive staging inside the service's container; do not pass arbitrary path strings as authority.

Apple documents XPC services as separately launched helper processes with privilege-isolation use cases. Apple's App Sandbox guidance specifically warns that a helper launched directly using Process or fork/exec inherits the launching app's sandbox capabilities; use an XPC service, login item, or helper app when different capability sets are required. A second executable alone is therefore not evidence of isolation.

**Stop conditions:** Validate the actual signed DMG and embedded service, entitlements, designated code identity, container ownership, user-selected resource access, service restart/termination behaviour, and denial of private-staging access by an unrelated same-user process. Confirm that the service can complete the restore transaction without broadening its entitlements or exposing staging through a shared app-group container. If the packaging/signing path cannot deliver the required service sandbox, macOS Restore stays unavailable.

### Linux — cgroup v2 lifecycle control plus a distinct worker identity

**Candidate:** Use a dedicated cgroup v2 subtree for worker lifecycle. The kernel documents that writing 1 to a non-root cgroup's cgroup.kill kills processes in that cgroup and its descendants, including handling concurrent forks and migrations. This is stronger lifecycle coverage than a Unix process group because setsid and process-group changes do not change cgroup membership.

However, cgroup membership alone is not the required same-user security boundary. The cgroup must be created and controlled so the worker cannot migrate itself outside the protected subtree, and unrelated same-user processes must not receive write access to the controlling parent/subtree files. systemd delegation is conditional: a delegated service receives a writable subtree, and systemd refrains from moving processes across the delegation boundary, but the actual ownership and permissions must be audited for the chosen user/system service arrangement. Do not assume that an ordinary user process can create a suitably protected cgroup on every distribution.

Separately, the worker needs a genuinely distinct host-visible identity and a private mount/filesystem view. User namespaces, subordinate UID/GID mappings, and mount namespaces are candidates, but availability and policy vary by distribution and administrator configuration. A user namespace that maps the worker back to the same host UID, a mount namespace without a distinct identity, or a cgroup without protected control files does not satisfy the threat model.

**Stop conditions:** Probe cgroup v2 presence, delegated subtree creation, write permissions, cgroup identity and parent ownership, cgroup.kill, process-tree population reaching zero, and resistance to worker/peer migration. Independently prove the worker's host-visible UID differs as required, its staging is inaccessible to an unrelated same-user process, and its mount view exposes only explicitly brokered resources. Do not require root or silently degrade to process groups; if a supported no-root configuration cannot establish the boundary, Linux Restore remains unavailable.

### Cross-platform acceptance gates

A platform is not accepted from documentation or CI compilation alone. Before Restore can be enabled, each platform must demonstrate all of the following with native integration tests against the actual packaged helper:

1. **Pre-execution containment:** The OS identity, sandbox and lifecycle container are established before worker-controlled code runs.
2. **No descendant escape:** A hostile worker that forks, changes session/group, double-forks, or retains inherited pipes remains inside the OS lifecycle boundary and is terminated on timeout, cancellation, parent crash, and explicit shutdown.
3. **Hostile same-user denial:** An unrelated process under the interactive user's ordinary identity cannot read, replace, rename, or delete worker-private staging or access its control handles.
4. **Least-authority handoff:** The worker receives only validated open handles or equivalent brokered grants for the selected archive and destination; arbitrary path strings do not grant authority.
5. **Fail-closed setup and cleanup:** Missing entitlements, unsupported kernels/filesystems, unavailable delegation, ACL failures, signing errors, or cleanup uncertainty prevent the operation. There is no fallback to process groups, ordinary same-user temporary directories, or broader permissions.
6. **Packaged proof:** Tests inspect the signed/installed application and helper, not only an unsandboxed CI test executable. Evidence is recorded separately for Windows, Linux, and macOS.

### Evidence boundary and current decision

This section selects engineering candidates for the next prototype investigations; it does not select a production implementation or claim any platform passes. Windows AppContainer plus Job Object is the clearest combined candidate in the current evidence. macOS XPC with a separately sandboxed service is viable only with correct signing and resource handoff. Linux cgroup v2 is a promising lifecycle mechanism, but the distinct-identity and protected-delegation requirements remain unresolved across ordinary distributions.

The existing command-group process-group transport remains a bounded prototype and regression harness only. It is not promoted to a security boundary. No OS sandbox, private staging, identity transition, brokered resource transfer, production transaction, VFS integration, or Restore UI is enabled. Restore remains unavailable on Windows, Linux, and macOS.

### Primary platform references

- Microsoft, [Launch an AppContainer](https://learn.microsoft.com/en-us/windows/win32/secauthz/implementing-an-appcontainer) — AppContainer profile, capability SIDs, STARTUPINFOEX, and process creation.
- Microsoft, [Job Objects](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects) — process-tree lifecycle management.
- Apple, [XPC](https://developer.apple.com/documentation/XPC) — XPC service process and privilege-isolation model.
- Apple, [Discovering and diagnosing App Sandbox violations](https://developer.apple.com/documentation/security/discovering-and-diagnosing-app-sandbox-violations) — direct child helpers inherit the launching app's sandbox; XPC is a distinct option.
- Apple, [Embedding a command-line tool in a sandboxed app](https://developer.apple.com/documentation/xcode/embedding-a-helper-tool-in-a-sandboxed-app) — signed helper packaging and sandbox inheritance.
- Linux kernel, [Control Group v2](https://www.kernel.org/doc/html/latest/admin-guide/cgroup-v2.html) — cgroup membership and cgroup.kill.
- systemd, [Control Group Interface](https://systemd.io/CONTROL_GROUP_INTERFACE/) — delegated subtree ownership and process-movement boundary.


## 76. Windows AppContainer private profile storage access probe — plan (batch #604, 2026-12-05)

**Purpose:** Turn the private-staging requirement into a native same-user access test. Batch #602 proved the child token and launch ordering; it did not prove that the interactive user's ordinary process identity cannot inspect or alter worker-private files.

### Candidate storage root

Microsoft provides GetAppContainerFolderPath to resolve the local-data directory for a specified AppContainer SID. The AppContainer profile also redirects LOCALAPPDATA, TEMP, and TMP into per-profile storage. This is a plausible starting point for private worker staging, but the existence of a profile folder is not itself proof that the final Restore staging layout is safe.

Microsoft's AppContainer access model uses both the traditional user/group identity and the separate package SID for resources whose ACLs enforce that boundary. However, the default profile local-data folder is not automatically a same-user confidentiality boundary. The native experiment below disproved the assumption that an ordinary process running as the same interactive user is necessarily denied access.

### Required native experiment

1. Resolve the stable profile SID and its local-data folder with GetAppContainerFolderPath.
2. Launch the separate fixture with the zero-capability AppContainer token, create it suspended, assign the kill-on-close Job Object, verify the token, and only then resume it.
3. Have the fixture create a unique marker under its redirected LOCALAPPDATA and exit successfully.
4. From the ordinary same-user parent, independently attempt to read the known marker, enumerate the profile folder, and open the folder with WRITE_DAC.
5. Require access-denied results for all three peer operations. Treat not-found, unexpected errors, or successful access as a failed proof.
6. Launch the same AppContainer fixture again to remove its marker, so cleanup is performed by the intended identity rather than by weakening the test ACL.

### Stop conditions and evidence boundary

A passing experiment would prove only these three peer-denial operations against the profile's local-data folder on the tested Windows runner. It would not prove custom staging ACL inheritance, rename/replacement/deletion resistance, hard-link or reparse-point resistance, brokered archive/destination handles, parent-crash recovery, signed installer behavior, or production Restore integration.

Inspect the actual ACLs and repeat the tests against the eventual custom staging layout before relying on it. If the same-user process can read, enumerate, or obtain WRITE_DAC, reject the profile folder as a sufficient security boundary and investigate a different owner/broker model. Do not silently fall back to a normal user-owned temporary directory. Restore remains unavailable.

### Observed result — candidate rejected (Windows CI, 2026-12-05)

The native probe showed that an ordinary process running as the same interactive user **successfully read the marker** created by the AppContainer fixture. This is a direct failure of the hostile-same-user confidentiality requirement. The default `GetAppContainerFolderPath` profile directory is therefore rejected as the Restore Worker's private staging boundary. Do not use it as a security boundary, even if other peer operations happen to be denied. The original expectation that package-SID identity alone would make this default per-user folder unreadable to the same user was incorrect.

The next design must use a protected owner/broker boundary whose ACL and parent-directory ownership prevent the interactive user from reading, replacing, renaming, deleting, or changing permissions on worker staging. A SYSTEM-owned service/broker is one candidate, but it has not been implemented or validated and may require an installer/service component. Do not claim that a custom DACL alone solves this until a native test proves it against the actual worker token and an ordinary same-user peer. Restore remains unavailable.

### Primary references

- Microsoft, [Launch an AppContainer](https://learn.microsoft.com/en-us/windows/win32/secauthz/implementing-an-appcontainer) — package SID/user SID intersection and redirected profile storage.
- Microsoft, [GetAppContainerFolderPath](https://learn.microsoft.com/en-us/windows/win32/api/userenv/nf-userenv-getappcontainerfolderpath) — resolves the profile local-data folder.
- Microsoft, [AppContainer isolation](https://learn.microsoft.com/en-us/windows/win32/secauthz/appcontainer-isolation) — per-app file and process isolation.
- Microsoft, [File Security and Access Rights](https://learn.microsoft.com/en-us/windows/win32/fileio/file-security-and-access-rights) — directory/file access checks and security descriptors.


## 77. Windows AppContainer private profile storage native probe (batch #605, 2026-12-05)

**Implementation:** The Windows-only integration test resolves the stable profile's local-data folder with GetAppContainerFolderPath. The API receives the SID in string form and returns a CoTaskMem-allocated path, which the test frees with CoTaskMemFree. The SID string returned by ConvertSidToStringSidW is released with LocalFree.

The separate fixture now accepts only two narrow operations: create a marker under its redirected LOCALAPPDATA, or remove that marker. The parent launches each operation with a zero-capability AppContainer token and CREATE_SUSPENDED, verifies TokenIsAppContainer, assigns the process to a kill-on-close Job Object, confirms membership, and resumes only after those checks.

After the create operation exits successfully, the ordinary same-user parent independently attempts to read the marker, enumerate the profile directory, and obtain a directory handle with WRITE_DAC. Each operation must fail with exact ERROR_ACCESS_DENIED; a missing file, another error, or successful access is not counted as denial. The AppContainer fixture then removes its own marker before the assertions are reported.

**Observed result — failed security assumption (Windows CI, 2026-12-05):** The ordinary same-user parent successfully read the AppContainer-created marker. The test failed at the first peer-read assertion. This proves that the default profile local-data folder does not satisfy the hostile-same-user private-staging requirement. The candidate is rejected; do not describe this folder as private staging or rely on it for restore plaintext.

**Evidence boundary:** The probe did not establish denial of same-user read access, and it does not certify custom staging, rename/replacement/deletion resistance, hard-link or reparse-point resistance, brokered archive/destination handles, parent-crash recovery, signed packaging, or production integration. The failure is a useful negative security result, not a reason to relax the test. A new owner/broker model must be selected and independently tested before Restore can proceed. Restore remains unavailable.

**Primary API reference:** Microsoft, [GetAppContainerFolderPath](https://learn.microsoft.com/en-us/windows/win32/api/userenv/nf-userenv-getappcontainerfolderpath) — takes the AppContainer SID string and returns a local-data folder path allocated for the caller to release with CoTaskMemFree.

## 78. Windows protected Restore broker architecture — design gate (Batch #608, 2026-12-05)

**Decision:** Replace the rejected per-user AppContainer profile directory as the proposed plaintext owner with a dedicated Windows service boundary. The first implementation candidate is a narrowly scoped service running as **LocalService with a restricted service SID**, not LocalSystem by default. An elevated installer would create the service-private root and configure its ACL before the service is started. The LocalService account SID is the filesystem owner (a service SID is a group identity, not a valid filesystem owner); the exact restricted service SID is the only application identity granted access to the private staging tree; SYSTEM retains administrative recovery access. The interactive user's ordinary SID, Users, Authenticated Users, Everyone, and the AppContainer profile identity receive no staging access. The root's parent directories must also prevent the interactive user from replacing, renaming, deleting, or changing the ACL of the protected root.

This is a design candidate, not a verified boundary. LocalService is a low-privilege built-in service account; Windows supports per-service SIDs and a restricted service SID mode. The service installer must configure and verify the exact service SID type and runtime token. Do not substitute a shared LocalService ACE for the service SID ACE: other LocalService processes must not gain access. Do not use LocalSystem unless the minimum-privilege candidate is demonstrated insufficient and the added machine-wide privilege is justified. Microsoft's guidance says most services do not need LocalSystem and recommends a least-privilege account; LocalSystem has extensive local privileges. [LocalService account](https://learn.microsoft.com/en-us/windows/win32/services/localservice-account), [service SID type](https://learn.microsoft.com/en-us/windows/win32/api/winsvc/ns-winsvc-service_sid_info), [LocalSystem account](https://learn.microsoft.com/en-us/windows/win32/services/localsystem-account), [service account selection](https://learn.microsoft.com/en-us/windows/win32/ad/guidelines-for-selecting-a-service-logon-account).

### Installer and service ownership

1. The signed/elevated installer creates a fixed application-data parent and service-private staging root before service start. It applies an explicit owner and protected DACL; inherited broad user permissions are not accepted.
2. The installer registers the service with the LocalService logon account, enables the service-specific restricted SID, and configures service-object permissions so the interactive user cannot change the service binary path, account, DACL, or start/stop state in ways that weaken the boundary.
3. The service verifies at startup that its token contains the expected service SID and restricted-SID configuration, and that the LocalService owner, explicit service-SID DACL, and parent chain match the compiled policy. Any mismatch prevents the service from accepting work.
4. The service binary and configuration are protected from user-writable replacement. Updates must preserve the same owner/ACL guarantees and must not introduce an untrusted search path or writable DLL/plugin directory.
5. Uninstall and repair operations are installer-mediated. The ordinary application cannot recursively delete the root or reset its ACL.

### IPC boundary

Use a dedicated named pipe with a **non-default explicit security descriptor**. Microsoft documents that the default named-pipe descriptor grants read access to Everyone and anonymous users, so passing a null security descriptor is forbidden for this service. [Named Pipe Security and Access Rights](https://learn.microsoft.com/en-us/windows/win32/ipc/named-pipe-security-and-access-rights).

The pipe may admit the intended interactive application identity to a narrow request endpoint, but pipe access is not proof that the caller is the genuine application: another process under the same user can share that user SID. Therefore:

- Keep the service protocol bounded, versioned, nonce/request-ID correlated, and allow-listed. No arbitrary command, arbitrary path, shell, or generic file operation is permitted.
- Do not expose a method that returns plaintext staging paths or opens arbitrary staging files for the caller.
- The service owns archive validation, private plaintext staging, and transaction cleanup. It returns only bounded status and non-sensitive result metadata.
- Bind every operation to a short-lived service-created session and reject stale/replayed requests. Correlation values are not treated as authorization secrets.
- The service must independently validate the selected source and destination authority. A client-supplied path string is descriptive input only, never a capability.
- Design and test client impersonation/token checks and pipe ACLs. Do not assume a user-SID ACL distinguishes the genuine app from hostile same-user peers.

### Required native proof before implementation acceptance

The next implementation probe must install and start the test service on the Windows CI runner using an isolated, uniquely named service and temporary root. It must then launch an ordinary same-user peer and prove all of the following are denied: reading a known marker, enumerating the root, opening files for write/delete, changing DACL/owner, creating children, renaming/replacing/deleting the root, and modifying its parent. The service must successfully create/read/delete its own marker. Tests must also verify the service token's account and restricted service SID, service-object permissions, explicit pipe DACL, rejection of unauthorized/malformed/replayed IPC, and fail-closed behavior when the root or service security descriptor is altered.

The probe must clean up the service and root through an elevated test harness even when assertions fail. It must use unique resource names, bounded waits, and robust cleanup. CI must not leave a persistent service or root behind. Test both a standard interactive user context and the CI runner's actual account characteristics; do not infer production installer behavior from a test-only service executable.

### Explicit unresolved risks and stop conditions

- A Windows service adds an elevated installation step and a machine-level component. This is a real product tradeoff and must be explained to users; it is not a hidden dependency or a cloud cost.
- LocalService + restricted service SID is a candidate, not yet proven to create the exact access-check behavior required by the proposed directory DACL. Validate actual token and ACL semantics before relying on it.
- A service can become a confused deputy. It must not accept arbitrary paths, arbitrary file handles, or broad filesystem requests from the same-user client.
- A user with local administrator rights can ultimately control the machine and is outside the ordinary same-user peer guarantee. Document this threat-model boundary clearly.
- If a least-privilege service cannot securely perform the required operations, stop and reassess. Do not silently elevate to LocalSystem or weaken ACLs to make tests pass.
- This architecture does not solve macOS or Linux isolation. Their platform-specific gates remain unchanged.

**Evidence boundary:** #608 records a Windows broker/service architecture candidate and its acceptance tests only. It does not install a service, create a protected directory, establish a restricted service token, implement IPC, or prove same-user denial. Restore remains unavailable.



## 79. Windows Restore broker native proof — staged implementation contract (Batch #609, 2026-12-05)

The #608 service architecture is a candidate, not a security result. Before implementing the broker as a product component, build a disposable, test-only native proof in stages. Each stage must have a separate test result and must fail closed. A green aggregate workflow must not hide a skipped or unsupported Windows security test.

### Stage A — disposable service lifecycle and identity

- Use a uniquely generated service name and private test root for every run. Refuse to overwrite, reconfigure, stop, or delete a service that was not created by the current test invocation.
- Create the test service using the intended LocalService account and configure the service-specific SID in restricted mode. Query the installed configuration back; do not infer success from a successful configuration API return alone.
- The service reports a bounded, non-secret identity record over a test-only control channel: actual token user SID, presence and attributes of its own service SID, restricted-token status, and effective service account. The parent independently validates the values against the service configuration and expected account.
- Verify service-object permissions separately. The ordinary interactive user must not be able to change the executable path, account, service DACL, SID mode, or start/stop configuration in a way that weakens the test boundary.
- Bound service start, stop, and process-exit waits. A timeout is a test failure, not permission to leave a service running.

### Stage B — protected root and parent chain

- The elevated test harness creates a fresh fixed parent/root pair, applies explicit owner and protected DACLs, and grants staging access only to the exact service SID plus SYSTEM recovery access.
- The service independently checks its token and the owner/DACL of the root and every relevant parent before accepting a test operation. Any unexpected owner, inherited ACE, broad principal, reparse point, or parent permission fails closed.
- The service creates, reads, and removes a random marker using its own identity. The parent must not receive a staging path or an unrestricted file handle as a side effect of the test protocol.
- The ordinary same-user peer separately attempts marker read, directory enumeration, file write/delete, WRITE_DAC, WRITE_OWNER, child creation, root rename/replacement/deletion, and parent modification. Each expected denial must be the exact access-denied result; not-found and unrelated errors do not count as proof.
- Include a positive-control directory intentionally accessible to the peer. The same operations against that control must succeed where expected, demonstrating that the peer test is capable of detecting access rather than merely running under an unusable account.

### Stage C — named-pipe and request authorization

- Create the pipe with an explicit security descriptor. Never use a null/default descriptor. Record and inspect the effective descriptor in the test.
- Verify the intended client can connect while an unrelated local account is denied. Then test a hostile process running as the same interactive user; a user-SID pipe ACE alone is not a sufficient identity distinction.
- Exercise malformed lengths, unsupported versions, unknown operations, duplicate request IDs, stale session identifiers, replayed requests, disconnect during a request, and bounded-output behavior.
- The only accepted operations are fixed test actions. There is no generic path open, arbitrary file operation, shell execution, command forwarding, or disclosure of the protected root.
- Treat a nonce or correlation identifier as replay/correlation data, never as authentication by itself. The service must validate the caller token and bind each request to a short-lived service-created session.

### Stage D — tamper and cleanup proof

- Independently alter a disposable root DACL, owner, parent permissions, service configuration, and pipe descriptor in controlled subtests. The service must refuse work when any security invariant is broken.
- Cleanup must run from an elevated harness path that remains available after a failed assertion. Stop the service, wait for process exit, remove only the service created by this test, then remove its private root. Record cleanup failures as failures and never silently continue with stale resources.
- Use unique names, bounded waits, and a final resource audit. CI must not leave a service, pipe, process, directory, or marker behind, including on test panic or timeout.
- Run the ordinary-peer checks under a standard interactive user where feasible and document the actual GitHub runner account/token characteristics. Do not claim that a privileged CI account is equivalent to a standard-user production installation without evidence.

### Acceptance and stop conditions

The stages are cumulative: Stage A does not prove filesystem isolation; Stage B does not prove IPC authorization; Stage C does not prove tamper resistance; and a successful test-only service does not validate a signed production installer or update/uninstall flow. Any skipped native stage is an incomplete proof. Do not weaken an assertion, broaden the DACL, switch to LocalSystem, or treat administrator control as ordinary same-user access to obtain a green result. If the LocalService restricted service SID cannot satisfy the tests, stop and reassess the architecture.

**Evidence boundary:** This section is an executable test contract only. No service, service SID, protected root, pipe, installer, or production Restore path is implemented by #609. Restore remains unavailable until the native proof and later production packaging/integration gates pass.


## 80. Disposable Windows service identity proof — implementation (Batch #610, 2026-12-05)

Batch #610 adds `tools/restore-windows-service-probe/service_probe.cpp`, a Windows-only native test executable that serves as both the parent harness and a temporary service binary. The Windows CI job compiles it with the hosted Visual C++ x64 toolchain and runs it. Missing compiler components or service-creation permissions are hard failures; the native proof is not silently skipped.

The harness creates a unique service name and report directory, registers the executable under `NT AUTHORITY\\LocalService`, configures `SERVICE_SID_TYPE_RESTRICTED`, and reads that setting back through the Service Control Manager. It resolves the expected `NT SERVICE\\<service-name>` SID, applies a protected report-directory DACL granting access to that service SID plus SYSTEM and Administrators, then starts the service. The service inspects its own process token and writes its user SID, group SIDs, and restricted SIDs to the temporary report. The parent requires user SID `S-1-5-19`, the expected service SID in token groups, and the same service SID in the restricted SID list. Startup/report and stop waits are bounded; teardown stops and deletes only the unique service created by this invocation and removes its report artifacts.

**What a successful Stage A run would establish:** the chosen account and restricted service SID configuration can produce the expected runtime token on the tested Windows CI runner. It does not prove service-object permissions, staging-root confidentiality/integrity, same-user denial, pipe authorization, tamper detection, installer behavior, or production service lifecycle. The report directory is test plumbing, not Restore staging. Stages B–D remain mandatory and Restore remains unavailable.


## 81. Protected Windows Restore staging-root proof — implementation (Batch #612, 2026-12-05)

Batch #612 extends the disposable native Windows service fixture from Stage A into a first executable Stage B filesystem proof. It creates a unique parent/root pair beneath ProgramData with explicit security descriptors supplied at directory creation, avoiding an intentionally broad inherited DACL window. Both directories are owned by the LocalService account SID (S-1-5-19), because Windows service SIDs are group identities and cannot be assigned as filesystem owners. Their protected DACLs explicitly grant full access to the exact restricted service SID. The parent allows Authenticated Users read/traverse only; the staging root grants full access to the service SID, SYSTEM, and Administrators recovery, and excludes Everyone, Authenticated Users, and BUILTIN Users allow ACEs.

The service receives the test root, creates and reads a marker under its actual LocalService restricted token, waits while the parent harness runs the hostile-peer checks, then deletes the marker itself before stopping. The harness launches a separate peer process derived from its own token: the user SID is unchanged, the Administrators group is disabled, and all privileges are removed. The peer must successfully read an ordinary user-readable positive control and traverse the parent, then receive exact `ERROR_ACCESS_DENIED` for marker read/write/delete, root enumeration, child creation, DACL/owner changes, root rename, parent child creation/rename, and creation under ProgramData. After the service removes the marker and stops, the peer must also be denied deletion of the empty staging root.

**Evidence boundary:** A passing Stage B run would establish the tested ACL/owner and same-user restricted-token behavior on the hosted Windows runner. The peer is a separate process but its token is a constrained derivative of the runner identity, not a separately provisioned standard-user account. Administrators and SYSTEM retain recovery access and local administrators remain outside the same-user threat boundary. The test service receives the root as a command-line fixture argument; this is not a production IPC design. Stage B does not prove service-object DACLs, named-pipe authorization, tamper response, installer/update behavior, or production Restore. Stages C–D remain mandatory and Restore remains unavailable.


## 82. Stage B verification and Stage C named-pipe boundary (2026-12-05; Run #640)

The disposable Windows Stage A/B proof is now green on the hosted CI runner. The final Windows log reports the LocalService restricted service SID, protected app-owned staging, a disposable non-administrator standard-user peer positive control, and the protected filesystem denial checks. Run #640 passed Windows, Linux, macOS, and Gitleaks.

The final peer is a separately provisioned local standard-user account, verified as a member of BUILTIN Users and not BUILTIN Administrators. It is not a hostile process running under the exact same interactive user SID as the desktop application. Therefore, this result proves the tested standard-user account is denied access to the app-owned protected staging parent/root on the hosted Windows runner; it does not prove same-account hostile-process isolation.

The machine-wide ProgramData directory is not the security boundary. The hosted runner allows the standard-user peer to create a child directly under that global directory. The test no longer asserts otherwise. It continues to verify that the application-owned parent and staging root have the required owner, protected DACL, and denial behavior. This is a correction to an environment-dependent test assumption, not removal of the app-owned staging checks.

### Stage C — explicit named-pipe security and bounded request protocol

The next native proof must create the named pipe from the LocalService service process with an explicit security descriptor. A null/default descriptor is forbidden. The proof must inspect the effective descriptor and test:

- The explicitly intended client can connect.
- An unrelated local account is denied by the pipe DACL.
- A second process running under the same user SID can also connect if the DACL grants that SID. This is an expected limitation, not a successful authentication test: a user-SID ACL cannot distinguish the genuine application from a hostile same-account process.
- The service obtains and validates the impersonated client token and checks the expected user identity, while documentation makes clear that same-SID impersonation does not authenticate a particular executable.
- The wire protocol is fixed-size or strictly length-bounded, versioned, deny-by-default, and request-ID/session correlated. Unknown operations, unsupported versions, malformed/oversized messages, duplicate IDs, stale sessions, and replayed requests must fail closed.
- Only harmless, fixed test operations are accepted. No arbitrary command, shell, arbitrary path, generic file access, caller-selected staging operation, or plaintext staging-path disclosure is permitted.
- Disconnects, partial messages, output bounds, and service shutdown are handled within finite deadlines.

Correlation IDs and service-issued nonces prevent accidental cross-session/replay confusion but are not authentication secrets. If the product requires protection against a hostile process running as the same user, a user-SID pipe ACL and nonce exchange are insufficient on their own; a stronger executable/capability or brokered-handle design must be independently justified and tested. Do not claim same-user process isolation from this stage.

Stage C remains a test-only proof. It does not establish a signed installer, service-object configuration protection, complete tamper response, or production Restore. Stage D tamper/cleanup proof and all platform-specific gates remain mandatory. Restore remains unavailable.


## 83. Bounded Restore broker protocol core — implementation (Batch #642, 2026-12-05)

Batch #642 adds `tools/restore-broker-protocol`, a dependency-free Rust crate for strict request framing and per-connection request sequencing. The wire header is fixed at 36 bytes: magic, protocol version, operation, payload length, request ID, session ID, and service-issued nonce. Payloads are capped at 64 bytes; the only accepted operations are zero-payload test ping and status probes. The parser rejects unsupported versions, unknown operations, unexpected payloads, truncated headers, oversized frames, trailing bytes, zero identifiers, wrong session values, and non-increasing request IDs. Tests also verify that a rejected frame does not consume the next valid request ID.

This crate has no I/O and does not expose filesystem, process, shell, Restore, or arbitrary-path operations. Session IDs/nonces are correlation values only; they are not authentication secrets and do not prove which executable connected. It is not yet wired to a Windows named pipe and does not authenticate a client or protect a pipe DACL. Explicit pipe security, impersonated-token validation, unrelated-account denial, same-SID limitation tests, and bounded native I/O remain unimplemented Stage C gates. Restore remains unavailable.

## 84. Stage C unrelated-account named-pipe denial — native proof (Batch #651, 2026-12-06)

The Windows-only disposable service harness now creates two independent local standard-user accounts. It verifies each account belongs to BUILTIN Users and is not a member of BUILTIN Administrators, and proves the no-CRT control executable starts under both accounts. The second account is not added to the pipe DACL.

Before the intended client connects, the second account attempts to open the service's uniquely named pipe. The client first verifies its actual token user SID and waits for the service's already-reported listening endpoint. The pipe open must fail with exactly ERROR_ACCESS_DENIED; a successful open, timeout, missing pipe, or any other error fails the test. The intended account then performs the existing positive control: it connects, sends the fixed 36-byte version-1 ping frame, passes the service's impersonated-token SID check, and verifies the fixed PONG response. The server DACL remains protected and is inspected for exactly the intended allow principals: LocalSystem, the restricted service SID, and the intended test-client SID.

The proof therefore covers a positive intended-client connection and a negative connection attempt from a distinct local standard-user SID on the hosted Windows runner. It does not prove all possible unrelated-account configurations, and it does not distinguish the intended application executable from another process running under the same permitted user SID. The SID and protocol correlation values are not authentication secrets.

Both disposable accounts, the service, pipe, report, progress files, and protected staging directories remain test-only and are cleaned up by the harness. No Restore operation, arbitrary path, file API, shell command, or production broker is exposed. Stage C malformed-frame/disconnect coverage, same-SID limitation testing, Stage D tamper/cleanup proof, service-object permissions, installer protection, signing, and production integration remain outstanding. Restore remains unavailable.

## 85. Stage C malformed-frame and disconnect recovery — native proof (Batch #652, 2026-12-06)

The disposable Windows named-pipe service now handles a bounded sequence of three intended-SID sessions after the unrelated-account DACL denial. First, the intended standard-user client writes an 8-byte prefix of the expected 36-byte frame and closes the pipe. The server must observe the broken/disconnected client, record `pipe=partial-disconnect-rejected`, disconnect its instance, and return to listening. Second, the client sends a complete 36-byte frame with an invalid magic value. The server must record `pipe=malformed-frame-rejected`, disconnect, and listen again. Third, the same intended client sends the valid version-1 ping, passes impersonated-token SID validation, and receives the fixed PONG response after the server flushes it.

The harness waits for each explicit service-side rejection marker before launching the next case, so a child that merely exits successfully cannot count as proof of server handling. The server has bounded connection and read deadlines and fails closed if a negative case is not recognized or a valid request does not follow. This remains test-only protocol robustness evidence; the same permitted user SID is intentionally reused for these protocol cases, so the proof does not authenticate an executable or protect against a hostile same-SID process. No Restore operation or arbitrary command/path/file API is exposed.


## 2026-12-06 — Batch #667: same-SID named-pipe limitation demonstrated

The Windows disposable-service harness now runs two valid fixed-ping sessions under the same permitted standard-user SID but in separate processes. The first is the intended client. The second is explicitly launched as a hostile same-SID process. Both must receive PONG, and the harness verifies the second process's own progress file records both its distinct-process entry and successful PONG receipt.

This is an intentional negative security result. Impersonated-token SID validation proves which user account connected; it does not identify or authenticate the executable. A DACL ACE for that user SID has the same limitation. The unrelated-account denial remains a separate positive control and is not generalized to same-SID processes. The probe still accepts only a fixed harmless ping and exposes no Restore operation or arbitrary file/path/command API. Production Restore remains unavailable until a separately protected broker/identity boundary and all remaining native and packaging gates are proven.


## 86. Disposable Windows probe teardown verification (Batch #669, 2026-12-06)

The successful native Windows probe path now explicitly finalizes its disposable resources before printing PASS. It stops the test service if needed, deletes the SCM service, closes its handles, and polls SCM until the service can no longer be opened. It deletes both temporary standard-user accounts and verifies that NetUserGetInfo reports NERR_UserNotFound. Finally, it removes and verifies the staging paths, peer fixture, all client progress files, service report, and report directory. The existing destructor remains a best-effort fallback for exceptional paths.

This is a hosted CI harness lifecycle check, not production Restore cleanup, recovery after runner termination, or proof that production state can be safely recovered. Production Restore remains unavailable.


## 87. Exhaustive disposable probe cleanup on failure (Batch #670, 2026-12-06)

The probe now preserves the first pipe-client progress file as a separate resource instead of overwriting its path when the later peer progress file is created. Its explicit finalizer attempts each cleanup operation independently and aggregates failures, allowing later resources to be cleaned even when an earlier removal fails. The RunTest wrapper invokes this finalizer after setup or test exceptions as well as on the successful path. The destructor remains a best-effort fallback.

This is limited to the disposable hosted-Windows test harness. It does not prove cleanup after CI runner termination, production Restore rollback, or production crash recovery. Production Restore remains unavailable.


## 88. Refuse startup while a restore transaction owns the workspace lock (Batch #765, 2026-12-08)

Application setup previously called `cleanup_abandoned` but ignored its `false` result when another process already held the restore-workspace lock. That result means cleanup was skipped because a restore transaction may still be active; continuing setup could then open SQLite while the other process is modifying the live database.

A new `prepare_startup` gate converts this busy-lock result into a stable startup error. Application setup invokes it after the persistent recovery-marker check and before opening the conversation database. The independent-process regression now verifies that a child holding the real OS lock causes startup preparation to fail without deleting its workspace. After the child is forcibly terminated and the OS releases the lock, startup preparation succeeds and removes the abandoned workspace.

**Evidence boundary:** This prevents a newly starting instance from proceeding while the restore lock is already held. It does not hold a lifetime lock after startup completes, prevent a restore from starting after another instance has finished startup, or establish general cross-process SQLite coordination. Restore remains unavailable to users pending the separate platform and physical-device gates.


## 89. Lifetime application-instance exclusion (Batch #766, 2026-12-08)

Batch #765 made startup fail when it observed an already-held restore-workspace transaction lock. That check released the lock immediately, however, so it could not prevent another instance from starting after the check completed.

A separate `.midsunday-instance.lock` now provides lifetime single-instance exclusion. Tauri setup acquires this OS-level exclusive lock before checking the persistent recovery marker, running abandoned-workspace cleanup, or opening SQLite. The file handle is retained in Tauri-managed state, so it remains held until the application state is dropped. A second process that attempts the same startup lock receives a stable refusal message. The restore-workspace transaction lock remains a distinct file and remains available to restore operations in the already-running application.

Tests prove the second independent process cannot acquire the instance lock while the first holds it, that the instance and restore lock domains can be held together, and that Unix symlink and Windows reparse-point instance-lock paths are rejected without modifying their targets.

**Evidence boundary:** This establishes cooperative single-instance exclusion for midSunday processes using this lock protocol. It does not defend against arbitrary same-user programs that bypass application startup or provide general external SQLite-client coordination.


## 15. Restore Worker response-boundary regression coverage (Batch #1173)

The process-transport integration suite now launches deterministic child-process fixtures that consume a valid request and then emit either malformed protocol output or output larger than the protocol message limit. The parent transport must reject malformed output as a protocol error and reject oversized output as MessageTooLarge. The oversized fixture verifies that output draining remains bounded rather than retaining unbounded child output. These tests exercise the transport boundary only; they do not enable Restore or establish sandbox isolation. Workflow #1173 passed Windows, Linux, macOS, and the repository secret scan.


## 16. Restore Worker bounded output error handling (Batch #1175)

The bounded child-output reader retries transient `Interrupted` reads but propagates other I/O errors. A regression test supplies a partial prefix followed by a non-interrupted read error and verifies the error is returned rather than treating the prefix as a complete response. This protects the transport from accepting truncated output as if EOF had been reached. This is a reader-level test; it does not establish physical pipe failure behaviour, enable Restore, or prove OS sandbox isolation.

## 90. Explicit broker-to-worker protocol exchange bridge (Batch #1210, 2026-12-17)

The broker's fixed-frame protocol and the worker's bounded JSON protocol are separate contracts with different correlation fields. A private, single-exchange adapter now makes the supported boundary explicit: it accepts only a valid broker ping, creates a fresh worker ping with independent worker request/nonce values, retains the mapping for that exchange, validates the worker response against the exact worker request, and only then creates the broker response using the original broker request/session/nonce values. The exchange object is consumed on completion so the mapping cannot be reused accidentally.

Broker status requests are deliberately rejected by the adapter because the worker protocol currently has no equivalent status operation. No status semantics are fabricated. This is a protocol translation primitive only; it does not connect an IPC endpoint, authenticate either peer, launch the worker, or grant Restore authority. Restore remains unavailable pending the separately documented native transport, identity, isolation, transaction, crash-recovery, and physical-device gates.


## 91. Fresh Restore broker session correlation values (2026-12-17)

The test-only broker protocol now provides OS-random session construction for the future transport boundary. `Session::new_random` and `SessionStream::new_random` obtain a nonzero 64-bit session ID and nonzero 64-bit nonce from the OS-backed random generator. Generation retries are bounded to eight attempts; unavailable randomness or repeated reserved-zero output fails closed. Deterministic tests exercise retry success, retry exhaustion, and entropy-source failure. Read-only accessors expose the values needed for a future transport handshake without allowing callers to mutate the active session.

The deterministic constructor remains available for tests and for a future service that has already established session values through its handshake. The random values are correlation/freshness fields only: they do not authenticate a peer, grant access, or replace an authenticated and protected IPC handshake. The broker still has no I/O, IPC endpoint, process launch, or Restore authority, and Restore remains unavailable.


## 92. Require session-accepted requests at the broker bridge boundary (2026-12-17)

`Session::accept` and `SessionStream::push` now return an opaque, non-cloneable `AcceptedRequest` with private request fields. `WorkerBridgeExchange::begin` consumes this value rather than accepting a plain `Request`, preventing ordinary callers from bypassing session ID/nonce matching and monotonic request sequencing or reusing one accepted value for multiple exchanges. This is an in-process type-level guard only; it does not authenticate a peer or replace future native broker identity and isolation controls. The crate remains test-only with no I/O, IPC, process launch, or Restore authority. Restore remains unavailable.


## 93. Carry accepted broker requests through response construction (2026-12-17)

The broker's public response-construction API now requires an opaque `AcceptedRequest`, rather than an arbitrary decoded `Request`. The worker bridge retains that accepted value for the full exchange and uses it to construct the broker response only after validating the worker response against the independent worker request. The plain-request constructor is private to the crate for protocol fixture generation and internal validation. This extends the session-acceptance boundary across request handling and response creation; it remains an in-process API guard, not peer authentication, IPC isolation, or Restore authority. Restore remains unavailable.


## 94. Consume accepted broker requests when constructing responses (2026-12-17)

The public `Response::for_accepted_request` constructor now consumes the opaque `AcceptedRequest` instead of borrowing it. Since the accepted value is non-cloneable, this prevents the same accepted-request capability from being reused to mint multiple broker responses through the public constructor. The worker bridge likewise transfers the accepted value into response creation after validating the worker-side response. A compile-fail doctest checks that a second construction attempt cannot reuse the moved capability.

**Evidence boundary:** This is a one-shot in-process response-construction guard only. It does not prevent a caller from cloning or retransmitting an already-created response, establish transport-level exactly-once delivery, authenticate peers, or provide IPC isolation. The broker remains a test-only protocol contract with no I/O, process launch, or Restore authority.


## 95. Bind broker response streams to session-accepted requests (2026-12-17)

The public `ResponseStream::new` constructor now consumes an opaque `AcceptedRequest` rather than accepting any decoded `Request`. The response receiver therefore cannot be created through the public API until the request has passed session ID/nonce and monotonic sequence validation. Consuming the capability also prevents the same accepted value from being reused to create multiple response receivers or to construct a separate response. A compile-fail doctest verifies the one-use ownership boundary.

**Evidence boundary:** This is an in-process protocol API guard. It does not authenticate the sender, bind a future IPC connection to the receiver, enforce transport routing, or prevent retransmission of an already-created response. The broker remains test-only with no I/O, process launch, or Restore authority.


## 96. Separate inbound acceptance from outbound response tracking (2026-12-17)

The broker protocol now models the two directions of a request/response exchange with distinct non-cloneable capabilities. `AcceptedRequest` is produced by the receiving `Session`/`SessionStream` after validating an inbound frame and remains the required input to the worker bridge and public response construction. `OutstandingRequest` is produced by a separate `OutgoingSession` after registering a locally sent request; `ResponseStream` consumes this capability when binding its one-response receiver. Shared validation keeps version, operation shape, session/nonce, and monotonic request-ID rules consistent across both directions.

This prevents the client-side response receiver from depending on a token whose meaning is server-side request acceptance. The distinction is an in-process API invariant only; it does not authenticate peers, perform transport I/O, or enable Restore. The broker remains a test-only protocol contract.


## 97. Verify broker-to-worker bridge across both wire formats (2026-12-17)

Added process-independent integration coverage that exercises the broker and worker codecs on the same exchange. A broker Ping is encoded and accepted by its session, mapped to a separately correlated worker Ping, encoded and decoded through the worker JSON protocol, answered with a worker Pong, decoded and validated by the bridge, and translated into a broker Pong that is encoded/decoded again. Assertions verify the original broker request/session/nonce correlation survives the complete round trip.

Negative integration cases reject a wrong worker nonce, a worker failure result, malformed worker JSON, and a cross-session broker request before bridge creation. This closes a gap between previously separate codec and typed-bridge tests. It remains process-independent: no worker executable, IPC endpoint, peer authentication, or Restore operation is introduced.


## 98. Separate broker protocol from worker process orchestration (2026-12-17)

The broker protocol crate now contains only broker framing, session validation, and response correlation. Broker-to-worker protocol translation has moved into the separate `restore-worker-bridge` crate, which depends on both protocol contracts and owns the call to the bounded Restore Worker process transport. Its execution entry points accept only a non-cloneable `AcceptedRequest`, reject unsupported broker status before process launch, propagate worker spawn/timeout/cancellation failures, validate the worker response, and then construct the broker response using the original accepted correlation values.

Process-level integration tests use a test-only executable that calls the exact same `run_worker_stdio` implementation as the production Restore Worker binary. They verify successful bridge execution, unsupported-operation rejection before launch, spawn failure propagation, timeout propagation, and pre-cancellation. The broker protocol crate itself remains free of worker dependencies and process I/O.

**Evidence boundary:** This is a local child-process bridge for the existing harmless Ping contract. It does not implement a broker IPC endpoint, peer authentication, OS-level isolation, backup/restore data handling, or production Restore authority. Restore remains unavailable.


## 99. Exercise active worker cancellation and the production stdio handler (2026-12-17)

The bridge integration suite now cancels a non-responsive worker after its child process is already running. The exchange must return the explicit Cancelled transport result and finish within the bounded process-cleanup window; pre-cancellation remains separately covered. This verifies the bridge propagates a live cancellation request through the existing process-group supervision path rather than only rejecting an already-cancelled token.

The production worker's one-request stdin/stdout handler is now expressed as a shared generic reader/writer implementation. The actual worker executable and bridge fixture call the same handler. Direct tests cover a valid request padded to the exact message-size limit, malformed/oversized/concatenated request rejection without any protocol output, and the distinct Shutdown result. The handler validates the complete input and encodes the complete response before writing.

**Evidence boundary:** These are process and handler regression tests for the harmless Ping/Shutdown protocol. They do not prove every OS-level descendant containment case, peer authentication, broker IPC, sandboxing, Restore transaction safety, crash recovery, installer protection, or physical-device behaviour. Restore remains unavailable.


## 100. Production broker trust bootstrap architecture (2026-12-23)

This section starts from the audited implementation through Windows Restore security probe #251. It does not restart or replace the earlier token, DACL, process-identity, worker-containment, or named-pipe experiments.

### Existing components to reuse

The broker protocol crate already provides bounded incremental framing, fixed operation and payload limits, per-session monotonic request IDs, replay/cross-session rejection, terminal EOF handling, and correlated one-response handling. Its accepted/outstanding request types are non-cloneable in-process capabilities. The separate worker bridge maps only a validated broker Ping to the worker Ping and rejects unsupported operations. Neither crate performs named-pipe I/O or authenticates an operating-system peer.

The Windows named-pipe probe already proves a valuable process-object check. Its disposable harness creates the intended client suspended, duplicates a handle to that exact process object into the LocalService service process, and publishes the remote handle value through a test report file. The service reads the pipe-reported client PID/session, impersonates the client, checks its user SID and token session, opens the process named by the pipe PID, and compares that process object with the pre-registered handle using CompareObjectHandles. A hostile child with the same user SID and logon SID is rejected because it is a different process object.

That proof must be reused, not recreated. Its bootstrap is nevertheless test-only: an elevated harness pre-registers the trusted process handle through a report file. The report file, numeric remote handle, and harness authority are not a production trust mechanism. The probe's named-pipe server is also the disposable LocalService service, not the production LocalSystem broker.

### Proposed production connection direction

Use a service-initiated connection to a pipe owned by the LocalSystem broker:

1. The installed LocalSystem broker creates the single-instance, local-only named pipe. It uses a protected explicit DACL, grants access only to LocalSystem and the exact Restore service SID, sets PIPE_REJECT_REMOTE_CLIENTS, and fails if another server already owns the pipe name.
2. The restricted LocalService Restore service connects as a client. It does not supply a PID, service name, token handle, executable path, or operation authority as a command-line argument.
3. The broker obtains the pipe client PID and session ID from the pipe APIs, impersonates the connected client immediately, and obtains the thread token under a guaranteed RevertToSelf guard.
4. The broker independently queries the fixed, installation-configured Restore service through SCM. It requires SERVICE_WIN32_OWN_PROCESS, SERVICE_SID_TYPE_RESTRICTED, the expected service state (START_PENDING or RUNNING only during the documented startup hand-off), and a nonzero SCM PID.
5. The broker opens a process handle for the SCM-reported PID and a process handle for the pipe-reported PID, then uses CompareObjectHandles to prove they refer to the same kernel process object. PID equality alone is not authentication. The process-object comparison is the production analogue of the existing probe proof, but the trusted reference comes from SCM rather than a harness-published remote handle.
6. The broker checks the impersonated token's LocalService user SID, expected service SID, and session ID against the pipe session. It independently opens and validates the primary token from the already authenticated SCM process handle, including the existing exact restricting-SID and service-SID requirements. SCM state/PID and process liveness are rechecked across the hand-off; any mismatch or process exit closes the connection and fails closed.

The fixed service name and expected service SID come from protected installation configuration, not from client-supplied message fields. The broker must not accept a different service identity merely because it can present a matching LocalService token.

### Source-token acquisition

The current diagnostic broker receives a source PID and a numeric remote token-handle value on its command line. That is test scaffolding and must not survive into production.

The production candidate is to obtain the primary token from the already authenticated SCM process handle with OpenProcessToken, requesting only TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY. The broker validates the returned token with the existing source-token checks and compares its TokenId with an independently opened query-only process-token snapshot. If Windows does not grant the required access, the broker must stop; it must not fall back to a client-supplied handle value or weaken the token checks. This exact access path still requires a focused Windows proof before adoption.

### Protocol establishment and authorization

Peer authentication must complete before a protocol session is created or any request is accepted. After successful process-object and token checks, the broker and service establish a bounded fixed-format session handshake. The broker creates fresh OS-random nonzero session correlation values using the existing protocol API. These values bind frames to the authenticated connection and prevent accidental cross-session/replay acceptance; they are not credentials and do not replace the OS authentication above.

The existing SessionStream, AcceptedRequest, OutgoingSession, OutstandingRequest, ResponseStream, and worker bridge are the intended protocol building blocks. The transport must preserve their one-connection lifetime, bounded frame size, monotonic request IDs, one-response correlation, and terminal failure behaviour. A malformed frame, timeout, disconnect, identity change, replay, or unexpected trailing data closes the connection and discards its session state.

The initial native transport must expose only the harmless operations already implemented and tested. The worker bridge currently supports Ping only; Status has no worker equivalent. No Restore operation is authorized by the present protocol. A future Restore request must be a separately designed typed operation with a fixed allow-list and explicit authorization checks. There must be no generic command, shell, arbitrary path, caller-selected executable, or caller-selected filesystem operation.

### Resource and worker authority

The broker obtains the source token from the authenticated service process; it does not accept a token handle number from the client. Any later cross-process resource transfer must be an explicit, bounded grant tied to the authenticated connection and exact process object. The broker validates the object type, access rights, ownership, and intended use before acting. Raw paths are not authority: file access should be represented by narrowly scoped broker-opened handles or another independently verified capability. The worker continues to receive only the minimum handles it needs, with no ambient profile access, no arbitrary path authority, and the existing AppContainer, low-integrity, zero-capability, restricting-SID, and kill-on-close Job Object requirements unchanged.

### Broker installation and lifecycle gates

The production broker must be an own-process LocalSystem service with a protected SCM service-object DACL. Its executable, parent directories, configuration, and update mechanism must be writable only by the trusted installer/administrator boundary and LocalSystem. Release packaging must verify the expected publisher/signature and prevent untrusted replacement or reconfiguration. The broker must have a bounded startup, request, worker, cancellation, and shutdown lifecycle; it must close the connection and terminate the contained worker on any authorization or protocol failure.

The broker must not be installed or enabled until the service identity, pipe DACL, process-object comparison, token acquisition, request allow-list, executable/configuration integrity, and recovery behaviour are independently proven. Restore remains unavailable.

### Next implementation slice

The broker-owned pipe proof described here is complete in Windows probe #255–#260. The diagnostic LocalSystem broker creates the protected local pipe; the SCM-created restricted LocalService service connects; and the broker compares the pipe client process object with the SCM-reported service process using CompareObjectHandles. #260 additionally proves that a hostile child inheriting the same LocalService service token can pass the service-SID pipe DACL but is rejected because it is a different process object. The existing separate named-pipe regression remains in place.

The next slice is to connect the existing Rust SessionStream/ResponseStream protocol and WorkerBridgeExchange to this authenticated native pipe. Preserve the existing bounded frame/session/replay/response checks and the harmless Ping-only allow-list. Do not use the worker bridge's generic process-spawning entry point as a substitute for the C++ broker's AppContainer and Job Object launch controls; the constrained worker must still be created suspended, assigned to its kill-on-close Job Object, and resumed only after security validation. No duplicate #240–#251 checks or duplicate standalone pipe tests are required.


## 101. Remove command-line PID and token-handle hand-off from the diagnostic broker (#253–#254, 2026-12-23)

The diagnostic LocalSystem broker no longer accepts a source PID or remote token-handle value on its command line. It now queries the fixed source service through SCM, requires the existing own-process/restricted-service-SID/state checks, and derives the process ID directly from the SCM response. It opens that process with PROCESS_QUERY_LIMITED_INFORMATION only.

The broker first opens the process primary token with TOKEN_QUERY for the independent identity snapshot. It then calls OpenProcessToken on the same SCM-derived process handle with exactly TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY. The existing exact source-token validation is applied, and TokenId must match the independently opened process-token snapshot. SCM is queried again and must still report the same PID; the process must remain active. The LocalService process no longer publishes a token-handle number through the report file, and neither PID nor token-handle value is passed to the broker on its service command line.

#253 failed because the broker's new argument contract landed before the matching service-harness update; the old harness still supplied the removed PID/token-handle arguments. #254 passed after both source changes were present and verified the SCM-derived process/token binding, unchanged source-token restrictions, LocalSystem AppContainer worker proof, kill-on-close Job Object cleanup, and the existing trusted-process/same-logon-hostile named-pipe proof. #252 was a documentation-only README correction and did not test this code change.

The broker-owned pipe proof was added separately in #255–#260. The diagnostic broker now creates its own protected pipe, authenticates the service against SCM's process object with CompareObjectHandles, and rejects a hostile child inheriting the same LocalService service token. The pipe remains a disposable CI proof, not the installed production transport. This work does not resolve the original direct LocalService CreateAppContainerToken Win32 error 5, and Restore remains unavailable.

The strict decimal parser introduced for the old command-line PID and remote-handle arguments is no longer needed because neither value is accepted as a broker argument. Its removal is intentional: the production direction is to derive process identity from SCM and obtain the token from the authenticated process handle, not to harden parsing of an unnecessary handle-transfer interface.

### Next focused slice

Connect the Rust broker protocol and worker-bridge request/response validation to the authenticated broker-owned pipe. Keep native AppContainer process creation, explicit handle policy, Job Object assignment-before-resume, and kill-on-close cleanup in the C++ broker. The worker bridge's generic process-spawning path must not bypass those controls. Start with the harmless Ping contract only; Status remains unsupported by the worker bridge, and no Restore operation is authorized.
