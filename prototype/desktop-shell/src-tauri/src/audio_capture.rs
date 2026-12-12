//! Explicit, bounded native microphone capture using CPAL.
//!
//! Audio is held only in process memory. This module has no file, database,
//! network, or frontend sample-export path. A completed capture is available
//! to the native speech pipeline for at most 60 seconds, then discarded.

use crate::speech::{AudioFormat, AudioInput, AudioSampleFormat, CaptureBuffer};
use cpal::traits::{DeviceTrait, HostTrait, StreamTrait};
use serde::Serialize;
use std::str::FromStr;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{sync_channel, Receiver, SyncSender, TrySendError};
use std::sync::{Arc, Mutex, Weak};
use std::thread::{self, JoinHandle};
use std::time::Duration;

pub const MAX_CAPTURE_SECONDS: u16 = 120;
const COMPLETED_AUDIO_TTL_SECONDS: u64 = 60;
const AUDIO_QUEUE_BLOCKS: usize = 8;
const MAX_CALLBACK_SAMPLES: usize = 16_384;

#[derive(Clone, Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct AudioCaptureStatus {
    pub status: String,
    pub session_id: Option<u64>,
    pub sample_count: usize,
    pub sample_rate_hz: Option<u32>,
    pub channels: Option<u8>,
    pub audio_ready: bool,
    pub message: Option<String>,
}

struct ActiveCapture {
    id: u64,
    _stream: cpal::Stream,
    worker: Option<JoinHandle<Result<AudioInput, String>>>,
    callback_failed: Arc<AtomicBool>,
    overflowed: Arc<AtomicBool>,
    discard: Arc<AtomicBool>,
    sample_count: Arc<std::sync::atomic::AtomicUsize>,
    sample_rate_hz: u32,
    channels: u8,
}

struct CompletedCapture {
    id: u64,
    audio: AudioInput,
}

#[derive(Default)]
struct CaptureInner {
    // Backend-authoritative privacy and per-mode permissions. Derived Default
    // keeps every gate closed until the UI synchronizes saved user choices.
    privacy_enabled: bool,
    awareness_enabled: bool,
    voice_conversation_enabled: bool,
    push_to_talk_enabled: bool,
    active: Option<ActiveCapture>,
    completed: Option<CompletedCapture>,
    last_error: Option<String>,
    next_id: u64,
}

#[derive(Clone, Default)]
pub struct AudioCaptureManager {
    inner: Arc<Mutex<CaptureInner>>,
    transcription_cancel: Arc<AtomicBool>,
}

