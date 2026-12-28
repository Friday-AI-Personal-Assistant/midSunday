//! Test-only child process that returns a structurally valid response with
//! the wrong result code for the received operation.
//!
//! This binary is compiled only with the `test-fixtures` Cargo feature. It is
//! never the production Restore Worker and emits protocol bytes on stdout only.

use midsunday_restore_worker_protocol::{
    decode_request, encode_response, Operation, Response, ResultCode, MAX_MESSAGE_BYTES,
};
use std::io::{self, Read, Write};

fn main() {
    if let Err(error) = run() {
        eprintln!("Restore Worker mismatch fixture failed: {error}");
        std::process::exit(2);
    }
}

fn run() -> Result<(), Box<dyn std::error::Error>> {
    let mut input = Vec::with_capacity(MAX_MESSAGE_BYTES);
    io::stdin()
        .take((MAX_MESSAGE_BYTES + 1) as u64)
        .read_to_end(&mut input)?;
    let request = decode_request(&input)?;

    let deliberately_wrong_result = match request.operation {
        Operation::Ping => ResultCode::ShuttingDown,
        Operation::Shutdown => ResultCode::Pong,
    };
    let response = Response::for_request(&request, deliberately_wrong_result);
    let encoded = encode_response(&response)?;

    let mut stdout = io::stdout().lock();
    stdout.write_all(&encoded)?;
    stdout.flush()?;
    Ok(())
}
