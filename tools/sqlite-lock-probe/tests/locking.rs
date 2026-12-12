use rusqlite::{Connection, Error, ErrorCode};
use std::fs;
use std::io::{BufRead, BufReader, Write};
use std::path::PathBuf;
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};
use std::time::Duration;
use tempfile::tempdir;

const SQLITE_FCNTL_LOCKSTATE: i32 = 1;

fn lock_state(connection: &Connection) -> Option<i32> {
    let mut state = -1_i32;
    let database = unsafe { connection.handle() };
    let result = unsafe {
        rusqlite::ffi::sqlite3_file_control(
            database,
            b"main\0".as_ptr().cast(),
            SQLITE_FCNTL_LOCKSTATE,
            (&mut state as *mut i32).cast(),
        )
    };
    (result == rusqlite::ffi::SQLITE_OK).then_some(state)
}

fn database() -> (tempfile::TempDir, PathBuf) {
    let root = tempdir().expect("temporary directory should be created");
    let path = root.path().join("locking.sqlite3");
    let connection = Connection::open(&path).expect("database should be created");
    let mode: String = connection
        .query_row("PRAGMA journal_mode=DELETE", [], |row| row.get(0))
        .expect("journal mode should be set");
    assert_eq!(mode.to_ascii_lowercase(), "delete");
    connection
        .execute_batch(
            "CREATE TABLE probe (value INTEGER NOT NULL);
             INSERT INTO probe(value) VALUES (1);",
        )
        .expect("probe table should be created");
    drop(connection);
    (root, path)
}

fn database_with_spill_pages() -> (tempfile::TempDir, PathBuf) {
    let (root, path) = database();
    let connection = Connection::open(&path).expect("spill database should open");
    connection
        .execute_batch(
            "CREATE TABLE spill_probe (id INTEGER PRIMARY KEY, payload BLOB NOT NULL);
             WITH RECURSIVE sequence(value) AS (
                 VALUES(1)
                 UNION ALL
                 SELECT value + 1 FROM sequence WHERE value < 128
             )
             INSERT INTO spill_probe(id, payload)
             SELECT value, zeroblob(3500) FROM sequence;",
        )
        .expect("multi-page rollback fixture should be created");
    let page_count: i64 = connection
        .query_row("PRAGMA page_count", [], |row| row.get(0))
        .expect("fixture page count should be readable");
    assert!(page_count >= 128, "fixture must span enough pages to force cache spill");
    drop(connection);
    (root, path)
}
fn rollback_journal_path(database_path: &PathBuf) -> PathBuf {
    let mut journal_path = database_path.as_os_str().to_os_string();
    journal_path.push("-journal");
    PathBuf::from(journal_path)
}

const SQLITE_ROLLBACK_JOURNAL_MAGIC: [u8; 8] =
    [0xd9, 0xd5, 0x05, 0xf9, 0x20, 0xa1, 0x63, 0xd7];

fn rollback_journal_has_valid_header(path: &PathBuf) -> std::io::Result<bool> {
    match fs::read(path) {
        Ok(contents) => Ok(contents.starts_with(&SQLITE_ROLLBACK_JOURNAL_MAGIC)),
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(false),
        Err(error) => Err(error),
    }
}

fn child_executable() -> PathBuf {
    // Cargo's build-script OUT_DIR is not a stable location for the helper:
    // integration-test executables may themselves live below target/debug/build.
    // The normal cargo build --bin output is stable at target/debug/lock-child.
    let package_root = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    let executable = std::env::var_os("MID_SUNDAY_SQLITE_LOCK_CHILD")
        .map(PathBuf::from)
        .unwrap_or_else(|| {
            package_root
                .join("target")
                .join("debug")
                .join(format!("lock-child{}", std::env::consts::EXE_SUFFIX))
        });
    assert!(
        executable.is_file(),
        "built SQLite lock helper is missing at {} (set MID_SUNDAY_SQLITE_LOCK_CHILD to override)",
        executable.display()
    );
    executable
}

struct HeldChild {
    child: Child,
    stdin: ChildStdin,
    stdout: BufReader<ChildStdout>,
}

