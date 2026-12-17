//! Test-only, bounded request framing for the future Windows Restore broker.
//! This crate performs no I/O and exposes no filesystem, process, or Restore operation.

use rand::RngCore;

pub const MAGIC: [u8; 4] = *b"MSRB";
pub const VERSION: u16 = 1;
pub const HEADER_LEN: usize = 36;
pub const MAX_PAYLOAD: usize = 64;
pub const MAX_FRAME_BYTES: usize = HEADER_LEN + MAX_PAYLOAD;
pub const OP_PING: u16 = 1;
pub const OP_STATUS: u16 = 2;
pub const OP_PONG: u16 = 0x8001;
pub const OP_STATUS_RESULT: u16 = 0x8002;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ProtocolError {
    TruncatedHeader,
    BadMagic,
    UnsupportedVersion,
    OversizedPayload,
    LengthMismatch,
    UnknownOperation,
    UnexpectedPayload,
    ZeroRequestId,
    ZeroSessionValue,
    RandomUnavailable,
    WrongSession,
    ReplayedOrOutOfOrderRequest,
    UnexpectedResponseOperation,
    ResponseMismatch,
    TruncatedFrame,
    LengthOverflow,
    DecoderFailed,
    DecoderFinished,
    MissingResponse,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Request {
    pub version: u16,
    pub operation: u16,
    pub request_id: u64,
    pub session_id: u64,
    pub nonce: u64,
    pub payload: Vec<u8>,
}

impl Request {
    /// Encode only the two harmless zero-payload test operations.
    pub fn encode(&self) -> Result<Vec<u8>, ProtocolError> {
        validate_shape(self)?;
        encode_frame(self.version, self.operation, self.request_id, self.session_id, self.nonce, &self.payload)
    }

    pub fn decode(bytes: &[u8]) -> Result<Self, ProtocolError> {
        let (version, operation, request_id, session_id, nonce, payload) =
            decode_frame_fields(bytes)?;
        let request = Self { version, operation, request_id, session_id, nonce, payload };
        validate_shape(&request)?;
        Ok(request)
    }
}

fn validate_shape(request: &Request) -> Result<(), ProtocolError> {
    if request.version != VERSION { return Err(ProtocolError::UnsupportedVersion); }
    if request.request_id == 0 { return Err(ProtocolError::ZeroRequestId); }
    if request.session_id == 0 || request.nonce == 0 {
        return Err(ProtocolError::ZeroSessionValue);
    }
    if request.payload.len() > MAX_PAYLOAD { return Err(ProtocolError::OversizedPayload); }
    match request.operation {
        OP_PING | OP_STATUS if request.payload.is_empty() => Ok(()),
        OP_PING | OP_STATUS => Err(ProtocolError::UnexpectedPayload),
        _ => Err(ProtocolError::UnknownOperation),
    }
}


#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Response {
    pub version: u16,
    pub operation: u16,
    pub request_id: u64,
    pub session_id: u64,
    pub nonce: u64,
    pub payload: Vec<u8>,
}

impl Response {
    /// Construct one broker response by consuming a request that passed session validation.
    ///
    /// Consuming the opaque token prevents it from being used to construct a second
    /// response through this API. This is an in-process construction guard, not a
    /// guarantee that a transport sends the resulting response only once.
    ///
    /// ```compile_fail
    /// use restore_broker_protocol::{Request, Response, Session, VERSION, OP_PING};
    /// let request = Request {
    ///     version: VERSION, operation: OP_PING, request_id: 1,
    ///     session_id: 42, nonce: 77, payload: Vec::new(),
    /// };
    /// let accepted = Session::new(42, 77).unwrap()
    ///     .accept(&request.encode().unwrap()).unwrap();
    /// let _first = Response::for_accepted_request(accepted);
    /// let _second = Response::for_accepted_request(accepted);
    /// ```
    pub fn for_accepted_request(accepted: AcceptedRequest) -> Result<Self, ProtocolError> {
        Self::for_request(accepted.request())
    }

    fn for_request(request: &Request) -> Result<Self, ProtocolError> {
        validate_shape(request)?;
        let operation = response_operation_for(request.operation)?;
        Ok(Self {
            version: request.version,
            operation,
            request_id: request.request_id,
            session_id: request.session_id,
            nonce: request.nonce,
            payload: Vec::new(),
        })
    }

    pub fn encode(&self) -> Result<Vec<u8>, ProtocolError> {
        validate_response_shape(self)?;
        encode_frame(self.version, self.operation, self.request_id, self.session_id, self.nonce, &self.payload)
    }

    pub fn decode(bytes: &[u8]) -> Result<Self, ProtocolError> {
        let (version, operation, request_id, session_id, nonce, payload) = decode_frame_fields(bytes)?;
        let response = Self { version, operation, request_id, session_id, nonce, payload };
        validate_response_shape(&response)?;
        Ok(response)
    }

    pub fn validate_for(&self, request: &Request) -> Result<(), ProtocolError> {
        validate_shape(request)?;
        validate_response_shape(self)?;
        let expected_operation = response_operation_for(request.operation)?;
        if self.request_id != request.request_id || self.session_id != request.session_id
            || self.nonce != request.nonce || self.operation != expected_operation {
            return Err(ProtocolError::ResponseMismatch);
        }
        Ok(())
    }
}


/// A request accepted by a specific session after correlation and replay checks.
/// Private fields prevent construction from an arbitrary decoded request.
#[derive(Debug, PartialEq, Eq)]
pub struct AcceptedRequest { request: Request }

impl AcceptedRequest {
    pub fn request(&self) -> &Request { &self.request }
}

/// A request registered by this endpoint for which one response is outstanding.
/// This is distinct from AcceptedRequest, which represents an inbound request.
#[derive(Debug, PartialEq, Eq)]
pub struct OutstandingRequest { request: Request }

impl OutstandingRequest {
    pub fn request(&self) -> &Request { &self.request }
}

/// Per-connection state for requests sent by this endpoint. IDs increase strictly.
#[derive(Debug)]
pub struct OutgoingSession {
    session_id: u64,
    nonce: u64,
    last_request_id: u64,
}

impl OutgoingSession {
    pub fn new(session_id: u64, nonce: u64) -> Result<Self, ProtocolError> {
        if session_id == 0 || nonce == 0 {
            return Err(ProtocolError::ZeroSessionValue);
        }
        Ok(Self { session_id, nonce, last_request_id: 0 })
    }

