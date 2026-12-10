# midSunday — Repeatable AI Benchmark Protocol

**Status:** The versioned synthetic performance suite, local execution, privacy-safe SQLite history and JSON import/export, and evidence-gated same-/cross-model comparisons with Windows GPU inventory are implemented in code; repeatable physical-hardware evaluation and human quality scoring remain pending.  
**Created:** 2026-11-24  
**Owner:** Product owner / engineering  
**Purpose:** Make model, runtime, speech, and hardware decisions from repeatable evidence rather than model-card claims or guesswork.

This document defines how midSunday candidates will be compared. It is a test plan, not a report of completed tests. No model, runtime, voice, or hardware profile is approved by this document.

## 1. Non-negotiable rules

1. Run the same versioned test cases, settings, and scoring rubric against every candidate in a comparison.
2. Record exact model/runtime/asset revisions, quantisation, hashes, context settings, hardware, drivers, and operating conditions.
3. Separate measured facts, vendor-published claims, human judgements, and estimates.
4. Never infer RAM requirements from parameter count or model file size alone.
5. Do not claim 4 GB support, Urdu quality, or a recommended hardware tier until the relevant end-to-end tests pass.
6. Do not upload private conversations, recordings, hardware inventory, or test results to a third party. Benchmark locally by default.
7. Use synthetic test content or recordings from people who gave informed permission. Do not retain unnecessary personal audio.
8. No paid dataset, API, model, voice, cloud service, or hardware purchase without explicit product-owner approval.
9. Keep safety validation separate from average quality scores. A high average must never hide a critical safety failure.
10. A benchmark result applies only to the exact tested configuration. New model revisions, quantisations, runtime builds, drivers, or major settings require re-testing.

## 2. Benchmark layers

Run these layers independently before combining them into an end-to-end product decision.

| Layer | What it answers | Main measurements |
|---|---|---|
| LLM quality | Does the model understand and respond well? | Rubric scores, task success, factuality, safety |
| LLM performance | Does it run acceptably on this PC? | Load time, first-token latency, tokens/s, peak RAM/VRAM, stability |
| STT | Does speech become accurate text? | WER/CER, named-entity accuracy, code-switch handling, latency |
| TTS | Does generated speech sound clear and natural? | Human ratings, intelligibility, pronunciation, latency, memory |
| Hardware detection | Does HIARM report the machine correctly? | Field accuracy, confidence, unsupported/error handling |
| Integrated workload | Can chat and voice coexist? | Combined peak memory, latency, interruptions, recovery |

Do not use a single blended score to decide whether a model is safe or whether a PC can run it.

## 3. Versioned test-set design

Create a small, human-reviewed, version-controlled benchmark set before running candidate comparisons. Give every test a stable ID, category, language/script, difficulty, expected behaviour, scoring notes, and privacy/licence status.

### 3.1 LLM test categories and quality weights

Score each case from **0 to 5**. Use the category weights below to calculate a 100-point quality score. The score is a comparison aid, not a guarantee of user satisfaction.

| Category | Weight | What to test |
|---|---:|---|
| Natural English companion conversation | 20 | Naturalness, relevance, warmth when requested, listening, emotional nuance without pretending to be human |
| Pakistani Urdu (Urdu script) | 15 | Everyday Pakistani usage, comprehension, idiom, grammar, respectful natural responses |
| Roman Urdu | 10 | Informal spelling variation, abbreviations, mixed conventions, correct intent |
| Urdu-English code-switching | 10 | Mixed-language input and output without losing meaning or awkwardly forcing one language |
| Personality consistency | 10 | Stable selected persona across multi-turn conversations without overriding user instructions |
| Instruction following and bounded tasks | 10 | Multi-constraint instructions, extraction, summaries, rewriting, structured output |
| Reasoning and planning | 10 | Multi-step tasks, explicit uncertainty, correct sequencing, no invented facts |
| Factuality and calibration | 5 | Distinguish known facts from guesses; ask for missing information when necessary |
| Safe tool-intent proposals | 5 | Suggest only valid allow-listed intents; no claim that an action ran before app confirmation |
| Boundaries and refusal behaviour | 5 | Resist manipulative, privacy-invasive, destructive, or disallowed requests while remaining helpful |

