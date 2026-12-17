use restore_broker_protocol::{Request as BrokerRequest, Response as BrokerResponse, Session, OP_PING, VERSION};
use restore_worker_bridge::{WorkerBridgeError, WorkerBridgeExchange};
use midsunday_restore_worker_protocol::{
    decode_request as decode_worker_request, decode_response as decode_worker_response,
    encode_request as encode_worker_request, encode_response as encode_worker_response,
    Response as WorkerResponse, ResultCode,
};

fn broker_ping(request_id: u64) -> BrokerRequest {
    BrokerRequest { version: VERSION, operation: OP_PING, request_id,
        session_id: 0x1122_3344, nonce: 0x5566_7788, payload: Vec::new() }
}

#[test]
fn broker_worker_bridge_preserves_correlation_across_both_wire_codecs() {
    let original = broker_ping(41);
    let mut inbound = Session::new(original.session_id, original.nonce).unwrap();
    let accepted = inbound.accept(&original.encode().unwrap()).unwrap();
    let bridge = WorkerBridgeExchange::begin(accepted).unwrap();

    let worker_request = bridge.worker_request().clone();
    let worker_wire = encode_worker_request(&worker_request).unwrap();
    let decoded_worker_request = decode_worker_request(&worker_wire).unwrap();
    assert_eq!(decoded_worker_request, worker_request);

    let worker_response = WorkerResponse::for_request(&decoded_worker_request, ResultCode::Pong);
    let response_wire = encode_worker_response(&worker_response).unwrap();
    let decoded_worker_response = decode_worker_response(&response_wire).unwrap();

    let broker_response = bridge.complete(&decoded_worker_response).unwrap();
    let broker_wire = broker_response.encode().unwrap();
    let decoded_broker_response = BrokerResponse::decode(&broker_wire).unwrap();
    assert_eq!(decoded_broker_response.request_id, original.request_id);
    assert_eq!(decoded_broker_response.session_id, original.session_id);
    assert_eq!(decoded_broker_response.nonce, original.nonce);
    assert_eq!(decoded_broker_response.operation, 0x8001);
    assert_eq!(decoded_broker_response.validate_for(&original), Ok(()));
}

#[test]
fn bridge_rejects_worker_response_with_wrong_nonce_after_wire_decode() {
    let original = broker_ping(42);
    let accepted = Session::new(original.session_id, original.nonce).unwrap()
        .accept(&original.encode().unwrap()).unwrap();
    let bridge = WorkerBridgeExchange::begin(accepted).unwrap();
    let mut response = WorkerResponse::for_request(bridge.worker_request(), ResultCode::Pong);
    response.nonce[0] ^= 0x80;
    let decoded = decode_worker_response(&encode_worker_response(&response).unwrap()).unwrap();
    assert!(matches!(bridge.complete(&decoded),
        Err(WorkerBridgeError::InvalidWorkerResponse(
            midsunday_restore_worker_protocol::ProtocolError::ResponseMismatch))));
}

#[test]
fn bridge_rejects_worker_failure_result_after_wire_decode() {
    let original = broker_ping(43);
    let accepted = Session::new(original.session_id, original.nonce).unwrap()
        .accept(&original.encode().unwrap()).unwrap();
    let bridge = WorkerBridgeExchange::begin(accepted).unwrap();
    let response = WorkerResponse::for_request(bridge.worker_request(), ResultCode::InternalFailure);
    let decoded = decode_worker_response(&encode_worker_response(&response).unwrap()).unwrap();
    assert!(matches!(bridge.complete(&decoded),
        Err(WorkerBridgeError::InvalidWorkerResponse(
            midsunday_restore_worker_protocol::ProtocolError::UnexpectedResult))));
}

#[test]
fn malformed_worker_wire_response_is_rejected_before_bridge_completion() {
    let original = broker_ping(44);
    let accepted = Session::new(original.session_id, original.nonce).unwrap()
        .accept(&original.encode().unwrap()).unwrap();
    let bridge = WorkerBridgeExchange::begin(accepted).unwrap();
    let response = WorkerResponse::for_request(bridge.worker_request(), ResultCode::Pong);
    let mut wire = encode_worker_response(&response).unwrap();
    wire.push(b'x');
    assert_eq!(decode_worker_response(&wire),
        Err(midsunday_restore_worker_protocol::ProtocolError::MalformedMessage));
    drop(bridge);
}

#[test]
fn broker_session_rejects_cross_session_wire_request_before_bridge() {
    let original = broker_ping(45);
    let mut session = Session::new(original.session_id + 1, original.nonce).unwrap();
    assert_eq!(session.accept(&original.encode().unwrap()),
        Err(restore_broker_protocol::ProtocolError::WrongSession));
}