impl AudioCaptureManager {
    pub fn start(
        &self,
        device_id: Option<String>,
        max_duration_seconds: u16,
    ) -> Result<AudioCaptureStatus, String> {
        if max_duration_seconds == 0 || max_duration_seconds > MAX_CAPTURE_SECONDS {
            return Err(format!("Push-to-talk duration must be between 1 and {MAX_CAPTURE_SECONDS} seconds."));
        }

        // Hold the state lock until stream installation. A concurrent privacy-off
        // command waits for startup to finish, then immediately tears it down.
        let mut inner = self.inner.lock().map_err(|_| "Audio capture state is unavailable.".to_owned())?;
        if !inner.privacy_enabled {
            return Err("Microphone privacy is disabled. Enable it in Voice & microphone privacy settings before starting capture.".to_owned());
        }
        if !inner.push_to_talk_enabled {
            return Err("Push-to-Talk is disabled. Enable this mode in Voice & microphone privacy settings before starting a push-to-talk capture.".to_owned());
        }
        if inner.active.is_some() {
            return Err("A microphone capture is already active.".to_owned());
        }

        let host = cpal::default_host();
        let device = match device_id {
            Some(value) => {
                let parsed = cpal::DeviceId::from_str(&value)
                    .map_err(|_| "The selected microphone identifier is invalid. Refresh the device list and try again.".to_owned())?;
                host.device_by_id(&parsed)
                    .ok_or_else(|| "The selected microphone is no longer available. Refresh the device list.".to_owned())?
            }
            None => host.default_input_device()
                .ok_or_else(|| "No default microphone is available. Connect an input device and try again.".to_owned())?,
        };
        if !device.supports_input() {
            return Err("The selected device does not support microphone input.".to_owned());
        }

        // Opening and starting the stream is the explicit OS permission trigger.
        // The command is run on a blocking worker by the Tauri boundary.
        let supported = device.default_input_config()
            .map_err(|error| format!("Could not access the microphone configuration. Check operating-system microphone privacy settings: {error}"))?;
        let sample_format = supported.sample_format();
        let config: cpal::StreamConfig = supported.into();
        let sample_rate_hz = config.sample_rate;
        let channels = u8::try_from(config.channels)
            .map_err(|_| "The microphone reports an unsupported channel count.".to_owned())?;
        if !(8_000..=48_000).contains(&sample_rate_hz) || !(1..=2).contains(&channels) {
            return Err("This microphone's default format is not supported yet. Choose a device offering 8–48 kHz mono or stereo input.".to_owned());
        }

        let format = AudioFormat {
            sample_rate_hz,
            channels,
            sample_format: AudioSampleFormat::Float32,
        };
        // A bounded SPSC-style handoff keeps the real-time CPAL callback away
        // from the capture-state mutex and the growing recording buffer. Reusable
        // blocks are preallocated before the microphone stream starts.
        let capture_buffer = CaptureBuffer::new(format, max_duration_seconds)
            .map_err(|_| "Could not allocate the bounded microphone buffer.".to_owned())?;
        let (queue_tx, queue_rx) = sync_channel::<Vec<f32>>(AUDIO_QUEUE_BLOCKS);
        let (free_tx, free_rx) = sync_channel::<Vec<f32>>(AUDIO_QUEUE_BLOCKS);
        for _ in 0..AUDIO_QUEUE_BLOCKS {
            free_tx.send(Vec::with_capacity(MAX_CALLBACK_SAMPLES))
                .map_err(|_| "Could not prepare the microphone audio queue.".to_owned())?;
        }
        let callback_failed = Arc::new(AtomicBool::new(false));
        let overflowed = Arc::new(AtomicBool::new(false));
        let discard = Arc::new(AtomicBool::new(false));
        let sample_count = Arc::new(std::sync::atomic::AtomicUsize::new(0));

        let worker_failed = Arc::clone(&callback_failed);
        let worker_discard = Arc::clone(&discard);
        let worker_free_tx = free_tx.clone();
        let worker = thread::Builder::new()
            .name("midsunday-audio-queue".to_owned())
            .spawn(move || {
                let mut buffer = capture_buffer;
                while let Ok(mut block) = queue_rx.recv() {
                    if !worker_discard.load(Ordering::Acquire) {
                        if buffer.append(&block).is_err() {
                            worker_failed.store(true, Ordering::Release);
                        }
                    }
                    block.clear();
                    let _ = worker_free_tx.try_send(block);
                }
                if worker_discard.load(Ordering::Acquire) {
                    return Err("Audio capture was discarded.".to_owned());
                }
                if worker_failed.load(Ordering::Acquire) {
                    return Err("The microphone audio queue could not safely process a captured block.".to_owned());
                }
                buffer.finish().map_err(|_| "The captured microphone audio could not be finalised.".to_owned())
            })
            .map_err(|error| format!("Could not start the microphone audio worker: {error}"))?;

        let stream_free_rx = free_rx;
        let stream_free_tx = free_tx;
        let stream_queue_tx = queue_tx;
        let stream_overflowed = Arc::clone(&overflowed);
        let stream_sample_count = Arc::clone(&sample_count);
        let error_buffer = Arc::clone(&callback_failed);

        let stream = match sample_format {
            cpal::SampleFormat::F32 => device.build_input_stream::<f32, _, _>(
                config,
                move |data, _| enqueue_audio_block(
                    &stream_free_rx, &stream_free_tx, &stream_queue_tx,
                    data.iter().copied(), data.len(), &stream_overflowed, &stream_sample_count,
                ),
                move |_error| error_buffer.store(true, Ordering::Release),
                None,
            ),
            cpal::SampleFormat::I16 => device.build_input_stream::<i16, _, _>(
                config,
                move |data, _| enqueue_audio_block(
                    &stream_free_rx, &stream_free_tx, &stream_queue_tx,
                    data.iter().map(|sample| *sample as f32 / 32_768.0), data.len(),
                    &stream_overflowed, &stream_sample_count,
                ),
                move |_error| error_buffer.store(true, Ordering::Release),
                None,
            ),
            cpal::SampleFormat::U16 => device.build_input_stream::<u16, _, _>(
                config,
                move |data, _| enqueue_audio_block(
                    &stream_free_rx, &stream_free_tx, &stream_queue_tx,
                    data.iter().map(|sample| (*sample as f32 - 32_768.0) / 32_768.0), data.len(),
                    &stream_overflowed, &stream_sample_count,
                ),
                move |_error| error_buffer.store(true, Ordering::Release),
                None,
            ),
            other => {
                drop(worker);
                return Err(format!("The microphone uses an unsupported sample format ({other:?})."));
            }
        }.map_err(|error| format!("Could not open the microphone stream. Check microphone permissions and that the device is not busy: {error}"))?;

        if let Err(error) = stream.play() {
            drop(stream);
            drop(worker);
            return Err(format!("Microphone access could not start. Check operating-system privacy permissions and device availability: {error}"));
        }

        inner.next_id = inner.next_id.wrapping_add(1).max(1);
        let session_id = inner.next_id;
        inner.completed = None;
        inner.last_error = None;
        inner.active = Some(ActiveCapture {
            id: session_id,
            _stream: stream,
            worker: Some(worker),
            callback_failed,
            overflowed,
            discard,
            sample_count,
            sample_rate_hz,
            channels,
        });
        drop(inner);

        let weak = Arc::downgrade(&self.inner);
        thread::spawn(move || {
            thread::sleep(Duration::from_secs(max_duration_seconds as u64));
            finish_if_active(weak.clone(), session_id);
            thread::sleep(Duration::from_secs(COMPLETED_AUDIO_TTL_SECONDS));
            discard_expired(weak, session_id);
        });

        Ok(AudioCaptureStatus {
            status: "listening".to_owned(),
            session_id: Some(session_id),
            sample_count: 0,
            sample_rate_hz: Some(sample_rate_hz),
            channels: Some(channels),
            audio_ready: false,
            message: Some("Microphone is active. Stop or cancel at any time; capture ends automatically at the selected limit.".to_owned()),
        })
    }

