#![cfg(feature = "test-fixtures")]

use midsunday_restore_worker_protocol::{
    exchange_with_worker_timeout, Request, ProtocolError, TransportError,
};
use std::time::Duration;

#[test]
fn transport_rejects_a_second_json_value_after_a_valid_response() {
    let request = Request::new_ping().expect("OS randomness should be available");
    let error = exchange_with_worker_timeout(
        std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-trailing-output-fixture")),
        &[],
        &request,
        Duration::from_secs(5),
    )
    .expect_err("a second JSON value must invalidate the complete stdout message");

    assert!(
        matches!(
            error,
            TransportError::InvalidResponse(ProtocolError::MalformedMessage)
        ),
        "trailing protocol data must be rejected as malformed; got {error:?}"
    );
}
