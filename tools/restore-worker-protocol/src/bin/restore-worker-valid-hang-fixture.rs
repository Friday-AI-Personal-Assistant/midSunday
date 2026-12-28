//! Test-only child process that emits a valid response and then remains running.
//!
//! The parent must enforce the deadline even after receiving a valid payload;
//! a response is not complete until the worker exits and stdout reaches EOF.

use midsunday_restore_worker_protocol::{
    decode_request, encode_response, Operation, Response, ResultCode, MAX_MESSAGE_BYTES,
};
use std::io::{self, Read, Write};
use std::time::Duration;

fn main() {
    if let Err(error) = run() {
        eprintln!("Restore Worker valid-hang fixture failed: {error}");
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
    stdout.flush()?;

    // Deliberately keep the process and stdout alive after sending a valid
    // response. The parent must time out instead of accepting it prematurely.
    std::thread::sleep(Duration::from_secs(30));
    Ok(())
}
