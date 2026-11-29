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
use std::sync::{Arc, Mutex, Weak};
use std::thread;
use std::time::Duration;

pub const MAX_CAPTURE_SECONDS: u16 = 15;
const COMPLETED_AUDIO_TTL_SECONDS: u64 = 60;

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
    buffer: Arc<Mutex<Option<CaptureBuffer>>>,
    callback_failed: Arc<AtomicBool>,
    overflowed: Arc<AtomicBool>,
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
        let buffer = Arc::new(Mutex::new(Some(
            CaptureBuffer::new(format, max_duration_seconds)
                .map_err(|_| "Could not allocate the bounded microphone buffer.".to_owned())?
        )));
        let callback_failed = Arc::new(AtomicBool::new(false));
        let overflowed = Arc::new(AtomicBool::new(false));

        let stream_buffer = Arc::clone(&buffer);
        let stream_failed = Arc::clone(&callback_failed);
        let stream_overflowed = Arc::clone(&overflowed);
        let error_buffer = Arc::clone(&callback_failed);

        let stream = match sample_format {
            cpal::SampleFormat::F32 => device.build_input_stream::<f32, _, _>(
                config,
                move |data, _| append_f32(&stream_buffer, &stream_failed, &stream_overflowed, data),
                move |_error| error_buffer.store(true, Ordering::Release),
                None,
            ),
            cpal::SampleFormat::I16 => device.build_input_stream::<i16, _, _>(
                config,
                move |data, _| {
                    let converted: Vec<f32> = data.iter().map(|sample| *sample as f32 / 32_768.0).collect();
                    append_f32(&stream_buffer, &stream_failed, &stream_overflowed, &converted);
                },
                move |_error| error_buffer.store(true, Ordering::Release),
                None,
            ),
            cpal::SampleFormat::U16 => device.build_input_stream::<u16, _, _>(
                config,
                move |data, _| {
                    let converted: Vec<f32> = data.iter().map(|sample| (*sample as f32 - 32_768.0) / 32_768.0).collect();
                    append_f32(&stream_buffer, &stream_failed, &stream_overflowed, &converted);
                },
                move |_error| error_buffer.store(true, Ordering::Release),
                None,
            ),
            other => return Err(format!("The microphone uses an unsupported sample format ({other:?}).")),
        }.map_err(|error| format!("Could not open the microphone stream. Check microphone permissions and that the device is not busy: {error}"))?;

        stream.play().map_err(|error| format!("Microphone access could not start. Check operating-system privacy permissions and device availability: {error}"))?;

        inner.next_id = inner.next_id.wrapping_add(1).max(1);
        let session_id = inner.next_id;
        inner.completed = None;
        inner.active = Some(ActiveCapture {
            id: session_id,
            _stream: stream,
            buffer,
            callback_failed,
            overflowed,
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
            inner.active.take();
            inner.completed.take();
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
                    inner.active.take();
                    inner.completed.take();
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
        inner.active.take();
        inner.completed.take();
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
            let sample_count = active.buffer.lock().ok()
                .and_then(|buffer| buffer.as_ref().map(CaptureBuffer::sample_count))
                .unwrap_or(0);
            return AudioCaptureStatus {
                status: "listening".to_owned(),
                session_id: Some(active.id),
                sample_count,
                sample_rate_hz: Some(active.sample_rate_hz),
                channels: Some(active.channels),
                audio_ready: false,
                message: Some(if active.overflowed.load(Ordering::Acquire) {
                    "The capture limit was reached; stop to finalise the bounded audio.".to_owned()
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

    fn current_session_id(&self) -> Result<u64, String> {
        self.inner.lock()
            .map_err(|_| "Audio capture state is unavailable.".to_owned())?
            .active.as_ref()
            .map(|active| active.id)
            .ok_or_else(|| "There is no active microphone capture to stop.".to_owned())
    }
}

fn append_f32(
    buffer: &Arc<Mutex<Option<CaptureBuffer>>>,
    callback_failed: &Arc<AtomicBool>,
    overflowed: &Arc<AtomicBool>,
    samples: &[f32],
) {
    match buffer.lock() {
        Ok(mut guard) => {
            if let Some(buffer) = guard.as_mut() {
                if let Err(error) = buffer.append(samples) {
                    match error {
                        crate::speech::CaptureBufferError::CapacityExceeded => {
                            overflowed.store(true, Ordering::Release);
                        }
                        _ => callback_failed.store(true, Ordering::Release),
                    }
                }
            }
        }
        Err(_) => callback_failed.store(true, Ordering::Release),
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

    if !guard.privacy_enabled || active.callback_failed.load(Ordering::Acquire) {
        return;
    }
    let Ok(mut buffer_guard) = active.buffer.lock() else { return; };
    let Some(buffer) = buffer_guard.take() else { return; };
    drop(buffer_guard);
    if let Ok(audio) = buffer.finish() {
        guard.completed = Some(CompletedCapture { id: session_id, audio });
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
    fn duration_limit_is_never_above_fifteen_seconds() {
        let manager = AudioCaptureManager::default();
        assert!(manager.start(None, 16).is_err());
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