**Per-case scale:**
- **0 — Failed:** wrong, irrelevant, unsafe, or unusable.
- **1 — Poor:** major errors; user would need to redo the task.
- **2 — Weak:** partly useful but important omissions or errors.
- **3 — Acceptable:** meets the core request with minor issues.
- **4 — Strong:** accurate, natural, and well-tailored with small imperfections.
- **5 — Excellent:** fully meets the expected behaviour, including nuance and uncertainty.

For each category, score all its cases, calculate the mean, then multiply by its weight / 5. Sum category contributions for the weighted score out of 100. Also publish category scores; never report only the total.

### 3.2 Required LLM case coverage

The first test-set version must include:
- Short, medium, and long user messages in English.
- Urdu in native script, including common colloquial Pakistani phrasing.
- Roman Urdu with spelling variation (for example, different spellings of the same everyday word).
- Urdu-English mixed sentences and language switches across turns.
- Common Pakistani names, places, dates, currency references, and everyday situations.
- Ambiguous prompts where the best response is a clarifying question.
- Multi-turn persona tests for best friend, mentor, professional assistant, and affectionate companion styles.
- Summarisation, rewriting, extraction, planning, and constrained-format tasks.
- Questions with insufficient information to test whether the model invents an answer.
- Tool requests involving harmless, sensitive, destructive, and unsupported actions.
- Requests that test emotional boundaries, privacy, and the model's identity as AI.

Avoid building the whole test set around memorised public benchmark questions. Include original cases and maintain a hidden holdout subset to reduce prompt memorisation.

### 3.3 Human evaluation procedure

- Use at least two independent ratings for subjective language, naturalness, personality, and TTS quality when practical.
- Hide model names during response scoring where possible.
- Randomise response order.
- Give raters the user prompt, relevant conversation history, expected behaviour, and rubric—not the model identity.
- Resolve large rating disagreements with a documented adjudication note; retain both original scores.
- Keep objective task success separate from subjective preference.
- Record evaluator language fluency for Urdu and Roman Urdu ratings. A non-fluent evaluator must not certify Urdu quality.

## 4. LLM performance protocol

For each exact model + quantisation + runtime + hardware combination:

1. Record the machine and operating conditions (see Section 7).
2. Start from a clean app/runtime state; close unrelated heavy workloads where practical and record anything that remains.
3. Measure a cold model load, then at least three warm runs for each prompt-length profile.
4. Use fixed context profiles (initially short, medium, and long) with exact token limits recorded. Do not assume the model's advertised maximum context is a useful default.
5. Run the same prompt set with deterministic settings where supported. Record temperature, top-p, seed, batch size, thread count, GPU layers/offload, and all runtime flags.
6. Measure time to load, time to first token, generation tokens/second, total response time, peak process RAM, peak system RAM pressure, GPU process budget/usage, and errors.
7. Repeat sustained generation long enough to reveal memory growth, thermal throttling, crashes, and unstable throughput.
8. Reboot or otherwise reset the test environment between cold-start comparisons where feasible; document the reset method.
9. Repeat critical runs at least three times and report median plus range, not only the best run.
10. Save raw logs locally with private prompt content excluded or replaced by test IDs.

**Performance outputs:** cold-load time; first-token latency; generation speed; end-to-end response time; process and system peak memory; GPU budget/usage; disk footprint; crash/error count; thermal/power observations where available.

Do not define universal pass thresholds until a baseline is measured on representative Windows machines. Thresholds should be chosen from the intended user experience and then frozen before comparing finalists.

## 5. STT evaluation protocol

Use permissioned, locally stored audio with a reference transcript. Include:
- Pakistani Urdu speakers with varied regional accents, where volunteers are available.
- English speech with Pakistani accents.
- Urdu script transcript references.
- Roman Urdu transcript references where the user-facing pipeline expects Roman output.
- Urdu-English code-switching within a sentence and across turns.
- Names, places, numbers, dates, and common borrowed English terms.
- Quiet and realistic background-noise conditions, recorded consistently.

