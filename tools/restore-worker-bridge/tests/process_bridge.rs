use restore_broker_protocol::{Request, Session, VERSION, OP_PING, OP_STATUS};
use restore_worker_bridge::WorkerBridgeExchange;
use midsunday_restore_worker_protocol::{TransportError, WorkerCancellation};

fn accepted(operation: u16, id: u64) -> restore_broker_protocol::AcceptedRequest {
    let request = Request { version: VERSION, operation, request_id: id,
        session_id: 0x1122_3344, nonce: 0x5566_7788, payload: Vec::new() };
    Session::new(request.session_id, request.nonce).unwrap()
        .accept(&request.encode().unwrap()).unwrap()
}
fn worker() -> &'static std::path::Path {
    std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-bridge-fixture"))
}
fn hang_worker() -> &'static std::path::Path {
    std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-bridge-hang-fixture"))
}

#[test]
fn accepted_broker_ping_executes_shared_worker_stdio_loop_and_preserves_correlation() {
    let response = WorkerBridgeExchange::execute(accepted(OP_PING, 51), worker())
        .expect("worker process should answer the bridged ping");
    assert_eq!((response.request_id, response.session_id, response.nonce),
        (51, 0x1122_3344, 0x5566_7788));
    assert_eq!(response.operation, 0x8001);
    response.encode().expect("broker response remains serializable");
}
#[test]
fn unsupported_broker_status_is_rejected_before_worker_launch() {
    let missing = std::env::current_dir().unwrap().join("not-a-worker-because-status-is-unsupported");
    assert!(matches!(WorkerBridgeExchange::execute(accepted(OP_STATUS, 52), &missing),
        Err(restore_worker_bridge::WorkerBridgeError::UnsupportedBrokerOperation)));
}
#[test]
fn worker_spawn_failure_is_preserved_as_a_transport_error() {
    let missing = std::env::current_dir().unwrap().join("not-a-real-restore-worker-binary");
    assert!(matches!(WorkerBridgeExchange::execute(accepted(OP_PING, 53), &missing),
        Err(restore_worker_bridge::WorkerBridgeError::WorkerTransport(TransportError::Spawn(_)))));
}
#[test]
fn worker_timeout_is_propagated_through_the_bridge() {
    let result = WorkerBridgeExchange::execute_with_timeout(
        accepted(OP_PING, 54), hang_worker(), std::time::Duration::from_millis(300));
    assert!(matches!(result,
        Err(restore_worker_bridge::WorkerBridgeError::WorkerTransport(TransportError::Timeout))));
}
#[test]
fn pre_cancelled_worker_exchange_is_rejected_before_child_launch() {
    let cancellation = WorkerCancellation::new();
    cancellation.cancel();
    let result = WorkerBridgeExchange::execute_cancellable(
        accepted(OP_PING, 55), worker(), std::time::Duration::from_secs(5), &cancellation);
    assert!(matches!(result,
        Err(restore_worker_bridge::WorkerBridgeError::WorkerTransport(TransportError::Cancelled))));
}

#[test]
fn cancellation_during_active_worker_execution_terminates_and_reaps_the_child() {
    let cancellation = WorkerCancellation::new();
    let signal = cancellation.clone();
    let canceller = std::thread::spawn(move || {
        std::thread::sleep(std::time::Duration::from_millis(150));
        signal.cancel();
    });
    let started = std::time::Instant::now();
    let result = WorkerBridgeExchange::execute_cancellable(
        accepted(OP_PING, 56), hang_worker(), std::time::Duration::from_secs(5), &cancellation);
    canceller.join().expect("cancellation signal thread should finish");
    assert!(matches!(result,
        Err(restore_worker_bridge::WorkerBridgeError::WorkerTransport(TransportError::Cancelled))));
    assert!(started.elapsed() < std::time::Duration::from_secs(2),
        "active cancellation should complete within the bounded cleanup window");
}
