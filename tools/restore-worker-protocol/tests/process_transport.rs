use midsunday_restore_worker_protocol::{
    exchange_with_worker, exchange_with_worker_cancellable, exchange_with_worker_timeout,
    Operation, Request, ResultCode, Response, TransportError,
    WorkerCancellation,
};
use std::io::Write;
use std::process::{Command, Stdio};

fn worker() -> &'static std::path::Path {
    std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker"))
}

fn request(operation: Operation) -> Request {
    let mut request = Request::new_ping().expect("OS randomness should be available");
    request.operation = operation;
    request
}

#[test]
fn real_child_process_answers_ping_and_correlates_response() {
    let request = request(Operation::Ping);
    let response = exchange_with_worker(worker(), &request).expect("worker should answer ping");
    assert_eq!(response, Response::for_request(&request, ResultCode::Pong));
}

#[test]
fn real_child_process_accepts_one_shot_shutdown() {
    let request = request(Operation::Shutdown);
    let response = exchange_with_worker(worker(), &request).expect("worker should accept shutdown");
    assert_eq!(
        response,
        Response::for_request(&request, ResultCode::ShuttingDown)
    );
}

#[test]
fn malformed_and_oversized_input_fails_closed_without_protocol_output() {
    for payload in [
        b"{not-json}".to_vec(),
        vec![b' '; midsunday_restore_worker_protocol::MAX_MESSAGE_BYTES + 1],
    ] {
        let mut child = Command::new(worker())
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .spawn()
            .expect("worker process should start");
        child
            .stdin
            .take()
            .expect("worker stdin should be piped")
            .write_all(&payload)
            .expect("test payload should be sent");
        let output = child.wait_with_output().expect("worker should exit");
        assert!(!output.status.success(), "invalid input must fail closed");
        assert!(output.stdout.is_empty(), "invalid input must not emit a response");
    }
}

#[test]
fn response_from_unrelated_request_is_rejected_by_client_validation() {
    let request = request(Operation::Ping);
    let mut response = Response::for_request(&request, ResultCode::Pong);
    response.nonce[0] ^= 0x80;
    assert!(matches!(
        response.validate_for(&request),
        Err(midsunday_restore_worker_protocol::ProtocolError::ResponseMismatch)
    ));
}

#[test]
fn invalid_request_is_reported_before_attempting_to_spawn() {
    let mut invalid = request(Operation::Ping);
    invalid.request_id = [0; 16];
    let missing = std::path::Path::new("definitely-not-a-real-midSunday-worker");
    let error = exchange_with_worker(missing, &invalid)
        .expect_err("invalid request must be rejected before process creation");
    assert!(
        matches!(
            error,
            TransportError::InvalidRequest(
                midsunday_restore_worker_protocol::ProtocolError::EmptyRequestId
            )
        ),
        "request validation should be distinct from response validation; got {error:?}"
    );
}

#[test]
fn missing_worker_executable_is_reported_without_fallback() {
    let request = request(Operation::Ping);
    let missing = std::env::current_dir()
        .expect("current directory")
        .join("definitely-not-a-real-midSunday-worker");
    assert!(missing.is_absolute());
    assert!(matches!(
        exchange_with_worker(&missing, &request),
        Err(TransportError::Spawn(_))
    ));
}





#[test]
fn relative_worker_executable_paths_are_rejected_before_spawn() {
    let relative = std::path::Path::new("restore-worker");
    let error = exchange_with_worker(relative, &request(Operation::Ping))
        .expect_err("relative executable paths must not trigger PATH or CWD lookup");
    assert!(matches!(error, TransportError::ExecutablePathNotAbsolute));
}

#[test]
fn worker_directories_are_rejected_before_spawn() {
    let error = exchange_with_worker(
        &std::env::temp_dir(),
        &request(Operation::Ping),
    )
    .expect_err("a directory must never be launched as the worker");
    assert!(matches!(error, TransportError::ExecutablePathNotRegularFile));
}