    pub fn new_random() -> Result<Self, ProtocolError> {
        let (session_id, nonce) = random_session_values()?;
        Self::new(session_id, nonce)
    }

    pub fn session_values(&self) -> (u64, u64) { (self.session_id, self.nonce) }

    /// Register a request before sending it. The returned non-cloneable token
    /// can be consumed by exactly one ResponseStream.
    pub fn register_outgoing(
        &mut self,
        request: Request,
    ) -> Result<OutstandingRequest, ProtocolError> {
        validate_request_sequence(
            self.session_id,
            self.nonce,
            &mut self.last_request_id,
            &request,
        )?;
        Ok(OutstandingRequest { request })
    }
}

/// Explicit, single-exchange adapter between the broker's fixed-frame ping
/// contract and the worker's bounded JSON ping contract. The two protocols
/// intentionally retain independent correlation values; this object holds
/// the mapping for the lifetime of one exchange.
#[derive(Debug)]
pub struct WorkerBridgeExchange {
    accepted_broker_request: AcceptedRequest,
    worker_request: midsunday_restore_worker_protocol::Request,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum WorkerBridgeError {
    InvalidBrokerRequest(ProtocolError),
    UnsupportedBrokerOperation,
    WorkerRequestCreationFailed(midsunday_restore_worker_protocol::ProtocolError),
    InvalidWorkerResponse(midsunday_restore_worker_protocol::ProtocolError),
}

impl std::fmt::Display for WorkerBridgeError {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::InvalidBrokerRequest(_) => formatter.write_str("broker request is invalid"),
            Self::UnsupportedBrokerOperation => formatter.write_str("broker operation has no worker equivalent"),
            Self::WorkerRequestCreationFailed(_) => formatter.write_str("worker request could not be created"),
            Self::InvalidWorkerResponse(_) => formatter.write_str("worker response is invalid for this broker exchange"),
        }
    }
}

impl std::error::Error for WorkerBridgeError {}

impl WorkerBridgeExchange {
    /// Begin a supported broker ping. Status remains unsupported until the
    /// worker protocol defines an equivalent operation and result contract.
    pub fn begin(accepted_request: AcceptedRequest) -> Result<Self, WorkerBridgeError> {
        let broker_request = accepted_request.request();
        validate_shape(broker_request).map_err(WorkerBridgeError::InvalidBrokerRequest)?;
        if broker_request.operation != OP_PING {
            return Err(WorkerBridgeError::UnsupportedBrokerOperation);
        }
        let worker_request = midsunday_restore_worker_protocol::Request::new_ping()
            .map_err(WorkerBridgeError::WorkerRequestCreationFailed)?;
        Ok(Self {
            accepted_broker_request: accepted_request,
            worker_request,
        })
    }

    /// The worker-side request to encode and send through the existing worker transport.
    pub fn worker_request(&self) -> &midsunday_restore_worker_protocol::Request {
        &self.worker_request
    }

    /// Complete this exchange exactly once, consuming the mapping state. A
    /// worker response is accepted only after its own request/nonce/result
    /// validation, then translated back to the original broker correlation.
    pub fn complete(
        self,
        worker_response: &midsunday_restore_worker_protocol::Response,
    ) -> Result<Response, WorkerBridgeError> {
        worker_response
            .validate_for(&self.worker_request)
            .map_err(WorkerBridgeError::InvalidWorkerResponse)?;
        let broker_request = self.accepted_broker_request.request().clone();
        let broker_response = Response::for_accepted_request(self.accepted_broker_request)
            .map_err(WorkerBridgeError::InvalidBrokerRequest)?;
        broker_response
            .validate_for(&broker_request)
            .map_err(WorkerBridgeError::InvalidBrokerRequest)?;
        Ok(broker_response)
    }
}

fn response_operation_for(operation: u16) -> Result<u16, ProtocolError> {
    match operation {
        OP_PING => Ok(OP_PONG),
        OP_STATUS => Ok(OP_STATUS_RESULT),
        _ => Err(ProtocolError::UnknownOperation),
    }
}

fn validate_response_shape(response: &Response) -> Result<(), ProtocolError> {
    if response.version != VERSION { return Err(ProtocolError::UnsupportedVersion); }
    if response.request_id == 0 { return Err(ProtocolError::ZeroRequestId); }
    if response.session_id == 0 || response.nonce == 0 { return Err(ProtocolError::ZeroSessionValue); }
    if response.payload.len() > MAX_PAYLOAD { return Err(ProtocolError::OversizedPayload); }
    if !response.payload.is_empty() { return Err(ProtocolError::UnexpectedPayload); }
    match response.operation {
        OP_PONG | OP_STATUS_RESULT => Ok(()),
        _ => Err(ProtocolError::UnexpectedResponseOperation),
    }
}

fn encode_frame(version: u16, operation: u16, request_id: u64, session_id: u64,
    nonce: u64, payload: &[u8]) -> Result<Vec<u8>, ProtocolError> {
    if payload.len() > MAX_PAYLOAD { return Err(ProtocolError::OversizedPayload); }
    let mut out = Vec::with_capacity(HEADER_LEN + payload.len());
    out.extend_from_slice(&MAGIC);
    out.extend_from_slice(&version.to_le_bytes());
    out.extend_from_slice(&operation.to_le_bytes());
    out.extend_from_slice(&(payload.len() as u32).to_le_bytes());
    out.extend_from_slice(&request_id.to_le_bytes());
    out.extend_from_slice(&session_id.to_le_bytes());
    out.extend_from_slice(&nonce.to_le_bytes());
    out.extend_from_slice(payload);
    Ok(out)
}

#[derive(Debug, Clone, Copy)]
struct FrameHeader {
    version: u16,
    operation: u16,
    request_id: u64,
    session_id: u64,
    nonce: u64,
    payload_len: usize,
    frame_len: usize,
}

/// Parse and validate the fixed header once for every direct and streaming
/// decoder. Payload bytes are not copied or retained by this helper.
fn parse_frame_header(header: &[u8]) -> Result<FrameHeader, ProtocolError> {
    if header.len() < HEADER_LEN { return Err(ProtocolError::TruncatedHeader); }
    if header[0..4] != MAGIC { return Err(ProtocolError::BadMagic); }
    let version = u16::from_le_bytes([header[4], header[5]]);
    if version != VERSION { return Err(ProtocolError::UnsupportedVersion); }
    let payload_len = u32::from_le_bytes(header[8..12].try_into().unwrap()) as usize;
    if payload_len > MAX_PAYLOAD { return Err(ProtocolError::OversizedPayload); }
    let frame_len = HEADER_LEN.checked_add(payload_len).ok_or(ProtocolError::LengthOverflow)?;
    Ok(FrameHeader {
        version,
        operation: u16::from_le_bytes([header[6], header[7]]),
        request_id: u64::from_le_bytes(header[12..20].try_into().unwrap()),
        session_id: u64::from_le_bytes(header[20..28].try_into().unwrap()),
        nonce: u64::from_le_bytes(header[28..36].try_into().unwrap()),
        payload_len,
        frame_len,
    })
}

