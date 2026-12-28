//! Versioned, privacy-safe local LLM performance benchmark definitions.
//!
//! The suite contains synthetic prompts only. Measurements retain case IDs and
//! numeric observations, never prompts, model replies, conversation history, or
//! user memory. This module defines the repeatable dataset and aggregation
//! contract; runtime execution and result persistence are integrated separately.

use serde::{Deserialize, Serialize};

pub const LLM_PERFORMANCE_SUITE_VERSION: &str = "1.0.0";
pub const LLM_PERFORMANCE_SYSTEM_PROMPT: &str =
    "You are completing a fixed local performance test. Follow the request directly. Do not mention this benchmark.";

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BenchmarkCase {
    pub id: &'static str,
    pub category: &'static str,
    pub prompt: &'static str,
    pub max_output_tokens: u32,
}

/// Fixed synthetic cases span English prompt lengths and Pakistani language
/// handling. Changing any prompt or token limit requires a suite version bump.
pub const LLM_PERFORMANCE_CASES: [BenchmarkCase; 6] = [
    BenchmarkCase {
        id: "en-short-v1",
        category: "short_english",
        prompt: "In one sentence, explain why local-first software can protect privacy.",
        max_output_tokens: 64,
    },
    BenchmarkCase {
        id: "en-medium-v1",
        category: "medium_english",
        prompt: "Explain three practical differences between running an AI model locally and using a hosted AI service. Give one concise example for each difference, and finish with a short neutral summary.",
        max_output_tokens: 128,
    },
    BenchmarkCase {
        id: "en-long-v1",
        category: "long_english",
        prompt: "Prepare a practical guide for someone choosing a small local language model for an older laptop. Cover memory headroom, model file size, context length, response speed, privacy, and the importance of testing the exact model on the exact computer. Use clear headings, explain why advertised parameter counts are not enough to predict memory use, and finish with a short checklist. Do not invent hardware requirements or claim that one model works on every computer.",
        max_output_tokens: 256,
    },
    BenchmarkCase {
        id: "ur-script-v1",
        category: "pakistani_urdu_script",
        prompt: "پاکستان میں ایک طالب علم اپنے پرانے کمپیوٹر پر مقامی AI ماڈل چلانا چاہتا ہے۔ اسے آسان اردو میں تین عملی مشورے دیں، اور واضح کریں کہ اصل کارکردگی جانچنے کے لیے اسی کمپیوٹر پر تجربہ کرنا کیوں ضروری ہے۔",
        max_output_tokens: 128,
    },
    BenchmarkCase {
        id: "roman-urdu-v1",
        category: "roman_urdu",
        prompt: "Mujhe asaan Roman Urdu mein samjhao ke local AI model chalane se privacy ko kya faida hota hai, aur kin suratoun mein internet phir bhi zaroori ho sakta hai. Teen mukhtasar points do.",
        max_output_tokens: 128,
    },
    BenchmarkCase {
        id: "code-switch-v1",
        category: "urdu_english_code_switch",
        prompt: "Ek user ke paas sirf 8 GB RAM hai. Explain in natural Urdu-English mix how they should test a local model safely, including context length, memory headroom, and response speed. Keep the advice practical and don't promise compatibility.",
        max_output_tokens: 128,
    },
];

#[derive(Clone, Copy, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct BenchmarkRunOptions {
    pub warmup_runs_per_case: u8,
    pub measured_runs_per_case: u8,
}

impl Default for BenchmarkRunOptions {
    fn default() -> Self {
        Self { warmup_runs_per_case: 1, measured_runs_per_case: 3 }
    }
}

