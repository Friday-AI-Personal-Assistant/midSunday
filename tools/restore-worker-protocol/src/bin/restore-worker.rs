//! Minimal one-request Restore Worker child process.
//!
//! stdin/stdout are the bounded protocol transport. Never print diagnostics
//! to stdout; the parent treats stdout as protocol data only.

fn main() {
    #[cfg(feature = "test-fixtures")]
    let hold_marker = {
        use std::os::unix::ffi::OsStrExt;
        let args: Vec<std::ffi::OsString> = std::env::args_os().skip(1).collect();
        if args.is_empty() {
            None
        } else if args.len() == 2 &&
            args[0] == std::ffi::OsStr::new("--test-hold-open-after-response") {
            Some(std::path::PathBuf::from(&args[1]))
        } else {
            eprintln!("Restore Worker received unsupported test arguments");
            std::process::exit(2);
        }
    };

    #[cfg(not(feature = "test-fixtures"))]
    let hold_marker: Option<std::path::PathBuf> = {
        if std::env::args_os().len() != 1 {
            eprintln!("Restore Worker does not accept command-line arguments");
            std::process::exit(2);
        }
        None
    };

    if let Err(error) = midsunday_restore_worker_protocol::run_worker_stdio() {
        eprintln!("Restore Worker protocol request rejected: {error}");
        std::process::exit(2);
    }

    // Only the CI test-fixtures build accepts this mode. It publishes a
    // marker after the complete response has been flushed, then remains
    // alive so the broker-owner Job Object cleanup can be tested.
    if let Some(marker) = hold_marker {
        if let Err(error) = std::fs::write(&marker, b"ready") {
            eprintln!("Restore Worker test hold marker could not be written: {error}");
            std::process::exit(3);
        }
        loop {
            std::thread::sleep(std::time::Duration::from_secs(60));
        }
    }
}
