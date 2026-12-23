//! Narrow C ABI for the authenticated native Restore broker.
//!
//! This crate translates already-authenticated broker frames to the existing
//! Worker Bridge request and validates the worker reply. It never opens IPC,
//! creates processes, accesses files, or changes Windows security state.
//! The native SYSTEM broker remains solely responsible for peer authentication,
//! AppContainer process creation, explicit handle transfer, and Job containment.

use midsunday_restore_worker_protocol::{
    decode_response as decode_worker_response,
    encode_request as encode_worker_request,
    Response as WorkerResponse,
    MAX_MESSAGE_BYTES,
};
use restore_broker_protocol::{ProtocolError, SessionStream, MAX_FRAME_BYTES};
use restore_worker_bridge::WorkerBridgeExchange;
use std::{
    ffi::c_void,
    panic::{catch_unwind, AssertUnwindSafe},
    ptr,
    slice,
};

const STATUS_OK: i32 = 0;
const STATUS_NEED_MORE: i32 = 1;
const STATUS_INVALID_ARGUMENT: i32 = -1;
const STATUS_REJECTED: i32 = -2;
const STATUS_BUFFER_TOO_SMALL: i32 = -3;
const STATUS_NO_PENDING_REQUEST: i32 = -4;
const STATUS_PANIC: i32 = -5;

struct BrokerConnection {
    session: SessionStream,
    pending: Option<WorkerBridgeExchange>,
    poisoned: bool,
}

impl BrokerConnection {
    fn new() -> Result<(Self, u64, u64), ProtocolError> {
        let session = SessionStream::new_random()?;
        let (session_id, nonce) = session.session_values();
        Ok((Self { session, pending: None, poisoned: false }, session_id, nonce))
    }

    fn accept_request(&mut self, bytes: &[u8]) -> Result<Option<Vec<u8>>, i32> {
        if self.poisoned || self.pending.is_some() {
            return Err(STATUS_REJECTED);
        }
        if bytes.is_empty() || bytes.len() > MAX_FRAME_BYTES {
            self.poisoned = true;
            return Err(STATUS_REJECTED);
        }
        let (consumed, accepted) = self.session.push(bytes).map_err(|_| {
            self.poisoned = true;
            STATUS_REJECTED
        })?;
        if consumed != bytes.len() {
            self.poisoned = true;
            return Err(STATUS_REJECTED);
        }
        let Some(accepted) = accepted else {
            return Ok(None);
        };
        let exchange = WorkerBridgeExchange::begin(accepted).map_err(|_| {
            self.poisoned = true;
            STATUS_REJECTED
        })?;
        let worker_request = encode_worker_request(exchange.worker_request()).map_err(|_| {
            self.poisoned = true;
            STATUS_REJECTED
        })?;
        self.pending = Some(exchange);
        Ok(Some(worker_request))
    }

    fn complete_worker_response(&mut self, bytes: &[u8]) -> Result<Vec<u8>, i32> {
        if self.poisoned || bytes.is_empty() || bytes.len() > MAX_MESSAGE_BYTES {
            return Err(STATUS_REJECTED);
        }
        let exchange = self.pending.take().ok_or(STATUS_NO_PENDING_REQUEST)?;
        let response: WorkerResponse = decode_worker_response(bytes).map_err(|_| {
            self.poisoned = true;
            STATUS_REJECTED
        })?;
        let broker_response = exchange.complete(&response).map_err(|_| {
            self.poisoned = true;
            STATUS_REJECTED
        })?;
        broker_response.encode().map_err(|_| {
            self.poisoned = true;
            STATUS_REJECTED
        })
    }
}

fn copy_output(bytes: &[u8], output: *mut u8, capacity: usize, written: *mut usize) -> i32 {
    if output.is_null() || written.is_null() {
        return STATUS_INVALID_ARGUMENT;
    }
    unsafe { *written = 0; }
    if capacity < bytes.len() {
        unsafe { *written = bytes.len(); }
        return STATUS_BUFFER_TOO_SMALL;
    }
    unsafe {
        ptr::copy_nonoverlapping(bytes.as_ptr(), output, bytes.len());
        *written = bytes.len();
    }
    STATUS_OK
}