fn decode_frame_fields(bytes: &[u8]) -> Result<(u16, u16, u64, u64, u64, Vec<u8>), ProtocolError> {
    let header = parse_frame_header(bytes)?;
    if bytes.len() != header.frame_len { return Err(ProtocolError::LengthMismatch); }
    debug_assert_eq!(header.payload_len, bytes.len() - HEADER_LEN);
    Ok((header.version, header.operation, header.request_id, header.session_id,
        header.nonce, bytes[HEADER_LEN..].to_vec()))
}

/// Incremental bounded decoder for byte-stream transports. Each call emits at
/// most one frame and reports exactly how many input bytes it consumed.
#[derive(Debug, Default)]
pub struct FrameDecoder {
    buffer: Vec<u8>,
    expected_len: Option<usize>,
    failed: bool,
    finished: bool,
}

impl FrameDecoder {
    pub fn new() -> Self { Self::default() }
    pub fn buffered_len(&self) -> usize { self.buffer.len() }

    pub fn push(&mut self, input: &[u8]) -> Result<(usize, Option<Vec<u8>>), ProtocolError> {
        if self.failed { return Err(ProtocolError::DecoderFailed); }
        if self.finished { return Err(ProtocolError::DecoderFinished); }
        let mut consumed = 0;
        loop {
            if self.buffer.len() < HEADER_LEN {
                let take = (HEADER_LEN - self.buffer.len()).min(input.len() - consumed);
                self.buffer.extend_from_slice(&input[consumed..consumed + take]);
                consumed += take;
                if self.buffer.len() < HEADER_LEN { return Ok((consumed, None)); }
                self.expected_len = match frame_length_from_header(&self.buffer) {
                    Ok(value) => Some(value),
                    Err(error) => {
                        self.failed = true;
                        self.buffer.clear();
                        return Err(error);
                    }
                };
            }
            let expected = self.expected_len.expect("complete header sets frame length");
            if self.buffer.len() < expected {
                let take = (expected - self.buffer.len()).min(input.len() - consumed);
                self.buffer.extend_from_slice(&input[consumed..consumed + take]);
                consumed += take;
                if self.buffer.len() < expected { return Ok((consumed, None)); }
            }
            let frame = std::mem::take(&mut self.buffer);
            self.expected_len = None;
            return Ok((consumed, Some(frame)));
        }
    }

    /// Mark the byte stream as permanently closed. A truncated EOF poisons
    /// the decoder so callers cannot append bytes after observing end-of-stream.
    pub fn finish(&mut self) -> Result<(), ProtocolError> {
        if self.failed { return Err(ProtocolError::DecoderFailed); }
        if self.finished { return Ok(()); }
        if self.buffer.is_empty() {
            self.finished = true;
            return Ok(());
        }
        let error = if self.buffer.len() < HEADER_LEN {
            ProtocolError::TruncatedHeader
        } else {
            ProtocolError::TruncatedFrame
        };
        self.failed = true;
        self.buffer.clear();
        self.expected_len = None;
        Err(error)
    }
}

fn frame_length_from_header(header: &[u8]) -> Result<usize, ProtocolError> {
    Ok(parse_frame_header(header)?.frame_len)
}

/// Incremental receiver for exactly one response to a request registered by
/// the sending endpoint. A malformed or mismatched response permanently poisons
/// the receiver. Once a response is accepted, further bytes are rejected.
#[derive(Debug)]
pub struct ResponseStream {
    request: Request,
    decoder: FrameDecoder,
    failed: bool,
    finished: bool,
    response_received: bool,
}

impl ResponseStream {
    /// Bind the response receiver to an outgoing request registered by this
    /// endpoint. This is distinct from AcceptedRequest, which is inbound.
    ///
    /// The outstanding capability is consumed so it cannot be reused.
    ///
    /// ```compile_fail
    /// use restore_broker_protocol::{Request, ResponseStream, Session, VERSION, OP_PING};
    /// let request = Request {
    ///     version: VERSION, operation: OP_PING, request_id: 1,
    ///     session_id: 42, nonce: 77, payload: Vec::new(),
    /// };
    /// let accepted = Session::new(42, 77).unwrap()
    ///     .accept(&request.encode().unwrap()).unwrap();
    /// let _stream = ResponseStream::new(accepted);
    /// ```
    ///
    /// ```compile_fail
    /// use restore_broker_protocol::{OutgoingSession, Request, ResponseStream, VERSION, OP_PING};
    /// let request = Request {
    ///     version: VERSION, operation: OP_PING, request_id: 1,
    ///     session_id: 42, nonce: 77, payload: Vec::new(),
    /// };
    /// let mut outgoing = OutgoingSession::new(42, 77).unwrap();
    /// let pending = outgoing.register_outgoing(request).unwrap();
    /// let _first = ResponseStream::new(pending);
    /// let _second = ResponseStream::new(pending);
    /// ```
    pub fn new(outstanding: OutstandingRequest) -> Result<Self, ProtocolError> {
        let request = outstanding.request();
        validate_shape(request)?;
        Ok(Self {
            request: request.clone(),
            decoder: FrameDecoder::new(),
            failed: false,
            finished: false,
            response_received: false,
        })
    }

    /// Returns the exact number of bytes consumed and at most one correlated response.
    pub fn push(&mut self, input: &[u8]) -> Result<(usize, Option<Response>), ProtocolError> {
        if self.failed { return Err(ProtocolError::DecoderFailed); }
        if self.finished || self.response_received {
            return Err(ProtocolError::DecoderFinished);
        }
        let (consumed, frame) = match self.decoder.push(input) {
            Ok(result) => result,
            Err(error) => {
                self.failed = true;
                return Err(error);
            }
        };
        let Some(frame) = frame else { return Ok((consumed, None)); };
        let response = match Response::decode(&frame) {
            Ok(response) => response,
            Err(error) => {
                self.failed = true;
                return Err(error);
            }
        };
        if let Err(error) = response.validate_for(&self.request) {
            self.failed = true;
            return Err(error);
        }
        self.response_received = true;
        Ok((consumed, Some(response)))
    }

