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

/// Best-effort cleanup for every parent-side failure after spawn. Always reap
/// the direct child before joining the stdout reader so the reader can observe
/// EOF and release its thread.
fn terminate_child_and_join(
    child: &mut std::process::Child,
    request_writer: Option<std::thread::JoinHandle<std::io::Result<()>>>,
    output_reader: Option<std::thread::JoinHandle<std::io::Result<Vec<u8>>>>,
) {
    let _ = child.kill();
    let _ = child.wait();
    // Killing the child closes its pipe ends, allowing a blocked parent-side
    // request writer to finish before its thread is joined.
    if let Some(writer) = request_writer {
        let _ = writer.join();
    }
    if let Some(reader) = output_reader {
        let _ = reader.join();
    }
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
    fn child_output_capture_retains_only_one_byte_over_the_protocol_limit() {
        let noisy = vec![b'x'; MAX_MESSAGE_BYTES * 1024];
        let retained = read_bounded_output(std::io::Cursor::new(noisy))
            .expect("in-memory output stream should be readable");
        assert_eq!(retained.len(), MAX_MESSAGE_BYTES + 1);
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


/// Read a child output stream to EOF while retaining no more than one byte
/// beyond the protocol limit. The extra byte is enough to prove the response
/// was oversized; remaining bytes are drained and discarded to avoid pipe
/// deadlock without allowing unbounded memory growth.
fn read_bounded_output<R: std::io::Read>(mut reader: R) -> std::io::Result<Vec<u8>> {
    let mut retained = Vec::with_capacity(MAX_MESSAGE_BYTES + 1);
    let mut chunk = [0_u8; 1024];

    loop {
        let count = reader.read(&mut chunk)?;
        if count == 0 {
            break;
        }
        let remaining = (MAX_MESSAGE_BYTES + 1).saturating_sub(retained.len());
        let keep = count.min(remaining);
        retained.extend_from_slice(&chunk[..keep]);
    }

    Ok(retained)
}

/// Errors returned by the real child-process transport.
#[derive(Debug)]
pub enum TransportError {
    Spawn(std::io::Error),
    Write(std::io::Error),
    Wait(std::io::Error),
    OutputRead(std::io::Error),
    OutputReaderPanicked,
    WriterPanicked,
    Timeout,
    Cancelled,
    InvalidTimeout,
    WorkerFailed,
    InvalidResponse(ProtocolError),
}

impl fmt::Display for TransportError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Spawn(_) => formatter.write_str("Restore Worker could not be started"),
            Self::Write(_) => formatter.write_str("Restore Worker request could not be sent"),
            Self::Wait(_) => formatter.write_str("Restore Worker process could not be collected"),
            Self::OutputRead(_) => formatter.write_str("Restore Worker output could not be read"),
            Self::OutputReaderPanicked => formatter.write_str("Restore Worker output reader failed"),
            Self::WriterPanicked => formatter.write_str("Restore Worker request writer failed"),
            Self::Timeout => formatter.write_str("Restore Worker exceeded its execution deadline"),
            Self::Cancelled => formatter.write_str("Restore Worker exchange was cancelled"),
            Self::InvalidTimeout => formatter.write_str("Restore Worker deadline cannot be represented"),
            Self::WorkerFailed => formatter.write_str("Restore Worker rejected the request or exited unsuccessfully"),
            Self::InvalidResponse(_) => formatter.write_str("Restore Worker returned an invalid response"),
        }
    }
}

impl std::error::Error for TransportError {}

/// Default maximum time allowed for one worker exchange.
pub const DEFAULT_WORKER_TIMEOUT: std::time::Duration = std::time::Duration::from_secs(10);

/// Run one request against a dedicated child process using the default deadline.
pub fn exchange_with_worker(
    executable: &std::path::Path,
    request: &Request,
) -> Result<Response, TransportError> {
    exchange_with_worker_timeout(executable, &[], request, DEFAULT_WORKER_TIMEOUT)
}

/// Run one request against a dedicated child process with an explicit deadline.
///
/// The deadline covers request delivery and process execution after spawn. If
/// the child does not exit in time, it is killed and reaped before returning.
/// This is lifecycle protection, not an OS sandbox; descendants are not managed.
pub fn exchange_with_worker_timeout(
    executable: &std::path::Path,
    args: &[&std::ffi::OsStr],
    request: &Request,
    timeout: std::time::Duration,
) -> Result<Response, TransportError> {
    exchange_with_worker_cancellable(
        executable,
        args,
        request,
        timeout,
        &WorkerCancellation::new(),
    )
}

