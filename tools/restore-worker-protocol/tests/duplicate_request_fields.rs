use midsunday_restore_worker_protocol::{encode_request, Request, MAX_MESSAGE_BYTES};
use std::io::Write;
use std::process::{Command, Stdio};

fn worker() -> &'static std::path::Path {
    std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker"))
}

fn duplicate_field_payloads() -> Vec<Vec<u8>> {
    let request = Request::new_ping().expect("OS randomness should be available");
    let encoded = encode_request(&request).expect("valid request should encode");
    let base = String::from_utf8(encoded).expect("JSON should be UTF-8");
    assert!(base.ends_with('}'));

    let suffixes = [
        ",\"version\":1".to_owned(),
        format!(",\"request_id\":{}", serde_json::to_string(&request.request_id).unwrap()),
        format!(",\"nonce\":{}", serde_json::to_string(&request.nonce).unwrap()),
        ",\"operation\":\"ping\"".to_owned(),
        // JSON escape sequences are decoded before object-field matching.
        ",\"ver\\u0073ion\":1".to_owned(),
        format!(",\"request_\\u0069d\":{}", serde_json::to_string(&request.request_id).unwrap()),
        format!(",\"n\\u006fnce\":{}", serde_json::to_string(&request.nonce).unwrap()),
        ",\"operat\\u0069on\":\"ping\"".to_owned(),
    ];

    suffixes
        .into_iter()
        .map(|suffix| {
            let mut payload = base[..base.len() - 1].to_owned();
            payload.push_str(&suffix);
            payload.push('}');
            payload.into_bytes()
        })
        .collect()
}

#[test]
fn decoder_rejects_literal_and_escaped_duplicate_request_fields() {
    for payload in duplicate_field_payloads() {
        assert!(payload.len() <= MAX_MESSAGE_BYTES);
        let mut child = Command::new(worker())
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .spawn()
            .expect("worker process should start");
        child.stdin.take().expect("worker stdin should be piped")
            .write_all(&payload).expect("duplicate-field payload should be delivered");
        let output = child.wait_with_output().expect("worker should exit");
        assert!(!output.status.success(), "duplicate request fields must fail closed");
        assert!(output.stdout.is_empty(), "ambiguous requests must not produce protocol output");
    }
}