    pub fn stop(&self) -> Result<AudioCaptureStatus, String> {
        let session_id = self.current_session_id()?;
        finish_if_active(Arc::downgrade(&self.inner), session_id);
        Ok(self.status())
    }

    /// Change the backend-authoritative microphone gate. Closing it drops the
    /// stream and destroys active and completed in-memory audio immediately.
    pub fn set_privacy_enabled(&self, enabled: bool) -> Result<AudioCaptureStatus, String> {
        let mut inner = self.inner.lock().map_err(|_| "Audio capture state is unavailable.".to_owned())?;
        inner.privacy_enabled = enabled;
        if !enabled {
            self.transcription_cancel.store(true, Ordering::Release);
            if let Some(active) = inner.active.as_ref() { active.discard.store(true, Ordering::Release); }
            inner.active.take();
            inner.completed.take();
            inner.last_error = None;
            return Ok(privacy_disabled_status());
        }
        Ok(idle_status())
    }

    /// Store one independent mode preference in the native permission gate.
    /// Disabling Push-to-Talk also destroys any active/completed PTT audio.
    pub fn set_voice_mode_enabled(&self, mode: &str, enabled: bool) -> Result<AudioCaptureStatus, String> {
        let mut inner = self.inner.lock().map_err(|_| "Audio capture state is unavailable.".to_owned())?;
        match mode {
            "awareness" => inner.awareness_enabled = enabled,
            "voiceConversation" => inner.voice_conversation_enabled = enabled,
            "pushToTalk" => {
                inner.push_to_talk_enabled = enabled;
                if !enabled {
                    self.transcription_cancel.store(true, Ordering::Release);
                    if let Some(active) = inner.active.as_ref() { active.discard.store(true, Ordering::Release); }
                    inner.active.take();
                    inner.completed.take();
                    inner.last_error = None;
                }
            }
            _ => return Err("Unknown voice mode. Choose Awareness, Voice Conversation, or Push-to-Talk.".to_owned()),
        }
        let privacy_enabled = inner.privacy_enabled;
        drop(inner);
        Ok(if privacy_enabled { idle_status() } else { privacy_disabled_status() })
    }