/// Create a per-connection protocol state after the native broker has
/// authenticated the named-pipe peer. Session values are correlation data,
/// not credentials. Returns null on failure.
#[no_mangle]
pub unsafe extern "C" fn midsunday_restore_bridge_create(
    session_id_out: *mut u64,
    nonce_out: *mut u64,
) -> *mut c_void {
    if session_id_out.is_null() || nonce_out.is_null() {
        return ptr::null_mut();
    }
    match catch_unwind(AssertUnwindSafe(BrokerConnection::new)) {
        Ok(Ok((connection, session_id, nonce))) => {
            unsafe {
                *session_id_out = session_id;
                *nonce_out = nonce;
            }
            Box::into_raw(Box::new(connection)).cast()
        }
        _ => ptr::null_mut(),
    }
}

/// Feed one bounded broker-protocol fragment. Returns STATUS_NEED_MORE until
/// one complete, session-valid request is available. On success, writes the
/// encoded Worker protocol request. Only one request may be outstanding.
#[no_mangle]
pub unsafe extern "C" fn midsunday_restore_bridge_accept_request(
    handle: *mut c_void,
    input: *const u8,
    input_len: usize,
    output: *mut u8,
    output_capacity: usize,
    output_written: *mut usize,
) -> i32 {
    if handle.is_null() || input.is_null() || input_len == 0 || output.is_null()
        || output_written.is_null()
    {
        return STATUS_INVALID_ARGUMENT;
    }
    if input_len > MAX_FRAME_BYTES {
        let connection = unsafe { &mut *handle.cast::<BrokerConnection>() };
        connection.poisoned = true;
        return STATUS_REJECTED;
    }
    match catch_unwind(AssertUnwindSafe(|| {
        let connection = unsafe { &mut *handle.cast::<BrokerConnection>() };
        let bytes = unsafe { slice::from_raw_parts(input, input_len) };
        match connection.accept_request(bytes) {
            Ok(None) => STATUS_NEED_MORE,
            Ok(Some(worker_request)) => {
                let status = copy_output(
                    &worker_request, output, output_capacity, output_written,
                );
                if status != STATUS_OK {
                    connection.poisoned = true;
                    connection.pending.take();
                }
                status
            },
            Err(status) => status,
        }
    })) {
        Ok(status) => status,
        Err(_) => STATUS_PANIC,
    }
}

/// Validate one Worker protocol response against the outstanding bridge
/// exchange, then write the correlated broker-protocol response.
#[no_mangle]
pub unsafe extern "C" fn midsunday_restore_bridge_complete_worker(
    handle: *mut c_void,
    input: *const u8,
    input_len: usize,
    output: *mut u8,
    output_capacity: usize,
    output_written: *mut usize,
) -> i32 {
    if handle.is_null() || input.is_null() || input_len == 0 || output.is_null()
        || output_written.is_null()
    {
        return STATUS_INVALID_ARGUMENT;
    }
    if input_len > MAX_MESSAGE_BYTES {
        let connection = unsafe { &mut *handle.cast::<BrokerConnection>() };
        connection.poisoned = true;
        return STATUS_REJECTED;
    }
    match catch_unwind(AssertUnwindSafe(|| {
        let connection = unsafe { &mut *handle.cast::<BrokerConnection>() };
        let bytes = unsafe { slice::from_raw_parts(input, input_len) };
        match connection.complete_worker_response(bytes) {
            Ok(response) => {
                let status = copy_output(&response, output, output_capacity, output_written);
                if status != STATUS_OK {
                    connection.poisoned = true;
                }
                status
            }
            Err(status) => status,
        }
    })) {
        Ok(status) => status,
        Err(_) => STATUS_PANIC,
    }
}

/// Destroy a connection created by midsunday_restore_bridge_create.
/// The caller must ensure no other thread is using the handle.
#[no_mangle]
pub unsafe extern "C" fn midsunday_restore_bridge_destroy(handle: *mut c_void) {
    if !handle.is_null() {
        let _ = catch_unwind(AssertUnwindSafe(|| unsafe {
            drop(Box::from_raw(handle.cast::<BrokerConnection>()));
        }));
    }
}

