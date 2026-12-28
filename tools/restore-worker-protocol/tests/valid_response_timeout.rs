#![cfg(feature = "test-fixtures")]

use midsunday_restore_worker_protocol::{
    exchange_with_worker_timeout, Request, TransportError,
};
use std::time::{Duration, Instant};

#[test]
fn transport_enforces_deadline_after_valid_response_is_flushed() {
    let request = Request::new_ping().expect("OS randomness should be available");
    let started = Instant::now();
    let error = exchange_with_worker_timeout(
        std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-valid-hang-fixture")),
        &[],
        &request,
        Duration::from_millis(250),
    )
    .expect_err("a valid response must not bypass the worker execution deadline");

    assert!(
        matches!(error, TransportError::Timeout),
        "a still-running worker must time out despite its valid response; got {error:?}"
    );
    assert!(
        started.elapsed() < Duration::from_secs(5),
        "the timed-out worker should be terminated and reaped promptly"
    );
}