    pub fn cancel(&self) -> Result<AudioCaptureStatus, String> {
        let mut inner = self.inner.lock().map_err(|_| "Audio capture state is unavailable.".to_owned())?;
        if let Some(active) = inner.active.as_ref() { active.discard.store(true, Ordering::Release); }
        inner.active.take();
        inner.completed.take();
        inner.last_error = None;
        self.transcription_cancel.store(true, Ordering::Release);
        let privacy_enabled = inner.privacy_enabled;
        drop(inner);
        Ok(if privacy_enabled { idle_status() } else { privacy_disabled_status() })
    }

    pub fn status(&self) -> AudioCaptureStatus {
        let Ok(inner) = self.inner.lock() else {
            return AudioCaptureStatus {
                status: "unavailable".to_owned(),
                session_id: None,
                sample_count: 0,
                sample_rate_hz: None,
                channels: None,
                audio_ready: false,
                message: Some("Audio capture state could not be read.".to_owned()),
            };
        };
        if let Some(active) = inner.active.as_ref() {
            let sample_count = active.sample_count.load(Ordering::Acquire);
            return AudioCaptureStatus {
                status: "listening".to_owned(),
                session_id: Some(active.id),
                sample_count,
                sample_rate_hz: Some(active.sample_rate_hz),
                channels: Some(active.channels),
                audio_ready: false,
                message: Some(if active.overflowed.load(Ordering::Acquire) {
                    "The audio queue is overloaded. Stop this recording; incomplete audio will be discarded. Try again with a shorter recording or another microphone.".to_owned()
                } else if active.callback_failed.load(Ordering::Acquire) {
                    "The microphone reported a stream error. Stop this recording; reconnect or reselect the microphone before retrying.".to_owned()
                } else {
                    "Microphone is active.".to_owned()
                }),
            };
        }
        if let Some(completed) = inner.completed.as_ref() {
            return AudioCaptureStatus {
                status: "completed".to_owned(),
                session_id: Some(completed.id),
                sample_count: completed.audio.samples.len(),
                sample_rate_hz: Some(completed.audio.format.sample_rate_hz),
                channels: Some(completed.audio.format.channels),
                audio_ready: true,
                message: Some("A short-lived in-memory capture is ready for the local speech pipeline.".to_owned()),
            };
        }
        if let Some(message) = inner.last_error.as_ref() {
            return AudioCaptureStatus {
                status: "failed".to_owned(),
                session_id: None,
                sample_count: 0,
                sample_rate_hz: None,
                channels: None,
                audio_ready: false,
                message: Some(message.clone()),
            };
        }
        if inner.privacy_enabled { idle_status() } else { privacy_disabled_status() }
    }

    /// Consume completed audio from native Rust speech code. Samples are never
    /// returned through a Tauri command or copied into frontend JavaScript.
    pub fn take_completed_audio(&self) -> Result<Option<AudioInput>, String> {
        let mut inner = self.inner.lock().map_err(|_| "Audio capture state is unavailable.".to_owned())?;
        if !inner.privacy_enabled {
            inner.completed.take();
            return Ok(None);
        }
        Ok(inner.completed.take().map(|completed| completed.audio))
    }

    /// Consume completed audio with a cancellation token tied to privacy and PTT.
    pub fn take_completed_audio_for_transcription(&self) -> Result<Option<(AudioInput, Arc<AtomicBool>)>, String> {
        let mut inner = self.inner.lock().map_err(|_| "Audio capture state is unavailable.".to_owned())?;
        if !inner.privacy_enabled || !inner.push_to_talk_enabled {
            inner.completed.take();
            return Ok(None);
        }
        let Some(completed) = inner.completed.take() else { return Ok(None); };
        self.transcription_cancel.store(false, Ordering::Release);
        Ok(Some((completed.audio, Arc::clone(&self.transcription_cancel))))
    }

    pub fn microphone_privacy_is_enabled(&self) -> Result<bool, String> {
        self.inner.lock().map(|inner| inner.privacy_enabled)
            .map_err(|_| "Audio capture state is unavailable.".to_owned())
    }

