//! Pure, bounded audio-to-turn coordinator for hands-free Voice Conversation.
//!
//! This composes device-format framing, VAD segmentation, and the session
//! lifecycle. It deliberately does not open CPAL, invoke Whisper/TTS, persist
//! samples, or send audio over the network.

use crate::voice_activity::VadConfig;
use crate::voice_audio_framer::{AudioFramerError, VoiceConversationAudioFramer};
use crate::voice_conversation::{
    SegmenterError, VoiceConversationEvent, VoiceConversationSegmenter,
    VoiceConversationSession, VoiceConversationSessionError, VoiceConversationState,
};

#[derive(Clone, Debug, PartialEq)]
pub enum VoiceAudioPipelineEvent {
    SpeechStarted,
    SegmentReady(crate::voice_conversation::SpeechSegment),
    SegmentTooLong,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VoiceAudioPipelineError {
    Audio(AudioFramerError),
    Segmenter(SegmenterError),
    Session(VoiceConversationSessionError),
    NotListening,
}

impl From<AudioFramerError> for VoiceAudioPipelineError {
    fn from(value: AudioFramerError) -> Self { Self::Audio(value) }
}
impl From<SegmenterError> for VoiceAudioPipelineError {
    fn from(value: SegmenterError) -> Self { Self::Segmenter(value) }
}
impl From<VoiceConversationSessionError> for VoiceAudioPipelineError {
    fn from(value: VoiceConversationSessionError) -> Self { Self::Session(value) }
}

pub struct VoiceConversationAudioPipeline {
    framer: VoiceConversationAudioFramer,
    segmenter: VoiceConversationSegmenter,
    session: VoiceConversationSession,
}

impl VoiceConversationAudioPipeline {
    pub fn new(
        input_sample_rate_hz: u32,
        channels: u8,
        vad: VadConfig,
        pre_roll_frames: u16,
        max_segment_duration_seconds: u16,
    ) -> Result<Self, VoiceAudioPipelineError> {
        if vad.sample_rate_hz != crate::voice_audio_framer::VOICE_TARGET_SAMPLE_RATE_HZ
            || vad.frame_duration_ms != crate::voice_audio_framer::VOICE_FRAME_DURATION_MS
        {
            return Err(VoiceAudioPipelineError::Segmenter(SegmenterError::Vad(
                crate::voice_activity::VadError::InvalidFrameDuration,
            )));
        }
        Ok(Self {
            framer: VoiceConversationAudioFramer::new(input_sample_rate_hz, channels)?,
            segmenter: VoiceConversationSegmenter::new(vad, pre_roll_frames, max_segment_duration_seconds)?,
            session: VoiceConversationSession::default(),
        })
    }

    pub fn state(&self) -> VoiceConversationState { self.session.state() }

    /// Open the logical session only when both native permission gates are true.
    pub fn begin(
        &mut self,
        microphone_privacy_enabled: bool,
        voice_conversation_enabled: bool,
    ) -> Result<(), VoiceAudioPipelineError> {
        self.session.begin(microphone_privacy_enabled, voice_conversation_enabled)?;
        Ok(())
    }

    /// Call only after a dedicated Voice Conversation microphone stream is live.
    pub fn microphone_started(&mut self) -> Result<(), VoiceAudioPipelineError> {
        self.session.microphone_started()?;
        Ok(())
    }

    /// Convert one bounded device block and feed complete 20 ms frames to VAD.
    /// Audio is accepted only while the session is in Listening state.
    pub fn process_device_block(
        &mut self,
        interleaved_samples: &[f32],
    ) -> Result<Vec<VoiceAudioPipelineEvent>, VoiceAudioPipelineError> {
        if !self.session.accepts_audio() {
            return Err(VoiceAudioPipelineError::NotListening);
        }
        let frames = self.framer.push_interleaved(interleaved_samples)?;
        let mut events = Vec::new();
        for frame in frames {
            if let Some(event) = self.segmenter.process_frame(&frame)? {
                match event {
                    VoiceConversationEvent::SpeechStarted => events.push(VoiceAudioPipelineEvent::SpeechStarted),
                    VoiceConversationEvent::SegmentTooLong => events.push(VoiceAudioPipelineEvent::SegmentTooLong),
                    VoiceConversationEvent::SegmentReady(segment) => {
                        self.session.speech_segment_ready()?;
                        events.push(VoiceAudioPipelineEvent::SegmentReady(segment));
                        // Do not process further frames from this callback block
                        // while the completed turn is being transcribed/responded to.
                        break;
                    }
                }
            }
        }
        Ok(events)
    }

    pub fn response_ready(&mut self) -> Result<(), VoiceAudioPipelineError> {
        self.session.response_ready()?;
        Ok(())
    }

    pub fn response_finished(&mut self) -> Result<(), VoiceAudioPipelineError> {
        self.session.response_finished()?;
        Ok(())
    }

