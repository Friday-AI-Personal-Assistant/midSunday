#![cfg(feature = "test-fixtures")]

use midsunday_restore_worker_protocol::{
    exchange_with_worker_timeout, Operation, Request, TransportError,
};
use std::time::Duration;

#[test]
fn transport_rejects_valid_response_when_child_exits_unsuccessfully() {
    let request = Request::new_ping().expect("OS randomness should be available");
    let error = exchange_with_worker_timeout(
        std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-nonzero-fixture")),
        &[],
        &request,
        Duration::from_secs(5),
    )
    .expect_err("a valid response from a failed child must not be accepted");

    assert!(
        matches!(error, TransportError::WorkerFailed),
        "the nonzero child exit must take precedence over its response; got {error:?}"
    );
}
