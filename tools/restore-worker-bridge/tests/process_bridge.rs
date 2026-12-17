use restore_broker_protocol::{Request, Session, VERSION, OP_PING, OP_STATUS};
use restore_worker_bridge::WorkerBridgeExchange;
use midsunday_restore_worker_protocol::{TransportError, WorkerCancellation};
use std::{fs, time::{Duration, Instant, SystemTime, UNIX_EPOCH}};
fn accepted(operation:u16,id:u64)->restore_broker_protocol::AcceptedRequest {
 let r=Request{version:VERSION,operation,request_id:id,session_id:0x1122_3344,nonce:0x5566_7788,payload:Vec::new()};
 Session::new(r.session_id,r.nonce).unwrap().accept(&r.encode().unwrap()).unwrap()
}
fn worker()->&'static std::path::Path { std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-bridge-fixture")) }
fn hang_worker()->&'static std::path::Path { std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-bridge-hang-fixture")) }
#[test] fn accepted_broker_ping_executes_shared_worker_stdio_loop_and_preserves_correlation() {
 let r=WorkerBridgeExchange::execute(accepted(OP_PING,51),worker()).unwrap();
 assert_eq!((r.request_id,r.session_id,r.nonce),(51,0x1122_3344,0x5566_7788)); assert_eq!(r.operation,0x8001); r.encode().unwrap();
}
#[test] fn unsupported_broker_status_is_rejected_before_worker_launch() {
 let p=std::env::current_dir().unwrap().join("not-a-worker-because-status-is-unsupported");
 assert!(matches!(WorkerBridgeExchange::execute(accepted(OP_STATUS,52),&p),Err(restore_worker_bridge::WorkerBridgeError::UnsupportedBrokerOperation)));
}
#[test] fn worker_spawn_failure_is_preserved_as_a_transport_error() {
 let p=std::env::current_dir().unwrap().join("not-a-real-restore-worker-binary");
 assert!(matches!(WorkerBridgeExchange::execute(accepted(OP_PING,53),&p),Err(restore_worker_bridge::WorkerBridgeError::WorkerTransport(TransportError::Spawn(_)))));
}
#[test] fn worker_timeout_is_propagated_through_the_bridge() {
 let r=WorkerBridgeExchange::execute_with_timeout(accepted(OP_PING,54),hang_worker(),Duration::from_millis(300));
 assert!(matches!(r,Err(restore_worker_bridge::WorkerBridgeError::WorkerTransport(TransportError::Timeout))));
}
#[test] fn pre_cancelled_worker_exchange_is_rejected_before_child_launch() {
 let c=WorkerCancellation::new(); c.cancel();
 let r=WorkerBridgeExchange::execute_cancellable(accepted(OP_PING,55),worker(),Duration::from_secs(5),&c);
 assert!(matches!(r,Err(restore_worker_bridge::WorkerBridgeError::WorkerTransport(TransportError::Cancelled))));
}
#[test] fn cancellation_is_signalled_only_after_child_confirms_request_receipt() {
 let n=SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos();
 let marker=std::env::temp_dir().join(format!("midsunday-worker-ready-{}-{n}",std::process::id()));
 let arg=marker.as_os_str(); let c=WorkerCancellation::new(); let signal=c.clone(); let watched=marker.clone(); let start=Instant::now();
 let canceller=std::thread::spawn(move||{let until=Instant::now()+Duration::from_secs(3); while Instant::now()<until {if watched.is_file(){signal.cancel();return true;} std::thread::sleep(Duration::from_millis(5));} signal.cancel();false});
 let r=WorkerBridgeExchange::execute_cancellable_with_fixture_args(accepted(OP_PING,56),hang_worker(),&[arg],Duration::from_secs(5),&c);
 let ready=canceller.join().unwrap(); let _=fs::remove_file(&marker);
 assert!(ready,"fixture must acknowledge request before cancellation");
 assert!(matches!(r,Err(restore_worker_bridge::WorkerBridgeError::WorkerTransport(TransportError::Cancelled))));
 assert!(start.elapsed()<Duration::from_secs(4));
}
