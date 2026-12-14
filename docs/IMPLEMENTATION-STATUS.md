# midSunday — Implementation Status Audit

**Audit date:** 2026-12-14  
**Audited branch:** `main`  
**Latest verified workflow:** Run #1056 — Windows, Linux, macOS, and the repository history secret scan passed.

## Latest implementation: companion settings recovery

- #1056 restores the last confirmed companion-settings snapshot after a failed native write, discarding unsaved drafts instead of leaving them active. All four workflow checks passed.

## Previous implementation: coordinated companion selection persistence

- #1055 coordinates global and per-chat personality writes, attempts to roll back the global setting if the per-chat write fails, and reports when rollback fails. All four workflow checks passed.

## Previous implementation: startup conversation-personality reconciliation

- #1054 reconciles all saved conversation selections at startup, removes stale conversation IDs, and repairs invalid or unavailable personality IDs. All four workflow checks passed.

## Previous implementation: companion selection recovery

- #1053 corrects a JavaScript test syntax error in the #1052 regression tests. All four workflow checks passed, verifying the correction.

- #1051 validates persisted conversation personality IDs and safely falls back when a built-in ID is unknown or a custom profile no longer exists. Workflow #1051 passed all four checks.

## Previous implementation: companion selection persistence

- #1049 persists custom-character removal before updating per-conversation personality mappings. #1050 keeps in-memory selections aligned with local storage, aborts a conversation restore when the required native settings save fails, and surfaces mapping-cleanup failures. Workflow #1050 passed all four checks.

## Previous implementation: Roman Urdu greeting integration

- #1046 adds Roman Urdu built-in first-launch/daypart greetings, exposes Roman Urdu in the local Greetings Editor, and applies the saved explicit reply-language preference. #1046 exposed a TypeScript scope error in the affectionate title check; #1047 corrected it and passed all four checks, verifying the combined change.

## Previous implementation: local reply language and script preferences

- #1045 adds device-local Automatic, English, Urdu-script, and Roman Urdu defaults for generated replies, including Voice Conversation. Existing installations safely default to Automatic; Rust validates the supported values. All four checks passed.

## Previous implementation: personality-aware Pakistani conversation

- #1042 extends the local system prompt so the selected personality shapes everyday responses, including natural affectionate or familiar Roman Urdu where appropriate. Honesty, privacy, safety, and user boundaries remain higher priority than persona style. #1042 and #1043 exposed test and prompt-sanitisation issues; the corrected implementation passed all four checks in #1044.
- #1040 adds guidance for common Pakistani Roman Urdu spelling variation and natural Urdu-English code-switching without correcting informal spelling or forcing a script; verified by #1041. Prompt guidance does not prove Urdu speech-recognition or speech-synthesis quality; those require separate evaluation.

## Previous implementation: grouped Awareness identifier screening

- #1039 extends Urdu-aware privacy screening to catch long numeric identifiers split into whitespace-separated groups, including international phone-number formats. Regression tests cover Eastern Arabic-Indic digits and ensure ordinary spaced dates remain acceptable. Windows, Linux, macOS, and Gitleaks passed.

## Previous implementation: Urdu Awareness privacy screening

- #1037 expands Rust-side Awareness screening with Urdu sensitive-data markers and Arabic-Indic/Eastern Arabic-Indic numeric recognition. Its first CI run exposed incorrectly escaped Unicode character literals; #1038 corrected the literals and passed Windows, Linux, macOS, and Gitleaks.
- Screening is a conservative safeguard, not a guarantee that every sensitive detail will be detected. Automatic learning remains separate and disabled.

## Previous implementation: Awareness source review and companion identity

- #1036 adds source viewing from conversation-linked Learning activity entries using the existing read-only evidence viewer. Rust regression tests cover the observed/learned/excluded lifecycle and verify that clearing activity leaves suggestions, Awareness items, and conversations intact. Windows, Linux, macOS, and Gitleaks passed.

- #1035 adds source-linked, metadata-only Awareness learning activity for suggestion creation, approval, and rejection, plus independent list/clear controls. Clearing the log leaves suggestions, Awareness items, and conversations intact; the UI displays the latest 500 events. Windows, Linux, macOS, and Gitleaks passed.

- #1034 adds a configurable desktop-wide Awareness start/stop shortcut, preserves the native microphone privacy gates, and makes active microphone status explicit in Home and Settings. All four checks passed.
- #1032 adds the one-time first-launch greeting lifecycle for fresh local profiles, preserves returning/legacy installations, and removes greeting templates when a custom character is deleted. #1032 exposed a missing built-in fallback; #1033 adds the English/Urdu fallback and fails closed when conversation history cannot be read. Workflow #1033 passed Windows, Linux, macOS, and Gitleaks, verifying the combined change.
- #1031 adds the device-local Greetings Editor with English/Urdu templates for built-in and custom companions, five occasions, live text preview, save/reset controls, and Rust-side validation. Windows, Linux, macOS, and Gitleaks passed.
- #1029 adds the local text-only empty-conversation greeting using the saved nickname, local daypart, selected personality, system Urdu locale, and existing preferred-name consent toggle. It does not start a model or microphone. Verified by #1030 across all four checks.
- #1026 connects the configured nickname to both local generation prompt paths. #1026 and #1027 failed intermediate attempts; #1028 corrected the test and passed all four checks, verifying the nickname prompt integration.
- #1023 removes the separate Sleep/Wake state, handlers, and interface control. Awareness, Voice Conversation, and Push-to-Talk remain independently controlled; the master microphone privacy gate governs microphone access across modes. Windows, Linux, macOS, and Gitleaks passed.
- #1021 adds the device-local companion nickname editor, defaults the companion nickname to Sunday, preserves legacy settings compatibility, and validates nickname input. Windows, Linux, macOS, and Gitleaks passed.


## Previous implementation: shared file I/O, fingerprinting, and worker dispatch

- #1014 consolidates file discovery and preview, local benchmarking, local runtime lifecycle and generation, and Awareness analysis/suggestion storage through the shared blocking-worker helper. All four checks passed.
- #1018 reuses the bounded UTF-8 reader and atomic writer for the GGUF and speech-model catalogues, retaining their separate size limits, schema checks, validation, and error boundaries. All four checks passed.
- #1017 reuses the bounded UTF-8 reader and atomic writer for benchmark-history JSON import/export, retaining the 1 MiB cap and import validation. Windows, Linux, macOS, and Gitleaks passed.
- #1015 introduced the shared streaming SHA-256 reader for model, speech-model, and benchmark fingerprints but failed because the GGUF wrapper integration was incomplete. #1016 corrected the integration and passed Windows, Linux, macOS, and Gitleaks, verifying the combined fingerprinting change.
- #1011 consolidated native command work through the shared blocking-worker helper. Its first workflow exposed a System Monitor return-type mismatch; #1012 corrected the result adaptation and passed all four checks, verifying the combined implementation.
- #1013 moved remaining audio-device discovery, microphone starts, local transcription, file diagnostics, backup/restore, hardware detection, and local setup checks through the shared helper. All four checks passed.
- #987 verifies that replacing Info.plist, Contents/MacOS, and executable paths with symlinks to byte-identical targets is rejected.
- #988 verifies that replacing the bundle root and Contents directory with symlinks to separate, byte-identical fixtures is rejected. Its Windows, Linux, macOS, and Gitleaks checks all passed.
- #989 added a no-follow descriptor walk for canonical bundle-root ancestors; its macOS test initially failed because of a missing trait import. #990 corrected the import and passed all four checks.
- #991 binds GGUF header validation and SHA-256 calculation to one opened file descriptor, checks file metadata before and after hashing, and rejects detected changes during fingerprinting. Its Windows, Linux, macOS, and Gitleaks checks all passed.
- #992 moves local model registration, verification, and removal into Tauri blocking workers, preventing multi-gigabyte hashing and catalogue persistence from occupying async/UI execution threads. Windows, Linux, macOS, and Gitleaks all passed.
- #993 moves legacy local database backup creation and backup-file verification into Tauri blocking workers. Windows, Linux, macOS, and Gitleaks all passed.
- #994 moves conversation and saved-memory database operations through the shared Tauri blocking-worker helper, preserving serialized SQLite access while keeping the work off async/UI execution threads. Windows, Linux, macOS, and Gitleaks all passed.
- #995 moves Awareness history, suggestions, items, settings, user-profile operations, and conversation-analysis database reads/writes through blocking workers. Its first CI attempt exposed a redundant `Result` flattening in diagnostics health handling; #996 removes it and passes Windows, Linux, macOS, and Gitleaks.
- #997 moves benchmark-history database and import/export operations into blocking workers; all four CI checks passed.
- #998 moves live System Monitor sampling into the blocking-worker pool while preserving its shared sampler state; all four CI checks passed.
- #999 moves PC application discovery and selection verification into blocking workers while preserving catalogue identity checks and PC Control approval gates; all four CI checks passed.
- #1000 moves speech-model storage and selection, diagnostic report export, and managed runtime process-memory sampling into blocking workers; all four CI checks passed.
- #1001 serializes PC folder-scope registration with permission changes, shares the session-only folder registry safely across worker clones, and adds permission-revocation race regressions; all four CI checks passed.
- #1002 moves Engine Settings and Companion Settings reads/saves to blocking workers and moves GGUF verification plus settings persistence during runtime startup into the existing worker; all four CI checks passed.
- Physical-device validation remains outstanding. Hosted CI does not establish behaviour on physical macOS installations.

**Documentation source of truth:** `CHANGELOG.md` records implemented changes and their regression coverage; this audit records the current implementation/readiness snapshot; `ROADMAP.md` records requirements, decisions, milestones, and future work. Keep batch entries concise, do not maintain cumulative workflow pass/fail totals, and do not update the Roadmap for routine implementation history.

This is a source-and-documentation audit, not a claim that the application has been installed or exercised on physical computers. GitHub Actions passing proves the configured builds and automated tests pass on hosted runners; it does not prove real hardware, microphones, installers, GPU drivers, or crash recovery work on user machines.

## PC Control action-gate serialization (2026-12-12)
## Latest verified macOS bundle fingerprint work

- Through workflow #960, the verified macOS catalog hardening includes bundle-root, Contents, and Contents/MacOS directory identity; descriptor-anchored, bounded/nonblocking Info.plist and executable collection; and retained descriptor/metadata stability checks through the final combined fingerprint. Workflow #956 verified the stable Info.plist snapshot; workflow #960 verified retained executable descriptors and the post-enumeration mutation regression. Both passed Windows, Linux, macOS, and Gitleaks.
- Workflow #942 verified the corrected equal-size atomic executable-replacement regression; #943 verified bundle-root identity; #946 verified shared bundle-root identity binding; #949 verified shared Contents descriptor anchoring; #950 and #951 verified Contents and Contents/MacOS directory identity; #953 verified directory snapshot stability; #955 verified Info.plist snapshot stability; #956 extended that stability through executable enumeration; and #960 extended it to retained executable descriptors. Each listed workflow passed all four checks.
- Intermediate failed attempts #944 and #945 were corrected by #946; #947 and #948 by #949; #952 by #953; #954 by #955; and #959 by #960. These failed runs are not counted as passed.

A shared native action gate serializes settings saves, PC-action preparation, and final approved execution, preventing a request prepared with stale permissions from being inserted after a permission-change invalidation. The gate fails closed if its mutex is poisoned. Workflow #927 passed Windows, Linux, macOS, and Gitleaks.

## PC Control website-host validation hardening (2026-12-12)

Website action validation now distinguishes canonical IPv4 addresses from malformed or browser-ambiguous numeric hosts. Numeric dotted hosts must parse as canonical four-part IPv4; shorthand, out-of-range, leading-zero, and numeric/hex-like final DNS labels are rejected to avoid browser reinterpretation. DNS and bracketed IPv6 validation remain in place, and ports remain bounded to valid nonzero 16-bit values. Regression coverage includes valid IPv4 and port boundaries plus malformed and legacy-numeric host forms. This validates the displayed destination syntax only; it does not claim to assess the safety or reputation of a destination website. Workflow #926 passed Windows, Linux, macOS, and Gitleaks.

## Native PC Control approval broker concurrency and failure handling (2026-12-11)

The native approval broker's mutex-serialized lifecycle now has concurrency regression coverage for simultaneous approval, token consumption, per-token cancellation, and global invalidation. Race tests assert only valid atomic outcomes and confirm no pending consent remains after invalidation/consumption races. A poisoned broker mutex is explicitly verified to fail closed across preparation, approval, consumption, cancellation, and invalidation. Workflow #924 passed Windows, Linux, macOS, and Gitleaks. These hosted tests do not replace physical-device validation of the surrounding OS actions or consent experience.

## PC-control approval lifecycle serialization (2026-12-11)

The desktop PC Control panel now synchronously claims a single operation slot before beginning folder registration, action preparation, approval execution, or cancellation. This closes the short interval before React's disabled/busy state renders, preventing rapid repeated events from issuing duplicate native lifecycle requests. The slot is released in every success and failure path. The native approval broker's one-use semantics, exact preview/result comparison, saved permissions, and separate explicit confirmation remain unchanged. Regression tests cover duplicate attempts and slot recovery after failure. Workflow #920 passed Windows, Linux, macOS, and Gitleaks.

