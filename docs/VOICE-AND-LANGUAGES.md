# midSunday — Voice and Language Requirements

**Status (2026-11-30):** Push-to-Talk capture, local Whisper transcription, editable transcript review, and hands-free Voice Conversation capture/orchestration with local system-voice playback are implemented in the prototype. Awareness has an independent native VAD capture session with explicit start/stop controls on both Home and Settings; it detects speech activity locally but does not transcribe, retain recordings, or create memories. All three modes are independently permission-gated and native startup is serialized to prevent simultaneous microphone sessions. Physical-device permission/device tests, interruption and sustained-session validation, and English/Pakistani Urdu quality benchmarks remain outstanding.

## Language priorities
1. English.
2. Urdu, including Pakistani Urdu vocabulary and pronunciation.
3. Roman Urdu.
4. Urdu-English code-switching within a sentence.
5. Additional languages based on demand and validated assets.

## Speech recognition (STT)
Evaluate candidates using real-world samples and consented test data. Test:
- Pakistani Urdu accents and regional variation.
- Urdu script transcription.
- Roman Urdu output where practical.
- Mixed Urdu-English sentences and technical vocabulary.
- English accents common among intended users.
- Quiet and noisy environments, different microphones, and low-volume speech.

Do not claim Urdu support based only on a model's language list. Record word error rate or another suitable quality measure, test-set composition, latency, memory, and failure cases.

## Speech synthesis (TTS)
Evaluate:
- Naturalness and intelligibility in English and Urdu.
- Pakistani Urdu pronunciation and common names.
- Urdu script handling and code-switching.
- Voice quality at different speeds.
- CPU use, memory, startup time, and offline operation.
- Voice-specific commercial redistribution terms and attribution.

A TTS runtime licence does not automatically grant rights to redistribute every voice model.

## Interaction requirements
- Awareness, Voice Conversation, and Push-to-Talk are independent, optional modes; users may enable any combination or none.
- The master microphone privacy gate defaults off and is enforced in the native capture manager, not only in the interface.
- Awareness, Voice Conversation, and Push-to-Talk preferences are independently enforced by the native manager. The current capture start command is specifically Push-to-Talk and rejects requests unless both the master gate and Push-to-Talk preference are enabled.
- Closing the gate immediately drops active capture and completed in-memory audio; capture requests fail while it is off.
- The app starts with the master gate and every individual mode locked. Saved mode permissions are synchronized with the native manager first, then the master gate; UI controls remain unavailable if synchronization fails.
- Awareness has a dedicated native CPAL/VAD session. It starts only after an explicit Home or Settings action and only when the master privacy gate and Awareness permission are both enabled. The UI shows live speech-start/end counts and an immediate stop control; no transcript, recording, or memory is produced.
- Native startup for Awareness, Voice Conversation, and Push-to-Talk is serialized by a shared coordinator. Each start command checks the other active capture modes and rejects conflicts with a clear explanation.
- Show a clear microphone-active indicator before any future capture mode begins.
- Obtain operating-system microphone permission only as a consequence of an explicit user action that starts capture.
- Allow users to stop playback and interrupt speech.
- Provide editable transcripts before sending where practical.
- No audio may be sent to a remote service without explicit disclosure and consent.

## Candidate engines
Vosk, whisper.cpp, Piper, and Kokoro remain general speech-stack research candidates. Exact releases, runtimes, models, and voices require review before adoption.

### Urdu TTS candidate review (2026-11-29)

No Urdu TTS model is approved as the production/default engine yet. The current shortlist is:

| Candidate | Strength | Important limitation | Decision |
|---|---|---|---|
| Kani-TTS-400M-UR | Urdu-focused, approximately 400M parameters, Apache-2.0 model card | BF16 checkpoint; runtime memory, Urdu-script behaviour, pronunciation, speed, and complete training-data rights are not independently verified | **Lead evaluation candidate** |
| Smol Urdu TTS V1 | Approximately 135M parameters, Apache-2.0 model card | Explicitly experimental; quality and runtime performance need testing | Low-memory research alternative |
| tiny-urdu-tts 4.5M | Approximately 21 MB ONNX model; CPU/browser inference; Apache-2.0 model card | Roman Urdu only, one male voice, slightly robotic/mispronunciations; dataset provenance and commercial rights need review | Optional Roman Urdu experiment, not the Urdu-script default |
| Orpheus Urdu | Urdu fine-tune based on the 3B Orpheus family | Large resource footprint; experimental fine-tune and full asset chain need review | Not selected for the 4 GB baseline |

