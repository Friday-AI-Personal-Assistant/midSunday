//! Cross-platform proof of the process-group primitive used to contain
//! Restore Worker descendants. This is a probe only; production transport
//! integration and stronger OS isolation remain separate gates.

use command_group::CommandGroup;
use std::{
    io::Read,
    process::{Command, Stdio},
    thread,
    time::{Duration, Instant},
};

/// Launched as a child test process. It creates a grandchild that inherits
/// stdout, then exits immediately. The grandchild therefore keeps the
/// parent's protocol pipe open after the direct child has exited.
#[test]
#[ignore = "launched by descendant_pipe_is_contained_and_reaped"]
fn descendant_pipe_holder_fixture() {
    let executable = std::env::current_exe().expect("test executable should be available");
    let _grandchild = Command::new(executable)
        .args([
            "--exact",
            "grandchild_sleep_fixture",
            "--ignored",
            "--nocapture",
        ])
        .stdin(Stdio::null())
        .stdout(Stdio::inherit())
        .stderr(Stdio::null())
        .spawn()
        .expect("grandchild fixture should start");
}

/// The process-group probe kills this fixture before its sleep expires.
#[test]
#[ignore = "launched by descendant_pipe_holder_fixture"]
fn grandchild_sleep_fixture() {
    thread::sleep(Duration::from_secs(30));
}

#[test]
fn descendant_pipe_is_contained_and_reaped() {
    let executable = std::env::current_exe().expect("test executable should be available");
    let mut command = Command::new(executable);
    command
        .args([
            "--exact",
            "descendant_pipe_holder_fixture",
            "--ignored",
            "--nocapture",
        ])
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::null());

    let mut group = command
        .group_spawn()
        .expect("worker fixture must start inside a process group");

    let stdout = group
        .inner()
        .stdout
        .take()
        .expect("fixture stdout must be piped");
    let reader = thread::spawn(move || {
        let mut bytes = Vec::new();
        stdout
            .take(16 * 1024)
            .read_to_end(&mut bytes)
            .expect("inherited pipe should be readable");
        bytes
    });

    // The direct child exits quickly, but the grandchild keeps the process
    // group and inherited stdout handle alive. GroupChild::try_wait must not
    // mistake leader exit for complete group termination.
    let deadline = Instant::now() + Duration::from_secs(5);
    let mut observed_group_alive = false;
    while Instant::now() < deadline {
        match group
            .try_wait()
            .expect("group liveness check must succeed") {
            None => {
                observed_group_alive = true;
                break;
            }
            Some(_) => thread::sleep(Duration::from_millis(10)),
        }
    }
    assert!(
        observed_group_alive,
        "group must remain alive while its descendant retains stdout"
    );
    thread::sleep(Duration::from_millis(150));
    assert!(
        !reader.is_finished(),
        "descendant must demonstrably retain the inherited stdout pipe"
    );

    group
        .kill()
        .expect("terminating the group must stop the inherited-pipe descendant");
    let status = group
        .wait()
        .expect("the process group must be fully reaped after termination");
    assert!(
        status.success(),
        "the direct fixture should exit successfully before group cleanup"
    );

    let _remaining_output = reader
        .join()
        .expect("stdout reader must finish after every contained writer exits");
}
