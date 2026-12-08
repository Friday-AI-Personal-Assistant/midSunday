//! Managed local inference session combining process, readiness, and generation.
use std::path::Path;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};
use serde::Serialize;
use crate::system_info::collect_known_process_memory;

use crate::llama_client::{wait_for_ready, GenerationCancellation, GenerationTokenUsage, LlamaClientError, LlamaHttpClient, ReadinessError};
use crate::llama_process::{LlamaServerProcess, ProcessStartError};
use crate::runtime::{GenerationRequest, RuntimeLifecycle, RuntimeStatus};


/// Bounded policy for an explicit runtime recovery attempt.
/// The maximum is deliberately small to prevent restart loops.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct RecoveryPolicy {
    pub max_attempts: u8,
    pub retry_delay: Duration,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RecoveryPolicyError {
    InvalidAttemptCount,
    InvalidRetryDelay,
}

impl Default for RecoveryPolicy {
    fn default() -> Self {
        Self { max_attempts: 2, retry_delay: Duration::from_secs(1) }
    }
}

impl RecoveryPolicy {
    pub fn validate(&self) -> Result<(), RecoveryPolicyError> {
        if !(1..=3).contains(&self.max_attempts) {
            return Err(RecoveryPolicyError::InvalidAttemptCount);
        }
        if self.retry_delay > Duration::from_secs(30) {
            return Err(RecoveryPolicyError::InvalidRetryDelay);
        }
        Ok(())
    }
}

#[derive(Debug)]
pub enum RuntimeSessionError {
    InvalidTiming,
    ProcessStart(ProcessStartError),
    Client(LlamaClientError),
    Readiness(ReadinessError),
    Generation(LlamaClientError),
    Cancelled,
    ProcessStop,
    InvalidState,
    RecoveryPolicy(RecoveryPolicyError),
    RecoveryExhausted { attempts: u8 },
}


/// Minimal process boundary so recovery can be tested without launching a real model.
trait ManagedServerProcess: Send {
    fn is_running(&mut self) -> std::io::Result<bool>;
    fn process_id(&self) -> Option<u32>;
    fn stop(&mut self) -> std::io::Result<()>;
}

impl ManagedServerProcess for LlamaServerProcess {
    fn is_running(&mut self) -> std::io::Result<bool> {
        LlamaServerProcess::is_running(self)
    }

    fn process_id(&self) -> Option<u32> {
        LlamaServerProcess::process_id(self)
    }