/// Stable status values for the native caller.
#[no_mangle]
pub extern "C" fn midsunday_restore_bridge_status_ok() -> i32 { STATUS_OK }
#[no_mangle]
pub extern "C" fn midsunday_restore_bridge_status_need_more() -> i32 { STATUS_NEED_MORE }
#[no_mangle]
pub extern "C" fn midsunday_restore_bridge_status_invalid_argument() -> i32 { STATUS_INVALID_ARGUMENT }
#[no_mangle]
pub extern "C" fn midsunday_restore_bridge_status_rejected() -> i32 { STATUS_REJECTED }
#[no_mangle]
pub extern "C" fn midsunday_restore_bridge_status_buffer_too_small() -> i32 { STATUS_BUFFER_TOO_SMALL }
#[no_mangle]
pub extern "C" fn midsunday_restore_bridge_status_no_pending_request() -> i32 { STATUS_NO_PENDING_REQUEST }
#[no_mangle]
pub extern "C" fn midsunday_restore_bridge_status_panic() -> i32 { STATUS_PANIC }

#[cfg(test)]
mod tests {
    use super::*;
    use midsunday_restore_worker_protocol::{
        decode_request as decode_worker_request, encode_response as encode_worker_response,
        ResultCode,
    };
    use restore_broker_protocol::{Request, Response, VERSION, OP_PING, OP_STATUS};

    fn connection() -> BrokerConnection {
        BrokerConnection::new().unwrap().0
    }

    fn broker_request(connection: &BrokerConnection, operation: u16, id: u64) -> Vec<u8> {
        let (session_id, nonce) = connection.session.session_values();
        Request {
            version: VERSION, operation, request_id: id,
            session_id, nonce, payload: Vec::new(),
        }.encode().unwrap()
    }

    #[test]
    fn ping_crosses_existing_worker_bridge_and_correlates_back() {
        let mut connection = connection();
        let input = broker_request(&connection, OP_PING, 41);
        let worker_bytes = connection.accept_request(&input).unwrap().unwrap();
        let worker_request = decode_worker_request(&worker_bytes).unwrap();
        let worker_response = WorkerResponse::for_request(&worker_request, ResultCode::Pong);
        let worker_response_bytes = encode_worker_response(&worker_response).unwrap();
        let broker_bytes = connection.complete_worker_response(&worker_response_bytes).unwrap();
        let broker_response = Response::decode(&broker_bytes).unwrap();
        assert_eq!(broker_response.operation, restore_broker_protocol::OP_PONG);
        assert_eq!(broker_response.request_id, 41);
        assert_eq!(broker_response.session_id, connection.session.session_values().0);
        assert_eq!(broker_response.nonce, connection.session.session_values().1);
    }

    #[test]
    fn unsupported_status_is_rejected_without_a_fabricated_response() {
        let mut connection = connection();
        let input = broker_request(&connection, OP_STATUS, 42);
        assert_eq!(connection.accept_request(&input), Err(STATUS_REJECTED));
        assert!(connection.poisoned);
    }

    #[test]
    fn malformed_worker_response_consumes_exchange_and_poisons_connection() {
        let mut connection = connection();
        let input = broker_request(&connection, OP_PING, 43);
        connection.accept_request(&input).unwrap().unwrap();
        assert_eq!(connection.complete_worker_response(b"not-json"), Err(STATUS_REJECTED));
        assert!(connection.poisoned);
        assert_eq!(connection.complete_worker_response(b"{}"), Err(STATUS_REJECTED));
    }

    #[test]
    fn replayed_broker_request_is_rejected() {
        let mut connection = connection();
        let input = broker_request(&connection, OP_PING, 44);
        let worker_bytes = connection.accept_request(&input).unwrap().unwrap();
        let worker_request = decode_worker_request(&worker_bytes).unwrap();
        let worker_response = WorkerResponse::for_request(&worker_request, ResultCode::Pong);
        let worker_response_bytes = encode_worker_response(&worker_response).unwrap();
        connection.complete_worker_response(&worker_response_bytes).unwrap();
        assert_eq!(connection.accept_request(&input), Err(STATUS_REJECTED));
        assert!(connection.poisoned);
    }
}