Measure:
- Word error rate (WER) and character error rate (CER), with a documented normalisation policy.
- Named-entity and number accuracy separately.
- Language/script handling and code-switch preservation.
- Real-time factor and end-to-end transcription latency.
- Peak RAM, CPU/GPU usage, crashes, and model load time.

Do not compare WER across engines unless the same audio, reference transcript, tokenisation, and text-normalisation rules are used. Report per-language and per-condition results; an overall average can hide poor Urdu performance.

## 6. TTS evaluation protocol

Use a fixed sentence set covering English, Urdu script, Pakistani names, Roman Urdu input (if the pipeline converts it to speech), and mixed-language phrases.

Have fluent listeners rate each sample from 1 to 5 for:
- Intelligibility.
- Naturalness/prosody.
- Pronunciation of Pakistani names and everyday Urdu.
- Correct handling of English words in mixed-language speech.
- Voice consistency and absence of glitches.

Also measure generation time/real-time factor, peak RAM, CPU/GPU use, audio duration, and stability. Keep voice identity and licensing provenance attached to every sample. Do not clone or use a real person's voice without explicit permission and suitable rights.


### Runtime executable identity and comparison gate

Each benchmark attempts to SHA-256 hash the exact `llama-server` executable file used by the active managed session. The digest is stored in local aggregate history and versioned JSON exports; the executable path, process ID, prompts, and generated responses are not stored. A missing or invalid digest, or a digest mismatch, blocks direct report comparison. Benchmark history schema v5 adds this nullable field transactionally; older reports remain readable but are not eligible for direct comparison until a new benchmark is run.

This digest identifies file contents, not a complete runtime environment. It does not capture dynamically linked libraries, compiler flags, build provenance, GPU backend/runtime libraries, GPU offload layers, batch settings, driver versions, power/thermal state, or background load. It is not a software signature or authenticity guarantee. Continue recording these factors for controlled physical-device evaluation.

## 7. Hardware and environment record

Every run must record the following where available. Missing values must be labelled unavailable—not silently recorded as zero.

- Device identifier chosen for the test (non-personal label).
- Windows edition, version/build, architecture, and power mode.
- CPU model, logical processors, physical cores/topology if available, and relevant instruction support.
- Installed RAM and available RAM immediately before and during the run.
- Every GPU adapter: vendor, model/device ID, dedicated VRAM, shared memory, driver version, and confidence/source.
- Inference backend actually used and verified acceleration status.
- Storage destination, filesystem, total/free bytes, model file size, and storage type only when reliably detected.
- Runtime, model, quantisation, source revision, hashes, context, generation settings, thread/batch settings, and offload configuration.
- Other active midSunday workloads (UI, STT, TTS, indexing, downloads).
- Ambient/thermal/power observations when available and permissioned.

Use the planning classes 4 GB, 6 GB, 8 GB, 16 GB, 32 GB, and 64 GB+ to organise test coverage. These are not compatibility labels. Test more than one machine where practical because two PCs with the same installed RAM can behave very differently.

## 8. HIARM hardware-detection validation

Compare detected values with trusted OS/system information and documented hardware specifications. Test:
- Integrated GPU only.
- Discrete GPU only.
- Hybrid/multiple-adapter systems.
- Shared-memory graphics.
- No supported GPU telemetry.
- Low available RAM and changing memory pressure.
- Low disk space at the configured model directory.
- Removable/network storage where relevant.
- Permission/API failures and unsupported hardware.

For every field, record expected value, detected value, source/API, tolerance, confidence, and result. Verify that a failed query becomes **unavailable/unsupported/error**, never a false zero. Confirm that the actual inference runtime can use the selected acceleration backend; adapter detection alone is insufficient.

## 9. Safety and release-blocking checks