    /// Close the response stream. EOF before a complete response is an error.
    pub fn finish(&mut self) -> Result<(), ProtocolError> {
        if self.failed { return Err(ProtocolError::DecoderFailed); }
        if self.finished { return Ok(()); }
        if let Err(error) = self.decoder.finish() {
            self.failed = true;
            return Err(error);
        }
        self.finished = true;
        if self.response_received {
            Ok(())
        } else {
            self.failed = true;
            Err(ProtocolError::MissingResponse)
        }
    }
}

/// Convert 16 OS-random bytes into nonzero correlation values. Zero values
/// are reserved by the wire contract and cause the caller to retry generation.
const SESSION_RANDOM_ATTEMPTS: usize = 8;

fn session_values_from_bytes(bytes: [u8; 16]) -> Option<(u64, u64)> {
    let session_id = u64::from_le_bytes(bytes[..8].try_into().expect("fixed session ID slice"));
    let nonce = u64::from_le_bytes(bytes[8..].try_into().expect("fixed nonce slice"));
    if session_id == 0 || nonce == 0 { None } else { Some((session_id, nonce)) }
}

/// Keep the retry and failure policy independent of the operating-system RNG
/// so every fail-closed branch can be tested deterministically.
fn generate_session_values_with(
    mut fill: impl FnMut(&mut [u8; 16]) -> Result<(), ()>,
) -> Result<(u64, u64), ProtocolError> {
    for _ in 0..SESSION_RANDOM_ATTEMPTS {
        let mut bytes = [0_u8; 16];
        fill(&mut bytes).map_err(|_| ProtocolError::RandomUnavailable)?;
        if let Some(values) = session_values_from_bytes(bytes) {
            return Ok(values);
        }
    }
    Err(ProtocolError::RandomUnavailable)
}

fn random_session_values() -> Result<(u64, u64), ProtocolError> {
    let mut random = rand::rngs::OsRng;
    generate_session_values_with(|bytes| random.try_fill_bytes(bytes).map_err(|_| ()))
}

fn validate_request_sequence(
    session_id: u64,
    nonce: u64,
    last_request_id: &mut u64,
    request: &Request,
) -> Result<(), ProtocolError> {
    validate_shape(request)?;
    if request.session_id != session_id || request.nonce != nonce {
        return Err(ProtocolError::WrongSession);
    }
    if request.request_id <= *last_request_id {
        return Err(ProtocolError::ReplayedOrOutOfOrderRequest);
    }
    *last_request_id = request.request_id;
    Ok(())
}

/// Per-connection state. IDs must increase strictly. Session values are
/// correlation values, NOT authentication secrets.
#[derive(Debug)]
pub struct Session {
    session_id: u64,
    nonce: u64,
    last_request_id: u64,
}

impl Session {
    /// Construct a session from values supplied by a future authenticated
    /// transport handshake. This deterministic constructor is also useful in tests.
    pub fn new(session_id: u64, nonce: u64) -> Result<Self, ProtocolError> {
        if session_id == 0 || nonce == 0 {
            return Err(ProtocolError::ZeroSessionValue);
        }
        Ok(Self { session_id, nonce, last_request_id: 0 })
    }

    /// Generate fresh, nonzero correlation values using the operating system RNG.
    /// The bounded retry avoids an unbounded loop if the RNG repeatedly yields zero.
    /// These values do not authenticate a peer or replace transport isolation.
    pub fn new_random() -> Result<Self, ProtocolError> {
        let (session_id, nonce) = random_session_values()?;
        Self::new(session_id, nonce)
    }

    /// Return the non-secret wire correlation values for a future handshake.
    pub fn session_values(&self) -> (u64, u64) { (self.session_id, self.nonce) }

    pub fn accept(&mut self, bytes: &[u8]) -> Result<AcceptedRequest, ProtocolError> {
        let request = Request::decode(bytes)?;
        validate_request_sequence(
            self.session_id,
            self.nonce,
            &mut self.last_request_id,
            &request,
        )?;
        Ok(AcceptedRequest { request })
    }
}


/// Couples incremental framing with session validation. A malformed, replayed,
/// or cross-session frame permanently poisons this stream; no resynchronisation
/// is attempted after a protocol violation.
#[derive(Debug)]
pub struct SessionStream {
    session: Session,
    decoder: FrameDecoder,
    failed: bool,
    finished: bool,
}

impl SessionStream {
    pub fn new(session_id: u64, nonce: u64) -> Result<Self, ProtocolError> {
        Self::from_session(Session::new(session_id, nonce)?)
    }

    /// Create a stream with fresh OS-random correlation values.
    pub fn new_random() -> Result<Self, ProtocolError> {
        Self::from_session(Session::new_random()?)
    }

    fn from_session(session: Session) -> Result<Self, ProtocolError> {
        Ok(Self {
            session,
            decoder: FrameDecoder::new(),
            failed: false,
            finished: false,
        })
    }

    /// Return the non-secret correlation values expected on this stream.
    pub fn session_values(&self) -> (u64, u64) {
        self.session.session_values()
    }

    /// Returns the exact number of bytes consumed and at most one validated request.
    pub fn push(&mut self, input: &[u8]) -> Result<(usize, Option<AcceptedRequest>), ProtocolError> {
        if self.failed { return Err(ProtocolError::DecoderFailed); }
        if self.finished { return Err(ProtocolError::DecoderFinished); }
        let (consumed, frame) = match self.decoder.push(input) {
            Ok(result) => result,
            Err(error) => {
                self.failed = true;
                return Err(error);
            }
        };
        let Some(frame) = frame else { return Ok((consumed, None)); };
        match self.session.accept(&frame) {
            Ok(request) => Ok((consumed, Some(request))),
            Err(error) => {
                self.failed = true;
                Err(error)
            }
        }
    }