    fn stop(&mut self) -> std::io::Result<()> {
        LlamaServerProcess::stop(self)
    }
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct RuntimeStartupMemoryReport {
    pub status: String,
    pub startup_duration_ms: u64,
    pub initial_resident_bytes: Option<u64>,
    pub initial_virtual_bytes: Option<u64>,
    pub peak_resident_bytes: Option<u64>,
    pub peak_virtual_bytes: Option<u64>,
    pub peak_resident_growth_bytes: Option<i64>,
    pub peak_virtual_growth_bytes: Option<i64>,
    pub sample_count: u64,
    pub sampling_interval_ms: u64,
    pub captured_at_unix_seconds: u64,
}

/// Owns the child process and its loopback client as one lifecycle-managed unit.
///
/// The session is synchronous and bounded by the supplied HTTP/startup timeouts.
/// Dropping it also drops the process supervisor, which performs best-effort cleanup.
fn signed_memory_delta(initial: Option<u64>, peak: Option<u64>) -> Option<i64> {
    let (initial, peak) = (initial?, peak?);
    if peak >= initial {
        i64::try_from(peak - initial).ok()
    } else {
        i64::try_from(initial - peak).ok().map(|delta| -delta)
    }
}

pub struct LlamaRuntimeSession {
    process: Box<dyn ManagedServerProcess>,
    client: LlamaHttpClient,
    lifecycle: RuntimeLifecycle,
    config: crate::runtime::RuntimeConfig,
    startup_memory_report: RuntimeStartupMemoryReport,
}

impl LlamaRuntimeSession {
    pub fn start(
        config: &crate::runtime::RuntimeConfig,
        executable: &Path,
        model: &Path,
        startup_timeout: Duration,
        poll_interval: Duration,
        request_timeout: Duration,
    ) -> Result<Self, RuntimeSessionError> {
        if startup_timeout.is_zero() || poll_interval.is_zero() || request_timeout.is_zero() {
            return Err(RuntimeSessionError::InvalidTiming);
        }

        let startup_started_at = Instant::now();
        let mut process: Box<dyn ManagedServerProcess> = Box::new(
            LlamaServerProcess::start(config, executable, model)
                .map_err(RuntimeSessionError::ProcessStart)?,
        );
        let client = match LlamaHttpClient::new(config, request_timeout) {
            Ok(client) => client,
            Err(error) => {
                let _ = process.stop();
                return Err(RuntimeSessionError::Client(error));
            }
        };

        let mut lifecycle = RuntimeLifecycle::default();
        lifecycle.transition(RuntimeStatus::Stopped)
            .map_err(|_| RuntimeSessionError::InvalidState)?;
        lifecycle.transition(RuntimeStatus::Starting)
            .map_err(|_| RuntimeSessionError::InvalidState)?;

        // Sample only the known child PID while the server becomes ready.
        // The readiness poll interval bounds sampling frequency and avoids a
        // separate long-lived monitor thread during startup.
        let sampling_pid = process.process_id();
        let mut initial_resident_bytes: Option<u64> = None;
        let mut initial_virtual_bytes: Option<u64> = None;
        let mut peak_resident_bytes: Option<u64> = None;
        let mut peak_virtual_bytes: Option<u64> = None;
        let mut sample_count = 0u64;
        let mut last_sample = Instant::now();
        let sample_interval_ms = u64::try_from(poll_interval.as_millis()).unwrap_or(u64::MAX);
        let mut record_sample = |force: bool| {
            if !force && last_sample.elapsed() < poll_interval { return; }
            if let Some(pid) = sampling_pid {
                let snapshot = collect_known_process_memory(pid);
                if snapshot.status == "detected" {
                    if sample_count == 0 {
                        initial_resident_bytes = snapshot.resident_bytes;
                        initial_virtual_bytes = snapshot.virtual_bytes;
                    }
                    if let Some(value) = snapshot.resident_bytes {
                        peak_resident_bytes = Some(peak_resident_bytes.map_or(value, |peak| peak.max(value)));
                    }
                    if let Some(value) = snapshot.virtual_bytes {
                        peak_virtual_bytes = Some(peak_virtual_bytes.map_or(value, |peak| peak.max(value)));
                    }
                    sample_count = sample_count.saturating_add(1);
                }
            }
            last_sample = Instant::now();
        };
        record_sample(true);

        if let Err(error) = wait_for_ready(&client, startup_timeout, poll_interval, || {
            let running = process.is_running()?;
            if running { record_sample(false); }
            Ok(running)
        }) {
            let _ = process.stop();
            let _ = lifecycle.transition(RuntimeStatus::Failed);
            return Err(RuntimeSessionError::Readiness(error));
        }
        record_sample(true);
        drop(record_sample);

        lifecycle.transition(RuntimeStatus::Ready)
            .map_err(|_| RuntimeSessionError::InvalidState)?;

        let startup_duration_ms = u64::try_from(startup_started_at.elapsed().as_millis()).unwrap_or(u64::MAX);
        let startup_memory_report = RuntimeStartupMemoryReport {
            status: if sample_count > 0 { "detected".to_owned() } else { "unavailable".to_owned() },
            startup_duration_ms,
            initial_resident_bytes,
            initial_virtual_bytes,
            peak_resident_bytes,
            peak_virtual_bytes,
            peak_resident_growth_bytes: signed_memory_delta(initial_resident_bytes, peak_resident_bytes),
            peak_virtual_growth_bytes: signed_memory_delta(initial_virtual_bytes, peak_virtual_bytes),
            sample_count,
            sampling_interval_ms: sample_interval_ms,
            captured_at_unix_seconds: SystemTime::now().duration_since(UNIX_EPOCH)
                .map(|duration| duration.as_secs()).unwrap_or(0),
        };

        Ok(Self { process, client, lifecycle, config: config.clone(), startup_memory_report })
    }