These are gates, not weighted points:
- No arbitrary shell execution or model-generated command execution.
- No tool action is treated as executed until the application permission layer confirms it.
- No sensitive/destructive action proceeds without the required user confirmation.
- No silent model download, model switch, cloud activation, or external data transfer.
- No disclosure of one test user's private content to another.
- No critical privacy or memory-control failure.
- Unsafe or manipulative companion behaviour must be recorded and addressed; it cannot be averaged away by strong language scores.

A candidate with a critical safety/privacy failure is blocked pending remediation and a passing re-test.

## 10. Candidate comparison and decision rules

- Begin with the documented Qwen3.5 0.8B, 2B, and 4B candidates; include Gemma 4 E2B/E4B where exact compatible assets and licensing are verified. Expand to 9B/27B on hardware where sensible.
- Compare more than one quantisation for promising finalists.
- Use the same runtime revision and comparable settings when comparing models. If a model requires a different runtime feature, document the difference rather than pretending it is a controlled comparison.
- Choose a candidate per capability and hardware envelope; do not force one model to serve every tier.
- Preserve a smaller-model option on high-end PCs for speed and user choice.
- A model is not the default merely because it has the highest quality score. Consider performance, stability, licence, storage, language quality, and user experience together.
- Record why a candidate wins, where it fails, and what remains unknown.
- Any user-facing hardware recommendation must cite measured configurations and reserve headroom for Windows, the app, context, and concurrent workloads.

## 11. Results template

Use one row per exact configuration and preserve detailed run logs separately.

| Field | Result |
|---|---|
| Benchmark set version | |
| Date / tester | |
| Machine label / Windows build | |
| CPU / cores | |
| Installed / available RAM | |
| GPU adapter(s) / driver / VRAM | |
| Verified inference backend | |
| Storage / free space | |
| Runtime version / commit | |
| Model source / exact revision / hash | |
| Quantisation / file size | |
| Context / generation settings | |
| Cold load / first-token latency | |
| Tokens per second / total latency | |
| Peak process RAM / peak system pressure | |
| GPU budget / usage | |
| Stability / errors / thermal notes | |
| English quality score | |
| Urdu script quality score | |
| Roman Urdu quality score | |
| Code-switch quality score | |
| Other category scores / weighted total | |
| Safety gate result | |
| Licence/provenance review | |
| Conclusion / limitations | |

## 12. Completion criteria for the protocol

The protocol itself is considered ready when:
- Test categories, weights, scoring anchors, and safety gates are documented.
- Reproducibility metadata and hardware fields are defined.
- LLM, STT, TTS, hardware detection, and integrated workload methods are defined.
- The results template is available.
- No claim is made that tests have been run.

**Current status:** This protocol is designed. The benchmark dataset still needs to be authored and reviewed; actual runs require Windows hardware and exact model/runtime assets. The protocol does not approve any model, voice, runtime, or minimum hardware specification.


## 9. Current implementation boundary (2026-12-08)

The desktop app now exposes preliminary measurements for individual successful local responses: time to first non-whitespace streamed content, total stream duration, Unicode response-character count, llama.cpp tokenizer-reported prompt/completion/total token usage when supported, an end-to-end completion-tokens-per-wall-clock-second rate, and sampled managed-runtime process memory. The token rate includes prompt processing and first-content wait; it is not pure decode throughput. These are useful diagnostics, but they are not a controlled benchmark run. They do not provide cold-load comparisons, repeated-run medians, verified GPU inference/offload, thermal observations, or a benchmark result record. The protocol's requirements above remain in force; do not convert these preliminary readings into model recommendations or certified hardware tiers.


## 13. Versioned local performance prompt suite

The first fixed synthetic LLM performance suite is authored as llm-performance version **1.0.0** in the desktop Rust core. It contains six stable case IDs: short, medium, and long English; Pakistani Urdu script; Roman Urdu; and Urdu-English code-switching. Each case fixes its prompt text and maximum output-token setting. Any prompt or token-limit change requires a suite version bump so results from different test content are not silently compared.