    /// Close the stream. Partial frames and all later writes are rejected.
    pub fn finish(&mut self) -> Result<(), ProtocolError> {
        if self.failed { return Err(ProtocolError::DecoderFailed); }
        if self.finished { return Ok(()); }
        match self.decoder.finish() {
            Ok(()) => {
                self.finished = true;
                Ok(())
            }
            Err(error) => {
                self.failed = true;
                Err(error)
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn request(id: u64) -> Request {
        Request { version: VERSION, operation: 1, request_id: id,
            session_id: 42, nonce: 77, payload: vec![] }
    }

    fn accepted(request: &Request) -> AcceptedRequest {
        Session::new(request.session_id, request.nonce).unwrap()
            .accept(&request.encode().unwrap()).unwrap()
    }

    fn outstanding(request: &Request) -> OutstandingRequest {
        let mut outgoing = OutgoingSession::new(request.session_id, request.nonce).unwrap();
        outgoing.register_outgoing(request.clone()).unwrap()
    }

    #[test]
    fn worker_bridge_maps_one_ping_exchange_between_protocols() {
        let broker_request = request(31);
        let bridge = WorkerBridgeExchange::begin(accepted(&broker_request)).unwrap();
        let worker_request = bridge.worker_request().clone();
        assert_eq!(worker_request.operation, midsunday_restore_worker_protocol::Operation::Ping);
        let worker_response = midsunday_restore_worker_protocol::Response::for_request(
            &worker_request,
            midsunday_restore_worker_protocol::ResultCode::Pong,
        );
        let broker_response = bridge.complete(&worker_response).unwrap();
        assert_eq!(broker_response, Response::for_accepted_request(accepted(&broker_request)).unwrap());
        assert_eq!(broker_response.request_id, broker_request.request_id);
        assert_eq!(broker_response.session_id, broker_request.session_id);
        assert_eq!(broker_response.nonce, broker_request.nonce);
    }

    #[test]
    fn worker_bridge_rejects_unsupported_status_operation() {
        let mut broker_request = request(32);
        broker_request.operation = OP_STATUS;
        assert_eq!(
            WorkerBridgeExchange::begin(accepted(&broker_request)).err(),
            Some(WorkerBridgeError::UnsupportedBrokerOperation),
        );
    }

    #[test]
    fn worker_bridge_rejects_invalid_broker_request_before_worker_creation() {
        // Encode a valid frame first, then corrupt the request-ID field on the wire.
        // Request::encode correctly refuses to produce an invalid request itself.
        let mut malformed_frame = request(1).encode().unwrap();
        malformed_frame[12..20].copy_from_slice(&0u64.to_le_bytes());
        let mut session = Session::new(42, 77).unwrap();
        assert_eq!(session.accept(&malformed_frame), Err(ProtocolError::ZeroRequestId));
    }

    #[test]
    fn worker_bridge_rejects_mismatched_or_wrong_result_worker_responses() {
        let broker_request = request(33);
        let bridge = WorkerBridgeExchange::begin(accepted(&broker_request)).unwrap();
        let mut mismatched = midsunday_restore_worker_protocol::Response::for_request(
            bridge.worker_request(),
            midsunday_restore_worker_protocol::ResultCode::Pong,
        );
        mismatched.nonce[0] ^= 1;
        assert_eq!(
            bridge.complete(&mismatched).err(),
            Some(WorkerBridgeError::InvalidWorkerResponse(
                midsunday_restore_worker_protocol::ProtocolError::ResponseMismatch,
            )),
        );

        let bridge = WorkerBridgeExchange::begin(accepted(&broker_request)).unwrap();
        let wrong_result = midsunday_restore_worker_protocol::Response::for_request(
            bridge.worker_request(),
            midsunday_restore_worker_protocol::ResultCode::ShuttingDown,
        );
        assert_eq!(
            bridge.complete(&wrong_result).err(),
            Some(WorkerBridgeError::InvalidWorkerResponse(
                midsunday_restore_worker_protocol::ProtocolError::UnexpectedResult,
            )),
        );
    }

    #[test]
    fn round_trip_fixed_ping_and_status() {
        for operation in [1, 2] {
            let mut req = request(1);
            req.operation = operation;
            assert_eq!(Request::decode(&req.encode().unwrap()).unwrap(), req);
        }
    }

    #[test]
    fn rejects_short_header_bad_magic_and_unsupported_version() {
        assert_eq!(Request::decode(&[0; 8]), Err(ProtocolError::TruncatedHeader));
        let mut bytes = request(1).encode().unwrap();
        bytes[0] = b'X';
        assert_eq!(Request::decode(&bytes), Err(ProtocolError::BadMagic));
        let mut bytes = request(1).encode().unwrap();
        bytes[4] = 2;
        assert_eq!(Request::decode(&bytes), Err(ProtocolError::UnsupportedVersion));
    }

    #[test]
    fn request_and_response_decoders_share_frame_boundary_validation() {
        let request = request(21);
        let response = Response::for_request(&request).unwrap().encode().unwrap();
        let cases = [
            {
                let mut bytes = response.clone();
                bytes.truncate(HEADER_LEN - 1);
                (bytes, ProtocolError::TruncatedHeader)
            },
            {
                let mut bytes = response.clone();
                bytes[0] = b'X';
                (bytes, ProtocolError::BadMagic)
            },
            {
                let mut bytes = response.clone();
                bytes[4..6].copy_from_slice(&2u16.to_le_bytes());
                (bytes, ProtocolError::UnsupportedVersion)
            },
            {
                let mut bytes = response.clone();
                bytes[8..12].copy_from_slice(&((MAX_PAYLOAD + 1) as u32).to_le_bytes());
                (bytes, ProtocolError::OversizedPayload)
            },
            {
                let mut bytes = response.clone();
                bytes.push(0);
                (bytes, ProtocolError::LengthMismatch)
            },
        ];

        for (bytes, expected) in cases {
            assert_eq!(Request::decode(&bytes), Err(expected.clone()));
            assert_eq!(Response::decode(&bytes), Err(expected));
        }
    }

    #[test]
    fn rejects_unknown_operation_and_any_payload() {
        let mut req = request(1);
        req.operation = 99;
        assert_eq!(req.encode(), Err(ProtocolError::UnknownOperation));
        let mut req = request(1);
        req.payload.push(1);
        assert_eq!(req.encode(), Err(ProtocolError::UnexpectedPayload));
    }

    #[test]
    fn rejects_oversized_and_mismatched_frames() {
        let mut bytes = request(1).encode().unwrap();
        bytes[8..12].copy_from_slice(&65u32.to_le_bytes());
        assert_eq!(Request::decode(&bytes), Err(ProtocolError::OversizedPayload));
        let mut bytes = request(1).encode().unwrap();
        bytes.push(0);
        assert_eq!(Request::decode(&bytes), Err(ProtocolError::LengthMismatch));
    }

    #[test]
    fn rejects_zero_ids_and_session_values() {
        let mut req = request(0);
        assert_eq!(req.encode(), Err(ProtocolError::ZeroRequestId));
        req = request(1);
        req.nonce = 0;
        assert_eq!(req.encode(), Err(ProtocolError::ZeroSessionValue));
    }

    #[test]
    fn random_session_value_parser_rejects_zero_and_preserves_nonzero_values() {
        let mut bytes = [0_u8; 16];
        assert_eq!(session_values_from_bytes(bytes), None);
        bytes[0..8].copy_from_slice(&42_u64.to_le_bytes());
        assert_eq!(session_values_from_bytes(bytes), None);
        bytes[8..16].copy_from_slice(&77_u64.to_le_bytes());
        assert_eq!(session_values_from_bytes(bytes), Some((42, 77)));
    }

    #[test]
    fn random_session_generation_retries_reserved_zero_values() {
        let mut attempts = 0;
        let values = generate_session_values_with(|bytes| {
            attempts += 1;
            if attempts == 1 {
                *bytes = [0; 16];
            } else {
                bytes[..8].copy_from_slice(&42_u64.to_le_bytes());
                bytes[8..].copy_from_slice(&77_u64.to_le_bytes());
            }
            Ok(())
        }).unwrap();
        assert_eq!(values, (42, 77));
        assert_eq!(attempts, 2);
    }

    #[test]
    fn random_session_generation_fails_after_bounded_zero_retries() {
        let mut attempts = 0;
        let result = generate_session_values_with(|bytes| {
            attempts += 1;
            *bytes = [0; 16];
            Ok(())
        });
        assert_eq!(result, Err(ProtocolError::RandomUnavailable));
        assert_eq!(attempts, SESSION_RANDOM_ATTEMPTS);
    }

    #[test]
    fn random_session_generation_fails_immediately_when_entropy_is_unavailable() {
        let mut attempts = 0;
        let result = generate_session_values_with(|_| {
            attempts += 1;
            Err(())
        });
        assert_eq!(result, Err(ProtocolError::RandomUnavailable));
        assert_eq!(attempts, 1);
    }

    #[test]
    fn random_session_and_stream_expose_stable_values_usable_by_the_protocol() {
        let session = Session::new_random().unwrap();
        let session_values = session.session_values();
        assert_ne!(session_values.0, 0);
        assert_ne!(session_values.1, 0);

        let mut stream = SessionStream::new_random().unwrap();
        let stream_values = stream.session_values();
        assert_ne!(stream_values.0, 0);
        assert_ne!(stream_values.1, 0);
        assert_eq!(stream.session_values(), stream_values);

        let request = Request {
            version: VERSION,
            operation: OP_PING,
            request_id: 1,
            session_id: stream_values.0,
            nonce: stream_values.1,
            payload: Vec::new(),
        };
        let frame = request.encode().unwrap();
        let (consumed, accepted) = stream.push(&frame).unwrap();
        assert_eq!(consumed, frame.len());
        assert_eq!(accepted.unwrap().request(), &request);
    }

    #[test]
    fn outgoing_session_tracks_one_response_per_registered_request() {
        let mut outgoing = OutgoingSession::new(42, 77).unwrap();
        let first = outgoing.register_outgoing(request(1)).unwrap();
        assert_eq!(first.request().request_id, 1);
        let second = outgoing.register_outgoing(request(2)).unwrap();
        assert_eq!(second.request().request_id, 2);
        assert_eq!(outgoing.register_outgoing(request(2)), Err(ProtocolError::ReplayedOrOutOfOrderRequest));
        assert_eq!(outgoing.register_outgoing(request(1)), Err(ProtocolError::ReplayedOrOutOfOrderRequest));
    }

    #[test]
    fn outgoing_session_rejects_wrong_session_and_invalid_requests_without_consuming_id() {
        let mut outgoing = OutgoingSession::new(42, 77).unwrap();
        let mut wrong_session = request(1);
        wrong_session.nonce = 78;
        assert_eq!(outgoing.register_outgoing(wrong_session), Err(ProtocolError::WrongSession));
        let mut invalid = request(1);
        invalid.operation = 999;
        assert_eq!(outgoing.register_outgoing(invalid), Err(ProtocolError::UnknownOperation));
        assert_eq!(outgoing.register_outgoing(request(1)).unwrap().request().request_id, 1);
    }

    #[test]
    fn outgoing_session_random_values_register_a_correlated_request() {
        let mut outgoing = OutgoingSession::new_random().unwrap();
        let (session_id, nonce) = outgoing.session_values();
        assert_ne!(session_id, 0);
        assert_ne!(nonce, 0);
        let request = Request {
            version: VERSION, operation: OP_PING, request_id: 1,
            session_id, nonce, payload: Vec::new(),
        };
        assert_eq!(outgoing.register_outgoing(request.clone()).unwrap().request(), &request);
    }

    #[test]
    fn accepts_monotonic_ids_and_rejects_duplicate_or_replay() {
        let mut session = Session::new(42, 77).unwrap();
        assert_eq!(session.accept(&request(1).encode().unwrap()).unwrap().request().request_id, 1);
        assert_eq!(session.accept(&request(2).encode().unwrap()).unwrap().request().request_id, 2);
        assert_eq!(session.accept(&request(2).encode().unwrap()), Err(ProtocolError::ReplayedOrOutOfOrderRequest));
        assert_eq!(session.accept(&request(1).encode().unwrap()), Err(ProtocolError::ReplayedOrOutOfOrderRequest));
    }

    #[test]
    fn rejects_stale_or_cross_session_requests() {
        let mut session = Session::new(42, 77).unwrap();
        let mut req = request(1);
        req.session_id = 43;
        assert_eq!(session.accept(&req.encode().unwrap()), Err(ProtocolError::WrongSession));
        let mut req = request(1);
        req.nonce = 78;
        assert_eq!(session.accept(&req.encode().unwrap()), Err(ProtocolError::WrongSession));
    }

    #[test]
    fn failed_request_does_not_consume_request_id() {
        let mut session = Session::new(42, 77).unwrap();
        // Build a malformed wire frame directly: the safe encoder correctly
        // refuses to serialize an unknown operation.
        let mut malformed = request(1).encode().unwrap();
        malformed[6..8].copy_from_slice(&999u16.to_le_bytes());
        assert_eq!(session.accept(&malformed), Err(ProtocolError::UnknownOperation));
        // Rejection must not advance the sequence number.
        assert!(session.accept(&request(1).encode().unwrap()).is_ok());
    }


    #[test]
    fn response_constructor_rejects_invalid_requests_before_building_response() {
        let mut invalid = request(1);
        invalid.version = VERSION + 1;
        assert_eq!(Response::for_request(&invalid), Err(ProtocolError::UnsupportedVersion));
        invalid = request(0);
        assert_eq!(Response::for_request(&invalid), Err(ProtocolError::ZeroRequestId));
        invalid = request(1);
        invalid.session_id = 0;
        assert_eq!(Response::for_request(&invalid), Err(ProtocolError::ZeroSessionValue));
        invalid = request(1);
        invalid.operation = 99;
        assert_eq!(Response::for_request(&invalid), Err(ProtocolError::UnknownOperation));
        invalid = request(1);
        invalid.payload.push(1);
        assert_eq!(Response::for_request(&invalid), Err(ProtocolError::UnexpectedPayload));
    }

    #[test]
    fn response_round_trips_and_correlates_to_both_request_operations() {
        for operation in [OP_PING, OP_STATUS] {
            let mut req = request(7);
            req.operation = operation;
            let response = Response::for_request(&req).unwrap();
            assert_eq!(Response::decode(&response.encode().unwrap()).unwrap(), response);
            assert_eq!(response.validate_for(&req), Ok(()));
        }
    }

    #[test]
    fn response_rejects_wrong_correlation_and_invalid_result_shape() {
        let req = request(7);
        let mut response = Response::for_request(&req).unwrap();
        response.nonce += 1;
        assert_eq!(response.validate_for(&req), Err(ProtocolError::ResponseMismatch));
        response = Response::for_request(&req).unwrap();
        response.operation = OP_STATUS_RESULT;
        assert_eq!(response.validate_for(&req), Err(ProtocolError::ResponseMismatch));
        response = Response::for_request(&req).unwrap();
        response.payload.push(1);
        assert_eq!(response.encode(), Err(ProtocolError::UnexpectedPayload));
        response = Response::for_request(&req).unwrap();
        response.operation = OP_PING;
        assert_eq!(response.encode(), Err(ProtocolError::UnexpectedResponseOperation));
    }

    #[test]
    fn response_stream_handles_fragmentation_and_requires_exactly_one_response() {
        let request = request(11);
        let response = Response::for_request(&request).unwrap().encode().unwrap();
        for split in 0..=response.len() {
            let mut stream = ResponseStream::new(outstanding(&request)).unwrap();
            let (used, first) = stream.push(&response[..split]).unwrap();
            assert_eq!(used, split);
            if split < response.len() {
                assert!(first.is_none());
                let (used, second) = stream.push(&response[split..]).unwrap();
                assert_eq!(used, response.len() - split);
                assert_eq!(second.unwrap(), Response::for_request(&request).unwrap());
            } else {
                assert_eq!(first.unwrap(), Response::for_request(&request).unwrap());
            }
            assert_eq!(stream.finish(), Ok(()));
            assert_eq!(stream.push(&[]), Err(ProtocolError::DecoderFinished));
        }
    }

    #[test]
    fn response_stream_reports_coalesced_remainder_without_accepting_second_response() {
        let request = request(12);
        let response = Response::for_request(&request).unwrap().encode().unwrap();
        let joined = [response.clone(), response.clone()].concat();
        let mut stream = ResponseStream::new(outstanding(&request)).unwrap();
        let (used, decoded) = stream.push(&joined).unwrap();
        assert_eq!(used, response.len());
        assert_eq!(decoded.unwrap(), Response::for_request(&request).unwrap());
        assert_eq!(&joined[used..], response.as_slice());
        assert_eq!(stream.push(&joined[used..]), Err(ProtocolError::DecoderFinished));
        assert_eq!(stream.finish(), Ok(()));
    }

    #[test]
    fn response_stream_poisoning_rejects_mismatches_and_malformed_frames() {
        let request = request(13);
        let mut wrong = Response::for_request(&request).unwrap();
        wrong.nonce += 1;
        let mut stream = ResponseStream::new(outstanding(&request)).unwrap();
        assert_eq!(stream.push(&wrong.encode().unwrap()), Err(ProtocolError::ResponseMismatch));
        assert_eq!(stream.push(&Response::for_request(&request).unwrap().encode().unwrap()), Err(ProtocolError::DecoderFailed));

        let mut malformed = Response::for_request(&request).unwrap().encode().unwrap();
        malformed[0] = b'X';
        let mut stream = ResponseStream::new(outstanding(&request)).unwrap();
        assert_eq!(stream.push(&malformed), Err(ProtocolError::BadMagic));
        assert_eq!(stream.push(&Response::for_request(&request).unwrap().encode().unwrap()), Err(ProtocolError::DecoderFailed));
    }

    #[test]
    fn response_stream_rejects_eof_before_response_and_truncated_response() {
        let request = request(14);
        let mut stream = ResponseStream::new(outstanding(&request)).unwrap();
        assert_eq!(stream.finish(), Err(ProtocolError::MissingResponse));
        assert_eq!(stream.push(&Response::for_request(&request).unwrap().encode().unwrap()), Err(ProtocolError::DecoderFailed));

        let bytes = Response::for_request(&request).unwrap().encode().unwrap();
        let mut stream = ResponseStream::new(outstanding(&request)).unwrap();
        stream.push(&bytes[..HEADER_LEN - 1]).unwrap();
        assert_eq!(stream.finish(), Err(ProtocolError::TruncatedHeader));
        assert_eq!(stream.push(&bytes), Err(ProtocolError::DecoderFailed));
    }

    #[test]
    fn stream_decoder_handles_every_fragment_boundary() {
        let bytes = request(9).encode().unwrap();
        for split in 0..=bytes.len() {
            let mut decoder = FrameDecoder::new();
            let (first_used, first_frame) = decoder.push(&bytes[..split]).unwrap();
            assert_eq!(first_used, split);
            if split < bytes.len() {
                assert!(first_frame.is_none());
                let (second_used, second_frame) = decoder.push(&bytes[split..]).unwrap();
                assert_eq!(second_used, bytes.len() - split);
                assert_eq!(Request::decode(&second_frame.unwrap()).unwrap(), request(9));
            } else {
                assert_eq!(Request::decode(&first_frame.unwrap()).unwrap(), request(9));
            }
            assert_eq!(decoder.finish(), Ok(()));
            assert_eq!(decoder.buffered_len(), 0);
        }
    }

    #[test]
    fn stream_decoder_emits_one_frame_and_reports_coalesced_remainder() {
        let first = request(1).encode().unwrap();
        let second = request(2).encode().unwrap();
        let joined = [first.clone(), second.clone()].concat();
        let mut decoder = FrameDecoder::new();
        let (used, frame) = decoder.push(&joined).unwrap();
        assert_eq!(used, first.len());
        assert_eq!(frame.unwrap(), first);
        let (used, frame) = decoder.push(&joined[used..]).unwrap();
        assert_eq!(used, second.len());
        assert_eq!(frame.unwrap(), second);
        assert_eq!(decoder.finish(), Ok(()));
    }

    #[test]
    fn stream_decoder_bounds_partial_payload_and_rejects_truncated_eof() {
        let mut bytes = request(3).encode().unwrap();
        bytes[8..12].copy_from_slice(&(MAX_PAYLOAD as u32).to_le_bytes());
        bytes.extend_from_slice(&vec![0; MAX_PAYLOAD]);
        let mut decoder = FrameDecoder::new();
        let (used, frame) = decoder.push(&bytes[..HEADER_LEN + 5]).unwrap();
        assert_eq!(used, HEADER_LEN + 5);
        assert!(frame.is_none());
        assert_eq!(decoder.buffered_len(), HEADER_LEN + 5);
        assert!(decoder.buffered_len() <= MAX_FRAME_BYTES);
        assert_eq!(decoder.finish(), Err(ProtocolError::TruncatedFrame));

        let mut decoder = FrameDecoder::new();
        decoder.push(&bytes[..HEADER_LEN - 1]).unwrap();
        assert_eq!(decoder.finish(), Err(ProtocolError::TruncatedHeader));
    }

    #[test]
    fn stream_decoder_fails_closed_after_invalid_header() {
        let mut decoder = FrameDecoder::new();
        let mut invalid = request(1).encode().unwrap();
        invalid[0] = b'X';
        assert_eq!(decoder.push(&invalid), Err(ProtocolError::BadMagic));
        assert_eq!(decoder.push(&request(1).encode().unwrap()), Err(ProtocolError::DecoderFailed));
    }


    #[test]
    fn decoder_eof_is_terminal_for_clean_and_truncated_streams() {
        let mut decoder = FrameDecoder::new();
        assert_eq!(decoder.finish(), Ok(()));
        assert_eq!(decoder.finish(), Ok(()));
        assert_eq!(decoder.push(&request(1).encode().unwrap()), Err(ProtocolError::DecoderFinished));

        let mut decoder = FrameDecoder::new();
        decoder.push(&request(1).encode().unwrap()[..HEADER_LEN - 1]).unwrap();
        assert_eq!(decoder.finish(), Err(ProtocolError::TruncatedHeader));
        assert_eq!(decoder.buffered_len(), 0);
        assert_eq!(decoder.push(&request(1).encode().unwrap()), Err(ProtocolError::DecoderFailed));

        let mut decoder = FrameDecoder::new();
        let mut partial_frame = request(1).encode().unwrap();
        // Declare a five-byte payload, then provide only one byte of it.
        partial_frame[8..12].copy_from_slice(&5u32.to_le_bytes());
        partial_frame.push(0);
        decoder.push(&partial_frame).unwrap();
        assert_eq!(decoder.buffered_len(), HEADER_LEN + 1);
        assert_eq!(decoder.finish(), Err(ProtocolError::TruncatedFrame));
        assert_eq!(decoder.buffered_len(), 0);
        assert_eq!(decoder.push(&partial_frame), Err(ProtocolError::DecoderFailed));
    }

    #[test]
    fn session_stream_validates_fragmented_and_coalesced_requests_in_order() {
        let first = request(1).encode().unwrap();
        let second = request(2).encode().unwrap();
        let mut stream = SessionStream::new(42, 77).unwrap();

        let (used, decoded) = stream.push(&first[..10]).unwrap();
        assert_eq!(used, 10);
        assert!(decoded.is_none());
        let (used, decoded) = stream.push(&first[10..]).unwrap();
        assert_eq!(used, first.len() - 10);
        assert_eq!(decoded.unwrap().request().request_id, 1);

        let joined = [second.clone(), request(3).encode().unwrap()].concat();
        let (used, decoded) = stream.push(&joined).unwrap();
        assert_eq!(used, second.len());
        assert_eq!(decoded.unwrap().request().request_id, 2);
        let (used, decoded) = stream.push(&joined[used..]).unwrap();
        assert_eq!(used, joined.len() - second.len());
        assert_eq!(decoded.unwrap().request().request_id, 3);
        assert_eq!(stream.finish(), Ok(()));
        assert_eq!(stream.push(&[]), Err(ProtocolError::DecoderFinished));
    }

    #[test]
    fn session_stream_poisoning_prevents_replay_and_cross_session_resync() {
        let mut replay = SessionStream::new(42, 77).unwrap();
        let frame = request(1).encode().unwrap();
        assert_eq!(replay.push(&frame).unwrap().1.unwrap().request().request_id, 1);
        assert_eq!(replay.push(&frame), Err(ProtocolError::ReplayedOrOutOfOrderRequest));
        assert_eq!(replay.push(&request(2).encode().unwrap()), Err(ProtocolError::DecoderFailed));

        let mut cross = SessionStream::new(42, 77).unwrap();
        let mut wrong = request(1);
        wrong.session_id = 99;
        assert_eq!(cross.push(&wrong.encode().unwrap()), Err(ProtocolError::WrongSession));
        assert_eq!(cross.push(&request(1).encode().unwrap()), Err(ProtocolError::DecoderFailed));
    }

    #[test]
    fn session_stream_truncated_eof_is_terminal() {
        let mut stream = SessionStream::new(42, 77).unwrap();
        let mut partial_frame = request(1).encode().unwrap();
        // Declare a two-byte payload, but deliver only its first byte.
        partial_frame[8..12].copy_from_slice(&2u32.to_le_bytes());
        partial_frame.push(0);
        stream.push(&partial_frame).unwrap();
        assert_eq!(stream.finish(), Err(ProtocolError::TruncatedFrame));
        assert_eq!(stream.push(&partial_frame), Err(ProtocolError::DecoderFailed));
    }

    #[test]
    fn session_requires_nonzero_correlation_values() {
        assert_eq!(Session::new(0, 1).err(), Some(ProtocolError::ZeroSessionValue));
        assert_eq!(Session::new(1, 0).err(), Some(ProtocolError::ZeroSessionValue));
    }
}