**Current engineering decision:** evaluate Kani-TTS-400M-UR first for Urdu-script output, while retaining Smol Urdu TTS as a smaller experimental comparison. Do not bundle or download either model automatically. The tiny Roman Urdu model may be tested separately, but it does not satisfy Urdu-script support. This is a test priority, not a claim that Kani is already the best-quality or production-ready voice.

Before approval, compare identical consent-cleared Pakistani Urdu test sentences (including names, numbers, English loanwords, and code-switching) across intelligibility, native-listener naturalness, pronunciation, CPU latency, peak RAM, cold-start time, and offline operation. Verify the base-model, fine-tune, dataset, tokenizer, vocoder/codec, runtime, and voice licences as a complete chain. Model-card licence labels alone are insufficient for commercial redistribution.

## Test governance
Maintain a small, representative, permissioned evaluation set. Avoid retaining personal recordings unnecessarily. Document consent, anonymisation, storage, and deletion. Never use private user audio as a training dataset without separate informed permission.

## Release labels
Use precise labels such as "English offline speech recognition tested" or "Urdu transcription experimental". Do not use a broad "multilingual voice" claim unless each advertised language has passed defined quality and hardware tests.

## Open questions
- What quality threshold is acceptable for Pakistani Urdu STT and TTS?
- Should speech output support Urdu script and Roman Urdu independently?
- Which voices have clear commercial redistribution rights?
- What is the best UX for correcting mixed-language transcripts?

## 2026-11-29 — Speech adapter foundation

The Rust backend now contains an engine-independent speech contract in `prototype/desktop-shell/src-tauri/src/speech.rs`. It defines:

- A bounded mono/stereo Float32 audio boundary with sample-rate, sample-value, and maximum-duration validation.
- Optional BCP-47 language hints, including tags such as `en` and `ur-PK`.
- Separate `SpeechToText` and `TextToSpeech` adapter traits with explicit availability/error states.
- Bounded synthesis requests and typed output audio.
- A push-to-talk domain state machine covering permission-required, listening, processing, cancellation, and failure states.

This is deliberately **not** a microphone implementation, OS permission prompt, audio playback feature, or speech engine. No new crate, model, voice, network endpoint, or audio persistence has been added. The contract is designed to keep those later adapters replaceable and to make untrusted/oversized audio fail validation before reaching an engine.

The current push-to-talk state machine represents application state only; platform permission checks and device capture must be implemented separately for Windows, Linux, and macOS. CI unit tests do not prove microphone operation or acoustic quality on physical hardware.


## 2026-11-29 — Native audio-device discovery foundation

The desktop backend now uses CPAL 0.18.2 to enumerate available input devices on Windows (WASAPI), Linux (ALSA), and macOS (CoreAudio). The Tauri command returns a device's stable backend identifier, display name, and whether it is the current default input device. Device enumeration runs on a blocking worker so it does not stall the UI thread.

This step **does not open an input stream, request microphone permission, or capture audio**. It does not store device names or identifiers. No recording UI is connected yet. Linux CI installs the ALSA development headers required to compile CPAL.

The next implementation step is a bounded native push-to-talk capture session with explicit OS permission handling, a visible active state, device selection, cancellation, and an in-memory-only sample buffer. macOS usage descriptions and entitlements, Windows privacy settings, and Linux audio-service behaviour must be validated before claiming microphone support. Hosted CI can prove compilation and unit tests only; it cannot prove physical microphone access.

## 2026-11-29 — Bounded push-to-talk buffer foundation

The speech module now includes an in-memory capture buffer contract for a future native microphone stream:

- Hard maximum push-to-talk duration of 15 seconds.
- Input format restricted to at most 48 kHz, mono or stereo Float32.
- Complete channel-frame validation, finite/range-checked samples, and strict capacity checks.
- Oversized chunks are rejected whole; callers must stop capture rather than silently truncate.
- Explicit finish transfers the transient buffer to the speech adapter boundary; discard drops it without returning audio data.
- Unit tests cover duration/rate limits, channel alignment, invalid samples, bounded completion, and discard.

This is still a **buffering foundation, not microphone capture**. It does not open CPAL streams, request OS permissions, or expose a recording control in the UI. The next step is to connect this bounded buffer to a short-lived native input stream and verify platform-specific permission behaviour. No audio is saved by this implementation.


