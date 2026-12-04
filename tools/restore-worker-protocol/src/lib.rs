//! Minimal, bounded, versioned protocol types for the Restore Worker prototype.
//!
//! This crate deliberately carries no filesystem paths, passwords, archive data,
//! database contents, shell commands, or arbitrary diagnostic strings. It is a
//! protocol contract only; it does not create IPC or an OS isolation boundary.

use rand::RngCore;
use serde::{Deserialize, Serialize};
use std::fmt;

pub const PROTOCOL_VERSION: u16 = 1;
pub const MAX_MESSAGE_BYTES: usize = 4 * 1024;

#[derive(Clone, Copy, Debug, Deserialize, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Operation {
    Ping,
    Shutdown,
}

#[derive(Clone, Copy, Debug, Deserialize, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum ResultCode {
    Pong,
    ShuttingDown,
    UnsupportedVersion,
    InvalidRequest,
    IsolationUnavailable,
    InternalFailure,
}

#[derive(Clone, Debug, Deserialize, PartialEq, Eq, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Request {
    pub version: u16,
    pub request_id: [u8; 16],
    pub nonce: [u8; 32],
    pub operation: Operation,
}

#[derive(Clone, Debug, Deserialize, PartialEq, Eq, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Response {
    pub version: u16,
    pub request_id: [u8; 16],
    pub nonce: [u8; 32],
    pub result: ResultCode,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ProtocolError {
    RandomUnavailable,
    MessageTooLarge,
    MalformedMessage,
    UnsupportedVersion,
    EmptyRequestId,
    EmptyNonce,
    ResponseMismatch,
}

impl fmt::Display for ProtocolError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        let message = match self {
            Self::RandomUnavailable => "secure random generation is unavailable",
            Self::MessageTooLarge => "protocol message exceeds the configured limit",
            Self::MalformedMessage => "protocol message is malformed or contains unknown fields",
            Self::UnsupportedVersion => "protocol version is unsupported",
            Self::EmptyRequestId => "request identifier must not be all zeroes",
            Self::EmptyNonce => "request nonce must not be all zeroes",
            Self::ResponseMismatch => "response does not match the active request",
        };
        formatter.write_str(message)
    }
}

impl std::error::Error for ProtocolError {}

impl Request {
    /// Create a Phase-A ping using OS-backed randomness for both correlation values.
    pub fn new_ping() -> Result<Self, ProtocolError> {
        let mut request_id = [0_u8; 16];
        let mut nonce = [0_u8; 32];
        let mut random = rand::rngs::OsRng;
        random
            .try_fill_bytes(&mut request_id)
            .map_err(|_| ProtocolError::RandomUnavailable)?;
        random
            .try_fill_bytes(&mut nonce)
            .map_err(|_| ProtocolError::RandomUnavailable)?;

        let request = Self {
            version: PROTOCOL_VERSION,
            request_id,
            nonce,
            operation: Operation::Ping,
        };
        request.validate()?;
        Ok(request)
    }

    pub fn validate(&self) -> Result<(), ProtocolError> {
        if self.version != PROTOCOL_VERSION {
            return Err(ProtocolError::UnsupportedVersion);
        }
        if self.request_id.iter().all(|byte| *byte == 0) {
            return Err(ProtocolError::EmptyRequestId);
        }
        if self.nonce.iter().all(|byte| *byte == 0) {
            return Err(ProtocolError::EmptyNonce);
        }
        Ok(())
    }
}

impl Response {
    pub fn for_request(request: &Request, result: ResultCode) -> Self {
        Self {
            version: request.version,
            request_id: request.request_id,
            nonce: request.nonce,
            result,
        }
    }

    /// Correlate a response to exactly one outstanding request.
    pub fn validate_for(&self, request: &Request) -> Result<(), ProtocolError> {
        if self.version != PROTOCOL_VERSION {
            return Err(ProtocolError::UnsupportedVersion);
        }
        if self.request_id != request.request_id || self.nonce != request.nonce {
            return Err(ProtocolError::ResponseMismatch);
        }
        Ok(())
    }
}

pub fn encode_request(request: &Request) -> Result<Vec<u8>, ProtocolError> {
    request.validate()?;
    encode_bounded(request)
}

pub fn decode_request(bytes: &[u8]) -> Result<Request, ProtocolError> {
    let request: Request = decode_bounded(bytes)?;
    request.validate()?;
    Ok(request)
}

pub fn encode_response(response: &Response) -> Result<Vec<u8>, ProtocolError> {
    if response.version != PROTOCOL_VERSION {
        return Err(ProtocolError::UnsupportedVersion);
    }
    encode_bounded(response)
}

pub fn decode_response(bytes: &[u8]) -> Result<Response, ProtocolError> {
    let response: Response = decode_bounded(bytes)?;
    if response.version != PROTOCOL_VERSION {
        return Err(ProtocolError::UnsupportedVersion);
    }
    Ok(response)
}

fn encode_bounded<T: Serialize>(value: &T) -> Result<Vec<u8>, ProtocolError> {
    let bytes = serde_json::to_vec(value).map_err(|_| ProtocolError::MalformedMessage)?;
    if bytes.len() > MAX_MESSAGE_BYTES {
        return Err(ProtocolError::MessageTooLarge);
    }
    Ok(bytes)
}