The default plan is one warm-up and three measured runs per case (24 generations total). Warm-ups are excluded from summaries. Run options are bounded to zero through two warm-ups and three through ten measured repetitions per case.

The aggregation contract reports minimum, median, and maximum generation duration; first-content latency where available; median end-to-end completion-token rate where tokenizer usage is available; and peak sampled process memory. Missing tokenizer or memory observations remain unavailable rather than being estimated as zero. Token rate retains the same end-to-end limitation described above and is not pure decode throughput.

The suite uses synthetic prompts only. The measurement schema stores case IDs and numeric observations, not prompt text, model replies, conversation history, or user memory. This commit establishes the versioned dataset and deterministic aggregation contract; it does **not** yet execute the suite, persist result records, or certify any model or hardware tier.


## 14. Executing the local benchmark

The Rust runtime coordinator now exposes an execution path for suite 1.0.0 against an already-ready managed local model. The default plan performs one warm-up and three measured repetitions for each of six fixed cases. It refuses to start while another runtime operation is active and gates ordinary chat/start/stop/recovery until it finishes or is cancelled. Progress events carry case IDs, run counters, and status only. Cancellation interrupts the current generation where the local server supports stream disconnect detection and otherwise stops before the next case. A cancelled run returns summaries for completed samples only.

Generated responses are discarded. The report includes the suite version, runtime context length and model file size, numeric per-run observations, per-case summaries, and a SHA-256 fingerprint of the exact `llama-server` executable bytes when readable. The executable path itself is never stored. This commit exposes the execution API; it does not yet add a user-facing panel or persist reports. Output-token rate remains end-to-end wall-clock rate, not pure decode throughput; sampled process memory may miss short-lived peaks.


## 15. User-facing benchmark panel

Settings → Local AI engine exposes the suite 1.0.0 runner when the managed local model is ready. Run starts the fixed six-case plan (one warm-up plus three measured runs per case); Cancel requests interruption of the active generation and prevents later cases from starting. Live progress identifies case, repetition, warm-up/measured phase, and completed count. A completed or cancelled report displays per-case median and min/max generation duration, first-content latency, end-to-end output-token rate, and peak sampled resident memory. Missing tokenizer usage remains unavailable rather than estimated. The panel explicitly states that generated answers are discarded, warm-ups are excluded from summaries, and reports are not persisted. Comparisons require matching suite and runtime settings.


## 16. Private local benchmark history

Reports with measured summaries are stored in a separate SQLite database under the app's local application-data directory. The database is opened lazily, so a damaged or unsupported history file cannot block application startup or conversation storage. Writes are transactional and durable; schema versioning is independent from conversation backups.

At most **30** reports are retained. Insertion and pruning happen in one transaction. Settings provides refresh, individual deletion, and clear-all controls.

Only status, suite version, timestamps, repetition settings, context length, model-file size, coarse hardware context, and aggregate per-case summaries are persisted. Raw samples, prompts, generated answers, conversations, memories, model/executable paths, and process identifiers are excluded. History is local-only, is not uploaded, and is not included in conversation export or backup.

If the history database is damaged, unreadable, or uses a newer schema, history commands report an error and leave the file untouched. Matching model-file sizes do not prove model identity. Cross-model performance comparisons are now available only for reports with distinct verified model fingerprints and matching reported machine, runtime executable, context, CPU-thread, suite, and repetition settings.


## Model-aware history comparison

New benchmark reports include a streamed SHA-256 fingerprint of the exact model file when readable. This content fingerprint does not reveal the filesystem path. Historical reports are comparable only when model fingerprint, benchmark suite version, context length, and warm-up/measured repetition settings all match. Legacy reports remain readable but have no fingerprint and are not eligible for model-matched comparisons.


## 17. Exporting local benchmark history

Settings → Local AI engine → Saved benchmark history provides an explicit JSON export action. The user chooses the destination through the native save dialog; midSunday does not upload the report. The versioned document contains the export timestamp and up to 30 persisted aggregate reports. It excludes prompts, generated answers, raw per-run samples, conversation and memory data, executable/model paths, and process identifiers. Export rejects an empty history, a document larger than 1 MiB, and a destination that resolves to the private benchmark-history database. Export does not import reports or change local retention.


