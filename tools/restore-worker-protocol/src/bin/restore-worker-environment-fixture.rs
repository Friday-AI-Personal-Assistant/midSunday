//! Test-only child process used to verify Restore Worker environment isolation.
//!
//! This is a dedicated executable rather than a Rust test-harness process, so
//! stdout contains only the protocol response.

use midsunday_restore_worker_protocol::{
    decode_request, encode_response, Operation, Response, ResultCode, MAX_MESSAGE_BYTES,
};
use std::io::{self, Read, Write};

fn main() {
    if let Err(error) = run() {
        eprintln!("Restore Worker environment fixture failed: {error}");
        std::process::exit(2);
    }
}

fn run() -> Result<(), Box<dyn std::error::Error>> {
    if std::env::var_os("CARGO_MANIFEST_DIR").is_some() {
        return Err("parent-only environment variable was inherited".into());
    }
    #[cfg(windows)]
    if std::env::var_os("SystemRoot").is_none() {
        return Err("SystemRoot was not retained for Windows process startup".into());
    }

    let mut input = Vec::with_capacity(MAX_MESSAGE_BYTES);
    io::stdin()
        .take((MAX_MESSAGE_BYTES + 1) as u64)
        .read_to_end(&mut input)?;
    let request = decode_request(&input)?;
    let result = match request.operation {
        Operation::Ping => ResultCode::Pong,
        Operation::Shutdown => ResultCode::ShuttingDown,
    };
    let encoded = encode_response(&Response::for_request(&request, result))?;
    io::stdout().lock().write_all(&encoded)?;
    Ok(())
}
