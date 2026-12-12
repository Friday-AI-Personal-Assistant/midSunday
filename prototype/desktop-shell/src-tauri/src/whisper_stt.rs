//! Offline Whisper.cpp speech recognition. Models are user-selected local assets.
use crate::speech::{AudioInput, SpeechLanguage};
use serde::Serialize;
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use whisper_rs::{FullParams, SamplingStrategy, WhisperContext, WhisperContextParameters};

const TARGET_RATE: u32 = 16_000;
const MAX_MODEL_BYTES: u64 = 10 * 1024 * 1024 * 1024;
const MAX_TRANSCRIPT_BYTES: usize = 64 * 1024;

#[derive(Clone, Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct TranscriptionResult {
    pub text: String,
    pub language_hint: Option<String>,
    pub engine: &'static str,
    pub sample_rate_hz: u32,
    pub input_duration_ms: u64,
}

const WHISPER_CHUNK_SECONDS: usize = 20;
const WHISPER_CHUNK_OVERLAP_SECONDS: usize = 1;

pub fn transcribe(model_path: &str, audio: AudioInput, language_hint: Option<&str>, cancel: Arc<AtomicBool>) -> Result<TranscriptionResult, String> {
    audio.validate().map_err(|error| format!("Captured audio is invalid: {error:?}"))?;
    ensure_not_cancelled(&cancel)?;
    validate_model_file(model_path)?;
    let language = normalize_language_hint(language_hint)?;
    let samples = to_whisper_mono_16khz(&audio)?;
    let context = WhisperContext::new_with_params(model_path, WhisperContextParameters::default())
        .map_err(|error| format!("Could not load the selected local Whisper model: {error}"))?;
    let mut text = String::new();
    let chunk_samples = WHISPER_CHUNK_SECONDS * TARGET_RATE as usize;
    let overlap_samples = WHISPER_CHUNK_OVERLAP_SECONDS * TARGET_RATE as usize;
    let step_samples = chunk_samples.saturating_sub(overlap_samples);
    if step_samples == 0 { return Err("The local speech chunk configuration is invalid.".to_owned()); }

    let mut offset = 0usize;
    while offset < samples.len() {
        ensure_not_cancelled(&cancel)?;
        let end = offset.saturating_add(chunk_samples).min(samples.len());
        let chunk = &samples[offset..end];
        let chunk_text = transcribe_chunk(&context, chunk, language.as_deref(), Arc::clone(&cancel))?;
        text = stitch_transcript(&text, &chunk_text);
        if text.len() > MAX_TRANSCRIPT_BYTES {
            return Err("The transcription exceeded the safe output limit.".to_owned());
        }
        if end == samples.len() { break; }
        offset = offset.saturating_add(step_samples);
    }
    ensure_not_cancelled(&cancel)?;
    Ok(TranscriptionResult {
        text: text.trim().to_owned(), language_hint: language, engine: "whisper.cpp",
        sample_rate_hz: TARGET_RATE,
        input_duration_ms: (audio.samples.len() as u64 * 1_000) / (audio.format.sample_rate_hz as u64 * audio.format.channels as u64),
    })
}

fn ensure_not_cancelled(cancel: &AtomicBool) -> Result<(), String> {
    if cancel.load(Ordering::Acquire) {
        Err("Transcription cancelled because microphone privacy or Push-to-Talk was disabled.".to_owned())
    } else {
        Ok(())
    }
}

fn transcribe_chunk(
    context: &WhisperContext,
    samples: &[f32],
    language: Option<&str>,
    cancel: Arc<AtomicBool>,
) -> Result<String, String> {
    ensure_not_cancelled(&cancel)?;
    let mut state = context.create_state()
        .map_err(|error| format!("Could not create a local speech-recognition session: {error}"))?;
    let mut params = FullParams::new(SamplingStrategy::Greedy { best_of: 1 });
    params.set_n_threads(std::thread::available_parallelism().map(|n| n.get()).unwrap_or(1).clamp(1, 4) as i32);
    params.set_print_progress(false);
    params.set_print_realtime(false);
    params.set_print_timestamps(false);
    params.set_print_special(false);
    params.set_no_context(true);
    if let Some(lang) = language { params.set_language(Some(lang)); }
    else { params.set_detect_language(true); }
    let abort_token = Arc::clone(&cancel);
    params.set_abort_callback_safe(move || abort_token.load(Ordering::Acquire));
    state.full(params, samples).map_err(|error| {
        if cancel.load(Ordering::Acquire) {
            "Transcription cancelled because microphone privacy or Push-to-Talk was disabled.".to_owned()
        } else {
            format!("Local speech recognition failed: {error}")
        }
    })?;
    ensure_not_cancelled(&cancel)?;
    let mut text = String::new();
    for segment in state.as_iter() {
        text.push_str(&segment.to_string());
        if text.len() > MAX_TRANSCRIPT_BYTES {
            return Err("The transcription exceeded the safe output limit.".to_owned());
        }
    }
    Ok(text.trim().to_owned())
}

/// Merge adjacent overlapping Whisper windows by removing the longest matching
/// suffix/prefix of up to 16 words. Original spelling and punctuation are kept.
fn stitch_transcript(existing: &str, next: &str) -> String {
    if existing.trim().is_empty() { return next.trim().to_owned(); }
    if next.trim().is_empty() { return existing.trim().to_owned(); }
    let left: Vec<&str> = existing.split_whitespace().collect();
    let right: Vec<&str> = next.split_whitespace().collect();
    let max_overlap = left.len().min(right.len()).min(16);
    let mut overlap = 0usize;
    for count in (1..=max_overlap).rev() {
        let matches = left[left.len() - count..].iter().zip(&right[..count])
            .all(|(a, b)| normalize_word(a) == normalize_word(b));
        if matches { overlap = count; break; }
    }
    let mut merged = existing.trim().to_owned();
    if overlap < right.len() {
        if !merged.chars().last().is_some_and(char::is_whitespace) { merged.push(' '); }
        merged.push_str(&right[overlap..].join(" "));
    }
    merged
}

