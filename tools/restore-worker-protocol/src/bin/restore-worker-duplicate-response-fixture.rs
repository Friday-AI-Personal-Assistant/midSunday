//! Test-only child process that duplicates one selected response field.
//!
//! Each invocation emits exactly one JSON object so the parent regression
//! isolates duplicate-field rejection from trailing-output rejection. Both
//! literal and JSON-escaped spellings are covered.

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
    let field = std::env::args().nth(1).ok_or("duplicate field selector is required")?;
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

    let duplicate = match field.as_str() {
        "version" => ",\"version\":1".to_owned(),
        "request_id" => format!(",\"request_id\":{}", serde_json::to_string(&request.request_id)?),
        "nonce" => format!(",\"nonce\":{}", serde_json::to_string(&request.nonce)?),
        "result" => format!(",\"result\":{}", serde_json::to_string(&result_name(result))?),
        "escaped_version" => ",\"ver\\u0073ion\":1".to_owned(),
        "escaped_request_id" => format!(",\"request_\\u0069d\":{}", serde_json::to_string(&request.request_id)?),
        "escaped_nonce" => format!(",\"n\\u006fnce\":{}", serde_json::to_string(&request.nonce)?),
        "escaped_result" => format!(",\"resu\\u006ct\":{}", serde_json::to_string(&result_name(result))?),
        _ => return Err("unsupported duplicate field selector".into()),
    };
    json.pop();
    json.push_str(&duplicate);
    json.push('}');

    let mut stdout = io::stdout().lock();
    stdout.write_all(json.as_bytes())?;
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
