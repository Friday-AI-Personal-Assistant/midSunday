//! Test-only child process that duplicates each security-relevant response field.
//!
//! The parent must reject ambiguous protocol objects rather than accepting
//! whichever duplicate value the deserializer happens to select.

use midsunday_restore_worker_protocol::{
    decode_request, encode_response, Operation, Response, ResultCode, MAX_MESSAGE_BYTES,
};
use std::io::{self, Read, Write};

fn main() {
    if let Err(error) = run() {
        eprintln!("Restore Worker duplicate-response fixture failed: {error}");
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
    let mut json = String::from_utf8(encoded)?;
    if !json.ends_with('}') {
        return Err("encoded response was not a JSON object".into());
    }

    let duplicates = [
        ",\"version\":1".to_owned(),
        format!(",\"request_id\":{}", serde_json::to_string(&request.request_id)?),
        format!(",\"nonce\":{}", serde_json::to_string(&request.nonce)?),
        format!(
            ",\"result\":{}",
            serde_json::to_string(&result_name(result))?
        ),
    ];
    let mut stdout = io::stdout().lock();
    for duplicate in duplicates {
        let mut payload = json[..json.len() - 1].to_owned();
        payload.push_str(&duplicate);
        payload.push('}');
        stdout.write_all(payload.as_bytes())?;
        stdout.write_all(b"\n")?;
    }
    stdout.flush()?;
    Ok(())
}

fn result_name(result: ResultCode) -> &'static str {
    match result {
        ResultCode::Pong => "pong",
        ResultCode::ShuttingDown => "shutting_down",
        ResultCode::UnsupportedVersion => "unsupported_version",
        ResultCode::InvalidRequest => "invalid_request",
        ResultCode::IsolationUnavailable => "isolation_unavailable",
        ResultCode::InternalFailure => "internal_failure",
    }
}