fn normalize_word(word: &str) -> String {
    word.chars()
        .filter(|character| character.is_alphanumeric())
        .flat_map(char::to_lowercase)
        .collect()
}

fn validate_model_file(path: &str) -> Result<(), String> {
    if path.trim().is_empty() || path.len() > 4_096 { return Err("Choose a valid local Whisper model file.".to_owned()); }
    let metadata = std::fs::metadata(Path::new(path)).map_err(|_| "The selected Whisper model file cannot be accessed.".to_owned())?;
    if !metadata.is_file() || metadata.len() < 1_048_576 || metadata.len() > MAX_MODEL_BYTES {
        return Err("The selected model must be a regular local file between 1 MiB and 10 GiB.".to_owned());
    }
    Ok(())
}

fn normalize_language_hint(hint: Option<&str>) -> Result<Option<String>, String> {
    let Some(hint) = hint else { return Ok(None); };
    let parsed = SpeechLanguage(hint.trim().to_owned());
    if !parsed.validate() { return Err("The speech language hint is invalid.".to_owned()); }
    let primary = parsed.0.split('-').next().unwrap_or("").to_ascii_lowercase();
    if primary.is_empty() { return Err("The speech language hint is invalid.".to_owned()); }
    Ok(Some(primary))
}

fn to_whisper_mono_16khz(audio: &AudioInput) -> Result<Vec<f32>, String> {
    let channels = audio.format.channels as usize;
    let frames = audio.samples.len() / channels;
    if frames == 0 || audio.samples.len() % channels != 0 { return Err("Captured audio does not contain complete channel frames.".to_owned()); }
    let mono: Vec<f32> = audio.samples.chunks_exact(channels).map(|frame| frame.iter().copied().sum::<f32>() / channels as f32).collect();
    if audio.format.sample_rate_hz == TARGET_RATE { return Ok(mono); }
    let output_frames = ((frames as u64 * TARGET_RATE as u64) / audio.format.sample_rate_hz as u64) as usize;
    if output_frames == 0 { return Err("Captured audio is too short to resample.".to_owned()); }
    let ratio = audio.format.sample_rate_hz as f64 / TARGET_RATE as f64;
    let mut output = Vec::with_capacity(output_frames);
    for index in 0..output_frames {
        let pos = index as f64 * ratio;
        let left = (pos.floor() as usize).min(frames - 1);
        let right = (left + 1).min(frames - 1);
        let fraction = (pos - left as f64) as f32;
        output.push(mono[left] + (mono[right] - mono[left]) * fraction);
    }
    Ok(output)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::speech::{AudioFormat, AudioSampleFormat};
    fn audio(rate: u32, channels: u8, samples: Vec<f32>) -> AudioInput {
        AudioInput { format: AudioFormat { sample_rate_hz: rate, channels, sample_format: AudioSampleFormat::Float32 }, samples, max_duration_seconds: 15 }
    }
    #[test]
    fn converts_stereo_48khz_to_mono_16khz_with_expected_frame_count() {
        let input = audio(48_000, 2, (0..48_000).flat_map(|_| [0.25, 0.75]).collect());
        let output = to_whisper_mono_16khz(&input).unwrap();
        assert_eq!(output.len(), 16_000);
        assert!(output.iter().all(|sample| (*sample - 0.5).abs() < 0.0001));
    }
    #[test]
    fn normalizes_regional_urdu_and_english_hints() {
        assert_eq!(normalize_language_hint(Some("ur-PK")).unwrap(), Some("ur".to_owned()));
        assert_eq!(normalize_language_hint(Some("en-US")).unwrap(), Some("en".to_owned()));
    }
    #[test]
    fn rejects_invalid_language_hints() {
        assert!(normalize_language_hint(Some("ur--PK")).is_err());
        assert!(normalize_language_hint(Some("")).is_err());
    }
    #[test]
    fn transcript_stitching_removes_repeated_overlap_words_case_insensitively() {
        assert_eq!(stitch_transcript("Hello there, how are", "HOW ARE you today?"), "Hello there, how are you today?");
    }
    #[test]
    fn transcript_stitching_preserves_non_overlapping_repeated_phrases() {
        assert_eq!(stitch_transcript("yes yes", "yes yes"), "yes yes");
        assert_eq!(stitch_transcript("Good morning", "everyone"), "Good morning everyone");
    }
    #[test]
    fn transcript_stitching_handles_empty_chunks() {
        assert_eq!(stitch_transcript("", "hello"), "hello");
        assert_eq!(stitch_transcript("hello", ""), "hello");
    }
    #[test]
    fn preserves_mono_16khz_audio() {
        let input = audio(16_000, 1, vec![0.0, 0.25, -0.25]);
        assert_eq!(to_whisper_mono_16khz(&input).unwrap(), vec![0.0, 0.25, -0.25]);
    }
    #[test]
    fn stereo_downmix_averages_channels() {
        let input = audio(16_000, 2, vec![1.0, -1.0, 0.5, 0.5]);
        assert_eq!(to_whisper_mono_16khz(&input).unwrap(), vec![0.0, 0.5]);
    }
}