    pub fn voice_conversation_is_enabled(&self) -> Result<bool, String> {
        self.inner.lock().map(|inner| inner.voice_conversation_enabled)
            .map_err(|_| "Audio capture state is unavailable.".to_owned())
    }

    pub fn awareness_is_enabled(&self) -> Result<bool, String> {
        self.inner.lock().map(|inner| inner.awareness_enabled)
            .map_err(|_| "Audio capture state is unavailable.".to_owned())
    }

    fn current_session_id(&self) -> Result<u64, String> {
        self.inner.lock()
            .map_err(|_| "Audio capture state is unavailable.".to_owned())?
            .active.as_ref()
            .map(|active| active.id)
            .ok_or_else(|| "There is no active microphone capture to stop.".to_owned())
    }
}

/// Copy one CPAL callback block into a preallocated reusable queue block.
/// All channel operations are try_* calls: the audio callback never waits.
fn enqueue_audio_block(
    free_rx: &Receiver<Vec<f32>>,
    free_tx: &SyncSender<Vec<f32>>,
    queue_tx: &SyncSender<Vec<f32>>,
    samples: impl Iterator<Item = f32>,
    sample_len: usize,
    overflowed: &AtomicBool,
    sample_count: &std::sync::atomic::AtomicUsize,
) {
    let Ok(mut block) = free_rx.try_recv() else {
        overflowed.store(true, Ordering::Release);
        return;
    };
    if sample_len > block.capacity() {
        overflowed.store(true, Ordering::Release);
        let _ = free_tx.try_send(block);
        return;
    }
    block.clear();
    block.extend(samples);
    match queue_tx.try_send(block) {
        Ok(()) => { sample_count.fetch_add(sample_len, Ordering::AcqRel); }
        Err(TrySendError::Full(mut returned)) => {
            returned.clear();
            let _ = free_tx.try_send(returned);
            overflowed.store(true, Ordering::Release);
        }
        Err(TrySendError::Disconnected(mut returned)) => {
            returned.clear();
            let _ = free_tx.try_send(returned);
            overflowed.store(true, Ordering::Release);
        }
    }
}

fn finish_if_active(inner: Weak<Mutex<CaptureInner>>, session_id: u64) {
    let Some(inner) = inner.upgrade() else { return; };
    let Ok(mut guard) = inner.lock() else { return; };
    if guard.active.as_ref().map(|active| active.id) != Some(session_id) {
        return;
    }
    let Some(active) = guard.active.take() else { return; };
    drop(active._stream);

    if !guard.privacy_enabled || active.discard.load(Ordering::Acquire) {
        return;
    }
    // Always join the consumer after the stream is stopped so queued blocks
    // are drained and the worker cannot outlive a normally completed session.
    let worker_result = active.worker.map(JoinHandle::join);
    if active.callback_failed.load(Ordering::Acquire) {
        guard.last_error = Some("The microphone stream stopped unexpectedly. No audio was kept. Reconnect or reselect the microphone, then try again.".to_owned());
        return;
    }
    if active.overflowed.load(Ordering::Acquire) {
        guard.last_error = Some("The microphone delivered audio faster than the capture queue could process it. This recording was discarded to avoid an incomplete transcript. Try a shorter recording or another microphone.".to_owned());
        return;
    }
    match worker_result {
        Some(Ok(Ok(audio))) => {
            guard.last_error = None;
            guard.completed = Some(CompletedCapture { id: session_id, audio });
        }
        Some(Ok(Err(message))) => guard.last_error = Some(format!("Audio capture could not be finalised: {message}")),
        Some(Err(_)) => guard.last_error = Some("The background audio worker stopped unexpectedly. No audio was kept. Please retry the recording.".to_owned()),
        None => guard.last_error = Some("The background audio worker was unavailable. No audio was kept.".to_owned()),
    }
}

fn discard_expired(inner: Weak<Mutex<CaptureInner>>, session_id: u64) {
    let Some(inner) = inner.upgrade() else { return; };
    if let Ok(mut guard) = inner.lock() {
        if guard.completed.as_ref().map(|completed| completed.id) == Some(session_id) {
            guard.completed.take();
        }
    };
}

