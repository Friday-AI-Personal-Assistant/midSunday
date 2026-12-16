//! Test-only child process that appends a second JSON value after a valid response.
//!
//! The parent must treat stdout as exactly one protocol message, not accept
//! the first valid object and silently ignore trailing protocol data.

use midsunday_restore_worker_protocol::{
    decode_request, encode_response, Operation, Response, ResultCode, MAX_MESSAGE_BYTES,
};
use std::io::{self, Read, Write};

fn main() {
    if let Err(error) = run() {
        eprintln!("Restore Worker trailing-output fixture failed: {error}");
        std::process::exit(2);
    }
}

fn run() -> Result<(), Box<dyn std::error::Error>> {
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
    let mut stdout = io::stdout().lock();
    stdout.write_all(&encoded)?;
    stdout.write_all(b"\n{}")?;
    stdout.flush()?;
    Ok(())
}
