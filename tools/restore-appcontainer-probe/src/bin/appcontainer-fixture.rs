//! Separate child executable for the AppContainer process-launch proof.
#[cfg(windows)]
fn main() {
    // Remain alive after ResumeThread so Job Object close can prove kill-on-close.
    std::thread::sleep(std::time::Duration::from_secs(30));
}
#[cfg(not(windows))]
fn main() {}
