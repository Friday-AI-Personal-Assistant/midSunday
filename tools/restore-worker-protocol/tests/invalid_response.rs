#![cfg(feature = "test-fixtures")]

use midsunday_restore_worker_protocol::{exchange_with_worker_timeout, ProtocolError, Request, TransportError};
use std::ffi::OsStr;
use std::time::Duration;

#[test]
fn transport_rejects_structurally_invalid_and_uncorrelated_responses() {
    let cases = [
        ("wrong_request_id", ProtocolError::ResponseMismatch),
        ("wrong_nonce", ProtocolError::ResponseMismatch),
        ("wrong_result", ProtocolError::UnexpectedResult),
        ("failure_result", ProtocolError::UnexpectedResult),
        ("unsupported_version", ProtocolError::UnsupportedVersion),
        ("zero_request_id", ProtocolError::EmptyRequestId),
        ("zero_nonce", ProtocolError::EmptyNonce),
        ("unknown_field", ProtocolError::MalformedMessage),
    ];

    for (mode, expected) in cases {
        let request = Request::new_ping().expect("OS randomness should be available");
        let error = exchange_with_worker_timeout(
            std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-invalid-response-fixture")),
            &[OsStr::new(mode)],
            &request,
            Duration::from_secs(5),
        ).expect_err("invalid response must be rejected");
        assert!(
            matches!(error, TransportError::InvalidResponse(actual) if actual == expected),
            "{mode} should return {expected:?}, got {error:?}"
        );
    }
}
