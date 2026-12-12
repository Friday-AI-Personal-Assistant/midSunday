//! Bounded, device-independent framing for the future Voice Conversation stream.
//!
//! Converts interleaved mono/stereo Float32 device samples at 8–48 kHz into
//! 20 ms mono 16 kHz frames for VAD. It does not access CPAL, retain complete
//! recordings, run speech recognition, or write audio to disk.

pub const VOICE_TARGET_SAMPLE_RATE_HZ: u32 = 16_000;
pub const VOICE_FRAME_DURATION_MS: u16 = 20;
pub const VOICE_FRAME_SAMPLES: usize = 320;
pub const MAX_INPUT_BLOCK_SAMPLES: usize = 16_384;
const MAX_OUTPUT_FRAMES_PER_BLOCK: usize = 128;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AudioFramerError {
    UnsupportedSampleRate,
    UnsupportedChannels,
    EmptyInput,
    InvalidBlockLength,
    InputBlockTooLarge,
    InvalidSample,
    AllocationFailed,
    CounterOverflow,
}

pub struct VoiceConversationAudioFramer {
    input_sample_rate_hz: u32,
    channels: u8,
    total_input_frames: u64,
    next_output_position: f64,
    previous_mono_sample: Option<f32>,
    current_frame: Vec<f32>,
}

impl VoiceConversationAudioFramer {
    pub fn new(input_sample_rate_hz: u32, channels: u8) -> Result<Self, AudioFramerError> {
        if !(8_000..=48_000).contains(&input_sample_rate_hz) {
            return Err(AudioFramerError::UnsupportedSampleRate);
        }
        if !(1..=2).contains(&channels) {
            return Err(AudioFramerError::UnsupportedChannels);
        }
        let mut current_frame = Vec::new();
        current_frame.try_reserve_exact(VOICE_FRAME_SAMPLES)
            .map_err(|_| AudioFramerError::AllocationFailed)?;
        Ok(Self {
            input_sample_rate_hz,
            channels,
            total_input_frames: 0,
            next_output_position: 0.0,
            previous_mono_sample: None,
            current_frame,
        })
    }

    pub fn input_sample_rate_hz(&self) -> u32 { self.input_sample_rate_hz }
    pub fn channels(&self) -> u8 { self.channels }

    /// Feed one bounded interleaved device block. Returned frames are always
    /// exactly 320 samples (20 ms at 16 kHz); partial frames stay in this framer.
    pub fn push_interleaved(&mut self, input: &[f32]) -> Result<Vec<Vec<f32>>, AudioFramerError> {
        if input.is_empty() { return Err(AudioFramerError::EmptyInput); }
        if input.len() > MAX_INPUT_BLOCK_SAMPLES { return Err(AudioFramerError::InputBlockTooLarge); }
        if input.len() % self.channels as usize != 0 {
            return Err(AudioFramerError::InvalidBlockLength);
        }
        for sample in input {
            if !sample.is_finite() || !(-1.0..=1.0).contains(sample) {
                return Err(AudioFramerError::InvalidSample);
            }
        }

        let input_frames = input.len() / self.channels as usize;
        let estimated_outputs = ((input_frames as u64)
            .checked_mul(VOICE_TARGET_SAMPLE_RATE_HZ as u64)
            .ok_or(AudioFramerError::CounterOverflow)?
            / self.input_sample_rate_hz as u64) as usize + 2;
        let estimated_frames = (estimated_outputs + VOICE_FRAME_SAMPLES - 1) / VOICE_FRAME_SAMPLES;
        if estimated_frames > MAX_OUTPUT_FRAMES_PER_BLOCK {
            return Err(AudioFramerError::InputBlockTooLarge);
        }

        let mut completed = Vec::new();
        completed.try_reserve_exact(estimated_frames)
            .map_err(|_| AudioFramerError::AllocationFailed)?;
        let step = self.input_sample_rate_hz as f64 / VOICE_TARGET_SAMPLE_RATE_HZ as f64;

        for frame_index in 0..input_frames {
            let base = frame_index * self.channels as usize;
            let mono = if self.channels == 1 {
                input[base]
            } else {
                (input[base] + input[base + 1]) * 0.5
            };
            let current_index = self.total_input_frames;
            let previous_index = current_index.saturating_sub(1);

            if let Some(previous) = self.previous_mono_sample {
                while self.next_output_position <= current_index as f64 {
                    if self.next_output_position >= previous_index as f64 {
                        let fraction = (self.next_output_position - previous_index as f64).clamp(0.0, 1.0);
                        let output = previous + (mono - previous) * fraction as f32;
                        self.append_output(output, &mut completed)?;
                    } else {
                        break;
                    }
                    self.next_output_position += step;
                }
            } else {
                // The first input sample anchors the interpolation timeline.
                self.append_output(mono, &mut completed)?;
                self.next_output_position += step;
            }

            self.previous_mono_sample = Some(mono);
            self.total_input_frames = self.total_input_frames
                .checked_add(1)
                .ok_or(AudioFramerError::CounterOverflow)?;
        }
        Ok(completed)
    }

    fn append_output(
        &mut self,
        sample: f32,
        completed: &mut Vec<Vec<f32>>,
    ) -> Result<(), AudioFramerError> {
        if self.current_frame.len() == VOICE_FRAME_SAMPLES {
            return Err(AudioFramerError::InvalidBlockLength);
        }
        self.current_frame.try_reserve(1).map_err(|_| AudioFramerError::AllocationFailed)?;
        self.current_frame.push(sample);
        if self.current_frame.len() == VOICE_FRAME_SAMPLES {
            let mut frame = Vec::new();
            frame.try_reserve_exact(VOICE_FRAME_SAMPLES)
                .map_err(|_| AudioFramerError::AllocationFailed)?;
            frame.extend_from_slice(&self.current_frame);
            completed.try_reserve(1).map_err(|_| AudioFramerError::AllocationFailed)?;
            completed.push(frame);
            self.current_frame.clear();
        }
        Ok(())
    }