## 2026-11-29 — Native push-to-talk capture

The desktop backend now opens a CPAL input stream only after the explicit start_audio_capture command. It supports the selected stable device ID or the system default input device, using the device's default F32, I16, or U16 format when it is 8–48 kHz and mono/stereo.

- Capture has a hard maximum of 15 seconds and stops automatically at the selected duration.
- The user can stop early or cancel; cancellation discards the active and completed samples.
- Samples are converted to bounded Float32 and remain in process memory only.
- Completed audio is available only to native Rust speech code, never returned as sample arrays to frontend JavaScript, and is automatically discarded after 60 seconds if not consumed.
- Tauri exposes status metadata only; it does not expose raw audio, write recordings, or send audio to a network service.
- macOS app bundles now include NSMicrophoneUsageDescription. On Windows and Linux, opening the stream delegates access checks to the platform audio backend and OS privacy controls.

This milestone is a native capture backend, not yet a complete user-facing voice feature. A visible microphone control and live status indicator still need to be connected in the frontend. Hosted CI cannot grant or verify physical microphone permission; test Windows privacy settings, macOS first-run consent, and Linux ALSA/PipeWire/PulseAudio access on real devices before claiming production-ready microphone support. The first implementation intentionally supports a conservative set of common sample formats and default device formats; unsupported formats return a clear error instead of silently changing audio.


## Backend-enforced microphone privacy gate (2026-11-29)

- The native AudioCaptureManager starts with its privacy gate closed because the native state defaults to false.
- start_audio_capture rejects requests before device access unless the backend gate has been explicitly enabled.
- set_microphone_privacy_enabled(false) stops and drops an active stream and clears completed in-memory audio.
- The native manager rechecks the gate while holding its state lock through stream startup, preventing a concurrent privacy-off request from being overtaken by a late stream installation.
- Completed samples cannot be consumed by native speech code while the gate is closed.
- The frontend synchronizes the locally saved preference with the native manager at startup and keeps controls unavailable until synchronization succeeds.
- Automated tests cover the default-closed state, rejection before device access, enable-without-start behavior, and repeated privacy-off behavior.

Hosted CI cannot validate real microphone permission prompts or physical device behavior; Windows, macOS, and Linux hardware checks remain required.


## 2026-11-29 — Native per-mode permission enforcement

The native capture manager now maintains independent Awareness, Voice Conversation, and Push-to-Talk permission flags, all defaulting to off. The frontend synchronizes saved mode choices before opening the master gate on launch. Each mode change is acknowledged by the native command before the UI saves the updated preference. The current native capture-start command is Push-to-Talk-specific and rejects capture unless both the master privacy gate and Push-to-Talk permission are enabled. Disabling Push-to-Talk destroys its active/completed in-memory capture. Awareness and Voice Conversation remain preferences only; their actual capture/session implementations are not connected.


## 2026-11-29 — Local Whisper STT adapter (Milestone #392)

The native backend now integrates `whisper-rs` (Rust bindings to whisper.cpp) for offline speech recognition. The GPU acceleration features are not enabled by default; the initial path is CPU-first. The transcription command accepts an explicit local model path and never fetches model weights. It consumes completed Push-to-Talk audio inside Rust, downmixes stereo to mono, resamples to 16 kHz, supports language hints such as `ur-PK` (normalized to `ur`), and uses automatic language detection when no hint is provided.

The model file must already exist locally and pass basic regular-file/size checks. No model is bundled or downloaded. Captured samples are consumed in memory, are not sent to the frontend, and are not persisted. Disabling microphone privacy or Push-to-Talk sets the native abort token for an in-flight inference. Capture is user-selectable at 15, 30, 60, 90, or 120 seconds (60 seconds by default). The native manager enforces a 120-second maximum and a 64 MiB raw Float32 buffer ceiling. Whisper processes the completed recording in 20-second windows with a 1-second overlap; adjacent transcript windows are stitched to reduce repeated boundary words. This remains post-capture transcription, not live streaming transcription.

The adapter is not yet exposed through a finished user-facing microphone workflow. Model selection, explicit model acquisition, user-visible transcription controls, longer safe chunked sessions, Urdu accuracy testing, and hardware benchmarking remain pending. Hosted CI only verifies compilation and unit tests; physical microphone, language-quality, CPU, RAM and latency tests are still required.


