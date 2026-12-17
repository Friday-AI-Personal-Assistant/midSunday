//! Test-only child that leaves a marker if the transport actually launches it.
use std::fs::OpenOptions;
use std::io::Write;
use std::time::Duration;

fn main() {
    let marker = std::env::args_os()
        .nth(1)
        .expect("the parent must provide an absolute marker path");
    let mut file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(marker)
        .expect("launch marker should be created exactly once");
    file.write_all(b"worker started")
        .expect("launch marker should be written");
    drop(file);
    std::thread::sleep(Duration::from_secs(30));
}