fn privacy_disabled_status() -> AudioCaptureStatus {
    AudioCaptureStatus {
        status: "privacy_disabled".to_owned(),
        session_id: None,
        sample_count: 0,
        sample_rate_hz: None,
        channels: None,
        audio_ready: false,
        message: Some("Microphone privacy is disabled. No capture is active.".to_owned()),
    }
}

fn idle_status() -> AudioCaptureStatus {
    AudioCaptureStatus {
        status: "idle".to_owned(),
        session_id: None,
        sample_count: 0,
        sample_rate_hz: None,
        channels: None,
        audio_ready: false,
        message: None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn capture_status_exposes_a_clear_failure_after_queue_overflow() {
        let manager = AudioCaptureManager::default();
        manager.set_privacy_enabled(true).unwrap();
        {
            let mut inner = manager.inner.lock().unwrap();
            inner.last_error = Some("Queue overflow test".to_owned());
        }
        let status = manager.status();
        assert_eq!(status.status, "failed");
        assert!(!status.audio_ready);
        assert_eq!(status.message.as_deref(), Some("Queue overflow test"));
    }

    #[test]
    fn cancelling_capture_clears_a_previous_failure_notice() {
        let manager = AudioCaptureManager::default();
        manager.set_privacy_enabled(true).unwrap();
        {
            let mut inner = manager.inner.lock().unwrap();
            inner.last_error = Some("Previous queue failure".to_owned());
        }
        assert_eq!(manager.cancel().unwrap().status, "idle");
        assert_eq!(manager.status().status, "idle");
    }

    #[test]
    fn callback_queue_uses_preallocated_blocks_and_reports_full_queue_without_waiting() {
        let (queue_tx, queue_rx) = sync_channel::<Vec<f32>>(1);
        let (free_tx, free_rx) = sync_channel::<Vec<f32>>(1);
        free_tx.send(Vec::with_capacity(8)).unwrap();
        queue_tx.send(vec![9.0]).unwrap();
        let overflowed = AtomicBool::new(false);
        let count = std::sync::atomic::AtomicUsize::new(0);

        enqueue_audio_block(
            &free_rx, &free_tx, &queue_tx, [0.1_f32, 0.2].into_iter(), 2,
            &overflowed, &count,
        );

        assert!(overflowed.load(Ordering::Acquire));
        assert_eq!(count.load(Ordering::Acquire), 0);
        assert_eq!(queue_rx.try_recv().unwrap(), vec![9.0]);
        assert_eq!(free_rx.try_recv().unwrap().capacity(), 8);
    }

    #[test]
    fn callback_queue_converts_and_counts_a_successful_block() {
        let (queue_tx, queue_rx) = sync_channel::<Vec<f32>>(1);
        let (free_tx, free_rx) = sync_channel::<Vec<f32>>(1);
        free_tx.send(Vec::with_capacity(8)).unwrap();
        let overflowed = AtomicBool::new(false);
        let count = std::sync::atomic::AtomicUsize::new(0);

        enqueue_audio_block(
            &free_rx, &free_tx, &queue_tx, [-1.0_f32, 0.0, 1.0].into_iter(), 3,
            &overflowed, &count,
        );

        assert!(!overflowed.load(Ordering::Acquire));
        assert_eq!(count.load(Ordering::Acquire), 3);
        assert_eq!(queue_rx.try_recv().unwrap(), vec![-1.0, 0.0, 1.0]);
    }

    #[test]
    fn callback_queue_rejects_oversized_device_blocks_safely() {
        let (queue_tx, _queue_rx) = sync_channel::<Vec<f32>>(1);
        let (free_tx, free_rx) = sync_channel::<Vec<f32>>(1);
        free_tx.send(Vec::with_capacity(2)).unwrap();
        let overflowed = AtomicBool::new(false);
        let count = std::sync::atomic::AtomicUsize::new(0);

        enqueue_audio_block(
            &free_rx, &free_tx, &queue_tx, [0.1_f32, 0.2, 0.3].into_iter(), 3,
            &overflowed, &count,
        );

        assert!(overflowed.load(Ordering::Acquire));
        assert_eq!(count.load(Ordering::Acquire), 0);
        assert_eq!(free_rx.try_recv().unwrap().capacity(), 2);
    }

    #[test]
    fn duration_limit_is_never_above_two_minutes() {
        let manager = AudioCaptureManager::default();
        assert!(manager.start(None, 121).is_err());
        assert!(manager.start(None, 0).is_err());
    }

    #[test]
    fn privacy_gate_defaults_closed_and_rejects_capture_before_device_access() {
        let manager = AudioCaptureManager::default();
        assert_eq!(manager.status().status, "privacy_disabled");
        let error = manager.start(None, 5).unwrap_err();
        assert!(error.contains("privacy is disabled"));
        assert_eq!(manager.status().status, "privacy_disabled");
    }

    #[test]
    fn disabling_privacy_clears_capture_state_and_is_idempotent() {
        let manager = AudioCaptureManager::default();
        assert_eq!(manager.set_privacy_enabled(false).unwrap().status, "privacy_disabled");
        assert_eq!(manager.cancel().unwrap().status, "privacy_disabled");
        assert_eq!(manager.set_privacy_enabled(true).unwrap().status, "idle");
        assert_eq!(manager.set_privacy_enabled(false).unwrap().status, "privacy_disabled");
    }

    #[test]
    fn enabling_privacy_does_not_start_capture() {
        let manager = AudioCaptureManager::default();
        assert_eq!(manager.set_privacy_enabled(true).unwrap().status, "idle");
        assert_eq!(manager.status().status, "idle");
    }

    #[test]
    fn every_voice_mode_defaults_disabled_and_push_to_talk_requires_explicit_opt_in() {
        let manager = AudioCaptureManager::default();
        manager.set_privacy_enabled(true).unwrap();
        let error = manager.start(None, 5).unwrap_err();
        assert!(error.contains("Push-to-Talk is disabled"));
        assert_eq!(manager.status().status, "idle");
    }

    #[test]
    fn disabling_push_to_talk_is_idempotent_and_does_not_disable_other_preferences() {
        let manager = AudioCaptureManager::default();
        manager.set_privacy_enabled(true).unwrap();
        manager.set_voice_mode_enabled("awareness", true).unwrap();
        manager.set_voice_mode_enabled("voiceConversation", true).unwrap();
        manager.set_voice_mode_enabled("pushToTalk", false).unwrap();
        manager.set_voice_mode_enabled("pushToTalk", false).unwrap();
        assert!(manager.start(None, 5).unwrap_err().contains("Push-to-Talk is disabled"));
        assert!(manager.set_voice_mode_enabled("awareness", false).is_ok());
        assert!(manager.set_voice_mode_enabled("voiceConversation", false).is_ok());
    }

    #[test]
    fn unknown_voice_mode_is_rejected_without_changing_privacy_gate() {
        let manager = AudioCaptureManager::default();
        assert!(manager.set_voice_mode_enabled("alwaysListening", true).is_err());
        assert_eq!(manager.status().status, "privacy_disabled");
    }

    #[test]
    fn cancel_without_active_capture_is_safe_and_idempotent() {
        let manager = AudioCaptureManager::default();

        // A new manager is privacy-locked, so cancellation must preserve that state.
        assert_eq!(manager.cancel().unwrap().status, "privacy_disabled");
        assert_eq!(manager.cancel().unwrap().status, "privacy_disabled");

        // Once the user explicitly enables the gate, idle cancellation stays idle.
        assert_eq!(manager.set_privacy_enabled(true).unwrap().status, "idle");
        assert_eq!(manager.cancel().unwrap().status, "idle");
        assert_eq!(manager.cancel().unwrap().status, "idle");
    }

    #[test]
    fn sample_conversion_stays_within_float_audio_range() {
        let signed = [-32_768_i16, 0, 32_767_i16]
            .iter().map(|sample| *sample as f32 / 32_768.0).collect::<Vec<_>>();
        let unsigned = [0_u16, 32_768_u16, 65_535_u16]
            .iter().map(|sample| (*sample as f32 - 32_768.0) / 32_768.0).collect::<Vec<_>>();
        assert_eq!(signed[0], -1.0);
        assert_eq!(signed[1], 0.0);
        assert!(signed[2] < 1.0);
        assert_eq!(unsigned[0], -1.0);
        assert_eq!(unsigned[1], 0.0);
        assert!(unsigned[2] < 1.0);
    }
}