## 2026-11-29 — Speech Model Manager implementation

A separate Settings → Speech Model Manager now manages Whisper speech assets; it does not reuse the GGUF LLM library. The first catalogue offers multilingual Tiny, Base and Small files from `ggerganov/whisper.cpp`, pinned to revision `fb5ed9369c26eaf08392504d8446da431e0fffb9`. The upstream repository identifies these converted Whisper files as MIT licensed and publishes per-file SHA-256 values. The manager asks for explicit confirmation before any download, displays progress, supports cancellation and manual retry, verifies exact size and SHA-256 before atomic installation, and discards incomplete or mismatched files. It can also copy a user-supplied `.bin`/`.ggml` file into the chosen local storage folder, fingerprint it, list installed models, set a default model, verify, and delete managed files after confirmation. Imported files are not guaranteed compatible until Whisper attempts to load them.

The selected model path is now resolved by the native transcription command from the local catalogue. The model manager itself never activates the microphone, enables a voice mode, or sends audio/transcripts to a remote service. No model downloads on startup. Hardware guidance is currently a conservative advisory based on detected total RAM only; it is not a measured performance guarantee. Free-space preflight, resume, actual download fault-injection tests, real hardware/Urdu benchmarks, and the complete user-facing Push-to-Talk transcription interface remain future work.


## 2026-11-29 — User-facing Push-to-Talk transcription workflow

The chat workspace now connects the native capture and Whisper components. A user must explicitly press **Start speaking**; the UI then shows a live microphone indicator and offers a selected input device or system default. Device enumeration is separate and does not open the microphone. The native manager still enforces both the master privacy gate and the Push-to-Talk permission.

Users can stop or cancel capture, choose a 15, 30, 60, 90, or 120-second automatic-stop limit, see elapsed recording time, and choose automatic language detection, English, or Urdu. Completed audio is consumed by the local Whisper adapter using the installed model selected in Speech Model Manager. Audio remains in process memory and is not exposed to frontend JavaScript, saved, or uploaded. The returned transcript is editable. It is copied into the chat message draft only after the user explicitly chooses **Use in message draft**; it is never auto-sent.

This is a connected prototype workflow, not a claim of production-ready speech quality. The 15-second cap is temporary and must be replaced by bounded streaming/chunked capture. Urdu-script recognition, Roman Urdu handling, code-switching, device switching, physical OS permission prompts, cancellation races, and real hardware performance require testing. Awareness and hands-free Voice Conversation still have no active capture/session implementation.


## 2026-11-29 — Bounded longer Push-to-Talk capture

The first PTT recording ceiling is expanded from 15 seconds to user-selectable 15, 30, 60, 90, or 120 seconds (60 seconds by default). The native capture manager independently enforces the 120-second maximum. Capture samples are appended chunk-by-chunk from CPAL callbacks into a bounded in-memory buffer, with checked capacity arithmetic, a 64 MiB raw Float32 ceiling, and fallible allocation reservation. Existing explicit stop/cancel, privacy-off and PTT-disable destruction, and 60-second expiry of unconsumed audio remain in place. The UI displays elapsed recording time and the selected limit.

The complete bounded recording is still passed to Whisper after capture ends; this is not real-time streaming transcription. A non-blocking bounded audio queue, chunked Whisper inference with overlap and transcript stitching, and physical-device memory/latency tests remain outstanding. CI compilation does not validate microphone timing or acoustic quality.


## 2026-11-29 — Chunked local Whisper inference

Completed recordings are now converted to mono 16 kHz and passed to Whisper in bounded 20-second windows with a 1-second overlap. Each window is processed sequentially; transcript stitching removes a matching suffix/prefix overlap of up to 16 words while retaining the original text and punctuation. Cancellation and the 64 KiB transcript-output ceiling are checked between windows and during each Whisper inference. This reduces the peak audio working set used by an individual Whisper inference call and avoids asking Whisper to decode a single two-minute input at once.

This remains post-capture processing: the microphone still records into the bounded in-memory capture buffer until the user stops or the selected PTT duration expires. It is not live transcription, and overlap stitching is a practical heuristic that needs evaluation with real English and Pakistani Urdu recordings. The non-blocking audio callback queue, physical-device memory/latency tests, and Urdu transcript-quality evaluation remain outstanding.


## 2026-11-29 — Bounded non-blocking microphone queue

