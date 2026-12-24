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
    UnexpectedResult,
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
            Self::UnexpectedResult => "response result is not valid for the requested operation",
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

    /// Validate the response's standalone structural invariants.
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

    /// Correlate a structurally valid response to exactly one outstanding request.
    pub fn validate_for(&self, request: &Request) -> Result<(), ProtocolError> {
        request.validate()?;
        self.validate()?;
        if self.request_id != request.request_id || self.nonce != request.nonce {
            return Err(ProtocolError::ResponseMismatch);
        }
        let expected_result = match request.operation {
            Operation::Ping => ResultCode::Pong,
            Operation::Shutdown => ResultCode::ShuttingDown,
        };
        if self.result != expected_result {
            return Err(ProtocolError::UnexpectedResult);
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
    response.validate()?;
    encode_bounded(response)
}

pub fn decode_response(bytes: &[u8]) -> Result<Response, ProtocolError> {
    let response: Response = decode_bounded(bytes)?;
    response.validate()?;
    Ok(response)
}

/// Classify cancellation and deadline state at the moment the complete
/// worker response and process exit have both been observed.
fn completion_interruption(
    cancelled: bool,
    now: std::time::Instant,
    deadline: std::time::Instant,
) -> Option<TransportError> {
    if cancelled {
        Some(TransportError::Cancelled)
    } else if now >= deadline {
        Some(TransportError::Timeout)
    } else {
        None
    }
}

/// A failed group-termination request is not silently treated as successful
/// cleanup. NotFound means the supervised group has already disappeared.
fn group_termination_confirmed(result: std::io::Result<()>) -> bool {
    match result {
        Ok(()) => true,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => true,
        Err(_) => false,
    }
}

/// Join a completed helper thread, but never let cleanup wait beyond its
/// shared deadline. Dropping an unfinished handle detaches it; callers must
/// report incomplete containment rather than claiming cleanup succeeded.
fn join_thread_bounded<T>(
    handle: std::thread::JoinHandle<T>,
    until: std::time::Instant,
) -> bool {
    while !handle.is_finished() && std::time::Instant::now() < until {
        std::thread::sleep(std::time::Duration::from_millis(5));
    }
    if handle.is_finished() {
        handle.join().is_ok()
    } else {
        drop(handle);
        false
    }
}

/// Join both completed transport helpers under one short cleanup grace.
/// Their result messages have already been received, so neither helper is
/// performing pipe I/O; this grace only lets the threads finish returning.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum SuccessfulHelperJoinError {
    WriterPanicked,
    ReaderPanicked,
    TimedOut,
}

fn join_success_threads_bounded(
    writer: std::thread::JoinHandle<()>,
    reader: std::thread::JoinHandle<()>,
) -> Result<(), SuccessfulHelperJoinError> {
    use std::time::{Duration, Instant};
    let until = Instant::now() + Duration::from_millis(500);
    while (!writer.is_finished() || !reader.is_finished()) && Instant::now() < until {
        std::thread::sleep(Duration::from_millis(2));
    }
    let writer_done = writer.is_finished();
    let reader_done = reader.is_finished();
    if !writer_done || !reader_done {
        if writer_done { let _ = writer.join(); } else { drop(writer); }
        if reader_done { let _ = reader.join(); } else { drop(reader); }
        return Err(SuccessfulHelperJoinError::TimedOut);
    }
    // Always collect both handles before classifying failure. Returning on
    // the first panic would detach the other completed helper and hide a
    // second panic from the transport's cleanup accounting.
    let writer_result = writer.join();
    let reader_result = reader.join();
    match (writer_result, reader_result) {
        (Err(_), _) => Err(SuccessfulHelperJoinError::WriterPanicked),
        (Ok(()), Err(_)) => Err(SuccessfulHelperJoinError::ReaderPanicked),
        (Ok(()), Ok(())) => Ok(()),
    }
}

/// Terminate and reap a child when pipe setup fails before helper threads exist.
/// Never use Child::wait here: even this early failure path must stay bounded.
fn terminate_unconfigured_group_bounded(
    group: &mut command_group::GroupChild,
) -> bool {
    use std::time::{Duration, Instant};
    let termination_confirmed = group_termination_confirmed(group.kill());
    let until = Instant::now() + Duration::from_millis(500);
    while Instant::now() < until {
        match group.try_wait() {
            Ok(Some(_)) => return termination_confirmed,
            Ok(None) => std::thread::sleep(Duration::from_millis(5)),
            Err(_) => return false,
        }
    }
    false
}

/// Clean up when the stdout reader exists but the request-writer thread
/// could not be created. The failed thread spawn drops its closure and stdin;
/// terminate the process group, observe stdout EOF, and join the reader boundedly.
fn finish_after_writer_spawn_failure(
    group: &mut command_group::GroupChild,
    output_rx: &std::sync::mpsc::Receiver<std::io::Result<Vec<u8>>>,
    output_reader: std::thread::JoinHandle<()>,
) -> bool {
    use std::time::{Duration, Instant};
    let termination_confirmed = group_termination_confirmed(group.kill());
    let until = Instant::now() + Duration::from_millis(500);
    let mut group_exited = false;
    while !group_exited && Instant::now() < until {
        match group.try_wait() {
            Ok(Some(_)) => group_exited = true,
            Ok(None) => std::thread::sleep(Duration::from_millis(5)),
            Err(_) => break,
        }
    }
    let output_done = output_rx
        .recv_timeout(until.saturating_duration_since(Instant::now()))
        .is_ok();
    let reader_done = join_thread_bounded(output_reader, until);
    termination_confirmed && group_exited && output_done && reader_done
}

