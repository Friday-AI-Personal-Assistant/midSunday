//! Replaceable, local-only speech contracts.
//!
//! This module deliberately contains no microphone, codec, network, or model
//! implementation. Concrete platform capture and STT/TTS adapters must be
//! added only after the engine and asset licensing gates are satisfied.

/// Audio sample representation used at the adapter boundary.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AudioSampleFormat {
    Float32,
}

/// Bounded, explicit audio format. Capture adapters must normalise to this
/// format before handing samples to an STT engine.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct AudioFormat {
    pub sample_rate_hz: u32,
    pub channels: u8,
    pub sample_format: AudioSampleFormat,
}

impl Default for AudioFormat {
    fn default() -> Self {
        Self {
            sample_rate_hz: 16_000,
            channels: 1,
            sample_format: AudioSampleFormat::Float32,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AudioValidationError {
    UnsupportedSampleRate,
    UnsupportedChannelCount,
    EmptyAudio,
    AudioTooLong,
    InvalidSample,
}

impl AudioFormat {
    pub fn validate(&self) -> Result<(), AudioValidationError> {
        if !(8_000..=192_000).contains(&self.sample_rate_hz) {
            return Err(AudioValidationError::UnsupportedSampleRate);
        }
        if !(1..=2).contains(&self.channels) {
            return Err(AudioValidationError::UnsupportedChannelCount);
        }
        Ok(())
    }
}

/// Audio is transient input. Callers must not persist it unless a separate,
/// explicit recording feature and consent flow is introduced.
#[derive(Clone, Debug, PartialEq)]
pub struct AudioInput {
    pub format: AudioFormat,
    pub samples: Vec<f32>,
    pub max_duration_seconds: u16,
}

impl AudioInput {
    pub fn validate(&self) -> Result<(), AudioValidationError> {
        self.format.validate()?;
        if self.samples.is_empty() {
            return Err(AudioValidationError::EmptyAudio);
        }
        if self.max_duration_seconds == 0 || self.max_duration_seconds > MAX_PUSH_TO_TALK_SECONDS {
            return Err(AudioValidationError::AudioTooLong);
        }
        if self.samples.iter().any(|sample| !sample.is_finite() || !(-1.0..=1.0).contains(sample)) {
            return Err(AudioValidationError::InvalidSample);
        }
        let max_samples = self.format.sample_rate_hz as usize
            * self.format.channels as usize
            * self.max_duration_seconds as usize;
        if self.samples.len() > max_samples {
            return Err(AudioValidationError::AudioTooLong);
        }
        Ok(())
    }
}

/// BCP-47 language tag requested by the caller, e.g. "en" or "ur-PK".
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SpeechLanguage(pub String);

impl SpeechLanguage {
    pub fn validate(&self) -> bool {
        let value = self.0.trim();
        !value.is_empty()
            && value.len() <= 35
            && value.split('-').all(|part| {
                !part.is_empty()
                    && part.len() <= 8
                    && part.chars().all(|character| character.is_ascii_alphanumeric())
            })
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct SpeechRecognitionRequest {
    pub audio: AudioInput,
    pub language_hint: Option<SpeechLanguage>,
}

impl SpeechRecognitionRequest {
    pub fn validate(&self) -> Result<(), SpeechRequestError> {
        self.audio.validate().map_err(SpeechRequestError::InvalidAudio)?;
        if self.language_hint.as_ref().is_some_and(|language| !language.validate()) {
            return Err(SpeechRequestError::InvalidLanguage);
        }
        Ok(())
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SpeechTranscript {
    pub text: String,
    pub detected_language: Option<SpeechLanguage>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SpeechSynthesisRequest {
    pub text: String,
    pub language: SpeechLanguage,
    /// Engine-specific voice identifier; never interpreted as a file path.
    pub voice_id: Option<String>,
}

impl SpeechSynthesisRequest {
    pub fn validate(&self) -> Result<(), SpeechRequestError> {
        if self.text.trim().is_empty() {
            return Err(SpeechRequestError::EmptyText);
        }
        if self.text.len() > 16_384 {
            return Err(SpeechRequestError::TextTooLong);
        }
        if !self.language.validate() {
            return Err(SpeechRequestError::InvalidLanguage);
        }
        if self.voice_id.as_ref().is_some_and(|voice| {
            voice.trim().is_empty() || voice.len() > 128
        }) {
            return Err(SpeechRequestError::InvalidVoice);
        }
        Ok(())
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct SynthesizedSpeech {
    pub format: AudioFormat,
    pub samples: Vec<f32>,
}

impl SynthesizedSpeech {
    pub fn validate(&self, max_duration_seconds: u16) -> Result<(), AudioValidationError> {
        AudioInput {
            format: self.format,
            samples: self.samples.clone(),
            max_duration_seconds,
        }.validate()
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SpeechRequestError {
    InvalidAudio(AudioValidationError),
    InvalidLanguage,
    EmptyText,
    TextTooLong,
    InvalidVoice,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SpeechAdapterStatus {
    Unavailable,
    Ready,
    Busy,
    Failed,
}

/// Pluggable offline speech recognition boundary. Implementations must not
/// transmit audio or transcripts to remote services.
pub trait SpeechToText: Send {
    fn status(&self) -> SpeechAdapterStatus;
    fn transcribe(&mut self, request: &SpeechRecognitionRequest)
        -> Result<SpeechTranscript, SpeechAdapterError>;
}

/// Pluggable offline speech synthesis boundary. Implementations must not
/// transmit text or generated audio to remote services.
pub trait TextToSpeech: Send {
    fn status(&self) -> SpeechAdapterStatus;
    fn synthesize(&mut self, request: &SpeechSynthesisRequest)
        -> Result<SynthesizedSpeech, SpeechAdapterError>;
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SpeechAdapterError {
    Unavailable,
    InvalidRequest,
    ResourceExhausted,
    ProcessingFailed,
    Cancelled,
}

/// Minimal push-to-talk state. This is a domain state machine, not an OS
/// microphone permission implementation.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PushToTalkState {
    Idle,
    PermissionRequired,
    Listening,
    Processing,
    Failed,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PushToTalkTransitionError {
    InvalidTransition,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PushToTalkSession {
    state: PushToTalkState,
}

impl Default for PushToTalkSession {
    fn default() -> Self {
        Self { state: PushToTalkState::Idle }
    }
}

impl PushToTalkSession {
    pub fn state(&self) -> PushToTalkState {
        self.state
    }

    pub fn transition(&mut self, next: PushToTalkState) -> Result<(), PushToTalkTransitionError> {
        use PushToTalkState::*;
        let allowed = matches!(
            (self.state, next),
            (Idle, PermissionRequired)
                | (Idle, Listening)
                | (PermissionRequired, Listening)
                | (PermissionRequired, Idle)
                | (Listening, Processing)
                | (Listening, Idle)
                | (Processing, Idle)
                | (Processing, Failed)
                | (Failed, Idle)
        );
        if !allowed {
            return Err(PushToTalkTransitionError::InvalidTransition);
        }
        self.state = next;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample_audio(samples: usize) -> AudioInput {
        AudioInput {
            format: AudioFormat::default(),
            samples: vec![0.0; samples],
            max_duration_seconds: 10,
        }
    }

    #[test]
    fn default_audio_format_is_valid() {
        assert_eq!(AudioFormat::default().validate(), Ok(()));
    }

    #[test]
    fn rejects_audio_longer_than_the_declared_capture_limit() {
        assert_eq!(sample_audio(160_001).validate(), Err(AudioValidationError::AudioTooLong));
        let mut overlong = sample_audio(1);
        overlong.max_duration_seconds = 121;
        assert_eq!(overlong.validate(), Err(AudioValidationError::AudioTooLong));
    }

    #[test]
    fn rejects_non_finite_or_out_of_range_samples() {
        let mut audio = sample_audio(10);
        audio.samples[0] = f32::NAN;
        assert_eq!(audio.validate(), Err(AudioValidationError::InvalidSample));
        audio.samples[0] = 1.1;
        assert_eq!(audio.validate(), Err(AudioValidationError::InvalidSample));
    }

    #[test]
    fn accepts_supported_language_tags_and_rejects_malformed_tags() {
        assert!(SpeechLanguage("ur-PK".into()).validate());
        assert!(SpeechLanguage("en".into()).validate());
        assert!(!SpeechLanguage("".into()).validate());
        assert!(!SpeechLanguage("ur--PK".into()).validate());
    }

    #[test]
    fn synthesis_request_rejects_empty_text_and_invalid_voice_ids() {
        let empty = SpeechSynthesisRequest {
            text: "  ".into(),
            language: SpeechLanguage("en".into()),
            voice_id: None,
        };
        assert_eq!(empty.validate(), Err(SpeechRequestError::EmptyText));
        let invalid_voice = SpeechSynthesisRequest {
            text: "Hello".into(),
            language: SpeechLanguage("en".into()),
            voice_id: Some("  ".into()),
        };
        assert_eq!(invalid_voice.validate(), Err(SpeechRequestError::InvalidVoice));
    }

    #[test]
    fn push_to_talk_requires_a_valid_capture_lifecycle() {
        let mut session = PushToTalkSession::default();
        assert_eq!(session.state(), PushToTalkState::Idle);
        assert_eq!(
            session.transition(PushToTalkState::Processing),
            Err(PushToTalkTransitionError::InvalidTransition)
        );
        session.transition(PushToTalkState::PermissionRequired).unwrap();
        session.transition(PushToTalkState::Listening).unwrap();
        session.transition(PushToTalkState::Processing).unwrap();
        session.transition(PushToTalkState::Idle).unwrap();
    }

    #[test]
    fn push_to_talk_can_cancel_capture_without_processing() {
        let mut session = PushToTalkSession::default();
        session.transition(PushToTalkState::Listening).unwrap();
        session.transition(PushToTalkState::Idle).unwrap();
    }
}

/// Hard maximum duration for one explicit Push-to-Talk recording.
/// The default UI duration is shorter; this cap protects worst-case memory use.
pub const MAX_PUSH_TO_TALK_SECONDS: u16 = 120;
/// Absolute cap for raw in-memory capture samples (64 MiB).
pub const MAX_CAPTURE_BUFFER_BYTES: usize = 64 * 1024 * 1024;
/// Capture is normalised to at most 48 kHz and two channels before buffering.
pub const MAX_CAPTURE_SAMPLE_RATE_HZ: u32 = 48_000;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CaptureBufferError {
    InvalidFormat,
    InvalidDuration,
    EmptyChunk,
    MisalignedChannelFrame,
    InvalidSample,
    CapacityExceeded,
    AllocationFailed,
}

/// Bounded, in-memory staging area for one explicit push-to-talk interaction.
/// It intentionally has no file or network API. The native audio callback will
/// feed small chunks here; callers must stop the stream when CapacityExceeded
/// is returned, then either finish or discard the buffer.
pub struct CaptureBuffer {
    format: AudioFormat,
    max_duration_seconds: u16,
    max_samples: usize,
    samples: Vec<f32>,
}

impl CaptureBuffer {
    pub fn new(
        format: AudioFormat,
        max_duration_seconds: u16,
    ) -> Result<Self, CaptureBufferError> {
        format.validate().map_err(|_| CaptureBufferError::InvalidFormat)?;
        if format.sample_rate_hz > MAX_CAPTURE_SAMPLE_RATE_HZ {
            return Err(CaptureBufferError::InvalidFormat);
        }
        if max_duration_seconds == 0 || max_duration_seconds > MAX_PUSH_TO_TALK_SECONDS {
            return Err(CaptureBufferError::InvalidDuration);
        }
        let max_samples = (format.sample_rate_hz as usize)
            .checked_mul(format.channels as usize)
            .and_then(|count| count.checked_mul(max_duration_seconds as usize))
            .ok_or(CaptureBufferError::CapacityExceeded)?;
        let max_bytes = max_samples.checked_mul(std::mem::size_of::<f32>())
            .ok_or(CaptureBufferError::CapacityExceeded)?;
        if max_bytes > MAX_CAPTURE_BUFFER_BYTES {
            return Err(CaptureBufferError::CapacityExceeded);
        }

        Ok(Self {
            format,
            max_duration_seconds,
            max_samples,
            samples: Vec::new(),
        })
    }

    /// Append one complete audio chunk. No partial chunk is accepted when it
    /// would exceed the duration limit.
    pub fn append(&mut self, chunk: &[f32]) -> Result<(), CaptureBufferError> {
        if chunk.is_empty() {
            return Err(CaptureBufferError::EmptyChunk);
        }
        if chunk.len() % self.format.channels as usize != 0 {
            return Err(CaptureBufferError::MisalignedChannelFrame);
        }
        if chunk.iter().any(|sample| !sample.is_finite() || !(-1.0..=1.0).contains(sample)) {
            return Err(CaptureBufferError::InvalidSample);
        }
        let new_len = self.samples.len()
            .checked_add(chunk.len())
            .ok_or(CaptureBufferError::CapacityExceeded)?;
        if new_len > self.max_samples {
            return Err(CaptureBufferError::CapacityExceeded);
        }
        self.samples.try_reserve(chunk.len()).map_err(|_| CaptureBufferError::AllocationFailed)?;
        self.samples.extend_from_slice(chunk);
        Ok(())
    }

    pub fn sample_count(&self) -> usize {
        self.samples.len()
    }

    pub fn is_empty(&self) -> bool {
        self.samples.is_empty()
    }

    /// Transfer the bounded samples to the existing speech adapter contract.
    /// The caller owns the returned transient buffer and must not persist it
    /// unless a separate, explicit recording feature is introduced.
    pub fn finish(self) -> Result<AudioInput, CaptureBufferError> {
        if self.samples.is_empty() {
            return Err(CaptureBufferError::EmptyChunk);
        }
        let audio = AudioInput {
            format: self.format,
            samples: self.samples,
            max_duration_seconds: self.max_duration_seconds,
        };
        audio.validate().map_err(|_| CaptureBufferError::InvalidSample)?;
        Ok(audio)
    }

    /// Drop all buffered audio immediately and return only the discarded
    /// sample count. No sample data is returned or written to disk.
    pub fn discard(self) -> usize {
        self.samples.len()
    }
}

#[cfg(test)]
mod capture_buffer_tests {
    use super::*;

    #[test]
    fn capture_buffer_accepts_audio_in_multiple_chunks_within_two_minute_limit() {
        let mut buffer = CaptureBuffer::new(AudioFormat::default(), 120).unwrap();
        for _ in 0..120 { buffer.append(&vec![0.0; 16_000]).unwrap(); }
        assert_eq!(buffer.sample_count(), 1_920_000);
        assert_eq!(buffer.append(&[0.0]), Err(CaptureBufferError::CapacityExceeded));
    }

    #[test]
    fn capture_buffer_rejects_duration_above_two_minutes() {
        assert!(matches!(CaptureBuffer::new(AudioFormat::default(), 121), Err(CaptureBufferError::InvalidDuration)));
    }

    #[test]
    fn capture_buffer_rejects_unsupported_duration_and_sample_rate() {
        assert!(matches!(
            CaptureBuffer::new(AudioFormat::default(), 121),
            Err(CaptureBufferError::InvalidDuration)
        ));
        let high_rate = AudioFormat {
            sample_rate_hz: 96_000,
            channels: 1,
            sample_format: AudioSampleFormat::Float32,
        };
        assert!(matches!(
            CaptureBuffer::new(high_rate, 5),
            Err(CaptureBufferError::InvalidFormat)
        ));
    }

    #[test]
    fn capture_buffer_requires_complete_channel_frames() {
        let stereo = AudioFormat {
            sample_rate_hz: 16_000,
            channels: 2,
            sample_format: AudioSampleFormat::Float32,
        };
        let mut buffer = CaptureBuffer::new(stereo, 2).unwrap();
        assert_eq!(
            buffer.append(&[0.0, 0.0, 0.0]),
            Err(CaptureBufferError::MisalignedChannelFrame)
        );
    }

    #[test]
    fn capture_buffer_rejects_invalid_samples_without_appending_them() {
        let mut buffer = CaptureBuffer::new(AudioFormat::default(), 2).unwrap();
        assert_eq!(
            buffer.append(&[0.0, f32::NAN]),
            Err(CaptureBufferError::InvalidSample)
        );
        assert!(buffer.is_empty());
    }

    #[test]
    fn capture_buffer_finish_transfers_only_valid_bounded_audio() {
        let mut buffer = CaptureBuffer::new(AudioFormat::default(), 2).unwrap();
        buffer.append(&[0.0; 32]).unwrap();
        let audio = buffer.finish().unwrap();
        assert_eq!(audio.samples.len(), 32);
        assert_eq!(audio.max_duration_seconds, 2);
        assert!(audio.validate().is_ok());
    }

    #[test]
    fn capture_buffer_can_be_discarded_without_exposing_audio() {
        let mut buffer = CaptureBuffer::new(AudioFormat::default(), 2).unwrap();
        buffer.append(&[0.25; 64]).unwrap();
        assert_eq!(buffer.discard(), 64);
    }
}