#[cfg(unix)]
#[test]
fn worker_final_symlink_paths_are_rejected_before_spawn() {
    use std::os::unix::fs::symlink;
    let link = std::env::temp_dir().join(format!(
        "midsunday-restore-worker-link-{}",
        std::process::id()
    ));
    let _ = std::fs::remove_file(&link);
    symlink(worker(), &link).expect("test symlink should be created");
    let error = exchange_with_worker(&link, &request(Operation::Ping))
        .expect_err("a final-component symlink must not be launched");
    std::fs::remove_file(&link).expect("test symlink should be removed");
    assert!(matches!(error, TransportError::ExecutablePathNotRegularFile));
}

#[cfg(unix)]
#[test]
fn worker_files_without_execute_permissions_are_rejected_before_spawn() {
    use std::os::unix::fs::PermissionsExt;
    let path = std::env::temp_dir().join(format!(
        "midsunday-restore-worker-nonexec-{}",
        std::process::id()
    ));
    let _ = std::fs::remove_file(&path);
    std::fs::write(&path, b"not an executable").expect("test file should be created");
    let mut permissions = std::fs::metadata(&path).expect("test metadata").permissions();
    permissions.set_mode(0o600);
    std::fs::set_permissions(&path, permissions).expect("test permissions should be set");
    let error = exchange_with_worker(&path, &request(Operation::Ping))
        .expect_err("a non-executable file must be rejected before spawn");
    std::fs::remove_file(&path).expect("test file should be removed");
    assert!(matches!(error, TransportError::ExecutablePathNotExecutable));
}

#[test]
fn worker_does_not_inherit_parent_environment() {
    assert!(std::env::var_os("CARGO_MANIFEST_DIR").is_some(),
        "test harness should provide a parent-only environment variable");
    let executable = std::path::Path::new(env!("CARGO_BIN_EXE_restore-worker-environment-fixture"));
    let request = request(Operation::Ping);
    let response = exchange_with_worker(executable, &request)
        .expect("dedicated worker fixture should run with a sanitized environment");
    assert_eq!(response, Response::for_request(&request, ResultCode::Pong));
}

#[test]
#[ignore = "launched as a child-process fixture by the timeout regression test"]
fn worker_timeout_fixture() {
    std::thread::sleep(std::time::Duration::from_secs(30));
}

#[test]
fn zero_deadline_does_not_launch_worker() {
    use std::time::Duration;

    let marker = std::env::temp_dir().join(format!(
        "midsunday-restore-worker-launch-marker-{}.tmp",
        std::process::id()
    ));
    let _ = std::fs::remove_file(&marker);
    let fixture = std::path::Path::new(
        env!("CARGO_BIN_EXE_restore-worker-launch-marker-fixture")
    );
    let error = exchange_with_worker_timeout(
        fixture,
        &[marker.as_os_str()],
        &request(Operation::Ping),
        Duration::ZERO,
    )
    .expect_err("an already-expired deadline must not launch a worker");
    assert!(matches!(error, TransportError::Timeout));
    assert!(
        !marker.exists(),
        "the test worker must not execute when its launch budget is already expired"
    );
}

#[test]
fn unrepresentable_deadline_is_rejected_before_spawning() {
    use std::time::Duration;

    let error = exchange_with_worker_timeout(
        worker(),
        &[],
        &request(Operation::Ping),
        Duration::MAX,
    )
    .expect_err("an unrepresentable deadline must fail before spawning");
    assert!(matches!(error, TransportError::InvalidTimeout));
}