    /// Discard a partial frame and reset interpolation history between sessions.
    pub fn reset(&mut self) {
        self.total_input_frames = 0;
        self.next_output_position = 0.0;
        self.previous_mono_sample = None;
        self.current_frame.clear();
    }

    pub fn pending_samples(&self) -> usize { self.current_frame.len() }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn block(sample: f32, count: usize) -> Vec<f32> { vec![sample; count] }

    #[test]
    fn converts_16khz_mono_into_exact_twenty_millisecond_frames() {
        let mut framer = VoiceConversationAudioFramer::new(16_000, 1).unwrap();
        let frames = framer.push_interleaved(&block(0.1, 640)).unwrap();
        assert_eq!(frames.len(), 2);
        assert!(frames.iter().all(|frame| frame.len() == VOICE_FRAME_SAMPLES));
        assert_eq!(frames[0][0], 0.1);
        assert_eq!(framer.pending_samples(), 0);
    }

    #[test]
    fn downmixes_stereo_without_leaking_channel_interleaving() {
        let mut framer = VoiceConversationAudioFramer::new(16_000, 2).unwrap();
        let frames = framer.push_interleaved(&[0.4, -0.2].repeat(320)).unwrap();
        assert_eq!(frames.len(), 1);
        assert!(frames[0].iter().all(|sample| (*sample - 0.1).abs() < 0.00001));
    }

    #[test]
    fn resamples_48khz_to_16khz_across_arbitrary_block_boundaries() {
        let mut framer = VoiceConversationAudioFramer::new(48_000, 1).unwrap();
        let mut frames = Vec::new();
        for _ in 0..3 {
            frames.extend(framer.push_interleaved(&block(0.2, 3200)).unwrap());
        }
        assert_eq!(frames.len(), 10); // 9,600 samples at 48 kHz represent 200 ms.
        assert_eq!(frames.iter().map(Vec::len).sum::<usize>(), 3_200);
        assert_eq!(framer.pending_samples(), 0);
    }

    #[test]
    fn resamples_44100_hz_without_drifting_across_many_blocks() {
        let mut framer = VoiceConversationAudioFramer::new(44_100, 1).unwrap();
        let mut total_frames = 0;
        for _ in 0..10 {
            total_frames += framer.push_interleaved(&block(0.05, 4410)).unwrap().len();
        }
        assert_eq!(total_frames, 50); // 44,100 samples represent exactly one second.
        assert_eq!(total_frames * VOICE_FRAME_SAMPLES, 16_000);
        assert_eq!(framer.pending_samples(), 0);
    }

    #[test]
    fn retains_partial_frames_and_completes_them_on_next_block() {
        let mut framer = VoiceConversationAudioFramer::new(16_000, 1).unwrap();
        assert!(framer.push_interleaved(&block(0.1, 200)).unwrap().is_empty());
        assert_eq!(framer.pending_samples(), 200);
        let frames = framer.push_interleaved(&block(0.1, 120)).unwrap();
        assert_eq!(frames.len(), 1);
        assert_eq!(framer.pending_samples(), 0);
    }

    #[test]
    fn reset_discards_partial_audio_and_resets_sample_timeline() {
        let mut framer = VoiceConversationAudioFramer::new(16_000, 1).unwrap();
        framer.push_interleaved(&block(0.1, 200)).unwrap();
        framer.reset();
        assert_eq!(framer.pending_samples(), 0);
        let frames = framer.push_interleaved(&block(0.2, 320)).unwrap();
        assert_eq!(frames.len(), 1);
        assert!(frames[0].iter().all(|sample| (*sample - 0.2).abs() < 0.00001));
    }

    #[test]
    fn rejects_invalid_device_formats_blocks_and_samples() {
        assert_eq!(VoiceConversationAudioFramer::new(7_999, 1).err(), Some(AudioFramerError::UnsupportedSampleRate));
        assert_eq!(VoiceConversationAudioFramer::new(16_000, 3).err(), Some(AudioFramerError::UnsupportedChannels));
        let mut framer = VoiceConversationAudioFramer::new(16_000, 2).unwrap();
        assert_eq!(framer.push_interleaved(&[]), Err(AudioFramerError::EmptyInput));
        assert_eq!(framer.push_interleaved(&[0.1]), Err(AudioFramerError::InvalidBlockLength));
        assert_eq!(framer.push_interleaved(&vec![0.1; MAX_INPUT_BLOCK_SAMPLES + 2]), Err(AudioFramerError::InputBlockTooLarge));
        assert_eq!(framer.push_interleaved(&[f32::NAN, 0.0]), Err(AudioFramerError::InvalidSample));
        assert_eq!(framer.push_interleaved(&[1.1, 0.0]), Err(AudioFramerError::InvalidSample));
    }

    #[test]
    fn split_and_single_block_input_produce_equivalent_frames() {
        let input = block(0.12, 4_800);
        let mut one = VoiceConversationAudioFramer::new(48_000, 1).unwrap();
        let expected = one.push_interleaved(&input).unwrap();
        let mut split = VoiceConversationAudioFramer::new(48_000, 1).unwrap();
        let mut actual = Vec::new();
        for chunk in input.chunks(960) {
            actual.extend(split.push_interleaved(chunk).unwrap());
        }
        assert_eq!(actual, expected);
    }
}