## Selected-folder capability-bound discovery and preview (2026-12-11)

Filename discovery and text preview run through the in-memory directory capability retained by the active session folder scope. Discovery does not re-resolve the original selected path; child directories are opened relative to the pinned capability without following symlinks. Preview opens every path component without following symlinks, accepts only allow-listed text extensions, rejects invalid UTF-8 and binary control bytes, and limits each preview to 64 KiB. A separate process-session budget caps exposed preview text at 256 KiB and 128 requests across files and folder changes. The desktop UI binds asynchronous search and preview responses to the exact active folder-scope ID, discarding late responses from a folder that has since been replaced. Native preview paths now enforce the same four-directory-plus-file depth boundary as search. Preview requires its own default-off permission and a manual per-file action; sharing an excerpt into chat requires a separate user action and a second Send action.

Batch #912 prevents stale overlapping operating-system folder-picker registrations from publishing out-of-order folder scopes; workflow #912 passed Windows, Linux, macOS, and Gitleaks. Batches #894–#899 established the capability-bound, permission-serialized, bounded search/preview pipeline and stale-response protection; workflow #900 passed all four checks and restored/reconciled the full implementation audit. Batch #902 added native preview-path depth parity with search. Batches #903–#904 added strict selected-folder IPC result validation and aligned the public scan counter with its native 500-entry contract. Batch #907 added runtime validation for folder registration, application catalog, PC-control settings and action approval/execution responses; the implementation passed all four checks in workflow #908 after an unused-import correction. Batch #909 completed strict settings-save response equality checks and exact approval/cancellation acknowledgement validation; workflow #909 passed all four checks. Batch #910 invalidates the previous folder capability as soon as replacement begins and rechecks scope identity before sharing a preview into chat; workflow #910 passed Windows, Linux, macOS, and Gitleaks. Batch #911 binds each operating-system folder-picker invocation and its subsequent native registration to a request identity, so late completions from an older overlapping picker cannot replace the latest selection; workflow #911 passed all four checks. Physical filesystem race, permission, and end-to-end consent behaviour still require real-device validation.

# midSunday — Implementation Status Audit

