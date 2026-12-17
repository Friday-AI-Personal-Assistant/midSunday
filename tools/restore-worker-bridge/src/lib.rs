//! Process-level adapter between the test-only broker protocol and Restore Worker.
//!
//! This crate owns worker process orchestration. It does not implement broker IPC,
//! authenticate peers, expose Restore operations, or enable production Restore.

use restore_broker_protocol::{AcceptedRequest, ProtocolError, Response, OP_PING};
use midsunday_restore_worker_protocol::{
    Request as WorkerRequest, Response as WorkerResponse, TransportError,
    WorkerCancellation, DEFAULT_WORKER_TIMEOUT,
};
use std::path::Path;
use std::time::Duration;

/// Explicit, single-exchange adapter between the broker's fixed-frame ping
/// contract and the worker's bounded JSON ping contract. Correlation values
/// remain independent and are mapped only for this exchange.
#[derive(Debug)]
pub struct WorkerBridgeExchange {
    accepted_broker_request: AcceptedRequest,
    worker_request: WorkerRequest,
}

#[derive(Debug)]
pub enum WorkerBridgeError {
    InvalidBrokerRequest(ProtocolError),
    UnsupportedBrokerOperation,
    WorkerRequestCreationFailed(midsunday_restore_worker_protocol::ProtocolError),
    InvalidWorkerResponse(midsunday_restore_worker_protocol::ProtocolError),
    WorkerTransport(TransportError),
}

impl std::fmt::Display for WorkerBridgeError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::InvalidBrokerRequest(_) => f.write_str("broker request is invalid"),
            Self::UnsupportedBrokerOperation => f.write_str("broker operation has no worker equivalent"),
            Self::WorkerRequestCreationFailed(_) => f.write_str("worker request could not be created"),
            Self::InvalidWorkerResponse(_) => f.write_str("worker response is invalid for this broker exchange"),
            Self::WorkerTransport(_) => f.write_str("Restore Worker transport failed"),
        }
    }
}
impl std::error::Error for WorkerBridgeError {}

impl WorkerBridgeExchange {
    /// Begin a supported broker ping using a request already accepted by its session.
    pub fn begin(accepted_request: AcceptedRequest) -> Result<Self, WorkerBridgeError> {
        if accepted_request.request().operation != OP_PING {
            return Err(WorkerBridgeError::UnsupportedBrokerOperation);
        }
        let worker_request = WorkerRequest::new_ping()
            .map_err(WorkerBridgeError::WorkerRequestCreationFailed)?;
        Ok(Self { accepted_broker_request: accepted_request, worker_request })
    }

    /// The worker-side request that must be sent through the bounded transport.
    pub fn worker_request(&self) -> &WorkerRequest { &self.worker_request }

    /// Validate one worker response and translate it to the original broker correlation.
    pub fn complete(self, worker_response: &WorkerResponse) -> Result<Response, WorkerBridgeError> {
        worker_response.validate_for(&self.worker_request)
            .map_err(WorkerBridgeError::InvalidWorkerResponse)?;
        Response::for_accepted_request(self.accepted_broker_request)
            .map_err(WorkerBridgeError::InvalidBrokerRequest)
    }

    /// Execute the accepted broker ping with the worker transport's default deadline.
    pub fn execute(accepted_request: AcceptedRequest, executable: &Path)
        -> Result<Response, WorkerBridgeError> {
        Self::execute_with_timeout(accepted_request, executable, DEFAULT_WORKER_TIMEOUT)
    }

    /// Execute one exchange with an explicit worker deadline.
    pub fn execute_with_timeout(accepted_request: AcceptedRequest, executable: &Path, timeout: Duration)
        -> Result<Response, WorkerBridgeError> {
        Self::execute_cancellable(accepted_request, executable, timeout, &WorkerCancellation::new())
    }

    /// Execute one exchange with bounded timeout and cooperative cancellation.
    pub fn execute_cancellable(accepted_request: AcceptedRequest, executable: &Path,
        timeout: Duration, cancellation: &WorkerCancellation) -> Result<Response, WorkerBridgeError> {
        let exchange = Self::begin(accepted_request)?;
        let worker_response = midsunday_restore_worker_protocol::exchange_with_worker_cancellable(
            executable, &[], exchange.worker_request(), timeout, cancellation,
        ).map_err(WorkerBridgeError::WorkerTransport)?;
        exchange.complete(&worker_response)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use restore_broker_protocol::{Request, Session, VERSION, OP_STATUS};
    use midsunday_restore_worker_protocol::Operation;

    fn accepted(operation: u16, id: u64) -> AcceptedRequest {
        let request = Request { version: VERSION, operation, request_id: id,
            session_id: 42, nonce: 77, payload: Vec::new() };
        Session::new(42, 77).unwrap().accept(&request.encode().unwrap()).unwrap()
    }

    #[test]
    fn bridge_maps_worker_ping_back_to_original_broker_correlation() {
        let exchange = WorkerBridgeExchange::begin(accepted(OP_PING, 31)).unwrap();
        let worker_request = exchange.worker_request().clone();
        let worker_response = WorkerResponse::for_request(&worker_request,
            midsunday_restore_worker_protocol::ResultCode::Pong);
        let broker_response = exchange.complete(&worker_response).unwrap();
        assert_eq!((broker_response.request_id, broker_response.session_id, broker_response.nonce),
            (31, 42, 77));
    }

    #[test]
    fn bridge_rejects_status_without_fabricating_worker_semantics() {
        assert!(matches!(WorkerBridgeExchange::begin(accepted(OP_STATUS, 32)),
            Err(WorkerBridgeError::UnsupportedBrokerOperation)));
    }

    #[test]
    fn bridge_rejects_worker_response_with_mismatched_nonce_or_result() {
        let exchange = WorkerBridgeExchange::begin(accepted(OP_PING, 33)).unwrap();
        let mut response = WorkerResponse::for_request(exchange.worker_request(),
            midsunday_restore_worker_protocol::ResultCode::Pong);
        response.nonce[0] ^= 1;
        assert!(matches!(exchange.complete(&response),
            Err(WorkerBridgeError::InvalidWorkerResponse(
                midsunday_restore_worker_protocol::ProtocolError::ResponseMismatch))));
        let exchange = WorkerBridgeExchange::begin(accepted(OP_PING, 34)).unwrap();
        let response = WorkerResponse::for_request(exchange.worker_request(),
            midsunday_restore_worker_protocol::ResultCode::InternalFailure);
        assert!(matches!(exchange.complete(&response),
            Err(WorkerBridgeError::InvalidWorkerResponse(
                midsunday_restore_worker_protocol::ProtocolError::UnexpectedResult))));
    }
}