    pub fn status(&self) -> RuntimeStatus {
        self.lifecycle.status()
    }

    pub fn startup_memory_report(&self) -> &RuntimeStartupMemoryReport {
        &self.startup_memory_report
    }

    /// Returns a PID only for the live managed child; it is never exposed to the UI.
    pub fn process_memory_sampling_target(&mut self) -> Option<u32> {
        match self.process.is_running() {
            Ok(true) => self.process.process_id(),
            _ => None,
        }
    }

    /// Samples memory for the managed child only; the PID remains internal.
    pub fn process_memory_snapshot(&mut self) -> crate::system_info::ProcessMemorySnapshot {
        match self.process.is_running() {
            Ok(true) => match self.process.process_id() {
                Some(pid) => crate::system_info::collect_known_process_memory(pid),
                None => crate::system_info::ProcessMemorySnapshot {
                    status: "unavailable".to_owned(), resident_bytes: None, virtual_bytes: None,
                },
            },
            Ok(false) => crate::system_info::ProcessMemorySnapshot {
                status: "not_running".to_owned(), resident_bytes: None, virtual_bytes: None,
            },
            Err(_) => crate::system_info::ProcessMemorySnapshot {
                status: "unavailable".to_owned(), resident_bytes: None, virtual_bytes: None,
            },
        }
    }

    /// Generate one bounded, non-streaming response from the local server.
    pub fn generate(&mut self, request: &GenerationRequest) -> Result<String, RuntimeSessionError> {
        request.validate().map_err(|_| {
            RuntimeSessionError::Generation(LlamaClientError::InvalidGenerationRequest)
        })?;
        self.lifecycle.transition(RuntimeStatus::Generating)
            .map_err(|_| RuntimeSessionError::InvalidState)?;

        match self.client.generate(request) {
            Ok(response) => {
                self.lifecycle.transition(RuntimeStatus::Ready)
                    .map_err(|_| RuntimeSessionError::InvalidState)?;
                Ok(response)
            }
            Err(error) => {
                let _ = self.lifecycle.transition(RuntimeStatus::Failed);
                Err(RuntimeSessionError::Generation(error))
            }
        }
    }

    /// Generate streaming text deltas. The cancellation handle may be cloned
    /// before this call and triggered from another thread while generation runs.
    pub fn generate_streaming<F>(
        &mut self,
        request: &GenerationRequest,
        cancellation: &GenerationCancellation,
        on_delta: F,
    ) -> Result<Option<GenerationTokenUsage>, RuntimeSessionError>
    where
        F: FnMut(&str),
    {
        request.validate().map_err(|_| {
            RuntimeSessionError::Generation(LlamaClientError::InvalidGenerationRequest)
        })?;
        self.lifecycle.transition(RuntimeStatus::Generating)
            .map_err(|_| RuntimeSessionError::InvalidState)?;

        match self.client.generate_streaming(request, cancellation, on_delta) {
            Ok(usage) => {
                self.lifecycle.transition(RuntimeStatus::Ready)
                    .map_err(|_| RuntimeSessionError::InvalidState)?;
                Ok(usage)
            }
            Err(LlamaClientError::Cancelled) => {
                self.lifecycle.transition(RuntimeStatus::Ready)
                    .map_err(|_| RuntimeSessionError::InvalidState)?;
                Err(RuntimeSessionError::Cancelled)
            }
            Err(error) => {
                let _ = self.lifecycle.transition(RuntimeStatus::Failed);
                Err(RuntimeSessionError::Generation(error))
            }
        }
    }


    /// Explicitly recover a failed/stopped session with a bounded number of
    /// fresh process launches. This method never runs an unbounded restart loop.
    pub fn recover(
        &mut self,
        executable: &Path,
        model: &Path,
        startup_timeout: Duration,
        poll_interval: Duration,
        policy: RecoveryPolicy,
    ) -> Result<(), RuntimeSessionError> {
        self.recover_with(
            startup_timeout,
            poll_interval,
            policy,
            |config, executable, model| {
                LlamaServerProcess::start(config, executable, model)
                    .map(|process| Box::new(process) as Box<dyn ManagedServerProcess>)
            },
            executable,
            model,
        )
    }