impl HeldChild {
    fn start(path: &PathBuf, mode: &str) -> Self {
        let mut child = Command::new(child_executable())
            .arg(path)
            .arg(mode)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::inherit())
            .spawn()
            .expect("independent lock-holder process should start");
        let stdin = child.stdin.take().expect("child stdin should be piped");
        let stdout = child.stdout.take().expect("child stdout should be piped");
        let mut held = Self {
            child,
            stdin,
            stdout: BufReader::new(stdout),
        };
        let mut ready = String::new();
        held.stdout
            .read_line(&mut ready)
            .expect("child readiness line should be readable");
        assert!(
            ready.starts_with("READY\t"),
            "child did not establish its requested lock: {ready:?}"
        );
        println!("child lock holder: {}", ready.trim());
        held
    }

    fn finish(&mut self, command: &str, expected: &str) {
        writeln!(self.stdin, "{command}").expect("child command should be sent");
        self.stdin.flush().expect("child command should flush");
        let mut response = String::new();
        self.stdout
            .read_line(&mut response)
            .expect("child response should be readable");
        assert_eq!(response.trim(), expected);
        let status = self.child.wait().expect("child should exit");
        assert!(status.success(), "child command should exit successfully");
    }

    fn begin_commit_wait(&mut self) {
        writeln!(self.stdin, "COMMIT_WAIT").expect("commit command should be sent");
        self.stdin.flush().expect("commit command should flush");
        let mut response = String::new();
        self.stdout.read_line(&mut response).expect("commit-start signal should be readable");
        assert_eq!(response.trim(), "COMMITTING");
        response.clear();
        self.stdout.read_line(&mut response).expect("SQLite busy-handler signal should be readable");
        assert_eq!(response.trim(), "PENDING");
    }

    fn finish_waiting_commit(&mut self) {
        let mut response = String::new();
        self.stdout.read_line(&mut response).expect("commit completion should be readable");
        assert_eq!(response.trim(), "COMMITTED");
        let status = self.child.wait().expect("pending writer should exit");
        assert!(status.success(), "pending writer commit should succeed after readers release");
    }

    fn release(&mut self) {
        self.finish("RELEASE", "RELEASED");
    }

    fn rollback(&mut self) {
        self.finish("ROLLBACK", "ROLLED_BACK");
    }

    fn close_connection(&mut self) {
        self.finish("CLOSE", "CLOSED");
    }

    fn terminate(&mut self) {
        self.child.kill().expect("lock holder should be terminated");
        let status = self.child.wait().expect("terminated child should be reaped");
        assert!(!status.success(), "forced termination must not look like normal release");
    }
}

impl Drop for HeldChild {
    fn drop(&mut self) {
        if self.child.try_wait().ok().flatten().is_none() {
            let _ = self.child.kill();
            let _ = self.child.wait();
        }
    }
}

fn open_connection(path: &PathBuf) -> Connection {
    let connection = Connection::open(path).expect("database connection should open");
    connection
        .busy_timeout(Duration::ZERO)
        .expect("zero busy timeout should be configured");
    // The database() fixture establishes DELETE mode before any child starts.
    // Do not issue PRAGMA journal_mode here: even a read-only pragma can try to
    // coordinate with a writer and would obscure the lock behaviour under test.
    connection
}

fn assert_busy(error: Error, context: &str) {
    assert_eq!(
        error.sqlite_error_code(),
        Some(ErrorCode::DatabaseBusy),
        "{context}: expected SQLITE_BUSY, got {error:?}"
    );
}

fn assert_integrity(connection: &Connection) {
    let result: String = connection
        .query_row("PRAGMA integrity_check", [], |row| row.get(0))
        .expect("integrity_check should execute");
    assert_eq!(result, "ok");
}

#[test]
fn independent_processes_can_hold_shared_locks_together() {
    let (_root, path) = database();
    let mut reader_process = HeldChild::start(&path, "shared");
    let connection = open_connection(&path);
    connection
        .execute_batch("BEGIN DEFERRED;")
        .expect("reader transaction should begin");
    let count: i64 = connection
        .query_row("SELECT count(*) FROM probe", [], |row| row.get(0))
        .expect("second process should acquire a shared read lock");
    assert_eq!(count, 1);
    // Keep the read transaction open while sampling; query_row alone finalizes
    // its statement and may release SHARED before SQLITE_FCNTL_LOCKSTATE runs.
    if let Some(state) = lock_state(&connection) {
        assert_eq!(state, 1, "SQLite diagnostic should report SHARED");
    } else {
        println!("SQLITE_FCNTL_LOCKSTATE unavailable for SHARED diagnostic");
    }
    reader_process.release();
}