The explicit Push-to-Talk capture callback now hands audio to a dedicated local consumer thread through a bounded queue. Eight reusable Float32 blocks are preallocated before microphone startup; each block has capacity for up to 16,384 samples. The CPAL callback uses only non-blocking `try_recv`/`try_send` operations, performs supported sample-format conversion into a reused block, and never takes the growing capture-buffer mutex. A full queue, missing reusable block, or oversized device callback is treated as a capture overflow rather than blocking the real-time callback or silently presenting a complete transcript.

The consumer thread alone appends blocks to the preallocated, duration-limited in-memory capture buffer. Normal stop/automatic completion closes the stream and joins the consumer so queued audio is drained before the recording is finalised. Privacy-off, Push-to-Talk disable, and explicit cancel mark the pipeline for discard and destroy the active capture rather than making it available to transcription. Queue capacity and callback-block size are fixed defensive limits; actual device callback sizes, overflow behaviour, scheduling latency, and memory use still require physical tests on Windows, Linux, and macOS. This queue is for Push-to-Talk only; it does not enable Awareness or hands-free Voice Conversation.


## 2026-11-29 — Microphone queue failure and retry feedback

Queue saturation, microphone stream errors, and consumer-worker failures now produce an explicit failed capture status instead of silently returning to an idle state. The PTT workspace explains when a recording has been discarded, why it could not be completed, and what the user can try next (shorter capture, reconnect/reselect the microphone). During capture, a queue-overload or stream-error warning is surfaced while Stop/Cancel remain available. Failed or partial audio is never offered for transcription.


## 2026-11-29 — Speech-model use protection

The Speech Model Manager now issues an in-memory RAII usage lease for the selected Whisper model before verifying and starting transcription. The native transcription command holds that lease until inference finishes or returns an error. Removing a model that has an active lease is rejected with a clear explanation; the model becomes removable again after the lease is released. The usage count is not persisted because active inference does not survive an application restart. This protects the model file from deletion through midSunday while it is in use; it does not prevent a user or another process from modifying the file outside the app.


Run #407 exposed a test expectation error in the model-lease failure path: a model whose integrity check fails is still eligible for removal once its temporary lease has been released. The corrected test now verifies that a failed verification releases the lease and that the damaged model can then be safely removed.

## Resumable speech-model downloads

The Speech Model Manager stores an incomplete model download in a private partial file in the selected model folder. Cancelling or losing the connection preserves the downloaded prefix. Retry re-hashes that prefix and uses an HTTP Range request when the pinned upstream server supports it; the response's byte-range start and total are checked before any append. If the server returns a full response instead, the partial is truncated and the transfer restarts safely. The final full file must match the catalogue size and SHA-256 before installation. A partial file is never listed as an installed model or made available to transcription.

This is best-effort resume: an upstream server or intermediary that does not honour Range causes a safe restart from zero. Real network interruption/retry behaviour still needs physical validation.


## Voice Activity Detection foundation — Run #411

The Rust core now includes a standalone energy-based VAD primitive for a future hands-free Voice Conversation pipeline. Its default frame size is 20 ms at 16 kHz, with separate RMS thresholds for speech start and stop, a configurable consecutive-frame requirement, and a trailing-silence hangover. It validates normalized Float32 samples and fixed frame lengths, emits speech-start/end edge events, and retains no audio data.

This primitive is not connected to CPAL or Whisper yet. It does not activate the microphone, perform streaming transcription, or produce spoken replies. The initial fixed RMS thresholds can be affected by microphone gain and background noise; real English, Pakistani Urdu, and Urdu-English samples must be used to tune sensitivity and false-trigger behaviour before treating it as production-ready.


## 2026-11-30 — Voice Conversation speech-turn segmentation foundation

A separate native segmenter now consumes fixed-duration PCM frames alongside the VAD primitive. It keeps a short, bounded pre-roll to preserve word beginnings while speech is confirmed, then accumulates only the current speech turn. Once the configured trailing-silence window is reached, it emits a bounded segment for a future local STT adapter. Each segment has a configurable hard maximum of up to 60 seconds; overlong turns are discarded and the detector resets. Frame validation, checked capacity arithmetic, fallible buffer reservations, and deterministic tests cover the segmentation boundary.

This module is not connected to a microphone or transcription engine yet. It does not retain audio between sessions, write audio to disk, send audio over the network, or enable Awareness. The next integration must create a separate, explicitly started Voice Conversation stream guarded by both the master microphone privacy gate and the Voice Conversation mode preference. Push-to-Talk's 15–120-second recording workflow remains independent and unchanged.


