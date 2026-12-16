#![cfg(feature = "test-fixtures")]

use midsunday_restore_worker_protocol::{
    exchange_with_worker_timeout, ProtocolError, Request, TransportError,
};
use std::ffi::OsStr;
use std::time::Duration;

#[test]
fn transport_rejects_literal_and_escaped_duplicate_response_fields() {
    for field in [
        "version", "request_id", "nonce", "result",
        "escaped_version", "escaped_request_id", "escaped_nonce", "escaped_result",
    ] {
        let request = Request::new_ping().expect("OS randomness should be available");
        let error = exchange_with_worker_timeout(
            std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-duplicate-response-fixture")),
            &[OsStr::new(field)],
            &request,
            Duration::from_secs(5),
        )
        .expect_err("a duplicated response field must invalidate the protocol object");

        assert!(
            matches!(
                error,
                TransportError::InvalidResponse(ProtocolError::MalformedMessage)
            ),
            "duplicate {field} must be rejected as malformed; got {error:?}"
        );
    }
}