#[test]
fn reserved_writer_allows_readers_but_excludes_a_second_writer() {
    let (_root, path) = database();
    let mut writer_process = HeldChild::start(&path, "reserved");
    let connection = open_connection(&path);
    let count: i64 = connection
        .query_row("SELECT count(*) FROM probe", [], |row| row.get(0))
        .expect("reader should coexist with a RESERVED writer");
    assert_eq!(count, 1);

    let error = connection
        .execute_batch("BEGIN IMMEDIATE;")
        .expect_err("second process must not acquire RESERVED");
    assert_busy(error, "second writer reservation");
    writer_process.release();

    connection
        .execute_batch("BEGIN IMMEDIATE; ROLLBACK;")
        .expect("writer reservation should be available after release");
    assert_integrity(&connection);
}

#[test]
fn exclusive_writer_excludes_readers_until_release() {
    let (_root, path) = database();
    let mut writer_process = HeldChild::start(&path, "exclusive");
    let connection = open_connection(&path);
    let error = connection
        .query_row("SELECT count(*) FROM probe", [], |row| row.get::<_, i64>(0))
        .expect_err("EXCLUSIVE writer must exclude another process reader");
    assert_busy(error, "reader during EXCLUSIVE");
    writer_process.release();

    let count: i64 = connection
        .query_row("SELECT count(*) FROM probe", [], |row| row.get(0))
        .expect("reader should proceed after EXCLUSIVE release");
    assert_eq!(count, 1);
    assert_integrity(&connection);
}

#[test]
fn read_to_write_upgrade_reports_busy_when_another_process_is_reserved() {
    let (_root, path) = database();
    let mut writer_process = HeldChild::start(&path, "reserved");
    let connection = open_connection(&path);
    let _: i64 = connection
        .query_row("SELECT count(*) FROM probe", [], |row| row.get(0))
        .expect("reader should acquire SHARED alongside RESERVED");
    let error = connection
        .execute("INSERT INTO probe(value) VALUES (2)", [])
        .expect_err("reader-to-writer upgrade must not bypass RESERVED");
    assert_busy(error, "read-to-write upgrade");
    writer_process.release();
    assert_integrity(&connection);
}

#[test]
fn process_termination_releases_shared_reserved_and_exclusive_locks() {
    for mode in ["shared", "reserved", "exclusive"] {
        let (_root, path) = database();
        let mut lock_holder = HeldChild::start(&path, mode);
        let before_termination = open_connection(&path);

        match mode {
            "shared" => assert_busy(
                before_termination
                    .execute_batch("BEGIN EXCLUSIVE;")
                    .expect_err("live SHARED reader must exclude an EXCLUSIVE writer"),
                "exclusive writer before SHARED-holder termination",
            ),
            "reserved" => assert_busy(
                before_termination
                    .execute_batch("BEGIN IMMEDIATE;")
                    .expect_err("live RESERVED writer must exclude a second writer"),
                "second writer before RESERVED-holder termination",
            ),
            "exclusive" => assert_busy(
                before_termination
                    .query_row("SELECT count(*) FROM probe", [], |row| row.get::<_, i64>(0))
                    .expect_err("live EXCLUSIVE writer must exclude readers"),
                "reader before EXCLUSIVE-holder termination",
            ),
            _ => unreachable!("test modes are fixed"),
        }

        lock_holder.terminate();

        // Use a fresh connection after process death so no state from the
        // deliberately failed contention attempt can influence the retry.
        let after_termination = open_connection(&path);
        match mode {
            "shared" => after_termination
                .execute_batch("BEGIN EXCLUSIVE; ROLLBACK;")
                .expect("EXCLUSIVE lock should be available after SHARED-holder death"),
            "reserved" => after_termination
                .execute_batch("BEGIN IMMEDIATE; ROLLBACK;")
                .expect("RESERVED lock should be available after writer death"),
            "exclusive" => {
                let count: i64 = after_termination
                    .query_row("SELECT count(*) FROM probe", [], |row| row.get(0))
                    .expect("reader should proceed after EXCLUSIVE-holder death");
                assert_eq!(count, 1);
            }
            _ => unreachable!("test modes are fixed"),
        }
        assert_integrity(&after_termination);
    }
}


