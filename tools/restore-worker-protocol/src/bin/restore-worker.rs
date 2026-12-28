//! Minimal one-request Restore Worker child process.
//!
//! stdin/stdout are the bounded protocol transport. Never print diagnostics
//! to stdout; the parent treats stdout as protocol data only.

fn main() {
    if let Err(error) = midsunday_restore_worker_protocol::run_worker_stdio() {
        eprintln!("Restore Worker protocol request rejected: {error}");
        std::process::exit(2);
    }
}
