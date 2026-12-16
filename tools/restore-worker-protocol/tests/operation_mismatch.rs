#![cfg(feature = "test-fixtures")]

use midsunday_restore_worker_protocol::{
    exchange_with_worker_timeout, Operation, ProtocolError, Request, TransportError,
};
use std::time::Duration;

fn mismatch_fixture() -> &'static std::path::Path {
    std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-mismatch-fixture"))
}

#[test]
fn transport_rejects_structurally_valid_response_for_wrong_operation() {
    let request = Request::new_ping().expect("OS randomness should be available");
    let error = exchange_with_worker_timeout(
        mismatch_fixture(),
        &[],
        &request,
        Duration::from_secs(5),
    )
    .expect_err("a response for the wrong operation must not be accepted");

    assert!(
        matches!(
            error,
            TransportError::InvalidResponse(ProtocolError::UnexpectedResult)
        ),
        "the transport should reject the mismatched result code; got {error:?}"
    );
}
