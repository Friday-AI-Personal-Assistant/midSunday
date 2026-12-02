use rusqlite::{Connection, Error, ErrorCode};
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

    fn release(&mut self) {
        writeln!(self.stdin, "RELEASE").expect("release command should be sent");
        self.stdin.flush().expect("release command should flush");
        let mut response = String::new();
        self.stdout
            .read_line(&mut response)
            .expect("release response should be readable");
        assert_eq!(response.trim(), "RELEASED");
        let status = self.child.wait().expect("child should exit");
        assert!(status.success(), "child release should exit successfully");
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
fn process_termination_releases_its_os_owned_database_lock() {
    let (_root, path) = database();
    let mut writer_process = HeldChild::start(&path, "reserved");
    let connection = open_connection(&path);
    assert_busy(
        connection
            .execute_batch("BEGIN IMMEDIATE;")
            .expect_err("live child must retain RESERVED"),
        "writer before child termination",
    );

    writer_process.terminate();
    connection
        .execute_batch("BEGIN IMMEDIATE; ROLLBACK;")
        .expect("OS lock should be released after child process termination");
    assert_integrity(&connection);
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