## Voice Conversation session lifecycle foundation — 2026-11-30

A dedicated state machine now describes the future hands-free session separately from Push-to-Talk. It has explicit Starting, Listening, Processing, Responding, Failed and Idle states, rejects out-of-order events, permits retry after failure, and returns to Idle when either the master microphone privacy gate or Voice Conversation preference closes. Audio may be accepted only in the Listening state.

This is not microphone integration yet: it does not open CPAL, call the VAD/segmenter, run Whisper, generate replies, or play TTS. The native capture owner must perform the actual teardown before acknowledging stop or privacy shutdown. Physical permission and device tests remain required.


## Voice Conversation audio framing and format conversion

A separate bounded framer converts mono or stereo Float32 microphone blocks from supported 8–48 kHz formats into mono 16 kHz, 20 ms PCM frames for the VAD and segmenter. Stereo is downmixed; other sample rates are linearly resampled with interpolation state preserved between callback blocks. Only the current partial 20 ms frame is retained. Invalid formats, oversized blocks, malformed interleaving, NaN/infinite values and out-of-range samples are rejected.

The framer is not yet connected to CPAL or a live session. It does not activate the microphone or run transcription. Physical audio quality and timing still require validation.


## 2026-11-30 — Voice Conversation audio pipeline coordinator

A pure Rust coordinator now composes the 16 kHz/20 ms audio framer, VAD speech-turn segmenter, and Voice Conversation lifecycle. It accepts audio only in the Listening state, emits bounded completed turns and moves to Processing, then can return to Listening after a response cycle. Stop or either privacy/mode gate closing resets the framer and segmenter and discards partial audio. This coordinator is not yet connected to CPAL, the frontend, Whisper, or TTS; it does not persist or transmit audio. Physical microphone and end-to-end speech tests remain outstanding.


## 2026-11-30 — Bounded Voice Conversation processing worker

A dedicated native worker now owns the Voice Conversation framing/VAD/segmentation pipeline off the caller thread. Its command and event queues have fixed capacities; audio blocks are size-checked and submitted without waiting. Once a speech segment is emitted, already-queued audio is discarded until the response cycle returns the session to Listening. Queue overload, event-queue overload, and pipeline errors stop/reset the worker rather than silently continuing with incomplete audio. The worker is a processing boundary only: it is not wired to CPAL or the UI, and its copying submit method must not be called directly from a real-time microphone callback. A future CPAL owner needs preallocated reusable blocks and native gate/stream teardown integration.


## 2026-11-30 — Voice Conversation local Whisper segment integration

Completed Voice Conversation speech segments now pass to the existing local Whisper adapter. Starting a session requires an installed selected speech model; the model manager's RAII lease protects that file throughout inference. The capture bridge converts the segment into validated 16 kHz mono Float32 audio, accepts an optional language hint (for example ur-PK), and invokes the existing CPU-first Whisper path. When a segment is complete, the CPAL microphone stream is released before inference begins. The session stop/privacy cancellation token is passed to Whisper. The native status command exposes transcription progress, the resulting text, or an error.

This is a one-segment foundation, not a finished hands-free conversation. The microphone stays closed after the segment; frontend transcript review/edit UI, local AI response generation, TTS, interruption, and safe return to listening remain unimplemented. No audio or transcript is written to disk, and there is no cloud fallback. Urdu support at the engine interface does not establish Pakistani Urdu accuracy; native-speaker evaluation and real-device performance testing remain required.


## 2026-11-30 — Local system-voice speech output foundation

Assistant messages now expose an explicit Speak action and Stop speaking control. The native adapter uses voices already installed on the host OS: Windows System.Speech, macOS `say`, or Linux `espeak-ng` / `espeak`. Playback can be interrupted and status is polled by the desktop UI. Text is bounded and is not interpolated into a shell command. The active process is stopped when the final native manager owner is dropped during shutdown.

This is an offline system-voice bridge, not a bundled neural TTS model. Voice availability, language coverage, pronunciation and naturalness depend on the operating system and installed voices; Urdu quality is not guaranteed. No voice assets are downloaded, no cloud fallback is used, and replies are not spoken automatically. Neural TTS model selection, licensing review, voice/language selection, automatic Voice Conversation replies, microphone/TTS interruption coordination, and physical testing remain future work.


