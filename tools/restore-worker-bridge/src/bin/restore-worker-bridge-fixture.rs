fn main() {
    if let Err(error) = midsunday_restore_worker_protocol::run_worker_stdio() {
        eprintln!("Restore Worker fixture rejected the request: {error}");
        std::process::exit(2);
    }
}