    /// A privacy/mode gate closing stops the session and discards partial audio.
    pub fn enforce_gates(&mut self, microphone_privacy_enabled: bool, mode_enabled: bool) {
        self.session.enforce_gates(microphone_privacy_enabled, mode_enabled);
        if self.session.state() == VoiceConversationState::Idle {
            self.reset_audio();
        }
    }

    pub fn stop(&mut self) {
        self.session.stop();
        self.reset_audio();
    }

    fn reset_audio(&mut self) {
        self.framer.reset();
        self.segmenter.reset();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn config() -> VadConfig {
        VadConfig { minimum_speech_frames: 3, trailing_silence_frames: 2, ..VadConfig::default() }
    }
    fn block(value: f32, frames: usize) -> Vec<f32> { vec![value; frames * 320] }

    fn listening_pipeline() -> VoiceConversationAudioPipeline {
        let mut pipeline = VoiceConversationAudioPipeline::new(16_000, 1, config(), 3, 10).unwrap();
        pipeline.begin(true, true).unwrap();
        pipeline.microphone_started().unwrap();
        pipeline
    }

    #[test]
    fn session_gate_errors_are_preserved_by_pipeline_error() {
        let mut pipeline = VoiceConversationAudioPipeline::new(16_000, 1, config(), 3, 10).unwrap();
        assert_eq!(
            pipeline.begin(false, true),
            Err(VoiceAudioPipelineError::Session(
                VoiceConversationSessionError::MicrophonePrivacyDisabled
            ))
        );
        assert_eq!(
            pipeline.begin(true, false),
            Err(VoiceAudioPipelineError::Session(
                VoiceConversationSessionError::ModeDisabled
            ))
        );
        assert_eq!(pipeline.state(), VoiceConversationState::Idle);
    }

    #[test]
    fn complete_turn_moves_session_to_processing_and_returns_bounded_segment() {
        let mut pipeline = listening_pipeline();
        let events = pipeline.process_device_block(&[block(0.1, 3), block(0.0, 2)].concat()).unwrap();
        assert_eq!(events.len(), 2);
        assert_eq!(events[0], VoiceAudioPipelineEvent::SpeechStarted);
        match &events[1] {
            VoiceAudioPipelineEvent::SegmentReady(segment) => {
                assert_eq!(segment.sample_rate_hz, 16_000);
                assert_eq!(segment.samples.len(), 3 * 320);
            }
            other => panic!("expected completed segment, got {other:?}"),
        }
        assert_eq!(pipeline.state(), VoiceConversationState::Processing);
        assert_eq!(pipeline.process_device_block(&block(0.1, 1)), Err(VoiceAudioPipelineError::NotListening));
    }

    #[test]
    fn response_cycle_returns_to_listening_for_another_turn() {
        let mut pipeline = listening_pipeline();
        pipeline.process_device_block(&[block(0.1, 3), block(0.0, 2)].concat()).unwrap();
        pipeline.response_ready().unwrap();
        pipeline.response_finished().unwrap();
        assert_eq!(pipeline.state(), VoiceConversationState::Listening);
        assert!(pipeline.process_device_block(&block(0.1, 1)).is_ok());
    }

    #[test]
    fn closing_either_gate_stops_and_discards_partial_audio() {
        let mut pipeline = listening_pipeline();
        pipeline.process_device_block(&block(0.1, 1)).unwrap();
        pipeline.enforce_gates(false, true);
        assert_eq!(pipeline.state(), VoiceConversationState::Idle);
        assert_eq!(pipeline.process_device_block(&block(0.1, 1)), Err(VoiceAudioPipelineError::NotListening));
        assert_eq!(pipeline.begin(true, true), Ok(()));
        pipeline.microphone_started().unwrap();
        assert_eq!(pipeline.process_device_block(&block(0.1, 2)).unwrap(), Vec::<VoiceAudioPipelineEvent>::new());
    }

    #[test]
    fn stop_resets_session_and_audio_state() {
        let mut pipeline = listening_pipeline();
        pipeline.process_device_block(&block(0.1, 1)).unwrap();
        pipeline.stop();
        assert_eq!(pipeline.state(), VoiceConversationState::Idle);
        assert_eq!(pipeline.process_device_block(&block(0.1, 1)), Err(VoiceAudioPipelineError::NotListening));
    }

    #[test]
    fn rejects_non_twenty_millisecond_vad_configuration() {
        let invalid = VadConfig { frame_duration_ms: 10, ..config() };
        assert!(matches!(
            VoiceConversationAudioPipeline::new(16_000, 1, invalid, 3, 10),
            Err(VoiceAudioPipelineError::Segmenter(SegmenterError::Vad(
                crate::voice_activity::VadError::InvalidFrameDuration
            )))
        ));
    }
}