## 2026-11-30 — Voice Conversation automatic local reply cycle

Voice Conversation now advances through a hands-free turn: local Whisper transcription → existing local chat pipeline (including the selected personality and enabled memory/Awareness context) → local system-voice playback → microphone capture resumes for the next turn. This is activated only after the user explicitly starts Voice Conversation. The transcript remains visible in the UI and is not automatically saved as a personal memory.

The native capture manager permits a new microphone session only after the previous turn reaches a terminal state; it tears down and joins the prior capture worker before opening the next stream. The UI explicitly stops both capture and speech playback when the user stops the session. If the local model is unavailable, generation is cancelled, or speech output fails, automatic continuation pauses rather than silently switching to a cloud service.

The system-voice bridge still depends on voices installed by the operating system. It is not the planned neural TTS model, and Urdu pronunciation/voice availability is not guaranteed. Physical microphone, interruption, OS-permission and voice-quality tests are still required on Windows, Linux and macOS.

## 2026-11-30 — Voice Conversation privacy interruption and shutdown safety

Disabling Voice Conversation or closing the master microphone privacy gate now interrupts an active hands-free turn. The frontend invalidates microphone-start requests still in flight, cancels automatic local generation, stops speech playback, and requests capture shutdown. Native privacy and mode commands independently stop speech output as a second safety layer. A late microphone-start result is stopped rather than reviving a session after a privacy change.

The final native capture-manager owner also closes the CPAL stream and joins its bridge worker during application shutdown. Queue overflow, stream errors, worker failure and transcription cancellation continue to fail closed; incomplete audio is discarded. These code-level protections do not replace physical tests of OS permission revocation, device disconnect/reconnect, shutdown during transcription, or real audio behaviour on Windows, Linux and macOS.

## 2026-11-30 — Voice Conversation audio-device failure recovery

Voice Conversation now preserves a terminal failed state when the CPAL stream reports an error or the bounded callback queue overflows. The native status distinguishes stream/device failure, queue overload, and processing-worker failure, and confirms that the incomplete turn was discarded. The bridge releases the microphone stream and stops its worker before exposing the failure as terminal.

The desktop UI now clears its internal active-session/automatic-turn flags after a terminal capture or transcription failure. The user can refresh the microphone inventory, reselect a connected input (or system default), and explicitly start a fresh session. Device discovery does not open the microphone. A failed or incomplete turn is never automatically retried or sent to Whisper.

This is deterministic failure-path coverage, not a guarantee that every OS reports hot-unplug or permission revocation identically. Physical unplug/reconnect, permission revocation while listening, Bluetooth/headset switching, and queue stress still require real-device testing on Windows, Linux, and macOS.


The CPAL stream-error callback now retains a short diagnostic detail and includes it in the terminal Voice Conversation status. The detail is limited to 240 characters and control characters are removed before display. Recovery guidance also reminds users to check operating-system microphone permissions. Platform error text is diagnostic evidence, not a definitive permission classification: users must still refresh/reselect and explicitly restart. No automatic restart or incomplete-turn replay is performed.


### Run #434 failure and correction

The first diagnostics commit exposed two compile-time integration issues: CPAL 0.15 supplies a one-argument stream-error callback, and the status snapshot must use owned `String` values consistently across all status branches. Both are corrected. The callback's platform error text remains bounded and sanitized before presentation.


## 2026-11-30 — Awareness local voice-activity capture foundation

Awareness now has a separate native CPAL microphone session and an explicit Start/Stop control in Settings. Starting requires both the master microphone privacy gate and the independently enabled Awareness mode. The native manager stops capture when either gate is closed. The start command refuses to begin while Push-to-Talk or Voice Conversation is already reported active.

The first listening stage runs the existing energy-based VAD locally on transient 20 ms mono frames. It reports speech-start/end counts and current speech activity. Audio samples are discarded after each frame; no raw recording is retained, transcribed, written to disk, sent over a network, or automatically converted into memories. A stream failure becomes a visible terminal status and requires explicit restart.

This is an Awareness capture/VAD foundation only. It does not yet interpret speech, create awareness suggestions, or learn from ambient audio. VAD thresholds and false-positive/missed-speech behaviour require physical testing with background noise, English, Pakistani Urdu and code-switching. OS permission revocation, unplug/reconnect, Bluetooth switching and concurrent-mode race testing remain outstanding on Windows, Linux and macOS.