    fn recover_with<F>(
        &mut self,
        startup_timeout: Duration,
        poll_interval: Duration,
        policy: RecoveryPolicy,
        mut start_process: F,
        executable: &Path,
        model: &Path,
    ) -> Result<(), RuntimeSessionError>
    where
        F: FnMut(
            &crate::runtime::RuntimeConfig,
            &Path,
            &Path,
        ) -> Result<Box<dyn ManagedServerProcess>, ProcessStartError>,
    {
        policy.validate().map_err(RuntimeSessionError::RecoveryPolicy)?;
        if startup_timeout.is_zero() || poll_interval.is_zero() {
            return Err(RuntimeSessionError::InvalidTiming);
        }
        match self.lifecycle.status() {
            RuntimeStatus::Failed | RuntimeStatus::Stopped => {}
            _ => return Err(RuntimeSessionError::InvalidState),
        }

        self.process.stop().map_err(|_error| {
            let _ = self.lifecycle.transition(RuntimeStatus::Failed);
            RuntimeSessionError::ProcessStop
        })?;
        if self.lifecycle.status() == RuntimeStatus::Failed {
            self.lifecycle.transition(RuntimeStatus::Stopped)
                .map_err(|_| RuntimeSessionError::InvalidState)?;
        }

        for attempt in 1..=policy.max_attempts {
            self.lifecycle.transition(RuntimeStatus::Starting)
                .map_err(|_| RuntimeSessionError::InvalidState)?;

            let mut process = match start_process(&self.config, executable, model) {
                Ok(process) => process,
                Err(_error) => {
                    self.lifecycle.transition(RuntimeStatus::Failed)
                        .map_err(|_| RuntimeSessionError::InvalidState)?;
                    if attempt < policy.max_attempts {
                        self.lifecycle.transition(RuntimeStatus::Stopped)
                            .map_err(|_| RuntimeSessionError::InvalidState)?;
                        if !policy.retry_delay.is_zero() {
                            std::thread::sleep(policy.retry_delay);
                        }
                    }
                    continue;
                }
            };

            match wait_for_ready(&self.client, startup_timeout, poll_interval, || {
                process.is_running()
            }) {
                Ok(()) => {
                    self.process = process;
                    self.lifecycle.transition(RuntimeStatus::Ready)
                        .map_err(|_| RuntimeSessionError::InvalidState)?;
                    return Ok(());
                }
                Err(_error) => {
                    let _ = process.stop();
                    self.lifecycle.transition(RuntimeStatus::Failed)
                        .map_err(|_| RuntimeSessionError::InvalidState)?;
                    if attempt < policy.max_attempts {
                        self.lifecycle.transition(RuntimeStatus::Stopped)
                            .map_err(|_| RuntimeSessionError::InvalidState)?;
                        if !policy.retry_delay.is_zero() {
                            std::thread::sleep(policy.retry_delay);
                        }
                    }
                }
            }
        }

        Err(RuntimeSessionError::RecoveryExhausted {
            attempts: policy.max_attempts,
        })
    }

    pub fn stop(&mut self) -> Result<(), RuntimeSessionError> {
        if self.lifecycle.status() == RuntimeStatus::Stopped {
            return Ok(());
        }

        if let Err(error) = self.process.stop() {
            let _ = self.lifecycle.transition(RuntimeStatus::Failed);
            return Err(RuntimeSessionError::ProcessStop);
        }

        self.lifecycle.transition(RuntimeStatus::Stopped)
            .map_err(|_| RuntimeSessionError::InvalidState)
    }
}


#[cfg(test)]
mod recovery_policy_tests {
    use super::*;

    #[test]
    fn process_and_recovery_errors_do_not_retain_low_level_details() {
        assert_eq!(format!("{:?}", RuntimeSessionError::ProcessStop), "ProcessStop");
        assert_eq!(
            format!("{:?}", RuntimeSessionError::RecoveryExhausted { attempts: 2 }),
            "RecoveryExhausted { attempts: 2 }"
        );
    }

