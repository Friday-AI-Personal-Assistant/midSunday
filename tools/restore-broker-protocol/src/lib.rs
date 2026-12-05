//! Test-only, bounded request framing for the future Windows Restore broker.
//! This crate performs no I/O and exposes no filesystem, process, or Restore operation.

use std::collections::VecDeque;

pub const MAGIC: [u8; 4] = *b"MSRB";
pub const VERSION: u16 = 1;
pub const HEADER_LEN: usize = 36;
pub const MAX_PAYLOAD: usize = 64;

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
    WrongSession,
    ReplayedOrOutOfOrderRequest,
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
        let mut out = Vec::with_capacity(HEADER_LEN + self.payload.len());
        out.extend_from_slice(&MAGIC);
        out.extend_from_slice(&self.version.to_le_bytes());
        out.extend_from_slice(&self.operation.to_le_bytes());
        out.extend_from_slice(&(self.payload.len() as u32).to_le_bytes());
        out.extend_from_slice(&self.request_id.to_le_bytes());
        out.extend_from_slice(&self.session_id.to_le_bytes());
        out.extend_from_slice(&self.nonce.to_le_bytes());
        out.extend_from_slice(&self.payload);
        Ok(out)
    }

    pub fn decode(bytes: &[u8]) -> Result<Self, ProtocolError> {
        if bytes.len() < HEADER_LEN { return Err(ProtocolError::TruncatedHeader); }
        if bytes[0..4] != MAGIC { return Err(ProtocolError::BadMagic); }
        let version = u16::from_le_bytes([bytes[4], bytes[5]]);
        if version != VERSION { return Err(ProtocolError::UnsupportedVersion); }
        let operation = u16::from_le_bytes([bytes[6], bytes[7]]);
        let payload_len = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        if payload_len > MAX_PAYLOAD { return Err(ProtocolError::OversizedPayload); }
        if bytes.len() != HEADER_LEN + payload_len { return Err(ProtocolError::LengthMismatch); }
        let request = Self {
            version,
            operation,
            request_id: u64::from_le_bytes(bytes[12..20].try_into().unwrap()),
            session_id: u64::from_le_bytes(bytes[20..28].try_into().unwrap()),
            nonce: u64::from_le_bytes(bytes[28..36].try_into().unwrap()),
            payload: bytes[HEADER_LEN..].to_vec(),
        };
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
        1 | 2 if request.payload.is_empty() => Ok(()), // ping / fixed status probe
        1 | 2 => Err(ProtocolError::UnexpectedPayload),
        _ => Err(ProtocolError::UnknownOperation),
    }
}

/// Per-connection state. IDs must increase strictly; session values are supplied
/// by the future service. They are correlation values, NOT authentication secrets.
#[derive(Debug)]
pub struct Session {
    session_id: u64,
    nonce: u64,
    last_request_id: u64,
    accepted: VecDeque<u64>,
}

impl Session {
    pub fn new(session_id: u64, nonce: u64) -> Result<Self, ProtocolError> {
        if session_id == 0 || nonce == 0 {
            return Err(ProtocolError::ZeroSessionValue);
        }
        Ok(Self { session_id, nonce, last_request_id: 0, accepted: VecDeque::new() })
    }

    pub fn accept(&mut self, bytes: &[u8]) -> Result<Request, ProtocolError> {
        let request = Request::decode(bytes)?;
        if request.session_id != self.session_id || request.nonce != self.nonce {
            return Err(ProtocolError::WrongSession);
        }
        if request.request_id <= self.last_request_id {
            return Err(ProtocolError::ReplayedOrOutOfOrderRequest);
        }
        self.last_request_id = request.request_id;
        self.accepted.push_back(request.request_id);
        if self.accepted.len() > 128 { self.accepted.pop_front(); }
        Ok(request)
    }

    pub fn accepted_count(&self) -> usize { self.accepted.len() }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn request(id: u64) -> Request {
        Request { version: VERSION, operation: 1, request_id: id,
            session_id: 42, nonce: 77, payload: vec![] }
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
    fn accepts_monotonic_ids_and_rejects_duplicate_or_replay() {
        let mut session = Session::new(42, 77).unwrap();
        assert_eq!(session.accept(&request(1).encode().unwrap()).unwrap().request_id, 1);
        assert_eq!(session.accept(&request(2).encode().unwrap()).unwrap().request_id, 2);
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
    fn session_requires_nonzero_correlation_values() {
        assert_eq!(Session::new(0, 1).err(), Some(ProtocolError::ZeroSessionValue));
        assert_eq!(Session::new(1, 0).err(), Some(ProtocolError::ZeroSessionValue));
    }
}