#[test]
fn caller_cancellation_kills_and_reaps_the_direct_child() {
    use std::ffi::OsStr;
    use std::time::{Duration, Instant};

    let executable = std::env::current_exe().expect("test executable path should exist");
    let args = [
        OsStr::new("--exact"),
        OsStr::new("worker_timeout_fixture"),
        OsStr::new("--ignored"),
        OsStr::new("--nocapture"),
    ];
    let cancellation = WorkerCancellation::new();
    let signal = cancellation.clone();
    let canceller = std::thread::spawn(move || {
        std::thread::sleep(Duration::from_millis(250));
        signal.cancel();
    });
    let started = Instant::now();
    let error = exchange_with_worker_cancellable(
        &executable,
        &args,
        &request(Operation::Ping),
        Duration::from_secs(10),
        &cancellation,
    )
    .expect_err("caller cancellation must stop a hung worker");
    canceller.join().expect("cancellation thread should finish");
    assert!(
        matches!(error, TransportError::Cancelled),
        "expected cancellation after the caller signal; received {error:?}"
    );
    assert!(started.elapsed() < Duration::from_secs(5), "cancellation should be prompt");
}

#[test]
fn hung_child_is_killed_and_reaped_at_the_deadline() {
    use std::ffi::OsStr;
    use std::time::{Duration, Instant};

    let executable = std::env::current_exe().expect("test executable path should exist");
    let args = [
        OsStr::new("--exact"),
        OsStr::new("worker_timeout_fixture"),
        OsStr::new("--ignored"),
        OsStr::new("--nocapture"),
    ];
    let started = Instant::now();
    let error = exchange_with_worker_timeout(
        &executable,
        &args,
        &request(Operation::Ping),
        Duration::from_millis(250),
    )
    .expect_err("hung child must hit the deadline");
    assert!(matches!(error, TransportError::Timeout));
    assert!(started.elapsed() < Duration::from_secs(5), "timeout should be enforced promptly");
}


#[test]
fn pre_cancelled_exchange_returns_cancelled_without_trying_to_spawn() {
    use std::time::Duration;

    let cancellation = WorkerCancellation::new();
    cancellation.cancel();
    let missing = std::path::Path::new("definitely-not-a-real-midSunday-worker");
    let error = exchange_with_worker_cancellable(
        missing,
        &[],
        &request(Operation::Ping),
        Duration::MAX,
        &cancellation,
    )
    .expect_err("pre-cancelled exchange must stop before deadline or spawn checks");
    assert!(matches!(error, TransportError::Cancelled));
}


// Consume the transport request before exiting. Otherwise the parent
// transport's writer can race this short-lived fixture and report BrokenPipe
// instead of reaching the descendant-held-stdout deadline being tested.
fn consume_fixture_request() {
    use std::io::Read;
    let mut stdin = std::io::stdin();
    let mut payload = Vec::new();
    stdin.read_to_end(&mut payload).expect("fixture request should be readable");
    assert!(!payload.is_empty(), "transport should send a request to the fixture");
}

#[test]
#[ignore = "launched by descendant deadline regression"]
fn worker_descendant_pipe_holder_fixture() {
    consume_fixture_request();
    let exe = std::env::current_exe().expect("test executable path");
    let _grandchild = Command::new(exe)
        .args(["--exact", "worker_grandchild_sleep_fixture", "--ignored", "--nocapture"])
        .stdin(Stdio::null()).stdout(Stdio::inherit()).stderr(Stdio::null())
        .spawn().expect("grandchild starts");
}

#[test]
#[ignore = "launched by worker_descendant_pipe_holder_fixture"]
fn worker_grandchild_sleep_fixture() {
    std::thread::sleep(std::time::Duration::from_secs(30));
}

#[test]
fn deadline_covers_descendant_inheriting_worker_stdout() {
    use std::ffi::OsStr;
    use std::time::{Duration, Instant};
    let exe = std::env::current_exe().expect("test executable path");
    let args = [OsStr::new("--exact"), OsStr::new("worker_descendant_pipe_holder_fixture"), OsStr::new("--ignored"), OsStr::new("--nocapture")];
    let started = Instant::now();
    let error = exchange_with_worker_timeout(&exe, &args, &request(Operation::Ping), Duration::from_millis(400))
        .expect_err("descendant-held stdout must not outlive deadline");
    assert!(matches!(error, TransportError::Timeout));
    assert!(started.elapsed() < Duration::from_secs(5));
}