#[test]
fn process_termination_during_uncommitted_write_recovers_hot_journal() {
    for iteration in 0..3 {
        let (_root, path) = database();
        let journal_path = rollback_journal_path(&path);
        let mut writer_process = HeldChild::start(&path, "reserved-write");

        let journal_metadata = fs::metadata(&journal_path)
            .expect("uncommitted write should create a rollback journal before termination");
        assert!(
            journal_metadata.len() > 0,
            "rollback journal should contain a non-empty recovery record"
        );

        // A RESERVED writer may coexist with readers. Confirm that its
        // uncommitted update is not visible before terminating the process.
        let reader = open_connection(&path);
        let before_termination: i64 = reader
            .query_row("SELECT value FROM probe", [], |row| row.get(0))
            .expect("reader should see the last committed value beside RESERVED writer");
        assert_eq!(before_termination, 1);
        drop(reader);

        writer_process.terminate();

        // Opening and reading through a fresh connection must trigger SQLite's
        // hot-journal recovery before exposing database contents.
        let recovered = open_connection(&path);
        let recovered_value: i64 = recovered
            .query_row("SELECT value FROM probe", [], |row| row.get(0))
            .expect("fresh connection should recover and read the database");
        assert_eq!(
            recovered_value, 1,
            "iteration {iteration}: killed uncommitted write must not become committed"
        );
        assert_integrity(&recovered);
        assert!(
            !rollback_journal_has_valid_header(&journal_path)
                .expect("rollback journal should be readable after recovery"),
            "iteration {iteration}: successful recovery must invalidate the rollback-journal header"
        );
        drop(recovered);

        // Recovery must be idempotent: reopening an already recovered database
        // must preserve the same committed value and integrity.
        let reopened = open_connection(&path);
        let reopened_value: i64 = reopened
            .query_row("SELECT value FROM probe", [], |row| row.get(0))
            .expect("second open should read the recovered database");
        assert_eq!(reopened_value, 1);
        assert_integrity(&reopened);
        assert!(
            !rollback_journal_has_valid_header(&journal_path)
                .expect("rollback journal should remain readable after the second open"),
            "a second open must not leave a valid hot-journal header"
        );
    }
}

#[test]
fn process_termination_after_exclusive_cache_spill_recovers_a_valid_hot_journal() {
    for iteration in 0..3 {
        let (_root, path) = database_with_spill_pages();
        let journal_path = rollback_journal_path(&path);
        let mut writer_process = HeldChild::start(&path, "exclusive-spill-write");

        // The child has updated enough distinct pages with a one-page cache
        // to force rollback-journal spill while it holds EXCLUSIVE.
        assert!(
            rollback_journal_has_valid_header(&journal_path)
                .expect("rollback journal should be readable while writer is alive"),
            "iteration {iteration}: cache spill must write a valid rollback-journal header before termination"
        );

        writer_process.terminate();

        // With the writer gone and no RESERVED lock remaining, the valid
        // journal is genuinely hot. Recovery must roll every spilled page back.
        assert!(
            rollback_journal_has_valid_header(&journal_path)
                .expect("rollback journal should remain readable after termination"),
            "iteration {iteration}: terminated EXCLUSIVE writer must leave a valid hot-journal header"
        );

        let recovered = open_connection(&path);
        let committed_value: i64 = recovered
            .query_row("SELECT value FROM probe", [], |row| row.get(0))
            .expect("recovery should restore the original probe row");
        assert_eq!(committed_value, 1);
        let changed_pages: i64 = recovered
            .query_row(
                "SELECT count(*) FROM spill_probe WHERE payload != zeroblob(3500)",
                [],
                |row| row.get(0),
            )
            .expect("recovery should restore every spilled payload page");
        assert_eq!(changed_pages, 0, "iteration {iteration}: no uncommitted payload page may survive recovery");
        assert_integrity(&recovered);
        assert!(
            !rollback_journal_has_valid_header(&journal_path)
                .expect("journal should be readable after successful recovery"),
            "iteration {iteration}: recovery must invalidate the hot-journal header"
        );
        drop(recovered);

        let reopened = open_connection(&path);
        let remaining_changes: i64 = reopened
            .query_row(
                "SELECT count(*) FROM spill_probe WHERE payload != zeroblob(3500)",
                [],
                |row| row.get(0),
            )
            .expect("reopened database should retain recovered payloads");
        assert_eq!(remaining_changes, 0);
        assert_integrity(&reopened);
        assert!(!rollback_journal_has_valid_header(&journal_path).expect("journal should remain readable on a second open"));
    }
}
#[test]
fn commit_releases_reserved_lock_and_persists_changes() {
    let (_root, path) = database();
    let mut writer_process = HeldChild::start(&path, "reserved-write");
    let connection = open_connection(&path);
    assert_busy(
        connection
            .execute_batch("BEGIN IMMEDIATE;")
            .expect_err("child must retain RESERVED before commit"),
        "second writer before child commit",
    );

    writer_process.release();
    connection
        .execute_batch("BEGIN IMMEDIATE; ROLLBACK;")
        .expect("RESERVED lock should be available after commit");
    let value: i64 = connection
        .query_row("SELECT value FROM probe", [], |row| row.get(0))
        .expect("committed value should be readable");
    assert_eq!(value, 2, "child commit must persist its update");
    assert_integrity(&connection);
}

