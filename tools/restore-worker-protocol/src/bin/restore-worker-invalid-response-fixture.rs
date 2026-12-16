//! Test-only child that returns a response violating one transport invariant.
use midsunday_restore_worker_protocol::{decode_request, encode_response, Operation, Request, Response, ResultCode, MAX_MESSAGE_BYTES};
use std::io::{self, Read, Write};

fn main() {
    if let Err(error) = run() {
        eprintln!("invalid-response fixture failed: {error}");
        std::process::exit(2);
    }
}

fn run() -> Result<(), Box<dyn std::error::Error>> {
    let mode = std::env::args().nth(1).ok_or("response mode is required")?;
    let mut input = Vec::with_capacity(MAX_MESSAGE_BYTES);
    io::stdin().take((MAX_MESSAGE_BYTES + 1) as u64).read_to_end(&mut input)?;
    let request = decode_request(&input)?;
    let result = match request.operation {
        Operation::Ping => ResultCode::Pong,
        Operation::Shutdown => ResultCode::ShuttingDown,
    };
    let mut response = Response::for_request(&request, result);

    let encoded = match mode.as_str() {
        "wrong_request_id" => {
            response.request_id[0] ^= 0x80;
            encode_response(&response)?
        }
        "wrong_nonce" => {
            response.nonce[0] ^= 0x80;
            encode_response(&response)?
        }
        "wrong_result" => {
            response.result = match request.operation {
                Operation::Ping => ResultCode::ShuttingDown,
                Operation::Shutdown => ResultCode::Pong,
            };
            encode_response(&response)?
        }
        "failure_result" => {
            response.result = ResultCode::InternalFailure;
            encode_response(&response)?
        }
        "unsupported_version" => {
            let mut value = String::from_utf8(encode_response(&response)?)?;
            value = value.replacen("\"version\":1", "\"version\":2", 1);
            value.into_bytes()
        }
        "zero_request_id" => {
            let mut value = String::from_utf8(encode_response(&response)?)?;
            let zeros = std::iter::repeat("0").take(16).collect::<Vec<_>>().join(",");
            let old = serde_json::to_string(&response.request_id)?;
            value = value.replacen(&old, &format!("[{zeros}]"), 1);
            value.into_bytes()
        }
        "zero_nonce" => {
            let mut value = String::from_utf8(encode_response(&response)?)?;
            let zeros = std::iter::repeat("0").take(32).collect::<Vec<_>>().join(",");
            let old = serde_json::to_string(&response.nonce)?;
            value = value.replacen(&old, &format!("[{zeros}]"), 1);
            value.into_bytes()
        }
        "unknown_field" => {
            let mut value = String::from_utf8(encode_response(&response)?)?;
            value.pop();
            value.push_str(",\"unexpected\":true}");
            value.into_bytes()
        }
        _ => return Err("unsupported response mode".into()),
    };

    let mut stdout = io::stdout().lock();
    stdout.write_all(&encoded)?;
    stdout.flush()?;
    Ok(())
}