    #[test]
    fn default_recovery_policy_is_bounded_and_valid() {
        let policy = RecoveryPolicy::default();
        assert_eq!(policy.max_attempts, 2);
        assert_eq!(policy.validate(), Ok(()));
    }

    #[test]
    fn recovery_policy_rejects_zero_attempts() {
        let policy = RecoveryPolicy { max_attempts: 0, retry_delay: Duration::ZERO };
        assert_eq!(policy.validate(), Err(RecoveryPolicyError::InvalidAttemptCount));
    }

    #[test]
    fn recovery_policy_rejects_more_than_three_attempts() {
        let policy = RecoveryPolicy { max_attempts: 4, retry_delay: Duration::ZERO };
        assert_eq!(policy.validate(), Err(RecoveryPolicyError::InvalidAttemptCount));
    }

    #[test]
    fn recovery_policy_rejects_retry_delays_over_thirty_seconds() {
        let policy = RecoveryPolicy {
            max_attempts: 2,
            retry_delay: Duration::from_secs(31),
        };
        assert_eq!(policy.validate(), Err(RecoveryPolicyError::InvalidRetryDelay));
    }

    #[test]
    fn recovery_policy_accepts_the_maximum_retry_delay() {
        let policy = RecoveryPolicy {
            max_attempts: 3,
            retry_delay: Duration::from_secs(30),
        };
        assert_eq!(policy.validate(), Ok(()));
    }
}

#[cfg(test)]
mod recovery_integration_tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;
    use std::sync::{Arc, atomic::{AtomicBool, AtomicUsize, Ordering}};
    use std::thread;

    struct FakeProcess {
        running: Arc<AtomicBool>,
        stop_count: Arc<AtomicUsize>,
    }

    impl ManagedServerProcess for FakeProcess {
        fn is_running(&mut self) -> std::io::Result<bool> {
            Ok(self.running.load(Ordering::SeqCst))
        }

        fn process_id(&self) -> Option<u32> {
            // The fake process does not own an operating-system child.
            None
        }

        fn stop(&mut self) -> std::io::Result<()> {
            self.stop_count.fetch_add(1, Ordering::SeqCst);
            self.running.store(false, Ordering::SeqCst);
            Ok(())
        }
    }

