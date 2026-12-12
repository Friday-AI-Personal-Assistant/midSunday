use rusqlite::{Connection, OpenFlags};
use std::env;
use std::io::{self, BufRead, Write};
use std::time::Duration;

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

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let mut args = env::args().skip(1);
    let path = args.next().ok_or("database path required")?;
    let mode = args.next().ok_or("lock mode required")?;
    if args.next().is_some() {
        return Err("unexpected arguments".into());
    }

    let connection = Connection::open_with_flags(
        path,
        OpenFlags::SQLITE_OPEN_READ_WRITE,
    )?;
    // Make rollback-journal ordering explicit for the recovery probe.
    connection.execute_batch("PRAGMA synchronous=FULL;")?;
    let busy_timeout = if mode == "pending-writer" { Duration::from_secs(15) } else { Duration::ZERO };
    connection.busy_timeout(busy_timeout)?;
    // The parent fixture creates the database in DELETE mode before launching
    // this process. Verify the mode without attempting to change it while other
    // independent readers may already hold SHARED locks.
    let journal_mode: String =
        connection.query_row("PRAGMA journal_mode", [], |row| row.get(0))?;
    if !journal_mode.eq_ignore_ascii_case("delete") {
        return Err(format!("expected DELETE journal mode, got {journal_mode}").into());
    }

    match mode.as_str() {
        "shared" => {
            connection.execute_batch("BEGIN DEFERRED;")?;
            let _: i64 = connection.query_row("SELECT count(*) FROM probe", [], |row| row.get(0))?;
        }
        "reserved" => {
            connection.execute_batch("BEGIN IMMEDIATE;")?;
            let _: i64 = connection.query_row("SELECT count(*) FROM probe", [], |row| row.get(0))?;
        }
        "pending-writer" => {
            connection.execute_batch("BEGIN IMMEDIATE; UPDATE probe SET value = 2;")?;
        }
        "reserved-write" => {
            connection.execute_batch(
                "BEGIN IMMEDIATE;
                 UPDATE probe SET value = 2;",
            )?;
        }
        "exclusive-spill-write" => {
            connection.execute_batch(
                "PRAGMA cache_size=1;
                 PRAGMA cache_spill=ON;
                 BEGIN EXCLUSIVE;
                 UPDATE spill_probe SET payload = randomblob(3500);",
            )?;
        }
        "exclusive" => {
            connection.execute_batch("BEGIN EXCLUSIVE;")?;
            let _: i64 = connection.query_row("SELECT count(*) FROM probe", [], |row| row.get(0))?;
        }
        _ => return Err(format!("unsupported lock mode: {mode}").into()),
    }

    let version: String =
        connection.query_row("SELECT sqlite_version()", [], |row| row.get(0))?;
    println!("READY\t{mode}\t{version}\t{:?}", lock_state(&connection));
    io::stdout().flush()?;

    if mode == "pending-writer" {
        connection.busy_handler(Some(|attempt| {
            if attempt == 0 {
                println!("PENDING");
                let _ = io::stdout().flush();
            }
            true
        }))?;
    }

    let stdin = io::stdin();
    for line in stdin.lock().lines() {
        match line?.as_str() {
            "COMMIT_WAIT" => {
                println!("COMMITTING");
                io::stdout().flush()?;
                connection.execute_batch("COMMIT;")?;
                println!("COMMITTED");
                io::stdout().flush()?;
                return Ok(());
            }
            "RELEASE" => {
                connection.execute_batch("COMMIT;")?;
                println!("RELEASED");
                io::stdout().flush()?;
                return Ok(());
            }
            "ROLLBACK" => {
                connection.execute_batch("ROLLBACK;")?;
                println!("ROLLED_BACK");
                io::stdout().flush()?;
                return Ok(());
            }
            "CLOSE" => {
                drop(connection);
                println!("CLOSED");
                io::stdout().flush()?;
                return Ok(());
            }
            _ => return Err("unexpected child command".into()),
        }
    }

    // EOF is not a successful release protocol; dropping the connection still
    // lets SQLite and the OS release locks when the process exits.
    Ok(())
}