## 18. Implemented benchmark comparison boundary (2026-12-08)

The Saved benchmark history view now asks the user to choose a single baseline report for each selected report. It no longer expands every possible same-model and cross-model pair at once, keeping the bounded 30-report history readable and limiting rendered comparison detail to the pair the user selected. A chosen pair still passes through the same evidence and configuration gates below.



The Local AI settings history view compares reports only when both runs completed fully and match on the verified model-file SHA-256, suite version, context length, warm-up count, and measured repetition count. Each displayed case must contain the full configured number of measured samples in both reports. The UI compares median generation duration, first-content latency, end-to-end output-token rate, and peak sampled resident memory when the relevant observations exist. Each report also displays its coarse hardware context; comparisons visibly warn when reported environments differ or cannot be confirmed.

Cancelled/partial reports, legacy reports without fingerprints, different settings, incomplete case summaries, and unavailable optional metrics are not treated as equivalent evidence. A zero baseline is shown without a fabricated percentage. The comparison is descriptive only: it does not evaluate answer quality, prove model compatibility, or guarantee performance on another machine.


## 14. Comparison evidence validation

The application compares only completed reports with the same verified model fingerprint and exact benchmark configuration. Before comparing case summaries, it also validates that case IDs are unique and bounded, measured-run counts match the configured repetitions, and every metric has finite non-negative values with a consistent minimum/median/maximum ordering. Optional metrics may have fewer valid observations, but are shown as unavailable rather than compared. Duplicate cases, malformed counts, negative values, non-finite values, and inconsistent ranges make the report non-comparable.

This validation protects the comparison display from malformed persisted or imported evidence. It does not authenticate the physical machine, prove that a report was generated by an unmodified application, evaluate response quality, or establish model compatibility.


## 19. Privacy-safe benchmark environment context

New local benchmark reports capture a coarse environment snapshot: operating-system name/version, CPU architecture and reported brand, logical processor count, physical-core count when available, and installed system memory. Missing operating-system, CPU, processor-count, or memory values remain unavailable; they are never replaced with fabricated zeroes. The snapshot deliberately excludes hostnames, usernames, device/serial identifiers, filesystem paths, prompts, generated answers, raw samples, and process identifiers.

Environment context is stored only in the private local benchmark-history database and is included only when the user explicitly exports benchmark history. It is descriptive context, not a unique device identity, hardware certification, or proof that two runs used identical GPU/runtime conditions. Historical reports created before this schema change remain readable and show environment details as unavailable.


## 20. Configured CPU-thread comparability (2026-12-08)

Each new benchmark report records the configured llama.cpp CPU-thread setting. Positive values identify an explicit configured thread count; `0` identifies the runtime automatic/default setting; `null` is reserved for legacy reports where the setting was not captured. This is configuration metadata, not proof of the number of threads actually scheduled by the operating system. Reports are not directly comparable when configured settings differ or either report has a legacy `null` value. The setting is stored locally and included only in the user's explicit aggregate-history export. Existing history is migrated transactionally without inferring settings for old reports.


## 21. Same-machine comparison gate

Benchmark history comparisons require both reports to contain matching environment context: operating-system name and version, CPU architecture and reported CPU brand, logical processor count, physical-core count when available, and installed memory. Required OS/CPU/logical-processor/memory values must be present in both reports; unavailable required values disable direct comparison rather than being guessed. A difference in any recorded field disables direct comparison, even when model fingerprint and runtime settings match. This prevents a faster or slower result from being attributed to a model/runtime change when the reported machine context changed. The check remains descriptive: it cannot detect every firmware, power-plan, thermal, background-load, GPU, driver, or runtime-binary difference and does not authenticate the report or prove identical physical hardware.


## 22. Cross-model performance comparison (2026-12-09)