/// Best-effort cleanup for every parent-side failure after spawn. Always reap
/// the direct child before joining the stdout reader so the reader can observe
/// EOF and release its thread. Failure to request group termination is surfaced.
fn terminate_group_bounded(
    group: &mut command_group::GroupChild,
    output_rx: &std::sync::mpsc::Receiver<std::io::Result<Vec<u8>>>,
    output_reader: std::thread::JoinHandle<()>,
    request_writer: std::thread::JoinHandle<()>,
    leader_already_reaped: bool,
) -> bool {
    use std::time::{Duration, Instant};
    // Kill the whole process group even when its leader has already exited:
    // a descendant may still hold one of the worker's protocol pipes open.
    let termination_confirmed = group_termination_confirmed(group.kill());
    let until = Instant::now() + Duration::from_millis(500);
    let mut group_exited = leader_already_reaped;
    while !group_exited && Instant::now() < until {
        match group.try_wait() {
            Ok(Some(_)) => { group_exited = true; break; }
            Ok(None) => std::thread::sleep(Duration::from_millis(5)),
            // ECHILD is expected when the main loop already collected the leader.
            Err(_) => break,
        }
    }
    let writer_done = join_thread_bounded(request_writer, until);
    let output_done = output_rx.recv_timeout(until.saturating_duration_since(Instant::now())).is_ok();
    let reader_done = join_thread_bounded(output_reader, until);
    termination_confirmed && group_exited && writer_done && output_done && reader_done
}

