//! Separate child executable for AppContainer process and private-storage proofs.
#[cfg(windows)]
fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() == 3 && (args[1] == "--write-marker" || args[1] == "--delete-marker") {
        let root = std::env::var_os("LOCALAPPDATA")
            .expect("AppContainer must receive its redirected LOCALAPPDATA");
        let marker = std::path::PathBuf::from(root).join(&args[2]);
        if args[1] == "--write-marker" {
            std::fs::write(marker, b"midSunday private staging probe")
                .expect("AppContainer must write inside its private profile storage");
        } else {
            std::fs::remove_file(marker)
                .expect("AppContainer must remove its own private marker");
        }
        return;
    }

    std::thread::sleep(std::time::Duration::from_secs(30));
}
#[cfg(not(windows))]
fn main() {}
