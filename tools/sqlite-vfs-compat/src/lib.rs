use rand::RngCore;
use rsqlite_vfs::{memvfs, OsCallback, VfsResult};
use rusqlite::{Connection, OpenFlags};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

struct TestOs;

impl OsCallback for TestOs {
    fn sleep(&self, duration: Duration) {
        std::thread::sleep(duration);
    }

    fn random(&self, buffer: &mut [u8]) -> usize {
        rand::thread_rng().fill_bytes(buffer);
        buffer.len()
    }

    fn epoch_timestamp_in_ms(&self) -> VfsResult<i64> {
        Ok(SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap_or_default()
            .as_millis() as i64)
    }
}

#[test]
fn rusqlite_can_open_the_registered_candidate_vfs() {
    // This memory VFS is deliberately only a registration-visibility fixture.
    // It is single-threaded and provides neither persistence nor real file locks.
    let _registration = unsafe { memvfs::install(TestOs, false) }
        .expect("candidate memory VFS should register");

    let connection = Connection::open_with_flags_and_vfs(
        "midsunday-vfs-compat-smoke.db",
        OpenFlags::SQLITE_OPEN_READ_WRITE | OpenFlags::SQLITE_OPEN_CREATE,
        "memvfs",
    )
    .expect("rusqlite should find and open the registered VFS");

    connection
        .execute_batch(
            "CREATE TABLE smoke (value TEXT NOT NULL);
             INSERT INTO smoke (value) VALUES ('same SQLite registry');",
        )
        .expect("SQL should execute through the selected VFS");

    let value: String = connection
        .query_row("SELECT value FROM smoke", [], |row| row.get(0))
        .expect("the VFS-backed database should return the inserted value");
    assert_eq!(value, "same SQLite registry");

    let sqlite_version: String = connection
        .query_row("SELECT sqlite_version()", [], |row| row.get(0))
        .expect("SQLite runtime version should be available");
    println!("rusqlite SQLite runtime version: {sqlite_version}");

    drop(connection);
    unsafe { memvfs::uninstall() }.expect("test VFS should uninstall after its connection closes");
}