#[test]
fn rollback_releases_reserved_lock_and_discards_changes() {
    let (_root, path) = database();
    let mut writer_process = HeldChild::start(&path, "reserved-write");
    let connection = open_connection(&path);
    assert_busy(
        connection
            .execute_batch("BEGIN IMMEDIATE;")
            .expect_err("child must retain RESERVED before rollback"),
        "second writer before child rollback",
    );

    writer_process.rollback();
    connection
        .execute_batch("BEGIN IMMEDIATE; ROLLBACK;")
        .expect("RESERVED lock should be available after rollback");
    let value: i64 = connection
        .query_row("SELECT value FROM probe", [], |row| row.get(0))
        .expect("rolled-back value should be readable");
    assert_eq!(value, 1, "child rollback must discard its update");
    assert_integrity(&connection);
}

#[test]
fn closing_reserved_connection_releases_lock_and_rolls_back_changes() {
    let (_root, path) = database();
    let mut writer_process = HeldChild::start(&path, "reserved-write");
    let connection = open_connection(&path);
    assert_busy(
        connection
            .execute_batch("BEGIN IMMEDIATE;")
            .expect_err("child must retain RESERVED before connection close"),
        "second writer before child connection close",
    );

    writer_process.close_connection();
    connection
        .execute_batch("BEGIN IMMEDIATE; ROLLBACK;")
        .expect("RESERVED lock should be available after connection close");
    let value: i64 = connection
        .query_row("SELECT value FROM probe", [], |row| row.get(0))
        .expect("database should remain readable after implicit rollback");
    assert_eq!(value, 1, "closing an uncommitted connection must roll back");
    assert_integrity(&connection);
}

#[test]
fn closing_shared_reader_connection_allows_exclusive_writer() {
    let (_root, path) = database();
    let mut reader_process = HeldChild::start(&path, "shared");
    let connection = open_connection(&path);
    assert_busy(
        connection
            .execute_batch("BEGIN EXCLUSIVE;")
            .expect_err("child SHARED lock must exclude EXCLUSIVE writer"),
        "exclusive writer before reader connection close",
    );

    reader_process.close_connection();
    let after_close = open_connection(&path);
    after_close
        .execute_batch("BEGIN EXCLUSIVE; ROLLBACK;")
        .expect("EXCLUSIVE lock should be available after reader connection close");
    assert_integrity(&after_close);
}

#[test]
fn pending_lock_diagnostic_is_recorded_without_fabricating_a_state_assertion() {
    let (_root, path) = database();
    let mut reader_process = HeldChild::start(&path, "shared");
    let connection = open_connection(&path);
    let _: i64 = connection
        .query_row("SELECT count(*) FROM probe", [], |row| row.get(0))
        .expect("second reader should acquire SHARED");
    let error = connection
        .execute_batch("BEGIN EXCLUSIVE;")
        .expect_err("EXCLUSIVE upgrade must wait for existing readers");
    assert_busy(error, "EXCLUSIVE upgrade with readers present");
    match lock_state(&connection) {
        Some(state) => println!(
            "post-contention SQLITE_FCNTL_LOCKSTATE={state}; this is a post-call sample, not proof of transient PENDING"
        ),
        None => println!(
            "SQLITE_FCNTL_LOCKSTATE unavailable; PENDING observability remains unresolved"
        ),
    }
    reader_process.release();
}