/// Handle an output-reader failure after the direct worker has exited. A
/// descendant may still own stdin, so do not perform an unbounded writer join.
fn finish_after_output_failure(
    group: &mut command_group::GroupChild,
    output_reader: std::thread::JoinHandle<()>,
    request_writer: std::thread::JoinHandle<()>,
) -> bool {
    use std::time::{Duration, Instant};
    let termination_confirmed = group_termination_confirmed(group.kill());
    let until = Instant::now() + Duration::from_millis(500);
    let writer_done = join_thread_bounded(request_writer, until);
    let reader_done = join_thread_bounded(output_reader, until);
    termination_confirmed && writer_done && reader_done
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


/// Run the production worker's one-request stdin/stdout protocol loop.
/// The executable and bridge test fixture both call this exact implementation.
fn run_worker_io<R: std::io::Read, W: std::io::Write>(
    input: R,
    mut output: W,
) -> Result<(), Box<dyn std::error::Error>> {
    use std::io::Read;
    let mut bytes = Vec::with_capacity(MAX_MESSAGE_BYTES);
    input.take((MAX_MESSAGE_BYTES + 1) as u64).read_to_end(&mut bytes)?;
    let request = decode_request(&bytes)?;
    let result = match request.operation {
        Operation::Ping => ResultCode::Pong,
        Operation::Shutdown => ResultCode::ShuttingDown,
    };
    let response = Response::for_request(&request, result);
    let encoded = encode_response(&response)?;
    // No protocol bytes are written until the complete request is read and
    // validated and the complete response has been encoded successfully.
    output.write_all(&encoded)?;
    output.flush()?;
    Ok(())
}

/// Run the production worker's one-request stdin/stdout protocol loop.
/// The executable and bridge test fixture both call this exact implementation.
pub fn run_worker_stdio() -> Result<(), Box<dyn std::error::Error>> {
    run_worker_io(std::io::stdin().lock(), std::io::stdout().lock())
}

#[cfg(test)]
mod tests {
    use super::*;


    #[test]
    fn worker_stdio_accepts_a_request_at_the_exact_message_limit() {
        let request = Request::new_ping().unwrap();
        let mut input = encode_request(&request).unwrap();
        input.resize(MAX_MESSAGE_BYTES, b' ');
        assert_eq!(input.len(), MAX_MESSAGE_BYTES);
        let mut output = Vec::new();
        run_worker_io(std::io::Cursor::new(input), &mut output)
            .expect("exact-limit request with valid trailing whitespace should be accepted");
        let response = decode_response(&output).expect("worker should emit one valid response");
        response.validate_for(&request).unwrap();
        assert_eq!(response.result, ResultCode::Pong);
    }

    #[test]
    fn worker_stdio_rejects_invalid_input_without_emitting_protocol_bytes() {
        let request = Request::new_ping().unwrap();
        let valid = encode_request(&request).unwrap();
        let mut duplicate = valid.clone();
        duplicate.extend_from_slice(&valid);
        let cases = [
            (b"{malformed".to_vec(), ProtocolError::MalformedMessage),
            (vec![b' '; MAX_MESSAGE_BYTES + 1], ProtocolError::MessageTooLarge),
            (duplicate, ProtocolError::MalformedMessage),
        ];

        for (input, expected) in cases {
            let mut output = Vec::new();
            let error = run_worker_io(std::io::Cursor::new(input), &mut output)
                .expect_err("invalid one-shot input must fail closed");
            assert_eq!(
                error.downcast_ref::<ProtocolError>(),
                Some(&expected)
            );
            assert!(output.is_empty(), "invalid input must not produce a partial protocol response");
        }
    }

    #[test]
    fn worker_stdio_maps_shutdown_to_its_distinct_result() {
        let mut request = Request::new_ping().unwrap();
        request.operation = Operation::Shutdown;
        let input = encode_request(&request).unwrap();
        let mut output = Vec::new();
        run_worker_io(std::io::Cursor::new(input), &mut output)
            .expect("valid shutdown request should receive its defined result");
        let response = decode_response(&output).unwrap();
        response.validate_for(&request).unwrap();
        assert_eq!(response.result, ResultCode::ShuttingDown);
    }

    #[test]
    fn completion_gate_accepts_only_before_deadline_without_cancellation() {
        let start = std::time::Instant::now();
        let deadline = start + std::time::Duration::from_secs(1);
        assert!(completion_interruption(false, start, deadline).is_none());
        assert!(matches!(
            completion_interruption(false, deadline, deadline),
            Some(TransportError::Timeout)
        ));
        assert!(matches!(
            completion_interruption(true, start, deadline),
            Some(TransportError::Cancelled)
        ));
        assert!(matches!(
            completion_interruption(true, deadline, deadline),
            Some(TransportError::Cancelled)
        ));
    }

    #[test]
    #[ignore = "launched as a child-process fixture by helper-thread cleanup tests"]
    fn helper_thread_spawn_failure_child_fixture() {
        std::thread::sleep(std::time::Duration::from_secs(30));
    }

    fn spawn_helper_thread_cleanup_fixture() -> command_group::GroupChild {
        use command_group::CommandGroup;
        use std::process::{Command, Stdio};
        let executable = std::env::current_exe().expect("test executable path should exist");
        let mut command = Command::new(executable);
        command
            .args([
                "--exact",
                "tests::helper_thread_spawn_failure_child_fixture",
                "--ignored",
                "--nocapture",
            ])
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::null());
        command.group_spawn().expect("cleanup fixture should spawn")
    }

    #[test]
    fn reader_thread_creation_failure_path_terminates_and_reaps_the_child() {
        let mut group = spawn_helper_thread_cleanup_fixture();
        let child = group.inner();
        let stdout = child.stdout.take().expect("stdout pipe should exist");
        let stdin = child.stdin.take().expect("stdin pipe should exist");
        drop(stdout);
        drop(stdin);

        let started = std::time::Instant::now();
        assert!(terminate_unconfigured_group_bounded(&mut group));
        assert!(started.elapsed() < std::time::Duration::from_secs(2));
    }

    #[test]
    fn writer_thread_creation_failure_path_terminates_and_joins_the_reader() {
        let mut group = spawn_helper_thread_cleanup_fixture();
        let child = group.inner();
        let stdout = child.stdout.take().expect("stdout pipe should exist");
        let stdin = child.stdin.take().expect("stdin pipe should exist");
        // A failed Builder::spawn drops the writer closure and its stdin pipe.
        drop(stdin);

        let (output_tx, output_rx) = std::sync::mpsc::sync_channel(1);
        let reader = std::thread::Builder::new()
            .name("midsunday-restore-worker-test-reader".to_owned())
            .spawn(move || { let _ = output_tx.send(read_bounded_output(stdout)); })
            .expect("test reader should spawn");
        let started = std::time::Instant::now();
        assert!(finish_after_writer_spawn_failure(&mut group, &output_rx, reader));
        assert!(started.elapsed() < std::time::Duration::from_secs(2));
    }

    #[test]
    fn helper_thread_spawn_errors_have_safe_user_facing_text() {
        let error = TransportError::HelperThreadSpawn(std::io::Error::new(
            std::io::ErrorKind::WouldBlock,
            "synthetic private operating-system detail",
        ));
        assert_eq!(
            error.to_string(),
            "Restore Worker transport helper could not be started"
        );
    }

    #[test]
    fn process_group_termination_errors_fail_closed_except_when_already_gone() {
        assert!(group_termination_confirmed(Ok(())));
        assert!(group_termination_confirmed(Err(std::io::Error::new(
            std::io::ErrorKind::NotFound,
            "the process group is already gone",
        ))));
        assert!(!group_termination_confirmed(Err(std::io::Error::new(
            std::io::ErrorKind::PermissionDenied,
            "synthetic termination failure",
        ))));
    }

    // These panic-classification tests exercise joining already-completed
    // helpers. Wait for the synthetic threads to finish before starting the
    // production 500 ms cleanup grace, so Windows runner scheduling cannot
    // consume that grace before the test reaches the join operation. The
    // separate bounded-grace test below still covers helpers that finish
    // while the cleanup function is waiting.
    fn wait_for_test_helpers_to_finish(
        writer: &std::thread::JoinHandle<()>,
        reader: &std::thread::JoinHandle<()>,
    ) {
        use std::time::{Duration, Instant};
        let deadline = Instant::now() + Duration::from_secs(5);
        while (!writer.is_finished() || !reader.is_finished()) && Instant::now() < deadline {
            std::thread::yield_now();
        }
        assert!(
            writer.is_finished() && reader.is_finished(),
            "synthetic helper threads must finish before panic classification is tested"
        );
    }

    #[test]
    fn successful_helper_threads_share_a_bounded_cleanup_grace() {
        use std::time::Duration;
        let writer = std::thread::spawn(|| std::thread::sleep(Duration::from_millis(25)));
        let reader = std::thread::spawn(|| std::thread::sleep(Duration::from_millis(35)));
        assert_eq!(join_success_threads_bounded(writer, reader), Ok(()));
    }

    #[test]
    fn successful_helper_cleanup_reports_writer_and_reader_panics() {
        let writer = std::thread::spawn(|| panic!("synthetic writer panic"));
        let reader = std::thread::spawn(|| {});
        wait_for_test_helpers_to_finish(&writer, &reader);
        assert_eq!(
            join_success_threads_bounded(writer, reader),
            Err(SuccessfulHelperJoinError::WriterPanicked)
        );

        let writer = std::thread::spawn(|| {});
        let reader = std::thread::spawn(|| panic!("synthetic reader panic"));
        wait_for_test_helpers_to_finish(&writer, &reader);
        assert_eq!(
            join_success_threads_bounded(writer, reader),
            Err(SuccessfulHelperJoinError::ReaderPanicked)
        );
    }

    #[test]
    fn successful_helper_cleanup_joins_reader_even_when_writer_panics() {
        use std::sync::{Arc, atomic::{AtomicBool, Ordering}};
        let reader_joined = Arc::new(AtomicBool::new(false));
        let reader_marker = Arc::clone(&reader_joined);
        let writer = std::thread::spawn(|| panic!("synthetic writer panic"));
        let reader = std::thread::spawn(move || {
            reader_marker.store(true, Ordering::Release);
        });
        wait_for_test_helpers_to_finish(&writer, &reader);
        assert_eq!(
            join_success_threads_bounded(writer, reader),
            Err(SuccessfulHelperJoinError::WriterPanicked)
        );
        assert!(reader_joined.load(Ordering::Acquire),
            "reader must be joined even when writer panics");
    }

    #[test]
    fn successful_helper_cleanup_collects_both_panics() {
        let writer = std::thread::spawn(|| panic!("synthetic writer panic"));
        let reader = std::thread::spawn(|| panic!("synthetic reader panic"));
        wait_for_test_helpers_to_finish(&writer, &reader);
        assert_eq!(
            join_success_threads_bounded(writer, reader),
            Err(SuccessfulHelperJoinError::WriterPanicked)
        );
    }

    #[test]
    fn successful_helper_cleanup_detaches_a_stalled_thread_within_its_grace() {
        use std::time::{Duration, Instant};
        let writer = std::thread::spawn(|| std::thread::sleep(Duration::from_millis(700)));
        let reader = std::thread::spawn(|| {});
        let started = Instant::now();
        assert_eq!(
            join_success_threads_bounded(writer, reader),
            Err(SuccessfulHelperJoinError::TimedOut)
        );
        assert!(started.elapsed() < Duration::from_millis(650));
    }

    #[test]
    fn bounded_thread_join_reports_a_panicked_helper_as_incomplete_cleanup() {
        let handle = std::thread::spawn(|| panic!("synthetic cleanup panic"));
        assert!(!join_thread_bounded(handle, std::time::Instant::now() + std::time::Duration::from_secs(1)));
    }

    #[test]
    fn bounded_thread_join_does_not_wait_for_an_unfinished_helper() {
        use std::time::{Duration, Instant};

        let handle = std::thread::spawn(|| {
            std::thread::sleep(Duration::from_millis(200));
        });
        let started = Instant::now();
        let joined = join_thread_bounded(handle, started + Duration::from_millis(20));
        assert!(!joined, "an unfinished helper must be detached, not joined indefinitely");
        assert!(
            started.elapsed() < Duration::from_millis(150),
            "bounded cleanup must return before the helper finishes"
        );
    }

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
    fn response_decoder_rejects_a_second_json_value() {
        let request = Request::new_ping().unwrap();
        let response = Response::for_request(&request, ResultCode::Pong);
        let mut raw = serde_json::to_vec(&response).unwrap();
        raw.extend_from_slice(b"\n{}");
        assert_eq!(decode_response(&raw), Err(ProtocolError::MalformedMessage));
    }

    #[test]
    fn response_decoder_allows_trailing_json_whitespace() {
        let request = Request::new_ping().unwrap();
        let response = Response::for_request(&request, ResultCode::Pong);
        let mut raw = encode_response(&response).unwrap();
        raw.extend_from_slice(b"\n\t ");
        assert_eq!(decode_response(&raw).unwrap(), response);
    }

    #[test]
    fn response_codec_rejects_zeroed_correlation_values() {
        let request = Request::new_ping().unwrap();
        let valid = Response::for_request(&request, ResultCode::Pong);

        let mut zero_request_id = valid.clone();
        zero_request_id.request_id = [0; 16];
        assert_eq!(
            zero_request_id.validate(),
            Err(ProtocolError::EmptyRequestId)
        );
        assert_eq!(
            encode_response(&zero_request_id),
            Err(ProtocolError::EmptyRequestId)
        );
        let raw = serde_json::to_vec(&zero_request_id).unwrap();
        assert_eq!(
            decode_response(&raw),
            Err(ProtocolError::EmptyRequestId)
        );

        let mut zero_nonce = valid;
        zero_nonce.nonce = [0; 32];
        assert_eq!(zero_nonce.validate(), Err(ProtocolError::EmptyNonce));
        assert_eq!(encode_response(&zero_nonce), Err(ProtocolError::EmptyNonce));
        let raw = serde_json::to_vec(&zero_nonce).unwrap();
        assert_eq!(decode_response(&raw), Err(ProtocolError::EmptyNonce));
    }

    #[test]
    fn response_result_must_match_the_requested_operation() {
        let ping = Request::new_ping().unwrap();
        let wrong_ping_result = Response::for_request(&ping, ResultCode::ShuttingDown);
        assert_eq!(
            wrong_ping_result.validate_for(&ping),
            Err(ProtocolError::UnexpectedResult)
        );

        let mut shutdown = ping;
        shutdown.operation = Operation::Shutdown;
        let wrong_shutdown_result = Response::for_request(&shutdown, ResultCode::Pong);
        assert_eq!(
            wrong_shutdown_result.validate_for(&shutdown),
            Err(ProtocolError::UnexpectedResult)
        );

        let unexpected_failure = Response::for_request(&shutdown, ResultCode::InternalFailure);
        assert_eq!(
            unexpected_failure.validate_for(&shutdown),
            Err(ProtocolError::UnexpectedResult)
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
    fn child_output_capture_retries_interrupted_reads() {
        struct InterruptOnce<R> {
            inner: R,
            interrupted: bool,
        }

        impl<R: std::io::Read> std::io::Read for InterruptOnce<R> {
            fn read(&mut self, buffer: &mut [u8]) -> std::io::Result<usize> {
                if !self.interrupted {
                    self.interrupted = true;
                    return Err(std::io::ErrorKind::Interrupted.into());
                }
                self.inner.read(buffer)
            }
        }

        let expected = b"worker response after an interrupted read".to_vec();
        let reader = InterruptOnce {
            inner: std::io::Cursor::new(expected.clone()),
            interrupted: false,
        };
        let retained = read_bounded_output(reader)
            .expect("a transient interrupted read should be retried");
        assert_eq!(retained, expected);
    }

    #[test]
    fn child_output_capture_propagates_non_interrupted_read_errors() {
        struct FailAfterPrefix {
            emitted_prefix: bool,
        }

        impl std::io::Read for FailAfterPrefix {
            fn read(&mut self, buffer: &mut [u8]) -> std::io::Result<usize> {
                if !self.emitted_prefix {
                    self.emitted_prefix = true;
                    buffer[..4].copy_from_slice(b"part");
                    return Ok(4);
                }
                Err(std::io::Error::new(
                    std::io::ErrorKind::PermissionDenied,
                    "synthetic output read failure",
                ))
            }
        }

        let error = read_bounded_output(FailAfterPrefix {
            emitted_prefix: false,
        })
        .expect_err("non-interrupted output read errors must not be treated as EOF");
        assert_eq!(error.kind(), std::io::ErrorKind::PermissionDenied);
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

    #[test]
    fn request_decoder_survives_deterministic_mutation_corpus() {
        let baseline = encode_request(&Request::new_ping().unwrap()).unwrap();
        let mut corpus = vec![
            Vec::new(),
            b"null".to_vec(),
            b"[]".to_vec(),
            b"{}" .to_vec(),
            br#"{"version":1,"version":1}"#.to_vec(),
            br#"{"version":1,"request_id":[],"nonce":[],"operation":"ping"}"#.to_vec(),
            br#"{"version":1,"request_id":[1],"nonce":[1],"operation":"run_shell"}"#.to_vec(),
            vec![0xff, 0xfe, 0xfd],
            vec![b' '; MAX_MESSAGE_BYTES + 1],
            baseline.clone(),
        ];

        // Fixed-seed xorshift mutation makes this corpus reproducible on all CI
        // platforms without introducing a runtime dependency or nondeterminism.
        let mut state = 0x6d69_6453_756e_6461_u64;
        for round in 0..512 {
            let mut candidate = baseline.clone();
            for _ in 0..(1 + (round % 5)) {
                state ^= state << 13;
                state ^= state >> 7;
                state ^= state << 17;
                if !candidate.is_empty() {
                    let index = (state as usize) % candidate.len();
                    candidate[index] ^= ((state >> 32) as u8) | 1;
                }
            }
            if round % 7 == 0 && !candidate.is_empty() {
                candidate.truncate((state as usize) % candidate.len());
            } else if round % 11 == 0 {
                candidate.extend_from_slice(&[0, 0xff, b'{']);
            }
            corpus.push(candidate);
        }

        for bytes in corpus {
            if let Ok(request) = decode_request(&bytes) {
                request.validate().expect("accepted requests must satisfy invariants");
                assert_eq!(request.version, PROTOCOL_VERSION);
            }
        }
    }

    #[test]
    fn response_decoder_survives_deterministic_mutation_corpus() {
        let request = Request::new_ping().unwrap();
        let baseline = encode_response(&Response::for_request(&request, ResultCode::Pong)).unwrap();
        let mut state = 0x7265_7374_6f72_6531_u64;

        for round in 0..512 {
            let mut candidate = baseline.clone();
            for _ in 0..(1 + (round % 5)) {
                state ^= state << 13;
                state ^= state >> 7;
                state ^= state << 17;
                let index = (state as usize) % candidate.len();
                candidate[index] ^= ((state >> 32) as u8) | 1;
            }
            if round % 9 == 0 {
                candidate.truncate((state as usize) % candidate.len());
            } else if round % 13 == 0 {
                candidate.push(0xff);
            }

            if let Ok(response) = decode_response(&candidate) {
                response
                    .validate()
                    .expect("accepted responses must satisfy standalone invariants");
                assert_eq!(response.version, PROTOCOL_VERSION);
            }
        }

        assert_eq!(
            decode_response(&vec![b' '; MAX_MESSAGE_BYTES + 1]),
            Err(ProtocolError::MessageTooLarge)
        );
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
        let count = match reader.read(&mut chunk) {
            Ok(count) => count,
            Err(error) if error.kind() == std::io::ErrorKind::Interrupted => continue,
            Err(error) => return Err(error),
        };
        if count == 0 {
            break;
        }
        let remaining = (MAX_MESSAGE_BYTES + 1).saturating_sub(retained.len());
        let keep = count.min(remaining);
        retained.extend_from_slice(&chunk[..keep]);
    }

    Ok(retained)
}

/// Reject ambiguous worker targets and resolve accepted paths before process creation.
/// This is a preflight check, not an executable-authentication or race-free pinning boundary.
fn resolve_worker_executable(executable: &std::path::Path) -> Result<std::path::PathBuf, TransportError> {
    #[cfg(unix)]
    use std::os::unix::fs::PermissionsExt;
    if !executable.is_absolute() {
        return Err(TransportError::ExecutablePathNotAbsolute);
    }

    let metadata = std::fs::symlink_metadata(executable).map_err(TransportError::Spawn)?;
    if metadata.file_type().is_symlink() || is_worker_reparse_point(&metadata) || !metadata.is_file() {
        return Err(TransportError::ExecutablePathNotRegularFile);
    }
    #[cfg(unix)]
    if metadata.permissions().mode() & 0o111 == 0 {
        return Err(TransportError::ExecutablePathNotExecutable);
    }

    let resolved = std::fs::canonicalize(executable).map_err(TransportError::Spawn)?;
    let resolved_metadata = std::fs::symlink_metadata(&resolved).map_err(TransportError::Spawn)?;
    if resolved_metadata.file_type().is_symlink()
        || is_worker_reparse_point(&resolved_metadata)
        || !resolved_metadata.is_file()
    {
        return Err(TransportError::ExecutablePathNotRegularFile);
    }
    #[cfg(unix)]
    if resolved_metadata.permissions().mode() & 0o111 == 0 {
        return Err(TransportError::ExecutablePathNotExecutable);
    }
    Ok(resolved)
}

#[cfg(windows)]
fn is_worker_reparse_point(metadata: &std::fs::Metadata) -> bool {
    use std::os::windows::fs::MetadataExt;
    const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x0400;
    metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0
}

#[cfg(not(windows))]
fn is_worker_reparse_point(_metadata: &std::fs::Metadata) -> bool {
    false
}

/// Errors returned by the real child-process transport.
#[derive(Debug)]
pub enum TransportError {
    Spawn(std::io::Error),
    HelperThreadSpawn(std::io::Error),
    Write(std::io::Error),
    Wait(std::io::Error),
    OutputRead(std::io::Error),
    OutputReaderPanicked,
    WriterPanicked,
    InvalidRequest(ProtocolError),
    Timeout,
    Cancelled,
    ContainmentCleanupFailed,
    InvalidTimeout,
    ExecutablePathNotAbsolute,
    ExecutablePathNotRegularFile,
    ExecutablePathNotExecutable,
    WorkerFailed,
    InvalidResponse(ProtocolError),
}

impl fmt::Display for TransportError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Spawn(_) => formatter.write_str("Restore Worker could not be started"),
            Self::HelperThreadSpawn(_) => formatter.write_str("Restore Worker transport helper could not be started"),
            Self::Write(_) => formatter.write_str("Restore Worker request could not be sent"),
            Self::Wait(_) => formatter.write_str("Restore Worker process could not be collected"),
            Self::OutputRead(_) => formatter.write_str("Restore Worker output could not be read"),
            Self::OutputReaderPanicked => formatter.write_str("Restore Worker output reader failed"),
            Self::WriterPanicked => formatter.write_str("Restore Worker request writer failed"),
            Self::InvalidRequest(_) => formatter.write_str("Restore Worker request is invalid"),
            Self::ContainmentCleanupFailed => formatter.write_str("Restore Worker process containment could not be cleaned up safely"),
            Self::Timeout => formatter.write_str("Restore Worker exceeded its execution deadline"),
            Self::Cancelled => formatter.write_str("Restore Worker exchange was cancelled"),
            Self::InvalidTimeout => formatter.write_str("Restore Worker deadline cannot be represented"),
            Self::ExecutablePathNotAbsolute => formatter.write_str("Restore Worker executable path must be absolute"),
            Self::ExecutablePathNotRegularFile => formatter.write_str("Restore Worker executable must be a regular file, not a link or directory"),
            Self::ExecutablePathNotExecutable => formatter.write_str("Restore Worker executable does not have an executable permission bit"),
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
/// The deadline starts after request and executable preflight and covers
/// process creation, request delivery, and worker execution. Process creation
/// is synchronous and cannot be interrupted; if it returns after the deadline,
/// the child is terminated before transport helper threads are started. Unix
/// descendants can escape with setsid/setpgid; this is not an OS sandbox.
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
/// Cancelling it asks the parent transport to terminate the supervised process
/// group. Unix descendants that escape with setsid/setpgid may outlive it; if
/// they retain protocol pipes, cleanup reports ContainmentCleanupFailed.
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

/// Process-group supervision covers the leader and ordinary descendants.
/// Unix descendants can escape with setsid/setpgid; this is not a sandbox.
/// If an escaped descendant retains stdout, cleanup detaches the reader and
/// fails closed instead of blocking the parent indefinitely.
pub fn exchange_with_worker_cancellable(
    executable: &std::path::Path,
    args: &[&std::ffi::OsStr],
    request: &Request,
    timeout: std::time::Duration,
    cancellation: &WorkerCancellation,
) -> Result<Response, TransportError> {
    use command_group::CommandGroup;
    use std::io::Write;
    use std::process::Stdio;
    use std::sync::mpsc::{sync_channel, TryRecvError};
    use std::time::{Duration, Instant};

    if cancellation.is_cancelled() { return Err(TransportError::Cancelled); }
    let payload = encode_request(request).map_err(TransportError::InvalidRequest)?;
    let executable_path = resolve_worker_executable(executable)?;
    let deadline = Instant::now().checked_add(timeout).ok_or(TransportError::InvalidTimeout)?;
    if cancellation.is_cancelled() { return Err(TransportError::Cancelled); }

    let mut command = std::process::Command::new(&executable_path);
    // The worker needs no application credentials, inherited environment,
    // or caller working directory. Use a predictable system directory.
    #[cfg(windows)]
    let system_root = std::env::var_os("SystemRoot");
    command.env_clear();
    #[cfg(unix)]
    command.current_dir(std::path::Path::new("/"));
    #[cfg(windows)]
    if let Some(system_root) = system_root {
        command.env("SystemRoot", &system_root);
        command.current_dir(std::path::Path::new(&system_root));
    } else if let Some(parent) = executable_path.parent() {
        // SystemRoot is normally present; use the absolute executable parent
        // as a deterministic fallback if the variable is absent.
        command.current_dir(parent);
    }
    command.args(args).stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null());
    // Avoid launching a child when the budget expired during preflight or
    // command setup, and observe cancellation as close to spawn as possible.
    if cancellation.is_cancelled() { return Err(TransportError::Cancelled); }
    if Instant::now() >= deadline { return Err(TransportError::Timeout); }
    let mut group = command.group_spawn().map_err(TransportError::Spawn)?;
    let (stdout, stdin) = {
        let child = group.inner();
        (child.stdout.take(), child.stdin.take())
    };
    // Process creation itself is synchronous. If it consumed the remaining
    // budget (or cancellation arrived during it), close both pipes and reap
    // the child before creating any helper threads.
    if cancellation.is_cancelled() || Instant::now() >= deadline {
        let was_cancelled = cancellation.is_cancelled();
        drop(stdout);
        drop(stdin);
        if !terminate_unconfigured_group_bounded(&mut group) {
            return Err(TransportError::ContainmentCleanupFailed);
        }
        return Err(if was_cancelled { TransportError::Cancelled } else { TransportError::Timeout });
    }
    let stdout = match stdout {
        Some(pipe) => pipe,
        None => {
            if !terminate_unconfigured_group_bounded(&mut group) {
                return Err(TransportError::ContainmentCleanupFailed);
            }
            return Err(TransportError::WorkerFailed);
        }
    };
    let stdin = match stdin {
        Some(pipe) => pipe,
        None => {
            if !terminate_unconfigured_group_bounded(&mut group) {
                return Err(TransportError::ContainmentCleanupFailed);
            }
            return Err(TransportError::WorkerFailed);
        }
    };

    let (out_tx, out_rx) = sync_channel::<std::io::Result<Vec<u8>>>(1);
    let reader = match std::thread::Builder::new()
        .name("midsunday-restore-worker-stdout".to_owned())
        .spawn(move || { let _ = out_tx.send(read_bounded_output(stdout)); })
    {
        Ok(handle) => handle,
        Err(error) => {
            // A failed spawn drops the closure (and its stdout handle).
            // Close stdin too, then terminate/reap before returning.
            drop(stdin);
            if !terminate_unconfigured_group_bounded(&mut group) {
                return Err(TransportError::ContainmentCleanupFailed);
            }
            return Err(TransportError::HelperThreadSpawn(error));
        }
    };
    let (write_tx, write_rx) = sync_channel::<std::io::Result<()>>(1);
    let writer = match std::thread::Builder::new()
        .name("midsunday-restore-worker-stdin".to_owned())
        .spawn(move || {
            let mut pipe = stdin;
            let result = pipe.write_all(&payload);
            drop(pipe);
            let _ = write_tx.send(result);
        })
    {
        Ok(handle) => handle,
        Err(error) => {
            // The failed spawn drops its closure and closes the child's stdin.
            // Do not leave the already-running stdout reader detached.
            if !finish_after_writer_spawn_failure(&mut group, &out_rx, reader) {
                return Err(TransportError::ContainmentCleanupFailed);
            }
            return Err(TransportError::HelperThreadSpawn(error));
        }
    };

    let mut status = None;
    let mut wrote = false;
    let mut output = None;
    loop {
        if cancellation.is_cancelled() || Instant::now() >= deadline {
            let was_cancelled = cancellation.is_cancelled();
            if !terminate_group_bounded(&mut group, &out_rx, reader, writer, status.is_some()) {
                return Err(TransportError::ContainmentCleanupFailed);
            }
            return Err(if was_cancelled { TransportError::Cancelled } else { TransportError::Timeout });
        }

        if !wrote {
            match write_rx.try_recv() {
                Ok(Ok(())) => wrote = true,
                Ok(Err(error)) => {
                    if !terminate_group_bounded(&mut group, &out_rx, reader, writer, status.is_some()) { return Err(TransportError::ContainmentCleanupFailed); }
                    return Err(TransportError::Write(error));
                }
                Err(TryRecvError::Disconnected) => {
                    if !terminate_group_bounded(&mut group, &out_rx, reader, writer, status.is_some()) { return Err(TransportError::ContainmentCleanupFailed); }
                    return Err(TransportError::WriterPanicked);
                }
                Err(TryRecvError::Empty) => {}
            }
        }

        if status.is_none() {
            match group.try_wait() {
                Ok(Some(exit)) => status = Some(exit),
                Ok(None) => {}
                Err(error) => {
                    if !terminate_group_bounded(&mut group, &out_rx, reader, writer, status.is_some()) { return Err(TransportError::ContainmentCleanupFailed); }
                    return Err(TransportError::Wait(error));
                }
            }
        }

        if status.is_some() && output.is_none() {
            match out_rx.try_recv() {
                Ok(Ok(bytes)) => output = Some(bytes),
                Ok(Err(error)) => {
                    if !finish_after_output_failure(&mut group, reader, writer) {
                        return Err(TransportError::ContainmentCleanupFailed);
                    }
                    return Err(TransportError::OutputRead(error));
                }
                Err(TryRecvError::Disconnected) => {
                    if !finish_after_output_failure(&mut group, reader, writer) {
                        return Err(TransportError::ContainmentCleanupFailed);
                    }
                    return Err(TransportError::OutputReaderPanicked);
                }
                Err(TryRecvError::Empty) => {}
            }
        }
        if status.is_some() && wrote && output.is_some() { break; }
        std::thread::sleep(Duration::from_millis(10));
    }

    // Recheck at the completion boundary: the loop's initial deadline
    // check can precede the final status/output observations by a few steps.
    // Helper joining is bounded cleanup after completion, not worker execution.
    let completion_error = completion_interruption(
        cancellation.is_cancelled(),
        Instant::now(),
        deadline,
    );
    match join_success_threads_bounded(writer, reader) {
        Ok(()) => {}
        Err(SuccessfulHelperJoinError::WriterPanicked) => return Err(TransportError::WriterPanicked),
        Err(SuccessfulHelperJoinError::ReaderPanicked) => return Err(TransportError::OutputReaderPanicked),
        Err(SuccessfulHelperJoinError::TimedOut) => return Err(TransportError::ContainmentCleanupFailed),
    }
    // Cancellation may arrive during the bounded helper join. Honour it
    // before exposing a successful response to the caller.
    if cancellation.is_cancelled() {
        return Err(TransportError::Cancelled);
    }
    if let Some(error) = completion_error {
        return Err(error);
    }
    if !status.expect("group completion observed").success() { return Err(TransportError::WorkerFailed); }
    let bytes = output.expect("stdout EOF observed");
    if bytes.len() > MAX_MESSAGE_BYTES { return Err(TransportError::InvalidResponse(ProtocolError::MessageTooLarge)); }
    let response = decode_response(&bytes).map_err(TransportError::InvalidResponse)?;
    response.validate_for(request).map_err(TransportError::InvalidResponse)?;
    Ok(response)
}