**Audit date:** 2026-12-12 (reconciled after workflow #980)  
**Audited branch:** `main`  
**Latest verified cross-platform workflow:** Run #980 — Windows, Linux, macOS, and Gitleaks passed. The latest macOS metadata work (#969–#980) includes complete descriptor metadata binding, end-to-end filesystem-flag coverage, final post-serialization stability checks, and canonical bundle-root/Contents path identity verification. Failed intermediate runs #971 and #972 are recorded as failures; #973 corrected the platform-specific metadata trait imports.  
**Purpose:** Establish what is implemented in the repository, what is only partially complete, and what still needs implementation or real-device validation.

**Documentation source of truth:** `CHANGELOG.md` is the chronological record of implemented changes and their regression coverage; this audit is the current implementation/readiness snapshot; `ROADMAP.md` is the requirements, decisions, and forward-work plan. Keep detailed batch entries in the Changelog, update the audit when the current implementation/readiness picture changes, and update the Roadmap only when requirements, decisions, milestones, or workstream status change. Do not copy the full batch history into the Roadmap or repeat already documented work as a new task.

This is a source-and-documentation audit, not a claim that the application has been installed or exercised on physical computers. GitHub Actions passing proves the configured builds and automated tests pass on hosted runners; it does not prove real hardware, microphones, installers, GPU drivers, or crash recovery work on user machines.

## Status definitions

- **Complete (code):** The relevant code and interface are present, with automated coverage where applicable. Physical-device validation may still be outstanding and is called out separately.
- **Partial:** A useful foundation exists, but one or more important product requirements or integration steps remain.
- **Not started:** No meaningful implementation was found in the audited application.
- **Blocked / validation required:** The next proof requires physical hardware, external evaluation, licence review, or another condition not established by CI.

## Executive summary

midSunday is an advanced desktop prototype, not yet a release-ready personal companion. The repository already contains a real local llama.cpp server integration, persistent chat, user-managed memories and Awareness, selectable companion personas, five themes, hardware inventory/monitoring, model-file integrity checks, diagnostics, and encrypted local database backups.

The largest user-visible gaps are **physical voice validation and Urdu speech quality**, **physical validation of safe PC control**, and a complete adaptive model recommendation experience. Push-to-Talk, local Whisper transcription, the separate Awareness VAD capture path, and the hands-free Voice Conversation local reply cycle are now connected in code; system-voice TTS depends on voices installed by the operating system. The largest release blockers are **physical-device validation**, **Urdu speech/model evaluation**, **restore crash/restart proof**, **third-party licence clearance**, and **release signing/update/distribution work**.

No completion percentage is assigned. The old roadmap checkbox totals mix historical tasks, duplicated acceptance criteria, research tasks, and implementation tasks; they are not a reliable measure of product readiness.

## Feature-by-feature status

| Product area | Status | What exists now | What remains |
|---|---|---|---|
| Desktop application shell | **Complete (prototype)** | Tauri 2 + React 19 + TypeScript + Rust app, navigation, chat workspace, characters and settings screens, error boundary, responsive layout | Real-device usability/accessibility checks; production UX polish |
| Cross-platform build pipeline | **Complete (CI)** | One workflow builds Windows, Linux and macOS; latest Run #368 passed all three jobs | Physical installation/launch testing; broader Linux distro and macOS architecture coverage |
| Local AI runtime | **Partial — substantial implementation** | Managed llama.cpp server process, loopback-only HTTP client, readiness checks, streaming generation, cancellation, stop/recovery, multi-turn context, runtime metrics | User must supply compatible llama.cpp executable and GGUF model; no bundled/download manager; real-device model tests and licence approval |
| Local chat and conversations | **Complete (prototype)** | Chat UI, streamed responses, bounded context, SQLite persistence, create/rename/delete, import/export, private conversation search, pin/archive/organization and message actions | Physical workflow testing, large-history performance and recovery testing |
| Local model library | **Complete (foundation)** | GGUF registration, SHA-256 fingerprint, integrity verification/audit, metadata parsing, tensor analysis and KV-cache estimates | Curated/licence-cleared model catalogue, downloads, compatibility decisions and benchmark-backed model selection |
| Saved memory | **Complete (prototype)** | Local CRUD, search, enable/disable, import/export, no arbitrary 100-entry cap, UI editing/deletion | Broader privacy testing and physical validation |
| Awareness learning | **Complete (controlled prototype)** | Opt-in settings, local conversation analysis, sensitive-content screening, suggestion review/approval/rejection, source provenance, history and suppression controls | More adversarial/privacy evaluation and physical workflow testing |
| User profile | **Complete (foundation)** | Preferred-name profile settings and use preference stored locally | Confirm full onboarding and end-to-end behaviour on device |
| Companion personalities | **Complete (text persona prototype)** | Best friend, girlfriend, boyfriend, mentor, professional and custom profiles; per-conversation companion association; custom instructions | Visual identity/character presentation, richer controls, age/UX safeguards validation, physical testing |
| Themes and accessibility preferences | **Complete (prototype)** | Sunday Green, Midnight Blue, Lavender Dream, Rose Blossom, Warm Sand; system/light/dark mode; text size, density and reduce-motion preferences; local persistence | Contrast, keyboard, scaling and restart validation on real Windows/Linux/macOS |
| Voice (STT/TTS) | **Partial — three distinct modes and local Voice Conversation cycle implemented in code** | Independent Awareness, Voice Conversation and Push-to-Talk preferences; native master privacy gate and mutually exclusive microphone-mode startup coordination; bounded CPAL capture paths; CPU-first local Whisper; selected-model use lease; editable PTT and Voice Conversation transcript review; automatic local chat response and installed-system-voice playback during explicitly started Voice Conversation; installed system-voice discovery and user selection across Windows/macOS/Linux; microphone capture resumes between turns; Awareness VAD-only capture with Home Start/Stop controls; separate Speech Model Manager with pinned multilingual Tiny/Base/Small downloads, explicit confirmation, SHA-256 verification, local import, custom storage, inventory, verify/delete, resumable downloads and disk-space preflight | Physical OS permission/device validation; interruption and long-session stress tests; Urdu/Roman Urdu quality and CPU/RAM benchmarking; neural TTS only after runtime, voice and dataset licensing review |
| Urdu and multilingual voice | **Pipeline hooks present; quality validation required** | Whisper language hint supports automatic detection, English, and Urdu selection; Pakistani Urdu/Roman Urdu and code-switching remain target evaluation cases; system-voice output uses OS-installed voices | No validated Pakistani Urdu accuracy, Roman Urdu performance, or guaranteed Urdu TTS voice; native-speaker evaluation and CPU/RAM/latency benchmarks remain required |
| Hardware inventory | **Partial — substantial implementation** | CPU/RAM/storage inventory, CPU instruction-set probes, GPU adapter detection, Windows DXGI budgets, platform-specific GPU telemetry and live system monitor | Validate readings against real machines and vendor tools; macOS live GPU telemetry has limitations |
| Adaptive performance / model recommendations | **Partial — evidence foundation expanded** | Conservative RAM/CPU starting-mode assessment; GGUF tensor storage, context/KV-cache estimates, combined known tensor-payload + KV lower-bound comparison against available RAM, GPU inventory context and runtime memory reports | No benchmark-backed model recommendation engine, no automatic safe workload adaptation, no measured model-fit guarantee, and no 4/6/8/16/32 GB performance proof |
| Safe PC control | **Implemented in code; physical validation pending** | Native permission broker and per-action permissions; exact, short-lived, one-use approvals; website, scoped-folder and catalog-bound application actions; current-catalog and launcher-fingerprint revalidation; fail-closed bounded file discovery and read-only preview; four-directory-plus-file native preview depth; strict runtime validation of selected-folder, application-catalog, settings-save, approval-acknowledgement, cancellation, and action-preview IPC responses; active folder-scope invalidation during replacement and scope revalidation before preview sharing; platform-native launch adapters; user-facing settings and confirmation flow; authorization, resolver, adapter-failure, and IPC-payload regression tests | Physical Windows 10/11, Linux desktop-environment and macOS validation; launcher trust/signing policy and filesystem race review; verify real application startup and error UX |
| Online search / web features | **Not started** | Product requirements identify internet-dependent features as optional | No search integration found in the app |
| Local database backup | **Complete (prototype)** | SQLite snapshot, integrity/foreign-key/manifest verification, encrypted .msbackup using Argon2id + XChaCha20-Poly1305, encrypted verification and read-only restore-impact preview | Real-device large-database, low-space and interruption tests; backups exclude model files and separate JSON settings |
| Encrypted database restore | **Partial — backend transaction exists, unavailable to users** | Private guarded transaction orchestration, source staging, runtime/database coordination, encrypted pre-restore safety archive, destination verification and rollback primitives; wrong-password, truncated-source and database-lock refusal tests; persistent recovery marker path | Restore is not exposed as a Tauri command or UI action; crash/restart boundary tests and physical Windows/Linux/macOS validation remain mandatory. Keep restore disabled |
| Diagnostics and error handling | **Partial — substantial prototype** | Local health check, database status, executable/model checks, storage checks, reviewed redacted diagnostics export, React error boundary | Physical error/recovery scenarios, missing native dependency UX and full support diagnostics |
| Launch at sign-in | **Complete (integration only)** | Opt-in Tauri autostart setting for Windows/Linux/macOS | Validate enable/disable, login behaviour and uninstall cleanup on physical systems |
| Licensing / sales / activation | **Not started** | Commercial policy and planning notes only | Choose product licence, build/operate a licensing service, checkout/delivery, activation/deactivation, ownership recovery and legal documents |
| Signing, updates and release distribution | **Not started** | CI creates platform packages; manual workflow can retain artifacts temporarily | Code signing/notarisation, update mechanism, reproducible releases, release notes, checksums, installer/uninstaller validation and support process |

## Evidence and implementation notes

### Runtime and local chat
- `llama_process.rs`, `llama_client.rs`, `llama_runtime.rs`, and `runtime_manager.rs` implement a managed local llama.cpp server lifecycle and generation path.
- The process is configured for loopback access; the app does not silently switch to a cloud model.
- The local server executable and GGUF model are external user-provided files. The project does not currently bundle them or provide a model download catalogue.
- `runtime.rs` contains an older module-level comment describing a future adapter boundary; the actual managed integration now lives in the other runtime modules. That comment should be reconciled during documentation cleanup.

### Voice foundations and preference UI
- `speech.rs` defines validated, bounded audio/request contracts, replaceable local-only STT/TTS adapter traits, and a Push-to-Talk session state machine.
- `audio_devices.rs` provides CPAL input-device discovery without opening a stream or capturing audio.
- `audio_capture.rs` provides explicitly invoked native capture with user-selectable 15–120 second sessions, a 64 MiB raw sample-buffer ceiling, backend-enforced privacy gates, and the connected local Whisper PTT workflow.
- The React UI stores independent Awareness, Voice Conversation, and Push-to-Talk preferences locally; all modes and the master microphone privacy gate default to off. The Home voice-and-privacy panel remains visible while a conversation is active, and Awareness has explicit Start/Stop controls.
- Native microphone-mode startup is serialized and mutually exclusive. The master privacy gate and each mode preference are enforced in native code; closing a gate stops capture. OS-level permission behaviour and device disconnect/reconnect still require physical validation.
- Push-to-Talk uses bounded CPAL capture, a non-blocking callback queue, local Whisper transcription, and an editable transcript workflow. The Speech Model Manager provides explicit model download/import, SHA-256 verification, resumable downloads and in-use protection.
- Awareness has its own explicitly started CPAL stream and local VAD. It detects speech activity on transient frames only; it does not transcribe, retain recordings, write audio to disk, send audio over a network, or create memories.
- Voice Conversation uses bounded VAD/segmentation, local Whisper, the existing local chat pipeline, and installed OS system voices. During an explicitly started session it processes one speech turn, releases the microphone for transcription/generation/speech playback, then reopens capture for the next turn. Stop/privacy shutdown cancels active generation and speech output. Transcripts are not automatically saved as personal memories.
- Installed OS voice discovery and explicit voice selection now cover Windows System.Speech, macOS `say`, and Linux eSpeak/eSpeak NG; the selected voice is validated against the current local catalogue before playback and is shared by message playback and Voice Conversation. No neural TTS model is bundled; OS voice availability and Urdu pronunciation are not guaranteed. Physical microphone permission/capture, long-session behaviour, interruption, Urdu accuracy, CPU/RAM use and latency require real-device testing.

### Memory and companion experience
- Conversation data and saved memories are stored in SQLite.
- Awareness is a separate opt-in learning flow. The local model produces candidate suggestions; the user must approve them before they become retained Awareness items.
- Companion settings are stored locally. Persona text changes response style only; it does not grant OS permissions.
- Appearance preferences are persisted locally in the frontend.

### Hardware intelligence
- Hardware detection and monitoring are materially implemented, but this is not yet the planned Hardware Intelligence & Adaptive Resource Manager.
- A RAM/CPU assessment is informational and explicitly not a model-fit guarantee.
- GGUF metadata/tensor/KV-cache evidence now includes a combined known-component lower-bound comparison against available RAM. Tensor payload is a storage measurement, not resident-memory proof; the comparison is advisory and still not a benchmark-backed recommendation.
- GPU readings differ by OS and vendor and require physical validation. CI cannot verify sensor correctness.

### Backup and restore
- The settings UI currently offers local backup, encrypted backup, verification and a read-only restore preview. It explicitly says actual restore is unavailable.
- A private backend restore transaction now writes a persistent startup-block marker before its first live-database change and clears it only after the requested restore or verified rollback completes.
- Child-process tests cover interrupted SQLite copying and fresh-process marker interpretation. Further crash-boundary, power-loss, and physical-device validation remain required; restore is not wired into the Tauri command list or UI.

### Automated test footprint
The audited Rust source contains approximately **292** unit-test annotations across the main backend modules (including conversation storage, GGUF parsing, hardware detection, runtime, model catalog, encryption and restore safety). The workflow runs the Rust library tests plus the frontend TypeScript/Vite build and native packaging on all three hosted operating systems. This count is a source inventory, not a substitute for reviewing test quality or executing on physical devices.

## Main blockers

1. **No physical desktop validation available yet.** The project owner currently develops through GitHub from an Android device; hosted CI cannot replace actual Windows/Linux/macOS installation and hardware tests.
2. **Voice is only partially integrated.** Whisper STT and a local Speech Model Manager foundation now exist, but the user-facing PTT capture → transcription → editable transcript flow, TTS, Awareness/Voice Conversation sessions, physical microphone validation, and Pakistani Urdu/Roman Urdu evaluation remain open.
3. **Safe PC control still needs physical validation.** The native broker, explicit approvals, application catalog and platform launch adapters are implemented and CI-tested; discovery now fails closed on unreadable roots and metadata enumeration failures. Real OS launch behaviour, permissions and failure UX have not been validated on physical systems.
4. **Adaptive recommendations are not ready.** More hardware measurements exist, but repeatable model/runtime benchmarks and tested recommendations do not.
5. **Restore must remain unavailable.** Backend primitives are not proof of crash consistency or physical recoverability.
6. **Commercial release is not cleared.** Exact dependency, model-weight, voice and creative-asset licence records are still required; signing, updates and sales/licensing infrastructure are not built.

## Recommended development sequence

Use the current direct-to-`main` workflow documented in `ROADMAP.md`: implement one coherent milestone at a time, commit focused changes directly to `main`, and use the single Windows/Linux/macOS Actions run for that commit as automated validation. Do not create routine feature branches or PRs, and do not repeat CI after merging the same changes. Separate branches are exceptions only when explicitly requested or genuinely necessary for safety.

1. **Complete physical Push-to-Talk validation:** Test microphone permissions, device switching/unplug/reconnect, cancellation, privacy-off during capture, two-minute sessions, and real English/Pakistani Urdu transcription on Windows 10/11, Linux, and macOS. Hosted CI cannot replace these tests.
2. **Implement hands-free Voice Conversation as its own opt-in mode:** Add a visible session lifecycle, local speech input/output, voice activity detection, interruption/stop controls, and no capture outside an explicitly active session. It must remain independent from Push-to-Talk and Awareness.
3. **Implement Awareness as a separate opt-in lifecycle:** Define when local audio observation is active, visible indicators, transcription boundaries, memory-consent rules, immediate privacy shutdown, and persistent per-mode preferences before enabling any always-on capture.
4. **Evaluate and integrate local TTS:** Compare Urdu-script and English candidates, verify complete model/dataset/runtime/voice licensing, and benchmark naturalness, pronunciation, latency, CPU, RAM, and offline behaviour before approving a production voice.
5. **Build benchmark-backed adaptive LLM recommendations:** The model library now exposes a lower-bound comparison of known tensor payload plus estimated FP16 KV cache against available RAM. Next, add a versioned catalogue and repeatable measured model/runtime benchmarks. Recommendations must remain transparent and non-binding; never silently switch models or download weights.
6. **Physically validate safe PC control:** Test website, approved-folder and application actions; permission revocation, stale catalog entries, missing launchers and native error handling on Windows 10/11, Linux desktop environments and macOS. Never execute arbitrary model-generated shell commands.
7. **Finish restore and release gates:** Keep restore unavailable until crash/restart boundary tests and physical recovery validation pass. Complete dependency/asset licence review, signing, updates, installers, privacy/security review, documentation, and support policy.

## Audit limitations

This audit reviewed the current GitHub tree, key Rust modules, the main React application, project requirements, roadmap, backup design and latest workflow metadata. It did not execute code locally, inspect every line of every file, test a real llama.cpp model, test microphones, run the installer on physical computers, perform a security audit, or provide legal advice. Status should be refined as those validations become available.

## Voice privacy-gate milestone — 2026-11-29

**Status: Partial — backend privacy enforcement implemented; speech engines and end-to-end voice remain pending.**

The native capture manager now defaults to privacy-off, rejects capture while locked, and clears active/completed in-memory audio when privacy is disabled. The frontend synchronizes the saved preference at startup and does not enable voice-mode controls until the native command acknowledges the setting. Automated tests cover fail-closed startup, capture rejection before device access, enabling without starting capture, and repeated privacy-off operations.

This does not connect Awareness, Voice Conversation, or Push-to-Talk to speech engines. It does not prove OS microphone permission behavior or physical hardware operation. Do not claim voice conversation or awareness is functional until the corresponding capture, STT/TTS, visible active-state, cancellation, and real-device tests are complete.

## Local speech-recognition integration — Milestone #392

**Status: Engine and native Push-to-Talk transcription path implemented; physical validation pending.**

The Rust backend now includes the CPU-first `whisper-rs` / whisper.cpp adapter. A caller must supply a local model path; midSunday does not bundle, download, or select model weights automatically. The native transcription command consumes completed Push-to-Talk audio inside Rust, converts supported input to 16 kHz mono, applies an optional language hint (including `ur-PK` → `ur`), and returns transcript text only. Raw samples are never returned to JavaScript or written to disk. The engine uses bounded output, a conservative thread cap, and an abort callback tied to microphone privacy and Push-to-Talk disable actions.

The workflow compile/tests do not establish real Urdu accuracy or hardware performance. Model choice remains an explicit evaluation: Whisper's multilingual tiny model is approximately 75 MiB on disk and base approximately 142 MiB; the smaller model is only a starting benchmark, not an approved quality choice. English and Pakistani Urdu, Roman Urdu, code-switching, names and numbers require native-speaker testing and measured CPU/RAM/latency results. No voice feature should be advertised as fully operational until the model-selection UI and physical end-to-end tests are complete.

## Cross-platform Whisper build verification — Runs #392–#396 (2026-11-29)

Runs #392, #393, #394 and #395 all passed Windows and Linux but failed in the macOS packaging step while compiling the native Whisper/ggml dependency. Run #393 was a documentation-only commit but still rebuilt the existing Whisper code, so it reproduced the same macOS failure. Two deployment-target overrides did not take effect because CMake appended its 10.13 default after the compiler flags. Commit `8b6b990a0c51c782c2a23d531ca58967bcf0cbb5` supplies a CMake toolchain file setting `CMAKE_OSX_DEPLOYMENT_TARGET` to 10.15 before project compiler initialization. Run #396 passed all three jobs. The macOS log confirms the toolchain file and 10.15 target were used. This verifies hosted compilation and tests only, not physical microphone operation or speech quality.

## Speech Model Manager implementation — pending Run #398 validation (2026-11-29)

A dedicated speech-model manager is now implemented separately from the GGUF LLM library. It offers pinned multilingual Whisper Tiny, Base and Small artifacts from `ggerganov/whisper.cpp` revision `fb5ed9369c26eaf08392504d8446da431e0fffb9`, with SHA-256 verification before atomic installation. Downloads require per-model confirmation, expose progress and cancellation, and can be manually retried after failure. The manager supports local `.bin`/`.ggml` import (copied into the managed folder and fingerprinted), a user-selected storage directory, inventory, saved default-model selection, file verification, and confirmed deletion of managed files. No model is downloaded at startup and installing a model does not change microphone permissions. The native transcription command now resolves its model path from the selected installed model rather than accepting an arbitrary frontend path.

The current UI gives advisory starting guidance based on detected total RAM, not measured performance. Free-space preflight, resume, CPU/RAM/latency benchmarks, physical Urdu quality testing, and the complete user-facing Push-to-Talk → transcription → editable transcript flow remain open. Imported models are fingerprinted but their Whisper compatibility is not guaranteed until the engine loads them. Run #398 must pass Windows, Linux and macOS before this batch is considered CI-validated.

## User-facing Push-to-Talk and editable transcript implementation

The chat workspace now exposes a deliberate Push-to-Talk control connected to the existing native capture manager. Users can enumerate input devices without opening a stream, choose a device or system default, and start capture only when both the master microphone privacy gate and Push-to-Talk preference are enabled. The interface shows a visible active-microphone state, polls native status while listening, supports stop and cancel, and reports automatic completion at the selected 15–120 second recording limit.

Completed audio is passed directly from the native capture manager to the local Whisper adapter. The user can choose automatic language detection, English, or Urdu; the app uses the installed model selected in Settings → Speech Model Manager. No audio samples are sent to the frontend, persisted, or uploaded. Recognised text is shown in an editable transcript field and is only copied into the message draft after the user presses “Use in message draft”; it is never sent automatically.

Important limits: this is bounded chunk-by-chunk capture, not real-time streaming transcription. Whisper still processes the complete recording after capture. Awareness and hands-free Voice Conversation remain saved preferences only. Physical OS permission behaviour, real microphones, unplugged-device handling, cancellation races, and Urdu/English quality remain unverified by hosted CI.

### Bounded longer Push-to-Talk capture

Push-to-Talk now supports selectable 15, 30, 60, 90, and 120-second capture windows, defaulting to 60 seconds. The native manager independently enforces the 120-second maximum. `CaptureBuffer` validates format, checked sample-count arithmetic, a 64 MiB raw Float32 sample ceiling, and fallible capacity reservation before appending each CPAL callback chunk. Capture remains memory-only; cancel, master privacy-off, Push-to-Talk disable, and the 60-second completed-audio expiry continue to discard temporary audio. The UI displays elapsed capture time and the selected automatic-stop limit.

This is bounded chunk-by-chunk capture, not real-time streaming transcription: the current Whisper adapter still receives the complete finished recording. A non-blocking producer/consumer ring queue, segmented Whisper inference/transcript stitching, and physical memory/latency measurements remain future work. Hosted CI cannot validate real-time audio scheduling or 2-minute microphone sessions on hardware.

## Chunked Whisper inference — implementation batch (2026-11-29)

The Push-to-Talk transcription adapter now divides a completed mono 16 kHz recording into sequential 20-second Whisper windows with a 1-second overlap. A small word-overlap stitcher removes repeated boundary words, preserving the original token spelling/punctuation. Cancellation is checked before and after each window and by Whisper's abort callback; transcript output remains capped at 64 KiB. This is not live transcription: recording still completes before inference begins. The overlap heuristic requires evaluation on real English, Pakistani Urdu, and code-switched recordings. The non-blocking callback queue and physical-device validation remain open.

## Non-blocking Push-to-Talk capture queue — implementation batch

The CPAL callback no longer locks the growing capture buffer. Before starting the stream, the backend creates a bounded queue of eight reusable Float32 blocks (16,384-sample capacity each) and starts a dedicated consumer thread. The callback obtains a reusable block and enqueues it using non-blocking channel operations; sample-format conversion writes into the preallocated block. The consumer appends blocks to the existing duration- and byte-bounded CaptureBuffer. A missing block, full queue, or oversized callback is surfaced as an overflow and prevents an incomplete capture from being marked ready.

Normal stop closes the stream and joins the consumer, draining queued blocks before finalisation. Privacy-off, PTT disable, and cancel mark the session for discard; audio is never persisted or sent to the frontend. Physical callback sizing, queue-overflow UX, device unplug behaviour, latency, and memory measurements remain pending. The fixed queue is intentionally scoped to explicit PTT and does not implement Awareness or Voice Conversation.

## Microphone queue failure and retry feedback

The native capture manager now retains a short-lived, user-visible failure reason when queue saturation, CPAL stream failure, or background-worker failure prevents a recording from being safely finalised. The status command reports `failed` with no audio-ready flag; cancellation clears the prior error, and starting a fresh session resets it. The PTT UI presents an alert-style message, distinguishes a failed microphone state, and explains retry steps. No incomplete recording is exposed to Whisper. Actual unplug/reconnect behaviour and platform-specific CPAL error callbacks still require physical-device validation.

## 2026-11-29 — Speech-model in-use protection

The Speech Model Manager now provides an RAII lease for the selected Whisper model. The transcription command acquires the lease before verification and holds it across the complete native inference task. Model removal is rejected while one or more leases are active, and becomes available again after all leases are dropped. Automated tests cover both the active-use rejection and release after failed verification. This is an application-level guard; it cannot prevent external tools or manual file operations from changing a model file.

## Run #407 failure analysis

All three platform jobs reached and ran the Rust test suite; each failed the same assertion in `failed_model_verification_releases_its_usage_lease`. The implementation correctly released the RAII lease after verification failed. The test incorrectly expected removal of the now-unused, integrity-damaged model to return an error. The corrected assertion verifies successful removal after the failed acquisition, proving the lease was released.

## Run #410 — Resumable speech-model downloads

The Speech Model Manager now keeps a bounded partial file in its selected local storage folder when a download is cancelled or interrupted. On retry it re-hashes the saved prefix, requests the remaining byte range, validates the server's Content-Range and total size, and appends only when the response matches the expected offset. If the server ignores Range and returns a full response, the manager safely restarts from byte zero instead of appending duplicate data. Complete files are SHA-256 verified before an atomic no-clobber install; invalid hashes are discarded. The partial file is retained until the catalogue metadata commit succeeds.

- [x] Preserve partial download progress on cancellation and interrupted reads.
- [x] Resume from a verified local prefix using HTTP Range when the server supports it.
- [x] Validate status, Content-Range start/total, response length, final byte count, and SHA-256.
- [x] Restart cleanly if the server ignores Range and returns a full HTTP 200 response.
- [x] Avoid overwriting existing model files and keep a complete verified partial available if catalogue persistence fails.
- [x] Add regression coverage for strict Content-Range parsing.
- [ ] Verify real Hugging Face range responses, interrupted network recovery, cancellation/retry, and low-disk behaviour on physical Windows 10/11, Linux, and macOS.

Resume depends on upstream HTTP byte-range support. If the server ignores the Range request, the client safely restarts the download; progress is not guaranteed to resume across every mirror or proxy. The partial file remains local and is never treated as an installed or usable model.

## Voice Conversation groundwork — deterministic VAD core (Run #411)

A standalone, deterministic energy-based voice activity detector now provides the first building block for hands-free conversation. It consumes fixed-duration PCM frames supplied by a future capture pipeline, validates frame size and sample range, uses separate speech-start/stop thresholds (hysteresis), requires consecutive speech frames before opening an utterance, and waits for a configurable trailing-silence interval before ending one. The detector retains no audio and does not access a microphone, filesystem, database, or network.

- [x] Add a configurable 20 ms default frame detector with bounded supported sample rates and validated thresholds.
- [x] Require consecutive speech frames before emitting SpeechStarted.
- [x] Use separate start/stop thresholds and a trailing-silence hangover to reduce threshold chatter.
- [x] Reject malformed frame lengths, NaN/infinite samples, and samples outside normalized Float32 range.
- [x] Provide reset and state inspection without retaining audio frames.
- [x] Add deterministic unit tests for start, noise rejection, trailing silence, hysteresis, invalid input, reset, and invalid configuration.
- [ ] Integrate the detector with a separate Voice Conversation capture pipeline; do not reuse the 15–120-second Push-to-Talk recording lifecycle.
- [ ] Add bounded pre-roll/utterance buffering, streaming local STT, interruption handling, and visible session stop controls.
- [ ] Add local TTS playback only after model, dataset, runtime, and voice licensing plus CPU/RAM/latency evaluation.
- [ ] Verify false-trigger/missed-speech behaviour with real microphones, background noise, English, Pakistani Urdu, and code-switching on physical devices.

**Important limitation:** This is VAD logic only. It does not start microphone capture, create a Voice Conversation session, transcribe speech, speak replies, or enable Awareness. Static energy thresholds are a baseline, not a production noise-robust model; thresholds and frame behaviour require real-device tuning.

## 2026-11-30 — Voice Conversation speech-turn segmentation foundation (next batch)

- [x] Add a dedicated segmenter that consumes fixed-duration PCM frames from the separate Voice Activity Detection primitive.
- [x] Preserve a bounded pre-roll so the beginning of a spoken word is not lost while VAD confirms speech.
- [x] Emit explicit speech-start and completed-segment events after the configured trailing-silence window.
- [x] Bound each speech segment to a configurable maximum of 60 seconds; discard and reset an overlong turn instead of retaining unbounded audio.
- [x] Validate frames through the VAD boundary, check arithmetic, and use fallible reservations for bounded buffers.
- [x] Add tests for pre-roll, speech boundaries, isolated noise, overlong turns, reset, invalid PCM, and invalid limits.
- [ ] Connect this segmenter to a dedicated Voice Conversation microphone stream and native privacy/session lifecycle.
- [ ] Add local streaming/turn-based STT, interruption, playback and TTS only after the local engine/licensing/benchmark gates.
- [ ] Physically validate microphone behaviour and false-positive/missed-speech rates across supported desktop platforms.

**Scope:** This is a bounded PCM speech-turn segmenter, not a working hands-free conversation. It does not open a microphone, call Whisper, generate speech, persist audio, or activate Awareness. Push-to-Talk remains unchanged.

## Voice Conversation session lifecycle foundation — 2026-11-30

A dedicated Rust state machine now defines the lifecycle for hands-free Voice Conversation independently from Push-to-Talk: Idle → Starting → Listening → Processing → Responding → Listening, with explicit failure and stop handling. Starting requires both the master microphone privacy gate and the Voice Conversation preference. Closing either gate forces the session back to Idle; out-of-order events are rejected; stop is idempotent; a failed session can be deliberately retried.

This is lifecycle logic only. It does not open a CPAL microphone stream, invoke VAD/segmentation, transcribe speech, generate or play audio, or activate Awareness. The next integration must connect each transition to a real native operation and ensure capture is torn down before reporting the session stopped. Hosted CI validates the state machine's tests, not OS microphone behaviour.

## Voice Conversation audio framing and format conversion — 2026-11-30

A bounded, device-independent audio framer now converts supported mono/stereo Float32 input (8–48 kHz) into mono 16 kHz frames of exactly 20 ms (320 samples). It downmixes stereo, linearly resamples while preserving interpolation state across arbitrary device callback boundaries, retains only an incomplete 20 ms frame, and rejects malformed, oversized, non-finite, or out-of-range input. Session reset discards any partial frame.

- [x] Add streaming 8–48 kHz mono/stereo input validation and bounded block handling.
- [x] Downmix stereo and resample to the 16 kHz Whisper/VAD input rate.
- [x] Emit exact 20 ms frames across split callback boundaries without block-boundary drift.
- [x] Add deterministic tests for common sample rates, downmixing, partial frames, reset, and invalid input.
- [ ] Connect the framer to a dedicated Voice Conversation CPAL stream and feed frames into VAD/segmenter.
- [ ] Validate resampling quality, microphone noise, and timing on physical Windows, Linux, and macOS devices.

**Scope:** This is a pure audio-format/framing layer. It does not open the microphone, activate Voice Conversation, retain full recordings, call Whisper, or affect Push-to-Talk/Awareness.

### Run #415 test correction — 2026-11-30

The initial cross-platform run exposed two incorrect expected frame counts in the resampler tests, not a platform-specific failure. The 48 kHz test feeds 9,600 input samples (200 ms), which correctly produces 3,200 samples / 10 frames at 16 kHz. The 44.1 kHz test feeds 44,100 samples (one second), which correctly produces 16,000 samples / 50 frames. Corrected the assertions to verify both frame counts and total output sample counts; the resampler implementation was left unchanged because its output matched the input durations and target sample rate.

### Run #417 — Voice Conversation audio pipeline coordinator

Added a pure Rust coordinator that composes device-format framing, 20 ms mono 16 kHz VAD/segmentation, and the Voice Conversation session lifecycle. It accepts bounded caller-supplied audio blocks only while the session is Listening, transitions to Processing when a complete bounded speech segment is emitted, supports a response-ready/response-finished cycle back to Listening, and resets/discards partial audio when stopped or either privacy/mode gate closes. Tests cover a complete turn, repeated turns, gate shutdown, stop/reset, and invalid frame configuration. This is still not connected to CPAL or the UI and does not call Whisper/TTS, store audio, or use the network; a dedicated native microphone-stream owner and device tests remain future work.

### Run #417 compile correction — 2026-11-30

The first cross-platform build found that the pipeline error enum already had a `Session` variant but lacked a `From<VoiceConversationSessionError>` conversion. Added that explicit conversion so lifecycle errors from begin/listening/response transitions are preserved as pipeline session errors. Added a regression test confirming that the master microphone privacy gate and Voice Conversation mode gate failures remain distinguishable. No audio processing behaviour or privacy policy was relaxed.

### Run #419 — bounded Voice Conversation processing worker

Added a dedicated Rust worker boundary that owns the Voice Conversation audio pipeline on a background thread. It accepts only bounded audio blocks through a nonblocking, fixed-capacity queue, processes VAD/segmentation away from the caller, emits bounded pipeline events, pauses queued audio while a completed turn is being processed, and resumes after the response lifecycle returns to Listening. Queue/event overload or pipeline errors fail the worker closed; stop joins the worker and resets its pipeline. Tests cover complete-turn processing, response-cycle resumption, invalid block limits, startup state, and stop behaviour.

**Scope and next integration:** this is not yet connected to CPAL or a Tauri command. The current `submit_block` copies each bounded block and is not suitable for direct use inside a real-time CPAL callback. The future microphone adapter must use preallocated reusable blocks and nonblocking handoff, stop capture immediately on worker failure/segment completion as appropriate, and enforce both native privacy gates. No transcription, TTS, persistence, or network transfer was added.

## Local speech output — system-voice bridge

**Status: Partial — explicit offline playback foundation implemented; physical validation pending.**

Assistant messages now expose Speak and Stop speaking actions. The native backend delegates to installed operating-system voices (Windows System.Speech, macOS `say`, or Linux `espeak-ng` / `espeak`) and provides status polling and shutdown cleanup. Text is bounded and is not embedded in a shell command. No voice assets are downloaded and no remote speech service is used.

This is not a neural TTS model and does not guarantee Urdu support or pronunciation. The user must explicitly request playback; automatic spoken replies are not enabled. Model/dataset/voice licence review, voice/language selection, automatic Voice Conversation response playback, microphone/TTS interruption coordination, and real-device testing remain outstanding.

## Voice Conversation — automatic local reply cycle

**Status: Implemented in code; cross-platform CI and physical validation pending.**

A completed local transcript now enters the existing local AI chat pipeline automatically during an explicitly started Voice Conversation. The assistant reply is spoken with the installed local system voice, then the microphone is reopened for the next turn. User stop cancels an automatic generation if active and stops speech playback and capture. The native capture manager only replaces a previous session after it reaches a terminal state, and closes/joins its prior worker before restarting.

No cloud fallback is used and transcripts are not automatically saved as personal memories. If the local AI is unavailable or TTS fails, the hands-free cycle pauses. This uses OS-installed voices, not a bundled neural TTS model; Urdu quality is not guaranteed. Physical tests remain outstanding.

### Voice Conversation privacy interruption and shutdown safety

Disabling Voice Conversation or closing the master microphone gate invalidates pending microphone starts, cancels automatic local generation, stops speech playback, and shuts down capture. Native gate commands repeat the speech-stop safeguard. The final native capture-manager owner closes the CPAL stream and joins its bridge worker during application shutdown. Physical microphone permission, disconnect/reconnect, and shutdown-during-transcription tests remain outstanding on Windows, Linux, and macOS.

### Voice Conversation audio-device recovery

Stream/device errors, bounded audio-queue overload, and processing-worker failures now surface as terminal capture failures with distinct recovery guidance. The native bridge releases the microphone stream and stops processing; incomplete audio is discarded. The UI exits its active-session state, refreshes the available microphone list on request, and permits an explicit retry after the user reconnects or reselects a device. No failed turn is automatically resent or transcribed. Physical hot-unplug, OS permission revocation, Bluetooth switching, and queue-stress tests remain outstanding.

### Awareness local voice-activity capture foundation

A separate native CPAL session now provides explicitly started/stopped Awareness listening. The master microphone privacy gate and Awareness mode preference are enforced natively; closing either stops capture. Awareness cannot start while Push-to-Talk or Voice Conversation is reported active. Local energy-based VAD analyses transient 20 ms mono frames and reports speech activity without retaining audio, transcribing, writing files, networking, or creating memories. Stream errors stop the session and require explicit user restart. Ambient speech understanding and automatic learning are not implemented; thresholds and real-device behaviour still require physical validation.

### Home microphone safety controls (implemented in code; physical validation pending)

- The persistent Home voice panel exposes the master microphone privacy gate as a switch. Closing it invokes the native privacy manager, which blocks the three microphone modes and stops speech output; the UI waits for native acknowledgement and remains locked if synchronization fails.
- Enabling the master gate only permits separately enabled modes to be started by their explicit user actions. It does not start capture.
- The Home panel exposes Stop for active Voice Conversation and Push-to-Talk sessions. Push-to-Talk also exposes Cancel so its temporary audio buffer can be discarded.
- Awareness retains its separate explicit Start/Stop control and VAD-only processing; its microphone activity is still independently stopped by the master gate.
- Hosted CI cannot establish that physical devices stop instantly under every OS/device/permission condition. Validate microphone shutdown, speech-output interruption, unplug/reconnect, and privacy IPC failure recovery on real Windows, Linux, and macOS systems.

## Safe PC-control security design baseline — 2026-11-30

A dedicated [PC-control security design](PC-CONTROL-SECURITY-DESIGN.md) now defines the trust boundaries and implementation gates before any desktop action is enabled. The design requires a native Rust permission broker, typed allow-listed actions, strict argument validation, exact-action short-lived one-use consent, permission revalidation immediately before dispatch, and visible previews/results. Arbitrary shell/terminal/script execution is prohibited. The first proposed actions are open website, open application, and open a user-selected folder through dedicated OS APIs; scoped read-only file assistance comes later. Prompt-injection and approval-replay regression cases are specified.

**Important:** This is documentation only. No PC-control action, broker, or OS executor has been implemented. The feature remains unavailable until the staged implementation and physical platform tests pass.

## Typed PC-action validation foundation — 2026-11-30

Added `src-tauri/src/pc_control.rs` with a closed action enum (`openWebsite`, `openApplication`, `openFolder`), strict unknown-field rejection at request and action-argument levels, bounded request/URL/identifier sizes, conservative HTTP(S) URL validation (including credential, scheme, host, port, control-character, backslash, and percent-escape checks), risk-tier metadata, and display-only preview data. The module contains no OS executor and is not exposed as a Tauri command. Unit tests cover valid inputs, malformed/hostile URLs, unknown actions/fields, path/command injection attempts, and size limits.

**Security boundary remains closed:** This layer does not create permissions, approvals, tokens, persistent settings, or dispatch actions. Application IDs and folder scope IDs are identifiers only; resolution to installed applications and user-picked canonical folders is a later separately reviewed milestone.

## Application launching and safe PC control — implementation status update (2026-12-01)

The safe PC-control implementation has advanced beyond the earlier typed-validation-only baseline. The native Rust broker now enforces the master PC Control permission, separate action-family permissions, exact-action short-lived one-use approvals, and a final permission check at consumption. The user-facing flow supports website opening, user-selected scoped folders, and application launching through a bounded OS application catalog. Application launches are bound to opaque catalog IDs and revalidated against current canonical launcher metadata and a bounded fingerprint immediately before native dispatch.

Platform adapters use Linux GIO desktop entries, Windows ShellExecute on the discovered Start Menu shortcut, and macOS Launch Services. Deterministic adapter tests cover Linux missing/mismatched entries and GIO errors, Windows ShellExecute error return codes, and macOS invalid file-URL / Launch Services failures. Run #472 passed these adapter tests, the Rust test suite, frontend build and packaging on all three hosted platforms. These tests do not open applications during CI. Run #473 again passed Windows and macOS, and Linux compilation plus Rust tests, but its Debian packaging step encountered a checksum mismatch while downloading Tauri's external GStreamer asset. The CI packaging step now retries only that exact checksum-mismatch failure up to three times; checksum verification remains enforced, and all other packaging failures still stop immediately.

The application-selection and confirmation UI now explicitly warns that Windows shortcuts and Linux desktop entries may carry their own launch targets and arguments. midSunday does not inspect or certify those target executables; users should approve only entries they trust.

**Physical validation remains mandatory.** Hosted CI proves compilation, automated logic tests and packaging only. It does not prove that applications launch correctly on physical Windows 10/11, specific Linux desktop environments or macOS. Launcher fingerprints detect metadata changes; they are not executable trust verification, code-signing validation or a complete defence against filesystem replacement races. Windows shortcut targets and Linux desktop-entry launch configuration are interpreted by the operating system and must be treated as a separate trust boundary.

## Scoped read-only file discovery — initial native foundation (2026-12-01)

Added a Rust filename-catalog layer for a single canonical folder selected by the user. It performs case-insensitive filename search, returns relative paths and basic file/folder metadata only, skips symbolic links and special filesystem entries, refuses paths that resolve outside the selected root, and caps traversal at four directory levels and 500 entries. Search results are deterministic and do not expose absolute paths. Unit tests cover root scoping, symlink exclusion on Unix, traversal/absolute/alternate-separator rejection, invalid roots, query bounds, and the hard entry limit.

**Deliberate boundary:** This is not yet connected to a Tauri command or UI, is not model-callable, and does not read file contents, index file contents, modify files, or execute anything. The relative-path validator is preparatory only. A content-reading implementation must separately review race-resistant no-follow file opening on each OS before it is exposed.

## Scoped filename discovery — permission, native command and user-facing search (2026-12-01)

Added a separate device-local File discovery permission under PC Control. It defaults off, remains independent of the Open selected folders action, and older settings files load with the new permission disabled. The native Tauri command requires both the PC Control master switch and this specific permission, resolves only the active in-memory folder scope, rejects empty/oversized queries, and runs bounded filename search off the UI thread. The existing native folder picker can register a scope when either Open selected folders or File discovery is explicitly enabled.

The Settings panel now exposes the separate permission. The PC Control panel provides a manual filename search and displays only relative paths, names, entry type and file size, with the native 500-entry/four-level limits visible. Results are not passed to the AI model.

**Boundary:** This remains filename and metadata discovery only. No file contents are opened, read, indexed, modified, executed, or uploaded. Content reading remains blocked until race-resistant no-follow opening has been separately reviewed for Windows, Linux and macOS.

## Capability-based no-follow file opening foundation (2026-12-01)

Added `cap-std` and `cap-fs-ext` directory capabilities. A selected folder is now opened and pinned in memory for the session; a new internal native helper validates a relative path, opens every intermediate directory without following symlinks, and opens the final regular file read-only with no-follow semantics. The helper is not exposed through Tauri and is not used by the UI or model. Tests cover read-only access, directory/traversal/missing-path rejection, final and intermediate symlinks, and continued access to the originally selected directory if its path is replaced after selection.

**Boundary:** This is a security foundation only. No file contents are exposed to the application UI or model. Bounded text preview remains a separate milestone requiring strict per-file and aggregate byte limits and further cross-platform validation.

## Bounded text-preview engine foundation (2026-12-01)

Added an internal read-only preview primitive on top of the pinned directory capability and no-follow opener. It accepts only a narrow allowlist of text-oriented extensions, reads at most 64 KiB plus one detection byte, reports whether content was truncated, avoids cutting a UTF-8 character at the boundary, and rejects invalid UTF-8 and binary control bytes. The preview is produced only from the already-open read-only file handle; the helper does not reopen paths, write files, execute content, persist content, or contact the network.

Regression tests cover ordinary text, oversized input and truncation, UTF-8 boundary handling, NUL/binary data, invalid UTF-8, unapproved extensions, and traversal.

**Historical boundary:** At the time this primitive was introduced it was internal-only. The current implementation is connected to the separate default-off File preview permission, a manual per-file UI action, and a process-session aggregate budget as described below.

## Scoped manual text preview — permission and aggregate budget (2026-12-01)

The internal bounded text-preview primitive is now connected to a narrow native Tauri command and a manual per-file action in the PC Control panel. A separate device-local **File preview** permission defaults off and is independent of filename-only File discovery and Open selected folders. The command checks the PC Control master switch and File preview permission, resolves only the current in-memory selected-folder capability, and performs the read on a blocking worker.

The preview path retains the extension allowlist, no-follow directory-capability opening, strict UTF-8 validation, and binary-control rejection. It reads at most 64 KiB per file and no more than the remaining 256 KiB process-session aggregate budget. The aggregate budget is serialized across concurrent requests and is not reset by changing selected folders; it resets only when the application process exits. The UI displays the preview only after an explicit click, reports budget use and truncation, and offers a close control.

**Permission-revocation boundary:** Filename discovery and text preview re-check their independent opt-ins inside the blocking worker while holding the shared settings lock. Saving a permission change waits for any already-authorized bounded operation to finish; once the change is saved, later operations cannot start under the revoked permission. Discovery remains capped at 500 entries and preview remains capped at 64 KiB per file/256 KiB per process session. This serialization is automated-test covered; physical UX timing and filesystem race behaviour still require validation.

**Privacy boundary:** Previewed content remains in the explicit PC Control panel. It is not included in chat/model context, saved to memory or disk, uploaded, or executed. Sharing is an explicit separate action that rechecks the current permission and active folder scope, adds a framed excerpt to the editable chat draft, and still requires the user to press Send. Cross-platform CI does not replace physical validation of selected-folder behaviour and file handling on Windows 10/11, Linux, and macOS.

## Explicit file-excerpt sharing — user consent boundary (2026-12-01)

The PC Control preview panel now offers a separate **Add excerpt to chat draft** action. It rechecks the PC Control master switch and File preview permission before transferring the currently displayed preview. The content is wrapped as a JSON-encoded string with untrusted-data framing and added to the editable chat draft only. The user must review the message and press Send separately; only then does the content enter the local model prompt and local conversation history. The full message remains within the existing 32 KiB prompt cap, truncating at Unicode code-point boundaries when necessary.

This is an explicit two-step transfer, not automatic context access. Preview content is never silently included in model context, memory, uploads, or execution. The untrusted-data framing is defence-in-depth and cannot guarantee resistance to every prompt-injection attempt. Focused automated helper tests and physical end-to-end validation remain outstanding.

## File-excerpt sharing helper — automated regression coverage (2026-12-01)

Added a dependency-free test suite using Node 22's built-in test runner and TypeScript type stripping. Tests cover hostile marker/quote/backslash/newline content round-tripping through JSON, Unicode code-point truncation, UTF-8 prompt-byte limits with non-ASCII drafts, exact-cap acceptance, oversized framing rejection, and invalid arguments. The `npm test` script is now included in the Windows, Linux, and macOS workflow immediately after the frontend build and before Rust tests and packaging.

These tests validate helper behaviour only. They do not prove prompt-injection resistance or replace physical UI and end-to-end consent testing. Native permission-lease regression tests now cover the serialization of in-flight file operations against settings revocation.

## Model-memory evidence wording correction (2026-12-08)

The combined known-component figure includes verified-size on-disk GGUF tensor payload plus an estimated FP16 KV cache, but it does not measure model-weight residency in RAM or establish a minimum host-RAM requirement. The report now states this distinction explicitly, and the existing cross-platform regression assertion verifies the warning. This is a wording/documentation correction; no model-fit recommendation or runtime sizing behavior is introduced.

## Local generation performance telemetry foundation (2026-12-08)

Successful local responses now report elapsed time to the first non-whitespace streamed content, total generation-stream duration, and the number of Unicode scalar values received. The existing process-memory report remains alongside these measurements. The UI labels these values explicitly and warns that first-content latency is not a tokenizer-level first-token measurement and character counts are not token counts; no tokens-per-second claim is made. Automated tests cover empty/whitespace deltas, first-content capture, single-capture behaviour, and Unicode counting.

**Boundary:** This is preliminary per-generation telemetry, not the repeatable benchmark runner defined in docs/BENCHMARK-PROTOCOL.md. No benchmark-backed model recommendation, hardware tier certification, or physical-device result is claimed.

## Evidence-only model resource advisory (2026-12-08)

The Local Model Library now derives a non-binding advisory from the existing GGUF tensor analysis and current host-memory snapshot. It distinguishes unavailable readings, incomplete tensor evidence, a KV-cache estimate larger than available RAM, a known-component lower-bound warning, limited headroom, and a provisional snapshot. The UI presents an explanation and practical next step without selecting a model or changing settings.

This is not a benchmark-backed model recommendation or fit guarantee. Tensor payload is not measured resident RAM, GPU inventory does not prove runtime offload support, and runtime overhead, compute buffers, competing workloads, and physical-device performance remain unmeasured.

## Benchmark comparison integrity update (2026-12-08)

The local benchmark history view now compares only fully completed reports matching on verified model SHA-256, suite version, context length, and warm-up/measured repetition settings. Each compared case must contain the full configured measured sample count in both reports. Available metrics include median generation duration, first-content latency, end-to-end output-token rate, and peak sampled resident memory. Cancelled/partial reports and incomplete cases are excluded; missing optional metrics and zero-baseline percentage changes remain explicitly unavailable. This remains descriptive performance evidence, not a quality score, model-fit guarantee, or cross-device certification.

## Benchmark environment context foundation (2026-12-08)

New benchmark reports capture coarse local hardware context (OS name/version, CPU architecture/brand, logical and physical processor counts when available, and installed RAM). The context is persisted with local aggregate history and shown in Settings so users can see which machine produced each run. Hostnames, usernames, serial/device identifiers, filesystem paths, prompts, generated answers, raw samples, and process identifiers are excluded. The history database migrates safely to schema version 3; legacy entries remain readable with environment context unavailable. This is a descriptive foundation for later same-machine evaluation, not a model recommendation or hardware compatibility guarantee.

## Benchmark configuration comparability — configured CPU threads (2026-12-08)

New benchmark reports retain the configured llama.cpp CPU-thread setting alongside model identity, context length, repetition plan, and coarse hardware context. Benchmark reports now also capture the SHA-256 digest of the exact managed `llama-server` executable bytes when readable. History schema v5 migrates v1-v4 transactionally and retains legacy rows with runtime identity unavailable; local JSON exports and the history UI include the digest without exposing executable paths. Direct comparisons require valid matching model and runtime fingerprints. This identifies executable file contents only; it does not prove build provenance, linked-library identity, GPU backend/offload configuration, driver state, or authenticity. History schema v4 adds a nullable field with transactional migration from v1, v2, and v3; legacy reports remain readable with the setting unavailable. The history UI displays the setting, and comparisons refuse reports whose thread settings differ or where either setting is unavailable. `0` represents the runtime automatic/default setting; positive values are explicit configured thread counts. This does not measure actual OS thread scheduling. The metadata improves controlled comparisons but does not capture runtime binary version, GPU offload configuration, batch settings, or prove identical execution conditions.

## Benchmark runtime executable identity gate (2026-12-09)

Direct comparisons now additionally require the same valid SHA-256 digest for the `llama-server` executable bytes used by each report. Missing or mismatched runtime identity blocks comparison, and the history/report views display the digest prefix or its unavailable state. History schema v5 adds nullable runtime identity with transactional migrations from v1-v4; old reports remain readable and are not assigned invented fingerprints. The digest is not a signature and does not identify linked libraries, build provenance, GPU backend/offload, drivers, or operating conditions.

## Benchmark same-machine comparison gate (2026-12-08)

Direct benchmark comparisons now require complete, matching reported environment context in addition to matching model fingerprint, suite, context length, configured CPU threads, and repetition settings. The comparison is blocked when OS name/version, CPU architecture/brand, logical processor count, physical-core count, or installed RAM differ; missing required OS/CPU/logical-processor/memory fields also block it. The history UI explains the specific comparison exclusion rather than displaying a performance delta alongside a machine-mismatch warning. This is a conservative evidence gate, not hardware identity verification or proof that GPU, driver, power, thermal, background-load, or runtime-binary conditions match.

## Implementation status reconciliation — 2026-12-09 (supersedes older notes where they conflict)

This addendum reflects the current `main` source after benchmark batches #774–#853. Older dated sections above are retained as project history, not as the current status when they conflict with this update.

### Repeatable local LLM benchmark

- The fixed, versioned six-case synthetic suite is executable against the already-running local model, with bounded warm-up/measured repetitions, exclusive runtime coordination, progress, cancellation, and partial-run reporting.
- Completed aggregate reports are stored in a separate local SQLite history with a 30-report retention cap. Prompts, generated answers, raw samples, conversation history, saved memory, executable/model paths, and process identifiers are excluded.
- Explicit local JSON export/import is implemented with versioned format and validation. Import merges without overwriting duplicate reports and rejects malformed, oversized, unsupported, or out-of-range data.
- Reports retain model and llama-server SHA-256 identities, configured CPU threads, coarse machine context, and GPU inventory evidence where supported.
- Same-model and cross-model comparisons require completed reports, valid identities, matching runtime, reported machine context, GPU inventory, suite version, context, CPU-thread setting, and repetition plan. Compared cases require full measured samples.
- Comparison output includes observed ranges/sample counts, generation duration, first-content latency, end-to-end output-token rate, peak resident memory, and peak virtual memory when available. Missing observations remain unavailable. Direction summaries are per metric; there is no blended score or overall model winner.
- Imported/comparison evidence is guarded against unsupported suite/case IDs, incomplete completed reports, inconsistent counts, malformed ranges, fractional/unsafe integer measurements, and negative memory observations.
- Local history reads revalidate persisted report metadata and every non-empty evidence set with the same validator as save/import before display or export. Corrupted IDs, counts, sample ranges, or completed-suite coverage are rejected without deleting the stored row; summary-less legacy entries remain visible but carry no comparison evidence.

**Evidence boundary:** This benchmark implementation is a repeatable local measurement tool, not a quality evaluator or hardware certification. The synthetic prompts do not establish Urdu quality. No representative physical-machine results have yet been recorded or independently reviewed.

### Hardware inventory and advisory

- Cross-platform system snapshots include OS/architecture, CPU information and topology where available, installed/available RAM, storage capacity, process-memory observations, and conservative starting-profile guidance.
- Windows GPU inventory uses DXGI and can include dedicated/shared memory figures and process-local/non-local memory-budget observations. Linux and macOS currently report GPU adapter enumeration as unsupported; this is explicit and does not block startup.
- The Local Model Library analyses GGUF tensor metadata and context-dependent KV-cache estimates, then presents a non-binding resource advisory. It does not choose models, infer active GPU offload, or guarantee model fit.
- The opt-in System Monitor exposes local resource telemetry and bounded in-memory history. It does not collect hardware telemetry for remote upload by default.

**Remaining validation:** Compare reported values with physical Windows, Linux, and macOS machines and vendor tools; verify driver-specific GPU readings; run the benchmark on representative 4/6/8/16/32 GB systems; and record exact model/runtime/configuration evidence before making hardware-tier or model recommendations.

### Voice, PC control, and release readiness

Voice has three separate user-controlled microphone modes (Awareness, Voice Conversation, and Push-to-Talk), local Whisper transcription hooks, installed-system-voice discovery/selection, and a connected local Voice Conversation reply cycle in code. Urdu/Roman Urdu accuracy and natural Urdu speech output are not certified; physical device, permission, interruption, long-session, and native-speaker evaluation remain required.

Safe PC control has a permission broker, action-specific consent, scoped folder/file workflows, and platform launch adapters in code. Hosted tests do not prove real application launch behaviour or close all filesystem race and launcher-trust questions.

midSunday remains an active prototype, not a release-ready product. Restore remains unavailable to users; signing, update/distribution, licence clearance, physical validation, and support readiness remain release blockers.

## Benchmark legacy-history portability — 2026-12-10

Summary-less legacy history entries remain readable and exportable, and versioned JSON import now preserves them without fabricating measurements. Any non-empty imported evidence still passes the full current validator. The comparison selector excludes legacy rows unless all six supported case summaries are present, so a completed status or matching fingerprint alone cannot make an evidence-free row a baseline. Re-importing an exported legacy row is idempotent; it remains visible but is not comparison evidence.

## Benchmark baseline selector integrity — 2026-12-10

The saved-history baseline selector now uses the same comparison engine as the rendered same-model and cross-model result. A report is offered only when the selected pair passes all comparison gates, including verified model/runtime identity, complete evidence, reported machine and GPU inventory, context length, configured CPU threads, and repetition settings. Incompatible reports remain visible and searchable in history, but are not offered as baselines that would immediately produce an unavailable-comparison message. This changes selection guidance only; it does not alter measurements, stored reports, or comparison rules.

## Benchmark baseline exclusion clarity — 2026-12-10

The saved-history comparison selector explains why a selected report cannot be compared and groups the authoritative reasons that other reports are excluded. This makes strict baseline eligibility understandable without hiding or deleting reports, fabricating missing evidence, or weakening the comparison validator.

## Benchmark comparison selection lifecycle — 2026-12-10

Saved comparison selections are reconciled whenever local history is refreshed or cleared. A selection survives only if the current and baseline reports still exist and pass the same authoritative comparability gate used by the comparison UI. Import and deletion flow through refresh, so stale report IDs are removed without altering report history.

### Batch #870 — safe benchmark timestamp precision
- Enforce JavaScript-safe integer bounds for report start/end timestamps at save, read, and import boundaries, and for export metadata during import.
- Reject unsafe timestamp values without partial imports or deletion of existing history; add native regression tests for save, import, and damaged stored rows.

### Batch #870 follow-up — regression fixture correction
- Keep the damaged-row timestamp fixture internally ordered (`completed_at >= started_at`) while testing the JavaScript-safe upper bound, so it reaches the intended read-time validation rather than the SQLite table constraint.

### Batch #872 — JavaScript Date-range benchmark timestamps
- Tighten benchmark timestamp validation to the inclusive JavaScript Date range, not merely the safe-integer range, because seconds are converted to milliseconds for display.
- Apply the bound consistently to report save, persisted history reads, and JSON import metadata.
- Add regression tests for the accepted upper boundary and out-of-range save/read behavior; preserve invalid stored rows and prevent partial imports.

### Batch #872/#873 follow-up — correct Date-boundary regression fixture
- The Date upper-bound test previously moved only the report start time while the shared report fixture sets completion to start + 1. That accidentally made the supposedly valid boundary report exceed the supported Date range.
- Construct the valid case one second below the limit so its completion lands exactly on the inclusive boundary; keep the next report one second beyond it to verify rejection.
- Exercise the export-metadata Date-range rejection with a value just beyond the Date boundary.

### Batch #875 — benchmark Date-boundary readback coverage
- Verify save and list round-trip a report whose completion timestamp is exactly the inclusive JavaScript Date maximum.
- Independently verify persisted start-time and completion-time values one second beyond that maximum are rejected during history reads.
- Confirm malformed rows remain stored and are not silently deleted; no runtime benchmark behavior or comparison rules changed.

### Batch #876 — import/export inclusive Date-boundary round-trip
- Verify import accepts report completion and export metadata at the inclusive JavaScript Date maximum.
- Verify the imported report remains readable and a subsequent export preserves the exact boundary timestamp.
- No benchmark measurements or comparison eligibility behavior changed.

### Batch #877 — bounded benchmark import reads
- Enforce the 1 MiB limit against the bytes actually read from the opened import file, not only its earlier metadata size.
- Add exact-limit and over-limit regression tests for the bounded reader.
- Keep the accepted JSON format and history semantics unchanged.

### Batch #878 — bounded PC-action approval lifecycle
- Limit the in-memory native approval broker to 128 unexpired pending previews.
- Reclaim expired approvals before accepting a new preview so abandoned entries cannot accumulate without bound.
- Surface a clear capacity message and test full-capacity rejection plus successful reuse after expiry.
- No new PC-control action or permission was added.

### Batch #879 — filename discovery memory bound
- Filename discovery no longer materializes every child of a selected directory before applying its 500-entry global scan cap. It retains only the lexicographically earliest entries that fit the remaining allowance, preserving deterministic results with bounded entry-retention memory.
- Regression coverage exercises a 600-file directory and verifies the 500-entry cap, truncation indicator, and deterministic first/last returned names.
- This limits retained directory-entry memory, not filesystem enumeration time; physical large-directory validation remains outstanding.

### Batch #879 follow-up — truncation overflow reporting
- Preserve a per-directory overflow flag when entries exceed the remaining scan allowance, including when a later lexicographically earlier entry replaces a retained entry.
- Apply the truncation flag after processing the bounded retained set so selected directories are still handled and the global scan limit remains enforced.
- Restore accurate truncation reporting for both the existing hard-limit test and the large-directory regression test.

### Batch #881 — fail-closed filename discovery I/O
- Propagate errors raised while iterating directory entries as an unavailable search result; do not silently omit entries and return a potentially misleading partial listing.
- Keep the existing bounded ordered retention, deterministic ordering, 500-entry/depth limits, and symlink/special-file exclusions.
- Automated cross-platform validation is pending workflow #881; hosted CI does not replace physical filesystem testing.

### Batch #882 — bounded application-menu metadata reads
- Linux desktop-entry discovery and current-entry revalidation use a capped UTF-8 reader; no more than 64 KiB plus one detection byte is consumed regardless of earlier file metadata.
- Reject oversized metadata and invalid UTF-8; add tests for the exact accepted boundary and rejection cases.
- The existing application count cap and non-execution of desktop-entry command lines are unchanged. Workflow #882 passed Windows, Linux, macOS, and Gitleaks; physical desktop validation remains separate.

### Batch #883 — founder-only licensing administration plan
- Record founder-only Admin dashboard access at launch, with owner-controlled addition and revocation of future authorized administrators.
- Specify least-privilege roles, strong administrator authentication, audit logging, separation from the desktop client, and a secure ownership-transfer process.
- This is planning only; the licensing service, dashboard, and sales infrastructure are not implemented.

### Batch #884 — bounded macOS application-bundle metadata reads
- Apply the existing 64 KiB plus one-byte detection limit to binary Info.plist fingerprint reads; do not trust a prior metadata-size check as the read bound.
- Share a bounded byte reader between binary bundle metadata and UTF-8 launcher metadata, and test exact-limit and oversized binary inputs.
- Preserve the existing application discovery and launch trust boundaries; physical macOS bundle validation remains outstanding.

### Batch #885 — fail-closed application catalog enumeration
- Propagate directory-entry iterator failures through Linux, macOS, and Windows application discovery instead of silently returning a potentially incomplete catalog.
- Keep streaming enumeration and the existing application-count cap; do not materialize complete directory listings to detect errors.
- Preserve the existing behavior for unavailable optional roots and per-entry metadata that cannot be safely inspected.
- Add a regression test proving an iterator error is surfaced rather than skipped.
- Physical desktop discovery validation remains outstanding.

### Batch #885 follow-up — preserve fallible discovery return types
- Correct the Linux and macOS maximum-application early exits to return the new `Result` type introduced by #885.
- Keep the 300-application cap and early-stop behavior unchanged.
- This is a compile-correctness follow-up; no discovery policy changed.

### Batch #902 — native preview-path depth parity
- Enforce a maximum of four parent directories plus one file component in the native preview path validator, matching the search traversal depth.
- Reject over-depth UI-supplied paths even when they bypass the visible search-result list.
- Add a regression test for the accepted deepest search/preview path and the rejected next level.
- Workflow #902 passed Windows, Linux, macOS, and Gitleaks; physical filesystem validation remains outstanding.

## Launch-readiness security scanning (planned)

Two independent CI workflows are required before public launch: (1) Gitleaks credential scanning across complete Git history/all fetched refs, and (2) a separate personal-data history scan for email addresses and international phone numbers in added repository-file content, excluding commit metadata and redacting findings. These are roadmap requirements, not yet verified implementation at this audit point. The scanner coverage is not a universal PII detector; address detection and other patterns require separately reviewed rules and tests. A real credential finding requires immediate revocation/rotation; history rewriting alone is insufficient.

## PC Control panel teardown and asynchronous lifecycle guard

The PC Control panel now invalidates outstanding folder-picker, approval, filename-search, text-preview, preview-sharing, application-catalog, and application-selection request identities when it unmounts. Late responses cannot update state or invoke the chat-draft sharing callback after teardown. A prepared one-use approval that arrives after teardown is cancelled immediately; an approval already visible at teardown receives best-effort native cancellation. An approval explicitly being consumed is not reported as cancelled if native execution has already progressed. The panel also clears its in-memory active folder-scope identity on teardown. These UI lifecycle guards do not cancel native filesystem work already executing, and hosted CI does not replace physical platform validation.

### Batch #921 — serialize overlapping PC Control operations
- Added separate synchronous operation slots for folder search, text preview, preview-to-chat sharing, application catalog refresh, and application selection.
- Kept unrelated operation families independent and retained existing request-ID and folder-scope stale-response checks.
- Added regression tests for simultaneous independent slots and isolated failure cleanup.
- Workflow #921 passed Windows, Linux, macOS, and Gitleaks.

## PC Control panel teardown lifecycle guard (2026-12-11)

The PC Control panel invalidates outstanding folder-picker, action-approval, file-search, file-preview, preview-sharing, application-catalog, and application-selection request identities when it unmounts. Late responses cannot update panel state or invoke the chat-draft callback. A prepared one-use approval that arrives after teardown is cancelled; a visible pending approval receives best-effort native cancellation. Native filesystem work already executing is not guaranteed to stop when the UI unmounts. The lifecycle change was verified in workflow #923, which passed Windows, Linux, macOS, and Gitleaks.

## Windows disposable-service cleanup verification (2026-12-11)

The Windows service probe now closes a successfully opened query handle and retries while the Service Control Manager propagates delete-pending state. Verification remains bounded to ten seconds and still fails if the service cannot be confirmed absent. Workflow #923 passed Windows, Linux, macOS, and Gitleaks.

## PC Control approval lifecycle serialization (2026-12-12)

The shared native action gate now serializes settings saves, request preparation, explicit approval, one-use consumption, cancellation, and final OS dispatch. This prevents those lifecycle transitions from interleaving with permission changes or each other. The gate fails closed if its mutex is poisoned. Workflow #928 passed Windows, Linux, macOS, and Gitleaks. This is a synchronization guarantee, not proof of physical desktop integration behaviour.

## PC application catalog identity binding (2026-12-12)

Opaque application IDs now bind both the canonical launcher location and its bounded metadata fingerprint. If a launcher changes and the catalog is refreshed, the replacement receives a different ID, so an earlier application ID cannot silently resolve to the changed entry. The regression fixture was corrected in #930 after #929 exposed literal newline characters in the Linux desktop-entry fixture. #930 passed Windows, Linux, macOS, and Gitleaks.

## macOS application bundle fixture correction (2026-12-12)

The macOS selection-validation test fixture now creates a regular file under Contents/MacOS so it satisfies the same structural requirements as a discoverable application bundle. This corrects the fixture-only failure observed in #931 without relaxing executable fingerprinting. Workflow #932 passed Windows, Linux, macOS, and Gitleaks.

## macOS application-bundle executable containment (2026-12-12)

The application catalog requires the canonical Contents/MacOS directory to remain within the canonical application bundle and fingerprints only regular, non-symlink entries directly inside it. Symlinked executable entries and directory-level escapes fail closed. Workflow #933 passed Windows, Linux, macOS, and Gitleaks. This is path-containment and freshness validation, not a code-signature or malware assessment.

## macOS application-bundle metadata containment (2026-12-12)

The application catalog rejects an external Contents directory and symlinked Info.plist metadata rather than following paths outside the canonical application bundle. Workflow #934 passed Windows, Linux, macOS, and Gitleaks. This path-containment check does not establish code-signing or application trust.

## macOS application-bundle executable metadata descriptor anchoring (2026-12-12)

Executable fingerprint collection opens the canonical bundle root, Contents, and Contents/MacOS through a descriptor-relative chain using no-follow directory opens. Candidate executable names are opened relative to the already-open MacOS directory with no-follow semantics; file type and identity/change metadata are read from the opened file descriptor rather than a separately resolved path. Existing bounds on directory entries, executable entries, filename bytes, and recorded path length remain enforced. This protects executable metadata collection against symlink and path-replacement redirection; it is still a freshness/containment control, not code-signature, notarization, malware, or trust validation. Workflow #935 passed Windows, Linux, macOS, and Gitleaks.

## macOS executable-directory descriptor-anchored enumeration (2026-12-12)

The executable metadata collector now enumerates Contents/MacOS through fdopendir/readdir on a duplicate of the already-open directory descriptor. Each discovered child is opened relative to that same stable descriptor with openat and O_NOFOLLOW, and metadata is read from the resulting file handle. Directory iteration errors fail closed rather than producing a partial fingerprint. Existing bounds on directory entries, executable files, filename bytes, and recorded path length remain enforced. Workflow #936 passed Windows, Linux, macOS, and Gitleaks.

## macOS executable-directory descriptor-anchored enumeration (2026-12-12)

The catalog enumerates Contents/MacOS using fdopendir/readdir on a duplicate of its already-open directory descriptor. Each discovered child is opened relative to that descriptor using openat with O_NOFOLLOW, and metadata is read from the opened handle. Directory iteration errors fail closed instead of producing a partial fingerprint. Workflow #937 passed Windows, Linux, macOS, and Gitleaks.

## macOS non-regular executable-entry rejection (2026-12-12)

A macOS regression test places a FIFO in Contents/MacOS and verifies executable metadata collection fails closed without blocking. Candidate files are opened with O_NONBLOCK before their opened-handle metadata is checked for regular-file type. Workflow #938 passed Windows, Linux, macOS, and Gitleaks.

## macOS executable metadata capacity and deterministic output (2026-12-12)

Regression coverage verifies that the executable metadata collector accepts the configured 32 regular-file limit, rejects an additional entry, produces stable sorted output across repeated enumeration, and rejects an empty Contents/MacOS directory. Workflow #939 passed Windows, Linux, macOS, and Gitleaks.

## macOS Info.plist bounded and nonblocking reads (2026-12-12)

Regression coverage verifies the exact 64 KiB Info.plist boundary and rejects larger metadata. A FIFO fixture verifies the descriptor-anchored, nonblocking Info.plist open rejects non-regular files before reading. Workflow #940 passed Windows, Linux, macOS, and Gitleaks.

## macOS same-path executable replacement regression (2026-12-12)

The application-catalog regression test now atomically replaces an executable at the same pathname with a different, equal-sized file and verifies that descriptor-derived filesystem identity/change metadata changes. The initial fixture had unequal file lengths and failed in #941; the fixture was corrected in #942 without changing product behavior. Workflow #942 passed Windows, Linux, macOS, and Gitleaks.

## macOS shared bundle-directory identity (2026-12-12)

The verified #946 change binds bundle-root identity to the opened root descriptor. Workflow #949 then changed fingerprinting so Info.plist and Contents/MacOS executable metadata are both collected relative to one shared open Contents directory descriptor; its regression test replaces Contents at the same pathname and confirms both collectors remain anchored to the original directory. Both workflows passed Windows, Linux, macOS, and Gitleaks.

## macOS Contents directory identity fingerprint (Batch #950)

The change adds the opened Contents directory's device and inode to the executable metadata fingerprint and tests same-path replacement with identical child-file contents. This is a filesystem freshness signal only. Workflow #950 passed Windows, Linux, macOS, and Gitleaks.

## macOS executable-directory identity fingerprint (Batch #951)

The pending change includes the opened Contents/MacOS directory's device and inode in the fingerprint. Its regression test moves the original directory aside, creates a new directory at the same path, and moves the exact original executable file into it. The executable's inode and bytes remain unchanged, so the test isolates directory identity. Workflow #951 passed Windows, Linux, macOS, and Gitleaks.

## macOS directory snapshot stability (Batch #952)

The descriptor-anchored Contents/MacOS enumeration now captures directory metadata before reading entries and compares it again after enumeration. It fails closed if directory identity, mode, size, or high-resolution modification/change timestamps differ, rather than accepting a potentially mixed snapshot. A regression test verifies that adding an entry changes the snapshot. The corrected final commit passed Windows, Linux, macOS, and Gitleaks in workflow #953; the earlier intermediate workflow #952 failed macOS.

## macOS full-bundle metadata snapshot stability (2026-12-12)

The Info.plist file descriptor and its initial metadata remain open through executable-directory enumeration. Before accepting the combined bundle fingerprint, the catalog rechecks the same Info.plist handle and the already-open bundle-root and Contents directory metadata snapshots. This catches observable Info.plist rewrites after its bounded read and directory mutations during the remainder of collection. Regression coverage verifies a same-size rewrite after the initial read invalidates the retained snapshot. Workflow #955 passed Windows, Linux, macOS, and Gitleaks; intermediate workflow #954 failed macOS because the test was missing a metadata extension import.

### 2026-12-12 — Batch #956: retain Info.plist descriptor through fingerprint assembly
- [x] Keep the opened Info.plist descriptor and initial metadata snapshot alive through combined fingerprint assembly.
- [x] Add regression coverage for a same-size rewrite after the bounded read.
- [x] Workflow #956 passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-12 — Documentation workflows #957–#958
- [x] #957 and #958 passed all four checks. #958 documented the #943 mapping and #942–#955 history; the omitted #956/#957 records were subsequently identified and reconciled in #961.

### 2026-12-12 — Batch #959–#960: retain executable descriptors through final stability validation
- [x] Retain the open Contents/MacOS directory and executable descriptors with metadata snapshots through final fingerprint stability validation.
- [x] Add a same-size executable mutation regression after enumeration.
- [x] #959 failed macOS because the compatibility wrapper and one test still expected the previous snapshot representation. #960 corrected both and passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-12 — Documentation workflow #961
- [x] Reconciled documentation through #960, including #956–#960 and the then-current tally. Workflow #961 passed all four checks.

### 2026-12-12 — Batch #962: compare ownership and hard-link metadata
- [x] Compare uid, gid, and link count as part of macOS descriptor metadata stability.
- [x] Add hard-link mutation regression coverage. Workflow #962 passed all four checks.

### 2026-12-12 — Batch #963–#965: complete metadata fingerprint and robust directory-mutation regression
- [x] Serialize device, inode, mode, uid, gid, link count, size, modification/change timestamps, filesystem flags, and birth time.
- [x] Replace the unreliable permission-bit mutation fixture with a directory-entry create/remove mutation.
- [x] Compare executable records independently of directory metadata in the shared-Contents test.
- [x] #963 and #964 failed macOS during metadata/test refinement; corrected workflow #965 passed all four checks.

### 2026-12-12 — Documentation workflow #966

### 2026-12-12 — Batch #967–#968: bind root and Contents metadata
- [x] Add a regression proving root and Contents directory metadata-only changes alter the bundle fingerprint. Workflow #967 passed all four checks.
- [x] Reconcile documentation through #967. Workflow #968 passed all four checks.

### 2026-12-12 — Batch #969–#970: bind Info.plist metadata
- [x] Retain and fingerprint the complete Info.plist metadata snapshot and test metadata-only changes.
- [x] Correct the fingerprint domain separator from v2 to v3 in #970. Both #969 and #970 passed all four checks.

### 2026-12-12 — Batch #971–#973: filesystem flags and birth time
- [x] Include macOS filesystem flags and creation-time fields in metadata comparison and serialization.
- [x] Add a flags-only metadata regression.
- [x] #971 and #972 failed macOS due to incorrect platform-specific metadata trait method/import usage; #973 corrected imports and passed all four checks.

### 2026-12-12 — Documentation workflow #974
- [x] Reconciled documentation through #973. Workflow #974 passed all four checks.

### 2026-12-12 — Batch #975–#976: flags-only regression and documentation
- [x] Verify Info.plist and executable filesystem-flag-only changes alter the fingerprint without content changes. Workflow #975 passed all four checks.
- [x] Record #974 and #975 separately in documentation. Workflow #976 passed all four checks.

### 2026-12-12 — Batch #977–#978: final post-serialization stability check
- [x] Move final descriptor stability validation after combined fingerprint serialization and immediately before accepting the result.
- [x] Add post-read and post-enumeration filesystem-flag mutation regressions. Workflow #977 passed all four checks.
- [x] Reconcile docs through #977. Workflow #978 passed all four checks.

### 2026-12-12 — Batch #979–#981: pathname-to-descriptor identity checks
- [x] Reopen and compare the canonical bundle-root and Contents path identities against retained descriptors; test same-path replacements. Workflow #979 passed all four checks.
- [x] Refine the Contents replacement test to refresh the still-open root metadata after child rename, isolating the intended check. Workflow #980 passed all four checks.
- [x] Reconcile docs through #980. Workflow #981 passed all four checks.

### 2026-12-12 — Batch #982–#985: bind Info.plist and executable paths to retained descriptors
- [x] Extend final validation to Info.plist, Contents/MacOS, and each executable path using descriptor-relative openat with O_NOFOLLOW.
- [x] Retain executable names with open descriptors and metadata snapshots to validate each pathname against its original object.
- [x] #982 and #983 failed macOS due to compile/test integration issues. #984 corrected a stale test call but its executable-path test failed early because rename updated ctime on the retained descriptor.
- [x] #985 refreshes the directory and retained executable descriptor metadata after rename, verifies the snapshot is stable, and then asserts that the replacement pathname is rejected. Workflow #985 passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-12 — Batch #987: reject symlink substitutions during final bundle validation
- [x] Add macOS regression coverage for symlink replacement of Info.plist, Contents/MacOS, and individual executable paths after the original descriptors have been opened.
- [x] Use byte-identical symlink targets so the tests verify no-follow pathname binding, not content differences.
- [x] Workflow #987 passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-12 — Batch #988: reject bundle-root and Contents symlink substitutions
- [x] Add macOS regressions replacing bundle-root and Contents paths with symlinks to separate, byte-identical fixtures.
- [x] Workflow #988 passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-12 — Batch #989–#990: descriptor-walk canonical macOS bundle paths

- [x] Walk each absolute path component from the filesystem root with descriptor-relative opens and `O_NOFOLLOW`, retaining each opened parent while resolving the next component.
- [x] Add macOS regression coverage proving a symlink substituted into an ancestor component cannot redirect the walk.
- [x] #989 exposed a missing macOS test-trait import; #990 corrected it and passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-12 — Batch #991: bind GGUF verification to an opened file
- [x] Read the GGUF header and calculate the SHA-256 fingerprint through the same opened file descriptor.
- [x] Compare metadata before and after fingerprinting and fail closed when the file changes during the read.
- [x] Add regression coverage proving pathname replacement after opening cannot redirect the fingerprint to a different file.
- [x] Workflow #991 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-12 — Batch #992: offload local model-catalogue operations
- [x] Run model registration, verification, and removal through Tauri blocking workers.
- [x] Preserve existing catalogue behaviour and map worker-join failures through the established error helper.
- [x] Workflow #992 passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-12 — Batch #993: background local database backup operations
- [x] Run local database backup creation in a Tauri blocking worker using a cloned shared store handle.
- [x] Run backup-file integrity verification in a Tauri blocking worker.
- [x] Preserve existing backup formats, validation, and user-facing error mapping.
- [x] Workflow #993 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-12 — Batch #994: conversation and saved-memory database responsiveness

- [x] Dispatch conversation and saved-memory database commands through the shared Tauri blocking-worker helper.
- [x] Preserve the existing SQLite operations and serialized store access.
- [x] Workflow #994 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-12 — Batches #995–#996: complete background execution for Awareness and profile database operations
- [x] Dispatch Awareness history, suppression, suggestion, item, and settings operations through the shared blocking-worker helper.
- [x] Dispatch user-profile reads and writes through the same helper.
- [x] Move conversation-analysis database reads and learned-item writes off async execution threads.
- [x] Correct the diagnostics health-check result handling after #995 exposed a redundant `Result` flattening; workflow #996 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-12 — Batch #997: background benchmark-history operations
- [x] Dispatch benchmark-history listing, save, delete, clear, import, and export through the shared Tauri blocking-worker helper.
- [x] Preserve existing report validation, SQLite operations, retention, and file-transfer behaviour.
- [x] Workflow #997 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-13 — Batch #998: background System Monitor sampling
- [x] Share the existing stateful System Monitor safely through `Arc`.
- [x] Dispatch live OS metric collection to Tauri's blocking-worker pool without changing the sampler or telemetry contract.
- [x] Workflow #998 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-13 — Batch #999: background PC application discovery and verification
- [x] Dispatch application-catalogue refresh and selected-application verification through Tauri blocking workers.
- [x] Share the catalogue safely through `Arc` while preserving launch-time validation and PC Control approval synchronization.
- [x] Workflow #999 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-13 — Batch #1000: background local file and process operations
- [x] Dispatch speech-model storage-folder changes and model selection through the shared blocking-worker helper.
- [x] Dispatch diagnostic report file creation and managed runtime process-memory sampling through blocking workers.
- [x] Preserve existing validation, file handling, and runtime snapshot semantics.
- [x] Workflow #1000 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-13 — Batches #1001–#1003: permission serialization, settings responsiveness, and microphone coordination
- [x] #1001 serializes PC folder-scope registration with permission changes and shares the session-only folder registry across worker clones.
- [x] #1002 moves Engine Settings and Companion Settings reads/saves, plus GGUF verification during runtime startup, to blocking workers.
- [x] #1003 serializes microphone privacy changes, mode transitions, and capture stops through one shared coordinator.
- [x] #1004 corrected the duplicate microphone test-module integration; Windows, Linux, macOS, and Gitleaks passed, verifying the combined #1003 implementation.


### 2026-12-13 — Batch #1006: speech lifecycle responsiveness
- [x] Dispatch speech-output stop and process-status inspection through the shared Tauri blocking-worker helper.
- [x] Dispatch speech-model download cancellation through the same helper without changing cancellation-token semantics.
- [x] Verify cloned speech-output manager handles observe the same lifecycle state.
- [x] Reconcile the microphone test correction from #1004 and verified PC Control worker work from #1005.


### 2026-12-13 — Batch #1007: PC Control approval responsiveness
- [x] Dispatch approval, one-use approval consumption, and preview cancellation through the shared blocking-worker helper.
- [x] Preserve gate serialization, request validation, permission checks, and broker behaviour.
- [x] Keep the approval-consumption command limited to validated display data; OS actions remain in the separately gated execution command.
- [x] Reconcile verified speech lifecycle changes from #1006.

### 2026-12-13 — Batch #1008: shared bounded settings-file persistence
- [x] Add shared bounded UTF-8 reads and same-directory atomic writes for Engine, Companion, and PC Control settings.
- [x] Preserve each store's existing size limits, validation, error messages, and domain-specific behaviour; add persistence regression tests.
- [x] Correct the shared module's visibility/imports after the initial #1008 test-target failure; workflow #1009 passed Windows, Linux, macOS, and Gitleaks, verifying the combined implementation.


### 2026-12-13 — Batches #1010–#1014: shared native blocking-worker execution

- [x] Standardize native command dispatch on the shared Tauri blocking-worker helper and apply it across System Monitor, audio, backup/restore, file discovery and preview, benchmarking, runtime, and Awareness operations.
- [x] Correct the System Monitor worker-result adaptation after #1011 exposed a return-type mismatch; #1012 passed all four CI checks.
- [x] Complete the remaining audio/backup and native worker paths in #1013–#1014; both passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-13 — Batches #1015–#1016: shared streaming file fingerprinting

- [x] Reuse one streaming SHA-256 implementation for local model, speech-model, and benchmark fingerprints.
- [x] Complete the GGUF compatibility-wrapper integration after #1015 failed; #1016 passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-13 — Batches #1017–#1018: bounded atomic catalogue and history I/O

- [x] Reuse bounded UTF-8 reads and same-directory atomic writes for benchmark-history import/export.
- [x] Apply the same shared persistence foundation to local GGUF and speech-model catalogues while retaining domain-specific limits, schema checks, and validation.
- [x] #1017 and #1018 passed all four CI checks.

### 2026-12-13 — Batches #1019–#1020: shared bounded JSON encoding

- [x] Introduce shared bounded pretty-JSON encoding for settings and catalogue persistence.
- [x] Correct the generic unsized-input compatibility issue exposed by #1019; #1020 passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-13 — Batch #1021: companion nickname foundation

- [x] Add a locally stored companion nickname, defaulting to Sunday, independently of the permanent midSunday product name.
- [x] Add nickname validation, backward-compatible settings loading, and the Companions-page editor.
- [x] Workflow #1021 passed all four CI checks.

### 2026-12-13 — Batches #1022–#1023: startup default and microphone-mode simplification

- [x] Add a fresh-install Launch at sign-in default while preserving existing installations' operating-system startup choice; startup does not launch a model, enable microphone capture, or connect to the internet.
- [x] Remove the separate Sleep/Wake control from the initial-release design; Awareness, Voice Conversation, and Push-to-Talk remain independently controlled behind the master microphone privacy gate.
- [x] Workflows #1022 and #1023 passed Windows, Linux, macOS, and Gitleaks.

### 2026-12-13 — Batches #1024–#1025: native fresh-install marker correction

- [x] Replace the unreliable browser-storage heuristic with a one-time native app-data marker and ignore transient instance/restore artifacts during existing-install detection.
- [x] Fail closed on marker/read errors and preserve existing operating-system startup preferences.
- [x] Correct the read-only Tauri command to be synchronous after #1024 exposed an async borrowed-state signature issue; #1025 passed all four CI checks.



### 2026-12-13 — Batches #1045–#1048: companion language and personality experience
- [x] Add saved reply-language preferences for Automatic, English, Urdu script, and Roman Urdu, and apply them to chat and Voice Conversation prompts.
- [x] Add Roman Urdu greeting templates and personality-aware first-launch greeting defaults.
- [x] Correct the #1046 greeting scope issue in #1047; #1047 and #1048 passed Windows, Linux, macOS, and Gitleaks.


### 2026-12-13 — Batch #1049: reliable custom-character deletion
- [x] Persist the native profile/settings removal before changing per-conversation character selections.
- [x] Add regression coverage for reassigning conversations from a deleted custom character.
- [x] Workflow #1049 passed Windows, Linux, macOS, and the repository secret scan.