impl BenchmarkRunOptions {
    pub fn validate(&self) -> Result<(), &'static str> {
        if self.warmup_runs_per_case > 2 {
            return Err("Warm-up runs must be between 0 and 2 per test case.");
        }
        if !(3..=10).contains(&self.measured_runs_per_case) {
            return Err("Measured runs must be between 3 and 10 per test case.");
        }
        Ok(())
    }

    pub fn total_runs(&self) -> usize {
        LLM_PERFORMANCE_CASES.len()
            .saturating_mul(usize::from(self.warmup_runs_per_case.saturating_add(self.measured_runs_per_case)))
    }
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct BenchmarkSample {
    pub case_id: String,
    pub is_warmup: bool,
    pub generation_duration_ms: u64,
    pub first_content_latency_ms: Option<u64>,
    pub completion_tokens: Option<u64>,
    pub peak_resident_bytes: Option<u64>,
    pub peak_virtual_bytes: Option<u64>,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct BenchmarkMetricSummary {
    pub sample_count: usize,
    pub minimum: u64,
    pub median: u64,
    pub maximum: u64,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct BenchmarkCaseSummary {
    pub case_id: String,
    pub measured_runs: usize,
    pub generation_duration_ms: BenchmarkMetricSummary,
    pub first_content_latency_ms: Option<BenchmarkMetricSummary>,
    /// Median completion tokens per full wall-clock second, in thousandths.
    /// This includes prompt processing and first-content wait, not pure decode speed.
    pub end_to_end_output_tokens_per_second_milli: Option<BenchmarkMetricSummary>,
    pub peak_resident_bytes: Option<u64>,
    pub peak_virtual_bytes: Option<u64>,
    pub samples_without_token_usage: usize,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct BenchmarkProgress {
    pub status: String,
    pub case_id: Option<String>,
    pub category: Option<String>,
    pub current_run: usize,
    pub total_runs: usize,
    pub completed_runs: usize,
    pub is_warmup: bool,
    pub message: String,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct BenchmarkEnvironment {
    /// Display-adapter inventory and OS-reported memory budgets captured with this run.
    /// Missing on legacy reports; never inferred during migration.
    #[serde(default)]
    pub gpu: Option<crate::system_info::GpuDetection>,
    pub os_name: Option<String>,
    pub os_version: Option<String>,
    pub architecture: String,
    pub cpu_brand: Option<String>,
    pub logical_processors: Option<usize>,
    pub physical_cores: Option<usize>,
    pub total_memory_bytes: Option<u64>,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct BenchmarkRunReport {
    pub environment: BenchmarkEnvironment,
    pub status: String,
    pub suite_version: String,
    pub started_at_unix_seconds: u64,
    pub completed_at_unix_seconds: u64,
    pub options: BenchmarkRunOptions,
    pub total_runs: usize,
    pub completed_runs: usize,
    pub context_tokens: u32,
    /// Explicit thread count, Some(0) for automatic/default, None for legacy unknown.
    pub cpu_threads: Option<u16>,
    pub model_file_size_bytes: Option<u64>,
    pub model_sha256: Option<String>,
    /// SHA-256 of the exact llama-server executable bytes used for this run.
    pub runtime_sha256: Option<String>,
    pub samples: Vec<BenchmarkSample>,
    pub summaries: Vec<BenchmarkCaseSummary>,
}

/// Summarise measured samples only; warm-ups are deliberately excluded.
pub fn summarize_case(case_id: &str, samples: &[BenchmarkSample]) -> Option<BenchmarkCaseSummary> {
    let measured = samples.iter()
        .filter(|sample| sample.case_id == case_id && !sample.is_warmup)
        .collect::<Vec<_>>();
    if measured.is_empty() {
        return None;
    }

    let durations = measured.iter().map(|sample| sample.generation_duration_ms).collect::<Vec<_>>();
    let first_content = measured.iter()
        .filter_map(|sample| sample.first_content_latency_ms)
        .collect::<Vec<_>>();
    let rates = measured.iter()
        .filter_map(|sample| observed_rate_milli(sample.completion_tokens, sample.generation_duration_ms))
        .collect::<Vec<_>>();

    Some(BenchmarkCaseSummary {
        case_id: case_id.to_owned(),
        measured_runs: measured.len(),
        generation_duration_ms: summarize_values(durations).expect("measured samples are non-empty"),
        first_content_latency_ms: summarize_values(first_content),
        end_to_end_output_tokens_per_second_milli: summarize_values(rates),
        peak_resident_bytes: measured.iter().filter_map(|sample| sample.peak_resident_bytes).max(),
        peak_virtual_bytes: measured.iter().filter_map(|sample| sample.peak_virtual_bytes).max(),
        samples_without_token_usage: measured.iter().filter(|sample| sample.completion_tokens.is_none()).count(),
    })
}

/// Keep suite ordering stable so reports can be compared and diffed reliably.
pub fn summarize_suite(samples: &[BenchmarkSample]) -> Vec<BenchmarkCaseSummary> {
    LLM_PERFORMANCE_CASES.iter()
        .filter_map(|case| summarize_case(case.id, samples))
        .collect()
}

fn observed_rate_milli(completion_tokens: Option<u64>, duration_ms: u64) -> Option<u64> {
    let tokens = completion_tokens?;
    if duration_ms == 0 {
        return None;
    }
    u64::try_from((u128::from(tokens) * 1_000_000) / u128::from(duration_ms)).ok()
}

fn summarize_values(mut values: Vec<u64>) -> Option<BenchmarkMetricSummary> {
    if values.is_empty() {
        return None;
    }
    values.sort_unstable();
    let minimum = values[0];
    let maximum = *values.last()?;
    let middle = values.len() / 2;
    let median = if values.len() % 2 == 1 {
        values[middle]
    } else {
        ((u128::from(values[middle - 1]) + u128::from(values[middle])) / 2) as u64
    };
    Some(BenchmarkMetricSummary { sample_count: values.len(), minimum, median, maximum })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample(case_id: &str, warmup: bool, duration: u64, first: Option<u64>, tokens: Option<u64>, resident: Option<u64>) -> BenchmarkSample {
        BenchmarkSample {
            case_id: case_id.to_owned(),
            is_warmup: warmup,
            generation_duration_ms: duration,
            first_content_latency_ms: first,
            completion_tokens: tokens,
            peak_resident_bytes: resident,
            peak_virtual_bytes: resident.map(|value| value.saturating_mul(2)),
        }
    }

    #[test]
    fn suite_has_stable_unique_ids_and_bounded_prompts() {
        let mut ids = std::collections::HashSet::new();
        for case in LLM_PERFORMANCE_CASES {
            assert!(ids.insert(case.id), "duplicate benchmark case id: {}", case.id);
            assert!(!case.prompt.trim().is_empty());
            assert!(!case.category.trim().is_empty());
            assert!((16..=512).contains(&case.max_output_tokens));
            assert!(case.prompt.len() <= 4_096);
        }
        assert_eq!(LLM_PERFORMANCE_CASES.len(), 6);
        assert_eq!(LLM_PERFORMANCE_SUITE_VERSION, "1.0.0");
    }

    #[test]
    fn default_options_provide_one_warmup_and_three_measured_runs_per_case() {
        let options = BenchmarkRunOptions::default();
        assert_eq!(options.warmup_runs_per_case, 1);
        assert_eq!(options.measured_runs_per_case, 3);
        assert_eq!(options.total_runs(), 24);
        assert!(options.validate().is_ok());
    }

    #[test]
    fn run_options_reject_unbounded_or_insufficient_repetitions() {
        assert!(BenchmarkRunOptions { warmup_runs_per_case: 3, measured_runs_per_case: 3 }.validate().is_err());
        assert!(BenchmarkRunOptions { warmup_runs_per_case: 0, measured_runs_per_case: 2 }.validate().is_err());
        assert!(BenchmarkRunOptions { warmup_runs_per_case: 0, measured_runs_per_case: 11 }.validate().is_err());
        assert!(BenchmarkRunOptions { warmup_runs_per_case: 0, measured_runs_per_case: 10 }.validate().is_ok());
    }

    #[test]
    fn aggregation_excludes_warmups_and_reports_minimum_median_and_maximum() {
        let samples = vec![
            sample("en-short-v1", true, 1, Some(1), Some(1), Some(10)),
            sample("en-short-v1", false, 300, Some(80), Some(30), Some(100)),
            sample("en-short-v1", false, 100, Some(40), Some(20), Some(150)),
            sample("en-short-v1", false, 200, Some(60), Some(25), Some(125)),
        ];
        let summary = summarize_case("en-short-v1", &samples).unwrap();
        assert_eq!(summary.measured_runs, 3);
        assert_eq!(summary.generation_duration_ms, BenchmarkMetricSummary {
            sample_count: 3, minimum: 100, median: 200, maximum: 300,
        });
        assert_eq!(summary.first_content_latency_ms.unwrap().median, 60);
        assert_eq!(summary.peak_resident_bytes, Some(150));
    }

    #[test]
    fn even_sample_medians_use_overflow_safe_integer_average() {
        let summary = summarize_values(vec![u64::MAX, u64::MAX - 2]).unwrap();
        assert_eq!(summary.median, u64::MAX - 1);
    }

    #[test]
    fn missing_token_usage_and_zero_duration_are_not_fabricated() {
        let samples = vec![
            sample("ur-script-v1", false, 100, None, None, None),
            sample("ur-script-v1", false, 0, Some(0), Some(9), None),
            sample("ur-script-v1", false, 200, Some(30), Some(10), None),
        ];
        let summary = summarize_case("ur-script-v1", &samples).unwrap();
        assert_eq!(summary.samples_without_token_usage, 1);
        let rates = summary.end_to_end_output_tokens_per_second_milli.unwrap();
        assert_eq!(rates.sample_count, 1);
        assert_eq!(rates.median, 50_000);
        assert!(summary.first_content_latency_ms.is_some());
        assert_eq!(summary.peak_resident_bytes, None);
    }

    #[test]
    fn suite_summary_preserves_case_order_and_omits_unrun_cases() {
        let samples = vec![
            sample("code-switch-v1", false, 300, Some(40), Some(20), Some(90)),
            sample("en-short-v1", false, 100, Some(20), Some(10), Some(50)),
        ];
        let summaries = summarize_suite(&samples);
        assert_eq!(summaries.iter().map(|item| item.case_id.as_str()).collect::<Vec<_>>(),
            vec!["en-short-v1", "code-switch-v1"]);
    }

    #[test]
    fn benchmark_environment_serializes_only_coarse_hardware_context() {
        let environment = BenchmarkEnvironment {
            gpu: None,
            os_name: Some("Windows".to_owned()),
            os_version: Some("11".to_owned()),
            architecture: "x86_64".to_owned(),
            cpu_brand: Some("Example CPU".to_owned()),
            logical_processors: Some(8),
            physical_cores: Some(4),
            total_memory_bytes: Some(16 * 1024 * 1024 * 1024),
        };
        let encoded = serde_json::to_value(environment).unwrap();
        let object = encoded.as_object().unwrap();
        assert_eq!(object.len(), 8);
        assert_eq!(object.get("gpu"), Some(&serde_json::Value::Null));
        for private_field in ["hostname", "username", "serialNumber", "machineId", "modelPath"] {
            assert!(!object.contains_key(private_field));
        }
    }

    #[test]
    fn benchmark_samples_never_contain_prompt_or_response_fields() {
        let encoded = serde_json::to_value(sample("en-short-v1", false, 100, Some(20), Some(10), Some(50))).unwrap();
        assert!(encoded.get("prompt").is_none());
        assert!(encoded.get("response").is_none());
        assert!(encoded.get("conversation").is_none());
    }
}
