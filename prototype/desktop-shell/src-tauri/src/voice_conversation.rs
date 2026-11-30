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