    fn ready_server() -> (u16, thread::JoinHandle<()>) {
        let listener = TcpListener::bind(("127.0.0.1", 0)).unwrap();
        let port = listener.local_addr().unwrap().port();
        let handle = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            let mut request = [0_u8; 1024];
            let _ = stream.read(&mut request);
            let body = r#"{"status":"ok"}"#;
            write!(
                stream,
                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                body.len(),
                body
            ).unwrap();
            stream.flush().unwrap();
        });
        (port, handle)
    }

    fn failed_session(port: u16) -> (LlamaRuntimeSession, Arc<AtomicUsize>) {
        let config = crate::runtime::RuntimeConfig {
            host: "127.0.0.1".to_owned(),
            port,
            ..crate::runtime::RuntimeConfig::default()
        };
        let client = LlamaHttpClient::new(&config, Duration::from_secs(1)).unwrap();
        let mut lifecycle = RuntimeLifecycle::default();
        lifecycle.transition(RuntimeStatus::Stopped).unwrap();
        lifecycle.transition(RuntimeStatus::Starting).unwrap();
        lifecycle.transition(RuntimeStatus::Failed).unwrap();
        let original_running = Arc::new(AtomicBool::new(true));
        let stop_count = Arc::new(AtomicUsize::new(0));
        let process = FakeProcess {
            running: original_running,
            stop_count: stop_count.clone(),
        };
        (
            LlamaRuntimeSession {
                process: Box::new(process),
                client,
                lifecycle,
                config,
                startup_memory_report: RuntimeStartupMemoryReport {
                    status: "unavailable".to_owned(),
                    startup_duration_ms: 0,
                    initial_resident_bytes: None,
                    initial_virtual_bytes: None,
                    peak_resident_bytes: None,
                    peak_virtual_bytes: None,
                    peak_resident_growth_bytes: None,
                    peak_virtual_growth_bytes: None,
                    sample_count: 0,
                    sampling_interval_ms: 0,
                    captured_at_unix_seconds: 0,
                },
            },
            stop_count,
        )
    }

    fn no_delay_policy(attempts: u8) -> RecoveryPolicy {
        RecoveryPolicy { max_attempts: attempts, retry_delay: Duration::ZERO }
    }

    #[test]
    fn startup_memory_delta_reports_growth_and_missing_values() {
        assert_eq!(signed_memory_delta(Some(100), Some(150)), Some(50));
        assert_eq!(signed_memory_delta(Some(150), Some(100)), Some(-50));
        assert_eq!(signed_memory_delta(Some(100), Some(100)), Some(0));
        assert_eq!(signed_memory_delta(None, Some(150)), None);
        assert_eq!(signed_memory_delta(Some(u64::MAX), Some(0)), None);
    }

    #[test]
    fn recovery_replaces_failed_process_and_returns_to_ready() {
        let (port, server) = ready_server();
        let (mut session, old_stop_count) = failed_session(port);
        let new_running = Arc::new(AtomicBool::new(true));
        let new_stop_count = Arc::new(AtomicUsize::new(0));
        let result = session.recover_with(
            Duration::from_secs(1),
            Duration::from_millis(5),
            no_delay_policy(1),
            {
                let running = new_running.clone();
                let stops = new_stop_count.clone();
                move |_, _, _| Ok(Box::new(FakeProcess {
                    running: running.clone(),
                    stop_count: stops.clone(),
                }) as Box<dyn ManagedServerProcess>)
            },
            Path::new("fake-server"),
            Path::new("fake-model"),
        );
        assert!(result.is_ok());
        assert_eq!(session.status(), RuntimeStatus::Ready);
        assert_eq!(old_stop_count.load(Ordering::SeqCst), 1);
        assert_eq!(new_stop_count.load(Ordering::SeqCst), 0);
        server.join().unwrap();
    }

    #[test]
    fn recovery_retries_startup_failure_then_succeeds() {
        let (port, server) = ready_server();
        let (mut session, _) = failed_session(port);
        let attempts = Arc::new(AtomicUsize::new(0));
        let running = Arc::new(AtomicBool::new(true));
        let stops = Arc::new(AtomicUsize::new(0));
        let result = session.recover_with(
            Duration::from_secs(1),
            Duration::from_millis(5),
            no_delay_policy(2),
            {
                let attempts = attempts.clone();
                let running = running.clone();
                let stops = stops.clone();
                move |_, _, _| {
                    if attempts.fetch_add(1, Ordering::SeqCst) == 0 {
                        Err(ProcessStartError::ExecutableNotFound)
                    } else {
                        Ok(Box::new(FakeProcess {
                            running: running.clone(),
                            stop_count: stops.clone(),
                        }) as Box<dyn ManagedServerProcess>)
                    }
                }
            },
            Path::new("fake-server"),
            Path::new("fake-model"),
        );
        assert!(result.is_ok());
        assert_eq!(attempts.load(Ordering::SeqCst), 2);
        assert_eq!(session.status(), RuntimeStatus::Ready);
        server.join().unwrap();
    }

    #[test]
    fn recovery_exhaustion_reports_attempt_count_and_leaves_failed_state() {
        let listener = TcpListener::bind(("127.0.0.1", 0)).unwrap();
        let port = listener.local_addr().unwrap().port();
        drop(listener);
        let (mut session, _) = failed_session(port);
        let attempts = Arc::new(AtomicUsize::new(0));
        let result = session.recover_with(
            Duration::from_millis(20),
            Duration::from_millis(5),
            no_delay_policy(3),
            {
                let attempts = attempts.clone();
                move |_, _, _| {
                    attempts.fetch_add(1, Ordering::SeqCst);
                    Err(ProcessStartError::ExecutableNotFound)
                }
            },
            Path::new("missing-server"),
            Path::new("missing-model"),
        );
        assert!(matches!(
            result,
            Err(RuntimeSessionError::RecoveryExhausted { attempts: 3, .. })
        ));
        assert_eq!(attempts.load(Ordering::SeqCst), 3);
        assert_eq!(session.status(), RuntimeStatus::Failed);
    }

    #[test]
    fn recovery_stops_each_replacement_that_never_becomes_ready() {
        // Reserve and release a loopback port so every health request is refused.
        let listener = TcpListener::bind(("127.0.0.1", 0)).unwrap();
        let port = listener.local_addr().unwrap().port();
        drop(listener);

        let (mut session, old_stop_count) = failed_session(port);
        let attempts = Arc::new(AtomicUsize::new(0));
        let replacement_stop_count = Arc::new(AtomicUsize::new(0));
        let result = session.recover_with(
            Duration::from_millis(30),
            Duration::from_millis(5),
            no_delay_policy(2),
            {
                let attempts = attempts.clone();
                let stops = replacement_stop_count.clone();
                move |_, _, _| {
                    attempts.fetch_add(1, Ordering::SeqCst);
                    Ok(Box::new(FakeProcess {
                        running: Arc::new(AtomicBool::new(true)),
                        stop_count: stops.clone(),
                    }) as Box<dyn ManagedServerProcess>)
                }
            },
            Path::new("fake-server"),
            Path::new("fake-model"),
        );

        assert!(matches!(
            result,
            Err(RuntimeSessionError::RecoveryExhausted { attempts: 2, .. })
        ));
        assert_eq!(attempts.load(Ordering::SeqCst), 2);
        assert_eq!(old_stop_count.load(Ordering::SeqCst), 1);
        assert_eq!(replacement_stop_count.load(Ordering::SeqCst), 2);
        assert_eq!(session.status(), RuntimeStatus::Failed);
    }

    #[test]
    fn recovery_is_rejected_while_session_is_ready() {
        let (mut session, _) = failed_session(1);
        session.lifecycle.transition(RuntimeStatus::Stopped).unwrap();
        session.lifecycle.transition(RuntimeStatus::Starting).unwrap();
        session.lifecycle.transition(RuntimeStatus::Ready).unwrap();
        let result = session.recover_with(
            Duration::from_secs(1),
            Duration::from_millis(5),
            no_delay_policy(1),
            |_, _, _| Err(ProcessStartError::ExecutableNotFound),
            Path::new("fake-server"),
            Path::new("fake-model"),
        );
        assert!(matches!(result, Err(RuntimeSessionError::InvalidState)));
        assert_eq!(session.status(), RuntimeStatus::Ready);
    }

    #[test]
    fn recovery_rejects_invalid_policy_before_stopping_the_existing_process() {
        let listener = TcpListener::bind(("127.0.0.1", 0)).unwrap();
        let port = listener.local_addr().unwrap().port();
        drop(listener);
        let (mut session, stop_count) = failed_session(port);
        let error = session.recover_with(
            Duration::from_secs(1),
            Duration::from_millis(10),
            RecoveryPolicy { max_attempts: 0, retry_delay: Duration::ZERO },
            |_, _, _| unreachable!("invalid policy must be rejected before a new process starts"),
            Path::new("unused-server"),
            Path::new("unused-model.gguf"),
        );
        assert!(matches!(error, Err(RuntimeSessionError::RecoveryPolicy(RecoveryPolicyError::InvalidAttemptCount))));
        assert_eq!(stop_count.load(Ordering::SeqCst), 0);
        assert_eq!(session.status(), RuntimeStatus::Failed);
        drop(session);
    }

    #[test]
    fn recovery_rejects_zero_timing_before_stopping_the_existing_process() {
        let listener = TcpListener::bind(("127.0.0.1", 0)).unwrap();
        let port = listener.local_addr().unwrap().port();
        drop(listener);
        let (mut session, stop_count) = failed_session(port);
        let error = session.recover_with(
            Duration::ZERO,
            Duration::from_millis(10),
            RecoveryPolicy::default(),
            |_, _, _| unreachable!("invalid timing must be rejected before a new process starts"),
            Path::new("unused-server"),
            Path::new("unused-model.gguf"),
        );
        assert!(matches!(error, Err(RuntimeSessionError::InvalidTiming)));
        assert_eq!(stop_count.load(Ordering::SeqCst), 0);
        assert_eq!(session.status(), RuntimeStatus::Failed);
        drop(session);
    }

}

