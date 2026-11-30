//! Deterministic, bounded energy-based voice activity detection primitives.
//!
//! This module does not open a microphone, retain audio, or perform speech
//! recognition. It classifies caller-supplied short PCM frames so a future
//! hands-free session can segment speech without reusing Push-to-Talk capture.

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct VadConfig {
    pub sample_rate_hz: u32,
    pub frame_duration_ms: u16,
    pub start_threshold_rms: f32,
    pub stop_threshold_rms: f32,
    pub minimum_speech_frames: u16,
    pub trailing_silence_frames: u16,
}

impl Default for VadConfig {
    fn default() -> Self {
        Self {
            sample_rate_hz: 16_000,
            frame_duration_ms: 20,
            start_threshold_rms: 0.018,
            stop_threshold_rms: 0.012,
            minimum_speech_frames: 3,
            trailing_silence_frames: 20,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VadError {
    UnsupportedSampleRate,
    InvalidFrameDuration,
    InvalidThresholds,
    InvalidFrameLength,
    InvalidSample,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VadEvent {
    SpeechStarted,
    SpeechEnded,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum VadState {
    Silence,
    Speech,
}

/// A small stateful detector with hysteresis and a configurable silence tail.
/// Callers provide exactly one fixed-duration frame per call. Audio samples
/// are inspected and discarded; no frame is retained by this detector.
#[derive(Clone, Debug)]
pub struct VoiceActivityDetector {
    config: VadConfig,
    samples_per_frame: usize,
    state: VadState,
    consecutive_speech_frames: u16,
    trailing_silence_frames: u16,
}

impl VoiceActivityDetector {
    pub fn new(config: VadConfig) -> Result<Self, VadError> {
        if !(8_000..=48_000).contains(&config.sample_rate_hz) {
            return Err(VadError::UnsupportedSampleRate);
        }
        if config.frame_duration_ms == 0 || config.frame_duration_ms > 100 {
            return Err(VadError::InvalidFrameDuration);
        }
        if !config.start_threshold_rms.is_finite()
            || !config.stop_threshold_rms.is_finite()
            || config.stop_threshold_rms < 0.0
            || config.start_threshold_rms <= config.stop_threshold_rms
            || config.start_threshold_rms > 1.0
            || config.minimum_speech_frames == 0
            || config.trailing_silence_frames == 0
        {
            return Err(VadError::InvalidThresholds);
        }
        let frame_samples = (config.sample_rate_hz as u64)
            .checked_mul(config.frame_duration_ms as u64)
            .ok_or(VadError::InvalidFrameDuration)? / 1_000;
        if frame_samples == 0 {
            return Err(VadError::InvalidFrameDuration);
        }
        Ok(Self {
            config,
            samples_per_frame: usize::try_from(frame_samples).map_err(|_| VadError::InvalidFrameDuration)?,
            state: VadState::Silence,
            consecutive_speech_frames: 0,
            trailing_silence_frames: 0,
        })
    }

    pub fn is_speech_active(&self) -> bool {
        self.state == VadState::Speech
    }

    pub fn samples_per_frame(&self) -> usize {
        self.samples_per_frame
    }

    /// Process one frame and emit at most one edge event.
    pub fn process_frame(&mut self, samples: &[f32]) -> Result<Option<VadEvent>, VadError> {
        if samples.len() != self.samples_per_frame {
            return Err(VadError::InvalidFrameLength);
        }
        let mut sum_squares = 0.0_f64;
        for sample in samples {
            if !sample.is_finite() || !(-1.0..=1.0).contains(sample) {
                return Err(VadError::InvalidSample);
            }
            let value = *sample as f64;
            sum_squares += value * value;
        }
        let rms = (sum_squares / samples.len() as f64).sqrt() as f32;

        match self.state {
            VadState::Silence => {
                if rms >= self.config.start_threshold_rms {
                    self.consecutive_speech_frames = self.consecutive_speech_frames.saturating_add(1);
                } else {
                    self.consecutive_speech_frames = 0;
                }
                if self.consecutive_speech_frames >= self.config.minimum_speech_frames {
                    self.state = VadState::Speech;
                    self.consecutive_speech_frames = 0;
                    self.trailing_silence_frames = 0;
                    Ok(Some(VadEvent::SpeechStarted))
                } else {
                    Ok(None)
                }
            }
            VadState::Speech => {
                if rms <= self.config.stop_threshold_rms {
                    self.trailing_silence_frames = self.trailing_silence_frames.saturating_add(1);
                } else {
                    self.trailing_silence_frames = 0;
                }
                if self.trailing_silence_frames >= self.config.trailing_silence_frames {
                    self.state = VadState::Silence;
                    self.trailing_silence_frames = 0;
                    self.consecutive_speech_frames = 0;
                    Ok(Some(VadEvent::SpeechEnded))
                } else {
                    Ok(None)
                }
            }
        }
    }

    pub fn reset(&mut self) {
        self.state = VadState::Silence;
        self.consecutive_speech_frames = 0;
        self.trailing_silence_frames = 0;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn config() -> VadConfig {
        VadConfig {
            minimum_speech_frames: 2,
            trailing_silence_frames: 3,
            ..VadConfig::default()
        }
    }

    fn quiet(detector: &mut VoiceActivityDetector) -> Option<VadEvent> {
        detector.process_frame(&vec![0.0; detector.samples_per_frame()]).unwrap()
    }

    fn loud(detector: &mut VoiceActivityDetector) -> Option<VadEvent> {
        detector.process_frame(&vec![0.1; detector.samples_per_frame()]).unwrap()
    }

    #[test]
    fn starts_only_after_minimum_consecutive_speech_frames() {
        let mut detector = VoiceActivityDetector::new(config()).unwrap();
        assert_eq!(loud(&mut detector), None);
        assert_eq!(loud(&mut detector), Some(VadEvent::SpeechStarted));
        assert!(detector.is_speech_active());
    }

    #[test]
    fn isolated_noise_does_not_start_speech() {
        let mut detector = VoiceActivityDetector::new(config()).unwrap();
        assert_eq!(loud(&mut detector), None);
        assert_eq!(quiet(&mut detector), None);
        assert_eq!(loud(&mut detector), None);
        assert!(!detector.is_speech_active());
    }

    #[test]
    fn speech_ends_only_after_configured_trailing_silence() {
        let mut detector = VoiceActivityDetector::new(config()).unwrap();
        loud(&mut detector);
        loud(&mut detector);
        assert_eq!(quiet(&mut detector), None);
        assert_eq!(quiet(&mut detector), None);
        assert_eq!(quiet(&mut detector), Some(VadEvent::SpeechEnded));
        assert!(!detector.is_speech_active());
    }

    #[test]
    fn hysteresis_prevents_threshold_chatter_during_speech() {
        let mut detector = VoiceActivityDetector::new(config()).unwrap();
        loud(&mut detector);
        loud(&mut detector);
        let between_thresholds = vec![0.015; detector.samples_per_frame()];
        assert_eq!(detector.process_frame(&between_thresholds).unwrap(), None);
        assert!(detector.is_speech_active());
    }

    #[test]
    fn rejects_wrong_frame_length_and_invalid_samples() {
        let mut detector = VoiceActivityDetector::new(config()).unwrap();
        assert_eq!(detector.process_frame(&[0.0]), Err(VadError::InvalidFrameLength));
        let mut invalid = vec![0.0; detector.samples_per_frame()];
        invalid[0] = f32::NAN;
        assert_eq!(detector.process_frame(&invalid), Err(VadError::InvalidSample));
        invalid[0] = 1.1;
        assert_eq!(detector.process_frame(&invalid), Err(VadError::InvalidSample));
    }

    #[test]
    fn reset_clears_partial_speech_and_active_state() {
        let mut detector = VoiceActivityDetector::new(config()).unwrap();
        loud(&mut detector);
        detector.reset();
        assert_eq!(loud(&mut detector), None);
        assert!(!detector.is_speech_active());
    }

    #[test]
    fn rejects_unsafe_configuration_values() {
        assert_eq!(VoiceActivityDetector::new(VadConfig { sample_rate_hz: 7_999, ..config() }).err(), Some(VadError::UnsupportedSampleRate));
        assert_eq!(VoiceActivityDetector::new(VadConfig { start_threshold_rms: 0.01, stop_threshold_rms: 0.02, ..config() }).err(), Some(VadError::InvalidThresholds));
        assert_eq!(VoiceActivityDetector::new(VadConfig { minimum_speech_frames: 0, ..config() }).err(), Some(VadError::InvalidThresholds));
    }
}