#[test]
fn pending_writer_blocks_new_readers_until_existing_reader_releases() {
    let (_root, path) = database();
    let mut existing_reader = HeldChild::start(&path, "shared");
    let mut writer_process = HeldChild::start(&path, "pending-writer");

    // The writer owns RESERVED. Its COMMIT must wait for the existing SHARED
    // reader; SQLite emits this signal immediately before attempting EXCLUSIVE.
    writer_process.begin_commit_wait();

    // A new reader must not enter while the writer is waiting to obtain EXCLUSIVE.
    let new_reader = open_connection(&path);
    let error = new_reader
        .query_row("SELECT value FROM probe", [], |row| row.get::<_, i64>(0))
        .expect_err("a new reader must be excluded while a writer is pending");
    assert_busy(error, "new reader during pending writer");

    existing_reader.release();
    writer_process.finish_waiting_commit();

    let verification = open_connection(&path);
    let committed: i64 = verification
        .query_row("SELECT value FROM probe", [], |row| row.get(0))
        .expect("committed value should be visible after pending writer completes");
    assert_eq!(committed, 2);
    assert_integrity(&verification);
}
#[test]
fn same_process_two_connection_control_still_obeys_reserved_exclusion() {
    let (_root, path) = database();
    let first = open_connection(&path);
    let second = open_connection(&path);
    first
        .execute_batch("BEGIN IMMEDIATE;")
        .expect("first connection should acquire RESERVED");
    assert_busy(
        second
            .execute_batch("BEGIN IMMEDIATE;")
            .expect_err("second connection should be excluded"),
        "same-process control",
    );
    first
        .execute_batch("ROLLBACK;")
        .expect("first connection should release RESERVED");
    second
        .execute_batch("BEGIN IMMEDIATE; ROLLBACK;")
        .expect("second connection should acquire after release");
}

#[test]
fn repeated_independent_process_contention_is_stable() {
    for _iteration in 0..8 {
        let (_root, path) = database();
        let mut writer_process = HeldChild::start(&path, "reserved");
        let connection = open_connection(&path);
        assert_busy(
            connection
                .execute_batch("BEGIN IMMEDIATE;")
                .expect_err("second process writer must be excluded"),
            "repeated cross-process contention",
        );
        writer_process.release();
        connection
            .execute_batch("BEGIN IMMEDIATE; ROLLBACK;")
            .expect("lock should be available after each release");
        assert_integrity(&connection);
    }
}

#[test]
fn surviving_reader_keeps_committed_snapshot_after_reserved_writer_termination() {
    let (_root, path) = database();

    // A SHARED reader can coexist with a RESERVED writer. Keep both a child
    // reader and this connection's read transaction alive while the writer
    // makes an uncommitted update.
    let mut surviving_reader = HeldChild::start(&path, "shared");
    let reader = open_connection(&path);
    reader
        .execute_batch("BEGIN DEFERRED;")
        .expect("surviving read transaction should begin");
    let initial_value: i64 = reader
        .query_row("SELECT value FROM probe", [], |row| row.get(0))
        .expect("reader should establish its committed snapshot");
    assert_eq!(initial_value, 1);

    let mut interrupted_writer = HeldChild::start(&path, "reserved-write");
    let value_during_write: i64 = reader
        .query_row("SELECT value FROM probe", [], |row| row.get(0))
        .expect("existing reader should continue alongside RESERVED writer");
    assert_eq!(value_during_write, 1);

    // Terminating a RESERVED writer releases its lock and discards its
    // uncommitted cache changes. It cannot have produced a hot rollback
    // journal while a SHARED reader prevented the EXCLUSIVE commit phase.
    interrupted_writer.terminate();

    let value_after_termination: i64 = reader
        .query_row("SELECT value FROM probe", [], |row| row.get(0))
        .expect("surviving reader should remain usable after writer termination");
    assert_eq!(
        value_after_termination, 1,
        "an interrupted RESERVED writer must not expose its uncommitted update"
    );

    surviving_reader.release();
    reader
        .execute_batch("COMMIT;")
        .expect("surviving read transaction should finish cleanly");
    drop(reader);

    // The next connection must observe the original committed value and a
    // healthy database. The separate process_termination_during_uncommitted_write
    // test covers the distinct case where a genuinely hot journal is created
    // after SQLite has acquired EXCLUSIVE and synced its rollback journal.
    let reopened = open_connection(&path);
    let reopened_value: i64 = reopened
        .query_row("SELECT value FROM probe", [], |row| row.get(0))
        .expect("database should reopen after the interrupted RESERVED writer");
    assert_eq!(reopened_value, 1);
    assert_integrity(&reopened);
}
