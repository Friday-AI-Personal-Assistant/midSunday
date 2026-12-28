use midsunday_restore_worker_protocol::{
    decode_response, encode_request, Operation, Request, ResultCode, MAX_MESSAGE_BYTES,
};
use std::io::Write;
use std::process::{Command, Stdio};

fn worker() -> &'static std::path::Path {
    std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker"))
}

fn request() -> Request {
    let mut request = Request::new_ping().expect("OS randomness should be available");
    request.operation = Operation::Ping;
    request
}

fn run_worker(payload: &[u8], chunk_size: usize) -> std::process::Output {
    let mut child = Command::new(worker())
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .expect("worker process should start");
    {
        let mut stdin = child.stdin.take().expect("worker stdin should be piped");
        for chunk in payload.chunks(chunk_size) {
            stdin.write_all(chunk).expect("request chunk should be delivered");
            stdin.flush().expect("request chunk should flush");
        }
    }
    child.wait_with_output().expect("worker should exit")
}

#[test]
fn worker_accepts_exact_limit_request_delivered_in_small_chunks() {
    let request = request();
    let mut payload = encode_request(&request).expect("request should encode");
    assert!(payload.len() < MAX_MESSAGE_BYTES);
    payload.resize(MAX_MESSAGE_BYTES, b' ');

    let output = run_worker(&payload, 7);
    assert!(output.status.success(), "exact-limit request should be accepted");
    let response = decode_response(&output.stdout).expect("worker should return a valid response");
    response.validate_for(&request).expect("response should correlate to request");
    assert_eq!(response.result, ResultCode::Pong);
}

#[test]
fn worker_rejects_request_one_byte_over_limit_without_response() {
    let mut payload = encode_request(&request()).expect("request should encode");
    payload.resize(MAX_MESSAGE_BYTES + 1, b' ');

    let output = run_worker(&payload, 31);
    assert!(!output.status.success(), "oversized request must fail closed");
    assert!(output.stdout.is_empty(), "oversized request must not emit protocol output");
}

#[test]
fn worker_rejects_a_second_request_after_the_first_json_value() {
    let mut payload = encode_request(&request()).expect("request should encode");
    payload.extend_from_slice(b"\n{}");

    let output = run_worker(&payload, 5);
    assert!(!output.status.success(), "one-shot worker must reject a second JSON value");
    assert!(output.stdout.is_empty(), "ambiguous multi-request input must not emit a response");
}