/// The grandchild deliberately leaves the worker's process group on Unix.
/// On Windows it remains in the Job Object, which should still contain it.
#[test]
#[ignore = "launched by escaped-descendant deadline regression"]
fn worker_escaped_descendant_pipe_holder_fixture() {
    consume_fixture_request();
    let exe = std::env::current_exe().expect("test executable path");
    let mut grandchild = Command::new(exe);
    grandchild
        .args(["--exact", "worker_escaped_grandchild_sleep_fixture", "--ignored", "--nocapture"])
        .stdin(Stdio::null())
        .stdout(Stdio::inherit())
        .stderr(Stdio::null());
    #[cfg(unix)]
    {
        use std::os::unix::process::CommandExt;
        // A new process group in the same session is enough to escape the
        // parent's kill(-pgid, ...) operation.
        grandchild.process_group(0);
    }
    let _grandchild = grandchild.spawn().expect("grandchild fixture should start");
}

#[test]
#[ignore = "launched by worker_escaped_descendant_pipe_holder_fixture"]
fn worker_escaped_grandchild_sleep_fixture() {
    // Keep the escaped pipe open long enough to exercise bounded cleanup,
    // but do not leave a long-lived orphan in CI.
    std::thread::sleep(std::time::Duration::from_millis(5000));
}

#[test]
fn escaped_descendant_cannot_hold_parent_past_bounded_cleanup() {
    use std::ffi::OsStr;
    use std::time::{Duration, Instant};
    let exe = std::env::current_exe().expect("test executable path");
    let args = [
        OsStr::new("--exact"),
        OsStr::new("worker_escaped_descendant_pipe_holder_fixture"),
        OsStr::new("--ignored"),
        OsStr::new("--nocapture"),
    ];
    let started = Instant::now();
    let error = exchange_with_worker_timeout(
        &exe,
        &args,
        &request(Operation::Ping),
        Duration::from_millis(400),
    )
    .expect_err("the descendant keeps stdout open beyond the worker deadline");
    #[cfg(unix)]
    assert!(
        matches!(error, TransportError::ContainmentCleanupFailed),
        "an escaped Unix descendant must be reported as incomplete containment; got {error:?}"
    );
    #[cfg(windows)]
    assert!(
        matches!(error, TransportError::Timeout),
        "a descendant retained in the Windows Job Object should be terminated; got {error:?}"
    );
    assert!(
        started.elapsed() < Duration::from_secs(7),
        "escaped descendants must not make the parent wait indefinitely"
    );
}


#[test]
fn cancellation_reports_incomplete_cleanup_for_an_escaped_descendant() {
    use std::ffi::OsStr;
    use std::time::{Duration, Instant};

    let exe = std::env::current_exe().expect("test executable path");
    let args = [
        OsStr::new("--exact"),
        OsStr::new("worker_escaped_descendant_pipe_holder_fixture"),
        OsStr::new("--ignored"),
        OsStr::new("--nocapture"),
    ];
    let cancellation = WorkerCancellation::new();
    let signal = cancellation.clone();
    let canceller = std::thread::spawn(move || {
        std::thread::sleep(Duration::from_millis(400));
        signal.cancel();
    });
    let started = Instant::now();
    let error = exchange_with_worker_cancellable(
        &exe,
        &args,
        &request(Operation::Ping),
        Duration::from_secs(10),
        &cancellation,
    )
    .expect_err("cancellation must not claim cleanup when an escaped descendant retains stdout");
    canceller.join().expect("cancellation thread should finish");

    #[cfg(unix)]
    assert!(
        matches!(error, TransportError::ContainmentCleanupFailed),
        "escaped Unix descendant cleanup must remain explicitly incomplete; got {error:?}"
    );
    #[cfg(windows)]
    assert!(
        matches!(error, TransportError::Cancelled),
        "the Windows Job Object should contain and terminate the descendant; got {error:?}"
    );
    assert!(
        started.elapsed() < Duration::from_secs(5),
        "cancellation cleanup must remain bounded"
    );
}



