//! Bounded speech-turn segmentation for the independent hands-free Voice Conversation mode.
//!
//! This processor consumes caller-supplied 16 kHz/other supported mono PCM frames.
//! It retains only a short pre-roll and the current bounded speech segment. It
//! does not open a microphone, run STT/TTS, persist audio, or access the network.

use crate::voice_activity::{VadConfig, VadError, VadEvent, VoiceActivityDetector};

#[derive(Clone, Debug, PartialEq)]
pub struct SpeechSegment {
    pub sample_rate_hz: u32,
    pub samples: Vec<f32>,
}

#[derive(Clone, Debug, PartialEq)]
pub enum VoiceConversationEvent {
    SpeechStarted,
    SegmentReady(SpeechSegment),
    SegmentTooLong,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SegmenterError {
    InvalidSegmentDuration,
    InvalidPreRoll,
    CapacityOverflow,
    AllocationFailed,
    Vad(VadError),
}

impl From<VadError> for SegmenterError {
    fn from(value: VadError) -> Self { Self::Vad(value) }
}

/// Converts fixed-duration VAD frames into bounded speech turns. A small
/// pre-roll preserves the beginning of words while the detector confirms speech.
pub struct VoiceConversationSegmenter {
    detector: VoiceActivityDetector,
    config: VadConfig,
    pre_roll: Vec<f32>,
    pre_roll_max_samples: usize,
    active_samples: Vec<f32>,
    max_segment_samples: usize,
    active: bool,
}

impl VoiceConversationSegmenter {
    pub fn new(
        config: VadConfig,
        pre_roll_frames: u16,
        max_segment_duration_seconds: u16,
    ) -> Result<Self, SegmenterError> {
        if max_segment_duration_seconds == 0 || max_segment_duration_seconds > 60 {
            return Err(SegmenterError::InvalidSegmentDuration);
        }
        if pre_roll_frames < config.minimum_speech_frames || pre_roll_frames > 50 {
            return Err(SegmenterError::InvalidPreRoll);
        }
        let detector = VoiceActivityDetector::new(config)?;
        let pre_roll_max_samples = detector.samples_per_frame()
            .checked_mul(pre_roll_frames as usize)
            .ok_or(SegmenterError::CapacityOverflow)?;
        let max_segment_samples = (config.sample_rate_hz as usize)
            .checked_mul(max_segment_duration_seconds as usize)
            .ok_or(SegmenterError::CapacityOverflow)?;
        let mut pre_roll = Vec::new();
        pre_roll.try_reserve_exact(pre_roll_max_samples).map_err(|_| SegmenterError::AllocationFailed)?;
        let mut active_samples = Vec::new();
        active_samples.try_reserve_exact(max_segment_samples).map_err(|_| SegmenterError::AllocationFailed)?;
        Ok(Self {
            detector,
            config,
            pre_roll,
            pre_roll_max_samples,
            active_samples,
            max_segment_samples,
            active: false,
        })
    }

    pub fn is_speech_active(&self) -> bool { self.active }

    pub fn process_frame(
        &mut self,
        samples: &[f32],
    ) -> Result<Option<VoiceConversationEvent>, SegmenterError> {
        let was_active = self.active;
        let vad_event = self.detector.process_frame(samples)?;

        if !was_active {
            self.push_pre_roll(samples)?;
            if vad_event == Some(VadEvent::SpeechStarted) {
                self.active_samples.clear();
                self.active_samples.try_reserve(self.pre_roll.len())
                    .map_err(|_| SegmenterError::AllocationFailed)?;
                self.active_samples.extend_from_slice(&self.pre_roll);
                self.pre_roll.clear();
                self.active = true;
                return Ok(Some(VoiceConversationEvent::SpeechStarted));
            }
            return Ok(None);
        }

        let new_len = self.active_samples.len().checked_add(samples.len())
            .ok_or(SegmenterError::CapacityOverflow)?;
        if new_len > self.max_segment_samples {
            self.reset();
            return Ok(Some(VoiceConversationEvent::SegmentTooLong));
        }
        self.active_samples.try_reserve(samples.len())
            .map_err(|_| SegmenterError::AllocationFailed)?;
        self.active_samples.extend_from_slice(samples);

        if vad_event == Some(VadEvent::SpeechEnded) {
            let trailing_samples = self.detector.samples_per_frame()
                .checked_mul(self.config.trailing_silence_frames as usize)
                .ok_or(SegmenterError::CapacityOverflow)?;
            let keep_len = self.active_samples.len().saturating_sub(trailing_samples);
            self.active_samples.truncate(keep_len);
            let segment = SpeechSegment {
                sample_rate_hz: self.config.sample_rate_hz,
                samples: std::mem::take(&mut self.active_samples),
            };
            self.active_samples = Vec::new();
            self.active_samples.try_reserve_exact(self.max_segment_samples)
                .map_err(|_| SegmenterError::AllocationFailed)?;
            self.active = false;
            self.pre_roll.clear();
            return Ok(Some(VoiceConversationEvent::SegmentReady(segment)));
        }
        Ok(None)
    }