/// A cloneable, cooperative cancellation signal for one worker exchange.
/// Cancelling it asks the parent transport to terminate its direct child.
#[derive(Clone, Default)]
pub struct WorkerCancellation {
    cancelled: std::sync::Arc<std::sync::atomic::AtomicBool>,
}

impl WorkerCancellation {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn cancel(&self) {
        self.cancelled.store(true, std::sync::atomic::Ordering::Release);
    }

    pub fn is_cancelled(&self) -> bool {
        self.cancelled.load(std::sync::atomic::Ordering::Acquire)
    }
}

/// Run one request with both a finite deadline and caller-driven cancellation.
/// Cancellation and timeout terminate/reap the direct child and join stdout.
/// Descendants are not supervised; this is not an OS sandbox.
pub fn exchange_with_worker_cancellable(
    executable: &std::path::Path,
    args: &[&std::ffi::OsStr],
    request: &Request,
    timeout: std::time::Duration,
    cancellation: &WorkerCancellation,
) -> Result<Response, TransportError> {
    use std::io::Write;
    use std::process::{Command, Stdio};
    use std::time::Instant;

    // Cancellation takes precedence over request preparation and must not
    // launch a worker or perform other exchange work.
    if cancellation.is_cancelled() {
        return Err(TransportError::Cancelled);
    }

    let payload = encode_request(request).map_err(TransportError::InvalidResponse)?;
    // Compute the deadline exactly once and before spawning. No deadline
    // arithmetic can fail after a child has been created.
    let deadline = Instant::now()
        .checked_add(timeout)
        .ok_or(TransportError::InvalidTimeout)?;

    // Avoid launching a worker when the caller has already cancelled.
    if cancellation.is_cancelled() {
        return Err(TransportError::Cancelled);
    }

    let mut child = Command::new(executable)
        .args(args)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .map_err(TransportError::Spawn)?;

    // Drain stdout concurrently so a noisy child cannot block on a full pipe.
    // Retain at most MAX_MESSAGE_BYTES + 1 bytes; any further output is discarded.
    let stdout = match child.stdout.take() {
        Some(stdout) => stdout,
        None => {
            terminate_child_and_join(&mut child, None, None);
            return Err(TransportError::WorkerFailed);
        }
    };
    let output_reader = std::thread::spawn(move || read_bounded_output(stdout));

    let mut stdin = match child.stdin.take() {
        Some(stdin) => stdin,
        None => {
            terminate_child_and_join(&mut child, None, Some(output_reader));
            return Err(TransportError::WorkerFailed);
        }
    };
    // Cancellation may arrive while the OS is creating the child or while
    // the parent is wiring its pipes. Recheck before sending any request bytes.
    if cancellation.is_cancelled() {
        drop(stdin);
        terminate_child_and_join(&mut child, None, Some(output_reader));
        return Err(TransportError::Cancelled);
    }
    // Deliver the bounded request on a dedicated thread. The supervisor can
    // continue observing cancellation and the deadline even if the OS pipe
    // temporarily blocks the write. Killing the child closes the pipe and
    // releases the writer so cleanup can join it.
    let request_writer = std::thread::spawn(move || {
        let result = stdin.write_all(&payload);
        drop(stdin);
        result
    });

    let status = loop {
        match child.try_wait() {
            Ok(Some(status)) => break status,
            Ok(None) if cancellation.is_cancelled() => {
                terminate_child_and_join(&mut child, Some(request_writer), Some(output_reader));
                return Err(TransportError::Cancelled);
            }
            Ok(None) if Instant::now() >= deadline => {
                terminate_child_and_join(&mut child, Some(request_writer), Some(output_reader));
                return Err(TransportError::Timeout);
            }
            Ok(None) => std::thread::sleep(std::time::Duration::from_millis(10)),
            Err(error) => {
                terminate_child_and_join(&mut child, Some(request_writer), Some(output_reader));
                return Err(TransportError::Wait(error));
            }
        }
    };

    match request_writer.join() {
        Ok(Ok(())) => {}
        Ok(Err(error)) => return Err(TransportError::Write(error)),
        Err(_) => return Err(TransportError::WriterPanicked),
    }
    let output = output_reader
        .join()
        .map_err(|_| TransportError::OutputReaderPanicked)?
        .map_err(TransportError::OutputRead)?;
    if !status.success() {
        return Err(TransportError::WorkerFailed);
    }
    if output.len() > MAX_MESSAGE_BYTES {
        return Err(TransportError::InvalidResponse(ProtocolError::MessageTooLarge));
    }

    let response = decode_response(&output).map_err(TransportError::InvalidResponse)?;
    response
        .validate_for(request)
        .map_err(TransportError::InvalidResponse)?;
    Ok(response)
}
