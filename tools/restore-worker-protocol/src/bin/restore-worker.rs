//! Minimal one-request Restore Worker child process.
//!
//! stdin/stdout are the bounded protocol transport. Never print diagnostics
//! to stdout; the parent treats stdout as protocol data only.

use midsunday_restore_worker_protocol::{
    decode_request, encode_response, Operation, Request, Response, ResultCode,
    MAX_MESSAGE_BYTES,
};
use std::io::{self, Read, Write};

fn main() {
    if let Err(error) = run() {
        eprintln!("Restore Worker protocol request rejected: {error}");
        std::process::exit(2);
    }
}

fn run() -> Result<(), Box<dyn std::error::Error>> {
    let mut input = Vec::with_capacity(MAX_MESSAGE_BYTES);
    io::stdin()
        .take((MAX_MESSAGE_BYTES + 1) as u64)
        .read_to_end(&mut input)?;
    let request: Request = decode_request(&input)?;

    let result = match request.operation {
        Operation::Ping => ResultCode::Pong,
        Operation::Shutdown => ResultCode::ShuttingDown,
    };
    let response = Response::for_request(&request, result);
    let encoded = encode_response(&response)?;

    let mut stdout = io::stdout().lock();
    stdout.write_all(&encoded)?;
    stdout.flush()?;
    Ok(())
}