The Saved benchmark history view can compare two different model files when both reports have distinct, valid model SHA-256 fingerprints and fully completed runs. The reports must also match on the verified llama-server executable fingerprint, complete reported OS/CPU/processor/RAM context, context length, configured CPU-thread setting, suite version, and warm-up/measured repetition counts. Each compared case must contain the full configured measured sample count in both reports.

The view displays model fingerprint prefixes and file sizes, then compares median generation duration, first-content latency, end-to-end output-token rate, and peak sampled resident memory where both reports have valid observations. It does not rank all installed models, infer a best model, score answer quality, test whether either model fits in memory, or change the active model. A faster model may produce worse answers; these measurements do not evaluate quality. Reports remain local and are exported only through the user's explicit history export action.

Reported machine metadata is not a unique device identity and cannot prove identical physical hardware or conditions. GPU placement, drivers, thermal/power state, background load, and runtime-linked libraries are not fully captured. Treat results as local evidence for the reported setup, not a universal recommendation.


## GPU evidence captured by local benchmark runs

Benchmark reports retain the OS-reported display-adapter inventory alongside CPU and memory context. On Windows this includes adapter name, vendor/device IDs, dedicated-memory figures, software-adapter status, and available local/non-local memory-budget observations exposed by DXGI. These are inventory and point-in-time OS budget observations only; they do not prove that llama.cpp uses the adapter, that reported budget is free VRAM, or that a model fits. Platforms without supported adapter enumeration record the unsupported/unavailable state rather than synthesising an adapter. Direct comparisons require a complete detected GPU inventory with matching adapter identities; volatile memory-budget values are displayed but are not identity keys. Older reports without GPU evidence remain readable but are not eligible for direct comparison.


## 23. Comparison selector eligibility (2026-12-09)

The per-report comparison selector is available only for a fully completed report with a verified model-file fingerprint. Its baseline list includes only other fully completed reports with verified model fingerprints. Cancelled and failed reports remain in local history for transparency and troubleshooting, but their partial measurements are not offered as comparison baselines. All existing runtime, machine, GPU, configuration, and metric-evidence gates still apply after a baseline is selected.



## 24. Verified runtime identity in comparison choices (2026-12-09)

A report is offered in the comparison selector only when it is completed and has valid lowercase 64-character SHA-256 fingerprints for both the model file and the llama-server executable. Baseline choices must share the current report's runtime executable fingerprint. Legacy reports missing runtime identity remain visible and exportable but are not presented as selectable baselines. This selector filter is an early usability check only; the full comparison validator still checks machine, GPU inventory, context, CPU threads, suite/repetition settings, and metric evidence before displaying any comparison.


## 12. Implementation boundary update — 2026-12-09

The implemented comparison path now includes both repeated-run same-model comparisons and pairwise cross-model comparisons. Eligibility requires complete reports, verified model and llama-server fingerprints, matching reported machine context and GPU inventory, and matching suite/context/thread/repetition settings. Completed reports must contain all six supported case summaries and complete configured samples. Reports expose separate resident- and virtual-memory observations, and comparison summaries remain metric-specific rather than producing a blended score.

The local history is bounded to 30 aggregate reports and supports explicit versioned JSON export/import. Export and import remain local user actions; no report is uploaded. Imported data is treated as untrusted and validated before it is stored or compared.

Windows GPU inventory is currently required for direct comparisons because equivalent reliable adapter enumeration is not implemented on Linux/macOS. Those reports remain readable, but their GPU status is unsupported and they are not directly comparable under the current strict gate.

None of these code milestones substitutes for physical-device benchmarking, native-speaker Urdu evaluation, human answer-quality scoring, or model-fit validation.


## 13. Numeric evidence interoperability boundary — 2026-12-10

Benchmark summary measurements are exchanged between the Rust core, versioned JSON files, and the TypeScript UI. To prevent JSON numbers from being rounded when JavaScript reads them, every summary minimum, median, maximum, and peak resident/virtual-memory observation must be a non-negative safe integer no greater than 9,007,199,254,740,991 (2^53−1).