    fn push_pre_roll(&mut self, samples: &[f32]) -> Result<(), SegmenterError> {
        self.pre_roll.try_reserve(samples.len()).map_err(|_| SegmenterError::AllocationFailed)?;
        self.pre_roll.extend_from_slice(samples);
        if self.pre_roll.len() > self.pre_roll_max_samples {
            let excess = self.pre_roll.len() - self.pre_roll_max_samples;
            self.pre_roll.copy_within(excess.., 0);
            self.pre_roll.truncate(self.pre_roll_max_samples);
        }
        Ok(())
    }

    pub fn reset(&mut self) {
        self.detector.reset();
        self.pre_roll.clear();
        self.active_samples.clear();
        self.active = false;
    }
}

/// Explicit lifecycle for the independent hands-free Voice Conversation mode.
///
/// This state machine is deliberately separate from Push-to-Talk. It does not
/// open a microphone or run speech engines; the future capture/session owner
/// must call these transitions only after the corresponding native operation
/// has succeeded.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VoiceConversationState {
    Idle,
    Starting,
    Listening,
    Processing,
    Responding,
    Failed,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VoiceConversationSessionError {
    MicrophonePrivacyDisabled,
    ModeDisabled,
    InvalidTransition,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct VoiceConversationSession {
    state: VoiceConversationState,
}

impl Default for VoiceConversationSession {
    fn default() -> Self {
        Self { state: VoiceConversationState::Idle }
    }
}

impl VoiceConversationSession {
    pub fn state(&self) -> VoiceConversationState { self.state }

    /// Begin only after both independent user-controlled gates are open.
    pub fn begin(
        &mut self,
        microphone_privacy_enabled: bool,
        voice_conversation_enabled: bool,
    ) -> Result<(), VoiceConversationSessionError> {
        if !microphone_privacy_enabled {
            return Err(VoiceConversationSessionError::MicrophonePrivacyDisabled);
        }
        if !voice_conversation_enabled {
            return Err(VoiceConversationSessionError::ModeDisabled);
        }
        if !matches!(self.state, VoiceConversationState::Idle | VoiceConversationState::Failed) {
            return Err(VoiceConversationSessionError::InvalidTransition);
        }
        self.state = VoiceConversationState::Starting;
        Ok(())
    }

    /// Called only after the dedicated Voice Conversation microphone stream starts.
    pub fn microphone_started(&mut self) -> Result<(), VoiceConversationSessionError> {
        self.transition(VoiceConversationState::Starting, VoiceConversationState::Listening)
    }

    /// Called when the bounded segmenter emits a complete speech turn.
    pub fn speech_segment_ready(&mut self) -> Result<(), VoiceConversationSessionError> {
        self.transition(VoiceConversationState::Listening, VoiceConversationState::Processing)
    }

    /// Called after local recognition and response generation are ready for playback.
    pub fn response_ready(&mut self) -> Result<(), VoiceConversationSessionError> {
        self.transition(VoiceConversationState::Processing, VoiceConversationState::Responding)
    }

    /// Return to listening after playback completes.
    pub fn response_finished(&mut self) -> Result<(), VoiceConversationSessionError> {
        self.transition(VoiceConversationState::Responding, VoiceConversationState::Listening)
    }

    /// Stop is intentionally idempotent so privacy shutdown and UI stop can race safely.
    pub fn stop(&mut self) {
        self.state = VoiceConversationState::Idle;
    }

    pub fn fail(&mut self) -> Result<(), VoiceConversationSessionError> {
        if self.state == VoiceConversationState::Idle {
            return Err(VoiceConversationSessionError::InvalidTransition);
        }
        self.state = VoiceConversationState::Failed;
        Ok(())
    }

    /// The native owner must invoke this when either permission gate closes.
    pub fn enforce_gates(&mut self, microphone_privacy_enabled: bool, mode_enabled: bool) {
        if !microphone_privacy_enabled || !mode_enabled {
            self.stop();
        }
    }

    pub fn accepts_audio(&self) -> bool {
        self.state == VoiceConversationState::Listening
    }

    fn transition(
        &mut self,
        expected: VoiceConversationState,
        next: VoiceConversationState,
    ) -> Result<(), VoiceConversationSessionError> {
        if self.state != expected {
            return Err(VoiceConversationSessionError::InvalidTransition);
        }
        self.state = next;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn config() -> VadConfig {
        VadConfig {
            minimum_speech_frames: 3,
            trailing_silence_frames: 2,
            ..VadConfig::default()
        }
    }

    fn frame(value: f32) -> Vec<f32> { vec![value; 320] }

    #[test]
    fn voice_conversation_session_requires_both_privacy_gates() {
        let mut session = VoiceConversationSession::default();
        assert_eq!(
            session.begin(false, true),
            Err(VoiceConversationSessionError::MicrophonePrivacyDisabled)
        );
        assert_eq!(
            session.begin(true, false),
            Err(VoiceConversationSessionError::ModeDisabled)
        );
        assert_eq!(session.state(), VoiceConversationState::Idle);
        assert!(!session.accepts_audio());
    }

    #[test]
    fn voice_conversation_session_follows_a_complete_multi_turn_lifecycle() {
        let mut session = VoiceConversationSession::default();
        session.begin(true, true).unwrap();
        assert_eq!(session.state(), VoiceConversationState::Starting);
        assert!(!session.accepts_audio());
        session.microphone_started().unwrap();
        assert!(session.accepts_audio());
        session.speech_segment_ready().unwrap();
        assert!(!session.accepts_audio());
        session.response_ready().unwrap();
        session.response_finished().unwrap();
        assert!(session.accepts_audio());
        session.stop();
        assert_eq!(session.state(), VoiceConversationState::Idle);
    }

    #[test]
    fn voice_conversation_session_rejects_out_of_order_events() {
        let mut session = VoiceConversationSession::default();
        assert_eq!(
            session.speech_segment_ready(),
            Err(VoiceConversationSessionError::InvalidTransition)
        );
        session.begin(true, true).unwrap();
        assert_eq!(
            session.response_ready(),
            Err(VoiceConversationSessionError::InvalidTransition)
        );
        assert_eq!(
            session.begin(true, true),
            Err(VoiceConversationSessionError::InvalidTransition)
        );
    }

    #[test]
    fn closing_either_voice_gate_stops_the_session_immediately() {
        let mut session = VoiceConversationSession::default();
        session.begin(true, true).unwrap();
        session.microphone_started().unwrap();
        session.enforce_gates(false, true);
        assert_eq!(session.state(), VoiceConversationState::Idle);
        assert!(!session.accepts_audio());

        session.begin(true, true).unwrap();
        session.microphone_started().unwrap();
        session.enforce_gates(true, false);
        assert_eq!(session.state(), VoiceConversationState::Idle);
    }

    #[test]
    fn voice_conversation_session_can_retry_after_failure_and_stop_is_idempotent() {
        let mut session = VoiceConversationSession::default();
        session.begin(true, true).unwrap();
        session.fail().unwrap();
        assert_eq!(session.state(), VoiceConversationState::Failed);
        session.begin(true, true).unwrap();
        session.microphone_started().unwrap();
        session.stop();
        session.stop();
        assert_eq!(session.state(), VoiceConversationState::Idle);
        assert_eq!(session.fail(), Err(VoiceConversationSessionError::InvalidTransition));
    }

    #[test]
    fn preserves_short_pre_roll_and_emits_a_segment_after_trailing_silence() {
        let mut segmenter = VoiceConversationSegmenter::new(config(), 5, 10).unwrap();
        assert_eq!(segmenter.process_frame(&frame(0.0)).unwrap(), None);
        assert_eq!(segmenter.process_frame(&frame(0.1)).unwrap(), None);
        assert_eq!(segmenter.process_frame(&frame(0.1)).unwrap(), None);
        assert_eq!(segmenter.process_frame(&frame(0.1)).unwrap(), Some(VoiceConversationEvent::SpeechStarted));
        assert!(segmenter.is_speech_active());
        assert_eq!(segmenter.process_frame(&frame(0.1)).unwrap(), None);
        assert_eq!(segmenter.process_frame(&frame(0.0)).unwrap(), None);
        let result = segmenter.process_frame(&frame(0.0)).unwrap().unwrap();
        match result {
            VoiceConversationEvent::SegmentReady(segment) => {
                assert_eq!(segment.sample_rate_hz, 16_000);
                // Four pre-roll frames (including the frame that confirms speech), plus
                // one subsequent voiced frame; the two trailing silence frames are removed.
                assert_eq!(segment.samples.len(), 5 * 320);
                assert_eq!(segment.samples[0], 0.0);
            }
            other => panic!("unexpected event: {other:?}"),
        }
        assert!(!segmenter.is_speech_active());
    }

    #[test]
    fn isolated_noise_does_not_emit_a_speech_segment() {
        let mut segmenter = VoiceConversationSegmenter::new(config(), 5, 10).unwrap();
        for value in [0.1, 0.0, 0.1, 0.0, 0.0] {
            assert_eq!(segmenter.process_frame(&frame(value)).unwrap(), None);
        }
        assert!(!segmenter.is_speech_active());
    }

    #[test]
    fn overlong_turn_is_discarded_and_detector_resets() {
        let mut segmenter = VoiceConversationSegmenter::new(config(), 5, 1).unwrap();
        for _ in 0..3 { segmenter.process_frame(&frame(0.1)).unwrap(); }
        assert!(segmenter.is_speech_active());
        for _ in 0..48 {
            let event = segmenter.process_frame(&frame(0.1)).unwrap();
            if event == Some(VoiceConversationEvent::SegmentTooLong) {
                assert!(!segmenter.is_speech_active());
                return;
            }
        }
        panic!("expected bounded segment to be discarded");
    }

    #[test]
    fn reset_discards_in_progress_audio_and_pre_roll() {
        let mut segmenter = VoiceConversationSegmenter::new(config(), 5, 10).unwrap();
        segmenter.process_frame(&frame(0.1)).unwrap();
        segmenter.process_frame(&frame(0.1)).unwrap();
        segmenter.reset();
        assert!(!segmenter.is_speech_active());
        for _ in 0..2 {
            assert_eq!(segmenter.process_frame(&frame(0.1)).unwrap(), None);
        }
    }

    #[test]
    fn rejects_invalid_limits_and_invalid_pcm() {
        assert_eq!(
            VoiceConversationSegmenter::new(config(), 2, 10).err(),
            Some(SegmenterError::InvalidPreRoll)
        );
        assert_eq!(
            VoiceConversationSegmenter::new(config(), 5, 61).err(),
            Some(SegmenterError::InvalidSegmentDuration)
        );
        let mut segmenter = VoiceConversationSegmenter::new(config(), 5, 10).unwrap();
        let mut invalid = frame(0.0);
        invalid[0] = f32::NAN;
        assert_eq!(
            segmenter.process_frame(&invalid),
            Err(SegmenterError::Vad(VadError::InvalidSample))
        );
    }
}
