#![cfg(feature = "test-fixtures")]

use midsunday_restore_worker_protocol::{
    exchange_with_worker_timeout, ProtocolError, Request, TransportError,
};
use std::time::Duration;

#[test]
fn transport_rejects_duplicate_security_relevant_response_fields() {
    let request = Request::new_ping().expect("OS randomness should be available");
    let error = exchange_with_worker_timeout(
        std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-duplicate-response-fixture")),
        &[],
        &request,
        Duration::from_secs(5),
    )
    .expect_err("duplicate response fields must invalidate the complete stdout message");

    assert!(
        matches!(
            error,
            TransportError::InvalidResponse(ProtocolError::MalformedMessage)
        ),
        "ambiguous response fields must be rejected as malformed; got {error:?}"
    );
}