fn decode_bounded<T: for<'de> Deserialize<'de>>(bytes: &[u8]) -> Result<T, ProtocolError> {
    if bytes.len() > MAX_MESSAGE_BYTES {
        return Err(ProtocolError::MessageTooLarge);
    }
    serde_json::from_slice(bytes).map_err(|_| ProtocolError::MalformedMessage)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ping_round_trips_with_fresh_nonzero_correlation_values() {
        let request = Request::new_ping().expect("OS randomness should be available");
        assert!(request.request_id.iter().any(|byte| *byte != 0));
        assert!(request.nonce.iter().any(|byte| *byte != 0));
        let encoded = encode_request(&request).unwrap();
        assert!(encoded.len() <= MAX_MESSAGE_BYTES);
        assert_eq!(decode_request(&encoded).unwrap(), request);
    }

    #[test]
    fn response_must_match_both_request_id_and_nonce() {
        let request = Request::new_ping().unwrap();
        let response = Response::for_request(&request, ResultCode::Pong);
        response.validate_for(&request).unwrap();

        let mut stale = response.clone();
        stale.nonce[0] ^= 1;
        assert_eq!(
            stale.validate_for(&request),
            Err(ProtocolError::ResponseMismatch)
        );

        let mut unrelated = response;
        unrelated.request_id[0] ^= 1;
        assert_eq!(
            unrelated.validate_for(&request),
            Err(ProtocolError::ResponseMismatch)
        );
    }

    #[test]
    fn unsupported_versions_fail_closed() {
        let mut request = Request::new_ping().unwrap();
        request.version = PROTOCOL_VERSION + 1;
        assert_eq!(request.validate(), Err(ProtocolError::UnsupportedVersion));
        assert_eq!(encode_request(&request), Err(ProtocolError::UnsupportedVersion));
    }

    #[test]
    fn zero_identifiers_and_nonces_are_rejected() {
        let mut request = Request::new_ping().unwrap();
        request.request_id = [0; 16];
        assert_eq!(request.validate(), Err(ProtocolError::EmptyRequestId));

        let mut request = Request::new_ping().unwrap();
        request.nonce = [0; 32];
        assert_eq!(request.validate(), Err(ProtocolError::EmptyNonce));
    }

    #[test]
    fn unknown_fields_and_operations_are_rejected() {
        let request = Request::new_ping().unwrap();
        let mut json = String::from_utf8(encode_request(&request).unwrap()).unwrap();
        json.pop();
        json.push_str(",\"unexpected\":true}");
        assert_eq!(
            decode_request(json.as_bytes()),
            Err(ProtocolError::MalformedMessage)
        );

        let unknown_operation = br#"{"version":1,"request_id":[1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"nonce":[1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"operation":"run_shell"}"#;
        assert_eq!(
            decode_request(unknown_operation),
            Err(ProtocolError::MalformedMessage)
        );
    }

    #[test]
    fn oversized_messages_are_rejected_before_deserialization() {
        let oversized = vec![b' '; MAX_MESSAGE_BYTES + 1];
        assert_eq!(
            decode_request(&oversized),
            Err(ProtocolError::MessageTooLarge)
        );
    }

    #[test]
    fn protocol_has_no_path_or_secret_payload_fields() {
        let request = Request::new_ping().unwrap();
        let encoded = String::from_utf8(encode_request(&request).unwrap()).unwrap();
        assert!(!encoded.contains("path"));
        assert!(!encoded.contains("password"));
        assert!(!encoded.contains("secret"));
        assert!(!encoded.contains("command"));
    }
}


/// Errors returned by the real child-process transport.
#[derive(Debug)]
pub enum TransportError {
    Spawn(std::io::Error),
    Write(std::io::Error),
    Wait(std::io::Error),
    WorkerFailed,
    InvalidResponse(ProtocolError),
}

impl fmt::Display for TransportError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Spawn(_) => formatter.write_str("Restore Worker could not be started"),
            Self::Write(_) => formatter.write_str("Restore Worker request could not be sent"),
            Self::Wait(_) => formatter.write_str("Restore Worker process could not be collected"),
            Self::WorkerFailed => formatter.write_str("Restore Worker rejected the request or exited unsuccessfully"),
            Self::InvalidResponse(_) => formatter.write_str("Restore Worker returned an invalid response"),
        }
    }
}

impl std::error::Error for TransportError {}

/// Run one request against a dedicated child process.
///
/// The child receives exactly one bounded request over stdin and returns one
/// bounded response over stdout. Stderr is discarded so diagnostics cannot
/// contaminate the protocol channel. This is transport plumbing only: the
/// child runs under the current user's identity and is not sandboxed.
pub fn exchange_with_worker(
    executable: &std::path::Path,
    request: &Request,
) -> Result<Response, TransportError> {
    use std::io::Write;
    use std::process::{Command, Stdio};

    let payload = encode_request(request).map_err(TransportError::InvalidResponse)?;
    let mut child = Command::new(executable)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .map_err(TransportError::Spawn)?;

    let mut stdin = child.stdin.take().ok_or(TransportError::WorkerFailed)?;
    stdin.write_all(&payload).map_err(TransportError::Write)?;
    drop(stdin);

    let output = child.wait_with_output().map_err(TransportError::Wait)?;
    if !output.status.success() {
        return Err(TransportError::WorkerFailed);
    }

    let response = decode_response(&output.stdout).map_err(TransportError::InvalidResponse)?;
    response
        .validate_for(request)
        .map_err(TransportError::InvalidResponse)?;
    Ok(response)
}
