use restore_broker_protocol::{AcceptedRequest, AuthorizedRequest, ProtocolError, Response, AuthorizedOperation};
use midsunday_restore_worker_protocol::{Request as WorkerRequest, Response as WorkerResponse, TransportError, WorkerCancellation, DEFAULT_WORKER_TIMEOUT};
#[cfg(feature = "test-fixtures")]
use std::ffi::OsStr;
use std::{path::Path, time::Duration};

#[derive(Debug)]
pub struct WorkerBridgeExchange { authorized_broker_request: AuthorizedRequest, worker_request: WorkerRequest }
#[derive(Debug)]
pub enum WorkerBridgeError {
    InvalidBrokerRequest(ProtocolError), UnsupportedBrokerOperation,
    WorkerRequestCreationFailed(midsunday_restore_worker_protocol::ProtocolError),
    InvalidWorkerResponse(midsunday_restore_worker_protocol::ProtocolError), WorkerTransport(TransportError),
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
    pub fn begin(accepted_request: AcceptedRequest) -> Result<Self, WorkerBridgeError> {
        let authorized_request = accepted_request.authorize().map_err(|error| {
            if error == ProtocolError::UnauthorizedOperation {
                WorkerBridgeError::UnsupportedBrokerOperation
            } else {
                WorkerBridgeError::InvalidBrokerRequest(error)
            }
        })?;
        if authorized_request.operation() != AuthorizedOperation::Ping {
            return Err(WorkerBridgeError::UnsupportedBrokerOperation);
        }
        let worker_request = WorkerRequest::new_ping().map_err(WorkerBridgeError::WorkerRequestCreationFailed)?;
        Ok(Self { authorized_broker_request: authorized_request, worker_request })
    }
    pub fn worker_request(&self) -> &WorkerRequest { &self.worker_request }
    pub fn complete(self, response: &WorkerResponse) -> Result<Response, WorkerBridgeError> {
        response.validate_for(&self.worker_request).map_err(WorkerBridgeError::InvalidWorkerResponse)?;
        Response::for_authorized_request(self.authorized_broker_request).map_err(WorkerBridgeError::InvalidBrokerRequest)
    }
    pub fn execute(request: AcceptedRequest, executable: &Path) -> Result<Response, WorkerBridgeError> {
        Self::execute_with_timeout(request, executable, DEFAULT_WORKER_TIMEOUT)
    }
    pub fn execute_with_timeout(request: AcceptedRequest, executable: &Path, timeout: Duration) -> Result<Response, WorkerBridgeError> {
        Self::execute_cancellable(request, executable, timeout, &WorkerCancellation::new())
    }
    pub fn execute_cancellable(request: AcceptedRequest, executable: &Path, timeout: Duration, cancellation: &WorkerCancellation) -> Result<Response, WorkerBridgeError> {
        Self::execute_with_worker_args(request, executable, &[], timeout, cancellation)
    }
    #[cfg(feature = "test-fixtures")]
    #[doc(hidden)]
    pub fn execute_cancellable_with_fixture_args(request: AcceptedRequest, executable: &Path, args: &[&OsStr], timeout: Duration, cancellation: &WorkerCancellation) -> Result<Response, WorkerBridgeError> {
        Self::execute_with_worker_args(request, executable, args, timeout, cancellation)
    }
    fn execute_with_worker_args(request: AcceptedRequest, executable: &Path, args: &[&std::ffi::OsStr], timeout: Duration, cancellation: &WorkerCancellation) -> Result<Response, WorkerBridgeError> {
        let exchange = Self::begin(request)?;
        let response = midsunday_restore_worker_protocol::exchange_with_worker_cancellable(executable, args, exchange.worker_request(), timeout, cancellation).map_err(WorkerBridgeError::WorkerTransport)?;
        exchange.complete(&response)
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use restore_broker_protocol::{Request, Session, VERSION, OP_PING, OP_STATUS};
    fn accepted(operation: u16, id: u64) -> AcceptedRequest {
        let r = Request { version: VERSION, operation, request_id: id, session_id: 42, nonce: 77, payload: Vec::new() };
        Session::new(42,77).unwrap().accept(&r.encode().unwrap()).unwrap()
    }
    #[test] fn bridge_maps_worker_ping_back_to_original_broker_correlation() {
        let x=WorkerBridgeExchange::begin(accepted(OP_PING,31)).unwrap(); let wr=x.worker_request().clone();
        let response=WorkerResponse::for_request(&wr,midsunday_restore_worker_protocol::ResultCode::Pong);
        let broker=x.complete(&response).unwrap(); assert_eq!((broker.request_id,broker.session_id,broker.nonce),(31,42,77));
    }
    #[test] fn bridge_rejects_status_without_fabricating_worker_semantics() {
        assert!(matches!(WorkerBridgeExchange::begin(accepted(OP_STATUS,32)),Err(WorkerBridgeError::UnsupportedBrokerOperation)));
    }
    #[test] fn bridge_rejects_worker_response_with_mismatched_nonce_or_result() {
        let x=WorkerBridgeExchange::begin(accepted(OP_PING,33)).unwrap();
        let mut r=WorkerResponse::for_request(x.worker_request(),midsunday_restore_worker_protocol::ResultCode::Pong); r.nonce[0]^=1;
        assert!(matches!(x.complete(&r),Err(WorkerBridgeError::InvalidWorkerResponse(midsunday_restore_worker_protocol::ProtocolError::ResponseMismatch))));
        let x=WorkerBridgeExchange::begin(accepted(OP_PING,34)).unwrap();
        let r=WorkerResponse::for_request(x.worker_request(),midsunday_restore_worker_protocol::ResultCode::InternalFailure);
        assert!(matches!(x.complete(&r),Err(WorkerBridgeError::InvalidWorkerResponse(midsunday_restore_worker_protocol::ProtocolError::UnexpectedResult))));
    }
}