#[test]
#[ignore = "launched by malformed transport response regression"]
fn worker_malformed_response_fixture() {
    consume_fixture_request();
    std::io::stdout()
        .write_all(b"{not-json}")
        .expect("malformed response fixture should write");
}

#[test]
#[ignore = "launched by oversized transport response regression"]
fn worker_oversized_response_fixture() {
    consume_fixture_request();
    let chunk = [b'x'; 8 * 1024];
    let mut remaining = 8 * 1024 * 1024;
    let mut stdout = std::io::stdout().lock();
    while remaining > 0 {
        let count = remaining.min(chunk.len());
        stdout
            .write_all(&chunk[..count])
            .expect("oversized response fixture should write");
        remaining -= count;
    }
    stdout.flush().expect("oversized response fixture should flush");
}

#[test]
fn transport_rejects_malformed_child_response() {
    use std::ffi::OsStr;
    let exe = std::env::current_exe().expect("test executable path");
    let args = [
        OsStr::new("--exact"),
        OsStr::new("worker_malformed_response_fixture"),
        OsStr::new("--ignored"),
        OsStr::new("--nocapture"),
    ];
    let error = exchange_with_worker_timeout(
        &exe,
        &args,
        &request(Operation::Ping),
        std::time::Duration::from_secs(5),
    )
    .expect_err("malformed child output must not be accepted");
    assert!(
        matches!(
            error,
            TransportError::InvalidResponse(
                midsunday_restore_worker_protocol::ProtocolError::MalformedMessage
            )
        ),
        "malformed child output should be a protocol error; got {error:?}"
    );
}

#[test]
fn transport_rejects_multi_megabyte_child_response_after_bounded_drain() {
    use std::ffi::OsStr;
    use std::time::{Duration, Instant};
    let exe = std::env::current_exe().expect("test executable path");
    let args = [
        OsStr::new("--exact"),
        OsStr::new("worker_oversized_response_fixture"),
        OsStr::new("--ignored"),
        OsStr::new("--nocapture"),
    ];
    let started = Instant::now();
    let error = exchange_with_worker_timeout(
        &exe,
        &args,
        &request(Operation::Ping),
        Duration::from_secs(15),
    )
    .expect_err("oversized child output must not be accepted");
    assert!(
        matches!(
            error,
            TransportError::InvalidResponse(
                midsunday_restore_worker_protocol::ProtocolError::MessageTooLarge
            )
        ),
        "oversized child output should be rejected as too large; got {error:?}"
    );
    assert!(
        started.elapsed() < Duration::from_secs(15),
        "bounded output draining should finish promptly"
    );
}

#[test]
fn worker_rejects_deterministic_malformed_input_corpus_without_stdout() {
    let mut corpus = vec![
        b"null".to_vec(),
        b"[]".to_vec(),
        b"{}".to_vec(),
        b"{not-json}".to_vec(),
        br#"{"version":1,"version":1}"#.to_vec(),
        br#"{"version":1,"request_id":[],"nonce":[],"operation":"run_shell"}"#.to_vec(),
        vec![0xff, 0xfe, 0xfd],
        vec![b' '; midsunday_restore_worker_protocol::MAX_MESSAGE_BYTES + 1],
    ];

    for payload in corpus.drain(..) {
        let mut child = Command::new(worker())
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .spawn()
            .expect("worker process should start");
        child.stdin.take().expect("worker stdin should be piped")
            .write_all(&payload).expect("malformed corpus item should be delivered");
        let output = child.wait_with_output().expect("worker should exit");
        assert!(!output.status.success(), "malformed input must fail closed");
        assert!(output.stdout.is_empty(), "malformed input must never emit protocol output");
    }
}