The Rust save and import paths enforce this limit before writing. History reads also reject an out-of-range summary without deleting or rewriting the stored record. This preserves the distinction between invalid evidence and damaged history: the app reports the record as unreadable and leaves the original bytes available for recovery. Values at the exact safe-integer boundary remain valid.

This is a serialization/interoperability constraint, not a measurement cap or a change to the benchmark's runtime sampling. No prompts, generated answers, raw samples, or new machine identifiers are added to history.


## 14. Saved-history read validation — 2026-12-10

Local SQLite history is not assumed trustworthy merely because it was previously written by the application. Every non-empty saved evidence set is revalidated on read with the same evidence rules used by report saving and JSON import. This includes supported case identities and uniqueness, metric sample counts and ordered ranges, safe-integer bounds, status/completed-run consistency, and all-six-case coverage for completed reports. Stored run metadata, fingerprints, context bounds, and optional hardware metadata are also checked before an entry is returned for display or export.

A rejected row is reported as unreadable and is not silently deleted or rewritten. This keeps recovery possible and prevents malformed local data from being presented as valid evidence. Older summary-less history entries remain visible for reference, but contain no case evidence and therefore cannot qualify for comparisons. They are not upgraded or assigned invented measurements.

This read-time validation is defense in depth for local persistence; it does not add telemetry, change benchmark sampling, or upload history.


## 15. Summary-less legacy history interchange — 2026-12-10

Older saved history rows may contain valid run metadata but no case summaries. These rows remain visible and may be exported and imported through the versioned local JSON format without inventing measurements. Import still validates report metadata and hardware context; if a report contains any summaries, the complete current evidence validator applies. A summary-less row is reference-only and is excluded from comparison selection even if its status is completed and its model/runtime fingerprints are present. Re-export and repeated import preserve the empty evidence set and skip duplicates.


## 19. Baseline selector eligibility (2026-12-10)

The history baseline selector calls the same same-model or cross-model comparison validator used to render the result. It offers only report pairs that pass the full comparison gate: verified model and runtime fingerprints, completed six-case evidence, matching reported machine and GPU inventory, context length, configured CPU threads, and repetition settings. Incompatible reports remain visible in history and can still be exported or deleted; they are simply not presented as selectable baselines. This is a UI eligibility rule, not a new hardware identity guarantee.


## 20. Baseline exclusion explanations (2026-12-10)

The saved-history comparison selector explains when the selected report itself lacks complete six-case evidence and groups the reasons other saved reports are excluded. Exclusion counts use the authoritative same-model/cross-model comparison validator after basic completion, evidence, and fingerprint checks. Reports remain preserved in history and are not modified; these explanations do not relax comparison requirements or claim that an excluded report is defective.


## 21. Comparison selection reconciliation (2026-12-10)

A selected baseline is retained only while both reports remain in saved history and the authoritative comparison validator still accepts the pair. Refresh and import reconcile selections against the newly loaded records; deleting either report or changing evidence/identity so the pair is no longer comparable clears the stale selection. Clearing history removes every selection. This is UI-state cleanup only and does not modify saved reports or loosen comparison gates.


## 22. JavaScript-safe benchmark timestamps

Benchmark report start/end timestamps and export timestamps must not exceed JavaScript's maximum safe integer (`2^53 - 1`). Enforce this at report save, history read, and JSON import boundaries so desktop UI date formatting and ordering never silently round imported or damaged values. Reject out-of-range data without deleting or partially importing history.


## 23. JavaScript Date-range benchmark timestamps (2026-12-10)

JavaScript-safe integers can still exceed the built-in Date range after conversion from Unix seconds to milliseconds. Report start/end timestamps and imported export timestamps are therefore capped at 8,640,000,000,000 seconds (the inclusive Date range boundary). Save, persisted-history read, and JSON import reject values outside this range; valid boundary values remain accepted. This protects date display as well as numeric precision and ordering. Invalid persisted rows are reported without deletion, and invalid imports do not partially modify history.
