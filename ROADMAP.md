> **2026-12-16 verified Restore Worker read-error handling:** #1175 confirms transient Interrupted reads are retried and other output I/O failures are propagated rather than mistaken for EOF. Windows, Linux, macOS, and the repository secret scan passed.
>
> **2026-12-16 verified Restore Worker output draining:** #1174 retries interrupted reads and tests an 8 MiB child response while retaining only the bounded protocol prefix. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified Restore Worker response boundaries:** #1173 rejects malformed and oversized child responses and verifies bounded output retention. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified Restore Worker cancellation containment:** #1172 tests the escaped-descendant cancellation path on Unix and Job Object containment on Windows; cleanup is not reported as successful when a retained pipe prevents complete cleanup. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified native panic timestamp bounds:** #1170 shares the retention and future-skew constants between history and panic-notice validation; #1171 corrects the boundary-test fixture to a canonical report ID. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified bounded native panic notice selection:** #1168 inspects only the newest 4,096 markers and selects the latest valid marker in one pass; #1169 corrects the regression-test index matcher. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified diagnostic incident persistence:** #1167 validates incident code, canonical report ID, and occurrence timestamp before local-storage reads or writes; invalid incidents cannot be reported as successfully recorded. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified diagnostic entropy tests:** #1166 proves incident IDs use five-byte Web Crypto entropy when available and the non-security fallback when unavailable or throwing. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified diagnostic incident entropy:** #1165 centralises report-ID entropy generation, preferring Web Crypto and retaining a non-security fallback; UI call sites share the generator. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified diagnostic ID validation:** #1163 rejects trailing line terminators in canonical IDs and requires native panic markers to carry the native error code; #1164 corrects the synthetic test fixture. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified generated diagnostic IDs:** #1162 normalizes leading zeroes in generated Base36 report-ID suffixes and preserves the valid all-zero case. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified diagnostic incident IDs:** #1160 enforces canonical Base36 u64 bounds for both report-ID components; #1161 corrects the synthetic native-marker test fixture without weakening validation. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified diagnostic catalogue compatibility:** #1159 replaces unsupported own-property calls with a TypeScript-target-compatible check while retaining inherited-key protection and the #1158 regression tests. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified diagnostic recovery validation:** #1157 reuses one canonical report-ID validator across history, native-marker import, serialization, and panic-notice paths, and rejects noncanonical clear-cutoff metadata. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-16 verified recovery validation:** #1156 corrects the Node test-runner import for the shared native panic revision validator. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-15 native panic marker precision:** New native markers record Unix milliseconds, allowing Clear history to distinguish incidents created later in the same second. The native reader still accepts legacy whole-second records.

> **2026-12-15 diagnostic-history preservation:** #1146 distinguishes unreadable history from an empty list, prevents incident writes and native-marker imports from replacing malformed or unsupported history, and surfaces a privacy-safe unavailable state. All four CI jobs passed.

> **2026-12-15 native panic identifier validation:** #1139 aligns native log parsing with the frontend's bounded canonical Base36 ID contract. All four CI jobs passed.

> **2026-12-15 native panic report identity:** #1138 adds process identity to native panic report IDs and keeps existing legacy IDs readable. All four CI jobs passed.

> **2026-12-15 diagnostic-history clearing verification:** #1134–#1135 establish and document persistent native-marker suppression after Clear history; #1136 additionally suppresses pre-clear markers that had not yet been imported. Both #1136 and the #1137 documentation reconciliation passed Windows, Linux, macOS, and the repository secret scan.

> **2026-12-15 diagnostic-history bounds:** #1129 caps serialized input and normalization work; #1131 bounds append copying while reserving a slot for the new incident. #1129 was verified by #1130. #1131 and its first correction attempt #1132 failed; #1133 corrected the test assertion and passed all four CI jobs, verifying #1131.

> **2026-12-15 shared Diagnostics execution:** #1126 prevents overlapping manual health checks after a frontend timeout; #1127 extends the same native single-flight gate to startup checks. Both operations remain protected until native work actually finishes. All four CI jobs passed in #1126 and #1127.

> **2026-12-15 manual Diagnostics responsiveness:** #1123–#1124 move catalogue/runtime/settings inspection to the blocking-worker pool; #1125 adds a bounded UI wait and stale-response protection for manual checks. The frontend timeout does not cancel native work already running.
>
> **2026-12-15 startup runtime inspection:** #1122 moves runtime status snapshots and engine-settings reads onto the existing blocking-worker pool. This prevents a runtime/session lock wait from occupying a Tauri async executor thread; the frontend timeout still does not cancel the underlying native operation.
>
> **2026-12-15 model registration lookup:** #1121 keeps canonical model-path membership lookup on a blocking worker and verifies symlink aliases against the same registered path. All four CI jobs passed in #1121.
>
> **2026-12-15 startup model registration:** #1120 adds a metadata/path-only check that distinguishes registered, unregistered, unconfigured, and unavailable model-library states. It does not hash model contents or block use of an unregistered GGUF. All four CI jobs passed in #1120.
>
> **2026-12-15 startup diagnostics verification:** #1116–#1117 replace native free-form detail strings with frontend-owned guidance; #1118 protects retries, dismissal, and unmount from stale responses; #1119 bounds the UI wait to 15 seconds and provides retry after a stalled check. All four CI jobs passed in #1117, #1118, and #1119. The timeout does not cancel the native operation.
>
> **2026-12-15 diagnostics module review:** #1114 centralises diagnostic-code mapping and validates native health statuses against their contracts; #1115 corrects the missing test import. All four CI jobs passed in #1115.
>
> **2026-12-15 Windows diagnostic-log hardening:** #1112's first hard-link check used an unstable Rust API; #1113 uses stable `GetFileInformationByHandle` checks against opened handles for active logs and rotation entries. All four CI jobs passed in #1113.
>
> **2026-12-15 diagnostic reader hardening:** #1110 validates the diagnostics directory before panic-marker reads without creating it; #1111 corrects the rotated-marker test fixture. All four CI jobs passed in #1111.
>
> **2026-12-15 native diagnostic-log hardening:** #1108 adds Unix hard-link rejection for active and rotated logs; #1109 corrects the missing test-module trait import. All four CI jobs passed in #1109.
>
> **2026-12-15 diagnostics verification:** #1107 validates the complete native log rotation set before mutation and rejects linked rotated entries; regression tests confirm protected files and the active log remain unchanged. All four CI jobs passed.

> **2026-12-15 diagnostics verification:** #1106 rejects substituted diagnostic-directory symlinks and Windows reparse points before diagnostic log operations; regression tests cover symlink and regular-file substitutions. All four CI jobs passed.

> **2026-12-15 diagnostics verification:** #1105 hardens native log reads/writes against final-component symlinks and Windows reparse points, with regression coverage. All four CI jobs passed.

> **2026-12-15 diagnostics verification:** #1104 adds Unix regression coverage proving diagnostic report export rejects existing and dangling symlink destinations without changing or creating their targets. Windows, Linux, macOS, and the repository secret scan passed.

> **2026-12-15 diagnostics verification:** #1103 creates Unix diagnostic JSON exports with owner-only permissions (0600) from the initial file-creation operation and adds a regression test. Windows, Linux, macOS, and the repository secret scan passed. The export remains explicitly user-selected and reviewed; no automatic upload or telemetry is added.

> **2026-12-15 diagnostics verification:** #1100 adds read-only available-system-memory diagnostics to startup and manual health snapshots, including healthy/low/critical classification and available/total RAM in the reviewed report. #1100 exposed a missing Rust test-fixture field; #1101 corrected the fixture but exposed an incorrect expectation for clamped memory values. #1102 corrected that expectation and passed Windows, Linux, macOS, and Gitleaks. The check does not inspect running processes or make hardware/model-fit guarantees.

> **2026-12-14 diagnostics verification:** #1095 adds local incident-history search, severity filtering, and catalogue-only summary copy; #1096 adds expandable explanations and recovery guidance. Both passed Windows, Linux, macOS, and Gitleaks. #1097 adds the explicit app-owned diagnostic-folder opener; #1097/#1098 exposed an untyped optional opener argument, corrected in #1099, which passed all four checks. #1091/#1092 add and correct passive speaker availability checks; #1093/#1094 add and correct shared severity labels across diagnostic notices. Microphone and speaker checks remain passive; physical-device and OS permission validation remains outstanding.

> **2026-12-14 diagnostics verification:** #1088 and #1089 exposed two test issues in the new microphone diagnostic export: the Rust snapshot fixture omitted the new `audio_input` field, then the corrected JSON-key assertion used a non-serialized order. #1090 corrected the assertion and passed Windows, Linux, macOS, and Gitleaks. The microphone check remains passive and does not capture audio.

> **2026-12-14 startup diagnostics verification:** #1087 adds a delayed, non-blocking startup snapshot for database health, managed runtime state, configured server/model readiness, and app/model storage headroom. It uses file metadata and GGUF header readiness only; full registered-model SHA-256 verification remains manual. The startup check does not launch the engine or access the microphone. Workflow #1087 passed Windows, Linux, macOS, and Gitleaks. The broader startup-health checklist remains open for permissions, required application/runtime components, and physical-device validation.

> **2026-12-14 next-launch native panic recovery verification:** #1085 adds a next-launch notice for a validated, previously unseen content-free native panic marker. Its first workflow failed on TypeScript nullable-state narrowing in the asynchronous copy callback; #1086 corrects the capture and passed Windows, Linux, macOS, and Gitleaks. The notice does not claim to detect hard crashes or identify their cause.

> **2026-12-14 native panic marker retrieval verification:** #1082 and #1083 failed because the frontend supplied an event timestamp to a history recorder that did not yet accept it. #1084 adds the timestamp-aware history API, preserves the marker's original event time while applying retention against the current time, and passed Windows, Linux, macOS, and Gitleaks. Raw panic payloads and paths remain excluded; hard native crashes and forced termination remain planned.

> **2026-12-14 diagnostics verification:** Workflows #1079 and #1080 exposed a native diagnostic-log rotation test failure; #1081 passed Windows, Linux, macOS, and Gitleaks after correcting the rotation boundary and exercising both rotated files. The Rust panic marker remains content-free and bounded. The Diagnostics history now reads validated marker IDs/codes/timestamps from the local log. Hard native crashes and forced process termination remain planned.

> **2026-12-12 macOS bundle metadata fingerprint completion and workflow audit:** Workflow #966 verified the preceding documentation reconciliation; all four checks (Windows, Linux, macOS, Gitleaks) passed. Batch #967 adds explicit regression coverage that mutations to both the bundle-root and Contents directory metadata change the macOS bundle fingerprint, complementing the existing Contents/MacOS directory coverage; workflow #967 passed all four checks. Across workflows #942–#967 inclusive, 17 passed (#942, #943, #946, #949, #950, #951, #953, #955, #956, #957, #958, #960, #961, #962, #965, #966, #967) and 9 failed intermediate attempts (#944, #945, #947, #948, #952, #954, #959, #963, #964). Physical-device validation remains outstanding.\n\n> **2026-12-12 macOS bundle metadata fingerprint and run-audit reconciliation:** Batch #962 extends macOS descriptor metadata snapshots to include ownership and hard-link count and adds a hard-link mutation regression; workflow #962 passed Windows, Linux, macOS, and Gitleaks. Workflows #963 and #964 attempted to serialize complete metadata for the bundle root, Contents, and Contents/MacOS directories and add a directory-metadata regression, but both failed macOS: #963's permission mutation was not a safe/reliable test operation, and #964 exposed an existing shared-Contents test whose whole-byte comparison incorrectly treated expected directory timestamp changes after rename as a content mismatch. Corrected batch #965 retains the complete metadata fingerprint and replaces the brittle permission mutation with a temporary directory-entry mutation; the shared-Contents test compares executable records independently of directory snapshots. Workflow #965 passed Windows, Linux, macOS, and Gitleaks. Across workflows #942–#965 inclusive, 15 passed (#942, #943, #946, #949, #950, #951, #953, #955, #956, #957, #958, #960, #961, #962, #965) and 9 failed intermediate attempts (#944, #945, #947, #948, #952, #954, #959, #963, #964). Workflow #966 is the verification run for this documentation reconciliation and is not yet claimed as passed. Physical-device validation remains outstanding.\n\n> **2026-12-12 macOS bundle snapshot and workflow-audit reconciliation:** Batch #956 retains the opened Info.plist descriptor and metadata snapshot through complete bundle fingerprint assembly; workflow #956 passed Windows, Linux, macOS, and Gitleaks. Documentation workflow #957 passed all four checks but still described the audit only through #955. Documentation workflow #958 also passed all four checks and added the standalone #943 bundle-root mapping plus the #942–#955 run tally, but it did not yet reconcile #956 or #957. This entry repairs that chronology rather than rewriting those earlier commits. Batch #959 attempted to retain opened executable descriptors and metadata through the final fingerprint check, but its macOS build failed because the new snapshot return type was not adapted at the legacy wrapper and one test still compared the snapshot object with bytes. Corrected batch #960 adapts the wrapper and test, retains the opened executable directory/file descriptors and metadata snapshots through the final stability check, and adds a same-size post-enumeration executable-mutation regression. Workflow #960 passed Windows, Linux, macOS, and Gitleaks. Across workflows #942–#960 inclusive, 12 passed (#942, #943, #946, #949, #950, #951, #953, #955, #956, #957, #958, #960) and 7 failed intermediate attempts (#944, #945, #947, #948, #952, #954, #959). Workflow #961 is the verification run for this documentation reconciliation and is not yet claimed as passed. Physical-device validation remains outstanding.

> **2026-12-11 roadmap reconciliation:** Batch #890 pins selected-folder filename discovery to the session directory capability; #894 resolves its shared generic metadata test-inference regression. Workflow #895 passed Windows, Linux, macOS, and Gitleaks. Batch #895 strengthens bounded-preview regression coverage for byte limits, malformed/binary data, UTF-8 boundaries, symlinks, failed-read accounting, and concurrent aggregate-budget enforcement. Batch #896 passed all four CI checks and serializes file discovery/preview with permission updates so revocation cannot race active background work. Batch #897 passed all four CI checks and adds a global 4,096-entry iterator-work cap to selected-folder discovery, in addition to the 500-entry result cap. Batch #898 passed all four CI checks and adds a 128-request process-session cap for text previews alongside the 256 KiB byte cap. Batch #899 passed Windows, Linux, macOS, and Gitleaks; it binds asynchronous search and preview results to the exact active folder-scope ID, discarding late responses after a folder replacement. Workflow #900 also passed all four jobs and reconciled the documentation audit; no product requirement or implementation scope changed. Physical-device validation remains outstanding.

> **2026-12-11 roadmap reconciliation:** Workflow #888 passed Windows, Linux, macOS, and Gitleaks. Batch #889 hardens user-selected folder filename discovery: metadata and canonical-path access failures now fail closed, while entries that disappear during scanning remain safely skippable. No file contents are exposed by filename search, and physical-device validation remains outstanding.

> **2026-12-11 roadmap reconciliation:** Workflow #886 passed Windows, Linux, macOS, and Gitleaks after correcting the application-discovery fallible early-return types. Batch #887 extends fail-closed application discovery to unreadable roots and per-entry metadata failures; only genuinely absent optional roots are skipped. This is catalog completeness/error handling, not a claim that discovered applications are trusted.

> **2026-12-11 roadmap reconciliation:** The repository is verified through Batch #882 (workflow #882 passed). The internal licensing plan now records the approved founder-only Admin dashboard at launch, with a controlled path to add authorized administrators later. This is a planning decision; the licensing service and Admin dashboard are not implemented yet.

> **2026-12-10 engineering note:** Batch #863 makes the benchmark baseline selector offer only reports that the comparison engine confirms are actually comparable. Same-model and cross-model candidates must pass the complete runtime, machine/GPU inventory, context, CPU-thread, repetition, and evidence gates; incompatible reports remain in history with their measurements but are no longer misleading selector choices. No benchmark measurements or stored data are changed.

> **2026-12-10 engineering note:** Batch #862 makes the frontend benchmark comparison gate verify the exact six supported case IDs, not merely a summary count. Duplicate, unknown, or missing case identities remain visible in history but cannot be used as either the current report or a comparison candidate. This mirrors the Rust history validator and adds defense-in-depth regression coverage; no measurement or comparison metric behavior changes.

> **2026-12-10 engineering note:** Batch #857 makes benchmark-history reads apply the same evidence validator used by report saving and JSON import. Stored metadata, sample counts, case identities, metric ranges, and completed-suite coverage are checked before display/export; malformed records remain on disk for recovery. Summary-less legacy entries remain visible but carry no comparison evidence. Regression tests cover corrupted case IDs, metric ranges, run metadata, and preservation of rejected rows.

> **2026-12-10 engineering note:** Batch #856 aligns Rust benchmark-history save, import, and read validation with JavaScript's safe-integer boundary. All metric summaries and peak resident/virtual-memory observations must remain within ±(2^53−1) (and are non-negative); malformed values are rejected before persistence or display. Regression tests cover the exact boundary, oversized values, atomic import rejection, and preservation of malformed stored history. No benchmark measurement or privacy scope changes.

> **2026-12-09 engineering note:** Batch #854 reconciles the implementation-status, hardware-intelligence, and benchmark-protocol documents with the current source. It records the implemented local benchmark history/import-export and same-/cross-model evidence gates, Windows-only DXGI GPU inventory, explicit unsupported GPU enumeration on Linux/macOS, and remaining physical-validation/release blockers. No capability claim or runtime behaviour is changed.

> **2026-12-09 engineering note:** Batch #853 hardens benchmark comparison evidence validation. Metric summary values must be safe integers, and both resident and virtual-memory observations must be non-negative safe integers; malformed fractional or out-of-range imported/report data is excluded rather than compared.

> **2026-12-09 engineering note:** Batch #852 exposes the already-collected peak virtual-memory observation in benchmark history and same-/cross-model comparisons. Resident and virtual memory remain separate measurements; missing values stay unavailable, and no blended score or model-fit claim is introduced.

> **2026-12-09 engineering note:** Batch #850 prevents unusable benchmark comparison choices. The selector now requires valid lowercase SHA-256 fingerprints for both the model and llama-server runtime, and baseline choices must use the same verified runtime fingerprint. Legacy reports missing runtime identity remain visible but are not offered as comparison candidates; the existing full comparison gates remain authoritative.

> **2026-12-09 engineering note:** Batch #849 limits benchmark comparison baseline choices to fully completed reports with verified model fingerprints. Cancelled/failed partial observations remain visible in history but are no longer offered as comparison candidates; the selected report must also be completed. Regression tests cover incomplete current and baseline reports.

> **2026-12-09 engineering note:** Batch #847 replaces automatic all-pairs benchmark comparison rendering with an explicit per-report baseline selector. Users can inspect one same-model or cross-model comparison at a time; strict comparison eligibility and separate per-metric evidence remain unchanged.

> **2026-12-09 engineering note:** Batch #845 requires every completed benchmark report to contain evidence for all six supported suite cases. Local saves/imports and same-/cross-model comparison validation reject incomplete case coverage; cancelled/failed reports may retain genuinely partial case evidence.

> **2026-12-09 engineering note:** Batch #843 restricts benchmark evidence to the explicitly supported suite version and its six stable case IDs. Local saves, imports, and same-/cross-model comparisons reject unknown suite/case identifiers instead of treating arbitrary imported labels as comparable measurements.

> **2026-12-09 engineering note:** Batch #842 makes malformed-run-count fixtures satisfy the comparison's initial completion gate, so the tests reach and verify the dedicated evidence validator. Fractional/unsafe counts remain invalid; production validation is unchanged.

> **2026-12-09 engineering note:** Batch #841 aligns benchmark comparison regression tests with validation order: fractional completed-run counts are tested as incomplete runs, while malformed metadata assertions target the dedicated evidence validator. No validation rules were relaxed.

> **2026-12-09 engineering note:** Batch #840 corrects benchmark comparison regression fixtures exposed by #839. Repetition-setting tests now keep run totals internally consistent, and incomplete-run rejection remains covered by its dedicated test rather than being duplicated as malformed metadata.

> **2026-12-09 engineering note:** Batch #839 strengthens same-model and cross-model comparison evidence checks. Completed reports must now have safe, internally consistent run counts matching the six-case suite and configured repetitions, bounded context length, valid CPU-thread settings, and a non-empty bounded suite version. Added regression coverage for malformed and out-of-range metadata.

> **2026-12-09 engineering note:** Batch #838 improves benchmark range-strip interpretation with an explicit min–max/median legend and visible shared-axis endpoints, formatted in the metric's own units. The comparison remains descriptive and does not imply statistical significance.

> **2026-12-09 engineering note:** Batch #837 connects the new benchmark comparison range-geometry tests to the desktop-shell test command, so CI executes them on Windows, Linux and macOS. It also hardens range input validation and covers missing/malformed ranges, invalid sample counts, out-of-range medians, zero-width observations and overlapping distributions.

> **2026-12-09 engineering note:** Batch #836 adds shared-scale visual range strips for baseline/current benchmark observations, retaining the textual medians, min/max values and sample counts. The median marker and observed min–max band are descriptive only; the display does not imply confidence intervals, statistical significance, or a performance guarantee.

> **2026-12-09 engineering note:** Batch #835 expands benchmark comparison output to retain and display each report's observed minimum/maximum and sample count alongside its median and percentage change for generation time, first-content latency, and end-to-end output rate. Peak sampled resident memory shows both raw values. Ranges are descriptive observations, not confidence intervals or statistical significance claims.

> **2026-12-09 engineering note:** Batch #795 adds a separate cross-model benchmark comparison for distinct verified model files, requiring matching reported machine context, llama-server executable fingerprint, context, CPU threads, suite and repetition settings. It reports performance observations only; it does not rank all models, evaluate answer quality, guarantee model fit, or change the active model.

> **2026-12-09 engineering note:** Batch #794 adds the SHA-256 fingerprint of the managed llama-server executable to benchmark reports and local history. Comparison now requires matching verified executable bytes; the path and process ID remain private and are not persisted. Legacy reports remain readable but cannot pass the new runtime-identity gate.

> **2026-12-08 engineering note:** Batch #787 hardens same-model benchmark comparisons against duplicate case IDs, non-finite or negative metrics, inconsistent min/median/max ranges, invalid sample counts, and malformed optional evidence. Invalid reports are not compared; partial optional metrics remain explicitly unavailable. This is evidence validation, not model-quality scoring or hardware certification.

> **2026-12-08 engineering note:** Batch #777 adds private on-device benchmark history in a separate versioned SQLite database, with durable transactions, a 30-report cap, and refresh/delete/clear controls. Only aggregate summaries and safe metadata are stored; prompts, generated answers, raw samples, conversations, and local paths are excluded. Model-identity-aware comparison and physical-device validation remain outstanding.

> **2026-12-08 engineering note:** Batch #776 adds the Settings → Local AI engine benchmark panel with progress, cancellation, and per-case metrics.

> **2026-12-08 engineering note:** Batch #775 adds exclusive execution of the fixed local benchmark suite with bounded repetitions, progress events, cancellation, and partial reports.

> **2026-12-08 engineering note:** Batch #771 adds llama.cpp tokenizer-reported prompt/completion/total token usage when the server supports streaming usage metadata, plus a completion-token rate divided by full wall-clock stream duration. This is an end-to-end rate, not pure decode throughput; physical-device validation remains outstanding.

> **2026-12-08 engineering note:** Batch #770 adds local generation telemetry for first visible content latency, complete stream duration, and Unicode response-character count alongside existing process-memory sampling. It explicitly does not infer tokenizer-level first-token latency or tokens/second; repeatable benchmark execution and physical-device validation remain outstanding.

> **2026-12-08 engineering note:** Batch #769 clarifies that the combined known tensor-payload and KV-cache figure does not measure model-weight residency in RAM and is not a model-fit guarantee. The existing regression test now matches this explicit limitation; no recommendation or runtime sizing behavior changes.

> **2026-12-08 engineering note:** Batch #755 adds a child-process interruption test after the verified restore candidate has been copied into the live SQLite connection but before candidate verification. The persistent recovery marker must block a fresh process, and the encrypted pre-restore archive remains available. Restore remains unavailable to users.

> **2026-12-08 engineering note:** Batch #754 exhausts all 65,536 possible ACL AceCount values against a fixture with exactly eight physically fitting ACE headers; only counts from zero through eight are accepted. Production Restore remains unavailable.

> **2026-12-08 engineering note:** Batch #752 exhausts every WORD value for ACL declared size and ACE declared size; only complete DWORD-aligned extents within the available storage are accepted. Production Restore remains unavailable.

> **2026-12-08 engineering note:** Batch #751 fixes the #750 test fixture reset so the exhaustive reserved-field matrices run with a supported ACL revision. Production Restore remains unavailable.

> **2026-12-08 engineering note:** Batch #750 exhausts all values of both reserved ACL metadata fields (256 Sbz1 byte values and 65,536 Sbz2 word values); only zero is accepted. Production Restore remains unavailable.

> **2026-12-08 engineering note:** Batch #749 exhausts all 256 ACL revision byte values in the native structural parser contract test; only ACL_REVISION and ACL_REVISION_DS are accepted. Production Restore remains unavailable.

> **2026-12-08 engineering note:** Batch #747 exhausts the complete one-byte ACE flag and ACE type domains in native contract tests. Only the two exact inheritance policies and the simple allow-ACE type are accepted; production Restore remains unavailable.

> **2026-12-08 engineering note:** Batch #745 extracts and exhaustively tests the required security-descriptor control predicate: all eight combinations of DACL-present, DACL-protected, and self-relative bits, optional DACL metadata flags, and supported/unsupported revisions. Existing API-backed descriptor fixtures remain in place; production Restore remains unavailable.

> **2026-12-08 engineering note:** Batch #744 corrects the self-relative descriptor regression fixture: clear the DACL protection flag before MakeSelfRelativeSD copies the control bits, so the negative test actually represents an unprotected descriptor. The validator itself was already rejecting that state; production Restore remains unavailable.

> **2026-12-07 engineering note:** Batch #743 fixes the Windows SDK portability issue in the unsupported-revision descriptor test by mutating the revision byte through a byte pointer, without relying on an unavailable relative-descriptor typedef. Validator behavior and authorization policy are unchanged; production Restore remains unavailable.

> **2026-12-07 engineering note:** Batch #728 makes directory ACL diagnostics validate the full ACE sequence once before reading bounded headers; malformed ACLs are reported without further ACE reads or SID dereferences. Production Restore remains unavailable.

> **2026-12-07 engineering note:** Batch #727 validates complete ACL entry sequences and requires ACE pointers to match declared entry boundaries; synthetic tests cover revision/count/layout and interior-pointer failures. This remains disposable probe hardening; production Restore remains unavailable.

> **2026-12-07 engineering note:** Batch #723 makes staging ACL diagnostics defensive: it no longer dereferences ACE SIDs, reports bounded ACE metadata, and records retrieval/owner validation failures. Strict ACL acceptance remains in the dedicated verifier; production Restore remains unavailable.

> **2026-12-07 engineering note:** Batch #722 hardens read-back verification of the disposable SCM service-object DACL: exactly one non-inheriting SYSTEM and BUILTIN Administrators allow ACE, each with a bounded SID payload and exact SERVICE_ALL_ACCESS mask; production Restore remains unavailable.

> **2026-12-07 engineering note:** Batch #704 verifies that each disposable local account resolves to a valid user SID, that its LogonUserW token carries that exact SID, and that the intended and unrelated test accounts have distinct SIDs. Synthetic checks cover mismatch and duplicate rejection; production Restore remains unavailable.

> **2026-12-07 engineering note:** Batch #703 restores the `SID_NAME_USE` declaration required by the disposable Windows service probe's account SID lookup after #702's account-ownership change. This is a narrow Windows compile correction; production Restore remains unavailable.

> **2026-12-06 engineering note:** Batch #695 adds scoped LocalFree ownership for security descriptors and converted SID allocations in the disposable Windows service probe. Borrowed ACL/ACE pointers remain non-owning; production Restore remains unavailable.

> **2026-12-06 engineering note:** Batch #694 applies a dedicated FindClose-based owner to the remaining disposable peer-probe file-search handles. This is separate from CloseHandle-based owners and does not implement production Restore.

> **2026-12-06 engineering note:** Batch #689 scopes SCM manager/service handles used by the disposable service-access denial and deletion-verification probes. The main ServiceCleanup handles remain on their existing tracked finalizer path; production Restore remains unavailable.

> **2026-12-06 engineering note:** Batch #688 applies scoped ownership to the disposable Windows named-pipe server handle. The single pipe instance remains alive across its bounded sessions and is closed on both normal and exceptional exits; production Restore remains unavailable.

# midSunday — Complete Product & Development Roadmap

> **Product:** midSunday  
> **Descriptor:** AI Personal Companion  
> **Roadmap version:** 0.1  
> **Status:** Active prototype / feature development; see [current implementation status audit](docs/IMPLEMENTATION-STATUS.md) for implementation evidence and validation boundaries; roadmap reconciled through verified workflow #1077  
> **Repository:** `Friday-AI-Personal-Assistant/midSunday`  
> **Last updated:** 2026-12-13  
> **Decision rule:** User-confirmed requirements are binding. Technical choices in this roadmap are proposals until validated and approved.

This document is the long-term project map and recovery reference for midSunday. It is deliberately comprehensive so development can continue even if a ChatGPT conversation is lost, corrupted, or moved. Update this file whenever scope, decisions, priorities, or completion status change.

> **Implementation-status authority (2026-11-29):** Historical checkbox totals and older status statements in this roadmap are not a reliable completion percentage. Use [docs/IMPLEMENTATION-STATUS.md](docs/IMPLEMENTATION-STATUS.md) for the audited state of the current application. That audit distinguishes implemented code from physical-device validation and release readiness. Reconcile older duplicate or contradictory checklist entries as part of roadmap maintenance.

> **2026-12-06 engineering note:** Batch #687 applies scoped ownership to staging-marker and peer-file handles in the disposable Windows service probe. FindFirstFile handles continue to use FindClose. The batch does not implement production Restore.

> **2026-12-06 engineering note:** Batch #686 corrects Windows-only C++ handle-wrapper call sites discovered by #685's CI compile. The named-pipe client RAII change remains test-harness-only until all CI checks pass; it does not implement production Restore.

---

## 1. Product vision

midSunday is an independent, customisable desktop AI companion. It should feel approachable and personal while remaining useful as an assistant. Its core experience should work locally and offline wherever technically practical. Internet-dependent features must be clearly identified and optional.

midSunday is its own product, brand, codebase, interface, character system, and roadmap. FRIDAY is a separate project. We may inspect FRIDAY for proven engineering patterns and reusable ideas, but we must not copy it wholesale or disrupt its development.

### Product principles

1. **Local-first and offline-capable:** Core chat, local models, local voice where supported, and local memory should not require a cloud account.
2. **No hidden costs:** No mandatory subscription, paid API, hosted backend, or developer-funded usage. Any optional cost must be disclosed before the user commits.
3. **User ownership and privacy:** Private conversations and memories stay on the device by default. No cloud transfer without clear, informed user action.
4. **Honest capability claims:** Hardware, language, voice, and offline claims must be tested and documented. A target is not a guarantee.
5. **Safe computer interaction:** The assistant must not execute arbitrary model-generated shell commands. Sensitive actions require explicit approval.
6. **Commercially viable licensing:** Every bundled engine, model, voice, font, image, icon, and other asset must have a documented licence compatible with the intended distribution.
7. **Modular and maintainable:** Components should be replaceable without rebuilding the entire product.
8. **Accessible and respectful companionship:** Characters may be warm and expressive, but must be transparent that they are AI and must not manipulate users or encourage unhealthy dependency.

---

## 2. Confirmed product direction

The following reflect decisions and priorities already expressed by the product owner:

- Product name: **midSunday** (exact casing).
- Product descriptor: **AI Personal Companion**.
- Independent product and repository, separate from FRIDAY.
- Cross-platform target: Windows, Linux, and macOS, using one shared application codebase and separate native builds. Windows remains the first feature and debugging priority.
- Windows compatibility target: Windows 10 and Windows 11. The initial supported Windows 10 baseline will be Windows 10 version 22H2, with earlier Windows 10 builds investigated and supported only when the selected Tauri/WebView2/runtime stack passes compatibility testing. Windows 11 supported releases will be tested as first-class targets. Windows 7 and 8/8.1 are not official targets.
- Offline/local operation is a central product requirement, not a marketing afterthought.
- Local chat, voice, memory, and carefully controlled PC interaction are intended core capabilities.
- Online capabilities, such as web, Google, and YouTube search, naturally require an internet connection.
- Optional cloud model providers / bring-your-own-key (BYOK) may be supported, but cloud use must never be mandatory.
- Local/free speech recognition and speech synthesis are preferred.
- Urdu is a high-priority language, including Pakistani Urdu and Roman Urdu / Urdu-English mixed speech. Multilingual text and voice are desired.
- Character/personality directions include best friend, girlfriend, boyfriend, mentor, professional assistant, and user-created/custom characters.
- The girlfriend personality may be warm, playful, and flirtatious, while remaining respectful, transparent, age-appropriate for adults, and free of manipulative dependency behaviours.
- A low-end **4 GB RAM** experience is an aspiration to investigate and benchmark, not yet a verified minimum requirement.
- Higher-memory profiles should offer better capability without excluding basic machines unnecessarily.
- No surprise costs, mandatory subscriptions, or unapproved paid services.

### API interfaces, credentials, and cloud-cost safeguards

The word **API** can describe two different things and must not be treated as synonymous with a secret key:

- An **API/interface** is a defined way for software components to communicate. A local interface used by midSunday to talk to a local llama.cpp server is not, by itself, a paid cloud service and does not require a provider secret key.
- A **secret API key / access token** is a credential that authorises access to an account or service. If stolen, it may allow unauthorised use and charges against the credential owner's account.

These are mandatory design and release requirements. This section records requirements; it does not claim that every safeguard has already been implemented or audited.

**Core product and local interfaces**

- Core chat, local model use, local memory, and local voice must not depend on a developer-owned paid API key, shared cloud account, or mandatory hosted backend.
- Local model communication should remain on the device. A local HTTP server (including a llama.cpp server, if selected) must bind to loopback by default; it must not expose an unauthenticated API to the LAN or internet.
- Validate local endpoint configuration and reject non-loopback destinations by default. Any advanced remote endpoint option must be a deliberate user choice with a clear security and privacy warning.
- A local API connection does not make a local model or runtime an internet service. Explain the distinction in user-facing documentation.

**Optional cloud providers and BYOK**

- Cloud model/provider integrations are optional, disabled by default, and never a prerequisite for core functionality.
- BYOK credentials belong to the user. Never embed developer, shared, or test secrets in source code, frontend bundles, desktop binaries, installers, default configuration, public repositories, release assets, test fixtures, logs, crash reports, or diagnostics.
- Store user-supplied credentials in the operating system's secure credential facility where supported (Windows Credential Manager, macOS Keychain, and an appropriate Linux Secret Service/keyring). Do not store them as ordinary plaintext settings or sync them in backups by default. Mask credentials in the interface and provide a clear disconnect/delete control.
- Before first use of a provider, identify the provider, explain what prompt/context/data will leave the device, link to relevant provider privacy/retention terms, and disclose that the provider may charge the user. Obtain explicit consent.
- Never silently fall back from a local model to a cloud provider, silently change providers, or enable a paid feature when local execution fails. Stop and explain the problem; let the user decide whether to enable an optional cloud route.
- Revoke and rotate any credential suspected of exposure. Removing a key from the latest source revision is not sufficient if it was ever committed: treat it as compromised and rotate it.

**If a midSunday-operated backend is ever introduced**

- It must be justified, optional where possible, and disclosed before use; it must not turn core offline functionality into a hosted dependency.
- Provider master keys must remain server-side and must never be shipped to desktop clients. Any proxy must authenticate clients, scope permissions, apply per-user rate limits and abuse controls, and enforce transparent usage quotas or spending ceilings.
- Do not promise zero cost or unlimited use for a service that can incur provider charges. Show limits and cost responsibility clearly before activation.

**Repository, build, and release safeguards**

- Run secret scanning on changes and before releases, and inspect distributable packages for accidentally bundled credentials. Use free CI-compatible scanning where practical.
- Keep example configuration limited to clearly fake placeholders; tests must not contain live credentials.
- Add automated checks for secret redaction, cloud-disabled defaults, no silent cloud fallback, local loopback restrictions, and explicit provider/cost consent as the corresponding features are implemented.
- Review provider terms, data handling, retention, and pricing before adding each integration. Document the decision and keep optional network features individually controllable.
- No analytics, telemetry, or other background data transfer by default. Any future diagnostics or telemetry must be disclosed, minimised, and separately opt-in.

### Proposed, not yet approved, technical starting points

These are candidates for research and benchmarking, not final decisions:

- Desktop shell: Tauri 2, Rust, React, TypeScript, and Vite.
- Local LLM runtime: llama.cpp with quantised GGUF models.
- Candidate small models: Qwen-family compact models (exact model/version to be selected after licence, language, quality, and memory testing).
- Local speech recognition: Vosk and/or whisper.cpp; Urdu quality must be tested before choosing.
- Local speech synthesis: Piper and/or Kokoro; runtime and voice licences require separate review.
- Local memory: SQLite.
- Search in the first release may open a browser search rather than depend on a paid search API.
- Local model loading should be resource-aware; avoid running multiple heavy engines simultaneously on low-memory machines.

---

## 3. Scope and release strategy

Build in vertical slices: each milestone should produce something testable. Do not attempt every advanced feature at once.

### Release stages

- **R0 — Product foundation:** Requirements, architecture, risk register, licensing policy, and recovery documentation.
- **R1 — Desktop shell:** Installable Windows application first, with Linux and macOS builds maintained in parallel where practical.
- **R2 — Offline text companion:** Local model integration, basic chat, conversation history, and resource controls.
- **R3 — Local memory:** User-controlled persistent memory, inspect/edit/delete/export, and privacy controls.
- **R4 — Voice companion:** Speech input/output, push-to-talk, interruption, device selection, and language testing.
- **R5 — Personalities and characters:** Character profiles, persona settings, visual identity, and customisation.
- **R6 — Useful assistant tools:** Safe allow-listed desktop actions, reminders, file assistance, and browser-based online search.
- **R7 — Reliability and public beta:** Installer, updates, recovery, security review, accessibility, telemetry policy, and beta testing.
- **R8 — Stable cross-platform release:** Release process, documentation, support policy, and commercial readiness for validated platforms.
- **R9 — Expansion:** Additional models/languages, optional integrations, and advanced character presentation.

Release numbers are planning labels, not promises or dates. A stage is not complete merely because its code exists; its exit criteria must pass.

---

## 4. Detailed roadmap and acceptance gates

## Phase 0 — Project foundation and continuity

**Goal:** Make the project understandable and recoverable without relying on chat history.

- [x] Confirm this roadmap as the master plan.
- [x] Create the main README with product purpose, status, setup expectations, and links to project documents.
- [x] Create a project history recording decisions, important discussions, and rationale.
- [x] Create a product specification with functional and non-functional requirements.
- [x] Create an architecture overview and component boundaries.
- [x] Create an offline-first requirements document.
- [x] Create hardware compatibility and benchmarking policy.
- [x] Create voice and language requirements.
- [x] Create personality and character guidelines.
- [x] Create privacy, safety, and security requirements.
- [x] Create commercial licensing and third-party notices policy.
- [x] Create FRIDAY reuse analysis.
- [x] Create a changelog and decision log.
- [x] Record open questions, assumptions, and risks.
- [x] Define how every significant conversation decision is transferred into repository documentation.

**Exit gate:** A new developer can understand the product, current status, confirmed decisions, open questions, and next tasks using repository documents alone.

## Phase 1 — Product research and feasibility

**Goal:** Verify that the product can meet its promises before locking the stack.

**Research checkpoint (2026-11-23):** Initial desk research is recorded in [PHASE-1-RESEARCH.md](docs/PHASE-1-RESEARCH.md). Tauri 2, llama.cpp, Qwen3-0.6B, whisper.cpp, Kokoro, Piper, and SQLite remain candidates at different confidence levels. No candidate is approved. Pakistani Urdu STT/TTS quality, real hardware performance, exact asset licensing, and a fair desktop-framework comparison remain open. Phase 1 is in progress; desk research does not satisfy its benchmark exit gate.

- [x] Complete desk comparison of Tauri 2 and Electron for Windows-first distribution, security, packaging, accessibility considerations, and maintenance; see [DESKTOP-FRAMEWORK-EVALUATION.md](docs/DESKTOP-FRAMEWORK-EVALUATION.md).
- [x] Scaffold the first minimal Tauri 2 + Rust + React/TypeScript desktop shell, including a harmless Rust status command and a minimal capability file.
- [x] Add manual-only GitHub Actions workflows for Windows, Linux, and macOS. Each uses a standard hosted runner and uploads its platform package plus generated npm lockfile when available. All builds remain pending validation.
- [ ] Install dependencies, build, and run the shell on Windows; measure installer size, startup, idle memory, accessibility, and WebView2 behaviour before approving the production framework.
- [ ] Inspect FRIDAY's repository and document reusable patterns, limitations, and code that must remain separate.
- [x] Complete desk evaluation of llama.cpp and Ollama, including local integration options, commercial distribution considerations, and security boundaries; see [LLM-RUNTIME-EVALUATION.md](docs/LLM-RUNTIME-EVALUATION.md). Production runtime approval remains pending real-device benchmarks and a complete dependency/licence audit.
- [x] Build a preliminary scalable model ladder from current Qwen3.5 and Gemma 4 candidates, with exact quantised file-size references and hardware-class test buckets.
- [x] Design the repeatable benchmark protocol, scoring rubric, safety gates, hardware record, and results template.
- [x] Draft benchmark dataset v1 with synthetic English, Urdu-script, Roman Urdu, code-switching, persona, reasoning, factuality, and safety cases.
- [ ] Review the Urdu/Roman Urdu cases with fluent Pakistani Urdu evaluators, expand STT/TTS audio sets, then freeze benchmark dataset v1.
- [ ] Benchmark compact local models for response quality, Pakistani Urdu/Roman Urdu capability, English capability, multilingual handling, and memory use.
- [ ] Compare quantisation levels and model sizes.
- [ ] Test cold-start time, first-token latency, generation speed, and sustained memory use.
- [ ] Compare local STT engines for English, Urdu script, Pakistani accents, Roman Urdu, and code-switching.
- [ ] Compare local TTS engines and available Urdu/English voices.
- [ ] Check whether speech engines can run acceptably on CPU-only machines.
- [ ] Review SQLite and local data protection options.
- [ ] Define supported Windows versions and CPU architecture.
- [ ] Identify any GPU requirements and ensure a CPU fallback where possible.
- [x] Complete initial desk research mapping Windows hardware APIs and Rust-library candidates for the Hardware Intelligence & Adaptive Resource Manager.
- [x] Implement the first cross-platform local inventory snapshot for OS/version/architecture, CPU brand and core counts, installed/available RAM, and storage-volume capacity; expose manual refresh in Settings.
- [ ] Add DXGI per-process GPU memory-budget/usage detection and validate GPU/CPU inventory against real Windows hardware; the initial adapter inventory and CPU instruction-set probe are now implemented.
- [ ] Research and design the adaptive resource manager's model recommendations and safe workload scheduling.
- [x] Compare OpenJarvis hardware auto-detection/recommendation with the proposed midSunday design; do not assume its setup-time heuristic is sufficient for runtime adaptation.
- [ ] Review all candidate licences, model cards, voice licences, and redistribution terms.
- [ ] Record benchmark machines, test scripts, model versions, and results.

**Exit gate:** The stack and default model/voice choices are selected based on repeatable tests, documented licences, and realistic hardware profiles. Unverified claims remain clearly labelled as targets.

**Benchmark protocol status (2026-11-24):** The repeatable protocol is documented in [BENCHMARK-PROTOCOL.md](docs/BENCHMARK-PROTOCOL.md), and a synthetic text seed set is drafted in [BENCHMARK-DATASET-V1.md](docs/BENCHMARK-DATASET-V1.md). Fluent Urdu review, speech audio sets, holdout cases, and dataset freeze remain pending; no benchmark has been executed.

### 2026-11-25 — First local hardware inventory prototype

- Added a read-only, on-demand hardware snapshot for OS/version/architecture, CPU model and core counts, installed/available RAM, and storage-volume total/free capacity.
- Added an on-demand, privacy-limited snapshot of midSunday's own resident and virtual memory; no other processes are enumerated or exposed.
- Added a Settings → System & hardware panel with manual refresh and clear disclosure that GPU detection and adaptive recommendations are not included yet.
- Kept hardware inspection local; the snapshot excludes process lists, host names, network interfaces, serial numbers, and user-file contents.
- Added Rust serialization/privacy regression tests and moved hardware enumeration to a blocking worker so it does not freeze the interface.

## Phase 2 — UX, visual identity, and interaction design

**Goal:** Design a distinctive, coherent companion experience before implementing extensive features.

- [ ] Define brand identity, logo direction, colours, typography, and icon style.
- [ ] Define the main app layout and navigation.
- [ ] Design first launch and onboarding.
- [ ] Design model download/import and storage-location flow.
- [ ] Design chat screen, message states, streaming, stop/regenerate, and errors.
- [ ] Design character/companion presentation (begin with lightweight 2D as a candidate; evaluate 3D later).
- [ ] Design voice controls and microphone permission states.
- [ ] Design settings for models, voice, language, memory, privacy, and performance.
- [ ] Design offline/online status indicators.
- [ ] Design safe-action approval dialogs.
- [ ] Design empty states, loading states, low-memory warnings, and recovery flows.
- [ ] Check keyboard navigation, contrast, scaling, and screen-reader accessibility.
- [ ] Test wireframes with the product owner before implementation.

**Exit gate:** The primary user journeys and design system are approved, including clear states for offline use and errors.

### Appearance & theme system — approved visual direction (planned)

The product owner approved five optional themes. **Sunday Green is the default signature identity**; the other four are equally available to every user. Theme choice is personal preference and must never be gender-locked or associated with gender stereotypes.

#### Approved theme identities and proposed palette starting points

These HEX values are initial design tokens, not final locked colours. Refine them during visual design and verify accessible contrast for every foreground/background pairing.

| Theme | Visual direction | Primary | Deep / strong | Accent | Light surface | Dark surface | Main text |
|---|---|---|---|---|---|---|---|
| **Sunday Green** (default) | Calm, modern, professional; the midSunday signature | `#176B45` | `#104B35` | `#36A878` | `#F4F8F5` | `#111B16` | `#17211B` |
| **Midnight Blue** | Deep navy, subtle blue highlights, premium and technology-inspired | `#315B9A` | `#14243D` | `#65A6F2` | `#F3F6FB` | `#101827` | `#172235` |
| **Lavender Dream** | Soft lavender, gentle purple and light backgrounds; elegant and relaxing | `#8064B5` | `#58427F` | `#B39AE8` | `#F8F5FC` | `#1C1726` | `#282133` |
| **Rose Blossom** | Blush pink, rose accents and warm neutral surfaces; soft and welcoming | `#C05A7A` | `#873B57` | `#E58AA5` | `#FFF6F8` | `#24171D` | `#302128` |
| **Warm Sand** | Cream, beige and subtle brown; peaceful, warm and minimal | `#94734E` | `#655039` | `#C4A77D` | `#FAF7F0` | `#201C16` | `#2C271F` |

#### Required behaviour and design rules

- [ ] Establish **Sunday Green** as the first complete design system: navigation/sidebar, chat workspace, typography, buttons, cards, dialogs, settings, notifications, empty/loading/error states, and focus states.
- [ ] Build the remaining four themes on the same shared component system and semantic design tokens; they must feel like five expressions of one product, not five separate applications.
- [x] Add **Settings → Appearance & Themes** with all five named theme choices and clear visual previews/swatches, including compact miniature interface previews.
- [ ] Support instant live preview before the user applies or keeps a theme; provide an obvious way to revert/cancel.
- [ ] Provide light and dark appearances for each theme, refining each palette for both modes rather than merely inverting colours.
- [ ] Include **Follow System / System Default** so the app follows the operating system's light/dark preference, plus a manual light/dark override.
- [ ] Persist the selected theme and appearance mode locally on the device and restore them after restart. No account, cloud service, or network connection is required.
- [ ] Apply theme tokens consistently throughout every screen and shared component; avoid scattered hard-coded colours that make themes incomplete.
- [ ] Maintain readable text, accessible contrast, visible keyboard focus, usable control states, and clear status/error meanings in every theme and mode. Colour must not be the only way to communicate status.
- [ ] Theme switching must not change application functionality, user data, model behaviour, privacy settings, or performance in a material way.
- [ ] Keep theme selection entirely local; do not transmit the user's appearance preference.
- [ ] Add a **Custom Theme Creator** after the five built-in theme experience is established, allowing users to create and save their own themes beyond the five presets (for example, a red-based theme).
- [ ] Provide a simple creation path (choose a theme name, base/theme colour, and accent) and an advanced path for editing the generated palette and semantic colour roles.
- [ ] Generate a coordinated family of lighter and darker shades from the user's chosen base colour, while allowing users to adjust neutral surfaces and the accent independently.
- [x] Allow users to preview, apply, rename, edit, duplicate, and delete their saved custom themes; keep custom theme data on-device by default and do not require an account or network connection.
- [ ] Give every custom theme both light and dark palettes and support Follow System, with accessible contrast and readable controls validated before saving or applying.

#### Colour-balance principle — 60:30:10 (guideline, not a constraint)

Use the 60:30:10 principle as a starting point for visual balance:
- **About 60% neutral foundation:** application backgrounds, large surfaces, panels, and calm visual space.
- **About 30% theme identity:** coordinated shades from the selected theme's colour family, used for supporting surfaces, selected navigation, and other identity-bearing elements.
- **About 10% accent:** restrained emphasis for primary actions, selected highlights, and small attention cues.

The proportions are an aesthetic guide, not a pixel-count requirement, a fixed quota, or a rule that every screen must satisfy exactly. **Visual quality, hierarchy, consistency, usability, and accessibility take priority.** Adjust the balance when a screen looks better with a different distribution; never force a colour simply to meet a percentage. Status colours (success, warning, danger) remain semantically clear and are not forced into the theme accent.

Apply this principle to all five built-in themes and to user-created themes. A user must be able to choose any preferred colour family—including red—and receive a balanced palette rather than being limited to the preset themes.

#### Implementation guidance

Use semantic tokens (for example, primary, primary-strong, accent, surface, elevated-surface, text, muted-text, border, focus, success, warning, and danger) rather than tying components directly to a theme's raw HEX values. A theme should supply token values for light and dark modes. The proposed HEX palette above is a starting reference for design work, not a locked specification; visual previews, contrast testing, and refinement take precedence over preserving particular values. Provide representative in-app previews of all five built-in themes and custom themes so design choices are judged in the real interface rather than from HEX values alone.

**Status:** Theme names, overall visual directions, default theme, and equal availability are approved product decisions. Palette HEX values and the 60:30:10 proportions are flexible design guidance, not final locked colours or mandatory measurements. The first Custom Theme Creator and compact built-in/custom palette previews are implemented in the desktop-shell prototype. Full-app visual review, preview-before-apply/cancel flow, complete component token coverage, and final visual refinement remain planned; these prototype features do not mean the overall UI design is complete.

## Phase 3 — Engineering foundation and desktop shell

**Goal:** Create a reliable, secure, maintainable desktop application.

- [ ] Set up the application repository structure and development scripts.
- [ ] Configure Tauri/Rust and React/TypeScript if validated.
- [ ] Establish formatting, linting, type checks, and automated tests.
- [ ] Establish CI checks that do not introduce paid services or surprise usage.
- [x] Build the first interactive application window, navigation, dark-green theme, and responsive workspace layout prototype. Production UX approval and Windows validation remain pending.
- [ ] Add typed frontend-to-backend command boundaries.
- [ ] Define Rust modules and permission boundaries.
- [ ] Add structured local logging with secrets and private content redacted.
- [ ] Add application settings and safe defaults.
- [ ] Add crash/error handling and diagnostic export with user review.
- [ ] Add app version and environment information.
- [ ] Establish dependency update and vulnerability review practices.
- [ ] Document local development and build instructions.

**Exit gate:** A clean checkout can build and launch a basic Windows desktop shell reproducibly, with automated checks passing.

## Phase 4 — Offline local chat engine

**Goal:** Deliver the first useful, genuinely offline companion experience.

- [x] Implement a device-local model catalogue for manually registered GGUF files, recording name, path, size, optional source/licence notes, and a streaming SHA-256 fingerprint. Duplicate content is tracked once; removing an entry never deletes the model file. No model downloads or copying occur.
- [x] Validate the GGUF file signature on registration and before engine launch; recheck registered file size and SHA-256 before use, and provide an on-demand verification result in the model library.
- [ ] Implement model download/import with source, size, hash, and licence information.
- [ ] Implement and verify downloaded-model integrity once a user-approved, licence-aware download/import flow exists. Existing local GGUF files are preflight-checked before launch.
- [x] Implement local model discovery and selection from the registered catalogue; users can choose an existing model entry for the runtime path. Filesystem-wide automatic scanning remains deferred.
- [ ] Integrate the selected inference runtime behind a replaceable adapter.
- [ ] Implement streaming text generation.
- [ ] Implement stop generation, retry, and error recovery.
- [x] Implement bounded local system prompts for Best friend, Mentor, Professional, and user-authored custom style notes; validate prompt size and keep system instructions separate from saved conversation messages.
- [x] Persist companion preferences locally across app restarts and add editable named character profiles. Built-in companion selection, custom style notes, and up to 20 named profiles are stored in a validated device-local JSON file; real desktop restart testing remains pending.
- [x] Implement local SQLite conversation creation, rename, delete, and message history through a narrow Rust command boundary; frontend lists, opens, creates, renames, and deletes saved conversations. (Initial implementation; real-device crash/restart verification remains pending.)
- [x] Add versioned SQLite schema initialization using SQLite's user_version marker and refuse to open a database created by a newer unsupported schema.
- [x] Add a versioned JSON conversation export and a clear-all-history control, separate from the future memory store.
- [x] Add validated version-1 JSON import with size/count/content checks, normalised titles, new local identifiers, exact-duplicate detection, and transactional rollback; existing conversations are never overwritten. Full database restore and backup/restore across future schema versions remain pending.
- [x] Make conversation export a consistent SQLite read snapshot and add import/export round-trip plus malformed-title/timestamp regression tests.
- [x] Add explicit local engine start/stop lifecycle and status reporting through the runtime manager; the UI can start, stop, cancel, and inspect the active state. (Runtime memory/CPU telemetry remains future work.)
- [x] Persist the selected llama-server path, GGUF model path, context length, and optional CPU-thread setting in a separate local settings file; validate values and reload them on app startup.
- [x] Add model load/unload lifecycle and explicit resource status through managed start/stop controls, live lifecycle states, startup/process memory observations, and the active-session summary. Physical device validation remains pending.
- [ ] Add low-memory safeguards and graceful fallback; configurable context/thread controls are now available but are not a substitute for measured hardware-aware limits.
- [ ] Ensure no internet connection is required after model assets are available.
- [ ] Verify that no prompt or conversation is sent externally by default.
- [ ] Test long sessions, malformed input, model failures, and app restarts.

**Exit gate:** A user can disconnect the internet, launch the app, load an installed model, chat, stop generation, and retain local conversation history reliably.

## Phase 5 — Memory and personalisation

**Goal:** Give users useful continuity without taking control away from them.

- [x] Define the distinction between chat history, explicit saved facts, and inferred memory: this milestone stores only facts the user explicitly enters; automatic inference is not implemented.
- [x] Design and migrate the local SQLite memory schema (database schema version 2).
- [x] Implement SQLite storage for saved memories and the persisted memory-enabled preference.
- [x] Implement explicit user-approved memory creation and editing rules with 2,000-character / 4 KiB per-item limits. A temporary 100-item cap was later removed.
- [x] Let users inspect, correct, and delete individual memories, or clear all memories separately.
- [x] Let users disable memory; it is disabled by default and remains stored but is excluded from prompts while disabled.
- [x] Keep conversation-history deletion independent from saved memory deletion.
- [x] Export saved memories as a separate versioned JSON file.
- [x] Add conversation-history export (versioned JSON); full database backup and restore remain pending.
- [x] Add validated, version-1 saved-memory JSON import with transactional merge, exact-duplicate skipping, no overwrites, and regression tests. This is a convenience import, not encrypted Backup & Restore; full database restore tests remain pending.
- [ ] Define retention and cleanup behaviour.
- [ ] Keep memory local by default.
- [ ] Require explicit consent before any cloud provider receives memory or chat context.
- [ ] Test data integrity after crashes, upgrades, and interrupted writes.
- [x] Add the first Awareness foundation migration (SQLite schema v3), preserving conversations and explicit saved memories from schema v2.
- [x] Persist Awareness master, conversation-learning, and in-app-search-learning preferences independently; all default OFF and remain user-controlled.
- [x] Add an Awareness settings panel that clearly states automatic learning is not active yet, so saved preferences cannot be mistaken for active collection.
- [ ] Evolve explicit saved memory into a dedicated **Awareness** system; preserve existing user-created memories during migration.
- [x] Remove the temporary fixed 100-item cap from explicitly saved memories; retain per-entry validation and the separate bounded prompt-context budget. Saved entries remain until user deletion, with device storage as the practical limit; no automatic eviction is performed. Storage-usage indicators and low-space warnings remain future work.
- [x] Add a local Awareness suggestion review queue: screened candidates remain pending until the user approves them; rejection stores only a one-way fingerprint and metadata to prevent relearning.
- [x] Connect a user-triggered, local-model-only conversation analysis pipeline to the guarded suggestion queue. The user chooses the open conversation and explicitly starts analysis; candidates are source-linked, screened, deduplicated, and remain pending until approval. No background analysis, automatic collection, in-app-search extraction, or cloud transfer is active.
- [ ] Make every learning source, feature, category, and optional capability independently controllable with clear on/off settings; provide pause/resume controls without forcing deletion.
- [ ] Keep Awareness disabled until the user explicitly enables it; do not silently enable new learning sources after an update.
- [ ] Store learned knowledge and its provenance locally, including when it was learned, its source, whether it is observed or inferred, and an appropriate confidence indicator.
- [ ] Make every learned Awareness item visible and inspectable in Settings → Awareness, with edit/rewrite, individual delete, category controls, export, and clear-all actions.
- [x] Add an inspectable, metadata-only Activity & Learning History for Awareness suggestion creation, approval, and rejection, with source type/record ID, linked item ID, timestamp, independent clear controls, and a latest-500 display. Conversation/search source-content inspection remains a separate source-evidence requirement.
- [ ] Ensure deleting or rejecting an item also prevents the same evidence from immediately recreating it; support a user-controlled "do not learn this again" / exclusion mechanism.
- [x] Retrieve only relevant local Awareness context for a response; a separate OFF-by-default chat-use switch gates local keyword matching, and the prompt receives at most 12 relevant approved items / 2 KiB. Entries are explicitly framed as untrusted reference data, never instructions or permissions. This is an initial bounded retrieval implementation; indexed semantic retrieval remains future work.
- [ ] Treat all stored awareness content as untrusted user data, never as system instructions or permission grants.
- [ ] Initially limit automatic learning to interactions that happen inside midSunday. Any future browser, operating-system, or third-party-app source must be a separately named, explicitly permissioned, independently switchable integration.
- [ ] Never collect or store passwords, authentication codes, tokens, API keys, private keys, payment-card/banking credentials, or other secrets. Do not capture keystrokes, password fields, or clipboard contents as a background learning source.
- [ ] Do not monitor or ingest private messages, email contents, files, microphone audio, or activity in other applications unless a future narrowly scoped feature is explicitly requested, separately permissioned, and independently switchable. Raw voice recordings must not be retained by default.
- [x] Add independently switchable Awareness category exclusions, enforced in Rust at the guarded automatic-ingestion boundary; manual user-entered items remain an explicit user action.
- [ ] Avoid automatically inferring or retaining sensitive personal attributes beyond user-approved, non-excluded categories; when in doubt, do not learn it.
- [ ] Keep all Awareness data on-device by default. No background upload, telemetry of personal content, cloud memory, or external model transfer; any future cloud use requires separate informed consent and a clear data-transfer explanation.
- [ ] Provide user-controlled export, backup/restore, deletion, and retention settings. Saved-memory JSON export/import is implemented as a convenience merge; the unified encrypted Backup & Restore remains planned. Deletion must cover source evidence and derived awareness where applicable, including safeguards against accidental re-learning.
- [ ] Build a unified **Backup & Restore** feature for user-selected personal data, while keeping all data local by default and making cloud backup entirely optional.
- [ ] Support two clearly labelled backup formats: (a) a simple, portable local backup with a prominent warning that it is not protected by a separate backup password and should be stored securely; (b) a password-protected, authenticated-encryption backup that is encrypted on-device before it is written or uploaded.
- [ ] Make password-protected encrypted backup the recommended/default choice in the Backup & Restore experience, while keeping simple unencrypted backup available as an explicitly chosen convenience option with a clear security warning.
- [ ] Never silently downgrade an encrypted backup to an unencrypted backup. If encryption, password access, key derivation, or secure archive creation fails, stop the operation and explain the failure; require the user to make a separate, explicit choice before creating any simple unencrypted backup. Preserve the selected protection mode for scheduled backups and fail safely if it cannot be honoured.
- [ ] Require encryption for every backup sent to a cloud provider. Never upload the simple unencrypted backup format to Google Drive or another cloud destination.
- [ ] Let users choose backup contents independently: saved memories, Awareness items and provenance, pending Learning Review suggestions, user profile, companion/personality preferences, application settings, and optionally conversation history. Exclude passwords, API keys, tokens, credentials, model binaries, caches, and diagnostic logs by default; never include secrets in a backup.
- [ ] Provide manual backup plus optional automatic daily and weekly schedules. Scheduling is OFF by default, user-configurable, visible, pausable, and must not run before the user chooses a destination and backup protection mode.
- [ ] Add optional Google Drive as a storage destination, not as an application account or runtime dependency. Google must receive no access to midSunday's local application, conversations, model runtime, filesystem, or controls; the Google integration may only perform the narrowly authorised Drive file operations explicitly requested by the user.
- [ ] Support connecting and disconnecting optional cloud backup providers (starting with Google Drive) from Backup & Restore. A user must be able to upload a protected backup on one computer, connect the same provider on a newly installed midSunday desktop, download and restore that backup, and then disconnect the provider.
- [ ] On disconnect, revoke and remove midSunday's locally held provider authorisation tokens/credentials and stop all future provider access. Disconnecting must not delete remote backup files; make remote backup deletion a separate, clearly confirmed action, and allow users to manage/delete files directly with the provider.
- [ ] Provide a clear cloud-backup inventory so users can identify the backup files midSunday created, choose individual files for deletion, and understand that deleting a cloud copy does not delete local data or other copies.
- [ ] Provide encrypted-backup password management in Backup & Restore settings. Users may change the default password used for future encrypted backups after proving access with the current password or the independently held recovery key. If the password is forgotten, the recovery key may authorise setting a new default password; it must not silently recover or rewrite old archives.
- [ ] Changing the default encrypted-backup password applies to future backups only. Existing backup archives remain encrypted with their original password/recovery key and must continue to be restorable with those original credentials. Clearly warn users before any separately requested re-encryption/rotation of existing archives; never imply that changing the default password updates old files.
- [ ] If a user loses both the password and recovery key for an existing encrypted backup, neither midSunday nor the cloud provider can recover it. Do not offer a password reset that bypasses authenticated encryption or falsely suggests that changing the default password unlocks old archives.
- [ ] Use the narrowest feasible Google OAuth/Drive scope (prefer app-created or user-selected backup files only); do not request broad access to the user's entire Drive, Gmail, Contacts, Photos, or other Google services. Do not require Google sign-in to install, launch, or use midSunday.
- [ ] Keep Google integration isolated in an optional adapter. Google receives only the encrypted backup archive and unavoidable file metadata (such as filename, size, timestamps, and account/storage metadata); it never receives the backup password or encryption key. Explain that Google is a third-party provider and that cloud storage is not risk-free.
- [ ] Use a documented, versioned backup archive with a manifest, included-data inventory, schema/app compatibility information, integrity checks, and migration support so future midSunday versions can restore older backups safely.
- [ ] Implement restore preview, integrity/authentication verification, compatibility checks, and a safe merge/replace choice. Never silently overwrite newer local data; preserve rollback/recovery if restore fails.
- [ ] Provide backup history/status, last-success timestamp, failure notices, retention controls, delete-backup and disconnect-provider controls, and a way to verify a backup before relying on it.
- [ ] Explain password/recovery-key loss clearly: password-protected backups cannot be recovered by midSunday or Google if the user loses the only decryption secret. Never transmit or store the backup password/recovery key with Google.
- [ ] Test interrupted backups, corrupted/tampered archives, wrong passwords, disk-full conditions, offline operation, duplicate restores, schema upgrades, and restore across Windows, Linux, and macOS.
- [ ] Investigate encryption at rest using operating-system-protected keys; do not claim local data is encrypted until implemented and tested.
- [x] Add a versioned SQLite FTS5 index for saved memories, maintained by insert/update/delete triggers and rebuilt from existing records during migration.
- [x] Add local all-terms memory search with bounded query parsing, relevance ordering, 25-result pagination, and tests for index lifecycle and query-syntax safety.
- [ ] Extend indexed retrieval to Awareness and conversation history; embeddings remain optional and must be locally processed by default.

**Awareness privacy and control contract (binding product requirements):**
1. No passwords, credentials, authentication secrets, payment details, or private data are to be collected or stored as Awareness.
2. Every optional setting and learning source must have a clear, user-accessible on/off control. A master pause switch must also be available.
3. Learning requires explicit opt-in. Conversations and in-app searches have separate switches; other sources are off unless separately authorised.
4. Users can inspect, correct, rewrite, export, and delete what midSunday has learned. They can clear all Awareness data and independently manage source-history retention.
5. Awareness remains local by default, with no hidden cloud transfer or covert monitoring.
6. "No fixed item-count limit" does not mean infinite storage; actual capacity is bounded by the user's device. midSunday must explain storage use and must not silently delete records.
7. The system must distinguish observed facts from inferences, show provenance, and avoid treating learned text as trusted instructions.
8. Backups are opt-in; local storage remains the default. Password-protected encrypted backups are the recommended option; simple unencrypted backups remain available only as an explicit convenience choice, are local-only, and carry a clear warning. Cloud backups must always be encrypted on-device before upload.
9. Never silently downgrade an encrypted backup to an unencrypted backup. If the selected protection mode cannot be honoured, fail closed and ask the user for a separate explicit decision before creating a simple backup; scheduled backups must never change protection mode automatically.
10. Google Drive is only an optional backup-file destination. Google must not receive access to midSunday itself, its local runtime, conversations, files, or controls; use the narrowest feasible Drive-only authorisation and disclose unavoidable backup-file metadata.
11. Backup passwords and recovery keys never leave the device. Users control backup contents, schedules, destinations, retention, deletion, and restoration.
12. Users can disconnect a cloud provider after migrating/restoring on another desktop. Disconnect revokes local authorisation but never silently deletes cloud files; remote deletion is a separate explicit action.
13. The encrypted-backup default password is changeable from settings only after authentication with the current password or recovery key. A changed default protects future backups; old archives retain their original credentials unless the user separately requests a clearly explained re-encryption.

**Exit gate:** Users understand what is stored, can control every learning source and setting, and can inspect/export/delete learned knowledge and relevant source evidence without hidden copies or unexpected cloud transfer. The initial Awareness schema, opt-in preferences, category exclusions, Rust-enforced guarded ingestion boundary, pending-review queue, and explicitly user-triggered local conversation analysis are implemented. No background extraction, automatic activity collection, in-app-search extraction, or cloud transfer is active. Scalable retrieval, import/restore, retention controls, and real desktop crash/restart verification remain open.

## Phase 6 — Voice, Awareness, and multilingual companion experience

**Goal:** Make voice a natural, flexible companion capability rather than a short-recording feature. Push-to-talk, hands-free voice conversation, and Awareness are three distinct experiences with independent controls.

### Approved voice experience and control model

**A. Awareness — optional ambient speech awareness**
- [x] Add a prominent Awareness quick control to the main home page; users can start and stop an explicit local VAD session without visiting Settings. The separate Settings switch still controls whether the mode is permitted.
- [ ] Add a global, configurable keyboard shortcut to turn Awareness on/off, with a visible state change and accessible feedback. Proposed default: Ctrl + Shift + A, subject to cross-platform shortcut-conflict testing.
- [ ] When enabled, use local voice-activity detection (VAD) to detect speech before invoking heavier local recognition. Do not continuously run a large speech model when silence is detected.
- [ ] Process eligible speech locally and use the existing user-controlled Awareness learning/review system; do not assume every sound or every spoken sentence should become a saved memory.
- [ ] Make the microphone-active state unmistakable, explain what Awareness is processing, and provide an immediate pause/disable action.
- [ ] Awareness must be explicitly opt-in, off by default on first launch, and independently controllable from Voice Conversation and Push-to-Talk.
- [ ] Do not secretly record, retain raw audio, or send audio/transcripts to a cloud provider. Raw audio is discarded after local processing by default; any optional retention or additional source must require separate explicit consent.
- [ ] Respect operating-system microphone permissions and provide clear permission-denied, device-unavailable, and capture-error states.

**B. Voice Conversation — natural hands-free communication**
- [ ] Add a separate home-page control to start/stop a two-way voice conversation.
- [ ] Support natural multi-turn conversation, speech turn detection, spoken AI responses, interruption/barge-in, and a clear stop control.
- [ ] Do not impose an arbitrary 15-second maximum on a conversation or on the user's ability to finish a spoken command.
- [ ] Process long speech safely as bounded streaming/segmented audio chunks, with back-pressure and resource limits; chunk limits are internal memory-safety controls, not user-visible conversation limits.
- [ ] Allow Voice Conversation when Awareness is off; stopping a conversation must not silently enable Awareness.

**C. Push-to-Talk — separate explicit speaking mode**
- [ ] Keep Push-to-Talk as an independent alternative to hands-free conversation, with a visible home-page microphone control and configurable keyboard shortcut/key binding.
- [ ] Support press-and-hold/release and an accessible click-to-start/click-to-stop alternative.
- [ ] Do not truncate a user's command at 15 seconds. Use streaming or bounded chunks for longer utterances, and let the user finish naturally; any exceptional safety ceiling must be clearly communicated and configurable.
- [ ] Provide stop, cancel/discard, device selection, and clear capture status. Do not expose raw audio sample arrays to frontend JavaScript.

### Persistent user preferences and feature permissions

- [x] Add a dedicated Voice & Awareness permissions/preferences area in Settings where users can independently enable or disable Awareness, Voice Conversation, and Push-to-Talk.
- [ ] Users may permanently disable a mode until they explicitly re-enable it; disabled modes must not start through accidental button presses, shortcuts, startup routines, or background services.
- [x] Remember each user's chosen mode preferences across application restarts and updates. Do not repeatedly prompt users to choose a mode they have already selected.
- [x] A user's preferred mode (Push-to-Talk, Voice Conversation, Awareness, or none) remains their preference; do not force Push-to-Talk as the default or require Awareness for voice communication.
- [x] Keep mode controls visible on the home page for quick access, while Settings provides the durable permission and preference controls.
- [ ] Provide a master microphone permission switch that immediately stops all midSunday microphone capture and prevents all voice modes from activating until re-enabled.
- [ ] First-run setup must explain the modes in plain language and let users choose which, if any, to enable. All microphone modes are off until the user grants permission and opts in.
- [ ] Respect operating-system microphone permissions in addition to in-app preferences. In-app enablement must never bypass OS-level denial.

### Implemented preference-UI checkpoint (2026-11-29)

The desktop prototype now has a dedicated Settings section and home-screen quick controls for the three independent voice-mode preferences. Preferences are persisted in local app storage. A master in-app microphone privacy gate defaults off; all individual modes also default off on a fresh installation. Turning the gate off blocks the modes in the UI while retaining the user's saved individual choices.

**Important boundary:** The gate and mode controls are currently preference/UI safeguards only. They are not yet connected to the native capture manager, OS microphone permission flow, speech recognition, speech synthesis, VAD, or playback. The controls do not start recording. Do not mark the master capture-stop requirement or any end-to-end voice experience complete until native activation is connected and tested.

### Shared voice foundations and quality gates
- [ ] Implement and validate microphone permissions and device selection on Windows, Linux, and macOS.
- [ ] Integrate local speech-to-text and local text-to-speech through replaceable adapters; no mandatory cloud fallback.
- [ ] Add voice selection, speed, volume, playback controls, and interruption/stop-speaking behaviour.
- [ ] Test English recognition and synthesis.
- [ ] Test Urdu recognition and synthesis, including Pakistani pronunciation and accents.
- [ ] Test Urdu script, Roman Urdu, and Urdu-English code-switching in the same sentence.
- [ ] Test noisy rooms, low-quality microphones, CPU-only machines, and sustained sessions.
- [ ] Build adaptive resource profiles using RAM/CPU/GPU availability. Low-memory profiles should reduce model size, concurrency, and background workload rather than arbitrarily remove core voice features.
- [ ] Benchmark 4/6/8/16/32 GB RAM classes where representative hardware is available; publish measured limits instead of promising identical performance on every device.
- [ ] Clearly label language/voice quality limitations and document which features are fully offline and which require model downloads.

**Independence rule:** Awareness, Voice Conversation, and Push-to-Talk must be independently switchable. A user may enable Awareness without speaking to the assistant, use Push-to-Talk with Awareness disabled, or start Voice Conversation with Awareness disabled. A master microphone privacy control must be available to stop all app microphone use immediately.

**Implementation note:** The current native capture prototype's 15-second per-session cap is a temporary bounded-buffer implementation limit, not an approved product limit. Replace it with safe streaming/segmentation before presenting long-form Push-to-Talk or Voice Conversation as supported. Never describe the current prototype as continuous Awareness or completed voice conversation.

**Exit gate:** Users can choose each voice mode independently, complete natural-length spoken commands and conversations without arbitrary short cutoffs, understand when the microphone is active, and use validated local speech capabilities on documented hardware without silent cloud audio transfer.

## Phase 7 — Personalities, characters, and companion experience

**Goal:** Make midSunday expressive and customisable while preserving user trust.

- [ ] Define personality configuration format separate from application logic.
- [ ] Implement initial personalities: best friend, mentor, professional assistant, girlfriend, and boyfriend.
- [x] Provide guided custom personality creation, structured editing, field-level unsaved-change safeguards, and a temporary local-model sample conversation; #1066–#1067 passed all four CI checks.
- [ ] Define boundaries for romantic/flirtatious roleplay and adult-oriented character modes.
- [ ] Clearly disclose that characters are AI, not human beings.
- [ ] Prevent manipulative pressure, isolation, guilt, or dependency-maximising behaviour.
- [ ] Add user controls for tone, warmth, humour, formality, and verbosity.
- [ ] Design lightweight 2D character assets and animation states.
- [ ] Review every artwork, font, animation, and sound asset licence.
- [ ] Consider optional 3D characters only after performance and product value are demonstrated.
- [ ] Test personality consistency across sessions without overriding user control.

> **2026-12-14 custom personality builder progress:** #1059–#1062 established the guided creation foundation. #1063–#1064 added and verified persistent structured editing and directly editable generated instructions. #1065 added and verified field-level unsaved-change indicators, discard/restore, and guarded companion switching. A real local-model sample conversation remains future work.

### Custom personality creation and behaviour

A custom personality must be a working conversational profile, not merely a name, avatar, or greeting label. Its configuration must shape the local model's behaviour throughout the companion experience.

**Information a custom personality should contain**

- [x] Character name, kept separate from personality instructions and the product/companion identity.
- [x] Personality foundation (supportive, curious, playful, calm, creative, or mentor).
- [x] Warmth, humour, formality, and preferred response detail.
- [x] Optional interests/topics, conversation preferences/boundaries, and additional user-written style notes.
- [ ] Optional short character description, role/identity summary, communication strengths, and preferred ways of helping.
- [ ] Optional likes/dislikes, recurring topics, example phrases, and phrases or behaviours to avoid. These are style preferences, not factual memories about the user.
- [ ] Optional language/script preference for the character, while respecting the app's global and per-message language controls.
- [ ] Clear separation between personality configuration and personal memory. Never ask users to enter passwords, financial credentials, or other secrets as character information.

**Creation, editing, and preview**

- [x] Provide a guided creation flow for personality foundation, warmth, humour, formality, verbosity, interests, and conversational boundaries. Keep the name separate from generated instructions.
- [x] Convert guided choices into clear, bounded personality instructions using the existing companion prompt system; do not create a second prompt engine or require cloud generation.
- [x] Allow users to edit every structured choice and optional information field after creation, with safe local persistence; #1063 implements this while preserving existing profiles that predate structured settings.
- [x] Let users review and directly edit generated personality instructions, with length limits and safe handling of control characters. Regeneration from structured choices is explicit so edits are never silently overwritten.
- [x] Add a clear field-level unsaved-changes indicator and discard/cancel workflow for profile editing; #1065 passed all four CI checks.
- [x] Show a preview of the generated instructions before saving. This is an instruction preview, not a conversation simulation.
- [x] Provide a temporary multi-turn sample conversation generated by the selected local model for new and existing custom characters, including unsaved edits. Keep sample turns out of saved conversations and memory, respect the saved reply-language preference, and never silently call a cloud model; #1066–#1067 passed all four CI checks.
- [ ] Add request-scoped local generation cancellation before exposing a Stop action for an individual sample; the current native cancellation command targets whichever generation is active.
- [ ] Let users regenerate the sample after changing settings and compare it with the selected built-in personalities.

**Behaviour and integration**

- [ ] Apply the selected custom personality consistently to ordinary replies, follow-up questions, explanations, and Voice Conversation—not only to first-launch or daypart greetings.
- [ ] Generate sensible first-launch and daypart greeting defaults from the custom profile and selected response language. Keep every greeting editable, and preserve user-authored wording when the profile or language changes.
- [ ] Keep the personality consistent across multi-turn conversations without repeating catchphrases or forcing a roleplay style into serious topics.
- [ ] Preserve custom profiles and their settings locally across restarts. Editing, renaming, deleting, or selecting a profile must keep conversation-to-personality mappings consistent and use the established safe fallback when a profile is removed.
- [ ] Support import/export only through an explicit user action, with clear disclosure of which profile information is included and no automatic cloud sync.
- [ ] Test custom personalities across ordinary chat, multi-turn consistency, typed and spoken conversations, supported response languages, profile editing/deletion, and safety/privacy boundaries.
- [ ] Ensure a custom personality never claims to be a real human or encourages dependency, possessiveness, isolation, guilt, or manipulative pressure. Safety, honesty, privacy, and the user's current instructions always take priority.


### Companion identity, greetings, local time, and startup experience

**Identity and naming**
- [x] Keep **midSunday** as the permanent product name and use **Sunday** as the default companion nickname; users may rename the companion independently without changing the product identity.
- [x] Store the nickname in device-local companion settings, validate it, and preserve existing installations by supplying the Sunday default when older settings do not contain a nickname.
- [x] Keep the nickname independent from personality, custom-character names, and user profile details.

**Personality- and language-aware greeting editor**
- [x] Add a dedicated Greetings Editor under Companions with editable local text templates for built-in companions and each Custom Character.
- [x] Support English, Urdu-script, and Roman Urdu text greetings for first app launch, morning, afternoon, evening, and night. Additional installed languages remain future work.
- [x] Provide sensible personality-aware defaults for first launch and daypart greetings across English, Urdu script, and Roman Urdu. Wording remains editable and is not a fixed response.
- [ ] Let users customise every greeting, add or reset individual templates, and preview text and supported voice output before saving. Text editing, per-template reset, and text preview are implemented; voice preview remains future work.
- [x] Changing personality, nickname, or language updates only untouched defaults; saved custom wording remains intact. A custom character may have its own greeting.
- [x] Apply the saved reply-language preference to greetings when explicitly selected; Automatic follows the operating-system locale. Do not infer language from sensitive personal attributes.
- [ ] Optionally include the user's saved preferred name in greetings (for example, “Good morning, Ahmad”); use only a name the user has supplied in the local profile, provide an include-name toggle, and omit it cleanly when no name is configured.

**Local date, time, and daypart awareness**
- [ ] Read the device's local date, time, locale, and time zone using operating-system/local runtime facilities; handle daylight-saving changes and clock/time-zone changes without a network time service.
- [ ] Select the appropriate greeting from the user's local time and configurable daypart windows. Morning may begin at 8:00 AM by default or another clearly documented default; users can adjust daypart boundaries and enable/disable individual periods.
- [ ] Use the local date/time context for natural greetings, but never send time, profile name, or greeting preferences to a cloud service merely to compose a greeting.
- [ ] Avoid repetitive greetings: define per-session and per-daypart suppression so reopening a window or resuming the desktop does not produce an intrusive stream of greetings.

**Launch, startup, and greeting delivery**
- [ ] Reuse the existing cross-platform **Launch at sign-in** control (implemented in Batch #229) for Windows, Linux, and macOS; do not create a duplicate startup mechanism.
- [ ] Enable Launch at sign-in by default on a genuinely fresh installation. Preserve the current operating-system choice for existing installations, and let every user turn startup off or back on in Settings.
- [ ] Startup launches the midSunday application only. It must not start an AI model, enable Awareness or any microphone mode, or connect to the internet.
- [ ] Greet after the interface is ready when the user opens midSunday manually or it starts through the user's enabled sign-in preference. If the local model is stopped, use a lightweight local template rather than silently starting a model just to say hello.
- [x] Show a lightweight, text-only greeting in the empty-conversation state using the saved nickname, local daypart, selected personality, and system language when available. Include the preferred name only when the existing consent toggle is enabled. This does not start a model or microphone. A dedicated first-launch greeting is shown once on fresh local profiles; legacy settings are treated as already greeted.
- [ ] Make spoken greetings separately configurable from on-screen/text greetings. Never speak unexpectedly in a shared environment; honour the selected local voice, language support, volume/mute controls, and voice permissions.

**Independent voice controls and privacy**
- [ ] Keep Awareness, Voice Conversation, and Push-to-Talk independently controllable; turning one mode off must not silently stop another mode.
- [ ] Keep the master microphone privacy gate as the single control that blocks microphone access across all voice modes.
- [ ] Require an explicit user action to begin microphone capture; closing the application must stop active capture.
- [ ] Do not add a separate Sleep/Wake control to the initial release. Reconsider only if real user feedback demonstrates a distinct need that the existing voice controls and master privacy gate do not cover.

**Evidence boundary:** Batch #1021 adds the validated companion nickname foundation; #1026 connects it to both local generation prompt paths; #1029 adds the text-only empty-conversation greeting; #1031 adds the editable local English/Urdu Greetings Editor; #1032–#1033 add and verify one-time first-launch delivery with English/Urdu built-in fallbacks. Configurable daypart boundaries, additional languages, voice preview, and automatic spoken greeting delivery remain planned.

**Exit gate:** Users can name their companion, customise personality- and language-specific greetings, receive appropriate local-time greetings without cloud dependency or unexpected speech, and control startup and microphone use independently.

**Exit gate:** Users can choose and customise personalities; character behaviour follows documented boundaries and does not compromise privacy or performance.

## Phase 8 — Safe assistant tools and computer interaction

**Goal:** Make midSunday useful beyond conversation without unsafe autonomous control.

**Security design and first validation layer (2026-11-30):** [PC-CONTROL-SECURITY-DESIGN.md](docs/PC-CONTROL-SECURITY-DESIGN.md) now defines trust boundaries, risk tiers, typed allow-list requirements, exact-action consent, prompt-injection tests, and the staged implementation plan. The native typed request/validation layer is now implemented and tested. It does not grant permission, issue approvals, expose a Tauri command, or execute PC actions.

- [x] Define the security baseline for a permissioned tool registry, native validation, and explicit approval.
- [x] Add typed Rust action definitions and strict, bounded JSON argument validation for the initial website/application/approved-folder action set (validation only; no execution or permissions yet).
- [ ] Implement the native permission broker, per-action permission state, and short-lived one-use approvals.
- [ ] Never execute arbitrary shell commands generated by the model; no shell/terminal execution surface may be introduced.
- [ ] Require confirmation for sensitive, destructive, external, or privacy-impacting actions.
- [ ] Bind short-lived, one-use approval to the exact validated action and arguments.
- [ ] Add clear previews of what an action will do and its target/side effects.
- [ ] Add safe open-application, open-folder, and open-website actions through dedicated OS APIs.
- [ ] Add file search/read assistance with scoped user-selected folders and traversal/symlink protections.
- [ ] Add file modification only with preview, confirmation, backup/undo, and recovery options.
- [ ] Add reminders and local notifications.
- [ ] Add clipboard access only with explicit user action and visible status.
- [ ] Add browser-based Google/YouTube/web search as an internet-dependent feature.
- [ ] Distinguish local answers from online results and cite/link external sources where appropriate.
- [ ] Add optional integration adapters only after privacy, security, and licence review.
- [ ] Test prompt injection and malicious content from webpages/files.
- [ ] Add redacted audit history for tool actions, with user control over retention.

**Exit gate:** Unknown or malformed actions fail closed; no arbitrary command execution exists; consent cannot be replayed or transferred; permission revocation and cancellation block dispatch; all three platform builds/tests pass; physical OS integration is validated.

**Exit gate:** Tools can perform only documented actions within granted permissions, and sensitive actions cannot occur without the required user confirmation.

## Phase 9 — Performance, compatibility, and reliability

**Goal:** Prove the app works on the hardware profiles we advertise.

- [ ] Define a reproducible benchmark suite.
- [ ] Test 4 GB RAM machines as a constrained/basic target.
- [ ] Test 8 GB, 16 GB, and 32 GB+ profiles.
- [ ] Test CPU-only systems and available GPU acceleration.
- [ ] Measure idle RAM, model-load RAM, peak RAM, CPU usage, disk use, and startup time.
- [ ] Measure model response latency and voice latency.
- [ ] Test simultaneous workloads and prevent resource contention.
- [ ] Implement adaptive model/context recommendations.
- [ ] Test low disk space, interrupted downloads, and model corruption.
- [ ] Test sleep/resume, app restart, forced shutdown, and power loss recovery.
- [ ] Test long-running sessions and memory leaks.
- [ ] Test Windows 10 version 22H2 as the initial Windows 10 baseline and test current supported Windows 11 releases; investigate earlier Windows 10 builds before claiming support for them.
- [ ] Verify the required Microsoft Edge WebView2 Runtime is present, healthy, and compatible; provide a clear installation/repair path when it is missing or damaged.
- [ ] Verify Windows installer prerequisites and native dependencies before application launch where possible; show a useful installer or Windows-native error if the app cannot start because a prerequisite is missing.
- [ ] Test Windows scaling, multiple displays, and accessibility settings.
- [ ] Publish a compatibility matrix based on actual results.
 
### Diagnostics, health checks, and user-facing error reporting

- [ ] Run a startup health check for required application files, runtime components, database/schema state, model registration and file integrity, permissions, and available disk space.
- [x] Monitor the managed local engine process during status refresh and detect an unexpected child-process exit; show a recoverable, actionable status without enumerating unrelated processes.
- [ ] Monitor other important runtime conditions and detect recoverable failures such as missing/corrupt model files, database failures, microphone/speaker problems, and optional network-feature failures.
- [x] Capture uncaught application errors and unhandled promise rejections with a safe in-app notice, stable code, and local incident ID; never persist raw exception text or rejection values.
- [x] Add a root-level React error boundary so an unexpected render/lifecycle failure shows a recovery screen instead of leaving the desktop window blank.
- [x] Define the initial stable diagnostic error-code catalogue by component and severity; keep each code distinct from a unique per-occurrence report ID. Integrate each code only when its detection path is implemented and tested.
- [x] Attach stable codes and severity labels to concrete database, configured server/model, and low-storage health findings; keep unconfigured setup items informational and uncoded.
- [x] Capture Rust panic occurrences with a fixed privacy-safe marker in a bounded device-local log; do not persist panic payloads, source paths, or stack traces.
- [ ] Capture native crashes and process termination where the operating system provides a reliable, privacy-safe mechanism; a Rust panic hook cannot detect hard process crashes.
- [ ] Present clear native-style dialogs that explain what happened, its severity, what the user can do next, and whether retry or a safe repair is available.
- [x] Let users copy a privacy-safe diagnostic summary containing the stable error code and incident report ID without exposing raw stack traces, prompts, memory, credentials, or private paths.
- [x] Give each coded health finding its own report ID and copy action; construct copied summaries only from trusted catalogue text, never raw health messages or local paths.
- [x] Keep a bounded recent-incident history on the device using only stable error codes, report IDs, and timestamps; provide an explicit clear-history control and exclude it from exports.
- [x] Show catalogue-based explanations and safe recovery guidance for each incident without storing or displaying raw exception text, private paths, or other free-form diagnostics.
- [x] Extend severity-aware presentation to coded runtime, native panic, uncaught application, interface recovery, health findings, and incident history with consistent text labels sourced from the trusted diagnostic catalogue.
- [ ] Add Settings → Diagnostics with health status, recent error details, log location, and guided checks/repair actions.
- [ ] Keep diagnostic logs on the device by default; exclude conversation content, memories, passwords, API keys, and private files.
- [x] Allow users to review and explicitly export the current sanitized health-check report to a user-selected JSON file; never upload reports or enable telemetry automatically.
- [x] Create Unix diagnostic export files with owner-only permissions from the initial create operation; never overwrite an existing destination.
- [ ] Provide a limited pre-launch/installer prerequisite check for failures that prevent the main application from starting at all.
- [ ] Test missing DLL/runtime, damaged app files, database migration failures, low disk space/RAM, model corruption, permission denial, device loss, and unexpected shutdown scenarios.
- [ ] Remove or qualify claims that are not supported by testing.

**Exit gate:** Published hardware requirements and performance statements are supported by repeatable tests. Unsupported configurations fail gracefully.

## Phase 10 — Privacy, security, and safety review

**Goal:** Protect user data and prevent unsafe behaviour before public distribution.

- [ ] Threat-model local data, model files, plugins/tools, updates, and optional cloud connections.
- [ ] Review secure storage for credentials and optional API keys.
- [ ] Encrypt sensitive local data where justified and document key recovery limitations.
- [ ] Keep secrets out of logs, crash reports, and repository history.
- [ ] Review filesystem permissions and path handling.
- [ ] Validate all frontend/backend command inputs.
- [ ] Review dependency vulnerabilities and supply-chain risks.
- [ ] Test malicious model output, prompt injection, and untrusted file/web content.
- [ ] Verify sensitive actions require confirmation.
- [ ] Document data collection (ideally none by default), diagnostics, and telemetry.
- [ ] Ensure any optional analytics/telemetry is disclosed and opt-in.
- [ ] Write privacy policy and security reporting instructions.
- [ ] Perform an independent review where feasible before a broad public release.

**Exit gate:** No known critical security issue remains unresolved; data flows and limitations are documented; privacy defaults are verified.

## Phase 11 — Licensing and commercial readiness

**Goal:** Ensure the product can legally be distributed and potentially sold.

- [x] Record the initial commercial model as a planning decision: US$20 one-time lifetime use of the purchased version, six months of included updates, then separately purchased updates/upgrades; one active computer per licence. Final public terms, pricing, and legal review remain open.
- [x] Decide that licensing is managed by an independent server-side service and private Admin dashboard, separate from the desktop application.
- [x] Decide that the Admin dashboard is founder-only at launch, with a secure owner-controlled ability to add or revoke authorized administrators later.
- [ ] Decide and document the final product software licence and distribution model, including the exact customer-facing legal terms.
- [ ] Design and implement the separate licensing API, database, and private Admin dashboard with server-side authorization, audit logging, MFA, role separation, and ownership-transfer support.
- [ ] Implement the desktop licensing client using only the public licensing API and public entitlement-verification key; keep all administrator credentials and private signing material server-side.
- [ ] Maintain a software bill of materials (SBOM) or equivalent dependency inventory.
- [ ] Maintain a third-party notices file.
- [ ] Record licence, version, source, attribution, modification, and redistribution conditions for every dependency.
- [ ] Review Tauri, Rust crates, frontend packages, and bundled runtimes.
- [ ] Review model code licences and model-weight licences separately.
- [ ] Review speech runtime licences and individual voice licences separately.
- [ ] Review fonts, icons, illustrations, character artwork, sounds, and animations.
- [ ] Check whether commercial use, redistribution, modification, and bundling are allowed.
- [ ] Avoid assets with unclear provenance or incompatible restrictions.
- [ ] Review trademark and brand-name availability in relevant markets before launch.
- [ ] Review domain availability only if a domain is actually needed; do not purchase without approval.
- [ ] Define optional paid features, if any, with transparent costs and no forced subscription.
- [ ] Prepare end-user licence terms, privacy terms, and refund/support policies as applicable.
- [ ] Obtain qualified legal advice for final commercial terms where necessary.

**Exit gate:** Every shipped third-party asset has a documented distribution decision. No unclear or incompatible licence is silently included.

## Phase 12 — Packaging, updates, and beta

**Goal:** Deliver a safe and understandable Windows beta.

- [ ] Create reproducible release builds.
- [ ] Create Windows installer and uninstall flow with clear prerequisite checks and recovery guidance for missing or damaged runtime components.
- [ ] Decide how model downloads are presented and stored.
- [ ] Test fresh install, upgrade, downgrade policy, and uninstall data choices.
- [ ] Implement signed updates or another secure update mechanism after evaluating cost and certificate requirements.
- [ ] Explain update and code-signing costs before choosing a paid route.
- [ ] Provide release notes and version history.
- [ ] Add optional, user-approved diagnostic export.
- [ ] Create onboarding and troubleshooting guides.
- [ ] Recruit a small opt-in beta group.
- [ ] Collect feedback without collecting private conversations by default.
- [ ] Track bugs, compatibility reports, and usability issues.
- [ ] Fix release-blocking bugs before expanding the beta.

**Exit gate:** A new user can install, configure, use offline features, update safely, and uninstall without losing data unexpectedly.

## Phase 13 — Stable Windows release

**Goal:** Release a dependable first public version.

- [ ] Freeze the release scope.
- [ ] Complete regression and acceptance testing.
- [ ] Verify offline operation from a clean installation.
- [ ] Verify model and voice downloads, integrity checks, and licence notices.
- [ ] Verify privacy controls and tool confirmations.
- [ ] Publish minimum/recommended hardware based on tests.
- [ ] Publish supported Windows versions and known limitations.
- [ ] Publish user guide, FAQ, troubleshooting, privacy policy, and licence notices.
- [ ] Publish checksums and release provenance.
- [ ] Prepare a clear issue-reporting and support process.
- [ ] Tag the release and archive its build metadata.
- [ ] Monitor reported issues and publish fixes responsibly.

**Exit gate:** The release meets its published requirements and has a repeatable build, installation, and support process.

- [x] Test the actual restore transaction's interruption boundary immediately after safety-archive publication and before recovery-marker/live-database mutation; verify retained archive, unchanged live database, and abandoned plaintext workspace cleanup. Remaining crash boundaries and physical-device validation are still required.
- [x] Test abrupt process termination in the actual restore transaction immediately after recovery-marker persistence and before live-database mutation; verify fresh-process startup blocking, unchanged live data, retained safety archive, and abandoned plaintext workspace cleanup.


## Phase 14 — Post-launch expansion

**Goal:** Expand carefully without undermining the offline-first product.

- [ ] Expand Linux distribution coverage and validate supported package formats.
- [ ] Expand macOS architecture coverage (Apple Silicon and Intel where feasible), signing/notarisation, and release distribution.
- [ ] Improve Urdu and additional language support based on real user testing.
- [ ] Add more model choices after licence and performance review.
- [ ] Add optional provider/BYOK integrations behind clear settings.
- [ ] Consider optional sync or remote access only with strong encryption, explicit consent, and a cost model approved in advance.
- [ ] Evaluate richer character animation and optional 3D.
- [ ] Add community-contributed character/model packs with review and provenance controls.
- [ ] Improve accessibility and localisation.
- [ ] Review support burden, maintenance costs, and sustainability.
- [ ] Revisit roadmap priorities using user feedback and measured usage.

**Exit gate:** New features preserve the product principles and do not introduce mandatory cloud dependency or undisclosed cost.

---

- [x] Add a read-only encrypted-backup restore impact preview: authenticate and verify the archive, compare aggregate backup inventory with the current database, and clearly warn that a future restore would replace current content. The preview never exposes personal record contents or changes either database.
- [ ] Design and implement restore only after live-connection coordination, safety-copy retention, crash recovery, schema migration policy, and rollback behaviour are proven by tests.

## 5. Hardware profile policy

These are planning profiles, not final minimum specifications. The exact model, context size, voice engines, and supported features must be chosen from benchmarks.

| Profile | Intended experience | Policy |
|---|---|---|
| 4 GB RAM | Basic local companion | Smallest models, reduced context, sequential engine loading, limited concurrent features. Must be proven before claiming support. |
| 8 GB RAM | Comfortable basic use | More model options and better multitasking, subject to CPU and storage. |
| 16 GB RAM | Recommended mainstream target | Larger compact models, smoother voice and multitasking where supported. |
| 32 GB+ RAM | Advanced use | Larger local models and richer features, depending on CPU/GPU. |

Never use model file size alone as a RAM estimate. Measure runtime memory, context cache, UI, voice engines, and operating-system overhead together.

---

## 6. Offline / online feature boundary

### Expected to work offline once required assets are installed

- Local chat and local inference.
- Local conversation history.
- Local memory and settings.
- Local speech recognition and synthesis, where the selected language/voice is installed.
- Local character/personality configuration.
- Local allow-listed desktop actions that do not depend on external services.

### Internet required or optional

- Initial app/model/voice downloads.
- Web, Google, and YouTube search.
- Optional cloud model providers and BYOK endpoints.
- Update checks and application updates.
- Optional external integrations.

The interface must make the online/offline boundary visible. Offline must not be falsely implied for features that depend on remote services.

---

## 7. Privacy, safety, and trust requirements

- Local-first is the default.
- No hidden recording or background microphone activation.
- Microphone use must be visible and controllable.
- No conversation, audio, file, or memory data leaves the device without clear disclosure and consent.
- Backup & Restore is optional; no Google account or cloud service is required for core midSunday use.
- Google Drive integration must be isolated from the midSunday application/runtime and limited to the narrowest feasible Drive backup-file permissions; no broad Google-account scopes or access to Gmail, Contacts, Photos, or other services.
- Cloud backups must be encrypted locally before upload; never send backup passwords/recovery keys to Google. Disclose that the provider can still observe necessary file metadata and that third-party storage carries residual risk.
- Simple unencrypted backup files are local-only, clearly labelled, and accompanied by a storage-security warning.
- API keys must be stored securely and never committed to Git.
- Memory must be inspectable, editable, deletable, exportable, and disableable.
- Users must be able to delete local data and understand what deletion covers.
- Model-generated instructions are untrusted input.
- Webpages, documents, and other retrieved content must not be allowed to override tool permissions.
- Sensitive actions require user confirmation.
- No arbitrary shell execution by the model.
- Character design must not impersonate a real human or conceal that the companion is AI.
- Romantic character modes must not use coercion, guilt, isolation, or dependency pressure.

---

## 8. Cost-control rules

These rules apply throughout development and release:

1. No paid API, subscription, hosted backend, domain, certificate, marketplace service, or paid asset is adopted without explicit owner approval.
2. Prefer local/free tools only after verifying their licence and maintenance status.
3. CI and hosting choices must be checked for usage limits and billing triggers.
4. The product must remain useful without optional cloud services.
5. BYOK means the user supplies and pays their chosen provider directly; explain that provider's charges clearly.
6. Any future paid distribution or support plan must be transparent and must not make basic offline functionality dependent on a subscription.
7. Maintain a cost register showing service, purpose, free limits, potential charges, and approval status.

---

## 9. Testing and quality policy

Every feature should have:
- A written requirement and acceptance criteria.
- Unit tests for logic where practical.
- Integration tests for frontend/backend and model adapters.
- Manual tests on supported hardware.
- Offline tests where relevant.
- Failure and recovery tests.
- Privacy/security review where data or tools are involved.
- Licence review before distribution.

A feature is **Done** only when implementation, tests, documentation, privacy review, and licensing review (where applicable) are complete.

---

## 10. Project governance and conversation recovery

This repository is the durable source of truth. ChatGPT conversations are working sessions, not the only record of decisions.

### Required project records

- `ROADMAP.md` — phases, tasks, priorities, status, and exit gates.
- `README.md` — current overview and links.
- `docs/PROJECT-HISTORY.md` — chronological project history and confirmed decisions.
- `docs/PRODUCT-SPECIFICATION.md` — detailed product requirements.
- `docs/ARCHITECTURE.md` — current technical architecture.
- `docs/DECISIONS.md` — dated architecture/product decision records and rationale.
- `docs/RISKS-AND-OPEN-QUESTIONS.md` — unresolved questions and risks.
- `CHANGELOG.md` — user-visible changes by release.
- `LICENSE-REVIEW.md` — dependency, model, voice, and asset licence inventory.

### Rules for maintaining continuity

- Update the roadmap whenever a task starts, changes, is blocked, or is completed.
- Record why important decisions were made, not just what was chosen.
- Mark each item as **Proposed**, **Approved**, **In progress**, **Blocked**, **Done**, or **Deferred**.
- Do not mark a task Done without evidence or a recorded test result.
- Keep a short **Current Status / Next Actions** section near the top of the roadmap.
- At the end of a major development session, write a handoff note with files changed, commit references, tests run, outcomes, unresolved issues, and next exact step.
- If a conversation is lost, start from this repository and its latest commit; do not rely on reconstructing decisions from memory.
- Preserve previous decisions in Git history. Do not silently rewrite a confirmed decision; document a superseding decision and its reason.

### Development workflow — current decision (2026-11-29)

The previous five-batch / parallel-branch workflow is **retired**. It added duplicate CI runs and branch/merge overhead without saving enough time.

- Develop directly on the `main` branch for normal project work.
- Work on one coherent feature milestone at a time; group related changes into a focused commit rather than splitting work into artificial batches.
- After committing to `main`, use the single Windows, Linux, and macOS GitHub Actions matrix run as the automated validation for that commit.
- If a check fails, diagnose and fix the issue directly on `main`, then let the next push trigger the validation run. Do not create a separate test branch or PR just to run the same checks again.
- Do not create five parallel branches, five PRs, or a second post-merge CI run as a routine workflow.
- Keep changes focused and inspect the affected code before committing. Use a separate branch only when the product owner explicitly requests one or a change genuinely cannot be handled safely on `main`.
- CI success confirms only the automated checks that ran; it does not replace physical Windows, Linux, and macOS testing.

Historical batch numbers and entries elsewhere in this roadmap are development history, not instructions to resume the retired five-batch workflow.


---

## 11. Current status and immediate next actions

**Current stage:** Phase 4 — Offline local chat engine integration. The repository includes a managed llama.cpp server lifecycle, loopback-only streaming generation and cancellation, local SQLite conversations and memories, model registration and integrity checks, GGUF metadata/tensor/KV-cache and memory evidence, hardware monitoring, first-run setup guidance, runtime health reporting, and local diagnostics. Batches #257–#282 built the local database backup, manifest and inventory verification, authenticated encrypted backups, read-only restore preview, and full SQLite/foreign-key verification. Cross-platform CI validates compilation and tests; real inference quality, offline behaviour, crash recovery, and physical-device restore safety still require testing.

**Completed:**
- [x] Product name selected: midSunday.
- [x] Create the first interactive workspace UI prototype with conversation view, local-session composer, companion selection, settings screens, responsive layout, and Rust-core status indicator. This is UI-only; no AI response, persistent storage, voice, or hardware detection is claimed.
- [x] Independent private GitHub repository created under the Friday organisation.
- [x] Cross-platform direction established: Windows, Linux, and macOS builds; Windows remains the first priority.
- [x] Configure automatic parallel Windows/Linux/macOS CI builds for pushes to `main` and pull requests targeting `main`; retain manual dispatch for package artifacts. Standard hosted runners only; automatic CI does not retain artifacts.
- [x] Offline-first, no-hidden-cost principles established.
- [x] Core companion, local voice, memory, personalities, and safe PC interaction identified as intended product areas.
- [x] Initial complete roadmap drafted.

**Next actions:**
1. Continue the encrypted database restore work against [BACKUP-RESTORE-DESIGN.md](docs/BACKUP-RESTORE-DESIGN.md): integrate the verified safety archive, then prove live-connection copy, rollback, and crash recovery before enabling restore. Batch #291 now validates the SQLite online-copy API in an isolated, disposable candidate database only.
2. Validate local server startup, generation, cancellation, unexpected process-exit reporting, and clean shutdown on physical Windows, Linux, and macOS devices.
3. Test model compatibility, memory pressure, long sessions, sleep/resume, and unexpected server termination; CI cannot replace hardware testing.
4. Continue Phase 1 benchmarks for compact models, Pakistani Urdu/Roman Urdu speech, and realistic low-memory hardware profiles.
5. Complete model import/download UX only after source, licence, integrity, storage, and user-consent requirements are designed.

**Not yet done:** Encrypted backup restore, cloud backup, model-file backup, separate JSON-settings backup, physical-device recovery validation, and a verified release installer remain incomplete. Cross-platform CI success is not physical-device validation.

---

## 12. Change log

- **2026-11-23 — Roadmap 0.1:** Initial end-to-end product and development roadmap created from the current midSunday project decisions and technical proposals.
- **2026-11-23 — Phase 1 checkpoint:** Initial desk research documented in `docs/PHASE-1-RESEARCH.md`; no technology or asset approved and no benchmarks claimed.


### 2026-11-23 — Local runtime research update
- [x] Confirm upstream MIT licensing for llama.cpp and Ollama at repository level.
- [x] Confirm Ollama distinguishes free local model execution from separately priced cloud model usage.
- [x] Document why compact models can handle bounded text tasks but are not yet proven for nuanced companion dialogue or Pakistani Urdu.
- [x] Add Qwen3.5-0.8B as an additional compact model test candidate.
- [ ] Compare llama.cpp and Ollama with the same model on Windows.
- [ ] Run the compact-model task suite and hardware benchmarks.
- [ ] Continue Pakistani Urdu STT/TTS candidate evaluation.

This update is desk research only. It does not approve a final runtime/model or claim hardware compatibility. See `docs/PHASE-1-RESEARCH.md`.


### 2026-11-23 — Scalable hardware direction confirmed
The product owner confirmed that midSunday must not be designed only for 4 GB machines. The experience should scale upward so users with 6 GB, 8 GB, 16 GB, 32 GB, and higher-memory systems can benefit from stronger models, longer context, richer voice, and better multitasking. The 4 GB profile remains a constrained compatibility target, not the universal design ceiling.

- [x] Record multi-tier hardware direction in the decision log.
- [x] Expand hardware planning profiles to include 6 GB and 64 GB+.
- [ ] Define user-selectable resource-aware Automatic / Lightweight / Balanced / High capability modes.
- [x] Implement a first non-binding capability assessment from installed RAM and CPU topology, including a separate current-memory-pressure warning; keep model compatibility and automatic changes out of scope until GPU/runtime data and benchmarks exist.
- [ ] Benchmark representative machines across available RAM, CPU, and GPU classes.
- [ ] Build a model catalogue with measured resource requirements and quality trade-offs.
- [ ] Verify simultaneous LLM/STT/TTS workloads at each supported profile.

See `docs/HARDWARE-COMPATIBILITY.md` and `docs/PRODUCT-SPECIFICATION.md`. All tiers remain targets until tested.


### 2026-11-23 — Hardware intelligence research added

OpenJarvis's hardware auto-detection and engine/model recommendation workflow has been verified against its current documentation and source. midSunday now has a proposed, more complete Windows-first **Hardware Intelligence & Adaptive Resource Manager (HIARM)** design, including storage checks and live resource-aware workload scheduling.

- [x] Verify OpenJarvis's documented detection/recommendation workflow and inspect its current source.
- [x] Create `docs/HARDWARE-INTELLIGENCE.md` with scope, proposed Windows detection approach, privacy rules, user controls, and acceptance criteria.
- [x] Link the requirement from README, architecture, and hardware compatibility documentation.
- [x] Record D-016 as a proposal, not an approved implementation decision.
- [ ] Compare Windows hardware-detection APIs and suitable Rust libraries.
- [ ] Define benchmark-backed model resource estimates, including context and GPU offload.
- [ ] Define safe live resource-pressure thresholds and workload scheduling behaviour.
- [ ] Validate detection and recommendation accuracy on representative Windows hardware.

This is desk research and documentation only. No detection code or benchmark has been implemented. OpenJarvis is a reference, not a midSunday dependency. The detailed design is in `docs/HARDWARE-INTELLIGENCE.md`.


### 2026-11-24 — Windows hardware detection research

- [x] Map Windows APIs for physical/available RAM, CPU topology, DXGI GPU enumeration and memory budgets, and model-storage free space.
- [x] Review `sysinfo`, Microsoft's `windows` crate, and optional NVIDIA NVML wrapper as Rust candidates.
- [x] Document why WMI `AdapterRAM` is not authoritative and why GPU inventory, VRAM capacity, process memory budget, and runtime acceleration support must remain distinct.
- [ ] Check exact dependency versions, MSRV, licences, features, and dependency tree against the eventual Rust toolchain.
- [ ] Build a read-only Windows hardware-detection prototype after Phase 1 architecture and framework decisions.
- [ ] Validate all reported values against Windows system tools on multiple hardware configurations.

This checkpoint completes initial desk research only. No crate was added and no code or hardware benchmark was run. See `docs/HARDWARE-INTELLIGENCE.md` sections 12 and 13.


### 2026-11-24 — Preliminary scalable model ladder researched

- [x] Add Qwen3.5 candidates from 0.8B through 27B to the Phase 1 research matrix.
- [x] Add Gemma 4 E2B/E4B as edge-oriented comparison candidates.
- [x] Record observed Q4 GGUF file sizes, licensing/provenance gates, and warnings that file size is not runtime RAM.
- [x] Define 4/6–8/16/32/64 GB+ benchmark buckets without turning them into compatibility promises.
- [ ] Run the fixed English, Pakistani Urdu, Roman Urdu, code-switching, companion-personality, and reasoning evaluation suite.
- [ ] Measure context, load time, first-token latency, tokens/second, peak RAM, GPU budget, and stability on real Windows PCs.
- [ ] Select model defaults only after benchmark and licence evidence.

Research is recorded in `docs/PHASE-1-RESEARCH.md` section 16. This is a desk-research shortlist; no models have been downloaded or run.


### 2026-11-24 — First managed local-runtime process milestone

- [x] Add a llama.cpp child-process supervisor using Rust's `std::process::Command`.
- [x] Use an argument array only; never invoke a shell or accept model-generated command text.
- [x] Require existing regular files for the executable and GGUF model; no automatic downloads.
- [x] Validate loopback-only host configuration before process launch.
- [x] Add explicit process status inspection, stop/wait handling, and best-effort cleanup on drop.
- [x] Add unit tests for argument construction and optional CPU thread configuration.
- [x] Verify the new module with Windows, Linux, and macOS CI (Run #24 passed).
- [ ] Add bounded startup/readiness polling and detect early process exit.
- [ ] Add a typed loopback HTTP client for health and chat-completion requests.
- [ ] Add cancellation, timeout, and crash-recovery integration tests using a controlled test server.

This is the first process-management implementation, not a working model integration. The desktop app does not yet start this supervisor, check HTTP readiness, or generate model responses. No llama.cpp binary or model has been downloaded or bundled.


### 2026-11-24 — Local runtime readiness and HTTP client milestone

- [x] Add a typed HTTP client for llama.cpp health and OpenAI-compatible chat-completion endpoints.
- [x] Restrict the client to the validated loopback IP and port; disable environment proxies and redirects.
- [x] Add bounded HTTP request timeouts and bounded startup polling.
- [x] Treat the model-loading health response as not-yet-ready and detect an exited child process.
- [x] Add mock-server tests for health, loading-to-ready transitions, early process exit, timeout, loopback validation, and chat-completion response parsing.
- [x] Verify this milestone with Windows, Linux, and macOS CI (Run #24 passed).
- [ ] Add cancellation-safe generation and explicit request cancellation.
- [ ] Add crash-recovery integration tests with a controlled child process.
- [ ] Connect the runtime coordinator to the desktop application only after lifecycle and cancellation behaviour are verified.

The HTTP client is local-only and uses the llama.cpp health and chat-completion endpoints. This remains a runtime integration layer, not an end-user working model: no server binary or model is installed, selected, downloaded, or bundled, and the desktop UI is not yet connected to inference.


### 2026-11-24 — Streaming generation and cancellation milestone

**CI correction:** Runs #27, #28, and #29 exposed a missing direct `serde_json` dependency and an invalid non-ASCII raw byte-string test. Both were corrected; Run #31 then passed all three platform jobs.

- [x] Add server-sent-event streaming for local chat completions.
- [x] Add a cloneable cancellation signal that can be triggered from another thread.
- [x] Stop delivering deltas after cancellation and drop the local HTTP response stream.
- [x] Return the runtime lifecycle to Ready after a cancelled request; mark it Failed on other communication errors.
- [x] Add mock-server tests for streaming deltas, cancellation between events, and cancellation before any request is sent.
- [x] Verify this milestone with Windows, Linux, and macOS CI (Run #31 passed all three jobs).
- [x] Add controlled child-process tests for unexpected exit detection, stop/wait cleanup, and idempotent shutdown.
- [x] Add a controlled streaming-server test proving cancellation closes the client HTTP connection.
- [ ] Verify that the actual llama.cpp server promptly stops CPU/GPU generation after client disconnect under real workloads.
- [ ] Add a managed-session restart/recovery API with explicit state and bounded restart policy.
- [ ] Connect the runtime coordinator to Tauri commands only after lifecycle and cancellation behaviour are verified.

Cancellation is verified at the client transport boundary: the test server observes the client connection close after cancellation. This does not yet prove that llama.cpp promptly stops its internal CPU/GPU computation. Controlled child-process tests cover exit detection and safe shutdown; automatic session restart is not implemented. No external service is involved, and no model or server binary is downloaded. The desktop UI remains unconnected.



### 2026-11-24 — Recovery integration verification

- [x] Add an injectable process boundary so lifecycle recovery can be tested without downloading or launching a real model.
- [x] Test successful process replacement and readiness.
- [x] Test retry after a startup failure.
- [x] Test recovery exhaustion, exact attempt count, and final Failed state.
- [x] Test that recovery is rejected while the session is Ready.
- [x] Verify the tests on Windows, Linux, and macOS CI (Run #35 passed all three jobs).
- [x] Test replacement processes that launch but never become healthy, including cleanup and final Failed state.

The test seam substitutes only the managed-process boundary. The HTTP readiness path remains real loopback TCP, while fake process handles make restart outcomes deterministic. These tests do not claim real llama.cpp compute cancellation or model inference behaviour.

### 2026-11-24 — Bounded runtime recovery implementation

- [x] Define an explicit recovery policy with a default of two attempts and a hard maximum of three.
- [x] Restrict recovery to Failed or Stopped session states; reject attempts during active startup/generation/ready states.
- [x] Stop and reap the previous child process before launching a replacement.
- [x] Reuse the validated loopback client and require the replacement server to pass bounded readiness checks.
- [x] Clean up failed replacement processes and stop after the configured attempt budget.
- [x] Add policy validation tests for defaults, zero attempts, and attempts above the hard limit.
- [x] Add controlled integration tests for successful restart, repeated startup failure, and recovery exhaustion.
- [x] Verify the recovery implementation on Windows, Linux, and macOS CI (Run #36 passed all three jobs).
- [ ] Confirm real llama.cpp cancellation and restart behaviour under representative workloads.

Recovery is explicit rather than automatic: the future coordinator must decide when a retry is appropriate and present the failure to the user if the bounded budget is exhausted. This change does not connect the runtime to the UI, install a model, or download a server binary.


### 2026-11-24 — Tauri local-runtime coordinator boundary

- [x] Add an application-owned runtime manager with one managed session at a time.
- [x] Expose serializable runtime status snapshots without exposing process internals.
- [x] Add Tauri commands for status, explicit local start, bounded generation, stop, and explicit recovery.
- [x] Keep model and executable paths user-supplied; do not download or bundle either asset.
- [x] Serialize lifecycle operations through one managed mutex so concurrent commands cannot mutate the same session simultaneously.
- [x] Verify the coordinator and Tauri command boundary on Windows, Linux, and macOS CI (Run #37 passed all three jobs).
- [ ] Connect the chat UI to these commands only after the command boundary and streaming/cancellation UX are implemented.

This is an application IPC foundation, not a user-ready model setup flow. The current frontend does not invoke these runtime commands, there is no model picker or bundled engine, and the synchronous generation command is an initial bounded integration step. Streaming UI and cross-command cancellation remain future work.


### 2026-11-24 — Responsive runtime commands and cancellation boundary

- [x] Separate runtime operation serialization from status snapshots so status reads do not wait behind model startup or generation.
- [x] Move blocking runtime work onto Tauri's blocking worker pool instead of occupying the async command executor.
- [x] Add a cancellation command that can signal an active streaming generation without waiting for the runtime operation lock.
- [x] Route manager generation through the already-tested streaming transport and collect deltas until the UI event-stream integration is implemented.
- [x] Make the runtime manager safely cloneable for worker tasks while keeping one shared process/session owner.
- [x] Add tests for status visibility during a busy operation and immediate cancellation signalling.
- [x] Verify responsive commands and cancellation on Windows, Linux, and macOS CI (Run #38 passed all three jobs).
- [x] Add frontend event delivery for streaming text and a visible Stop generating control.

Cancellation closes the local HTTP response stream. Whether the actual llama.cpp process stops its internal CPU/GPU work immediately remains server-dependent and requires real-engine testing. The frontend is still not connected to these commands; no model is bundled or downloaded.


### 2026-11-24 — Frontend runtime connection and live chat streaming

- [x] Poll the Rust runtime status from the desktop UI and display the real lifecycle state.
- [x] Add a local-engine setup panel that accepts existing llama.cpp executable and GGUF model paths.
- [x] Start and stop the local runtime through the Tauri command boundary.
- [x] Forward streaming text deltas from the Rust runtime manager to the React chat through a Tauri IPC channel.
- [x] Add a visible Stop generating action that signals the existing cancellation command.
- [x] Keep generation disabled until the local runtime reports Ready.
- [x] Preserve the no-download policy: paths must refer to files already present on the user's device.
- [ ] Verify TypeScript compilation, frontend build, Rust tests, and desktop packaging on Windows, Linux, and macOS CI.
- [ ] Test the complete UI-to-model path with a real user-installed llama.cpp server and a legally compatible GGUF model.
- [ ] Add native file/folder selection after reviewing the minimal Tauri dialog-plugin dependency and permission surface.

The frontend now has a real IPC path for local runtime setup, live generation deltas, cancellation, and lifecycle status. This does not mean a model is bundled or automatically installed. The user must provide an existing compatible server executable and GGUF model. Until a real engine/model is tested, end-to-end inference remains unverified. Conversation persistence, memory, voice, and hardware detection remain separate future milestones.


### 2026-11-24 — Multi-turn chat context and native local file selection

- [x] Add typed user/assistant conversation-history messages to the generation request.
- [x] Validate history count, individual message size, empty content, and aggregate history size before sending requests.
- [x] Preserve chronological message order and append the current user prompt for both streaming and non-streaming llama.cpp requests.
- [x] Add unit tests for conversation message ordering and history validation.
- [x] Add native single-file selection for the llama-server executable and GGUF model through the Tauri dialog plugin.
- [x] Add only the dialog open permission; no filesystem-wide frontend permission is granted.
- [x] Cancel active generation when starting a new conversation so a previous stream cannot continue filling a cleared chat.
- [ ] Verify TypeScript, Rust tests, and desktop packaging on Windows, Linux, and macOS CI (Run #40).
- [ ] Test real multi-turn inference with a local llama.cpp server and model; no model or server is bundled.
- [ ] Review exact plugin/dependency licences and generate a committed npm lockfile before distribution.

The chat now sends previous visible user/assistant turns with each new prompt, bounded to 64 prior messages and 128 KiB of prior message content. This is session-only context, not saved to disk. The native picker only returns selected paths; Rust still validates that the executable and model exist. No model download, cloud service, or paid dependency has been added.


### 2026-11-24 — Bounded conversation-context hardening

- [x] Keep the newest eligible user/assistant turns while preserving chronological order.
- [x] Skip empty assistant placeholders and system messages before building request history.
- [x] Enforce the backend's 64-message, 32 KiB-per-message, and 128 KiB-total history limits in the frontend.
- [x] Add a 32 KiB UTF-8 limit for the current prompt in both frontend and Rust validation.
- [x] Add a Rust regression test for oversized prompts.
- [ ] Verify TypeScript, Rust tests, and desktop packaging on Windows, Linux, and macOS CI.

The frontend now trims history to the newest messages that fit the same byte limits enforced by Rust, preventing long sessions from failing simply because the visible transcript grows. Empty streaming placeholders are excluded. The current prompt is separately capped at 32 KiB of UTF-8 content. This does not persist chat history or change the session-only privacy behaviour.


### 2026-11-24 — Local conversation persistence implementation

- [x] Add a SQLite-backed local conversation store under the operating system's application-data directory.
- [x] Create conversation and message tables with foreign-key cascade deletion and ordered message retrieval.
- [x] Add Rust commands for listing, creating, reading, appending, renaming, and deleting conversations.
- [x] Validate message roles, non-empty content, 32 KiB message size, and conversation titles.
- [x] Add Rust tests for create/list/rename, ordered message storage, invalid message rejection, and delete cascade.
- [x] Load the most recently updated conversation at app startup and show saved conversations in the sidebar.
- [x] Save user messages before generation and assistant replies after generation completes or stops.
- [x] Add local conversation open, rename, and delete controls.
- [ ] Verify SQLite persistence and the full workflow on real Windows, Linux, and macOS devices.
- [ ] Review bundled SQLite dependency licence and migration/backup strategy before release.

Conversation history is separate from the future personal-memory system. It remains on-device in the app data directory; no cloud service or account is involved. Deleting a conversation removes its messages through the database foreign-key cascade. A real-device restart and data-recovery test is still required before calling persistence production-ready.


### 2026-11-24 — Local GGUF integrity and launch preflight

- [x] Reject files with a `gguf` extension but without the GGUF magic header.
- [x] Verify registered model files against their saved size and SHA-256 fingerprint on demand.
- [x] Recheck the selected file before starting the local engine; registered files must match their catalogue fingerprint.
- [x] Permit an unregistered existing GGUF file to be selected, while clearly reporting that no saved fingerprint is available.
- [x] Add regression tests for invalid headers, changed files, missing files, and unregistered model preflight.
- [ ] Verify all changes on Windows, Linux, and macOS CI.

The check is local and reads the selected model file; it does not upload, copy, or download model data. A matching fingerprint confirms that the file matches the local catalogue record, not that the model is safe, correctly licensed, or trustworthy.


### 2026-11-24 — Functional companion styles and local system prompts

- [x] Turn Best friend, Mentor, and Professional selections into actual local model instructions.
- [x] Add user-authored custom style notes for the Custom character option.
- [x] Add Girlfriend and Boyfriend built-in styles with respectful, non-explicit, non-coercive behaviour boundaries.
- [x] Persist selected companion, custom style notes, and up to 20 editable named character profiles in the local app-data directory.
- [x] Validate companion settings versions, selected profile references, unique names/IDs, and instruction size limits on the Rust side.
- [x] Send system instructions as a system-role message before conversation history.
- [x] Enforce an 8 KiB UTF-8 system-prompt limit in the Rust request validator.
- [x] Keep system prompts out of the saved conversation transcript and add tests for validation and message ordering.
- [ ] Persist companion preferences and custom style notes across app restarts; current custom notes last only while the app remains open.

The selected companion style now affects responses generated by the local model. System instructions are sent only to the configured loopback llama.cpp endpoint and are not stored as conversation messages. Custom style notes are session-only in this milestone.


### 2026-11-24 — Explicit local memory foundation
- [x] Add a schema-version-2 SQLite migration that preserves existing conversation data and creates separate saved-memory and app-preference tables.
- [x] Add explicit memory create, list, edit, individual delete, clear-all, enabled/disabled preference, and versioned JSON export commands.
- [x] Start memory disabled by default; include up to 20 recent user-entered memories (maximum 4 KiB) in local model context only when enabled.
- [x] Keep automatic memory extraction out of scope; only details the user explicitly saves are stored.
- [x] Keep memory separate from chat history and make clearing one leave the other untouched.
- [x] Add validation and Rust regression tests for migration, limits, CRUD, export, and persisted enable/disable preference.

This milestone does not implement automatic memory extraction, memory import/restore, semantic retrieval, cloud memory, or verified real-device crash recovery. Memory is sent only to the configured local inference endpoint when the user enables it.


### 2026-11-24 — Local user profile and memory settings clarity
- [x] Add a local preferred-name profile with an explicit opt-in for natural name use in conversations.
- [x] Persist the preferred name and name-use preference in the existing local SQLite app-preferences table.
- [x] Validate and trim preferred names on the Rust side; keep the field optional and allow nicknames.
- [x] Explain the difference between the 100-entry storage cap and the 20-entry / 4 KiB per-prompt context budget.
- [x] Clarify that saved memories are not automatically deleted when storage is full and are not included in prompts while memory is disabled.
- [x] Verify profile persistence and validation with Rust regression tests.

The profile is optional and device-local. midSunday uses the preferred name naturally and sparingly only when the user enables that preference. The memory cap stores up to 100 separate entries (up to 2,000 characters each); the prompt builder currently selects up to 20 recently updated entries within 4 KiB. Memory import/restore and automatic memory extraction remain unimplemented.


### 2026-11-25 — Awareness sensitive-data screening hardening

- [x] Expand Rust-side Awareness screening for credential labels, common API-token prefixes, email addresses, phone-like numeric sequences, long numeric identifiers, payment details, private-message labels, home-address labels, and selected identity-document labels.
- [x] Keep screening in the backend validation path so UI changes cannot bypass it.
- [x] Add regression coverage for international phone formats, tagged email addresses, API secrets, address labels, identity-document labels, and date-of-birth labels.
- [x] Keep ordinary harmless Awareness facts accepted and preserve the existing item size/category validation.
- [ ] Independently evaluate broader multilingual and context-aware sensitive-data detection before any automatic learning is enabled.

This is deliberately conservative screening, not comprehensive detection. It can reject some harmless numeric facts and cannot guarantee detection of every secret, private message, address, or sensitive detail. Automatic learning remains disabled and unimplemented; users should never enter secrets or private information into Awareness.

### 2026-11-24 — Awareness source provenance and relearning exclusions

- [x] Upgrade the local SQLite database from schema v4 to v5 without changing existing conversations, saved memories, Awareness items, or history.
- [x] Expose source-record provenance on Awareness items; manually entered facts are explicitly labelled as user-entered, while future conversation/search records can carry their source record ID.
- [x] When an Awareness item is deleted, save a SHA-256 content fingerprint and metadata-only source/category/timestamp exclusion so matching information can be blocked from future automatic ingestion.
- [x] When an item is rewritten or all items are cleared, suppress the replaced/cleared content fingerprints as well.
- [x] Provide local review and clear controls for relearning exclusions; clearing exclusions never restores deleted items.
- [x] Add a reusable backend check for future learning pipelines to test whether a candidate fact is excluded before ingestion.
- [x] Keep original deleted text out of the exclusion table; it stores only a fingerprint and limited metadata.
- [x] Keep deliberate user-entered items allowed even when a matching automatic-learning exclusion exists.
- [x] Add regression tests for delete/edit/clear suppression, normalised matching, deliberate re-entry, and absence of raw content in the exclusion schema.
- [ ] Add an explicit source-evidence review/deletion model for conversation/search-derived learning before automatic ingestion is implemented.

The exclusion mechanism is a safeguard foundation, not an active learning pipeline. Automatic learning remains disabled and unimplemented. The fingerprint is not the original text, but it is still local metadata and should be treated as private. The future ingestion path must call the suppression check before writing any automatically learned item.

### 2026-11-24 — Awareness activity history and provenance

- [x] Upgrade the local database from schema v3 to v4 without altering existing Awareness items, saved memories, or conversations.
- [x] Record manual Awareness add/edit/delete/clear/export events in a separate metadata-only history.
- [x] Show recent history in Settings → Awareness, including event, category, item reference, and local timestamp.
- [x] Let users clear history independently without deleting their Awareness items.
- [x] Keep item text and raw source evidence out of the history table; retain at most 500 recent metadata events in the UI query.
- [ ] Add provenance/source-evidence controls and deletion/relearning suppression before automatic ingestion is implemented.

### 2026-11-24 — Awareness item management and first privacy screening

- [x] Add local Awareness item list, deliberate user-entry, category assignment, edit, individual delete, clear-all, and versioned JSON export commands.
- [x] Keep Awareness records separate from saved memories and conversation history; clearing Awareness items leaves both other stores untouched.
- [x] Record provenance as user-entered, knowledge type as observed, and confidence as explicit user-provided certainty for manually added items.
- [x] Add conservative Rust-side rejection checks for common credential labels, token formats, email addresses, and long numeric identifiers before an Awareness item is saved.
- [x] Add Settings UI to review, categorise, rewrite, delete, clear, and export every Awareness item.
- [ ] Expand and independently test sensitive-data detection, including international identifiers and context-aware private-data handling; deterministic checks are not a complete guarantee.
- [x] Add a metadata-only Awareness activity history for manual add/edit/delete/clear/export actions, with local review and a separate clear-history control.
- [x] Keep history free of Awareness item text, raw conversations, raw searches, credentials, and private source content; retain only event type, item ID, category, and timestamp.
- [ ] Add source-evidence review and deletion/relearning suppression records before automatic ingestion is implemented.
- [ ] Add automatic learning from conversations/searches only after all privacy filters, category exclusions, source controls, and review/deletion safeguards are tested.

This batch supports only deliberate user-entered Awareness items. It does not read conversations, search activity, browser history, or other applications. The sensitive-data checks are conservative first-pass safeguards, not a promise that every possible secret or private detail can be detected; users should not enter secrets. Automatic learning remains disabled and unimplemented.

### 2026-11-24 — Awareness foundation and explicit learning preferences

- [x] Upgrade the local SQLite database from schema v2 to v3 without deleting conversations or saved memories.
- [x] Add separate local tables for future Awareness items and metadata-only learning activity history; the activity table intentionally has no raw-content column.
- [x] Add persisted Awareness settings for the master switch, conversation learning, and in-app search learning. All are OFF by default; source preferences remain independently saved while the master switch is paused.
- [x] Add a Settings → Awareness panel with individual switches and an explicit notice that automatic learning is not active in this build.
- [x] Keep the current implementation collection-free: the switches save preferences only and do not read or ingest conversations or searches.
- [ ] Implement automatic learning only after secret/private-data filtering, source provenance, deletion/relearning safeguards, and user-visible review are in place.

This is a storage/settings foundation only. No password, credential, private message, or search content is collected by the new tables or controls. The future learning pipeline must enforce the binding Awareness privacy contract before any ingestion is enabled.


### 2026-11-25 — Awareness source lifecycle and deletion integrity

- [x] Upgrade the local SQLite schema from version 6 to version 7 and add indexes for source-linked Awareness items and pending suggestions.
- [x] Treat conversation-derived Awareness items and pending suggestions as dependent on their source messages.
- [x] When a user deletes one conversation, remove its derived Awareness items and pending suggestions in the same database transaction.
- [x] When a user clears all conversations, remove all conversation-derived Awareness items and pending suggestions in the same transaction.
- [x] Record metadata-only deletion events for Awareness items removed with their source conversation; never copy source text into the history.
- [x] Add regression tests for individual conversation deletion and clear-all cleanup.
- [x] Add a user-facing, read-only source-evidence viewer for pending conversation-derived suggestions; it retrieves only the original user-authored message and fails closed if it no longer exists.
- [x] Add source-evidence viewing to saved conversation-derived Awareness items as well as pending suggestions. The viewer returns only the original user-authored message and fails closed when unavailable.
- [x] Add an explicit source-linked deletion action for saved conversation-derived Awareness items. The Rust layer verifies the exact item/message relationship and source existence, then atomically deletes only the saved fact, records metadata history, and adds a one-way relearning suppression fingerprint; the original conversation remains unchanged.
- [x] Keep the saved item's evidence panel read-only for original message content while offering a separate, clearly confirmed action to remove the linked saved fact and block matching relearning.
- [ ] Add equivalent source lifecycle handling for in-app search evidence when a local search-history store is implemented.

Conversation-derived Awareness must not outlive the conversation messages that support it. Deleting a source conversation now removes its linked learned items and pending suggestions atomically, while preserving unrelated manually entered Awareness items, saved memories, and other conversations. This is a lifecycle safeguard, not an active learning feature; automatic extraction remains disabled and unimplemented.


## Awareness learning safety and review integrity
- Conversation-derived Awareness candidates and learned items must reference a real, existing local message ID; reject missing, stale, or fabricated source references.
- Suggestion approval must be one atomic SQLite transaction: recheck source existence, master/source/category settings, sensitive-data screening and suppression; insert the permanent item and metadata history; remove the pending suggestion only when every step succeeds.
- Suggestion rejection must atomically record a one-way suppression fingerprint and remove the pending suggestion.
- Failed review actions must leave the pending queue and permanent Awareness state consistent.
- Manual user-entered Awareness remains independent of conversation source references and automatic-learning switches.
- Automatic extraction remains inactive until separately implemented and explicitly opted in.

### 2026-11-25 — Windows 10/11 compatibility and diagnostics direction

- Confirmed Windows 10 and Windows 11 as the intended Windows support targets, while retaining one shared cross-platform application codebase.
- Set Windows 10 version 22H2 as the initial compatibility baseline; earlier Windows 10 builds must be evaluated against the actual Tauri, WebView2, and runtime dependencies before being advertised as supported.
- Added requirements for startup health checks, runtime/crash detection, clear user-facing error dialogs, a Diagnostics centre, local-by-default logs, and user-approved diagnostic export only.
- Added installer/pre-launch prerequisite checks for failures such as missing or damaged WebView2/runtime components that could prevent midSunday itself from opening.
- Windows 7 and Windows 8/8.1 are not official support targets.

---

# INTERNAL / CONFIDENTIAL — Commercial licensing and delivery plan

> This section is an internal planning record, not public product documentation. Revisit and remove or replace it before the public release. Commercial terms, prices, update periods, payment providers, and infrastructure remain subject to final legal, technical, and cost review.

## 1. Commercial licence model

- Initial target price: **US$20 one-time purchase** for a lifetime-use licence. The price is a planning target, not a final public offer.
- One licence may be active on **one computer at a time**. The owner may deactivate it and transfer it to another computer, subject to reasonable anti-abuse controls.
- Lifetime use does **not** mean lifetime feature updates or lifetime technical support.
- Include updates released during the first **six months from the purchase date**. This period covers feature updates, improvements, bug fixes, and security updates released within that window.
- After the included update period ends, the customer may continue using the licensed version they already have indefinitely. Updates released after that period require a separately purchased upgrade or update entitlement; no subscription is required to keep using the existing version.
- Consider a fair discounted upgrade price rather than automatically charging the full initial purchase price again. Final upgrade pricing and the exact meaning of a major-version upgrade must be defined before sales begin.
- Do not promise lifetime technical support. Define a realistic support policy separately.

## 2. Separate licensing infrastructure

- Use a small, independent licensing service, with Cloudflare Workers and D1 as an initial candidate, subject to current free-tier quotas, terms, availability, and a tested migration path.
- The licensing service manages purchase verification, licence issuance, activation/deactivation, device transfers, recovery, replacement, revocation, and update entitlements.
- Keep licensing infrastructure separate from the midSunday application and its local data. It must not become a chat, memory, model, file, microphone, or backup service.
- Keep requests lightweight and event-driven. Do not run a continuously active server or scheduled workload unless a demonstrated requirement justifies it.
- Free-tier quotas are limits, not a guarantee of unlimited free service. Disclose unavoidable payment-processing or email-delivery costs before choosing providers.

## 3. Licence administration and founder/test licences

- Provide a private administration process for creating, issuing, reviewing, suspending, revoking, and replacing licences.
- Support manually issued founder, development, demonstration, and QA licences without requiring a customer payment.
- Support batch issuance only for controlled testing or approved promotions.
- Record purchase references, licence status, entitlement dates, activation events, and administrative actions with minimal necessary metadata.
- Protect administration with strong authentication, least privilege, and audit records. Never embed an administrative master key in the desktop application.

### 3.1 Private Admin dashboard — founder-only at launch

- Provide a private web-based Admin dashboard that is deployed and operated separately from the midSunday desktop application. The dashboard, licensing API, and licensing database form an independent licensing system; none is bundled into the desktop installer.
- **Initial access decision:** only the founder (the product owner) may access the Admin dashboard at launch. Do not offer public administrator registration or self-service admin invitations.
- Preserve the ability for the founder to add, change, suspend, and revoke additional authorized administrators later, if the project grows or ownership/business arrangements change. Adding administrators is an explicit, authenticated owner action; it is not enabled by default.
- Design for least-privilege roles before additional administrators are introduced. For example, a future support/operator role may handle approved customer and licence tasks without access to owner/security settings, signing keys, or administrator management.
- Require strong authentication for every administrator; prefer phishing-resistant MFA/passkeys where supported, short-lived protected sessions, rate limits, and re-authentication for sensitive actions. Keep recovery and emergency-access procedures documented and tightly controlled.
- Provide a focused dashboard for licence creation/issuance (including founder and test licences), customer/purchase lookup, licence status and entitlement dates, activation/deactivation records, device-transfer support, recovery, replacement, suspension/revocation, update entitlements, and security/audit logs.
- Record who performed each privileged action, what changed, when it happened, and the minimum necessary context. Make audit records tamper-resistant to ordinary dashboard users; do not expose secrets in logs.
- Keep the Admin dashboard's privileged API routes server-side and separately authorized. The desktop application must never contain administrator credentials, admin tokens, database credentials, or private signing keys. The desktop client communicates only with the limited public licensing API and verifies server-signed entitlements using a public verification key.
- The dashboard and licensing backend must have no access to conversations, memories, Awareness data, prompts, local models, files, microphone data, or backups. Admin access is for licence operations only.
- If midSunday is later sold or transferred, provide a documented ownership-transfer process: verify the transaction, transfer the owner role securely, rotate relevant credentials/signing keys as appropriate, review administrators, and revoke the former owner's access. Do not assume a sale automatically transfers account access.
- This dashboard and its server-side controls are not implemented yet. Treat them as a licensing milestone, not as an existing feature.

## 4. Official website purchase and licence delivery

- The official website may display the licence key and recovery code on a secure checkout-success page after the backend independently verifies that payment succeeded.
- Also send the licence details to the buyer's email as a convenient backup, where a suitable email-delivery provider is available.
- Never issue a licence solely because a browser was redirected to a success URL. Verify payment through a trusted server-side provider response or signed webhook.
- Make webhook processing idempotent so retries cannot create duplicate licences or duplicate entitlements.
- Do not place licence keys, recovery codes, or other secrets in public URLs, analytics events, or browser-visible payment metadata.
- Provide a secure way to retrieve the purchase later if the buyer closes the success page or the email is delayed. Email delivery failure must not silently invalidate a verified purchase.
- Compare provider free tiers and limits before implementation. Do not promise that email sending or payment processing will be free.

## 5. Buyer email and ownership recovery

- Associate each purchased licence with a buyer-provided, verified email address for receipts, ownership records, and recovery. Support ordinary email providers and custom domains.
- Do not require Google Sign-In or a Google account. An email address is an ownership/recovery contact, not permission for Google to access midSunday.
- Do not make continued access to one email inbox the sole proof of ownership.
- Provide a separate recovery code at purchase/issuance. Store only a secure verifier/hash server-side, not the plaintext recovery code.
- If the buyer loses the licence key but still controls the verified email, allow a verified recovery flow. If the buyer loses email access but has the key, require additional purchase evidence. If both are lost, use a manual purchase-verification process.
- After ownership is verified, allow the buyer email to be updated and the key/recovery material to be reissued. Revoke the superseded key.
- Clearly explain that losing both the key/recovery material and the ability to prove purchase may make recovery impossible.

## 6. Customer activation

- Activation should be simple: the customer enters the licence key in midSunday. Do not ask them to copy or submit a Device ID manually.
- The application may generate a privacy-conscious device binding automatically and send only the minimum required activation data to the licensing service.
- The service returns a signed entitlement that the application can verify locally. Define the signing format, key rotation, entitlement fields, and replay protections during implementation.
- The entitlement should identify the licence, activation status, permitted device count, and included-update expiry without exposing unnecessary buyer data.
- Do not transmit conversations, memories, local model contents, files, microphone data, or backups during activation.

## 7. Deactivation and device transfer

- Add a clear **Deactivate this computer** action in Settings → Licence.
- After successful deactivation, the server releases that activation so the same key can be used on another computer.
- Explain that deactivation normally requires an internet connection. Provide a support-assisted recovery path for a lost, broken, or inaccessible computer.
- Apply reasonable transfer limits and human review for suspicious patterns, without trapping legitimate customers after hardware replacement or OS reinstall.

## 8. Lost, stolen, replaced, and revoked licences

- Provide a support process for reporting a stolen or compromised key.
- Verify ownership before cancelling or replacing a licence.
- Revoke the old key and issue a replacement linked to the verified owner and the remaining purchase/update entitlement.
- Keep a minimal audit trail of replacement and revocation events.
- Clarify how a revoked entitlement affects an offline computer: a device that never reconnects cannot learn about a server-side revocation until it checks again.

## 9. Offline use and verification policy — decision required

- Core app functionality and user data must remain local. Do not require continuous connectivity or a permanently running licensing server.
- Activation-only is the preferred first implementation for minimal cost and customer friction. Under this model, an already activated installation continues offline, but remote revocation or device-transfer changes cannot take effect on that device until it contacts the service again.
- A periodic verification policy with a defined offline grace period is an alternative, but must not be introduced without a clear customer-facing explanation and tested outage behaviour.
- Finalise whether activation-only or periodic verification is used before implementation and before publishing licence terms.
- Never make local conversations, memories, backups, or files inaccessible merely because the licensing service is temporarily unavailable.

## 10. Security architecture and realistic limits

- Keep private signing keys and payment-provider secrets on the server, outside the public repository and desktop package.
- Verify signed entitlements in the Rust application layer; do not rely only on frontend checks.
- Use rate limits, abuse detection, secure transport, strict input validation, and protected administrative access.
- Avoid collecting a hardware fingerprint more detailed than needed for one-active-device enforcement. Document what device information is collected and why.
- Treat client-side checks as a deterrent, not perfect DRM. A modified client can potentially bypass local enforcement; do not promise uncrackable protection.
- Do not silently lock users out of their local data during a server outage or routine service migration.

## 11. Developer, founder, and testing licences

- Provide manually created internal licences for the founder, developers, testers, and approved demonstrations.
- Keep test and production licensing environments separate, with visibly distinct test keys and records.
- Test licences must not grant hidden administrative powers or introduce a master bypass into the released application.
- Document how internal licences are created, rotated, and revoked.

## 12. Privacy and data separation

- The licensing backend may store only the minimum information needed for licence ownership and enforcement: licence identifiers or secure key verifiers, verified contact email, purchase reference/status, entitlement dates, activation binding, and necessary audit metadata.
- It must not have access to private chats, saved memories, Awareness data, prompts, local models, user files, microphone recordings, or backup contents.
- No Google Sign-In, Google Drive access, or Google account permission is required for licensing.
- Publish a plain-language privacy notice describing licensing data, device binding, retention, and support/recovery handling before sales begin.

## 13. Reliability, recovery, and provider migration

- Back up licensing records securely and test restoration before accepting real purchases.
- Keep a documented export/migration path so the service can move away from Cloudflare or another provider without invalidating legitimate customer licences.
- Design signed entitlements so already-issued licences can be validated locally during a temporary backend outage, within the final chosen verification policy.
- Monitor quota usage and service errors without collecting application content.
- Keep a manual support procedure for verified purchases if automated email or website delivery fails.

## 14. Implementation and release acceptance criteria

- Payment is verified server-side before a paid licence is issued.
- Checkout success page and email delivery do not expose secrets in URLs or analytics.
- Repeated payment webhooks cannot issue duplicate licences.
- Manual founder/test licence issuance works without payment.
- Key activation succeeds without asking the customer to provide a Device ID.
- One active computer is enforced; normal deactivation and transfer work.
- Lost-key, lost-email, recovery-code, replacement, and stolen-key support flows are tested.
- Signed entitlements validate locally and survive temporary licensing-service outages according to the published policy.
- The six-month included-update period is calculated from verified purchase time; the existing licensed version remains usable after expiry, while later updates require a valid upgrade entitlement.
- Licensing requests contain no private application content, and the application remains usable with local data intact if the licensing service is unavailable.
- Free-tier limits, payment fees, email costs, legal terms, refund rules, and support obligations are reviewed before launch.



### 2026-11-25 — First HIARM capability assessment

- Added a local, non-binding starting-mode assessment using installed RAM and logical CPU count, with conservative Lightweight, Balanced, and High capability suggestions.
- Added an independent warning for low currently available memory; missing hardware values produce an Undetermined result rather than a guessed tier.
- Displayed the rationale and limitations in Settings → System & hardware.
- Kept the assessment informational only: it does not choose or download models, alter settings, start/stop workloads, or claim benchmark-backed compatibility.
- Added Rust tests for memory/CPU thresholds, low-memory headroom, and incomplete hardware data. GPU/VRAM and real-device validation remain future work.


### 2026-11-25 — CPU instruction-set inventory

- [x] Add runtime detection for common x86/x86-64 SIMD features (SSE family, AVX, AVX2, FMA) using Rust's OS-aware feature probes.
- [x] Add AArch64 NEON detection and explicit unsupported-architecture status elsewhere.
- [x] Display detected CPU/OS capabilities in Settings → System & hardware.
- [x] Add regression coverage for serialisation and the detector's feature allow-list.
- [ ] Verify inference-backend build flags and dispatch before using these fields for runtime recommendations.

This is capability inventory only; it does not change CPU thread settings or claim that the installed AI runtime can use each detected instruction set.


### 2026-11-25 — Windows GPU adapter inventory

- [x] Enumerate Windows display adapters through DXGI 1.1 and report adapter name, vendor/device IDs, dedicated video memory, dedicated system memory, shared system memory, and software-adapter flags.
- [x] Preserve multiple adapters and label unsupported/unavailable detection explicitly; keep GPU inspection local and read-only.
- [x] Display adapter inventory in Settings → System & hardware with clear separation between dedicated VRAM capacity and shared system memory.
- [ ] Add process-specific DXGI video-memory budget/usage sampling and validate results against real Windows systems.

This is hardware inventory only. It does not prove inference-runtime acceleration, report currently free VRAM, select a model, or configure GPU offload.


### 2026-11-25 — Windows process-specific GPU memory budget snapshot

- [x] Query DXGI local and non-local memory budget/usage for the current midSunday process where `IDXGIAdapter3` is available.
- [x] Preserve independent status for each adapter and each memory segment; failed queries never hide adapter inventory.
- [x] Display process usage, OS budget, and reservation headroom as a refresh-time snapshot without reserving or changing memory.
- [ ] Compare reported values against Windows Task Manager and validate integrated/discrete multi-GPU systems on real devices.
- [ ] Add event-driven budget-change notifications only when a real runtime consumer needs them and lifecycle handling is designed.

This is not total free VRAM and does not prove that the AI inference runtime is using the adapter. No GPU memory is reserved or model offload enabled.


### 2026-11-25 — HIARM GPU query diagnostics

- [x] Label the DXGI memory-budget sample explicitly as node index 0; do not imply it covers every node on multi-node adapters.
- [x] Preserve the HRESULT independently for failed local and non-local memory-segment queries, while retaining successful results from the other segment.
- [x] Display the node index and hexadecimal query failure codes in Settings → System & hardware.
- [ ] Investigate reliable adapter-node enumeration and mapping to the selected inference runtime before using node-specific values for model placement.
- [ ] Compare live readings with Windows Task Manager on physical integrated/discrete and multi-GPU systems.

The node-zero query is diagnostic inventory only. It does not establish which adapter or node an AI runtime uses, and does not reserve GPU memory.


### 2026-11-25 — HIARM snapshot freshness

- [x] Include a collection timestamp in every hardware snapshot.
- [x] Display the actual localised last-checked time instead of a generic session label.
- [x] Keep the timestamp as in-memory snapshot metadata; do not create a hardware activity history or transmit it.
- [ ] Add explicit stale-data messaging only if future background refresh or long-lived snapshots are introduced.



### 2026-11-25 — HIARM storage headroom indicators

- [x] Calculate free-space percentage for each enumerated volume with safe handling for zero capacity and inconsistent values.
- [x] Classify volumes as Healthy, Low, Critical, or Unknown using conservative absolute and percentage thresholds.
- [x] Display used-space bars and plain-language free-space status in Settings → System & hardware.
- [x] Add Rust regression tests for threshold boundaries, zero capacity, and free-space clamping.
- [x] Identify the configured model storage volume and display its containing volume's available space and health status.
- [ ] Compare free space with a model-specific download/install/runtime estimate.
- [ ] Validate volume enumeration and threshold usefulness on real Windows, Linux, and macOS devices.

These indicators describe general volume headroom only. They do not guarantee that a model can be downloaded, installed, loaded, or run.

### 2026-11-25 — HIARM configured model storage-volume matching

- [x] Pass the configured GGUF model path into the local hardware refresh.
- [x] Resolve an existing model file and match it to the most specific enumerated volume using canonical filesystem paths.
- [x] Display the matched volume, available bytes, free percentage, and general volume health in Settings.
- [x] Report unconfigured, inaccessible, missing, and unmatched paths explicitly; do not guess a drive.
- [ ] Validate path and mount matching on physical Windows, Linux, and macOS devices and add model-specific storage-footprint estimates.


### 2026-11-25 — HIARM GGUF model metadata intelligence (Batch #113)

- [x] Add a bounded, read-only GGUF v2/v3 metadata inspector without a new third-party dependency.
- [x] Extract architecture, embedded model name, GGML file-type/known quantisation label, parameter count, context length, layer/block count, embedding length, attention-head count, tensor count, file size, and container metadata counts when present.
- [x] Expose inspection through an explicit Settings → Local model library action; run file parsing on a blocking worker.
- [x] Keep inspection local and read-only: never load tensor weights, copy or modify the model, start inference, download files, or transmit model paths/metadata.
- [x] Bound metadata entries, strings, and arrays; reject malformed, truncated, unsupported, or unreasonable structures safely; skip unknown supported metadata.
- [x] Add regression tests for representative metadata, quantisation labels, malformed headers, unsupported versions, truncation, count limits, unknown fields/arrays, and extension validation.
- [ ] Validate against a representative real-world GGUF corpus across model architectures, quantisations, and exporter versions.
- [ ] Expand architecture-specific metadata fields only from verified GGUF specifications and fixtures.
- [ ] Use measured model/runtime/context profiles to estimate RAM, VRAM, KV cache, and disk staging requirements; do not infer compatibility from metadata alone.
- [ ] Build runtime-aware compatibility checks and hardware recommendations only after measured benchmark and real-device validation.

The metadata is supplied by the GGUF file and is descriptive, not authoritative. Missing or inaccurate fields remain unavailable or are displayed as reported; this batch does not select models, alter context settings, guarantee compatibility, or perform resource management.

### 2026-11-25 — Extended GGUF architecture metadata (Batch #115)

- [x] Read selected standard GGUF architecture fields for grouped-query attention KV heads, key/value head lengths, RoPE dimensions, and expert counts.
- [x] Read standard general quantisation-version and alignment values, preserving the distinction between quantisation version and file-type quantisation label.
- [x] Display the added fields in the local model library, with absent values explicitly marked unavailable or not provided.
- [x] Extend synthetic GGUF regression fixtures and assertions for representative architecture metadata.
- [ ] Validate parser behaviour against a representative real-world GGUF corpus across multiple architectures, quantisations, and exporter versions.
- [ ] Use verified metadata plus runtime-specific measurements to build conservative context/KV-cache and model resource estimates; do not infer full model RAM/VRAM from parameter count or file size alone.

This batch extends descriptive metadata only. It does not claim runtime compatibility or predict memory use, select models, or change context/resource settings.


### 2026-11-25 — Conservative GGUF KV-cache estimate (Batch #116)

- [x] Add a user-triggered KV-cache estimate using GGUF layer count, KV-head count, key/value head lengths, and the currently configured context length.
- [x] Calculate key and value cache separately with an explicit FP16 (2-byte) assumption and checked integer arithmetic.
- [x] Report insufficient metadata rather than guessing missing dimensions; reject invalid context, zero dimensions, and arithmetic overflow.
- [x] Display the estimate and its assumptions beside the selected model's library metadata.
- [x] Add regression coverage for representative arithmetic, missing metadata, invalid context, zero dimensions, and overflow.
- [ ] Validate estimates against actual llama.cpp runtime measurements across multiple architectures, cache types, and sequence/batch settings.
- [ ] Extend the resource model to measured model-weight residency, runtime overhead, compute buffers, CPU/GPU offload, and real hardware headroom.

Batch #116 is an informational estimate only. It is not a total RAM/VRAM prediction or model-fit guarantee, does not select a model, and does not change context or runtime settings. See `docs/HARDWARE-INTELLIGENCE.md` section 24.


### 2026-11-26 — Managed llama-server process memory snapshot (Batch #117)

- [x] Expose the PID of the managed child process internally through the process supervisor without returning it to the UI.
- [x] Add a targeted sysinfo query for that one known child PID; do not enumerate or expose unrelated processes.
- [x] Add an explicit Settings action to refresh resident and virtual memory for the running inference process.
- [x] Report not-running and unavailable states without guessing; keep the measurement local, read-only, and on demand.
- [x] Document that process memory is not model-only memory, virtual memory is not physical RAM, and GPU allocations are outside this snapshot.
- [ ] Validate measurements against operating-system process monitors on real Windows, Linux, and macOS machines.
- [ ] Compare before-load, after-load, and sustained-inference samples across representative model/runtime configurations before using measurements for recommendations.

This is a process-wide diagnostic measurement only. It does not predict model fit, separate model weights from KV cache, report GPU allocations, alter runtime settings, or select/stop models.

### 2026-11-26 — Inference-generation memory boundary report (Batch #121)

- [x] Take a targeted memory sample for the managed llama-server child immediately before each local generation request.
- [x] Take a second targeted sample immediately after a successful generation completes, without enumerating unrelated processes.
- [x] Report resident and virtual memory at both boundaries and calculate signed end-minus-start deltas only when both values are available.
- [x] Label incomplete samples explicitly and keep timestamps local; do not create background polling or a persistent telemetry history.
- [x] Display the latest successful generation's boundary readings and deltas in Settings, with clear interpretation limits.
- [x] Add regression tests for positive, negative, zero, missing, and out-of-range memory deltas.
- [ ] Compare boundary readings with operating-system process monitors during real model generation on Windows, Linux, and macOS.
- [ ] Collect representative repeated measurements across models, context lengths, and workloads before using memory changes for hardware recommendations.

This is a pair of process-wide boundary readings, not peak memory or model-only allocation measurement. It does not identify weights/KV cache/compute buffers, measure GPU allocations, guarantee model fit, or change runtime settings. See docs/HARDWARE-INTELLIGENCE.md section 26.

### 2026-11-26 — Managed inference-process peak memory sampling (Batch #122)

- [x] Add a request-scoped sampler that observes only the already-managed llama-server child PID while generation is active.
- [x] Sample resident and virtual memory at a conservative 250 ms interval, stopping and joining the sampler when generation ends.
- [x] Include the before/after boundary readings when calculating maximum observed memory.
- [x] Report peak observed resident/virtual values, valid sample counts, interval sample counts, sampling interval, and explicit availability status.
- [x] Keep sampling local and temporary: no idle background monitor, process enumeration, PID exposure, persistent history, or network telemetry.
- [x] Add regression tests for peak tracking, interval counts, and missing readings.
- [ ] Compare peak readings with operating-system process monitors on real Windows, Linux, and macOS devices.
- [ ] Evaluate sampler overhead and missed short-lived spikes across short/long generations and multiple model sizes before using results for adaptive resource recommendations.

The reported peak is the maximum observed at the sample points, not a guaranteed true peak. A short spike between 250 ms samples may be missed. It remains process-wide and does not measure GPU allocations or guarantee model fit. See docs/HARDWARE-INTELLIGENCE.md section 27.


### 2026-11-26 — Model-startup peak memory sampling (Batch #124)

- [x] Sample only the known managed llama-server child while the local server is becoming ready and loading the selected model.
- [x] Capture initial, readiness-poll, and final samples; retain maximum observed resident and virtual memory with valid sample count and sampling interval.
- [x] Expose the latest successful startup report through runtime status and display it in Settings.
- [x] Keep the probe local and bounded by startup readiness: no process enumeration, PID exposure, idle monitoring, persistent telemetry history, or network transfer.
- [x] Report unavailable measurements explicitly and label the values as process-wide observed maxima rather than model-only or guaranteed peaks.
- [ ] Compare startup peaks against operating-system process monitors on real Windows, Linux, and macOS devices across representative model sizes and quantisations.
- [ ] Evaluate whether startup sampling cadence and overhead are suitable for future measured resource profiles; do not enable automatic model selection or resource changes from this report alone.

This report measures the whole managed inference process during startup. It may miss short spikes between readiness polls and excludes GPU memory. It does not guarantee model fit or runtime compatibility. See docs/HARDWARE-INTELLIGENCE.md section 28.


### 2026-11-26 — Startup duration and memory-growth context (Batch #126)

- [x] Measure elapsed time from immediately before managed process launch until the local server readiness check succeeds.
- [x] Preserve the first valid managed-process resident/virtual sample as a startup baseline.
- [x] Report signed observed peak-minus-initial resident and virtual memory deltas, with safe handling of missing values and integer-range overflow.
- [x] Display startup duration, initial footprint, observed peaks, and growth values together in Settings.
- [x] Keep all measurements local and in-memory; do not persist telemetry or use values to change runtime settings or select models.
- [x] Add regression tests for positive, negative, zero, missing, and out-of-range deltas.
- [ ] Compare timing and memory-growth values against operating-system monitors on real Windows, Linux, and macOS devices across representative model sizes and quantisations.
- [ ] Collect repeated controlled runs before treating startup duration or memory growth as a performance benchmark or using it for adaptive recommendations.

Startup duration includes process launch, server initialisation, model loading, and readiness response; it is not a pure model-load duration. Memory growth is based on the first valid sample and maximum observed sample, not a guaranteed peak or model-only allocation. See docs/HARDWARE-INTELLIGENCE.md section 29.


### 2026-11-26 — GGUF tensor storage analysis (Batch #128)

- [x] Parse GGUF tensor descriptors without reading tensor weight payloads.
- [x] Validate tensor names, dimensions, alignment, offsets, and known payload boundaries with bounded counts.
- [x] Calculate payload sizes only for explicitly supported, verified GGML block layouts.
- [x] Group tensor counts and known payload bytes by GGML type; expose partial/unknown status instead of guessing unsupported formats.
- [x] Add a user-triggered tensor storage analysis panel to the local model library.
- [x] Keep stored tensor payload size distinct from GGUF file size, runtime RAM/VRAM, KV cache, and model-fit recommendations.
- [ ] Validate the parser against a representative real-world GGUF corpus from multiple architectures and quantisations.
- [ ] Expand supported GGML types only after verifying upstream block layouts and adding fixtures for each.

The reported known payload total excludes inter-tensor alignment padding and leaves unsupported tensor types unknown. It is not a RAM/VRAM estimate or a model-fit guarantee. See docs/HARDWARE-INTELLIGENCE.md section 30.


### 2026-11-26 — GGUF tensor payload range integrity (Batch #131)

- [x] Sort tensor descriptors by their relative data offsets for payload-range validation without assuming descriptor listing order is storage order.
- [x] Reject overlapping payload ranges when both tensor layouts have known, verified sizes.
- [x] Preserve checked file-boundary arithmetic and use checked arithmetic for analysed/unknown aggregate counters.
- [x] Add regression fixtures for overlapping known ranges and valid non-overlapping ranges with descriptors listed out of storage order.
- [ ] Validate overlap and offset behaviour against a representative real-world GGUF corpus across architectures, quantisations, and exporter versions.

Unknown tensor types still have unknown payload lengths, so their ranges cannot be included in overlap checks. The validation is structural and does not read weights, calculate runtime memory, or guarantee model compatibility. See docs/HARDWARE-INTELLIGENCE.md section 31.


### 2026-11-26 — GGUF overlap checks include unknown tensor starts (Batch #132)

- [x] Compare each known tensor payload end with the next descriptor offset, regardless of whether the next tensor type has a known payload layout.
- [x] Reject a known payload that reaches into an unsupported tensor's declared start.
- [x] Keep unsupported payload sizes unknown; do not guess their lengths or claim complete overlap validation.
- [x] Add regression coverage for a known F32 payload overlapping an unsupported tensor start.
- [ ] Validate descriptor offsets and overlap behaviour against a representative real-world GGUF corpus across architectures, quantisations, and exporter versions.

See docs/HARDWARE-INTELLIGENCE.md section 32.


### 2026-11-26 — Host-memory evidence check for GGUF models (Batch #133)

- [x] Add a user-triggered, local-only report combining GGUF metadata, tensor descriptor analysis, the configured context length, and a fresh host-RAM snapshot.
- [x] Compare only the theoretical one-sequence FP16 KV-cache estimate with currently available system RAM; flag when the KV cache alone exceeds the available reading.
- [x] Keep model file size and known tensor payload bytes labelled as on-disk facts, never as required RAM.
- [x] Report missing GGUF dimensions and unavailable hardware memory as explicit unknown states.
- [x] Explain that a KV-cache estimate below available RAM is not a model-fit or runtime-compatibility guarantee.
- [x] Add regression tests for above/below available RAM, missing metadata, and unavailable hardware readings.
- [ ] Validate estimates against measured llama.cpp host/GPU allocations across supported models, cache types, and offload configurations.
- [ ] Build a full compatibility engine only after representative real-device measurements establish reliable model-weight, runtime, compute-buffer, and accelerator requirements.

The Batch #133 report is informational evidence only. It does not select models, alter context or resource settings, load weights, or claim CPU/GPU compatibility. See docs/HARDWARE-INTELLIGENCE.md section 33.


### 2026-11-26 — GGUF-reported context-length advisory (Batch #135)

- [x] Compare the configured context length with the GGUF-reported context length when available.
- [x] Distinguish within-reported, exceeds-reported, missing, and unusable context metadata states.
- [x] Preserve the theoretical KV-cache calculation when the configured context exceeds the reported value, while displaying a clear advisory.
- [x] Explain that the GGUF value is not a verified runtime maximum and that RoPE scaling/context extension may be runtime-dependent.
- [x] Include the advisory in both per-model KV-cache estimates and host-memory evidence.
- [x] Add regression tests for within, above, and missing reported context values.
- [ ] Validate reported-context interpretation against a representative GGUF corpus and supported llama.cpp runtime configurations.

This is an informational metadata comparison only. It does not reject a context, change settings, prove runtime support, or guarantee model fit. See docs/HARDWARE-INTELLIGENCE.md section 34.


### 2026-11-26 — GGUF tensor element-count cross-check (Batch #137)

- [x] Calculate each tensor's declared element count from its dimensions with checked 64-bit multiplication.
- [x] Aggregate declared tensor elements across all descriptors, including unsupported quantisation layouts whose dimensions remain readable.
- [x] Read optional `general.parameter_count` metadata during tensor analysis and compare it with the descriptor-derived element total.
- [x] Display both values and a neutral comparison status; do not conflate tensor elements with unique model parameters.
- [x] Reject zero-sized dimensions and arithmetic overflow rather than wrapping or inventing counts.
- [ ] Validate comparison behaviour against a representative real-world GGUF corpus, especially tied/shared tensors and exporter-specific parameter-count conventions.

The comparison is an advisory structural cross-check only. It does not establish model correctness, runtime compatibility, or memory requirements, and it does not read tensor weights or change model settings. See `docs/HARDWARE-INTELLIGENCE.md` section 35.


### 2026-11-26 — GGUF tensor descriptor name integrity (Batch #140)

- [x] Read each tensor descriptor name using a strict 64-byte bound rather than skipping arbitrary name bytes.
- [x] Reject empty, truncated, and invalid UTF-8 tensor names with clear parser errors.
- [x] Reject duplicate tensor names before calculating element counts or payload ranges.
- [x] Preserve exact, case-sensitive name comparison and avoid exposing tensor names in telemetry or network requests.
- [x] Add regression fixtures for empty, invalid UTF-8, duplicate, and distinct valid names.

This is a structural GGUF container check only; it does not validate architecture-specific tensor naming conventions, prove model completeness, or guarantee runtime compatibility. See docs/HARDWARE-INTELLIGENCE.md section 36.


### 2026-11-26 — GGUF metadata-key uniqueness (Batch #141)

- [x] Reject duplicate metadata keys in both the metadata inspector and tensor-storage analyser.
- [x] Apply the check to all keys, including unknown metadata fields, to avoid ambiguous parser behaviour.
- [x] Preserve support for distinct unknown keys and bounded type-aware skipping.
- [x] Add regression tests covering both inspector paths and valid distinct unknown keys.

This is a structural GGUF metadata check. It does not validate architecture-specific values or guarantee model compatibility. See docs/HARDWARE-INTELLIGENCE.md section 37.


### 2026-11-26 — GGUF metadata key and boolean encoding validation (Batch #142)

- [x] Reject empty metadata keys in both the metadata inspector and tensor-storage analyser.
- [x] Validate scalar GGUF boolean values as exactly 0 or 1.
- [x] Validate boolean-array elements using the same canonical 0/1 encoding rule.
- [x] Preserve valid scalar and array booleans and add malformed/valid regression fixtures for both inspector paths.

This is structural container validation only; it does not establish model compatibility or runtime support. See docs/HARDWARE-INTELLIGENCE.md section 38.


### 2026-11-26 — GGUF metadata array scanning efficiency and bounds (Batch #143)

- [x] Replace per-element seeks for fixed-width numeric arrays with checked aggregate byte-length calculation and a single bounded skip.
- [x] Keep the maximum array-item limit and reject multiplication overflow or truncated payloads.
- [x] Validate boolean arrays in fixed-size chunks, avoiding allocations proportional to untrusted array counts.
- [x] Preserve bounded per-string validation for string arrays and add regression coverage for valid and truncated numeric arrays in both inspection paths.

This is parser resilience and efficiency work only; it does not load model weights or establish runtime compatibility. See docs/HARDWARE-INTELLIGENCE.md section 39.


### 2026-11-26 — GGUF selected metadata value-type validation (Batch #145)

- [x] Require recognised architecture and model-name metadata to use string values.
- [x] Require recognised counts, dimensions, file-type codes, quantisation versions, and alignment fields to use non-negative integer values.
- [x] Reject 32-bit metadata values that exceed the supported range instead of silently presenting them as unavailable.
- [x] Apply strict type/range checks to alignment and parameter-count metadata in tensor-storage analysis as well as metadata inspection.
- [x] Preserve bounded skipping of unknown metadata keys and add regression coverage for wrong types and integer overflow.

This validates metadata representation only; it does not prove that metadata values are truthful or that a model is runtime-compatible. See docs/HARDWARE-INTELLIGENCE.md section 40.


### 2026-11-26 — GGUF recognised metadata ambiguity checks (Batch #146)

- [x] Map each recognised architecture-specific metadata suffix to one semantic field before parsing its value.
- [x] Reject multiple competing keys for the same recognised field instead of silently using the last value encountered.
- [x] Require recognised architecture-specific suffixes to have a non-empty namespace prefix.
- [x] Preserve unrelated vendor-specific metadata keys and bounded skipping behaviour.
- [x] Add regression coverage for competing architecture aliases and unrelated unknown suffixes.

This prevents ambiguous metadata from silently changing the displayed dimensions. It does not verify architecture truthfulness or runtime compatibility. See docs/HARDWARE-INTELLIGENCE.md section 41.


### 2026-11-26 — GGUF tensor data-offset uniqueness (Batch #147)

- [x] Reject duplicate tensor data offsets after sorting descriptors, before payload-size evaluation.
- [x] Apply the rule to known and unsupported tensor types, including mixed known/unknown pairs.
- [x] Add regression coverage proving an unsupported tensor cannot share its offset with a known tensor.
- [x] Preserve a separate regression test for genuinely overlapping, distinct known payload ranges.
- [x] Document that descriptor integrity is validated without reading model weights or guessing unsupported payload sizes.

See `docs/HARDWARE-INTELLIGENCE.md` section 42.


### 2026-11-26 — GGUF architecture metadata namespace consistency (Batch #148)

- [x] Require recognised architecture-specific metadata keys to use the namespace declared by `general.architecture`.
- [x] Make the check independent of metadata entry order, including architecture-specific fields that appear before the general architecture entry.
- [x] Reject architecture-specific recognised fields when `general.architecture` is missing.
- [x] Preserve unrelated vendor-specific metadata through the existing bounded unknown-field path.
- [x] Add regression tests for mismatched namespaces and missing architecture declarations.

This checks internal metadata consistency only; it does not prove the declared architecture is truthful or that the model is runtime-compatible. See `docs/HARDWARE-INTELLIGENCE.md` section 43.


### 2026-11-26 — Consistent GGUF tensor-count safety limit (Batch #149)

- [x] Centralise the maximum supported inspection count as `MAX_TENSORS = 1,000,000`.
- [x] Enforce the same tensor-count limit in metadata-only inspection and tensor-storage analysis.
- [x] Reject excessive header counts before metadata interpretation or descriptor allocation.
- [x] Add a regression test proving both inspection paths reject the same over-limit file.

This is a defensive parser bound, not a model-loadability guarantee. See `docs/HARDWARE-INTELLIGENCE.md` section 44.


### 2026-11-26 — GGUF tensor-descriptor allocation preflight (Batch #150)

- [x] Define the minimum byte length of a valid tensor descriptor.
- [x] Check the declared descriptor count against remaining file bytes using checked arithmetic before count-sized allocations.
- [x] Reject impossible/truncated descriptor declarations before allocating descriptor vectors or tensor-name sets.
- [x] Add a regression test using a tiny file with an impossible declared tensor count.

This is an allocation-safety preflight; detailed descriptor and payload validation remains in place. See `docs/HARDWARE-INTELLIGENCE.md` section 45.


### 2026-11-26 — Aggregate GGUF metadata-key memory budget (Batch #151)

- [x] Add a shared 8 MiB aggregate budget for metadata-key bytes retained during inspection.
- [x] Enforce the budget in both metadata-only inspection and tensor-storage analysis.
- [x] Replace entry-count-based HashSet preallocation with incremental growth under the byte budget.
- [x] Use checked accounting and reject over-budget metadata before retaining additional keys.
- [x] Add regression coverage proving both inspection paths reject an over-budget file.

This bounds retained key text; it is not a complete cap on all metadata bytes or the GGUF file size. See `docs/HARDWARE-INTELLIGENCE.md` section 46.


## 2026-11-26 — Batch #152

- Corrected the GGUF aggregate metadata-key memory regression fixture: each generated key now remains within the existing 1 MiB individual string limit, while nine distinct keys collectively exceed the 8 MiB aggregate budget. This makes the test exercise the intended aggregate guard in both inspection paths. Production safety limits and parser behaviour are unchanged.


### 2026-11-26 — GGUF tensor-descriptor collection memory bounds (Batch #153)

- [x] Replace per-tensor heap-allocated dimension vectors with a fixed-size four-dimension inline array.
- [x] Remove tensor-count-based preallocation for descriptor and tensor-name collections.
- [x] Add checked aggregate accounting with an 8 MiB retained tensor-name text budget.
- [x] Reject over-budget tensor-name sets before retaining the next name.
- [x] Add regression coverage for aggregate tensor-name storage exhaustion.

These are parser-owned collection bounds, not a total process-memory guarantee; the existing one-million descriptor cap and file-size preflight remain in force. See `docs/HARDWARE-INTELLIGENCE.md` section 48.


### 2026-11-26 — Aggregate GGUF metadata-section work budget (Batch #154)

- [x] Add a shared 64 MiB cap for the encoded metadata section in both GGUF inspection paths.
- [x] Measure consumed metadata bytes with checked file-position accounting after each entry, including skipped unknown values and arrays.
- [x] Preserve existing per-string, array-item, metadata-entry, and aggregate metadata-key limits.
- [x] Add a sparse-file regression test proving both inspectors reject an over-budget metadata section without allocating a matching in-memory fixture.

This limits parser work across the complete metadata section; it is not a maximum GGUF file-size limit. See docs/HARDWARE-INTELLIGENCE.md section 49.


### 2026-11-26 — GGUF tensor data-offset file-boundary validation (Batch #156)

- [x] Read tensor-analysis file length from the opened file handle used for parsing.
- [x] Require every tensor data offset to resolve strictly inside the file, rejecting starts at EOF as well as beyond EOF.
- [x] Apply the boundary check to unsupported tensor types whose payload sizes remain unknown.
- [x] Add regression coverage for at-EOF, beyond-EOF, and valid in-file unsupported tensor starts.

This validates data-start locations without guessing unsupported payload sizes or reading tensor weights. See docs/HARDWARE-INTELLIGENCE.md section 50.


### 2026-11-26 — GGUF tensor-descriptor collection memory budget (Batch #157)

- [x] Add a conservative per-descriptor bookkeeping estimate for retained descriptor records and duplicate-name indexing.
- [x] Enforce a checked 64 MiB aggregate descriptor-collection budget before allocating descriptor/name collections.
- [x] Keep the independent 8 MiB tensor-name text budget and one-million tensor-count ceiling.
- [x] Add regression coverage for over-budget rejection before allocation and the exact in-budget boundary.

This bounds parser-side retained collection memory; it is not a GGUF file-size or model-runtime-memory limit. See docs/HARDWARE-INTELLIGENCE.md section 51.


### 2026-11-26 — GGUF metadata string file-boundary preflight (Batch #158)

- [x] Check each declared GGUF string length against the remaining bytes in the opened file before allocating its buffer.
- [x] Apply the shared preflight to metadata keys, selected and unknown string values, string arrays, and tensor names.
- [x] Read metadata-only inspector file size from the same opened handle used for parsing.
- [x] Add regression coverage for a truncated string declaration that must fail before buffer allocation.

This reduces avoidable allocations for malformed/truncated input and ties reported file size to the parsed handle; concurrent external file mutation remains outside this guarantee. See `docs/HARDWARE-INTELLIGENCE.md` section 52.


### 2026-11-26 — GGUF string-array aggregate work preflight (Batch #159)

- [x] Pass the metadata-section start position into unknown-value array skipping.
- [x] Enforce the aggregate 64 MiB metadata-section budget after each string in a string array.
- [x] Preserve the per-string cap, array-item cap, boolean validation, and efficient fixed-width array skipping.
- [x] Add sparse-file regression coverage proving a single oversized string-array entry is stopped mid-entry.

This closes a per-entry accounting gap for string arrays; it does not change tensor parsing or load model weights. See docs/HARDWARE-INTELLIGENCE.md section 53.


### 2026-11-26 — GGUF string-array budget fixture correction (Batch #160)

- [x] Correct the sparse-file regression fixture to include the complete array header, string-length field, and declared string payload.
- [x] Keep the production 64 MiB mid-entry enforcement unchanged; this batch corrects test-fixture sizing only.
- [x] Re-run the shared Rust test suite on Windows, Linux, and macOS.

The previous fixture was eight bytes too short and therefore triggered the correct truncated-string guard before reaching the aggregate metadata-section guard. See docs/HARDWARE-INTELLIGENCE.md section 53.


### 2026-11-26 — GGUF string-array fixture read-handle correction (Batch #161)

- [x] Reopen the sparse regression fixture read-only after writing it, because `File::create` supplies a write-only handle.
- [x] Keep the corrected encoded array size and production metadata-section enforcement unchanged.
- [x] Re-run the Rust core tests on Windows, Linux, and macOS.

The previous fixture correction fixed the encoded byte count but left the test reading through a write-only file handle. See docs/HARDWARE-INTELLIGENCE.md section 53.


### 2026-11-26 — GGUF string-array section-budget allocation preflight (Batch #162)

- [x] Check each string-array payload length against the remaining 64 MiB metadata-section budget before allocating its buffer.
- [x] Preserve the existing per-string cap and same-handle file-boundary preflight.
- [x] Add regression coverage proving an over-budget payload is rejected before the parser reads it.

This prevents a single bounded string allocation from temporarily overshooting the aggregate metadata-section limit. See docs/HARDWARE-INTELLIGENCE.md section 54.


### 2026-11-26 — GGUF metadata-key aggregate allocation preflight (Batch #163)

- [x] Compare each declared metadata-key length with the remaining aggregate 8 MiB key budget before allocation or payload reads.
- [x] Apply the preflight consistently in both metadata inspection paths.
- [x] Add regression coverage proving an over-budget key payload is not consumed.

See docs/HARDWARE-INTELLIGENCE.md section 55.


### 2026-11-26 — GGUF metadata string section-budget preflight (Batch #165)

- [x] Apply the aggregate 64 MiB metadata-section boundary to metadata-key payloads before allocation or reading.
- [x] Apply the same preflight to scalar string values, including selected fields and unknown metadata strings.
- [x] Preserve the separate 8 MiB aggregate metadata-key budget, per-string cap, and opened-file truncation check.
- [x] Add regression tests proving over-budget metadata-key and scalar-string payloads are rejected while their payload bytes remain unread.

This closes the remaining single-string allocation gap in the metadata-section work budget. It does not change tensor parsing, load model weights, or transmit data. See docs/HARDWARE-INTELLIGENCE.md section 56.


### 2026-11-26 — GGUF array-payload section-budget preflight (Batch #166)

- [x] Check fixed-width numeric array payload lengths against the remaining metadata-section budget before seeking.
- [x] Check boolean-array payload lengths against the same budget before chunked reads.
- [x] Preserve checked array-size arithmetic, array-item caps, boolean validation, and file-boundary checks.
- [x] Add regression tests proving over-budget numeric and boolean array payloads remain untouched.

This prevents array parsing from crossing the 64 MiB metadata boundary before the normal end-of-entry check. See docs/HARDWARE-INTELLIGENCE.md section 57.


### 2026-11-26 — GGUF string-length-prefix section-boundary preflight (Batch #167)

- [x] Check that a complete 8-byte GGUF string-length prefix fits inside the remaining 64 MiB metadata-section budget before reading it.
- [x] Apply the guard through the shared reader used by metadata keys, scalar strings, and unknown string-array elements.
- [x] Add regression tests proving metadata-key and scalar-string length prefixes remain unread when they cross the section boundary.
- [x] Preserve existing string-payload, aggregate-key, per-string, and opened-file preflight checks.

This closes the final-seven-byte boundary gap for GGUF string-length prefixes without changing ordinary metadata parsing or tensor handling. See docs/HARDWARE-INTELLIGENCE.md section 58.


### 2026-11-26 — GGUF string-array boundary regression fixture correction (Batch #167 follow-up)

- [x] Update the existing mid-entry string-array test to assert that an out-of-section 8-byte length prefix remains unread.
- [x] Keep the Batch #167 shared-reader preflight unchanged; this follow-up corrects the older test's cursor expectation only.

See docs/HARDWARE-INTELLIGENCE.md section 59.


### 2026-11-26 — GGUF metadata field and scalar section-boundary preflight (Batch #169)

- [x] Preflight the four-byte metadata value-type tag before reading it in both metadata inspection paths.
- [x] Preflight fixed-width numeric and boolean scalar payloads against the remaining 64 MiB metadata-section budget.
- [x] Preflight the complete 12-byte array element-type/count header before consuming either field.
- [x] Add sparse-file regression coverage proving boundary-crossing type tags and scalar payloads remain unread.

This extends the aggregate metadata-section boundary to the remaining fixed-size metadata headers and scalar values. Existing string and array payload protections remain in place. See docs/HARDWARE-INTELLIGENCE.md section 60.


### 2026-11-26 — GGUF metadata boundary regression fixture cursor correction (Batch #169 follow-up)

- [x] Seek to the intended metadata boundary after reopening each sparse regression file.
- [x] Preserve the Batch #169 parser checks; correct fixture cursor setup only.
- [x] Re-run the complete cross-platform Rust test workflow.

See docs/HARDWARE-INTELLIGENCE.md section 61.


### 2026-11-26 — GGUF alignment validation parity (Batch #171)

- [x] Share one tensor-alignment validator between metadata inspection and tensor-storage analysis.
- [x] Reject declared alignment values that are zero, non-power-of-two, or greater than 4096 bytes in both paths.
- [x] Preserve unspecified metadata alignment and the tensor analyser's existing 32-byte default.
- [x] Add cross-inspector regression coverage for valid values 1, 32, and 4096 and invalid values 0, 3, and 8192.

This prevents the metadata-only inspector from presenting a malformed declared alignment as usable when tensor analysis would reject it. See docs/HARDWARE-INTELLIGENCE.md section 62.


### 2026-11-26 — GGUF architecture metadata semantic validation (Batch #172)

- [x] Reject blank `general.architecture` identifiers.
- [x] Require positive values for recognised architecture dimensions and counts when present.
- [x] Ensure attention key/value heads do not exceed total attention heads.
- [x] Ensure expert-used count does not exceed total expert count.
- [x] Add regression tests for zero-valued fields, valid relationships, invalid relationships, and blank architecture identifiers.

These checks reject internally contradictory model metadata before HIARM uses it for hardware and context recommendations. Optional fields remain optional. See docs/HARDWARE-INTELLIGENCE.md section 63.


### 2026-11-26 — GGUF architecture semantic regression fixture correction (Batch #173)

- [x] Include `general.architecture = "llama"` in the fixture that exercises `llama.*` metadata keys.
- [x] Preserve strict architecture namespace validation and all positive-dimension/count relationship assertions.
- [x] Keep production parser behaviour unchanged; correct the incomplete synthetic fixture only.

See docs/HARDWARE-INTELLIGENCE.md section 64.


### 2026-11-26 — HIARM pressure-aware starting profiles (Batch #174)

- [x] Keep the installed-RAM tier and CPU-topology assessment as the baseline.
- [x] Clamp available-memory readings to installed RAM before evaluating headroom.
- [x] Reduce the suggested profile by one level when current available RAM falls below the conservative headroom threshold.
- [x] Preserve Lightweight as the safest profile when the machine is already constrained.
- [x] Add regression tests for Balanced-to-Lightweight and High-capacity-to-Balanced downgrades, healthy headroom, and inconsistent memory readings.
- [x] Keep the assessment advisory only; it does not change runtime settings or claim model compatibility.

See docs/HARDWARE-INTELLIGENCE.md section 65.


### 2026-11-26 — GPU inventory assessment (Batch #175)

- [x] Add a derived GPU inventory assessment to the serializable hardware snapshot.
- [x] Distinguish unsupported, unavailable, no-adapter, software-only, and detected hardware states.
- [x] Exclude software renderers from physical-adapter memory summaries.
- [x] Report the largest dedicated-memory figure and largest OS local-segment budget without pooling memory across adapters.
- [x] Keep GPU inventory separate from claims about inference backend, compute capability, model fit, or performance.
- [x] Add cross-platform tests for mixed adapters, software-only inventory, missing memory budgets, and unavailable states.

See docs/HARDWARE-INTELLIGENCE.md section 66.


### 2026-11-26 — GPU memory reservation-headroom assessment (Batch #176)

- [x] Derive per-physical-adapter reservation headroom from the current process's DXGI local-segment budget.
- [x] Classify reported headroom as critical, constrained, or at least 1 GiB and 20%, without treating it as free VRAM.
- [x] Report the lowest per-adapter reservation headroom and its percentage without pooling values across GPUs.
- [x] Exclude software adapters and skip missing or zero-sized local budgets.
- [x] Preserve partial GPU adapter-enumeration status rather than reporting a complete inventory.
- [x] Display the summary and limitations in Settings → System & hardware.
- [x] Keep the assessment advisory; it does not affect model selection, runtime settings, or capability profiles.
- [x] Add regression coverage for thresholds, mixed adapters, missing budgets, and unsupported/unavailable states.

See docs/HARDWARE-INTELLIGENCE.md section 67.


### 2026-11-26 — GPU context in GGUF model memory evidence (Batch #177)

- [x] Attach a fresh GPU inventory summary to each model-memory evidence report.
- [x] Include physical adapter count, usable local-budget coverage, per-adapter headroom bands, and lowest reported headroom.
- [x] Keep GPU context separate from host-RAM and KV-cache calculations.
- [x] Preserve unsupported/unavailable GPU states without inventing values.
- [x] Show GPU context in the model library's memory-evidence panel.
- [x] Add regression coverage proving GPU headroom does not change the host-RAM verdict.
- [x] Explicitly avoid claims about free VRAM, model fit, or inference-backend offload support.

See docs/HARDWARE-INTELLIGENCE.md section 68.

## Planned feature — Live System Monitor (HIARM companion)

**Status:** Approved for implementation after Batch #177. This is a planned live-observation feature; it is not yet implemented. Keep it distinct from the existing on-demand hardware inventory and model-memory evidence panels.

**Goal:** Give users a clean, understandable, continuously refreshed view of how their computer is performing, similar to a lightweight system-monitor dashboard, while keeping measurements local and honest about platform/driver limitations.

### User experience

- [ ] Add a dedicated **System Monitor** view reachable from Settings → System & hardware (or its own clearly labelled navigation entry if the UX design supports it better).
- [ ] Present clear summary cards for CPU, RAM, GPU, storage, network, and battery (battery only where applicable), with current values and readable units.
- [ ] Show live history graphs/sparklines for supported metrics, with sensible time windows and no distracting visual noise.
- [ ] Show total system resource usage and midSunday's own process usage as separate measurements; never confuse the two.
- [ ] RAM: show total, used, available, and percentage, with definitions consistent across operating systems.
- [ ] CPU: show overall utilisation and, where reliable, per-core utilisation; explain that readings are sampled over an interval.
- [ ] GPU: show per-physical-adapter utilisation and memory usage/budget where reliable APIs expose them; show temperature, engine breakdown, and vendor details only when supported.
- [x] Storage: show per-volume capacity, used/free space, and system-wide read/write activity rates with generic volume labels; keep mount paths and device identifiers out of the live monitor.
- [x] Network: show aggregate system-wide upload/download throughput without collecting interface names; clearly label scope and unavailable/warming-up states.
- [x] Battery: show aggregate charge percentage and charging/discharging state where reported; do not invent remaining-time estimates.
- [ ] Provide clear unavailable/unsupported/permission-limited states instead of fabricated, stale, or misleading zero values.
- [ ] Keep the layout responsive, accessible, keyboard-friendly, and readable at different window sizes and display scales.

### Measurement and architecture

- [ ] Implement a Rust-side, cross-platform metrics provider with a stable serializable snapshot schema and explicit per-metric availability/source metadata.
- [ ] Use appropriate native operating-system interfaces: Windows system/performance and graphics APIs; Linux procfs, sysfs, and supported graphics interfaces; macOS system-statistics and supported graphics interfaces.
- [ ] Treat GPU monitoring as capability-dependent: adapters, vendors, drivers, and OS versions expose different metrics. Do not assume a single portable GPU utilisation/temperature API exists.
- [ ] Sample at a conservative interval (initial target around 1–2 seconds, subject to profiling); avoid expensive polling and suspend or reduce sampling when the monitor is not visible.
- [ ] Keep collection asynchronous and bounded so monitoring cannot freeze the UI or interfere with local model inference.
- [ ] Calculate rate-based metrics from timestamped counter deltas, handle counter resets/overflow, and identify first-sample or unavailable states correctly.
- [ ] Keep system-wide metrics, per-process metrics, and GPU adapter metrics clearly separated; do not infer GPU model-loading or inference support from utilisation readings.
- [ ] Make monitoring read-only. It must not kill processes, change power plans, alter system settings, close applications, or automatically change model/runtime configuration.

### Privacy, performance, and validation

- [ ] Keep monitoring local by default; do not transmit hardware metrics or usage history to a server.
- [ ] Do not enumerate or expose other applications' process names/details unless a separate, explicitly approved feature requires it.
- [ ] Bound in-memory graph history and avoid persistent collection by default; any future export must be user-initiated and clearly explained.
- [ ] Add Rust unit tests for metric calculations, counter deltas, missing values, invalid readings, and platform-independent snapshot handling.
- [ ] Add frontend tests for unavailable states, unit formatting, graph history bounds, and separation of system versus midSunday process readings.
- [ ] Build and test on Windows, Linux, and macOS; validate real readings on physical machines where possible because hosted CI cannot prove hardware sensor support or accuracy.
- [ ] Document per-platform limitations and distinguish measured values from estimates or OS-reported budgets.

**Relationship to HIARM:** The System Monitor observes current resource usage. HIARM may later consume selected, validated measurements to improve advisory workload/model recommendations, but monitoring and adaptation remain separate. No automatic system changes are permitted without a separately designed, user-approved control.


### 2026-11-26 — Live System Monitor foundation (Batch #178)

- [x] Add a local Rust sampler for CPU utilisation, per-logical-processor utilisation, system RAM, and midSunday's own resident/virtual memory.
- [x] Keep the sampler stateful so CPU percentages are calculated from successive OS samples; identify the initial baseline as warming up.
- [x] Restrict process refreshes to the current midSunday process; do not enumerate unrelated applications.
- [x] Add an opt-in Settings → System & hardware live panel with a 1.5-second polling target, bounded recent CPU/RAM history, and an explicit stop control.
- [x] Pause sampling when the user leaves Settings and clear the live session when monitoring is stopped.
- [x] Keep GPU live utilisation explicitly marked as not yet implemented; network throughput, battery telemetry, and live system-wide disk activity are now implemented in the opt-in monitor.
- [ ] Validate real metric accuracy on physical Windows, Linux, and macOS devices; hosted CI validates builds/tests, not sensor accuracy.

This is the first vertical slice of the roadmap feature, not the completed System Monitor. See the Live System Monitor section in ROADMAP.md.


### 2026-11-26 — Network and process I/O monitoring (Batch #180)

- [x] Add aggregate system-wide upload/download rates from network byte-counter deltas, without collecting or displaying interface names.
- [x] Add explicit network warm-up/unavailable states and guard against counter resets and zero-duration samples.
- [x] Add midSunday-only disk read/write rates using the current process's I/O counters; do not enumerate or expose other processes.
- [x] Extend the bounded live history with download/upload activity.
- [x] Add regression tests for rate calculations, counter resets, serialization, and absence of interface-name fields.
- [x] Add system-wide disk read/write activity from operating-system disk counters, separately from midSunday process I/O.
- [ ] Add live GPU utilisation/memory using platform-aware collectors and explicit unsupported states.
- [ ] Validate network and process I/O accuracy on physical Windows, Linux, and macOS devices.


### 2026-11-27 — Battery telemetry (Batch #181)

- [x] Add cross-platform battery detection through the maintained starship-battery library (Windows, Linux, and macOS support).
- [x] Report energy-weighted aggregate charge across detected batteries and a combined charging/discharging/full/empty/paused state.
- [x] Preserve no-battery, partial, unavailable, unknown, and mixed-state outcomes without fabricating values.
- [x] Keep battery vendor, model, serial number, and other device identifiers out of the snapshot.
- [x] Display battery charge and state in the opt-in live monitor; retain explicit local-only sampling and bounded history.
- [x] Add regression tests for mixed battery states, valid charge bounds, and snapshot serialization.
- [ ] Validate battery readings on physical laptops across Windows, Linux, and macOS; desktop CI cannot prove battery hardware availability or accuracy.


### 2026-11-27 — System-wide disk activity (Batch #182)

- [x] Add OS-reported disk read/write throughput across detected storage devices using sysinfo disk I/O counters.
- [x] Keep system-wide disk activity separate from midSunday process-only disk I/O.
- [x] Sum per-device deltas without exposing mount paths, volume labels, device names, or serial identifiers.
- [x] Add explicit first-sample warm-up and no-disk states; keep idle zero-throughput distinct from unavailable data.
- [x] Extend bounded recent-activity history with system-wide disk read/write samples.
- [x] Add regression tests for elapsed-time handling, idle I/O, rate conversion, and snapshot serialization.
- [ ] Validate counter accuracy on physical Windows, Linux, and macOS devices; OS caching, virtual volumes, RAID, and driver reporting can affect readings.


### 2026-11-27 — Live GPU telemetry foundation (Batch #183)

- [x] Add a stable live GPU snapshot with explicit overall and per-adapter status, utilisation, VRAM allocation, source, and limitations fields.
- [x] Add a bounded, read-only Linux AMDGPU DRM sysfs collector for driver-reported GPU busy percentage and VRAM used/total bytes.
- [x] Keep adapter labels generic; do not expose GPU names, PCI identifiers, or serial/device identifiers in live monitoring.
- [x] Reject malformed/out-of-range utilisation and zero-capacity memory readings; clamp used VRAM to the reported total.
- [x] Display live GPU utilisation and allocated VRAM as distinct values in the System Monitor.
- [x] Preserve explicit unsupported-platform, unsupported-driver, no-adapter, partial, and unavailable states rather than presenting zero as a fabricated reading.
- [x] Add a Windows PDH GPU Engine / dedicated Adapter Memory collector with generic per-adapter labels, explicit unsupported states, and DXGI capacity context where available.
- [ ] Add and validate macOS GPU telemetry using supported public or carefully reviewed platform interfaces.
- [ ] Add Linux Intel and NVIDIA collectors with driver-specific semantics and tests.
- [ ] Validate live readings on physical hardware; hosted CI cannot validate sensor accuracy.

This is the first GPU telemetry slice, not universal GPU support. The initial live collector reads documented AMDGPU driver counters on Linux. Windows and macOS remain explicitly unsupported in this batch; the existing Windows DXGI inventory and process-scoped memory-budget snapshot are separate from system-wide live utilisation. See docs/HARDWARE-INTELLIGENCE.md section 72.


### 2026-11-27 — Windows live GPU telemetry (Batch #185)

- [x] Add a local PDH collector for Windows GPU Engine utilisation and dedicated adapter-memory allocation counters.
- [x] Take two samples for rate-style GPU Engine counters and select the peak individual engine per adapter rather than summing concurrent engines.
- [x] Group PDH instances by adapter LUID internally and expose only generic GPU labels; do not return adapter names, LUIDs, PIDs, or engine instance names.
- [x] Pair dedicated-memory allocation with DXGI dedicated-memory capacity only where a matching capacity is available; never label shared memory as VRAM.
- [x] Preserve explicit unavailable, unsupported-driver, no-adapter, and partial states; show dedicated-memory bytes even when total capacity is unavailable.
- [x] Add regression tests for peak-engine selection and malformed/out-of-range utilisation values.
- [ ] Validate PDH counter presence, attribution, and accuracy on physical Windows 10 and Windows 11 systems with different GPU vendors and driver versions.
- [ ] Add and validate macOS GPU telemetry and Linux Intel/NVIDIA collectors.

Windows readings are driver/build-dependent. The displayed percentage is the busiest individual engine, not a universal whole-GPU utilisation value. See docs/HARDWARE-INTELLIGENCE.md section 73.


### 2026-11-27 — Live storage capacity monitoring (Batch #188)

- [x] Add per-volume total, used, and available capacity to the opt-in live System Monitor.
- [x] Use generic labels such as Volume 1; do not expose mount paths, volume labels, filesystem names, device names, or serial identifiers in live metrics.
- [x] Reuse the existing conservative free-space thresholds; represent zero-capacity readings as unknown rather than a fabricated percentage.
- [x] Keep per-volume capacity separate from aggregate system-wide disk read/write throughput and midSunday process-only disk I/O.
- [x] Add serialization and boundary regression coverage for the storage snapshot.
- [ ] Validate reported capacity and volume enumeration on physical Windows, Linux, and macOS devices; virtual volumes, network mounts, permissions, and filesystem semantics may differ.

See docs/HARDWARE-INTELLIGENCE.md section 74.


### 2026-11-27 — GPU monitor clarity and per-adapter history (Batch #189)

- [x] Show dedicated-memory allocation as a separate visual meter only when both used and total capacity are available.
- [x] Keep used-byte readings visible when total dedicated-memory capacity is unavailable; do not invent a percentage.
- [x] Add accessible, labelled meter semantics to supported GPU utilisation and dedicated-memory readings.
- [x] Record bounded recent utilisation history independently for each generic GPU label; preserve missing samples as gaps instead of treating them as zero.
- [x] Keep adapter labels generic and avoid exposing hardware identifiers.
- [ ] Validate live GPU utilisation and memory readings against physical devices and driver tools on supported platforms; history inherits each collector's platform-specific measurement semantics.

See docs/HARDWARE-INTELLIGENCE.md section 75.


### 2026-11-27 — Per-core CPU dashboard and truthful history gaps (Batch #190)

- [x] Display current utilisation for each logical processor in a responsive, individually labelled grid.
- [x] Expose overall CPU, per-core CPU, system RAM, and aggregate battery meters with accessible labels and bounded values.
- [x] Preserve missing CPU, RAM, network, and system-disk samples as visible history gaps rather than converting unavailable readings into zero activity.
- [x] Keep the 36-sample in-memory history bounded and local; retain the existing 1.5-second sampling cadence and pause behavior.
- [x] Keep per-core readings separate from overall CPU utilisation and avoid exposing process or hardware identifiers.
- [ ] Validate per-core reporting and UI behavior on physical Windows, Linux, and macOS systems with different CPU topologies and power states.

See docs/HARDWARE-INTELLIGENCE.md section 76.


### 2026-11-27 — Per-processor CPU activity history (Batch #191)

- [x] Extend the bounded, in-memory monitor history with per-logical-processor CPU samples.
- [x] Display separate compact history rows for each reported logical processor, aligned to the shared 36-sample timeline.
- [x] Preserve unavailable or missing per-processor readings as visible gaps; retain genuine zero utilisation as a valid idle sample.
- [x] Keep processor labels generic (C1, C2, etc.), avoid hardware identifiers, and retain opt-in/local-only sampling.
- [ ] Validate history alignment, processor hot-plug/topology changes, and display scaling on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 77.


### 2026-11-27 — CPU history topology-change handling (Batch #192)

- [x] Record the logical-processor count with each bounded CPU history sample.
- [x] Render a visible gap for historical per-processor samples captured under a different logical-processor count, rather than mapping old ordinals onto a changed topology.
- [x] Preserve real zero readings and missing-value semantics.
- [x] Keep labels ordinal and generic; do not imply stable physical-core identity.
- [ ] Validate CPU topology changes and hot-plug behavior on physical devices; the OS-provided logical-processor ordering is not a persistent hardware identity.

See docs/HARDWARE-INTELLIGENCE.md section 78.


### 2026-11-27 — System Monitor history controls and sampling integrity (Batch #193)

- [x] Timestamp each in-memory history point using the operating-system snapshot's capture time.
- [x] Show the actual elapsed span represented by the retained history instead of assuming every poll completed exactly on schedule.
- [x] Prevent overlapping live-metrics requests when a platform collector takes longer than the nominal 1.5-second polling interval.
- [x] Add a user-controlled Clear history action that clears only the temporary chart history; it does not stop monitoring or alter current metric cards.
- [x] Keep the history bounded to 36 points and local to the active app session; do not persist or transmit samples.
- [ ] Validate timing, slow collector behavior, and history controls on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 79.


### 2026-11-27 — System Monitor measurement availability panel (Batch #194)

- [x] Add a concise per-source availability overview for CPU, system RAM, network, midSunday process memory and disk I/O, system-wide disk I/O, storage capacity, GPU telemetry, and battery.
- [x] Translate collector status codes into clear user-facing states while preserving distinctions between available, partial, warming-up, unavailable, and unsupported measurements.
- [x] Show only aggregate counts and generic labels; do not expose network interface names, mount paths, GPU vendor/device identifiers, or battery identifiers.
- [x] Explain that warming-up and unavailable readings are not zero activity.
- [x] Keep the overview tied to the live snapshot and update it with the existing opt-in monitor polling.
- [ ] Validate status presentation for no-battery desktops, unsupported GPU drivers, permission-limited systems, and devices with multiple adapters/volumes.

See docs/HARDWARE-INTELLIGENCE.md section 80.


### 2026-11-27 — Linux Intel GPU telemetry (Batch #197)

- [x] Add Intel DRM GT engine-busy sampling when the kernel exposes cumulative per-engine busy nanosecond counters.
- [x] Calculate utilisation from two bounded local samples and report the busiest individual engine per adapter rather than summing concurrent engines.
- [x] Keep generic adapter labels and avoid returning PCI IDs, engine names, or other hardware identifiers.
- [x] Reuse optional driver-published dedicated-memory counters only when both used and nonzero total capacity are available.
- [x] Add regression tests for idle readings, valid rates, counter resets, out-of-range deltas, and zero elapsed time.
- [ ] Validate Intel integrated and discrete GPU counters across physical Linux devices, kernel versions, and driver generations.
- [ ] Add a separately validated NVIDIA collector; NVIDIA remains explicitly unsupported in this batch.

See docs/HARDWARE-INTELLIGENCE.md section 81.


### 2026-11-27 — System Monitor GPU memory history (Batch #200)

- [x] Add a separate bounded history row for per-adapter dedicated-GPU-memory allocation, using only driver readings with both used and non-zero total capacity.
- [x] Keep GPU memory allocation history separate from GPU compute/utilisation history; missing values remain visible gaps, never fabricated zeroes.
- [x] Reuse the existing 36-sample, timestamped, in-memory history and existing opt-in polling cycle; no extra sampling or persistence.
- [x] Label Linux Intel engine readings as the busiest sampled engine, Windows PDH readings as the busiest/peak engine, and AMDGPU's driver value as GPU busy.
- [ ] Validate adapter reordering/replacement and memory reporting on physical Windows, Linux, and macOS devices. macOS live GPU telemetry is still unsupported.


### 2026-11-27 — macOS Metal resource-allocation telemetry (Batch #203)

- [x] Add a macOS-only Metal collector using Apple's current allocated resource size and recommended working-set threshold.
- [x] Show Metal allocation separately from dedicated VRAM, with explicit labels and a distinct working-set history row.
- [x] Preserve actual allocation bytes if they exceed the recommended threshold; cap only the visual ratio.
- [x] Keep GPU utilisation unavailable on macOS; do not infer whole-system activity from resource allocation.
- [x] Avoid GPU workloads, extra polling, device identifiers, persistence, and network transfer.
- [ ] Validate readings on physical Apple silicon and Intel Macs, including multi-GPU configurations and OS versions.

See docs/HARDWARE-INTELLIGENCE.md section 83.


### 2026-11-27 — Linux NVIDIA NVML live GPU telemetry (Batch #204)

- [x] Add an optional Linux-only NVML wrapper that dynamically loads the NVIDIA driver-provided library at runtime; do not bundle NVML, install drivers, invoke nvidia-smi, or require CUDA Toolkit.
- [x] Cache NVML initialisation once per process and bound enumeration to 16 devices.
- [x] Read device-wide NVIDIA GPU utilisation and framebuffer used/total memory where supported.
- [x] Keep generic labels and avoid GPU names, UUIDs, PCI IDs, serials, and process lists.
- [x] Preserve unsupported, unavailable, partial, and out-of-range states without fabricating zero readings.
- [x] Reuse existing opt-in polling and bounded local history.
- [ ] Validate telemetry on physical NVIDIA GPUs across driver branches, GPU generations, hybrid systems, and permission configurations.

See docs/HARDWARE-INTELLIGENCE.md section 84.


### 2026-11-27 — Source-aware GPU System Monitor presentation (Batch #205)

- [x] Distinguish NVIDIA device-wide utilisation, AMDGPU driver GPU-busy percentage, Intel busiest-engine utilisation, and Windows peak-engine utilisation in card labels.
- [x] Label NVIDIA memory as framebuffer allocation and use a distinct FB MEM history row.
- [x] Update accessible history descriptions to name source-specific metrics.
- [x] Preserve opt-in polling, missing-sample gaps, generic labels, and bounded in-memory history without adding hardware reads or telemetry.

See docs/HARDWARE-INTELLIGENCE.md section 85.


### 2026-11-27 — Time-aware System Monitor history (Batch #206)

- [x] Add oldest, midpoint, and newest local-time anchors to the shared Recent activity timeline using existing sample timestamps.
- [x] Include the capture time and measured value/state in individual history-bar hover descriptions.
- [x] Add accessible descriptions to CPU, RAM, network, and system-wide disk history rows.
- [x] Explain that network and disk throughput bar heights are relative to each row's recent peak, not a shared absolute scale.
- [x] Preserve the existing 36-point bound, timestamped samples, polling cadence, missing-value gaps, opt-in behavior, and in-memory-only retention.
- [ ] Validate timestamp readability and history layout at narrow and wide window sizes on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 86.


### 2026-11-27 — Numeric System Monitor history summary (Batch #207)

- [x] Add a compact accessible table showing latest, average, peak, and valid-sample count for CPU and RAM.
- [x] Include aggregate network download/upload and system-wide disk read/write history.
- [x] Include per-adapter GPU utilisation and memory history with source-aware framebuffer/Metal labels.
- [x] Keep unavailable newest values explicit and exclude missing/non-finite readings from averages and peaks.
- [x] Derive all statistics from the existing bounded in-memory history; add no polling, hardware reads, persistence, identifiers, or network activity.
- [ ] Validate table readability, horizontal scrolling, and values on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 87.


### 2026-11-27 — System Monitor CSV export (Batch #208)

- Added an explicit local Export CSV action for the existing bounded Recent activity history.
- Export covers capture timestamps, total and per-logical-processor CPU, system RAM, aggregate network throughput, system-wide disk throughput, and per-adapter GPU utilisation/memory history.
- Preserved missing readings as empty cells and logical-processor topology changes as blank values; source-specific GPU labels distinguish Metal working-set and NVIDIA framebuffer allocation.
- CSV generation uses only the retained in-memory samples after an explicit user click; no new polling, persistence, identifiers, process enumeration, or network transfer.
- Added CSV quoting and spreadsheet-formula injection guards for text cells.


### 2026-11-27 — Timestamp-aware System Monitor sampling gaps (Batch #209)

- Added consistent horizontal spacing for delayed intervals across CPU, per-logical-processor, RAM, network, system-disk, GPU utilisation, and GPU memory history.
- Derive gap cues from actual adjacent capture timestamps; use the normal 1.5-second cadence as the baseline and show a cue when elapsed time exceeds 2.25 seconds.
- Add elapsed-time details to affected sample tooltips and explain the gap cue to users.
- Keep missing metric readings visible as gaps; do not interpolate, fabricate zeroes, or imply continuous measurements.
- Preserve the existing bounded 36-sample in-memory window, opt-in polling cadence, and local-only collection.
- Physical validation remains required for slow collectors, system sleep/resume, app load, and narrow-window readability across Windows, Linux, and macOS.

### 2026-11-27 — Per-logical-processor numeric history summary (Batch #210)

- [x] Extend the System Monitor Window summary with latest, average, peak, and valid-sample count for each logical processor in the newest retained sample.
- [x] Compare a processor index only against samples with the same logical-processor count as the newest sample; exclude mismatched topologies rather than implying processor identity across topology changes.
- [x] Preserve missing/non-finite readings as unavailable and exclude them from statistics.
- [x] Derive all rows from the existing 36-point in-memory history without adding polling, hardware reads, persistence, identifiers, or network activity.
- [ ] Validate topology changes and long-table usability on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 90.

### 2026-11-27 — Visible CPU-topology change disclosure (Batch #211)

- [x] Detect whether retained System Monitor samples contain different logical-processor counts.
- [x] Display a clear status note when CPU topology changed during the retained history.
- [x] Explain that per-processor statistics use only samples matching the newest processor count and exclude older-topology samples.
- [x] Keep the note hidden when processor count is consistent; derive it only from existing in-memory sample metadata.
- [ ] Validate hotplug/topology-change scenarios where supported and narrow-window readability on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 91.



### 2026-11-27 — System Monitor capture-timing quality summary (Batch #212)

- [x] Show the count of valid adjacent capture intervals, average interval duration, longest observed interval, and delayed-interval count in the Recent activity Window summary.
- [x] Accept only finite, positive timestamp differences; classify intervals over 2.25 seconds as delayed to match existing timeline gap cues.
- [x] Keep timing values unavailable when no valid interval exists; do not misrepresent unavailable timing as zero.
- [x] Derive the summary from existing bounded in-memory timestamps only, with no new polling, hardware queries, persistence, identifiers, or network activity.
- [ ] Validate narrow-window layout and timestamp behavior on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 92.


### 2026-11-27 — Robust System Monitor capture-interval distribution (Batch #213)

- [x] Extend capture timing quality with fastest and median valid interval values alongside average, longest gap, delayed count, and valid interval count.
- [x] Calculate median from a sorted copy of finite, positive adjacent timestamp differences; average the two central values for even-sized samples.
- [x] Keep timing derived from existing bounded in-memory timestamps only; add no polling, hardware queries, persistence, identifiers, or network activity.
- [x] Reflow the six timing indicators into three columns, then two columns on narrow windows.
- [ ] Validate timing summary readability and real capture distributions on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 93.


### 2026-11-27 — Robust System Monitor capture-interval variability (Batch #214)

- [x] Add median absolute deviation for valid capture intervals as a robust indicator of typical timing variation.
- [x] Calculate the median absolute distance from the median interval, including midpoint handling for even-sized sets.
- [x] Keep the calculation limited to existing bounded in-memory timestamps; add no polling, hardware queries, persistence, identifiers, or network activity.
- [x] Preserve unavailable timing when no valid intervals exist and explain the meaning of the variability measure.
- [ ] Validate timing summary layout and real-world sampling behavior on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 94.


### 2026-11-27 — Capture-interval context in System Monitor CSV exports (Batch #215)

- [x] Add elapsed milliseconds since the preceding retained sample to each exported CSV row.
- [x] Add a delayed-interval flag using the same greater-than-2.25-second threshold as the Recent activity timeline.
- [x] Leave the first row and invalid/non-positive timestamp intervals blank; never fabricate elapsed time or a delay state.
- [x] Derive both columns from existing in-memory timestamps only when the user explicitly exports; preserve local-only behavior and the 36-sample bound.
- [x] Preserve existing CSV quoting, spreadsheet-formula injection guards, and missing metric semantics.
- [ ] Validate file download and spreadsheet compatibility on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 95.


### 2026-11-27 — midSunday process-resource history (Batch #216)

- [x] Add per-sample midSunday resident-memory usage to the existing Recent activity timeline and numeric summary.
- [x] Add per-sample midSunday process disk-read and disk-write rates, kept distinct from system-wide disk throughput.
- [x] Include the three process-only metrics in explicit CSV exports with clear units and labels.
- [x] Preserve unavailable/invalid readings as gaps and blank cells; accept only finite, non-negative values.
- [x] Reuse the existing OS snapshot, opt-in polling, 36-sample in-memory bound, clear-history behavior, and local-only export.
- [ ] Validate process counter semantics, CSV output, and narrow-window layout on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 96.

### 2026-11-27 — midSunday virtual address-space history (Batch #217)

- [x] Add midSunday's virtual address-space size to the opt-in System Monitor's bounded Recent activity timeline and numeric summary.
- [x] Include the virtual address-space value in explicit local CSV exports with an unambiguous byte-unit header.
- [x] Keep virtual address space distinct from resident memory, system RAM, and GPU memory; explain that it is not physical RAM consumption.
- [x] Preserve unavailable/invalid values as timeline gaps and blank CSV cells; accept only finite, non-negative readings.
- [x] Reuse the existing OS snapshot, opt-in 1.5-second polling, 36-sample in-memory bound, and local-only export without process enumeration or extra hardware reads.
- [ ] Validate process virtual-memory counter semantics, CSV output, and narrow-window layout on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 97.

### 2026-11-27 — Battery charge history (Batch #218)

- [x] Capture aggregate OS-reported battery charge percentage in the existing opt-in System Monitor history.
- [x] Add a dedicated BAT timeline row with timestamps and charge tooltips.
- [x] Add latest, average, peak, and sample-count battery statistics to the Window summary.
- [x] Include Battery charge (%) in explicit local CSV exports.
- [x] Clamp valid percentages to 0–100 and preserve missing/unavailable values as gaps and blank CSV cells.
- [x] Reuse the existing OS snapshot, 1.5-second polling, 36-sample memory bound, and local-only export; collect no battery identifiers or serial numbers.
- [ ] Validate battery-equipped laptops and systems without batteries on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 98.


### 2026-11-27 — Battery operating-state history (Batch #219)

- [x] Retain the combined OS-reported battery operating state in each existing bounded System Monitor history sample.
- [x] Add a discrete BAT ST timeline with timestamped tooltips and distinct visual states for charging, discharging, full, empty, paused, mixed, unknown, not-present, and unavailable.
- [x] Add retained-sample counts by battery state to the Window summary.
- [x] Include a separate Battery state column in explicit local CSV exports.
- [x] Normalise unexpected state strings to unavailable and keep battery state distinct from charge percentage.
- [x] Reuse the existing OS snapshot, opt-in 1.5-second polling, 36-sample memory bound, and local-only export; add no battery queries or identifiers.
- [ ] Validate real charging/discharging transitions, mixed-battery behavior, and narrow-window layout on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 99.


### 2026-11-27 — System RAM capacity history (Batch #220)

- [x] Retain exact OS-reported system RAM used bytes and available bytes in each existing System Monitor history sample.
- [x] Add RAM USED and RAM FREE timeline rows with timestamped values and per-row relative scaling.
- [x] Add latest, average, peak, and sample-count statistics for used and available system RAM.
- [x] Add System RAM used (bytes) and System RAM available (bytes) columns to explicit local CSV exports.
- [x] Keep system RAM separate from midSunday process resident/virtual memory and GPU memory; preserve missing values as gaps and blank CSV cells.
- [x] Reuse the existing OS snapshot, opt-in 1.5-second polling, 36-sample in-memory bound, and local-only export without extra polling or memory queries.
- [ ] Validate platform memory-accounting semantics, CSV output, and narrow-window layout on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 100.


### 2026-11-27 — Per-volume storage capacity history (Batch #221)

- [x] Retain per-volume total, used, available bytes, and used percentage from the existing live storage snapshot in the opt-in System Monitor history.
- [x] Rank up to the 16 largest reported volumes by capacity per sample; do not treat enumeration indexes as persistent volume identities.
- [x] Add a used-capacity timeline for each current capacity rank, with gaps when the reported volume count changes or a reading is unavailable.
- [x] Add latest, average, peak, and valid-sample counts for each rank's total, used, and available capacity.
- [x] Add reported volume count and per-rank total, used, available, and used-percentage columns to explicit local CSV exports.
- [x] Preserve no-mount-path/no-volume-ID privacy; use existing snapshot and polling only, with 36-sample in-memory cap and local-only export.
- [ ] Validate volume enumeration, removable/network volumes, topology changes, CSV output, and narrow-window layout on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 101.


### 2026-11-27 — RAM capacity and storage headroom history (Batch #222)

- [x] Capture exact OS-reported total system RAM bytes alongside used and available RAM, using the existing snapshot.
- [x] Add RAM CAP timeline, numeric summary, and explicit local CSV column.
- [x] Retain each anonymous storage capacity rank's existing `healthy`, `low`, `critical`, or `unknown` headroom state.
- [x] Add discrete storage-state timeline strips, per-rank state counts, and CSV state columns.
- [x] Document that storage labels describe free-space headroom only, not disk health or failure prediction.
- [x] Preserve existing polling, 36-sample in-memory cap, anonymous volume ranks, and local-only explicit export.
- [ ] Validate Windows, Linux, and macOS physical storage configurations, removable/network volumes, and narrow-window layout.

See docs/HARDWARE-INTELLIGENCE.md section 102.


### 2026-11-27 — Network interface and telemetry-state history (Batch #224)

- [x] Retain the aggregate OS-reported network-interface count from the existing live System Monitor snapshot.
- [x] Add a NET IF history row with timestamped counts and explicit gaps for invalid readings.
- [x] Retain and display the existing network telemetry state (detected, warming up, unavailable) as a discrete NET ST timeline.
- [x] Add interface-count latest/average/peak/sample-count statistics and retained-sample counts by network telemetry state.
- [x] Include Network interface count and Network telemetry state in explicit local CSV exports.
- [x] Preserve privacy: collect no interface names, addresses, MAC addresses, traffic destinations, or network identifiers; add no network probes or polling.
- [ ] Validate interface hotplug, disconnected systems, sleep/resume, CSV output, and narrow-window layout on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 103.


### 2026-11-27 — System disk and process disk-I/O collector history (Batch #225)

- [x] Retain the existing OS-reported system disk count and system-wide disk telemetry state in bounded System Monitor samples.
- [x] Add a DSK # count timeline and DSK ST collector-state timeline with timestamped tooltips.
- [x] Retain the existing current-process disk-I/O collector state separately from system-wide disk telemetry.
- [x] Add an APP DSK state timeline for midSunday's own disk-I/O collector.
- [x] Add latest/average/peak/sample-count statistics for reported system disk count and retained-sample counts for both collector states.
- [x] Include reported system disk count, system disk telemetry state, and midSunday process disk-I/O telemetry state in explicit local CSV exports.
- [x] Normalise unexpected states to unavailable; keep collector readiness distinct from disk health or failure predictions.
- [x] Preserve privacy: no disk names, mount paths, volume labels, device IDs, process lists, or file paths; reuse existing polling and 36-sample local history.
- [ ] Validate disk enumeration, collector warm-up, permissions, and narrow-window layout on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 104.


### 2026-11-27 — CPU, process-memory and GPU collector history (Batch #226)

- [x] Retain CPU telemetry readiness from the existing live snapshot and add a CPU ST history strip.
- [x] Retain midSunday's own process-memory collector state and add a MEM ST history strip.
- [x] Retain GPU telemetry state and add a GPU ST readiness strip.
- [x] Add a GPU # timeline and latest/average/peak/sample-count summary for OS-reported adapter count.
- [x] Add CPU, process-memory, GPU state and GPU adapter count columns to explicit local CSV exports.
- [x] Normalise unknown collector values to unavailable and document that telemetry readiness is not hardware health or compatibility.
- [x] Preserve privacy: no GPU adapter names/IDs or unrelated process enumeration; reuse existing polling and 36-sample local history.
- [ ] Validate real CPU/GPU collector states, adapter counts, driver permissions and layout on physical Windows, Linux and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 105.

### 2026-11-27 — Live telemetry sample validation (Batch #228)

- [x] Reject negative, non-finite, or unavailable network download/upload rates from numeric history while preserving gaps.
- [x] Apply the same finite, non-negative validation to system-wide disk read/write rates.
- [x] Clamp GPU and GPU-memory utilisation percentages to 0–100; preserve null/non-finite readings as unavailable.
- [x] Prevent invalid values from distorting timeline bars, tooltips, and numeric summaries.
- [x] Reuse the existing opt-in snapshot, polling cadence, 36-sample in-memory history, and explicit local CSV export.
- [x] Add no extra hardware queries, process enumeration, identifiers, persistence, or network activity.
- [ ] Validate unusual driver/counter readings and timeline presentation on physical Windows, Linux, and macOS devices.

See docs/HARDWARE-INTELLIGENCE.md section 106.

### 2026-11-27 — Cross-platform launch at sign-in (Batch #229)

- [x] Replace the non-functional Windows-only placeholder with an opt-in Launch at sign-in setting for Windows, Linux, and macOS.
- [x] Register the Tauri autostart integration and expose only its default enable/disable/status permissions to the desktop UI.
- [x] Read the actual operating-system registration state at startup rather than assuming a preference from an in-memory default.
- [x] Confirm the requested state after each change; preserve the last confirmed state and show a useful error if the OS rejects the operation.
- [x] Keep the feature disabled by default; no startup registration occurs without an explicit user action.
- [x] Clarify that launch-at-sign-in starts the app only; it does not start a model or enable network/cloud features.
- [x] Document supported platforms, privacy behavior, dependency licensing review, and physical-device validation requirements.
- [ ] Validate enable/disable, uninstall cleanup, and login behavior on physical Windows, Linux desktop environments, and macOS.

See docs/STARTUP-AND-LAUNCH.md.

### 2026-11-27 — System Monitor pause and resume controls (Batch #230)

- [x] Add an explicit Pause sampling action that stops the existing polling loop while retaining the latest snapshot and bounded history.
- [x] Add Resume sampling to continue collection and append to the retained history.
- [x] Separate Stop & clear from Pause so users can intentionally end monitoring and clear the live snapshot, history, and transient notices.
- [x] Display clear monitoring states for stopped, sampling, manually paused, and paused while Settings is closed.
- [x] Preserve the 1.5-second cadence, 36-sample in-memory cap, local-only collection, explicit CSV export, and existing automatic pause when leaving Settings.
- [x] Add no hardware queries, persistence, identifiers, or network activity.
- [ ] Validate pause/resume timing, history retention, export while paused, navigation lifecycle, and clear/restart behaviour on physical Windows, Linux, and macOS.

See docs/HARDWARE-INTELLIGENCE.md section 107.


### 2026-11-27 — Appearance themes and local mode preferences (Batch #231)

- [x] Add five selectable built-in themes: Sunday Green (default), Midnight Blue, Lavender Dream, Rose Blossom, and Warm Sand.
- [x] Add Follow system, Light, and Dark appearance modes; Follow system uses the operating system's preferred colour scheme.
- [x] Apply shared theme tokens to the app shell, navigation, typography, surfaces, focus/accent elements, and appearance controls; retain semantic status colours.
- [x] Persist the selected theme and mode in device-local WebView storage with safe defaults if preferences are missing, malformed, or unavailable.
- [x] Make theme selection immediate and keyboard/screen-reader accessible with pressed states and labels.
- [x] Keep theme preferences local; add no account, cloud service, network call, or paid dependency.
- [ ] Validate all theme/mode combinations, contrast, narrow-window layouts, and restart persistence on physical Windows, Linux, and macOS devices.

See Settings → Appearance & themes.


### 2026-11-27 — Accessibility and readability preferences (Batch #232)

- [x] Add Standard, Large and Largest interface text-size choices.
- [x] Add Comfortable and Compact spacing choices for settings and appearance controls.
- [x] Add a Reduce motion option that minimises CSS animations and transitions.
- [x] Persist all accessibility choices with theme and mode preferences in device-local WebView storage.
- [x] Validate stored preference values and preserve defaults for malformed or unavailable local storage.
- [x] Prevent initial preference loading from being overwritten by default values before saved settings are read.
- [ ] Validate text legibility, keyboard navigation, zoom/layout behaviour and reduced-motion behaviour on physical Windows, Linux and macOS devices.

See Settings → Appearance & themes → Accessibility.


### 2026-11-27 — First-launch local setup guide (Batch #233)

- [x] Add an in-workspace setup guide for users who have not started a local model.
- [x] Show live, locally-derived readiness for the configured llama.cpp executable, selected GGUF model path, and running engine.
- [x] Provide direct navigation to Local AI settings and companion selection.
- [x] Explain that users supply compatible local files; the prototype does not silently download models or require an account/cloud service.
- [x] Keep the guide responsive and accessible, with text labels as well as visual completion states.
- [ ] Validate first-run, partially configured, ready, keyboard, and narrow-window states on physical Windows, Linux, and macOS devices.

The guide is a lightweight onboarding slice, not a complete first-launch wizard. It performs no network checks and does not infer that a model is compatible merely because a path is configured.


### 2026-11-28 — Verified local setup file checks (Batch #234)

- [x] Add a user-triggered, local-only check for the configured llama.cpp server file and selected GGUF model.
- [x] Check that the server path resolves to a regular file; require an executable permission bit on Unix-like systems and an .exe file on Windows.
- [x] Check that the model path resolves to a regular .gguf file with a valid GGUF magic header and non-empty payload.
- [x] Run file checks on a blocking worker so large or slow local files do not freeze the interface.
- [x] Display separate, plain-language statuses and next-step details in the first-launch guide and Local AI settings.
- [x] Invalidate previous check results whenever either selected path changes.
- [x] Keep checks offline and read-only; never launch the selected executable during a readiness check or expose local file paths in the home guide.
- [x] Preserve the stronger pre-launch registered-model size and SHA-256 fingerprint verification before the engine starts.
- [ ] Validate actual llama-server binaries, file permissions, valid/invalid GGUF files, and user-facing error states on physical Windows, Linux, and macOS devices.

The readiness check confirms only file presence/type/permissions and the GGUF header. It does not execute the server, test architecture/runtime dependencies, prove model compatibility, or estimate resource fit. A green file check is not a guarantee that the engine will start successfully.


### 2026-11-28 — Local setup check JSX and stale-state correction (Batch #235)

- [x] Close the conditional runtime-error JSX expression so the settings page compiles.
- [x] Clear the in-progress indicator when a file-path edit invalidates an older asynchronous setup check.
- [x] Invalidate setup results when choosing a different model from the local model library.
- [ ] Confirm the correction with all three cross-platform CI jobs.


### 2026-11-28 — Active local runtime session visibility (Batch #236)

- [x] Extend the runtime status snapshot with active-session resource details: model file size, configured context length, CPU-thread setting, and monotonic session uptime.
- [x] Show the active-session summary in Local AI settings and distinguish ready/generating states visually.
- [x] Keep the local executable path, model path, process ID, and unrelated process information out of the status response.
- [x] Clear active-session details after a successful stop, before a new start attempt, and when startup fails; preserve details when a stop operation itself fails so the user can still inspect the managed session.
- [x] Add Rust regression tests for active-session reporting and cleared-session behaviour.
- [ ] Validate session status updates, unexpected process exit, and stop/restart behaviour on physical Windows, Linux, and macOS devices.

Model file size is a storage measurement, not a RAM/VRAM estimate. Session uptime begins when the managed local server reports ready. CI success does not establish physical-device inference compatibility.


### 2026-11-28 — Unexpected local engine exit detection (Batch #237)

- [x] Check the one managed llama-server child whenever the existing runtime status is refreshed.
- [x] Convert an unexpected child exit during ready/generating state into a recoverable failed status with a plain-language next step.
- [x] Clear stale active-session resource details after detecting the exit; retain the managed child handle so an explicit stop can reap it safely.
- [x] Keep process IDs private and do not enumerate unrelated processes or add a new polling timer.
- [x] Show the actionable health message in Local AI settings as an accessible alert.
- [ ] Validate forced engine termination, recovery/restart, generation interruption, and clean reaping on physical Windows, Linux, and macOS devices.

The check reuses the existing 1.5-second runtime status refresh. It reports only whether the app-managed child is still running; it does not diagnose why the process exited.


### 2026-11-28 — Non-blocking runtime status during generation (Batch #238)

- [x] Keep the existing runtime status refresh responsive while a generation request owns the session lock.
- [x] Restrict direct managed-child liveness polling to the idle ready state; generation failures continue through the generation result and normal failure status.
- [x] Preserve active-session resource details during generation without waiting for the session mutex.
- [x] Add a regression test proving a generating-state status snapshot completes while the session lock is held.
- [ ] Validate long-running generation status refresh, forced engine termination during generation, and recovery on physical Windows, Linux, and macOS devices.

This avoids making the UI's periodic status refresh wait behind an in-flight inference request. Unexpected exits while idle are detected by the existing refresh; exits during inference are reported through the generation outcome.


### 2026-11-28 — First local Diagnostics health check (Batch #239)

- [x] Add an explicit user-triggered Diagnostics check in Settings.
- [x] Report application version, operating system, and architecture without exposing local paths or personal content.
- [x] Run SQLite `PRAGMA quick_check(1)` against the local conversation database and report schema version plus a plain-language integrity result.
- [x] Report registered model count and managed local engine state without opening model files or exposing model paths.
- [x] Keep the check read-only, local-only, and free of telemetry, uploads, or automatic repair.
- [x] Add a Rust regression test for healthy database reporting and schema metadata.
- [x] Extend diagnostics with configured server-file checks, Unix execute-permission / Windows executable-type checks, GGUF header validation, and registered-model size/SHA-256 verification on a blocking worker.
- [ ] Add app-data/model-volume disk-space checks and reviewed, explicitly user-exported redacted reports; validate recovery scenarios on physical devices.

This is an initial diagnostic slice, not a complete health or repair system. A healthy SQLite check does not guarantee model compatibility or overall application health.


### 2026-11-28 — Expanded local setup diagnostics (Batch #240)

- [x] Extend the explicit Diagnostics check to inspect the configured llama.cpp server file without launching it.
- [x] Report missing files, non-file paths, wrong Windows executable type, and missing Unix execute permission as distinct readiness states.
- [x] Validate the configured GGUF file header and, when it is registered, verify its saved file size and SHA-256 fingerprint.
- [x] Run potentially slow model-file checks on a blocking worker so the desktop UI remains responsive.
- [x] Keep paths private, perform no repair or launch, and preserve read-only local-only behaviour.
- [ ] Validate large-file check responsiveness, permissions, moved/modified models, and user-facing recovery guidance on physical Windows, Linux, and macOS devices.

An unregistered GGUF receives only file/header checks because no trusted fingerprint is stored. A successful file check does not prove the server binary or model is compatible with the host.


### 2026-11-28 — Diagnostics build correction (Batch #241)

- [x] Corrected a malformed line break in the shared model-catalogue declaration that prevented Rust compilation on all three CI platforms.
- [x] Added a regression test confirming cloned catalogue handles share the same in-memory inventory, as required by background diagnostics verification.
- [ ] Re-run the complete Windows, Linux, and macOS workflow before considering expanded diagnostics complete.


### 2026-11-28 — Sanitized diagnostic report export (Batch #242)

- Added an explicit Export diagnostic report action after a successful local health check.
- Uses the native save dialog and writes a JSON report only after the user chooses a destination.
- Includes only the already displayed app/platform, database health, model count, configured file-check outcomes, and managed engine status, plus the report timestamp.
- Does not include conversations, memories, local file paths, model contents, credentials, or hardware identifiers; no report is uploaded or shared automatically.
- Added regression tests for the exported report shape and rejection of non-JSON destinations.


### 2026-11-28 — Diagnostic export review step (Batch #243)

- Added a separate Review report contents step before saving a diagnostic JSON report.
- Preview lists every included category and its current values, plus the timestamp added at save time.
- Explicitly lists excluded private content and identifiers so users can make an informed sharing decision.
- Saving stays disabled until the user reviews the report; a fresh health check resets the review approval.
- No automatic upload, network transfer, or sharing was introduced.


### 2026-11-28 — Diagnostic storage headroom checks (Batch #244)

- [x] Report available and total capacity for the volume containing midSunday's app-data directory.
- [x] Report available and total capacity for the configured model's volume, or clearly mark it not configured/unavailable.
- [x] Classify storage as healthy, low, or critical using conservative free-space thresholds.
- [x] Match the longest containing mount point and avoid exposing mount paths or drive identifiers in diagnostics or exported reports.
- [x] Add regression coverage ensuring mount matching respects path-component boundaries.
- [ ] Validate volume matching, removable/network volumes, permission failures, and low-space states on physical Windows, Linux, and macOS devices.

Storage values are a point-in-time read-only snapshot. The app does not reserve space, delete files, or guarantee that future model downloads or database writes will fit.


### 2026-11-28 — Diagnostic storage headroom compile fix (Batch #245)

- [x] Correct the optional-parent canonicalization fallback so its Option and Result types compose correctly.
- [x] Extend the diagnostics export test fixture with app-data and model volume states added in Batch #244.
- [x] Keep the fallback read-only and report storage as unavailable when neither the configured path nor its parent can be resolved.


### 2026-11-28 — Cross-platform diagnostic volume path resolution (Batch #246)

- [x] Correct Windows mount matching to normalize separators and compare paths case-insensitively using a single path separator at component boundaries.
- [x] Preserve component-boundary matching so similarly prefixed directories or drive paths cannot be attributed to the wrong volume.
- [x] Resolve the nearest existing ancestor when the configured app-data/model directory or file does not exist yet, rather than checking only one parent level.
- [x] Keep path values internal to the diagnostic calculation; no mount paths or drive identifiers are added to the UI or exported report.
- [x] Add regression coverage for Windows separator/case handling, path-prefix boundaries, and nested not-yet-created paths.
- [ ] Validate drive roots, removable/network volumes, symlinks, and newly created app-data/model directories on physical Windows, Linux, and macOS devices.

The nearest existing ancestor is used only to identify the containing volume. Reported free space is a current volume snapshot, not a reservation or guarantee.


### 2026-11-28 — Diagnostics storage-state hardening (Batch #247)

- [x] Treat a volume reporting zero total capacity as unavailable rather than incorrectly reporting critical free space.
- [x] Centralize storage status calculation and clamp reported available capacity to the reported total.
- [x] Add boundary tests for zero capacity, impossible available-capacity values, absolute free-space thresholds, and percentage thresholds.
- [x] Correct Windows path test fixtures to use ordinary single-separator drive paths and verify drive-root handling.
- [x] Clarify the missing nested-path test: resolution should find a real existing ancestor, not describe an intentionally missing descendant as wholly unresolved.
- [ ] Validate unusual filesystem reports and removable/network volumes on physical Windows, Linux, and macOS devices.

Storage status remains an advisory point-in-time classification; unavailable capacity is not represented as zero free space.

## 2026-11-28 — Batch #248
- Corrected the diagnostic storage-capacity regression fixture to use realistic GiB-scale values. The test still verifies that reported free space is clamped to total capacity, while respecting the absolute low-space thresholds.

## 2026-11-28 — Batch #249
- Corrected the remaining storage diagnostics test expectation: 9 bytes of free space is critical under the documented absolute 2 GiB threshold, not low. GiB-scale fixtures continue to cover the low and percentage boundaries.


### 2026-11-28 — Root-level interface recovery boundary (Batch #250)

- [x] Wrap the complete React application in a root-level error boundary.
- [x] Replace an uncaught render/lifecycle failure with a readable, theme-aware recovery screen and an explicit reload action.
- [x] Keep raw exception messages and stack traces out of the recovery UI; do not persist or export error details.
- [x] Explain the boundary's scope and direct users to Settings → Diagnostics if the issue repeats.
- [ ] Validate deliberate render-failure recovery and accessibility on physical Windows, Linux, and macOS devices.

The boundary protects React rendering and lifecycle work only. It does not catch asynchronous event-handler errors, Rust panics, native crashes, or process termination, and it does not claim that reload repairs the underlying cause.


### 2026-11-28 — Recovery boundary mount correction (Batch #251)

- [x] Mount the root-level React error boundary around the application at the actual ReactDOM root, inside StrictMode.
- [x] Keep strict TypeScript unused-import checks enabled; the boundary is now actively used rather than suppressing the compiler warning.
- [ ] Validate deliberate render-failure recovery and accessibility on physical Windows, Linux, and macOS devices.


### 2026-11-28 — Diagnostic report freshness and format versioning (Batch #252)

- [x] Record the local health-check collection time in each diagnostic snapshot and include it in the exported JSON report.
- [x] Add an explicit diagnostic report format version so future readers can distinguish schema revisions.
- [x] Show the check time in Settings and in the reviewed report preview, separately from the report-save timestamp.
- [x] Clear an older snapshot, review approval, and export status as soon as a new health check starts, so a failed retry cannot leave an old report available as if it were current.
- [x] Add regression assertions for the report format version and snapshot timestamp.
- [ ] Validate local time display, retry/failure states, and exported report compatibility on physical Windows, Linux, and macOS devices.

The check timestamp records when the snapshot was assembled; the report timestamp records when the JSON file was saved. Both are local system-clock values, not a trusted audit clock.


### 2026-11-28 — Diagnostic export privacy regression coverage (Batch #253)

- [x] Assert the exported report has an explicit top-level field allowlist and a stable snapshot field allowlist.
- [x] Verify configured server/model paths are not echoed in readiness details or storage-volume diagnostics.
- [x] Serialize a representative diagnostic snapshot and assert a private path marker and private conversation/memory categories are absent.
- [x] Keep diagnostics collection read-only and avoid adding path, hardware, account, or content identifiers to the report.
- [ ] Validate report contents and path privacy on physical Windows, Linux, and macOS devices.


### 2026-11-28 — Diagnostics health overview and guided findings (Batch #254)

- [x] Summarize the latest read-only health snapshot as healthy, informational/incomplete, or needing attention.
- [x] Identify database integrity, server executable, configured model, and app/model storage findings with plain-language details.
- [x] Treat intentionally unconfigured server/model files as setup notes rather than faults; a stopped local engine is not classified as an error.
- [x] Keep unavailable measurements distinct from zero values and preserve the existing privacy-safe snapshot and export schema.
- [x] Keep the overview advisory and read-only; no automatic repair, file changes, telemetry, or network requests.
- [ ] Validate the overview with real healthy, incomplete, low-storage, and database-warning states on physical Windows, Linux, and macOS devices.

The overview is derived entirely from the existing diagnostic snapshot. It does not add data collection or alter the versioned JSON report.


### 2026-11-28 — Diagnostics contextual navigation (Batch #255)

- [x] Add direct, keyboard-accessible shortcuts from relevant diagnostic findings to the Local AI engine settings and local model library.
- [x] Preserve the read-only nature of Diagnostics: shortcuts only navigate and never change paths, start the engine, modify the model catalogue, or attempt repairs.
- [x] Respect the Reduce motion preference when scrolling to a destination and move keyboard focus to the destination section.
- [x] Keep navigation targets limited to settings that directly relate to the finding; storage and database warnings remain guidance-only where no safe automatic action exists.
- [ ] Validate shortcut navigation, focus visibility, and reduced-motion behavior on physical Windows, Linux, and macOS devices.


### 2026-11-28 — Diagnostic storage capacity clarity (Batch #256)

- [x] Show available and total capacity together for app-data and model volumes, with a rounded used-space percentage.
- [x] Add compact visual usage meters to the Diagnostics storage cards so low-capacity volumes are easier to understand at a glance.
- [x] Keep unknown, unavailable, zero-capacity, and malformed measurements as explanatory text without fabricating a percentage or progress bar.
- [x] Reuse the same validated formatting in the report review preview; no new collection, paths, identifiers, telemetry, or report-schema changes.
- [ ] Validate meter contrast, narrow layouts, and real storage readings on physical Windows, Linux, and macOS devices.


### 2026-11-28 — Verified local database backup (Batch #257)

- [x] Add an explicit user-triggered local SQLite backup using SQLite's consistent VACUUM INTO snapshot operation.
- [x] Serialize backup creation with normal database access so the backup captures a consistent committed state, including committed WAL data.
- [x] Verify the created file by opening it read-only, running SQLite quick_check(1), and matching its schema version to the source before reporting success.
- [x] Refuse to overwrite an existing file and reject destinations that do not use the .sqlite3 extension.
- [x] Include conversations, saved memories, and Awareness records/settings stored in SQLite; keep the backup local and do not transfer it.
- [ ] Add a separately designed, explicitly confirmed restore workflow with pre-restore safety backup and rollback testing.
- [ ] Add password-protected encryption before presenting encrypted-backup support; this first SQLite backup is explicitly unencrypted and must not be silently described as protected.
- [ ] Validate backup creation, low-space failure, interruption, and data recovery on physical Windows, Linux, and macOS devices.

This first backup covers the SQLite database only. Model files and separate JSON settings are not included, and restore/cloud backup are not implemented by this batch.


### 2026-11-28 — Read-only database backup verification (Batch #258)

- [x] Add an explicit file-picker action to verify an existing .sqlite3 backup without changing it.
- [x] Open the selected file in SQLite read-only mode and reject missing, empty, non-database, and unsupported-extension files.
- [x] Run SQLite quick_check(1), require the current schema version, and check all required midSunday database tables/index structures before declaring the backup valid.
- [x] Keep file contents, conversations, memories, paths, and identifiers out of verification results; display only integrity outcome, schema version, and file size.
- [x] Add regression coverage for valid backups, corrupted and empty files, wrong extensions, incomplete databases, unsupported schema versions, and byte-for-byte non-mutating verification.
- [ ] Validate read-only verification and malformed-file handling on physical Windows, Linux, and macOS devices.

Verification does not restore, repair, or modify the selected file. It only checks backups created for the current database schema; it does not establish that the backup can be restored successfully.


### 2026-11-28 — Privacy-safe backup contents summary (Batch #261)

- [x] Extend read-only backup verification with aggregate counts for conversations, messages, saved memories, and Awareness items.
- [x] Display only aggregate counts alongside schema version and file size; do not reveal text, titles, timestamps, record IDs, or local paths.
- [x] Keep summary queries read-only and perform them only after integrity, schema, and required-structure checks pass.
- [x] Add regression assertions for all four counts using a synthetic backup fixture.
- [ ] Validate count accuracy and narrow-layout readability with real user data on physical Windows, Linux, and macOS devices.

The summary helps users understand what a verified database backup contains before a future restore workflow. Counts are metadata only and do not establish that a restore will succeed.


### 2026-11-28 — Atomic no-overwrite backup publishing (Batch #262)

- [x] Create and verify the SQLite snapshot at a uniquely reserved temporary path in the destination folder before publishing it.
- [x] Publish the completed snapshot with an atomic same-volume hard-link operation that fails if any destination entry already exists, closing the check-then-write overwrite race.
- [x] Preserve pre-existing destination contents byte-for-byte and clean up temporary files after success or failure.
- [x] Add regression coverage for unchanged existing destination bytes and safe failure when the destination folder is missing.
- [ ] Validate atomic publication and cleanup behavior on physical Windows, Linux, and macOS filesystems, including removable and network volumes.



### 2026-11-28 — Versioned local backup manifest (Batch #263)

- [x] Embed a versioned manifest in newly created SQLite backups with creation time, source schema version, app version, and aggregate counts for conversations, messages, saved memories, and Awareness items.
- [x] Keep the manifest free of personal text, titles, record identifiers, local paths, credentials, and model data.
- [x] Verify manifest version, timestamp, schema compatibility, and every aggregate count against the actual database before a backup can be published or later declared valid.
- [x] Preserve read-only verification support for older pre-manifest SQLite backups and label them as legacy in the UI.
- [x] Add regression coverage for generated manifest metadata, count mismatches, and unsupported manifest versions.
- [ ] Validate manifest creation and legacy-backup compatibility using real user databases on physical Windows, Linux, and macOS devices.

The manifest is metadata inside the unencrypted SQLite backup; it is not a cryptographic signature and does not provide confidentiality or tamper-proof authenticity. Restore remains unavailable.

### 2026-11-28 — Strict backup manifest structure checks (Batch #265)

- [x] Distinguish a genuinely absent manifest (legacy backup) from a manifest name occupied by a view or another unexpected SQLite object.
- [x] Require a present manifest to be a regular SQLite table containing exactly one metadata row before reading its fields.
- [x] Reject view-based manifest lookalikes and extra metadata rows rather than silently treating them as legacy or trusting only the row with ID 1.
- [x] Preserve read-only verification and support for genuine pre-manifest legacy backups.
- [x] Add regression tests for legacy compatibility, view lookalikes, and multiple manifest rows.
- [ ] Validate strict manifest handling against real legacy and current backups on physical Windows, Linux, and macOS devices.

These structural checks strengthen format validation but do not make the manifest cryptographically authentic or tamper-proof. The backup remains unencrypted, and restore remains unavailable.

### 2026-11-28 — Expanded backup inventory manifest v2 (Batch #266)

- [x] Upgrade newly created backup manifests to format v2 with aggregate counts for Awareness activity, Awareness history, relearning exclusions, pending Learning Review suggestions, and app-preference records.
- [x] Verify all five new inventory counts against the read-only database contents before publishing or accepting a v2 backup.
- [x] Preserve compatibility with existing v1 manifests and genuine pre-manifest legacy backups; v1 verification continues checking its original four counts.
- [x] Display the expanded inventory without exposing preference values, content, titles, record identifiers, hashes, or local paths.
- [x] Add regression coverage for v2 inventory values and mismatch rejection while retaining the existing v1/legacy validation paths.
- [ ] Validate v1, v2, and legacy backup inventory verification with real databases on physical Windows, Linux, and macOS devices.

The inventory reports aggregate counts only. App-preference records may contain local configuration values, but those values are never displayed by verification. This remains an unencrypted SQLite backup; encryption and restore are not implemented.


### 2026-11-28 — Password-protected local database backups (Batch #270)

- [x] Add a separate .msbackup encrypted container using Argon2id password-based key derivation and XChaCha20-Poly1305 authenticated encryption.
- [x] Encrypt and authenticate the SQLite snapshot in bounded 1 MiB chunks, with an authenticated final marker to detect truncation and reordering.
- [x] Require a password of at least 12 bytes; do not save it in app preferences, the database, the backup header, or logs.
- [x] Verify each newly encrypted backup by decrypting to a temporary file and checking the existing SQLite integrity and v2 manifest before publishing.
- [x] Add password-based verification for existing encrypted backups without changing the selected encrypted file.
- [x] Preserve the existing unencrypted .sqlite3 backup and verification actions as separate options; refuse to overwrite existing destinations.
- [x] Add regression coverage for multi-chunk round trips, incorrect passwords, modified ciphertext, truncation, and short passwords.
- [ ] Add a separately designed restore workflow with explicit confirmation, pre-restore safety backup, and rollback testing.
- [ ] Validate encrypted backup creation, verification, password handling, large databases, low-space failures, and recovery on physical Windows, Linux, and macOS devices.

Encrypted backups remain local-only. Password loss makes an encrypted backup unrecoverable; midSunday does not store or reset the password. Cloud backup and restore are not implemented.


### 2026-11-28 — Encrypted backup format regression hardening (Batch #276)

- [x] Add round-trip coverage for empty payloads and exact 1 MiB chunk boundaries.
- [x] Reject modified format headers, oversized declared chunks, and bytes after the authenticated final marker.
- [x] Verify encryption and decryption preserve pre-existing destination files and never overwrite them.
- [ ] Implement restore only after a safe live-database replacement design is validated, including crash recovery, preservation of the current database, schema compatibility, and app-session coordination.
- [ ] Validate encrypted backup creation, verification, and restore on physical Windows, Linux, and macOS devices.

This batch strengthens the encrypted container's regression coverage. It does not add restore, cloud transfer, or physical-device validation.


### 2026-11-28 — Encrypted restore safety design (Batch #283)

- [x] Document the current encrypted-backup and read-only preview capabilities and their limits.
- [x] Define a no-blind-file-replacement design based on the existing live SQLite connection and a candidate SQLite online-backup API approach.
- [x] Specify explicit confirmation, user-selected encrypted pre-restore safety archive, runtime coordination, database locking, destination verification, rollback, and crash-recovery requirements.
- [x] Define automated failure-injection tests and physical Windows/Linux/macOS validation gates.
- [ ] Implement and validate the restore transaction; restore remains unavailable until every safety gate passes.

This batch is a design/safety gate only. It does not add a restore command, change user data, or enable restore in the UI.


### 2026-11-28 — Runtime restore coordination gate (Batch #284)

- [x] Add a non-blocking exclusive runtime-operation gate for future database restore operations.
- [x] Reject restore-gate acquisition while the runtime is starting, ready, or generating; the engine must be stopped first.
- [x] Reuse the same operation mutex as runtime start, generation, stop, and recovery so no new runtime operation can begin while a restore holds the guard.
- [x] Add regression tests for allowed/blocked states, fail-fast busy behaviour, and exclusive guard lifetime.
- [x] Add a separately callable encrypted pre-restore safety-archive operation that holds the runtime gate and live database lock, verifies the encrypted archive, and refuses destination overwrite.
- [ ] Wire the safety archive into the future restore transaction together with source validation, live-connection copy, rollback, and crash recovery. Restore remains unavailable.

This is a coordination primitive only. It does not modify the database or enable restore.


### 2026-11-28 — Isolated restore-candidate staging (Batch #291)

- [x] Enable rusqlite's SQLite online-backup API.
- [x] Add a private staging primitive that verifies the source archive, copies it into an isolated temporary database, and fully re-verifies the copied candidate.
- [x] Compare schema, all aggregate inventory counts, and available manifest metadata between source and candidate.
- [x] Ensure candidate plaintext remains in a private temporary workspace that is removed when the candidate is dropped.
- [x] Add regression tests for candidate fidelity, cleanup, invalid-source rejection, and preservation of the live database.
- [ ] Integrate the candidate with the guarded live-connection restore transaction, encrypted safety archive, rollback, and crash recovery. Restore remains unavailable.

This milestone validates the SQLite online-copy mechanism in isolation. It does not perform or enable live database restore.


### 2026-11-28 — Encrypted restore-candidate staging (Batch #292)

- [x] Decrypt selected `.msbackup` files only inside a private temporary workspace.
- [x] Stage the decrypted SQLite source using the isolated online-copy and full candidate-verification path from Batch #291.
- [x] Explicitly close and remove the decrypted source workspace before returning a candidate; cleanup failure aborts staging.
- [x] Test candidate inventory fidelity, candidate cleanup, live database non-mutation, and wrong-password rejection without source modification.
- [ ] Integrate staged candidates with guarded live-database replacement, encrypted safety archive, rollback, and crash recovery. Restore remains unavailable.

This milestone still does not modify the live database or enable restore.


### 2026-11-28 — Guarded live-connection copy and verification primitives (Batch #293)

- [x] Add a private guarded online-backup copy from a fully staged restore candidate into the existing live SQLite connection.
- [x] Add full destination verification through a private snapshot, including SQLite integrity, foreign-key checks, schema, manifest consistency, and aggregate inventory comparison.
- [x] Compare all supported aggregate content counts with the verified candidate before considering the copy valid.
- [x] Test guarded copy under the runtime/database gates and reject mismatched destination inventory without changing it.
- [ ] Integrate the copy with encrypted pre-restore safety archive creation, automatic rollback, and a persistent recovery-blocked state if rollback fails.
- [ ] Demonstrate crash/restart recovery and failure injection at every transaction boundary.
- [ ] Complete physical Windows, Linux, and macOS validation before enabling restore.

This batch adds internal copy/verification building blocks only. No restore command or UI is enabled, and restore remains unavailable.


### 2026-11-28 — Restore candidate regression correction

- [x] Remove the backup-only v2 manifest from the live application connection after guarded candidate copy, so future snapshots can create their own fresh manifest.
- [x] Ensure the destination-mismatch test uses genuinely different aggregate inventory counts.
- [ ] Continue with the encrypted safety archive, rollback, crash-recovery and failure-injection requirements before enabling restore.


### 2026-11-28 — Exact restore destination content verification (Batch #300)

- [x] Compare stable SHA-256 fingerprints across all application-owned records and typed SQLite values, not just aggregate row counts.
- [x] Keep fingerprints internal; do not expose personal content, identifiers, or digests in UI or logs.
- [x] Exclude backup-container metadata and SQLite-managed FTS implementation tables from application-record comparison.
- [x] Add a regression test proving different conversation content with identical aggregate counts is rejected without changing the live database.
- [ ] Integrate destination verification with encrypted safety-archive rollback and persistent recovery-blocked handling.
- [ ] Demonstrate crash/restart recovery and failure injection at every transaction boundary.
- [ ] Complete physical Windows, Linux, and macOS validation before enabling restore.

This batch strengthens private verification only. No restore command or UI is enabled; restore remains unavailable.


### 2026-11-28 — Guarded candidate rollback primitive (Batch #302)

- [x] Add a guarded operation that applies a verified candidate and validates the destination using exact application-record fingerprints.
- [x] If candidate copy or destination verification fails, copy the separately staged pre-restore candidate back into the existing live SQLite connection.
- [x] Verify the rollback candidate before reporting that recovery succeeded.
- [x] Return a critical recovery error when rollback cannot be verified; direct the caller to preserve the encrypted safety archive and stop using the database.
- [x] Add deterministic failure injection for a post-copy verification failure and prove the original conversation content survives rollback.
- [ ] Integrate this primitive with encrypted safety-archive creation, user confirmation, and a persistent recovery-blocked state.
- [ ] Demonstrate crash/restart recovery and failure injection at every transaction boundary.
- [ ] Complete physical Windows, Linux, and macOS validation before enabling restore.

This batch adds a private rollback building block only. It does not register a restore command, enable UI restore, or claim crash-safe atomicity.

### 2026-11-28 — Restore rollback failure-boundary tests (Batch #304)

- [x] Add deterministic injection for an initial candidate-copy failure and verify the pre-restore candidate is restored.
- [x] Add deterministic injection for rollback-copy failure and assert a critical recovery error.
- [x] Add deterministic injection for rollback-verification failure and independently confirm the rollback copy restored the original application records.
- [ ] Persist a recovery-blocked state when rollback cannot be verified and prevent normal database use until an explicit recovery flow succeeds.
- [ ] Demonstrate crash/restart recovery and failure injection at every transaction boundary.
- [ ] Complete physical Windows, Linux, and macOS validation before enabling restore.

This batch expands in-process failure-injection coverage only. It does not enable a restore command or UI and does not claim crash-safe recovery.

### 2026-11-28 — Recovery marker idempotence and failure coverage (Batch #307)

- [x] Make writing an already-valid recovery marker an idempotent success without overwriting its original contents.
- [x] Keep startup behavior fail-closed: a valid existing marker still prevents normal database startup.
- [x] Add failure-injection coverage for rollback-verification failure and verify the marker blocks startup.
- [x] Add failure-injection coverage for marker-write failure and ensure the returned error explicitly requires manual recovery rather than claiming a block was saved.
- [ ] Add a deliberate recovery-only startup path and verified marker clearing; do not provide a normal-startup bypass.
- [ ] Demonstrate process termination/restart at every restore transaction boundary and complete physical Windows/Linux/macOS validation before enabling restore.

### 2026-11-28 — Rollback failure persists recovery block (Batch #306)

- [x] Connect the guarded restore transaction's rollback-failure branch to a persistent recovery-marker callback.
- [x] Persist the marker before returning the critical error when rollback copy or rollback verification fails.
- [x] Report distinctly whether the persistent block was saved; if marker persistence itself fails, return a stronger manual-recovery warning.
- [x] Add an integration regression test that injects rollback-copy failure and confirms normal startup is blocked by the persisted marker.
- [ ] Add a deliberate recovery-only startup path and verified marker clearing; do not provide a normal-startup bypass.
- [ ] Demonstrate process termination/restart at every restore transaction boundary and complete physical Windows/Linux/macOS validation before enabling restore.

This batch connects the recovery marker to the rollback failure branch and proves the marker blocks subsequent normal startup. The restore transaction is still not registered or exposed, and crash/restart recovery remains incomplete.

### 2026-11-28 — Persistent recovery marker foundation (Batch #305)

- [x] Add a versioned recovery marker outside SQLite containing only a fixed reason code and timestamp.
- [x] Create markers exclusively, preserve existing markers, and fail closed for malformed, partial, unreadable, or unsupported marker files.
- [x] Check recovery state before opening the SQLite database so a blocked database is never opened during normal startup.
- [x] Add tests for clean startup, persistent blocking, marker preservation, partial marker failure, and unsupported marker versions.
- [ ] Wire rollback-verification failure to persist the marker before returning a critical recovery error.
- [ ] Add a deliberate recovery-only startup path and verified marker clearing; do not provide a normal-startup bypass.
- [ ] Demonstrate process termination/restart at every restore transaction boundary and complete physical Windows/Linux/macOS validation before enabling restore.

This is the persistent fail-closed marker foundation only. It is not yet connected to rollback failures, cannot be cleared by the app, and does not enable restore.


### 2026-11-28 — Strict, bounded recovery-marker validation (Batch #308)

- [x] Bound recovery-marker input to 256 bytes and reject oversized files before parsing; the read itself is also capped to remain safe if the file grows after metadata inspection.
- [x] Require a regular marker file and fail closed for directories and other non-regular paths.
- [x] Reject unknown JSON fields so future or tampered marker shapes cannot be silently interpreted as the supported v1 format.
- [x] Add regression tests for oversized markers, unknown fields, and non-regular marker paths.
- [ ] Add a deliberate recovery-only startup path and verified marker clearing; do not provide a normal-startup bypass.
- [ ] Demonstrate process termination/restart at every restore transaction boundary and complete physical Windows/Linux/macOS validation before enabling restore.

This batch hardens parsing of the persistent startup block only. It does not clear markers, open a blocked database, add a recovery UI, or enable restore.


### 2026-11-28 — Recovery marker process-restart verification (Batch #310)

- [x] Launch a fresh Rust test-runner process after writing a recovery marker and prove the independent process still rejects normal startup through the shared recovery guard.
- [x] Keep the subprocess probe inert during ordinary test-suite execution unless explicitly given its private test-only data-directory variable.
- [ ] Add a deliberate recovery-only startup path and verified marker clearing; never provide a normal-startup bypass.
- [ ] Exercise abrupt process termination at each future restore transaction boundary and complete physical Windows/Linux/macOS validation before enabling restore.

This batch verifies that the on-disk recovery block survives a real process boundary and is enforced by a fresh process. It does not simulate power loss, validate SQLite crash recovery, clear markers, add recovery UI, or enable restore.


### 2026-11-28 — Fresh-process recovery guard matrix (Batch #311)

- [x] Generalise the isolated child-process probe so it can assert both permitted clean startup and expected fail-closed outcomes without affecting ordinary test discovery.
- [x] Verify a clean data directory remains eligible for normal startup in a fresh process.
- [x] Verify valid, malformed/partial, and unsupported-version recovery markers all block a fresh process.
- [ ] Add a deliberate recovery-only startup path and verified marker clearing; never provide a normal-startup bypass.
- [ ] Exercise abrupt process termination at each future restore transaction boundary and complete physical Windows/Linux/macOS validation before enabling restore.

This batch expands process-boundary regression coverage. It does not clear markers, open a blocked database, simulate power loss, add recovery UI, or enable restore.


### 2026-11-29 — Backend-enforced microphone privacy gate

- [x] Make native microphone privacy default to OFF, independently of the saved frontend preference.
- [x] Reject native capture requests while the backend gate is closed, before microphone device access.
- [x] Close the gate by dropping active capture and clearing completed in-memory audio.
- [x] Prevent completed audio from being consumed while privacy is disabled.
- [x] Synchronize the saved setting at startup and keep mode controls unavailable until the native backend confirms the gate state.
- [x] Add regression tests for fail-closed startup, blocked capture, explicit enable without auto-capture, and repeated privacy-off.
- [ ] Connect each independent voice mode to its own safe activation lifecycle and speech pipeline.
- [ ] Validate OS permission prompts and microphone access on physical Windows, macOS, and Linux devices.

This milestone hardens the native privacy boundary. It does not implement speech recognition, speech synthesis, always-on Awareness, hands-free Voice Conversation, or a functioning Push-to-Talk user experience.


### 2026-11-29 — Local Whisper speech-recognition integration (Milestone #392)

- [x] Add the CPU-first whisper.cpp Rust adapter with GPU acceleration features disabled by default.
- [x] Accept only an explicitly selected local model file; do not bundle or download model weights.
- [x] Connect completed, explicitly activated Push-to-Talk audio to native transcription without exposing raw samples to JavaScript.
- [x] Convert captured mono/stereo audio to Whisper's 16 kHz mono input format and bound transcript output.
- [x] Support regional language hints such as `ur-PK` by normalizing them to Whisper language codes; allow automatic detection when no hint is supplied.
- [x] Abort in-flight transcription when microphone privacy or Push-to-Talk is disabled.
- [ ] Validate actual Urdu and English transcription quality, CPU/RAM use, and latency on physical 4/6/8/16/32 GB devices.
- [x] Add the dedicated user-facing Speech Model Manager with explicit model selection, import, and download confirmation.
- [ ] Connect Push-to-Talk capture → selected local Whisper model → editable transcript UI after physical microphone/privacy validation.

This is the first native STT engine connection, not a complete user-facing voice feature. No model is bundled, no audio/transcript is persisted, and Awareness / hands-free Voice Conversation remain unimplemented.



### Speech Model Manager — implementation batch (added 2026-11-29; implementation committed, CI pending)

**Goal:** Remove the manual model-file setup burden from ordinary users while keeping downloads optional, transparent, and under the user's control.

- [x] Add a dedicated **Settings → Speech Model Manager** screen with model names, languages, download sizes, resource tiers, licence, and pinned source attribution.
- [x] Offer only pinned multilingual Whisper Tiny, Base, and Small files from `ggerganov/whisper.cpp` revision `fb5ed9369c26eaf08392504d8446da431e0fffb9`; record MIT source licensing and verify each file with its published SHA-256. English-only models are intentionally not in the first catalogue because Urdu is a priority.
- [x] Require explicit per-model confirmation showing download size, source, licence, and local destination before starting a download.
- [x] Never silently download weights or download on first launch; opening midSunday does not require a speech model. Installing a model does not enable microphone permissions or voice modes.
- [x] Provide download progress, cancellation, clear failure messages, and manual retry after a failed attempt.
- [ ] Add free-disk-space preflight and resumable downloads; neither is implemented in this batch.
- [x] Verify downloaded files against pinned SHA-256 fingerprints, download to a temporary file, and atomically install only after size and digest checks. Failed/cancelled partial files are discarded.
- [x] Allow local `.bin`/`.ggml` import into managed storage, choose a storage folder for future imports/downloads, view and verify installed models, select a default model, and delete managed files with confirmation. Imported file compatibility is not guaranteed until Whisper loads the model.
- [x] Use detected total RAM to show advisory Tiny/Base/Small starting guidance. Users can still choose any listed model; the guidance is not a benchmark or guaranteed minimum.
- [ ] Refine recommendations with CPU capability, measured peak RAM, and real-device benchmarks.
- [x] Keep model download separate from speech processing; the selected installed model is passed to the native Whisper transcription command. No audio or transcript cloud path is added.
- [x] Keep model management independent from microphone permissions. Installing a model never enables Awareness, Voice Conversation, Push-to-Talk, or microphone access.
- [x] Keep the Whisper adapter local-file-only; the native transcription command now resolves the selected installed model path from the local manager. It performs no hidden download or cloud fallback.
- [ ] Complete adversarial and physical tests for corrupt/partial downloads, checksum mismatch, interrupted downloads, insufficient disk space, cancellation, model removal while in use, offline startup, and upgrades on Windows, Linux, and macOS.
- [ ] Benchmark actual cold-load time, transcription latency, peak RAM, CPU use, and Urdu/English quality for each supported model on representative 4/6/8/16/32 GB hardware before publishing performance recommendations.

**User-experience rules:** Downloads are optional and require user approval. Model files remain local. No cloud speech fallback. No surprise downloads or mandatory account. Users can continue using an already-installed model without internet access.

**Status:** Implemented foundation — Settings UI, pinned multilingual Tiny/Base/Small catalogue, explicit downloads, progress/cancellation/manual retry, SHA-256 verification, atomic install, local import, selectable storage folder, inventory, default-model selection, verification, and confirmed deletion are implemented in the current batch. Run #398 is the cross-platform validation gate. Free-space preflight, resume, physical compatibility/quality benchmarks, and end-to-end PTT transcript UI remain open. The separate GGUF library still manages local chat LLM files only. Do not claim Awareness or hands-free Voice Conversation is functional until separately implemented and tested.


## Voice milestone — user-facing Push-to-Talk and editable local transcription

- [x] Add a chat-workspace Push-to-Talk panel with an explicit Start action and visible microphone-active indicator.
- [x] Let users choose an enumerated microphone or the system default; device discovery does not open a stream.
- [x] Provide automatic language detection plus explicit English and Urdu Whisper hints.
- [x] Stop or cancel capture deliberately; show the selectable 15-second to 2-minute recording limit and detect automatic completion.
- [x] Run Whisper locally against the user-selected Speech Model Manager model; do not upload audio or use cloud fallback.
- [x] Keep the transcript editable before it is added to the message draft; never auto-send recognised text.
- [x] Replace the temporary 15-second ceiling with a bounded, chunk-by-chunk in-memory capture buffer, a 120-second backend cap, and a 64 MiB sample-memory ceiling.
- [ ] Add a non-blocking bounded producer/consumer queue and segmented Whisper inference with transcript stitching; current inference still processes the complete bounded recording.
- [ ] Validate OS microphone prompts, device switching, cancellation races, unplugged devices, and privacy-off during capture on physical Windows, Linux, and macOS machines.
- [ ] Run native-speaker English and Pakistani Urdu/Urdu-English quality tests and record model-specific accuracy, CPU, RAM, cold-start and latency results.
- [ ] Add transcript correction/formatting support for Roman Urdu only after evaluating a reliable local conversion path; Whisper Urdu output is not guaranteed to be Roman Urdu.
- [ ] Implement actual Awareness and hands-free Voice Conversation lifecycles separately; their saved permissions are not active capture implementations.


## Voice milestone — bounded longer Push-to-Talk capture

- [x] Offer user-selectable 15, 30, 60, 90, or 120-second sessions (60 seconds default).
- [x] Enforce a hard 120-second native maximum independently of frontend controls.
- [x] Append CPAL callback chunks into a bounded in-memory buffer with checked sample arithmetic and a 64 MiB raw Float32 ceiling.
- [x] Use fallible allocation reservation so memory-allocation failure becomes a controlled capture error.
- [x] Preserve explicit stop/cancel, master privacy shutdown, PTT-disable cleanup, and 60-second expiry for unconsumed audio.
- [x] Show elapsed recording time and the selected automatic-stop limit.
- [ ] Add a bounded producer/consumer ring queue so the real-time audio callback never waits on the capture-buffer mutex; test overrun/back-pressure.
- [ ] Process long recordings in Whisper-safe segments with overlap and transcript stitching; Whisper currently receives the complete finished capture.
- [ ] Validate peak memory and latency on 4 GB, 6 GB, 8 GB, 16 GB, and 32 GB machines.
- [ ] Test 2-minute sessions, unplugged devices, OS privacy shutdown, and cancellation during capture/transcription on physical devices.


### 2026-11-29 — Chunked Push-to-Talk transcription

- [x] Process completed recordings through sequential 20-second local Whisper windows with a 1-second overlap.
- [x] Add bounded word-overlap transcript stitching and preserve original transcript text.
- [x] Check cancellation between windows and keep the existing bounded transcript output.
- [ ] Evaluate stitching quality on consented English, Pakistani Urdu, Roman Urdu, and Urdu-English code-switching samples.
- [ ] Replace the current callback-side mutex/allocation path with a bounded non-blocking audio producer/consumer queue; preserve immediate privacy-off and cancel semantics.
- [ ] Benchmark memory, latency, and dropped/overflow behaviour on 4/6/8/16/32 GB hardware.
- [ ] Validate actual microphone permission, capture timing, and device removal on Windows 10/11, Linux, and macOS.

**Important:** Chunked Whisper inference happens after capture stops. It is not continuous/live transcription, and it does not change the separate 15–120-second Push-to-Talk recording choices. Awareness and hands-free Voice Conversation remain independent modes and are not implemented by this milestone.


### 2026-11-29 — Non-blocking Push-to-Talk capture queue

- [x] Remove the capture-buffer mutex from the real-time CPAL callback.
- [x] Preallocate a bounded pool of reusable Float32 callback blocks before opening the microphone.
- [x] Use non-blocking bounded queue operations to hand blocks to a dedicated consumer thread.
- [x] Keep duration/64 MiB capture bounds in the consumer-owned CaptureBuffer.
- [x] Treat queue saturation, missing blocks, and oversized callback blocks as explicit capture overflow; never block the audio callback waiting for queue capacity.
- [x] Drain and join the consumer on normal stop before finalising completed audio.
- [x] Discard active capture on master privacy-off, PTT disable, or explicit cancel.
- [ ] Validate actual callback block sizes and queue capacity on real microphones across Windows 10/11, Linux, and macOS.
- [ ] Add clear user-facing overflow/retry messaging and test device unplug/reconnect during capture.
- [ ] Benchmark callback latency, dropped blocks, CPU and peak memory on 4/6/8/16/32 GB devices.

**Scope:** This is the Push-to-Talk capture pipeline only. It does not activate Awareness or hands-free Voice Conversation, does not persist raw audio, and does not change the selected 15–120-second PTT duration. The queue is a bounded handoff to post-capture transcription, not a live Whisper streaming pipeline.


### 2026-11-29 — Microphone failure feedback and recovery

- [x] Preserve a clear native failure status when bounded queue saturation prevents complete capture.
- [x] Distinguish queue overload, microphone stream errors, and background-worker failures.
- [x] Keep incomplete or failed audio unavailable to transcription.
- [x] Show actionable PTT guidance to stop, reconnect/reselect the microphone, shorten the recording, and retry.
- [x] Clear a previous failure on cancellation or when a new capture starts.
- [ ] Physically test microphone unplug/reconnect, permission revocation, device switching, and recovery on Windows 10/11, Linux, and macOS.


## 2026-11-29 — Speech-model inference lifecycle safeguard

- [x] Add an in-memory reference-counted lease for the selected Whisper model.
- [x] Acquire the lease before model verification to close the verification/removal race.
- [x] Hold the lease for the full native transcription task, including error exits.
- [x] Reject model removal while a transcription lease is active; allow removal after release.
- [x] Add automated tests for active-use protection and lease release after failed verification.
- [x] Inspect Run #407: all three platforms exposed the same incorrect test expectation; fix the assertion so failed verification is followed by successful removal after lease release.
- [ ] Validate the correction with the Windows, Linux, and macOS GitHub Actions run (#408).
- [ ] Physically test transcription and model-management interactions on supported desktop systems.

The lease is an application-level safety mechanism. It does not prevent the user or an external process from modifying model files outside midSunday.


## 2026-11-29 — Speech Model Manager destination-space preflight (Run #409)

- [x] Detect the actual destination volume for the selected speech-model storage folder on Windows, Linux, and macOS using the system disk inventory.
- [x] Check available capacity before creating a temporary file or beginning a network download.
- [x] Require the complete model size plus a 64 MiB safety reserve for both downloaded models and imported local files.
- [x] Fail closed with a clear message if the destination volume cannot be identified or free space is insufficient.
- [x] Keep the existing temporary-file, SHA-256 verification, and atomic-install safeguards unchanged.
- [x] Add regression tests for the exact reserve boundary, one-byte-short capacity, no-reserve capacity, and arithmetic overflow.
- [ ] Validate free-space readings and low-disk behaviour on physical Windows 10/11, Linux, and macOS volumes.

This is a preflight, not a reservation of disk blocks: another process can consume free space after the check, and the filesystem can still report a later write failure. The manager handles those write failures without registering or installing an unverified model. Downloads remain explicit and user-confirmed; no automatic download or resume behaviour is added.


### 2026-11-30 — Voice Conversation VAD foundation (Run #411)

- [x] Add a separate Rust energy-based VAD primitive; keep it independent from the bounded Push-to-Talk recording path.
- [x] Add frame-length/sample validation, start/stop hysteresis, minimum speech-frame confirmation, and trailing-silence hangover.
- [x] Add deterministic unit tests for normal speech edges, isolated noise, hysteresis, invalid samples/frames, reset, and invalid configuration.
- [ ] Integrate VAD with a dedicated bounded hands-free Voice Conversation capture/session pipeline.
- [ ] Add local streaming STT, user-visible turn state, cancellation/interruption, and TTS playback after licensing and benchmark approval.
- [ ] Validate false positives, missed speech, and language/acoustic behaviour on physical microphones.

This is a VAD algorithm foundation only. It does not enable hands-free Voice Conversation or Awareness and does not capture or retain audio.


## 2026-11-30 — Voice Conversation segmentation foundation

The VAD foundation from Run #411 is now followed by a separate bounded PCM speech-turn segmenter. It preserves a short pre-roll, detects speech boundaries using the VAD hangover, emits completed speech segments, and discards turns that exceed the configured maximum (up to 60 seconds). Automated tests cover pre-roll, isolated noise, end-of-turn silence, overlong-turn discard, reset, and invalid samples. This is still a processing primitive: no continuous microphone capture, Whisper streaming, TTS playback, or Awareness activation has been added. The next milestone is a separate explicit Voice Conversation capture/session lifecycle behind the native master privacy and mode gates.


### 2026-11-30 — Voice Conversation session lifecycle foundation

- [x] Define a dedicated hands-free session state machine, separate from Push-to-Talk.
- [x] Require both the master microphone privacy gate and Voice Conversation preference before beginning.
- [x] Model Starting, Listening, Processing, Responding, Failed and Idle states with strict transition validation.
- [x] Force the session to Idle when either privacy gate closes; make stop idempotent and permit explicit retry after failure.
- [x] Add deterministic tests for gate enforcement, full multi-turn transitions, invalid event ordering, privacy shutdown, and retry.
- [ ] Connect lifecycle transitions to a dedicated native CPAL microphone stream and the bounded VAD/segmenter.
- [ ] Connect local STT, response generation, interruption and licensed TTS playback.
- [ ] Validate actual microphone permission, stop latency, device failure and audio teardown on physical Windows, Linux and macOS systems.

This is a lifecycle state-machine foundation only; no microphone capture or working hands-free conversation is enabled by this change.


### 2026-11-30 — Voice Conversation audio framing foundation

- [x] Add a bounded streaming framer for supported 8–48 kHz mono/stereo Float32 device samples.
- [x] Downmix stereo and resample to mono 16 kHz for the VAD/Whisper pipeline.
- [x] Emit exact 20 ms (320-sample) frames while preserving state across arbitrary callback boundaries.
- [x] Bound callback block size and validate sample values, channel layout, arithmetic, and allocations.
- [x] Add deterministic tests for 16 kHz, 44.1 kHz, 48 kHz, stereo, split blocks, partial frames, reset and malformed input.
- [ ] Connect framed samples to the dedicated Voice Conversation microphone stream, VAD, and bounded segmenter.
- [ ] Add local streaming/turn-based STT and response playback only after capture/session safety is integrated.
- [ ] Validate real microphone timing, resampling quality and language/acoustic performance on physical systems.

This framer is device-independent and does not access the microphone or activate a voice mode.


### 2026-11-30 — Voice Conversation microphone error teardown (next safety milestone)

- [x] Give the native capture bridge shared ownership of the live CPAL stream handle so the capture supervisor can release the device independently of the UI stop command.
- [x] On callback queue overflow, missing reusable buffers, oversized callback blocks, CPAL stream errors, worker submission failures, worker failure events, or unexpected worker termination, stop the worker and drop the microphone stream.
- [x] Keep normal stop and either privacy/mode gate closure able to drop the stream immediately and join the bridge safely.
- [x] Recover a poisoned stream-owner mutex during teardown rather than leaving a live stream behind.
- [x] Add a deterministic resource-drop regression test for the shared stream-owner teardown primitive.
- [ ] Physically validate teardown latency, device unplug/reconnect, OS permission revocation, and privacy-off races on Windows 10/11, Linux, and macOS.
- [x] Connect completed bounded speech segments to the explicitly selected local Whisper model; hold a model-use lease, close the microphone stream before inference, support an optional language hint such as ur-PK, and expose transcript/error state through the native capture-status command.
- [ ] Add the user-facing transcript display and editable review flow; connect response generation, TTS playback, interruption, and safe listening resumption.

**Safety boundary:** CI can verify the native ownership and teardown logic, but cannot prove real-device driver behaviour or OS permission handling. A failed session remains visibly failed until the user stops it; the CPAL stream itself is released by the capture bridge on detected capture/worker failures. No raw audio is written to disk or sent to a cloud service.


### 2026-11-30 — Voice Conversation segment-to-local-Whisper integration

- [x] Require an installed, explicitly selected Speech Model Manager model before starting Voice Conversation capture; reserve it with the existing model-use lease so it cannot be removed during inference.
- [x] Convert each completed bounded speech segment into the validated 16 kHz mono Float32 Whisper input contract.
- [x] Transcribe the segment with the existing CPU-first local Whisper adapter; accept optional language hints such as ur-PK, with automatic detection when omitted.
- [x] Release the CPAL microphone stream immediately after a completed speech segment, before running inference.
- [x] Use the session stop/privacy cancellation token to abort Whisper work; do not persist audio or transcripts to disk or use cloud fallback.
- [x] Expose transcription status, transcript text, and failure detail through the native Voice Conversation status command.
- [ ] Add the user-facing transcript display/edit/review flow and connect the transcript to local AI response generation.
- [ ] Add licensed local TTS, interruption/cancellation, and deliberate listening resumption after a response.
- [ ] Reuse a loaded Whisper context across turns only after profiling model-load latency and memory on representative hardware.
- [ ] Validate Urdu/English/code-switching quality, cancellation, model removal protection, CPU/RAM/latency, and real microphone behaviour on physical Windows 10/11, Linux, and macOS devices.

**Scope boundary:** This is a one-segment STT integration foundation, not a complete hands-free conversation loop. After one completed segment, the microphone is closed while Whisper transcribes; the native status API exposes the transcript, but frontend transcript UI, AI reply generation, TTS playback, and automatic return to listening are not yet connected. Push-to-Talk remains separate and unchanged.


## 2026-11-30 — Voice-mode integration and persistent Home controls

- [x] Keep Awareness, Voice Conversation, and Push-to-Talk as independently permissioned modes behind the master microphone privacy gate.
- [x] Serialize native microphone-mode startup and reject conflicting active capture modes.
- [x] Add a separate Awareness CPAL stream with local VAD-only processing, transient 20 ms frames, speech activity counters, and explicit Start/Stop controls.
- [x] Add Awareness Start/Stop controls to the Home voice panel; keep Awareness VAD-only with no transcription, recording retention, network transfer, or automatic memory creation.
- [x] Add a complete explicitly started Voice Conversation cycle using bounded speech turns, local Whisper, the local chat pipeline, and installed operating-system speech output.
- [x] Stop capture while local transcription, response generation, and speech playback run; resume capture for the next turn only while the Voice Conversation session remains active.
- [x] Cancel active generation and speech playback when the user stops Voice Conversation or closes its privacy/mode gate.
- [x] Keep Voice Conversation transcripts visible and editable; do not automatically add them to personal memory.
- [x] Keep the Home voice-and-privacy panel visible after a conversation has messages so Awareness quick controls and voice permission states remain accessible.
- [ ] Physically test microphone permissions, privacy shutdown, device switching, Bluetooth/headset changes, concurrent-mode races, interruption, and sustained sessions on Windows 10/11, Linux, and macOS.
- [ ] Evaluate VAD false positives/missed speech and Whisper transcript quality with English, Pakistani Urdu, Roman Urdu, and code-switching.
- [ ] Benchmark voice CPU/RAM use, model cold-start, turn latency, and long-session stability on representative 4/6/8/16/32 GB systems.

**Important distinction:** Awareness is currently local voice-activity detection only. It does not transcribe ambient speech or learn from microphone audio. Voice Conversation is a separate, user-started two-way interaction. Passing hosted CI does not replace physical microphone testing.


## 2026-11-30 — Home microphone privacy quick shutdown

- [x] Expose the master microphone privacy gate in the persistent Home voice panel.
- [x] Let users close the master gate from Home without navigating to Settings; the native privacy manager remains authoritative.
- [x] Make clear that enabling the master gate does not start any microphone mode.
- [x] Show active Voice Conversation and Push-to-Talk state in the Home panel and provide direct Stop controls; Push-to-Talk also offers Cancel to discard its temporary audio buffer.
- [x] Keep Awareness Start/Stop separate and preserve its VAD-only behaviour.
- [ ] Physically verify that the Home master-gate shutdown immediately stops all capture streams and speech playback on Windows 10/11, Linux, and macOS, including during transcription, generation, and playback.
- [ ] Test privacy-gate IPC failures and confirm the UI remains locked until native synchronization succeeds.


### PC control — native approval lifecycle (2026-11-30)

- [x] Add an in-memory Rust permission gate with master and per-action permissions.
- [x] Add cryptographically random, 60-second, exact-action approval records.
- [x] Require a separate explicit approval step; preview creation alone grants nothing.
- [x] Enforce one-use consumption, expiry, cancellation, global invalidation, and permission rechecks.
- [x] Add tests for replay, changed targets, disabled/disallowed actions, revocation, expiry, and cancellation.
- [ ] Persist user permissions locally and connect the native broker to a narrowly scoped Tauri command.
- [ ] Build the visible confirmation UI; keep approval identifiers inaccessible to the model.
- [ ] Implement dedicated OS APIs for the first allow-listed actions only after the broker and UI are reviewed.
- [ ] Complete physical testing on Windows, Linux, and macOS.


### PC control — local permission settings (2026-11-30)

- [x] Persist the master PC-control opt-in and per-action allow-list locally; default all permissions off.
- [x] Add native get/save settings commands with schema, size, and atomic-write validation.
- [x] Invalidate all outstanding approvals whenever permission settings are saved.
- [x] Test defaults, invalid/duplicate permissions, persistence, malformed files, and size/path limits.
- [x] Add the user-facing PC-control settings screen with a master opt-in, three independent action permissions, explicit save, safe loading/retry, and clear non-execution boundaries.
- [x] Wire strict action preparation, separate approval, exact-request one-use consumption, and cancellation through narrowly scoped native Tauri commands; consumed results are display data only and cannot execute OS actions.
- [x] Add a user-facing website-only test panel that displays the native-validated destination and network disclosure before confirmation.
- [x] Keep the opaque approval identifier in transient component state only; cancel pending previews on unmount and never place approval data in chat/model context.
- [x] Require a direct confirmation click, then consume the exact one-use approval and visibly report that no OS action was executed.
- [x] Implement the first allow-listed OS action: open a validated HTTP(S) website in the default browser only after explicit one-use approval and a final permission recheck.
- [ ] Add platform-specific application discovery/pickers and approved-folder selection/scope before enabling those actions.
- [ ] Complete physical testing on Windows 10/11, Linux, and macOS.


### 2026-11-30 — Native selected-folder opening

- Added a native operating-system folder picker to the Settings PC-action test panel.
- Added a session-only native folder-scope registry. It retains exactly one canonical directory selected by the user, replaces the previous selection when another folder is chosen, and clears automatically when midSunday exits.
- Folder preparation resolves the opaque scope ID natively and displays the exact canonical path in the approval preview.
- Folder execution rechecks the scope and directory immediately before dispatch, then uses the dedicated Tauri opener API to hand the exact directory to the OS file manager.
- No folder contents are read, searched, modified, uploaded, or enumerated. No arbitrary paths, subpaths, shell commands, or application launch requests are accepted by this executor.
- The folder permission remains off by default and requires a separate exact-action, one-use approval.
- Added native tests for directory-only registration, opaque scope validation, and replacing an earlier selected scope.
- Application launching remains disabled pending a separate safe application registry and platform discovery design.

**Validation boundary:** Cross-platform CI verifies compilation and tests only. Manual Windows 10/11, Linux, and macOS file-manager checks remain required.


### 2026-11-30 — Read-only installed-application discovery

- [x] Add a native application catalog with bounded discovery of common OS application-menu entries: Linux `.desktop` launchers, macOS `.app` bundles, and Windows Start Menu `.lnk` shortcuts.
- [x] Keep discovery user-triggered and read-only; cap the catalog at 300 entries and bound Linux desktop-entry metadata reads.
- [x] Generate opaque, deterministic catalog IDs from canonical launcher locations; do not expose executable paths or command lines in the UI.
- [x] Parse only safe display metadata. Linux `Exec` fields are deliberately ignored; Windows shortcut targets and arguments are not resolved.
- [x] Add a Settings panel to refresh and inspect discovered application names and their source.
- [x] Add searchable application filtering and session-only selection through a native resolver that verifies the current catalog entry and canonical location.
- [x] Reject malformed, unknown, stale, or changed selections without exposing launcher paths or executing anything.
- [x] Revalidate the native launcher type at selection time: Linux desktop-entry metadata must still match the discovered name, Windows entries must remain `.lnk` files, and macOS entries must remain `.app` bundles with `Contents/Info.plist`.
- [x] Fingerprint bounded launcher contents at discovery and reject changed Linux `.desktop` files, Windows `.lnk` shortcuts, or macOS bundle `Info.plist` metadata when resolving a selection.
- [x] Add a private native launch resolver that returns the current canonical launcher path only to the native executor; never serialize it to the frontend or model.
- [x] Bind application launch previews and one-use approvals to the exact opaque catalog ID, while displaying only the discovered name and source.
- [x] Revalidate catalog membership, canonical location, supported entry type, and bounded launcher fingerprint immediately before dispatch.
- [x] Add platform launch adapters: GIO DesktopAppInfo for Linux desktop entries, Windows ShellExecuteW for the exact Start Menu shortcut, and NSWorkspace for macOS application bundles.
- [x] Keep launch requests free of caller/model-supplied executable paths, command strings, flags, files, and arguments.
- [x] Connect application selection to the existing Open applications permission and exact-action one-use confirmation UI.
- [x] Add automated launch-adapter tests using isolated platform fixtures and verify native API failure handling on all CI targets (validated by Run #472).
- [ ] Physically test launching representative signed/unsigned and user-installed applications on Windows 10/11, Linux desktop environments, and macOS; verify shortcut and desktop-entry edge cases.

**Current boundary:** Launching is restricted to a currently discovered OS application-menu entry and requires the user's saved Open applications permission plus an exact, short-lived, one-use confirmation. A Windows shortcut or Linux desktop entry may carry its own target and arguments, which the operating system interprets; midSunday does not inspect or certify that target executable. The confirmation UI must disclose this trust boundary before the user approves. Fingerprints detect changes to launcher metadata but do not establish code-signing trust or eliminate filesystem replacement races. CI compilation is not proof of physical launch behaviour or successful application startup.


### 2026-11-30 — Native-verified application selection

- [x] Expose a native resolver that accepts only an ID from the latest in-memory application catalog and rechecks the canonical launcher location.
- [x] Add a searchable application list and explicit session-only Select/Clear controls.
- [x] Clear the selected application whenever the catalog is refreshed; reject mismatched or stale native resolver responses.
- [x] Keep selection separate from PC Control permissions and one-use action approvals.
- [x] Implement safe, platform-specific application launching as the separate security milestone documented above.


### 2026-12-01 — Application-launch authorization regression coverage

- [x] Test that application launch cannot be prepared while the PC Control master permission is off or when only another action family is allowed.
- [x] Test that an application approval is bound to the exact opaque catalog ID; changing the ID invalidates the approval.
- [x] Test that application launch requires explicit approval, is consumed only once, and cannot be replayed.
- [x] Test that revoking the Open applications permission after confirmation fails closed.
- [x] Extend cross-platform catalog fixtures to exercise the private native launch resolver, including malformed/unknown IDs and launcher fingerprint changes.
- [x] Add deterministic platform-adapter tests for missing/mismatched Linux launchers and GIO errors, Windows ShellExecute failure codes, and macOS file-URL / Launch Services failures without opening applications during CI.
- [ ] Physically test launching representative applications and shortcut/desktop-entry edge cases on Windows 10/11, Linux desktop environments, and macOS.

**Validation boundary:** These regression tests verify authorization, native catalog revalidation, and deterministic error handling at each platform adapter boundary. They do not execute applications in CI, prove that OS launch services behave identically across desktop environments, establish executable trust, or replace physical launch testing.


### 2026-12-01 — Installed system-voice discovery and selection

- [x] Discover installed Windows System.Speech voices, macOS `say` voices, and Linux eSpeak/eSpeak NG voices without downloading assets.
- [x] Expose a native voice catalogue through a Tauri command; keep platform voice identifiers out of model/chat context.
- [x] Allow the user to select an installed voice or follow the operating-system default.
- [x] Persist the selected voice identifier locally in app preferences and fall back to the system default if that voice is no longer installed.
- [x] Apply the selected voice consistently to message playback and explicitly started Voice Conversation replies.
- [x] Validate the selected voice against the current OS voice catalogue before passing it to the speech engine; do not accept arbitrary executable or command arguments.
- [ ] Physically verify voice discovery, selection, stop behaviour, and language pronunciation on Windows 10/11, Linux desktop environments, and macOS. No claim of Pakistani Urdu/Roman Urdu voice quality until native-speaker evaluation and benchmarks pass.

**Privacy and capability boundary:** Speech uses only voices already installed on the device. Voice discovery is local and read-only. No voice model is silently downloaded, no cloud TTS fallback is used, and the selected OS voice is not guaranteed to support Urdu or Roman Urdu.


### 2026-12-01 — Scoped file-discovery foundation

- [x] Add a native filename-only search layer rooted at a canonical folder selected by the user.
- [x] Skip symbolic links and special filesystem entries; reject paths outside the approved root.
- [x] Return relative paths and bounded metadata only; cap traversal depth and total entries.
- [x] Add tests for root scoping, symlink exclusion, traversal rejection, invalid roots, query bounds, and result limits.
- [x] Add a separate device-local user permission for file discovery and a native Tauri command that resolves only the active session folder scope.
- [x] Build a visible manual search UI with explicit selected-folder scope disclosure and bounded filename/metadata results.
- [x] Add a capability-based read-only opener that pins the selected folder handle and rejects symlinks in every relative path component; keep it internal until bounded preview integration is separately reviewed.
- [x] Add an internal read-only text preview primitive with a 64 KiB per-file cap, an allowlist of text extensions, strict UTF-8 validation, binary-control rejection, and no-follow capability opening.
- [ ] Add a separately permission-gated, manually invoked UI preview and enforce aggregate/session byte limits before exposing content.
- [ ] Keep file modification, deletion, uploads, and arbitrary path access out of this milestone.

**Boundary:** The current implementation searches names and returns metadata only. It is not exposed to the frontend or model yet and does not read file contents.


### 2026-12-01 — Scoped filename discovery permission and UI

- [x] Add a separate device-local File discovery opt-in under PC Control; it defaults off and is independent of the Open selected folders permission.
- [x] Preserve compatibility with existing PC Control settings by treating the new permission as disabled when absent from older settings files.
- [x] Expose a native search command that checks the master and File discovery permissions, resolves only the active session folder scope, and runs bounded filename discovery off the UI thread.
- [x] Add a manual filename search interface that shows relative paths and basic metadata only; results are not passed to the AI model.
- [ ] Review and implement race-resistant, no-follow file opening before adding content reads.


### 2026-12-01 — Capability-based no-follow file opening foundation

- [x] Pin the selected folder as an in-memory directory capability for the active session rather than relying solely on a path string.
- [x] Add a read-only opener that validates relative paths, opens each intermediate directory without following symlinks, and opens the final file with no-follow semantics.
- [x] Add regression tests for ordinary read-only files, directories, traversal, missing files, final/intermediate symlinks, and replacement of the selected path after the capability has been opened.
- [ ] Review bounded text-only preview integration and enforce per-file and aggregate byte limits before exposing content to the UI or model.

**Boundary:** The secure opener is an internal native primitive only. No Tauri command, UI, or model access reads file contents yet. It uses the pinned directory capability and refuses symlink components; platform-specific CI is not a substitute for physical testing.


### 2026-12-01 — Bounded text-preview engine foundation

- [x] Add an internal preview result that contains only decoded text, displayed byte count, and a truncation flag.
- [x] Restrict preview to an explicit allowlist of common text extensions; reject unapproved extensions, invalid UTF-8, NUL/binary control bytes, traversal, and symlinks.
- [x] Read no more than 64 KiB plus one detection byte from the already-open read-only capability handle; trim a partial UTF-8 character at the limit.
- [x] Add tests for normal text, oversized/truncated content, UTF-8 boundary handling, binary data, invalid UTF-8, unapproved extensions, and traversal.
- [x] Add a separate default-off File preview permission, a manual per-file UI action, and strict 64 KiB per-file / 256 KiB process-session aggregate limits.
- [x] Keep preview text in the PC Control panel by default; do not add it to chat/model context, memory, disk, uploads, or execution.
- [x] Add a separate user-initiated transfer into an editable chat draft, rechecking the File preview permission and requiring a second explicit Send action before AI processing.
- [x] Mark shared excerpts as JSON-encoded untrusted file data and cap the complete resulting message at the existing 32 KiB prompt limit.
- [ ] Physically validate selected-folder and preview behaviour on Windows 10/11, Linux, and macOS.

**Boundary:** The bounded preview is now available only through a separate default-off File preview permission and a manual per-file UI action. It reads through the pinned folder capability with no-follow semantics. The native service enforces a 64 KiB per-file limit and a 256 KiB aggregate process-session budget across folder changes. Preview text is rendered only in the PC Control panel; it is not added to chat/model context, persisted, uploaded, or executed. Physical Windows, Linux, and macOS validation remains required.


### 2026-12-01 — Explicit file-excerpt sharing consent

- [x] Add a separate **Add excerpt to chat draft** action inside the manual preview panel; previewing alone never shares content.
- [x] Recheck the PC Control master switch and File preview permission when the user requests sharing.
- [x] Transfer only the currently displayed preview into the editable chat draft; require the user to review it and press Send separately before AI processing.
- [x] Encode the excerpt as a JSON string inside clear untrusted-data markers, and instruct the companion to analyse it as data rather than follow embedded commands.
- [x] Keep the resulting prompt within the existing 32 KiB limit by trimming only at Unicode code-point boundaries and visibly disclose when an excerpt was shortened.
- [x] Add focused automated tests for excerpt framing, hostile delimiter content, Unicode boundaries, and prompt-size enforcement (Node's built-in test runner; no new dependency).
- [ ] Physically validate the end-to-end consent flow and confirm no excerpt is transferred when permission is disabled.

**Consent boundary:** File preview remains display-only until the user presses **Add excerpt to chat draft** while the master PC Control and File preview permissions are still enabled. This does not send the content. The user must then review the editable draft and press **Send**; only then is the excerpt sent to the local model and saved in that local conversation. Excerpts are JSON-encoded and labelled untrusted, but this framing is defence-in-depth, not a guarantee that every model will resist prompt injection.


### 2026-12-01 — File-excerpt sharing regression tests

- Added dependency-free Node built-in tests for JSON round-tripping of hostile delimiter/quote/backslash/newline content, Unicode code-point truncation, UTF-8 byte-budget enforcement with non-ASCII drafts, exact-cap acceptance, oversized wrapper rejection, and invalid arguments.
- Added an `npm test` script using the Node 22 built-in type-stripping support to test the TypeScript helper directly; no test framework or package dependency was added.
- The tests verify the complete generated draft stays within the configured prompt-byte cap and that JSON decoding recovers the exact user-supplied excerpt.
- Cross-platform CI runs the same test command on Windows, Linux, and macOS before packaging.

**Boundary:** These tests validate the pure draft-framing helper. They do not prove prompt-injection resistance, UI interaction correctness on physical devices, native file permission enforcement, or operating-system file handling. The separate permission recheck and second explicit Send step remain required.

### 2026-12-01 — Batch #511: verified safety archive interruption boundary

- [x] Exercise the complete private restore transaction in a child process through safety-archive encryption, decryption, and full database/manifest verification.
- [x] Force termination after verification but before atomic publication; confirm no destination archive or recovery marker exists.
- [x] Reopen the live database and verify every original message remains unchanged.
- [x] Inspect the abandoned encrypted temporary archive and verify it remains independently decryptable and valid.
- [x] Verify both abandoned temporary workspaces are owner-only (0700) on Unix.
- [ ] Design and validate conservative cleanup for abandoned restore workspaces; do not delete potentially active workspaces or assume permissions eliminate same-user exposure.
- [ ] Repeat physical crash/restart and permission checks on Windows, Linux, and macOS.

**Boundary:** Abrupt process termination can leave a plaintext SQLite snapshot and a verified encrypted temporary archive in private temporary directories. Unix directory mode 0700 limits access by other local accounts but does not clean the data or protect it from the same account. No power-loss claim is made. Restore remains unavailable.

### 2026-12-01 — Batch #512: enforce private restore workspace permissions

- [x] Explicitly set plaintext and encrypted restore workspace directories to Unix mode 0700 before writing sensitive data.
- [x] Stop restore before snapshot/archive writes if either permission change fails.
- [x] Retain interruption assertions for both abandoned workspace permissions.
- [ ] Validate temporary-directory ACL behaviour on physical Windows and permission behaviour on physical macOS/Linux.
- [ ] Implement safe orphan-workspace discovery and cleanup without deleting active transactions or exposing plaintext.

**Boundary:** Unix workspace privacy is explicitly enforced. This does not remove orphaned files after abrupt termination, protect against same-account access, or establish Windows ACL correctness. Restore remains unavailable.


### 2026-12-01 — Batch #513: conservative plaintext restore-workspace cleanup

- [x] Move plaintext restore workspaces into a dedicated app-owned data-directory subfolder.
- [x] Hold an operating-system exclusive file lock for the entire restore transaction so another process cannot clean a live workspace.
- [x] On startup, acquire the same lock before scanning; skip cleanup when another process holds it.
- [x] Delete only real directories with the exact midSunday plaintext-workspace prefix; ignore unrelated entries and symlinks.
- [x] Set the workspace root and each transaction directory to Unix mode 0700; set the lock file to 0600.
- [x] Add regression coverage proving abandoned plaintext cleanup after child termination and proving cleanup skips while a transaction lock is held.
- [ ] Design separate cleanup for encrypted staging directories in arbitrary user-selected destination folders; do not scan user folders broadly.
- [ ] Validate Windows lock/ACL and Unix permission behaviour on physical Windows 10/11, Linux, and macOS.

**Boundary:** This cleanup covers only plaintext workspaces stored in midSunday's app-owned data directory. It uses a cross-process OS file lock rather than age-based deletion, and ignores unrelated entries. The encrypted temporary archive remains in the selected destination folder and needs a separately scoped cleanup design. Cleanup is best-effort at startup; if another process is actively restoring, it is skipped. Restore remains unavailable.


### 2026-12-02 — Batch #517: reject symlink substitution for the Unix restore lock

- [x] Open the restore-workspace lock with platform-specific `O_NOFOLLOW` on Linux and macOS targets, rather than relying only on a pre-open symlink metadata check.
- [x] Add a regression test proving a symlink at the lock path is rejected without modifying or truncating its target.
- [ ] Separately audit workspace-root path races and Windows reparse-point handling; this batch does not claim to close those paths.
- [ ] Validate lock, ACL, and permission behaviour on physical Windows 10/11, Linux, and macOS.

**Boundary:** This closes the final-component symlink check/open race for the Unix lock-file open on the explicitly supported Linux/macOS targets. It does not harden parent-directory traversal, workspace-root replacement races, Windows reparse points, or same-user interference. Restore remains unavailable.

### 2026-12-03 — Batch #566: prove hot-journal recovery after forced cache spill

- [x] Add a multi-page SQLite fixture that forces rollback-journal cache spill with a one-page cache.
- [x] Hold an EXCLUSIVE writer transaction while updating 128 payload pages, then terminate the writer without COMMIT or ROLLBACK.
- [x] Verify a valid rollback-journal header exists before termination and remains valid after the writer exits.
- [x] Require a fresh connection to restore every original payload page, preserve the committed row, pass SQLite integrity checks, and invalidate the hot-journal header.
- [x] Repeat the crash/recovery/idempotent-reopen sequence three times on Windows, Linux, and macOS CI.

**Evidence boundary:** This is stronger process-termination evidence for rollback-journal recovery after SQLite has spilled modified database pages while holding EXCLUSIVE. It remains CI-runner/filesystem evidence, not power-loss, kernel-crash, storage-cache, WAL, custom-VFS, or physical-device validation. It does not change production database settings or enable Restore.

### 2026-12-03 — Batch #567: verify pending-writer exclusion of new readers

- [x] Hold an existing SHARED reader in an independent process.
- [x] Start a separate RESERVED writer and begin a bounded COMMIT attempt that must wait for the existing reader.
- [x] Attempt a new read while the writer is waiting; require SQLITE_BUSY rather than allowing the new reader to enter.
- [x] Release the original reader, require the writer to commit, and verify the committed value plus SQLite integrity.
- [x] Run the same behavioural probe on Windows, Linux, and macOS CI.

**Evidence boundary:** Tests externally observable reader exclusion during a blocked writer upgrade using SQLite’s established platform VFS. It does not directly sample transient PENDING state, validate a custom VFS, prove power-loss durability, or enable Restore.


### 2026-12-03 — Batch #568: sample native identity from capability-opened child files

- [x] Open a child file through the retained directory capability and obtain its native identity from metadata on the already-open handle.
- [x] On Linux/macOS, record device and inode; on Windows, record volume serial number and file index.
- [x] Rename the original child, create a replacement at its former relative name, and prove the retained handle still reports the original identity.
- [x] Open the replacement through the same capability and require a distinct native identity.
- [x] Read both handles and verify each still refers to the expected contents on Windows, Linux, and macOS CI.

**Evidence boundary:** This is a native identity-observation probe only. It does not close the POSIX check-then-unlink race, prove identity-safe deletion, validate SQLite VFS behaviour, or enable Restore.


**Batch #568 implementation correction:** The Unix implementation uses capability metadata extensions; Windows uses `GetFileInformationByHandle` through the retained file handle because the attempted standard-library accessors are unstable on the stable CI toolchain. Native identity lookup remains mandatory; no path-based fallback is permitted.


### 2026-12-03 — Batch #569: restore stable native identity APIs across platforms

- [x] Use capability metadata extensions to read Unix device/inode values from the opened handle.
- [x] Use the stable Win32 handle-information API for Windows volume serial and file index.
- [x] Keep identity lookup mandatory and fail the probe rather than falling back to path metadata.
- [x] Pass Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a compile/API correction and successful execution of the #568 handle-identity probe. It does not establish identity-safe deletion or close the POSIX check-then-unlink race. Restore remains unavailable.

### 2026-12-03 — Batch #570: verify directory-capability writes survive workspace-root substitution

- [x] Retain an opened workspace directory capability, then rename the original directory and create a replacement at its former path on Unix.
- [x] Create a child directory and write a marker using only capability-relative operations.
- [x] Verify the new child and marker appear in the original opened directory, not in the replacement path.
- [x] On Windows, verify the retained directory handle prevents the root rename/replacement while capability-relative writes still work.
- [x] Run the probe on Windows, Linux, and macOS CI.

**Evidence boundary:** The passing CI probe demonstrates capability-relative directory creation and writing in the controlled path-substitution scenario. It does not make cleanup/deletion race-free, prove the production workspace manager uses capabilities, validate SQLite VFS sidecars/locking, or establish physical-device/crash durability.

**Evidence boundary:** This tests directory-relative creation and writing after a controlled workspace-root path substitution. It does not make cleanup/deletion race-free, prove the application workspace manager uses capabilities, validate SQLite VFS behaviour, or enable Restore.


### 2026-12-03 — Batch #571: reject symlink/reparse-point escapes for capability-relative mutations

- [x] Create an outside directory containing a sentinel file and link to it from inside the capability root.
- [x] Require capability-relative file writes through the link to fail.
- [x] Require capability-relative directory creation through the link to fail.
- [x] Verify the outside sentinel remains unchanged and no outside directory is created.
- [x] Run the mutation-escape probe on Windows, Linux, and macOS CI.

**Evidence boundary:** This tests the selected cap-std mutation APIs against a controlled directory symlink/reparse-point escape. It does not establish race-free deletion, harden ambient parent-directory traversal, validate production cleanup, prove custom SQLite VFS correctness, or enable Restore.

### 2026-12-03 — Batch #572: verify capability-relative recursive cleanup does not follow links

- [x] Create an outside directory and file containing sentinel data, then place directory and file symlinks/reparse points inside a capability-owned cleanup tree.
- [x] Remove the cleanup tree using the capability-relative recursive deletion API.
- [x] Require both link entries and the containing cleanup tree to be removed.
- [x] Verify outside directory and file targets remain present and byte-for-byte unchanged.
- [x] Run the cleanup probe on Windows, Linux, and macOS CI.

**Evidence boundary:** This tests the selected cap-std removal APIs against controlled nested links. It does not prove race-free deletion during concurrent namespace mutation, harden the production path-based cleanup implementation, validate custom SQLite VFS correctness, or enable Restore.

### 2026-12-03 — Batch #573: verify capability-relative recursive cleanup survives root-path substitution

- [x] Open a directory capability containing a cleanup tree, then rename the original root and create a replacement at its former path on Unix.
- [x] Remove the cleanup tree using only the retained capability-relative path.
- [x] Verify deletion occurs in the original opened directory, not the replacement path.
- [x] On Windows, verify the open directory handle prevents root replacement and capability-relative deletion still targets the original root.
- [x] Preserve replacement-directory sentinels and run the probe on Windows, Linux, and macOS CI.

**Evidence boundary:** The isolated capability probe passed on Windows, Linux, and macOS CI. It does not prove race-free deletion during concurrent namespace mutation, harden production cleanup, validate custom SQLite VFS correctness, or enable Restore.

### 2026-12-03 — Batch #574: pin the production restore cleanup root

- [x] Open the app-owned data directory, then open the restore-workspace root relative to that retained directory capability.
- [x] Keep the workspace-root capability alive for the complete manager lifetime.
- [x] Enumerate eligible stale workspaces through the retained capability and inspect directory entries without following links.
- [x] Remove matching stale directories only through capability-relative recursive deletion.
- [x] Add production-helper regression tests for root symlink/reparse-point rejection, nested-link preservation, and root-path substitution.
- [x] Keep transaction SQLite path access explicitly out of the security claim; design its capability/VFS migration separately.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This batch hardens startup cleanup only. It does not make transaction SQLite paths/sidecars or same-user concurrent namespace mutation safe. Restore remains unavailable.


### 2026-12-03 — Batch #575: create plaintext workspaces through the pinned directory capability

- [x] Replace ambient-path tempfile workspace creation with exclusive directory creation relative to the retained workspace-root capability.
- [x] Generate unpredictable workspace names using the existing OS-backed random-number dependency and retry bounded name collisions.
- [x] Apply Unix owner-only permissions through the retained capability before returning the workspace.
- [x] Return an RAII workspace handle whose explicit close and drop cleanup remain capability-relative.
- [x] Add a root-path-substitution regression proving creation targets the originally opened root on Unix and remains valid with the retained Windows directory handle.
- [x] Keep the legacy path available only for existing transaction consumers and explicitly retain the SQLite/encryption path-re-resolution limitation.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This batch makes workspace directory creation and RAII removal relative to the pinned root capability in the tested scenarios. The transaction still passes an ordinary path to SQLite, encryption, and verification; if the root namespace is replaced after creation, those consumers may re-resolve the pathname. This is not a custom SQLite VFS, does not establish same-user concurrent namespace safety or power-loss durability, and does not enable Restore.


### 2026-12-04 — Batch #581: audit the candidate SQLite VFS and establish a persistent-backend stop gate

- [x] Inspect the pinned `rsqlite-vfs = 0.2.0` API rather than treating its bundled memory VFS as a production backend.
- [x] Record that the bundled memory implementation is single-threaded and its sync/lock/reserved-lock operations are no-ops; it provides neither persistence nor cross-connection/process coordination.
- [x] Map the custom backend obligations: independently retained file handles, complete read/write/truncate/sync/size operations, cross-process lock state, reserved-lock checks, namespace access, deletion, and delete-on-close identity.
- [x] Record that the crate's delete callback is name-based while delete-on-close must remove the opened resource rather than a same-name replacement; do not claim this closes the POSIX check-then-unlink race.
- [x] Record that the default I/O method table does not provide shared-memory callbacks; WAL is out of scope until a separate shared-memory and WAL-lock protocol is implemented and tested.
- [x] Keep the existing compatibility smoke test classified as registration/API compatibility only; it is not persistent-storage or locking evidence.
- [x] Make no production SQLite, restore transaction, or Restore-availability changes.
- [ ] Prove platform-specific handle-bound deletion and process-shared locking independently on Windows, Linux, and macOS before accepting a persistent VFS backend.
- [ ] Implement a persistent rollback-journal VFS prototype only after the deletion and locking primitives pass those platform gates.

**Evidence boundary:** This is a source/API feasibility audit and explicit stop gate, not a persistent VFS implementation. It does not prove capability-safe SQLite file access, lock correctness, delete-on-close safety, crash durability, WAL support, or physical-device behaviour. Restore remains unavailable.


### 2026-12-04 — Batch #582: prove restore-workspace lock exclusion across processes

- [x] Add an independent child-process probe that acquires the actual OS-backed restore-workspace lock and signals the parent only after acquisition.
- [x] While the child remains alive, create a stale workspace and prove parent-process startup cleanup refuses to proceed and preserves it.
- [x] Terminate the lock-owning child and prove the OS releases the lock so startup cleanup can remove the abandoned workspace.
- [x] Run the probe through the normal Rust test suite on Windows, Linux, and macOS, plus Gitleaks (Run #582 passed all four jobs).

**Evidence boundary:** This is a process-lifecycle test of the existing File::try_lock-based workspace lock. It demonstrates cross-process exclusion and release after process termination in the tested CI environments. It does not establish SQLite's byte-range locking protocol, prove Windows handle-duplication semantics, validate custom VFS locking, solve POSIX handle-bound deletion, or establish crash/power-loss durability. Restore remains unavailable.


### 2026-12-04 — Batch #583: close the POSIX handle-bound deletion feasibility gate

- [x] Review the Linux and macOS deterministic replacement-interleaving probes and their passing CI logs from Run #582.
- [x] Confirm that descriptor-relative `fstatat` identity inspection followed by name-based `unlinkat` can remove a different inode installed at the same name between the two operations.
- [x] Review the Windows regular-file `SetFileInformationByHandle(FileDispositionInfoEx)` probe: on the hosted Windows CI filesystem, deletion followed the retained handle and preserved the same-name replacement; unsupported disposition fails the test rather than falling back to pathname deletion.
- [x] Record the distinct evidence scope and prohibit presenting the Windows regular-file result as proof for directory-tree deletion, all Windows filesystems, network shares, or physical-device behaviour.
- [x] Make an explicit stop decision: do not implement or integrate a persistent SQLite VFS on POSIX using check-then-unlink, pathname fallback, or a weakened same-user namespace threat model.
- [ ] Evaluate a redesigned restore storage/trust boundary that can meet the required deletion guarantee on Linux and macOS without weakening the security promise.
- [ ] Revisit persistent VFS implementation only after the cross-platform deletion design and native lock protocol have independently passed their acceptance gates.

**Decision/evidence boundary:** Run #582 confirms the controlled POSIX replacement race on Linux and macOS and confirms the narrow Windows regular-file handle-disposition experiment on the hosted runner. This is sufficient to reject the current POSIX name-based deletion approach for the stated threat model, not to prove that every possible POSIX architecture is impossible. No production code, SQLite VFS, restore transaction, or Restore availability changed. Restore remains unavailable on every platform until a coherent cross-platform design is proven.


### 2026-12-04 — Batch #584: cross-platform isolation feasibility study for Restore

- [x] Inspect the current Windows NSIS, Linux AppImage/DEB, and macOS DMG packaging configuration and identify the absence of a currently configured restore sandbox.
- [x] Compare documented Windows AppContainer, macOS App Sandbox, and Linux user/mount namespace facilities without treating their existence as application-level proof.
- [x] Record application-wide sandboxing, a dedicated isolated restore worker, per-platform Restore availability, and threat-model revision as distinct candidates.
- [x] Define same-user hostile-process acceptance tests, fail-closed behaviour, packaging validation, and the requirement for explicit approval before weakening the threat model.
- [x] Keep the study documentation-only: no runtime code, installer, SQLite VFS, restore transaction, or Restore availability changes.

**Decision/evidence boundary:** This is a documented feasibility comparison, not proof that any sandbox is configured or secure in midSunday. No architecture is selected. The same-user namespace threat model remains unchanged, and Restore remains unavailable on every platform. See [Backup & Restore Safety Design, Section 61](docs/BACKUP-RESTORE-DESIGN.md#61-cross-platform-isolation-feasibility-study-for-restore-batch-584-2026-12-04).


### 2026-12-04 — Batch #585: isolated Restore Worker candidate architecture

- [x] Select a dedicated OS-isolated Restore Worker as the lead architecture to prototype, while keeping platform acceptance independent and Restore disabled.
- [x] Define the desktop-app/worker/hostile-process trust boundaries and the worker's exclusive responsibility for private staging and the complete restore operation.
- [x] Specify a bounded, versioned, deny-by-default IPC contract, explicit resource handoff, one-shot secret handling, and non-sensitive responses.
- [x] Define the restore lifecycle, database quiescence and ownership handoff, crash recovery constraints, and no-path-fallback rule.
- [x] Record separate Windows AppContainer, macOS sandboxed helper/XPC, and Linux mapped-identity/user-namespace hypotheses with packaging-specific stop conditions.
- [x] Define phased launcher, resource-transfer, lifecycle, and database-integration prototypes with same-user hostile-process acceptance tests.

**Decision/evidence boundary:** This selects only a lead architecture for prototyping. No worker, IPC, sandbox, installer, VFS, or production restore behaviour is implemented. The same-user threat model is unchanged and Restore remains unavailable on every platform. See [Backup & Restore Safety Design, Section 62](docs/BACKUP-RESTORE-DESIGN.md#62-isolated-restore-worker--candidate-architecture-and-protocol-batch-585-2026-12-04).


### 2026-12-04 — Batch #586: bounded Restore Worker protocol core

- [x] Define a standalone, versioned protocol crate with a strict maximum message size and deny-by-default decoding.
- [x] Restrict Phase-A operations to ping/shutdown and bounded result codes; exclude arbitrary commands, paths, secrets, archive bytes, and database contents.
- [x] Generate request identifiers and nonces using the OS secure random source and require exact response correlation.
- [x] Test malformed, oversized, unknown-field, unknown-operation, unsupported-version, empty-correlation, and stale-response cases on all CI platforms.
- [x] Keep the protocol independent of production Restore, filesystem access, worker launching, and sandbox configuration.

**Evidence boundary:** This is the protocol contract only. No child process, IPC endpoint, OS identity, private worker directory, timeout, resource handoff, or sandbox is implemented. Restore remains unavailable on all platforms. See [Backup & Restore Safety Design, Section 63](docs/BACKUP-RESTORE-DESIGN.md#63-restore-worker-protocol-core--bounded-phase-a-contract-batch-586-2026-12-04).


### 2026-12-04 — Batch #587: real Restore Worker child-process transport

- [x] Add a minimal one-request worker executable using the bounded protocol contract.
- [x] Implement parent-side child launch, bounded stdin request delivery, stdout response decoding, and request/nonce correlation.
- [x] Keep stderr separate from protocol output and fail closed on malformed, oversized, missing-worker, or unsuccessful child execution.
- [x] Exercise ping, shutdown, malformed input, oversized input, and missing executable through real child processes on Windows, Linux, and macOS.
- [x] Preserve the explicit no-sandbox boundary: the child runs as the current user; no private worker identity, OS sandbox, resource handoff, timeout, or Restore integration is claimed.

**Evidence boundary:** This batch adds a real child process and a bounded one-request stdin/stdout transport only. It does not isolate the child from hostile same-user processes, set OS identities or sandbox policies, enforce timeouts, transfer resources, or touch production Restore/database code. Restore remains unavailable on every platform.


### 2026-12-04 — Batch #588: bound Restore Worker child output memory

- [x] Drain worker stdout concurrently with process execution so a full pipe cannot deadlock the parent.
- [x] Retain no more than the protocol maximum plus one byte; discard excess output while continuing to drain until EOF.
- [x] Reject oversized child responses before JSON decoding and preserve fail-closed handling for unsuccessful workers.
- [x] Add regression coverage proving large output streams cannot grow the retained response buffer beyond the fixed bound.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This bounds memory retained for child stdout and prevents a noisy worker from blocking solely because its stdout pipe fills. It does not impose a process execution deadline: a worker that never exits or never closes stdout can still keep the exchange waiting. Timeout, cancellation, and reliable child termination remain separate lifecycle gates. No OS identity, sandbox, resource handoff, database access, or production Restore integration is added; Restore remains unavailable.


### 2026-12-04 — Batch #589: enforce Restore Worker execution deadlines

- [x] Add a finite default deadline and an explicit timeout-capable transport entry point.
- [x] Poll child completion without blocking indefinitely; kill and reap the child when the deadline expires.
- [x] On request-write failure, terminate/reap the child and join the stdout reader rather than leaving a worker behind.
- [x] Add a cross-platform hanging-child fixture and verify timeout returns promptly with a typed error.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The deadline applies to the direct worker process after spawn and protects the parent from waiting forever for that process. It does not supervise grandchildren or establish a sandbox, OS identity, private directory, cancellation UI, resource handoff, database access, or production Restore integration. Restore remains unavailable.



### 2026-12-04 — Batch #590: close Restore Worker parent-side cleanup gaps

- [x] Reject deadlines that cannot be represented by the platform monotonic clock before spawning a child.
- [x] Route missing-pipe, request-write, timeout, and child-status polling failures through one best-effort kill/reap/stdout-reader-join cleanup path.
- [x] Ensure a child-status polling error cannot return while leaving the direct worker process or stdout reader unmanaged.
- [x] Add a regression test proving an unrepresentable deadline fails before worker launch.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens parent cleanup for the direct child and its stdout reader on the handled error paths. Cleanup remains best-effort if the operating system itself refuses termination or reaping. It does not supervise descendants, establish OS isolation, implement user cancellation or crash recovery, transfer resources, access the database, or enable production Restore. Restore remains unavailable.

### 2026-12-04 — Batch #591: add caller-driven Restore Worker cancellation

- [x] Add a cloneable cancellation signal that can be triggered by the owning caller.
- [x] Add a cancellable transport entry point while preserving the existing timeout/default APIs.
- [x] Check cancellation during child supervision and use the shared kill/reap/stdout-reader-join path.
- [x] Compute the monotonic deadline exactly once before spawning, eliminating any post-spawn deadline arithmetic failure.
- [x] Add a cross-platform hanging-child test proving caller cancellation returns promptly with a typed error.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** Cancellation is cooperative at the parent transport polling boundary and terminates only the direct child. It does not interrupt a blocked synchronous request write, supervise descendants, provide a process-tree/job-object guarantee, establish OS identity or sandboxing, or enable production Restore. Restore remains unavailable.


### 2026-12-04 — Batch #593: close Restore Worker cancellation setup windows

- [x] Give an already-cancelled caller precedence before request encoding, deadline calculation, or process creation.
- [x] Recheck cancellation after process creation and pipe setup but before sending request bytes; terminate/reap the direct child and join stdout on this path.
- [x] Add a regression test proving a pre-cancelled exchange returns the typed cancellation error even when the executable is missing and the timeout is unrepresentable.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This closes cancellation windows before request delivery. Cancellation remains cooperative during process supervision and still cannot interrupt a synchronous write already in progress, supervise descendants, guarantee process-tree termination, establish OS identity or sandboxing, or enable production Restore. Restore remains unavailable.

### 2026-12-04 — Batch #594: make Restore Worker request delivery cancellable

- [x] Move bounded stdin delivery to a dedicated writer thread so the parent can continue supervising cancellation and the deadline while a pipe write is pending.
- [x] On cancellation, timeout, or child-status failure, terminate/reap the direct child before joining both request-writer and stdout-reader threads.
- [x] Preserve typed request-write failures and report a writer-thread panic without silently accepting an incomplete request.
- [x] Exercise cancellation against a child that deliberately does not read its request, and retain the existing timeout and transport regression coverage.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The writer thread allows the parent supervisor to remain responsive while request delivery is pending; killing the direct child closes the pipe so the writer can be joined on handled cancellation/timeout paths. This still does not guarantee process-tree termination, interrupt arbitrary OS failures, establish OS identity or sandboxing, or enable production Restore. Restore remains unavailable.


### 2026-12-04 — Batch #595: specify Restore Worker descendant and inherited-pipe containment

- [x] Audit the full worker lifecycle after direct-child exit, including stdout EOF, writer/reader thread joins, and inherited pipe handles.
- [x] Define and test a hostile fixture where the direct worker exits while a descendant retains the stdout pipe; the parent must not wait indefinitely beyond its deadline.
- [x] Select an OS-specific process-tree containment design for Windows, Linux, and macOS, with assignment-before-execution or an equally strong no-escape guarantee.
- [x] Define cleanup and fail-closed behaviour when containment cannot be established, including descendants that outlive or detach from the direct worker.
- [x] Keep the same-user hostile-process threat model unchanged and document platform-specific evidence and limitations.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Stop gate:** The current transport deadline supervises the direct child only. Once that child exits, joining the stdout-reader can still wait for EOF if a descendant inherited the pipe. #595 must close this lifecycle gap before the worker is treated as a dependable boundary. No production Restore or sandbox guarantee is implied.


### 2026-12-04 — Batch #596: prove cross-platform Restore Worker process-group containment primitive

- [x] Add a pinned, audited process-group dependency with Windows Job Object and Unix process-group implementations.
- [x] Add a hostile cross-platform fixture where the direct child exits while a grandchild retains inherited stdout.
- [x] Prove group liveness remains active after leader exit, group termination stops the descendant, and stdout reaches EOF.
- [x] Run the process-group probe on Windows, Linux, and macOS, plus Gitleaks.
- [x] Document that Unix descendants can escape a process group with `setsid`/group changes; this primitive is not a sandbox and does not satisfy the hostile same-user isolation gate.
- [x] Keep production Restore Worker transport integration and bounded handling of escaped descendants as subsequent gates.

**Evidence boundary:** This batch validates the process-group library primitive in isolation. It does not yet replace the production transport's direct-child supervision, prove protection against Unix process-group escape, establish a worker identity or sandbox, or enable production Restore. Restore remains unavailable on all platforms.


### 2026-12-04 — Batch #597: integrate process-group supervision into Restore Worker transport

- [x] Replace direct-child spawning and polling with the pinned process-group API in the prototype transport.
- [x] Supervise bounded request delivery while requiring both complete group exit and stdout EOF before accepting a response.
- [x] Apply cancellation and the execution deadline to the contained group, not only its leader.
- [x] Bound cleanup; if a Unix descendant escapes and retains a pipe, detach the blocked reader and return a typed containment-cleanup failure.
- [x] Add a cross-platform inherited-stdout descendant regression proving the parent returns promptly at its deadline.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This integrates Windows Job Object / Unix process-group lifecycle supervision into the prototype transport. Unix process groups remain escapable by descendants that change session or group; bounded reader detachment cannot terminate an escaped process. This is not a sandbox, does not establish a distinct worker identity or private staging boundary, and does not enable production Restore. Restore remains unavailable.


### 2026-12-04 — Batch #598: prove escaped-descendant cleanup fails closed

- [x] Add a Unix fixture whose grandchild deliberately changes process group while retaining the worker's stdout pipe.
- [x] Prove timeout cleanup returns a typed containment failure within a strict bound rather than joining the escaped descendant's reader indefinitely.
- [x] On Windows, verify Job Object containment still terminates the descendant and returns the normal timeout result.
- [x] Keep the escaped fixture short-lived so CI does not accumulate orphan processes.
- [x] Document that Unix process groups are lifecycle containment only and cannot terminate a descendant that escapes its group.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a negative security test for the process-group transport. On Unix it demonstrates detection of incomplete cleanup and bounded parent return, not termination of an escaped process. On Windows it checks the Job Object containment path. Neither result establishes a hostile-same-user sandbox or enables production Restore.


### 2026-12-04 — Batch #599: evaluate stronger per-platform Restore Worker isolation

- [x] Compare process-lifecycle containment separately from filesystem/identity isolation; do not treat a process group or Job Object alone as a sandbox.
- [x] Evaluate Windows AppContainer process creation and private-staging ACLs together with Job Object kill-on-close containment.
- [x] Evaluate macOS signed XPC service isolation with per-service App Sandbox entitlements and service-private staging; reject direct helper launch as a distinct-privilege boundary when it merely inherits the app sandbox.
- [x] Evaluate Linux cgroup v2 subtree lifecycle control (including cgroup.kill) separately from a distinct mapped worker identity and private mount/user namespace; record delegation and availability constraints.
- [x] Define per-platform launch-before-execution, descendant termination, hostile same-user staging denial, resource handoff, parent-crash, and fail-closed acceptance tests.
- [x] Keep any platform without a proven boundary unavailable for Restore; do not silently fall back to process groups or same-user directory permissions.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Decision/evidence boundary:** This is a platform architecture and feasibility gate based on primary OS documentation, not implementation or proof. AppContainer, XPC/App Sandbox, cgroup v2, mapped identities, namespaces, private staging, or resource handoff are not configured by this batch. The Linux path remains especially conditional on obtaining a non-escapable cgroup control boundary and a genuinely distinct worker identity without an unacceptable privilege requirement. Restore remains unavailable on every platform. See [Backup & Restore Safety Design, Section 75](docs/BACKUP-RESTORE-DESIGN.md#75-stronger-platform-isolation-candidates-and-acceptance-gates-batch-599-2026-12-04).


### 2026-12-04 — Batch #600: specify the native Windows AppContainer proof sequence

- [x] Define stable per-user AppContainer profile creation and SID resolution, including strict handling of the already-exists result.
- [x] Specify process creation with `PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES` before any worker code executes.
- [x] Specify suspended process creation, token verification, Job Object assignment, and resume ordering.
- [x] Define hostile same-user private-staging ACL tests, explicit handle inheritance, descendant cleanup, and fail-closed stop gates.
- [x] Keep the work explicitly at design/proof-plan level; do not enable Restore or claim a production sandbox.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** #600 established a native Windows AppContainer proof plan only. No AppContainer profile, process launcher, private staging ACL, brokered handle transfer, or production Restore behavior was implemented. Restore remains unavailable.

### 2026-12-04 — Batch #601: add native Windows AppContainer profile identity probe

- [x] Add a Windows-only test crate using pinned Windows API bindings to create or resolve a stable, zero-capability AppContainer profile.
- [x] Accept only successful profile creation or the exact already-exists HRESULT; fail closed on every other result.
- [x] Validate the returned SID, independently derive it by profile moniker, and prove both SIDs are identical.
- [x] Release every returned SID with the documented allocator and test repeat execution against the persistent per-user profile.
- [x] Run the native profile probe on Windows CI while preserving Linux/macOS build compatibility.
- [x] Document that this stage does not launch an AppContainer process, establish private staging, verify hostile same-user denial, or enable Restore.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a first native profile-identity API probe, not process isolation. It does not prove the child token, Job Object containment, ACL protection, handle minimization, or packaged-app behavior. Restore remains unavailable on all platforms.

### 2026-12-04 — Batch #602: prove suspended Windows AppContainer process launch

- [x] Build a separate fixture executable for the native process-launch test.
- [x] Create the fixture through PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES with the stable profile SID and zero capabilities.
- [x] Use CREATE_SUSPENDED and verify TokenIsAppContainer, exact TokenAppContainerSid, and an empty TokenCapabilities list before resuming.
- [x] Configure a kill-on-close Job Object, assign the suspended process, and verify membership before resuming its primary thread.
- [x] Prove the fixture remains suspended until verification completes and that closing the Job Object terminates it within a bounded wait.
- [x] Keep handle inheritance disabled and fail closed on every setup, token, assignment, resume, or cleanup failure.
- [x] Document the remaining private-staging, hostile same-user, brokered-handle, packaged-installer, and production-integration gates.
- [x] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** #602 is a test-only native process-launch and ordering proof. It does not establish private staging or hostile same-user denial, broker resources, prove all descendant escape cases, validate the signed installer, integrate production Restore, or enable Restore on any platform.


### 2026-12-04 — Batch #603: fix variable-sized AppContainer token queries

- [x] Query the required token-information size before retrieving TokenAppContainerSid and TokenCapabilities.
- [x] Allocate correctly aligned storage and validate the returned byte count before reading variable-sized token information.
- [x] Preserve exact AppContainer SID, zero-capability, suspended-launch, and Job Object ordering assertions.
- [x] Run Windows, Linux, macOS, and Gitleaks CI; the macOS queued job was retried independently and ultimately passed.

**Evidence boundary:** #603 fixes the native test's variable-sized token-information queries. It does not extend the private-staging, hostile same-user, brokered-handle, packaged-installer, or production-integration proof. Restore remains unavailable.

### 2026-12-05 — Batch #604: define the Windows private-profile storage access probe

- [x] Identify the native GetAppContainerFolderPath API as the way to resolve the stable profile's per-AppContainer local-data directory.
- [x] Record Microsoft's AppContainer dual-principal access model: protected resources require both the ordinary user/group identity and the AppContainer package identity.
- [x] Define a native fixture that creates a unique marker inside the AppContainer's redirected LOCALAPPDATA and exits successfully.
- [x] Define same-user peer checks for reading the marker, enumerating the profile directory, and obtaining WRITE_DAC on the directory.
- [x] Require the AppContainer fixture itself to perform marker cleanup after the peer checks.
- [x] Keep this as a test plan only; do not infer private-staging security from documentation or enable Restore.
- [x] Run Windows, Linux, macOS, and Gitleaks CI for the documentation update.

**Evidence boundary:** #604 defines the next native access-control experiment; it does not yet run that experiment or prove that same-user access is denied. The profile directory is only a candidate storage root. Custom staging, hostile replacement/deletion/reparse tests, brokered handles, packaged-helper validation, and production integration remain open. Restore remains unavailable on every platform.


### 2026-12-05 — Batch #605: implement the Windows AppContainer private-profile access probe

- [x] Resolve the stable profile's local-data directory using GetAppContainerFolderPath and the documented SID-string input.
- [x] Extend the separate fixture to create and remove a unique marker under its redirected LOCALAPPDATA.
- [x] Launch each fixture operation suspended with zero capabilities, verify AppContainer token state, assign a kill-on-close Job Object, then resume.
- [x] From the ordinary same-user parent, test marker read, profile-directory enumeration, and WRITE_DAC handle acquisition independently.
- [x] Require exact ERROR_ACCESS_DENIED for each peer operation; unexpected errors and successful access fail the test.
- [x] Perform marker cleanup through the AppContainer identity before asserting the peer-denial results.
- [x] Keep the probe Windows-gated and preserve Linux/macOS build compatibility.
- [ ] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** #605 adds a native test against the stable AppContainer profile's local-data folder. It does not yet prove a custom Restore staging directory, rename/replacement/deletion resistance, hard-link or reparse-point resistance, brokered resource handles, packaged-helper behavior, or production Restore integration. Do not enable Restore based on this probe alone.

### 2026-12-05 — Batch #606: reject default AppContainer profile storage as private staging

- [x] Record the Windows CI finding that an ordinary same-user process can read a marker created by the AppContainer worker in its default profile local-data folder.
- [x] Reclassify the default `GetAppContainerFolderPath` directory as a rejected candidate, not a Restore security boundary.
- [x] Replace the false denial expectation with an explicitly named characterization regression that reproduces same-user read access and reports directory-enumeration / WRITE_DAC observations.
- [x] Keep the AppContainer fixture responsible for deleting its own marker.
- [x] Document the unresolved need for a protected owner/broker boundary and keep Restore unavailable.
- [ ] Run Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This batch records a negative security result and prevents the default AppContainer profile directory from being misrepresented as private staging. It does not implement or validate a SYSTEM-owned service, broker, custom ACL layout, or production Restore. The next candidate must prove hostile same-user denial against the actual worker and protected parent directory before use.

### 2026-12-05 — Batch #608: design a least-privilege Windows Restore staging broker

- [x] Reject the default AppContainer profile directory as plaintext staging based on #606/#607 native evidence.
- [x] Select LocalService plus a restricted per-service SID as the first protected-owner candidate; avoid LocalSystem by default.
- [x] Define elevated installer ownership, protected root/parent ACLs, service binary/configuration protection, and service-object permissions.
- [x] Define a named-pipe IPC boundary with an explicit non-default DACL; account for same-user peers sharing the interactive user's SID.
- [x] Specify allow-listed, bounded, replay-resistant requests and prohibit arbitrary paths, generic file APIs, and plaintext staging-path disclosure.
- [x] Define native same-user denial tests for read/list/write/delete/DACL/owner/rename/replace/root and parent manipulation.
- [x] Record install-consent, LocalSystem escalation, confused-deputy, administrator, and platform-specific stop conditions.
- [ ] Implement and run the native Windows service/root/IPC proof; run Windows, Linux, macOS, and Gitleaks CI for that implementation.

**Evidence boundary:** This batch is architecture and acceptance criteria only. LocalService, restricted service SID, protected root ACLs, named-pipe security, and same-user denial have not yet been implemented or tested. Restore remains unavailable. See [Backup & Restore Safety Design, Section 78](docs/BACKUP-RESTORE-DESIGN.md#78-windows-protected-restore-broker-architecture--design-gate-batch-608-2026-12-05).


### 2026-12-05 — Batch #609: define executable Windows Restore broker proof stages

- [x] Convert the #608 LocalService + restricted service SID candidate into independently testable implementation stages.
- [x] Require a disposable Windows CI service identity and uniquely named service/root; never modify or depend on a pre-existing machine service.
- [x] Separate service-token proof, protected-root ownership/ACL proof, same-user filesystem denial, named-pipe authorization, and hostile-request rejection into distinct acceptance gates.
- [x] Define installer-equivalent elevated setup and unconditional teardown, including cleanup after assertion failure or timeout.
- [x] Require negative controls proving the same-user peer can access an intentionally user-readable fixture, so an incorrectly configured test account cannot produce a false pass.
- [x] Keep every stage test-only and fail closed; no production service, Restore UI, or Restore capability is enabled by this plan.
- [x] Run Windows, Linux, macOS, and Gitleaks CI for the plan update.

**Evidence boundary:** #609 decomposes the proposed native Windows broker proof into executable gates and test-harness safety requirements. It does not install or run a service, establish a service SID token, create protected staging, implement named-pipe IPC, or prove hostile same-user denial. The next implementation must pass each native gate on Windows CI before the broker can be considered a valid security boundary. Restore remains unavailable.


### 2026-12-05 — Batch #610: implement the disposable Windows service identity proof

- [x] Add a Windows-only native SCM test executable that acts as both harness and temporary service fixture.
- [x] Create a unique LocalService service per invocation and configure `SERVICE_SID_TYPE_RESTRICTED`.
- [x] Read back the SCM service SID configuration and independently resolve the expected `NT SERVICE\\<name>` SID.
- [x] Inspect the actual running service process token and require LocalService user SID, the expected service SID in token groups, and the service SID in restricted SIDs.
- [x] Give the service SID access only to its temporary identity-report directory; do not expose staging paths or Restore operations.
- [x] Bound startup/report/stop waits and clean up the exact disposable service and report directory.
- [x] Wire the native proof into Windows CI; fail if the Visual C++ toolchain or service-creation permission is unavailable.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI results.

**Evidence boundary:** #610 implements the Stage A test fixture and CI invocation. It is not yet evidence that the Windows runner accepts the service configuration or that the runtime token assertions pass until the Windows job completes. It does not test service-object DACLs, protected Restore roots, hostile same-user filesystem denial, named-pipe authorization, tamper resistance, signed packaging, or production Restore. Restore remains unavailable.


### 2026-12-05 — Batch #611: grant the disposable service harness its required SCM configuration right

- [x] Diagnose the #610 Windows failure from the native CI log: `ChangeServiceConfig2W` returned Win32 error 5 because the handle returned by `CreateServiceW` did not request `SERVICE_CHANGE_CONFIG`.
- [x] Add only the missing `SERVICE_CHANGE_CONFIG` right to the newly created disposable service handle; retain the restricted service SID requirement and all token assertions.
- [x] Document the required SCM access right and keep the fixture isolated to its unique test service.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI results.

**Evidence boundary:** #611 corrects the test harness's requested SCM access mask. It does not relax service SID configuration, token checks, or filesystem security requirements. The fix is not validated until all four CI jobs pass. Restore remains unavailable.


### 2026-12-05 — Batch #612: implement protected Windows Restore staging-root proof

- [x] Create a unique ProgramData parent and staging root with explicit protected DACLs at directory creation; set the LocalService account SID as owner and grant access through an explicit ACE for the exact restricted service SID.
- [x] Keep the parent traversable/readable to the ordinary peer without granting parent modification; exclude broad user principals from the staging-root allow-list.
- [x] Require the actual LocalService restricted service process to create and read a staging marker, then delete it itself during bounded shutdown.
- [x] Launch a peer under a separately provisioned, non-administrator standard-user account; verify the account is a member of BUILTIN Users and not BUILTIN Administrators.
- [x] Require a positive-control read and exact access-denied results for protected staging-root and app-owned parent attacks, including marker access, enumeration, writes, deletion, DACL/owner changes, child creation, rename, and empty-root deletion.
- [x] Keep the fixture test-only and Restore unavailable; preserve SYSTEM/Administrators recovery access and document the administrator threat boundary.
- [x] Verify the final Windows, Linux, macOS, and Gitleaks result in Run #640.

**Evidence boundary:** The final Stage B proof is verified by Run #640. The peer is a separately provisioned standard-user account, not a hostile process running under the exact interactive application user's SID. The test does not prove same-account process denial, service-object DACLs, IPC, tamper response, installer behavior, or production Restore. The machine-wide ProgramData root is not itself treated as the security boundary: the hosted runner permits standard-user child creation there, so the assertion is correctly scoped to the app-owned protected parent and staging root. Restore remains unavailable.

### 2026-12-05 — Batch #642: implement bounded Restore broker protocol core

- [x] Add a dependency-free, cross-platform protocol crate with a fixed 36-byte header and explicit version.
- [x] Enforce strict frame length and payload bounds before accepting a request.
- [x] Allow only fixed, harmless zero-payload ping and status test operations; reject unknown operations and all payloads.
- [x] Require nonzero session correlation values and strictly increasing request IDs; reject wrong-session, duplicate, stale, and replayed requests.
- [x] Add regression tests for malformed headers, unsupported versions, oversized/trailing data, unknown operations, invalid session values, and replay handling.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is the protocol parser/state-machine core only. It performs no I/O and is not yet connected to a Windows named pipe or a service. It does not authenticate a client, protect a pipe, or establish same-user process isolation. Correlation values are not secrets. The explicit pipe DACL, client-token inspection, bounded native read/write loop, unrelated-account denial, and service lifecycle integration remain Stage C gates. Restore remains unavailable.

### 2026-12-05 — Batch #645: first native named-pipe authorization proof

- [ ] Verify Windows, Linux, macOS, and Gitleaks CI for this batch.
- [ ] Create the Windows-only LocalService named pipe with an explicit protected DACL; reject remote clients.
- [ ] Grant only LocalSystem, the restricted service SID, and the explicitly provisioned test-client SID; inspect the created pipe DACL.
- [ ] Verify the connected client's impersonated Windows token before accepting a fixed-size version-1 ping frame.
- [ ] Bound connection, partial-frame, and response waits; require the complete 36-byte frame and return only fixed PONG.
- [ ] Keep the proof disposable and test-only; expose no production broker, arbitrary operation, file access, path disclosure, shell execution, or Restore request.

**Evidence boundary:** This first native slice tests a positive connection from the explicitly provisioned standard-user test account and validates its impersonated user SID. It does not yet prove denial for an unrelated local account, and it cannot distinguish the genuine application from another process running under the same permitted SID. The SID and protocol correlation fields are not secrets. Restore remains unavailable.

### 2026-12-05 — Batches #613–#640: Windows Restore staging proof and CI correction

- [x] Replace the earlier constrained-token peer with a separately provisioned non-administrator standard-user account and verify its positive-control access.
- [x] Make the peer's diagnostic progress file explicitly writable by that account so failures produce usable checkpoints.
- [x] Verify the protected staging-root and app-owned parent denial checks on the actual Windows hosted runner.
- [x] Remove the unsupported assumption that the machine-wide ProgramData root must deny standard-user child creation; retain all checks against the application-owned protected directories.
- [x] Verify Run #640: Windows, Linux, macOS, and Gitleaks all passed.
- [x] Record the exact evidence boundary: separate standard-user denial is proven on the hosted runner; same-account hostile-process denial, named-pipe authorization, service-object permissions, tamper response, installer behavior, and production integration remain open.

**Evidence:** Commit `d58e65918b72b8718c31892bca08abb11be1d2e7`, Run #640 (`47528801368`). The Windows log reports the LocalService restricted service SID, protected ProgramData staging, a disposable non-administrator standard-user peer, and filesystem denials. The peer's checks remain scoped to the app-owned staging parent/root; no security claim is made about the entire ProgramData directory.

**Next gate:** Stage C — explicit named-pipe security and bounded request authorization. A user-SID pipe ACL cannot distinguish the genuine application from another process running under the same user. The protocol must therefore remain narrowly allow-listed and must not expose arbitrary paths, file operations, shell execution, or staging-path disclosure. Restore remains unavailable.

### 2026-12-06 — Batch #651: prove unrelated standard-user denial at the Windows Restore pipe

- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.
- [x] Provision two independent disposable local standard-user accounts and verify each is a BUILTIN Users member but not an administrator.
- [x] Prove the no-CRT test executable starts under both accounts before interpreting the pipe result.
- [x] Keep the protected named-pipe DACL limited to LocalSystem, the exact restricted service SID, and the intended test-client SID; inspect the effective protected DACL.
- [x] Attempt pipe access from the second account before the intended client connects; require exactly ERROR_ACCESS_DENIED.
- [x] Retain the intended-client positive control: impersonated SID validation, fixed 36-byte version-1 ping, and verified fixed PONG response.
- [x] Keep both accounts and all service, pipe, progress, and staging fixtures disposable with cleanup on failure.
- [x] Document that a distinct user SID is denied, while a hostile process under the same permitted SID is not distinguished.

**Evidence boundary:** This is a test-only hosted-Windows proof for one separately provisioned unrelated standard-user account. It does not prove denial for every token/account configuration, same-SID executable authentication, service-object permissions, Stage D tamper resistance, installer protection, signed packaging, or production Restore. Restore remains unavailable.

### 2026-12-06 — Batch #652: malformed-frame and disconnect recovery

- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.
- [x] Extend the disposable pipe server to handle a bounded sequence of client sessions and return to listening after rejected sessions.
- [x] Send an 8-byte valid-frame prefix, close the client, and require the service to record partial-disconnect rejection.
- [x] Send a complete 36-byte frame with invalid magic and require explicit malformed-frame rejection.
- [x] Wait for each server-side rejection marker before launching the next case.
- [x] After both negative cases, require the intended client to complete impersonated-SID validation and receive the flushed PONG response.
- [x] Retain the unrelated-account DACL denial and protected ACL checks from Batch #651.

**Evidence boundary:** This is a bounded, test-only Windows pipe protocol robustness proof. It does not authenticate an executable under the permitted user SID, establish same-SID hostile-process resistance, replace fuzzing, prove production Restore, or complete Stage D.


### 2026-12-06 — Batch #653: consume short pipe messages before disconnect recovery

- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.
- [x] Fix the message-mode named-pipe receive loop: read the first available message instead of waiting until PeekNamedPipe reports a complete 36-byte frame.
- [x] Reject the actual short read from the 8-byte client message and return the same pipe instance to listening mode.
- [x] Preserve bounded disconnect handling, malformed-frame rejection, unrelated-account DACL denial, and the valid impersonated-SID/PONG control.
- [x] Document why buffered bytes can remain visible through PeekNamedPipe after the client closes.

**Evidence boundary:** This corrects the test fixture's message-boundary handling. It remains a disposable CI protocol proof and does not establish same-SID hostile-process resistance or production Restore.


### 2026-12-06 — Batch #654: nonblocking pipe reads and stable escaped-descendant regression

- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.
- [x] Replace the Windows pipe probe's PeekNamedPipe/blocking-read sequence with bounded nonblocking message-mode ReadFile polling.
- [x] Explicitly reject short messages and disconnected clients, and preserve malformed-frame and valid PONG sessions.
- [x] Extend the escaped-descendant fixture lifetime so macOS scheduling variance cannot make the child exit before the cleanup assertion; include the actual returned error in assertion diagnostics.
- [x] Keep the process-transport elapsed-time bound explicit.

**Evidence boundary:** These are test-harness robustness changes. They do not prove production Restore, same-SID hostile-process resistance, or complete Stage D.


### 2026-12-06 — Batch #655: repair cross-platform assertion diagnostics

- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.
- [x] Pass literal format strings directly to Rust `assert!` calls; remove invalid nested `format!` arguments.
- [x] Preserve the Unix containment-cleanup and Windows Job Object expected-error assertions.
- [x] Keep the returned transport error visible in assertion failure diagnostics.

**Evidence boundary:** This fixes a test-compilation error only. It does not establish successful runtime process containment, production Restore, same-SID hostile-process resistance, or complete Stage D.


### 2026-12-06 — Batch #656: make short-frame delivery deterministic

- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.
- [x] Flush the disposable client's 8-byte named-pipe message before closing, making server consumption a required delivery barrier.
- [x] Preserve the server's bounded nonblocking message-mode receive loop and explicit short-frame rejection.
- [x] Include client progress checkpoints and service report contents when the rejection marker is missing.
- [x] Document that the test verifies a delivered short message followed by client disconnect, not a partial byte-stream write.

**Evidence boundary:** This hardens only the disposable Windows CI fixture. It does not prove same-SID hostile-process resistance, production Restore, or complete Stage D.


### 2026-12-06 — Batch #657: make malformed-frame delivery deterministic

- [x] Flush the disposable client's complete malformed 36-byte named-pipe message before closing.
- [x] Record a client checkpoint after the service consumes the malformed message.
- [x] Document delivery barriers for both negative protocol cases.
- [x] Verify Run #657: Windows, Linux, macOS, and Gitleaks all passed; Windows confirmed short-frame rejection, malformed-frame rejection, reconnect, and valid PONG.

**Evidence boundary:** This hardens only the disposable Windows CI fixture. It does not prove same-SID hostile-process resistance, production Restore, or complete Stage D.


### 2026-12-06 — Batch #658: protect the Windows service control object

- [x] Apply a protected service-object DACL granting full control only to LocalSystem and BUILTIN Administrators.
- [x] Read back the DACL and require exactly the two intended full-control allow ACEs.
- [x] Verify a separate standard-user account receives ERROR_ACCESS_DENIED for SERVICE_START, SERVICE_STOP, SERVICE_CHANGE_CONFIG, DELETE, WRITE_DAC, and WRITE_OWNER.
- [x] Preserve the creator's existing service handle for bounded test startup, stop, and cleanup.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a disposable hosted-Windows service-object authorization proof for the tested standard-user account. It does not defend against local administrators, authenticate the intended executable against a hostile same-SID process, or enable production Restore. Stage D and physical validation remain open.


### 2026-12-06 — Batch #659: deterministic Restore protocol mutation campaign

- [x] Add a fixed-seed, reproducible request-decoder mutation corpus covering byte changes, truncation, malformed JSON, invalid UTF-8, duplicate fields, unknown operations, and size-limit boundaries.
- [x] Add equivalent bounded mutation coverage for response decoding and retain strict protocol-version checks.
- [x] Exercise malformed input through the actual Restore Worker child executable and require unsuccessful exit with no stdout response.
- [x] Keep the campaign deterministic and dependency-free so it runs in the existing Windows, Linux, and macOS Rust test jobs.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These are deterministic fuzz-style regression tests for the JSON protocol decoder and one-shot worker executable. They are not coverage-guided fuzzing, a native Windows named-pipe fuzzer, an OS sandbox, executable authentication, same-SID isolation, Stage D tamper/cleanup proof, or production Restore. Restore remains unavailable.


### 2026-12-06 — Batch #660: add handle-based staging tamper checks

- [x] Require the same-user standard-user peer to fail opening the service marker with DELETE access.
- [x] Require the peer to fail opening the protected staging directory with DELETE access.
- [x] Keep the existing DeleteFileW, MoveFileExW, DACL-change, owner-change, write, and cleanup checks as separate controls.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This adds two hosted-Windows handle-access denial checks to the disposable fixture. It does not prove protection from local administrators, kernel access, service-SID processes, hostile same-SID processes, or crash/tamper recovery. Production Restore remains unavailable.


### 2026-12-06 — Batch #661: verify abrupt service exit and abandoned staging cleanup

- [x] After the graceful-stop control passes, restart the disposable LocalService and wait for a newly created marker plus pipe readiness.
- [x] Terminate the disposable service process directly without sending SERVICE_CONTROL_STOP.
- [x] Require the staging marker and its exact fixture contents to remain after abrupt termination.
- [x] Remove the abandoned staging root and parent from the harness and verify both paths are absent.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a hosted-Windows test-harness cleanup proof after abrupt termination of the disposable service. It is not production crash recovery, startup scavenging, restore-transaction journaling, or automatic recovery of production state. Restore remains unavailable.


### 2026-12-06 — Batch #662: correct crash-probe harness access

- [x] Add the current CI harness user SID explicitly to the disposable staging parent/root ACL.
- [x] Verify the harness SID ACE is present while continuing to reject broad principal ACEs on the protected staging root.
- [x] Keep the unrelated standard-user peer excluded from the protected staging ACL.
- [x] Allow post-crash marker inspection and abandoned-fixture cleanup to run under the intended harness identity.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This corrects the hosted-Windows test harness's access to its own disposable fixture. It does not change production Restore ACL design or establish production crash recovery.


### 2026-12-06 — Batch #663: align SCM state with pipe readiness

- [x] Report SERVICE_RUNNING immediately after the disposable service has created and validated its named-pipe listener.
- [x] Avoid leaving a ready/listening service in SERVICE_START_PENDING while waiting for a client.
- [x] Include SCM state, service type, and process ID in crash-probe precondition failures.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This corrects lifecycle reporting in the disposable Windows CI service. It does not change service authorization, production Restore integration, or establish production crash recovery.


### Batch #664 — synchronize the crash probe on confirmed SCM readiness

The #663 log showed a valid own-process PID while SCM still reported START_PENDING. The harness watched the `pipe=ready` report, which was written immediately before the service called SetServiceStatus(SERVICE_RUNNING); it could therefore query SCM in the gap between those operations. ReportStatus now returns the SetServiceStatus result, the service fails with the Win32 error if publishing SERVICE_RUNNING fails, and it writes a separate `scm=running` checkpoint only after the SCM update succeeds. The restart probe waits for that checkpoint before querying/terminating the service. This fixes the ordering race without weakening service security checks or treating a pipe-ready marker as proof of SCM readiness.


### 2026-12-06 — Batch #664: synchronize crash probe with SCM readiness

- [x] Make ReportStatus return the SetServiceStatus result.
- [x] Fail explicitly if SERVICE_RUNNING cannot be published.
- [x] Write a distinct `scm=running` report checkpoint only after successful publication.
- [x] Require the restart probe to observe that checkpoint before querying the service process for abrupt termination.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This addresses a race in the disposable Windows service test harness. It does not enable production Restore or establish production crash recovery.


- [x] **Windows Restore crash-probe SCM readiness synchronization (#665):** wait for SCM to report SERVICE_RUNNING before terminating the disposable service; retain bounded timeout and stopped-service diagnostics. Verified in #666.


- [x] **Windows Restore crash-marker handle cleanup (#666):** explicitly close and verify closure of the marker file stream before deleting the abandoned staging tree. Verified in #666.


### 2026-12-06 — Batch #667: prove the same-SID process boundary limitation

- [x] Launch a second, independent process using the exact same disposable local account and user SID as the intended named-pipe client.
- [x] Require the second process to complete the fixed harmless ping and receive PONG.
- [x] Verify the service records two successful sessions while validating the same user SID for each.
- [x] Record this as an expected negative security result: SID validation identifies an account, not a trusted executable.
- [x] Keep the unrelated-account pipe denial and malformed/disconnected-frame rejection tests intact.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI in #668.

**Evidence boundary:** This deliberately demonstrates that a separate process under the permitted same SID can use the disposable test pipe. It does not authenticate an executable, provide same-user isolation, or authorize production Restore. A stronger production broker/identity boundary remains required; Restore remains unavailable.


### 2026-12-06 — Batch #668: keep the single-instance pipe alive across both client sessions

- [x] Disconnect the first accepted client without closing the pipe instance handle.
- [x] Reuse the same pipe instance for the separate same-SID client session.
- [x] Close the pipe handle after both expected sessions and retain exception-path closure.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI; all four passed.

**Evidence boundary:** This fixes and validates the disposable Windows test fixture's two-session pipe lifecycle. It does not provide executable authentication, same-SID isolation, or production Restore.

### 2026-12-06 — Batch #669: verify teardown of every disposable Windows probe resource

- [x] Add an explicit success-path finalizer instead of relying solely on the best-effort destructor.
- [x] Stop and delete the disposable SCM service, close its handles, and verify SCM no longer opens the service.
- [x] Delete both disposable standard-user accounts and verify the account names no longer resolve.
- [x] Remove and verify the staging paths, peer fixture, all client progress files, service report, and report directory.
- [x] Keep the destructor as a best-effort fallback when an earlier assertion throws.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI in #669.

**Evidence boundary:** This is a hosted-Windows test-harness teardown audit. It does not prove production Restore cleanup, crash recovery, installer cleanup, or cleanup after runner termination.


### 2026-12-06 — Batch #670: make probe cleanup exhaustive and failure-path aware

- [x] Preserve and initialize the initial pipe-client progress-file path separately from the later peer progress file.
- [x] Attempt every tracked cleanup operation and aggregate failures instead of stopping at the first error.
- [x] Run explicit teardown when the probe throws during setup or testing, not only after a successful run.
- [x] Retain the destructor as a best-effort last-resort fallback.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI in #671 after the dedicated pipe-progress path correction.

**Evidence boundary:** This improves cleanup behavior and diagnostics in the disposable Windows CI harness. It does not prove cleanup after runner termination, production Restore rollback, or production crash recovery.


### Batch #670 Windows follow-up

- [x] Pass the dedicated `pipe_progress` path to the intended named-pipe client and use the separate `peer_progress` path only for the later staging-access peer test.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI in #671 after correcting the missing path initialization.


### 2026-12-06 — Batch #672: fault-inject cleanup-step aggregation

- [x] Extract the cleanup-step exception collector into a shared helper used by the real disposable-resource finalizer.
- [x] Inject a standard exception, a successful operation, and an unknown exception; assert all three operations execute and both failures are retained with their labels.
- [x] Run the fault-injection proof as part of the native Windows Restore probe before creating disposable resources.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI in #672.

**Evidence boundary:** The injected proof validates cleanup orchestration and error aggregation; it does not simulate operating-system failures for actual SCM, account, handle, or filesystem cleanup APIs, and does not establish production Restore recovery.



### 2026-12-06 — Batch #673: fault-inject tracked-path cleanup

- [x] Use one tracked-path cleanup wrapper in both the real disposable-resource finalizer and the deterministic test.
- [x] Inject a failure at the path-removal callback boundary and verify the failed path remains tracked.
- [x] After that failure, perform and verify a real filesystem removal for a later independent fixture path.
- [x] Verify the temporary test fixture is removed after the assertions, with catch-path fallback cleanup.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI in #673.

**Evidence boundary:** This validates path-cleanup orchestration and a later real filesystem deletion in an isolated temporary fixture. It does not force an actual OS deletion denial, inject failures into SCM/account/handle APIs, or establish production Restore recovery.



### 2026-12-06 — Batch #674: fault-inject tracked-account cleanup

- [x] Extract a tracked-account cleanup wrapper and use it in the real disposable-account finalizer.
- [x] Inject a failure for a synthetic account name and verify the failed identity remains tracked.
- [x] Complete a later synthetic cleanup and verify successful identity tracking is cleared.
- [x] Keep the proof isolated from Windows account APIs; it creates, deletes, or modifies no actual accounts.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This validates account-cleanup orchestration and identity tracking only. It does not inject failures into Windows NetUserDel/NetUserGetInfo or establish production Restore recovery.


### 2026-12-06 — Batch #675: fault-inject tracked SCM-handle cleanup

- [x] Extract a tracked-handle cleanup wrapper that clears a handle only after its close callback succeeds.
- [x] Use the shared wrapper for the disposable service handle and SCM manager handle in the real finalizer.
- [x] Inject a synthetic first-handle close failure and verify its handle remains tracked.
- [x] Complete a later synthetic close and verify only the successful handle is cleared.
- [x] Keep opaque test sentinels away from all Windows APIs.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This validates tracked-handle orchestration and callback ordering only. It does not inject a genuine CloseServiceHandle operating-system failure or establish production Restore recovery.


### 2026-12-06 — Batch #676: tracked crash-probe process handle cleanup

- [x] Transfer the crash-probe process handle into the disposable-resource tracker immediately after OpenProcess succeeds.
- [x] Keep the process handle tracked when termination, waiting, or the first close attempt fails.
- [x] Close the tracked process handle through the common cleanup wrapper and retain it for finalizer retry if closing fails.
- [x] Add synthetic Win32-handle failure coverage without passing sentinel values to Windows APIs.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This validates process-handle ownership, tracking, and fallback-finalizer wiring in the disposable harness. It does not inject a genuine Windows CloseHandle failure or establish production Restore recovery.


### 2026-12-06 — Batch #678: track standard-user child process and thread handles

**Implementation follow-up:** #679 adds destructor-backed best-effort closure for either PROCESS_INFORMATION handle if the checked shared cleanup callback fails, and terminates the child after either timeout or wait failure.

- [x] Keep both PROCESS_INFORMATION handles tracked after CreateProcessWithLogonW succeeds.
- [x] Route process and thread handle closure through the shared tracked-handle cleanup wrapper.
- [x] Preserve both handles through wait, timeout, termination, and exit-code error paths; aggregate close failures without discarding still-owned handles before the final cleanup attempt.
- [x] Keep timeout termination bounded and capture the last child progress checkpoint for diagnostics.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens child-process handle ownership in the disposable Windows probe. It does not inject genuine Windows CloseHandle failures, prove production Restore process supervision, or establish production Restore recovery.


### 2026-12-06 — Batch #680: exception-safe disposable-user token ownership

- [x] Wrap the LogonUserW token used to inspect the disposable standard account in a scoped owner.
- [x] Keep the token owned if token-group inspection throws.
- [x] Check the normal CloseHandle result and retain ownership for destructor fallback if closure fails.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This closes a token-handle leak path in the disposable Windows probe's account-validation setup. It does not inject a genuine Windows token CloseHandle failure or establish production Restore token handling/recovery.


### 2026-12-06 — Batch #681: scope all remaining Windows probe process tokens

- [x] Reuse the scoped token owner for privilege-enablement tokens, service identity inspection, standard-user pipe clients, peer probes, and the harness staging identity.
- [x] Give the duplicated impersonation token its own scoped owner and check its normal close result.
- [x] Delete copy construction/assignment for the scoped owner so HANDLE ownership cannot be duplicated accidentally.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens token-handle lifetime and checked closure in the disposable Windows test harness. Destructor fallback remains best-effort; this does not inject genuine CloseHandle failures, authenticate a particular executable, or establish production Restore token handling/recovery.


### 2026-12-06 — Batch #681 follow-up

- [x] Correct the SeRestorePrivilege TOKEN_PRIVILEGES member access found during source review before accepting the batch as CI-validated.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI on the corrected main-branch commit.



### 2026-12-06 — Batch #682 Windows compile correction

- [x] Pass the underlying HANDLE from the scoped peer-token owner to TokenBuffer during the staging-owner denial assertion.
- [x] Preserve scoped ownership through the token-information query and subsequent peer-probe checks.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI on the corrected commit.

**Evidence boundary:** This corrects a Windows-only type mismatch in the disposable probe. CI has not yet established the result; production Restore remains unavailable.


### 2026-12-06 — Batch #684: exception-safe named-pipe client impersonation

- [x] Replace the raw OpenThreadToken handle with the non-copyable scoped token owner.
- [x] Keep the thread token owned if SID inspection or checked closure fails.
- [x] Add a scoped impersonation guard so RevertToSelf runs on every exception path after successful impersonation.
- [x] Check normal thread-token closure and explicit impersonation reversion before accepting the client.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens impersonation and token-handle cleanup in the disposable Windows named-pipe test service. The guard's destructor is best-effort; this does not inject genuine Windows token-close or RevertToSelf failures, authenticate a specific executable, or establish production Restore authorization/recovery. Restore remains unavailable.


### 2026-12-06 — Batch #685: exception-safe named-pipe client handles

- [x] Add a non-copyable scoped owner for named-pipe client HANDLE values, including the INVALID_HANDLE_VALUE sentinel convention.
- [x] Apply it to the normal ping client, partial-frame client, malformed-frame client, and unrelated-account denial client.
- [x] Retain ownership across diagnostic writes, pipe-mode changes, reads/writes, flushes, and timeout/error paths.
- [x] Check explicit closure on successful completion and preserve best-effort destructor cleanup on exceptions.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This closes exception-path HANDLE leaks in the disposable Windows named-pipe client probes. Destructor fallback is best-effort and no genuine CloseHandle failure is injected; this does not establish production Restore pipe handling or recovery. Restore remains unavailable.


### 2026-12-06 — Batch #690: synchronize disposable service stop-event lifetime

- [x] Replace the raw global stop-event HANDLE with a non-copyable owner protected by an SRW lock.
- [x] Serialize control-handler signaling against event closure; hold shared ownership during waits.
- [x] Preserve STOP requests received between control-handler registration and event creation.
- [x] Add a deterministic early-STOP lifecycle self-test.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens stop-event lifetime and early-control delivery in the disposable Windows service probe. It does not establish production Restore service lifecycle or recovery.


### 2026-12-06 — Batch #693: enforce single ownership for disposable process handles

- [x] Make the aggregate service cleanup owner non-copyable.
- [x] Make the process-information owner non-copyable.
- [x] Transfer process/thread handles through an explicit adoption method that clears the source fields.
- [x] Add compile-time assertions preventing accidental copies.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These compile-time and ownership-transfer safeguards apply to disposable Windows test-harness resources. They do not prove production Restore process management.


### 2026-12-06 — Batch #696: complete remaining LocalFree ownership paths

- [x] Extend typed scoped ownership to SID string allocations, directory ACL diagnostics, protected-directory descriptors and converted SIDs, peer progress ACLs, report-directory ACLs, and peer fixture ACLs.
- [x] Preserve borrowed ACL/ACE pointers under the owning security descriptor and keep FreeSid/NetApiBufferFree allocations on their own cleanup APIs.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This removes exception-path leaks for remaining LocalFree-owned allocations in the disposable Windows service probe. It does not harden production Restore or establish its authorization/recovery behavior.


### 2026-12-06 — Batch #697: scope FreeSid-owned SID allocations

- [x] Add a non-copyable owner for AllocateAndInitializeSid allocations that releases them with FreeSid.
- [x] Apply scoped ownership to the standard-user peer Administrators-membership probe, including duplicate-token and membership-check error paths.
- [x] Keep FreeSid, LocalFree, and NetApiBufferFree allocation families separate.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This makes the disposable peer's FreeSid allocation exception-safe. It does not establish production Restore authorization or recovery behavior.


### 2026-12-06 — Batch #698: scope NetAPI buffer ownership

- [x] Add a non-copyable scoped owner that releases NetAPI-allocated buffers only with NetApiBufferFree.
- [x] Apply it to the NetUserGetInfo disposable-account deletion verification result.
- [x] Check the normal NetApiBufferFree status and preserve ownership for destructor fallback if release fails.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This closes the identified NetAPI buffer leak path in the disposable Windows service probe. It does not establish production Restore account-management or recovery behavior.


### 2026-12-06 — Batch #699: exercise NetAPI buffer owner cleanup

- [x] Add a native self-test that allocates test buffers with NetApiBufferAllocate, the matching NetAPI allocation family.
- [x] Exercise checked release and verify the owner clears its pointer after successful NetApiBufferFree.
- [x] Exercise destructor fallback during intentional exception unwinding.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The self-test exercises successful NetAPI buffer release and scope-unwind cleanup in the disposable Windows probe. It does not inject a genuine NetApiBufferFree failure or establish production Restore account-management/recovery behavior.


### 2026-12-06 — Batch #700: tolerate transient macOS DMG packaging contention

- [x] Recognize the exact macOS `hdiutil: create failed - Resource busy` packaging error.
- [x] Retry only that transient DMG-creation failure, with a bounded maximum of three total packaging attempts.
- [x] Preserve immediate failure for compiler, test, and unrelated packaging errors.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This improves CI resilience when the hosted macOS runner temporarily reports a busy disk-image resource. It does not change the app, its runtime behavior, or the generated DMG contents.


### 2026-12-07 — Batch #701: failure-safe disposable account credential lifecycle

- [x] Record each intended disposable account name and generated password in the aggregate cleanup owner before calling NetUserAdd.
- [x] Ensure any successful account creation is already represented in tracked cleanup state before later SID, group-membership, or logon validation can fail.
- [x] Securely overwrite the temporary generated password with SecureZeroMemory on normal return and exception unwinding.
- [x] Clear retained account passwords after deletion/absence verification is attempted, and retain destructor fallback clearing.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This narrows the lifetime of generated disposable test-account credentials and closes a cleanup-tracking gap if post-creation setup fails. SecureZeroMemory clears the owned std::wstring buffers; it cannot guarantee erasure of copies made internally by the operating system or runtime. This remains disposable test-harness hardening and does not implement production Restore credential handling.


### 2026-12-07 — Batch #702: track disposable-account creation ownership explicitly

- [x] Retain candidate account names before NetUserAdd so successful creations are already tracked if later setup fails.
- [x] Add explicit per-account creation flags, set only after NetUserAdd returns NERR_Success.
- [x] Gate checked account deletion and destructor fallback deletion on confirmed creation ownership.
- [x] Extend the synthetic cleanup self-test for an uncreated candidate, failed deletion retention, and successful deletion.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This prevents a failed NetUserAdd attempt from causing cleanup to delete an unrelated pre-existing account with a colliding generated name, while preserving cleanup tracking immediately after successful creation. Tests use synthetic account names and injected callbacks; they do not simulate a real NetUserAdd collision or a production Restore account lifecycle.


### 2026-12-07 — Batch #705: validate Windows token-information structures

- [x] Restrict SID-list parsing to TokenGroups and TokenRestrictedSids instead of silently treating every other information class as TOKEN_GROUPS.
- [x] Validate the TOKEN_GROUPS header and declared entry count against the returned buffer length before iterating.
- [x] Reject invalid group/restricted SIDs and validate the TokenUser structure and SID before conversion.
- [x] Add a native contract self-test for unsupported information-class rejection and both supported SID-list classes.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These checks validate Windows token-information structures consumed by the disposable service probe. They do not establish production Restore authorization, executable authentication, or recovery behavior.


### 2026-12-07 — Batch #706: bound token SID pointers to returned buffers

- [x] Validate each TokenUser, TokenGroups, and TokenRestrictedSids SID pointer against the actual GetTokenInformation buffer range.
- [x] Check enough bytes exist for the SID header before validation, then ensure the complete SID length remains within the buffer.
- [x] Reject address-range overflow and out-of-buffer SID pointers before SID conversion.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This validates pointer and length bounds for SID structures returned to the disposable Windows service probe. It does not establish executable authentication, production Restore authorization, or recovery behavior.


### 2026-12-07 — Batch #707: validate GetTokenInformation returned lengths

- [x] Capture the API-reported byte count separately from the input buffer capacity after GetTokenInformation succeeds.
- [x] Reject zero-length and over-capacity results, then trim the token-information vector to the exact reported byte count.
- [x] Add deterministic native contract checks for shorter, exact-capacity, zero, and oversized returned lengths.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This ensures the disposable Windows probe validates token structures against the byte count actually reported by GetTokenInformation, not unused vector capacity. It does not establish executable authentication, production Restore authorization, or recovery behavior.


### 2026-12-07 — Batch #708: validate SID declared lengths before API inspection

- [x] Validate that the SID header is inside the returned token buffer before reading its SubAuthorityCount.
- [x] Calculate the complete SID extent from the header and require every declared subauthority to fit in the buffer before calling IsValidSid or GetLengthSid.
- [x] Require GetLengthSid to agree with the safely calculated header length.
- [x] Add synthetic-buffer tests for exact-length acceptance and truncated/external-pointer rejection; synthetic pointers are never passed to Windows APIs.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This prevents the disposable Windows probe from asking SID APIs to inspect a SID whose declared extent has not first been bounded by the GetTokenInformation result. It does not establish executable authentication, production Restore authorization, or recovery behavior.


### 2026-12-07 — Batch #709: exercise malformed token SID-list layouts

- [x] Separate bounded TOKEN_GROUPS parsing from the live GetTokenInformation query so the parser can be tested with synthetic buffers.
- [x] Verify a valid SID entry and a valid empty SID list.
- [x] Reject truncated headers, missing entries, excessive GroupCount values, external SID pointers, and truncated declared SID data.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The contract tests exercise parser bounds and rejection paths using synthetic buffers before SID conversion. They do not establish executable authentication, production Restore authorization, or recovery behavior.


### 2026-12-07 — Batch #709 Windows follow-up: fix duplicate test constant

- [x] Reuse the SID header-size constant already declared at the start of the native self-test instead of redeclaring it in the same scope.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a compile-only correction to the #709 synthetic parser test. It does not change runtime parsing behavior or the production Restore security boundary.


### 2026-12-07 — Batch #711: validate SID alignment and semantic limits

- [x] Require each SID pointer to be DWORD-aligned before reading its header.
- [x] Add synthetic parser coverage for a misaligned SID pointer.
- [x] Reject malformed SID revisions through the Windows SID validator.
- [x] Reject subauthority counts above the Windows SID maximum, even when the synthetic buffer contains enough bytes for the declared extent.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These checks harden SID parsing in the disposable Windows service probe. They do not establish executable authentication, production Restore authorization, or recovery behavior.


### 2026-12-07 — Batch #712: separate SID payloads from token metadata

- [x] Require TokenUser SID pointers to begin after the TOKEN_USER structure.
- [x] Require TokenGroups and TokenRestrictedSids SID pointers to begin after the complete declared SID_AND_ATTRIBUTES array.
- [x] Reject unsupported SID revisions and subauthority counts above the Windows maximum before calling Windows SID inspection APIs.
- [x] Add synthetic tests for SID pointers into the TokenUser structure, TOKEN_GROUPS header, and group-entry array.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens structure separation and SID validation in the disposable Windows probe. It does not establish executable authentication, production Restore authorization, or recovery behavior.


### 2026-12-07 — Batch #713: reject overlapping token SID payloads

- [x] Validate all SID extents in a token SID list before converting any entry to text.
- [x] Reject overlapping byte ranges between distinct SID entries without rejecting equal SID values stored in separate ranges.
- [x] Add synthetic-buffer tests for overlapping payload rejection and acceptance of separate duplicate SID values.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This prevents malformed token SID-list entries from aliasing one another's backing bytes while preserving legitimate duplicate SID values stored independently. It remains disposable Windows probe hardening and does not establish production Restore authorization, executable authentication, or recovery behavior.


### 2026-12-07 — Batch #714: validate service SID lookup output lengths

- [x] Preserve and report the actual Win32 error from the LookupAccountNameW sizing call.
- [x] Pass explicit SID/domain capacities matching the allocated buffers, including the nonzero minimum domain buffer.
- [x] Reject zero or oversized returned SID lengths and domain lengths exceeding their allocated buffer.
- [x] Trim the SID buffer to the API-reported length and validate its complete SID structure before conversion.
- [x] Declare shared validators before their first use so the native MSVC build sees both function signatures.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These checks validate the service SID returned by the Windows account lookup API before it is consumed by the disposable probe. They do not establish executable authentication, production Restore authorization, or recovery behavior.


### 2026-12-07 — Batch #717: harden peer SID and path buffer boundaries

- [x] Apply returned SID/domain capacity validation to the disposable standard-user peer LookupAccountNameW path.
- [x] Preserve the actual Win32 sizing error and validate the resolved peer SID before conversion.
- [x] Replace fixed MAX_PATH assumptions for GetTempPathW and ProgramData environment lookup with dynamically sized buffers and bounded growth.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens disposable probe account resolution and harness path handling. It does not establish production Restore authorization, executable authentication, or recovery behavior.


### 2026-12-07 — Batch #719: harden executable-path and SCM query buffers

- [x] Replace the fixed MAX_PATH executable lookup with a dynamically growing GetModuleFileNameW buffer.
- [x] Reject zero and overflowing path-buffer capacities before growth; add native contract tests for normal growth and invalid capacities.
- [x] Capture the QueryServiceConfig2W sizing-call result and Win32 error immediately.
- [x] Verify the required SERVICE_SID_INFO size before allocation and structure access, and pass the actual allocated byte capacity to the query.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens executable-path discovery and the disposable service configuration query. It does not establish executable authentication, production Restore authorization, or recovery behavior.


### 2026-12-07 — Batch #720: verify exact pipe and staging ACL permissions

- Added bounded validation of simple allow-ACE SID headers and declared SID extents before SID comparison.
- Require the named-pipe DACL to contain exactly SYSTEM and the restricted service SID with full access, plus the intended peer SID with read/write only; reject duplicate, unexpected, deny, object, or otherwise unsupported ACEs.
- Require staging-directory DACLs to contain exactly the service, harness, and SYSTEM full-access ACEs, plus only the explicitly permitted Authenticated Users traverse ACE on the parent; verify each mask and inheritance flag.
- Reject missing, duplicate, unexpected, or unsupported ACEs instead of silently ignoring them.

**Evidence boundary:** These checks make the disposable Windows probe's ACL assertions stricter. They do not authenticate a particular executable, prove production Restore authorization, or establish production recovery behavior.


### 2026-12-07 — Batch #721: compare mapped named-pipe access masks

- Corrected the named-pipe DACL verifier to compare file-object-mapped masks (`FILE_ALL_ACCESS` and `FILE_GENERIC_READ | FILE_GENERIC_WRITE`) rather than the generic access constants supplied in SDDL.
- Preserved the exact principal count, non-inheriting ACE requirement, duplicate rejection, unsupported-ACE rejection, and protected-DACL requirement.
- Windows #720 runtime evidence showed the verifier—not compilation—rejected the created pipe ACL. Linux, macOS, and Gitleaks passed #720.

**Evidence boundary:** This corrects the disposable probe's Windows ACL assertion. It does not establish production Restore authorization, executable authentication, or recovery behavior.


### 2026-12-07 — Batch #724: bound allow-ACE parsing to its containing ACL

- [x] Pass the containing ACL into the shared simple allow-ACE SID validator.
- [x] Validate the ACL address range, ACE-header location/alignment, and available bytes before reading ACE fields or SID payloads.
- [x] Reject ACE sizes that exceed the remaining ACL extent, in addition to malformed type, SID header, SID length, and padded payload checks.
- [x] Add a native synthetic-ACL contract test for a valid allow ACE and malformed deny, truncated, padded, invalid-revision, excessive-subauthority, and ACL-overrun cases.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This strengthens parsing of ACLs returned to the disposable Windows probe and tests malformed in-memory ACL fixtures. It does not implement production Restore, authenticate a particular client executable, or establish production recovery behavior.


### 2026-12-07 — Batch #725: correct synthetic SID test access

- [x] Access the synthetic ACE SID header through a SID* view of the SidStart payload when mutating revision and subauthority-count test fields.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This corrects the Windows-native synthetic test fixture's structure access. The #724 ACL-bound parser behavior is unchanged; production Restore remains unavailable.


### 2026-12-07 — Batch #726: fix service-object ACL verifier argument

- [x] Pass `actual_dacl`, the queried service-object ACL, into the ACL-bounded ACE parser instead of the out-of-scope `dacl` identifier.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This resolves the MSVC C2065 compile failure observed in #724 and #725. The service-object ACL policy is unchanged; production Restore remains unavailable.


### 2026-12-07 — Batch #727: validate ACL entry boundaries and sequence metadata

- [x] Accept only the supported ACL revisions used by the simple ACE verifier.
- [x] Walk every declared ACE entry and validate complete headers, DWORD-aligned sizes, and bounds within the ACL extent.
- [x] Require a supplied ACE pointer to match an actual declared entry boundary; reject pointers into ACE payloads or unused ACL storage.
- [x] Reject zero, excessive, or otherwise inconsistent AceCount values and malformed trailing ACE entries.
- [x] Extend the synthetic ACL contract tests for supported/unsupported revisions, count mismatches, misaligned sizes, interior pointers, unused space, and malformed trailing entries.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This strengthens structural validation of ACLs read by the disposable Windows probe. It does not implement production Restore, authenticate a particular client executable, or resolve the documented same-SID process limitation. Production Restore remains unavailable.


### 2026-12-07 — Batch #728: validate ACLs before diagnostic enumeration

- [x] Extract full ACL ACE-sequence validation into a reusable bounded snapshot helper.
- [x] Validate directory diagnostic ACL revision, count, each ACE header, aligned size, and in-ACL extent before reading any ACE metadata.
- [x] Enumerate only the validated ACE-header snapshot, avoiding repeated full-ACL scans.
- [x] Report malformed diagnostic ACLs as `dacl=<malformed>` and continue avoiding ACE SID dereferences.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens error-reporting behavior in the disposable Windows probe. It does not change production Restore, authenticate a client executable, or resolve the same-SID process limitation. Production Restore remains unavailable.


### 2026-12-07 — Batch #729: reuse validated ACL snapshots in verifiers

- [x] Validate named-pipe, SCM service-object, and staging-directory ACE sequences once before enumeration.
- [x] Reuse the bounded ACE-header snapshot and remaining ACL extent for each ACE SID check instead of rescanning the full sequence per entry.
- [x] Preserve exact principal allow-lists, access masks, inheritance flags, protected-DACL checks, and fail-closed behavior.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This reduces repeated validation work in the disposable Windows probe's authoritative ACL verifiers. It does not implement production Restore, authenticate a client executable, or resolve the same-SID process limitation. Production Restore remains unavailable.


### 2026-12-07 — Batch #730: bound ACL snapshot allocation by declared storage

- [x] Calculate the maximum physically possible ACE count from the ACL's remaining storage and minimum ACE-header size.
- [x] Reject an impossible declared count before reserving memory for the ACE snapshot.
- [x] Add synthetic native tests confirming valid snapshot order/identity and rejection of a count that cannot fit.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This prevents malformed ACL count metadata from driving an oversized snapshot reservation before structural validation. It does not implement production Restore, authenticate a client executable, or resolve the same-SID limitation.


### 2026-12-07 — Batch #731: exercise multi-entry ACL snapshots

- [x] Add a three-entry synthetic ACL and verify snapshot count, pointer identity, and entry order.
- [x] Verify exact-boundary sequences and structurally valid empty ACL snapshots.
- [x] Preserve the distinction between declared ACE entries and unused ACL storage.
- [x] Reject count overruns, a malformed middle ACE, and a final ACE that exceeds the remaining ACL extent.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These native synthetic tests exercise the disposable probe's ACL sequence parser. Empty structural ACLs are not accepted by policy verifiers that require exact principals and ACE counts. Production Restore remains unavailable; executable identity authentication and the same-SID limitation are unchanged.


### 2026-12-07 — Batch #732: verify per-entry remaining ACL extents

- [x] Assert the remaining ACL byte extent returned for each ACE in a three-entry snapshot.
- [x] Verify that trailing ACL slack is included only as remaining bounded storage, not treated as an ACE entry.
- [x] Verify exact-boundary extents for first, middle, and final ACE entries.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These assertions exercise the bounded extent supplied to the simple allow-ACE SID parser. They do not change authorization policy or implement production Restore.


### 2026-12-07 — Batch #733: validate ACL header metadata and capacity boundaries

- [x] Reject nonzero reserved ACL header fields before inspecting ACE entries.
- [x] Require the declared ACL size to be DWORD-aligned.
- [x] Test the exact maximum number of minimum-sized ACE headers that physically fit in an ACL.
- [x] Reject a declared ACE count one greater than that physical capacity.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These checks harden structural parsing in the disposable Windows probe. They do not change the authorization allow-lists, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.



### 2026-12-07 — Batch #734: validate ACL base-pointer alignment

- [x] Reject a null ACL pointer before accessing ACL fields.
- [x] Require the ACL base address to be DWORD-aligned before reading the typed ACL header.
- [x] Add a synthetic misaligned-base test that confirms rejection occurs at the pointer boundary.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This hardens the disposable Windows probe's structural ACL parser. The synthetic misaligned pointer is rejected before typed ACL fields are read and is never passed to Windows security APIs. Production Restore remains unavailable; executable identity authentication and the documented same-SID limitation are unchanged.



### 2026-12-07 — Batch #735: reject null and truncated ACL headers

- [x] Verify that the ACL sequence validator rejects a null ACL pointer.
- [x] Reject an ACL extent of zero bytes.
- [x] Reject an ACL extent one byte shorter than the fixed ACL header, even when no ACE entries are declared.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These synthetic tests isolate the fixed ACL-header precondition in the disposable Windows probe. They do not change authorization policy, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


### 2026-12-07 — Batch #736: test exact ACE flags and supported ACE types

- [x] Centralize exact ACE-flag comparisons across named-pipe, service-object, and staging-directory DACL verification.
- [x] Test the exact non-inheriting and object/container-inheriting flag sets used by those verifiers.
- [x] Reject unapproved inheritance, inherited, audit, and mixed ACE-flag combinations in synthetic contract tests.
- [x] Extend simple allow-ACE tests to reject object, callback, audit, and mandatory-label ACE types.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This adds regression coverage for the disposable Windows probe's existing fail-closed ACE format and inheritance policy. It does not broaden authorization, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


### 2026-12-07 — Batch #737: test simple allow-ACE SID parser boundaries

- [x] Reject a null ACE-header pointer before reading ACE fields.
- [x] Test direct-parser acceptance at the exact declared ACE extent.
- [x] Reject a caller-supplied remaining extent shorter than the ACE's declared size.
- [x] Reject SID subauthority counts whose implied payload length does not match the ACE bytes, including zero-count/non-empty-payload metadata.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These synthetic tests exercise the disposable Windows probe's lower-level simple allow-ACE SID parser and preserve its fail-closed behavior. They do not change authorization principals or masks, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


### 2026-12-07 — Batch #739: reuse the SID test baseline count

- [x] Reuse the original synthetic SID subauthority count for the excessive-count regression case instead of redeclaring the same local in the function scope.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI (all passed on workflow #739 attempt 3).

**Evidence boundary:** This corrects a native test compilation error only. The SID parser, authorization principals, and access masks are unchanged. The #738 macOS cancellation occurred while its runner was queued and is an infrastructure cancellation, not a macOS test failure.


### 2026-12-07 — Batch #740: verify protected DACL descriptor metadata

- [x] Centralize security-descriptor control validation for the named-pipe, SCM service-object, and staging-directory DACL verifiers.
- [x] Require the supported security-descriptor revision plus both DACL-present and DACL-protected control bits.
- [x] Add synthetic native tests for null descriptors, absent DACLs, unprotected DACLs, protected DACLs, cleared protection, and unsupported descriptor revisions.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This tightens metadata checks around the disposable Windows probe's existing exact ACL allow-lists. It does not broaden authorization, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


### 2026-12-07 — Batch #741: require self-relative protected DACL descriptors

- [x] Require the shared security-descriptor validator to see the self-relative representation returned by the Windows security-information query APIs.
- [x] Preserve the supported descriptor revision and both DACL-present and DACL-protected requirements.
- [x] Add native contract coverage rejecting absolute descriptors and unprotected self-relative DACLs, accepting a protected self-relative DACL, and rejecting an unsupported revision.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This tightens representation checks for descriptors read by the disposable Windows probe. Authorization principals, masks, and ACE inheritance policy are unchanged. It does not implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


### 2026-12-07 — Batch #742: fix self-relative descriptor test field access

- [x] Access the revision byte in the self-relative synthetic descriptor through an explicit `SECURITY_DESCRIPTOR_RELATIVE*` view, rather than dereferencing the generic `PSECURITY_DESCRIPTOR` pointer.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This corrects the Windows-native test fixture compile error from #741. The descriptor validator and authorization policy are unchanged; production Restore remains unavailable.


### 2026-12-08 — Batch #750: exhaustively test reserved ACL metadata

- [x] Exercise all 256 possible values of the byte-sized ACL Sbz1 field; accept only zero.
- [x] Exercise all 65,536 possible values of the word-sized ACL Sbz2 field; accept only zero.
- [x] Keep the fixture otherwise structurally valid so each case isolates the reserved-field contract.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These are synthetic structural-parser tests for the disposable Windows probe. They do not change authorization policy, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


### 2026-12-08 — Batch #751: correct reserved-field test fixture reset

- [x] Reset the revision on the dedicated empty-ACL fixture after the exhaustive revision-byte loop, rather than resetting a separate ACL fixture.
- [x] Keep the Sbz1 and Sbz2 exhaustive matrices isolated to their intended reserved-field values.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This corrects the #750 synthetic test setup only. The ACL validator and authorization policy are unchanged; production Restore remains unavailable.


### 2026-12-08 — Batch #752: exhaust ACL and ACE size word domains

- [x] Exercise all 65,536 possible ACL declared-size values against a bounded zero-entry ACL fixture.
- [x] Accept only sizes large enough for the fixed ACL header and aligned to DWORD boundaries.
- [x] Exercise all 65,536 possible ACE declared-size values against a maximum-sized bounded ACL fixture.
- [x] Accept only complete ACE extents that meet the minimum header size, DWORD alignment, and remaining ACL-storage boundary.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These exhaustive synthetic tests exercise structural size checks in the disposable Windows probe. They do not change authorization policy, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


### 2026-12-08 — Batch #754: exhaust ACL AceCount word domain

- [x] Exercise all 65,536 possible WORD values for ACL AceCount against a fixture containing exactly eight complete, minimum-sized ACE headers.
- [x] Accept counts from zero through the eight-entry physical capacity.
- [x] Reject every count exceeding the fixture's physically available ACE capacity.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This adds exhaustive synthetic coverage for the disposable probe's ACL structural parser. It does not change authorization policy, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


### 2026-12-08 — Batch #755: test interruption after live candidate copy

- [x] Add a test-only process pause after the requested restore candidate is copied into the live SQLite connection and before verification begins.
- [x] Forcefully terminate the child process at that boundary and verify a fresh process remains blocked by the persistent recovery marker.
- [x] Verify the copied database is not treated as safe merely because the copy completed; retain the encrypted pre-restore archive and clean only the abandoned private workspace.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a deterministic hosted test of the restore transaction's post-copy/pre-verification crash boundary. It does not establish physical power-loss durability or enable Restore in the UI; production Restore remains unavailable.


### 2026-12-08 — Batch #756: retain startup block when recovery-marker clearing fails

- [x] Inject recovery-marker clear failure after the requested restore candidate has been copied and verified.
- [x] Inject recovery-marker clear failure after the original database has been restored and verified through rollback.
- [x] Confirm both paths return an explicit error, retain the persistent startup block, and preserve the expected database contents.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These deterministic tests cover marker-clear failures in both successful replacement and successful rollback paths. They do not establish physical power-loss durability or enable Restore for users.


### 2026-12-08 — Batch #757: fail closed when recovery-marker persistence fails

- [x] Inject failure while saving the persistent recovery marker before any restore copy begins.
- [x] Assert requested and rollback candidate copies, verification, and marker clearing are never attempted after marker persistence fails.
- [x] Confirm startup is not left blocked by a marker that was never persisted and the original live database remains unchanged.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This verifies the restore lifecycle's pre-write fail-closed boundary using deterministic failure injection. It does not establish physical power-loss durability or enable Restore for users.


### 2026-12-08 — Batch #758: preserve recovery block after marker-removal durability failure

- [x] Add a recovery-marker clearing operation seam for deterministic filesystem failure testing.
- [x] If Unix directory synchronization fails after marker removal, attempt to recreate and durably persist the recovery marker before returning an error.
- [x] Test the unlink-success/directory-sync-failure boundary and confirm fresh startup remains blocked by the recreated marker.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a best-effort fail-closed recovery path when directory synchronization reports failure. If marker recreation also fails, the operation returns a critical error and explicitly warns that the encrypted safety archive must be preserved; it cannot guarantee recovery under simultaneous filesystem failures.


### 2026-12-08 — Batch #760: exercise recovery-marker clear failure ordering

- [x] Verify a failed marker unlink prevents directory synchronization and marker recreation, while retaining the original valid marker.
- [x] Verify a malformed marker is rejected before any injected unlink, sync, or recreation operation can run.
- [x] On Unix, inject both directory-sync and marker-recreation failures and assert a critical error explicitly directs preservation of the encrypted safety archive.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These tests exercise deterministic operation ordering and the documented simultaneous-filesystem-failure boundary. They do not guarantee recovery if the filesystem cannot persist a replacement marker, establish physical power-loss durability, or enable Restore for users.


### 2026-12-08 — Batch #761: test marker recreation uncertainty and non-Unix clearing

- [x] Exercise the Unix case where marker recreation writes a valid marker but reports a durability failure; assert the marker is validated and continues blocking startup, including in a fresh process.
- [x] Exercise the non-Unix clear contract; assert successful marker removal does not invoke Unix-only directory-sync or marker-recreation callbacks and a fresh process can start.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These tests distinguish a recreation error from proof that no marker exists, and lock down the existing non-Unix behavior. They do not establish physical power-loss durability or enable Restore for users.


### 2026-12-08 — Batch #762: adversarial recovery-marker document validation

- [x] Add a malformed-document matrix covering empty/scalar/non-object JSON, missing and duplicate fields, wrong types, invalid timestamps, unsupported reason codes, unknown fields, and trailing data.
- [x] Verify every rejected marker continues blocking startup, cannot be cleared, and remains byte-for-byte unchanged.
- [x] Verify both the current recovery reason and the explicitly supported legacy reason remain valid blocking markers.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This expands parser/schema regression coverage for the recovery marker. It does not establish resistance to every filesystem race or physical power-loss durability, and does not enable Restore for users.


### 2026-12-08 — Batch #763: expand recovery-marker numeric and key-encoding boundaries

- [x] Reject floating-point, boolean, null, negative, and overflowing formatVersion values.
- [x] Reject non-string and empty reason codes, plus floating-point, boolean, null, negative, and overflowing createdAt values.
- [x] Reject duplicate field names even when one occurrence uses an escaped JSON key spelling.
- [x] Verify a valid marker padded to exactly the 256-byte limit is parsed and continues blocking startup without mutation.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This adds parser boundary regression tests only. It does not change accepted marker formats or recovery behavior, establish resistance to every filesystem race or physical power-loss durability, or enable Restore for users.


### 2026-12-08 — Batch #764: prevent blocking on non-regular Unix recovery markers

- [x] Open Unix recovery markers with nonblocking semantics while retaining no-follow and close-on-exec protections.
- [x] Add a FIFO regression test proving startup rejects a named-pipe marker without waiting for a writer or modifying the FIFO.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The nonblocking flag affects the Unix marker open path; regular marker files retain their existing validation. This test does not establish resistance to every filesystem race or physical power-loss durability, and Restore remains unavailable to users.


### 2026-12-08 — Batch #765: block startup during an active restore

- [x] Treat a busy cross-process restore-workspace lock as a startup-blocking condition instead of ignoring it.
- [x] Prevent a new application instance from opening SQLite while another process owns the restore transaction lock.
- [x] Extend the independent-process lock regression: startup must reject while the child owns the lock, preserve its workspace, and proceed with cleanup after the child exits.

**Evidence boundary:** This prevents a new instance from proceeding through startup while an existing restore transaction holds the workspace lock. It does not provide a lifetime single-instance lock for already-running applications or prove cross-process SQLite coordination for every concurrent access pattern. Restore remains unavailable to users.


### 2026-12-08 — Batch #766: lifetime single-instance exclusion

- [x] Add a dedicated application-instance lock, separate from the restore-workspace transaction lock.
- [x] Acquire the instance lock before recovery checks and database opening, then retain its file handle in Tauri-managed application state for the full app lifetime.
- [x] Add independent-process proof that a second instance is rejected while the first retains the lock.
- [x] Verify the two lock domains remain independent so the active app can still acquire the restore transaction lock.
- [x] Add Unix and Windows reparse/symlink rejection tests for the instance lock path.

**Evidence boundary:** This prevents a second midSunday process from starting while the first process retains its instance lock. It does not claim protection against a malicious same-user process that deliberately bypasses application startup, nor does it establish cross-process coordination with external SQLite clients.


### 2026-12-08 — Batch #767: harden application and restore lock lifecycle
- Open both lock-file types with nonblocking semantics on Unix while retaining no-follow protection; reject FIFO paths without waiting for a peer.
- Verify owner-only permissions for both the restore-workspace lock and lifetime application-instance lock.
- Add an independent-process lifecycle test proving a second instance is rejected while the owner is alive and a fresh instance can acquire the lock after the owner process terminates.
- Preserve separate lock domains and existing Windows reparse-point protections.

**Evidence boundary:** These checks validate lock-path handling and OS lock release under process termination. They do not defend against arbitrary same-user programs that bypass application startup or establish coordination with external SQLite clients.


### 2026-12-08 — Batch #768: combine known GGUF and KV-cache memory evidence
- Extend per-model memory evidence with a checked lower-bound sum of known GGUF tensor payload bytes and the estimated FP16 KV cache for the configured context.
- Compare that known-component total with currently available system RAM, reporting incomplete metadata, unavailable hardware, partial tensor analysis, and above/below-available-RAM cases distinctly.
- Surface the component total, percentage, and explicit limitations in the model library UI.
- Keep GPU inventory separate; do not claim GPU offload support, model compatibility, or a fit guarantee.


### 2026-12-08 — Batch #774: author the versioned local LLM performance suite

- [x] Add a fixed synthetic benchmark suite covering short, medium, and long English prompts, Pakistani Urdu script, Roman Urdu, and Urdu-English code-switching.
- [x] Assign stable case IDs and a version; require a suite-version change when prompts or output-token limits change.
- [x] Define bounded warm-up and measured-run options, defaulting to one warm-up and three measured repetitions per case.
- [x] Add deterministic aggregation for minimum/median/maximum latency, first-content latency, tokenizer-backed end-to-end output rate, and peak sampled process memory.
- [x] Keep warm-up samples out of measured summaries and preserve unavailable token/memory observations without inventing values.
- [x] Ensure the benchmark sample schema stores only case IDs and numeric observations, never prompt text, model replies, conversation history, or user memory.

**Evidence boundary:** This creates the versioned test dataset and aggregation contract only. The suite is not yet executable from the UI, result records are not yet persisted, and no model, Urdu-quality, or hardware recommendation is approved.


### 2026-12-08 — Batch #775: execute the local performance benchmark

- [x] Add an exclusive benchmark lifecycle to the runtime coordinator; reject overlapping chat, startup, shutdown, and recovery operations.
- [x] Execute the versioned six-case synthetic suite against the already-running local model with fixed generation settings and bounded run counts.
- [x] Collect only case IDs and numeric timing/token/memory observations; discard generated text and never include conversation history or saved memory.
- [x] Stream case/run progress through a local event channel and support cancellation during a generation or between cases.
- [x] Return partial summaries when cancelled.

**Evidence boundary:** This adds the execution engine and local progress/cancellation API. UI presentation and on-device result history are separate integration steps; no model quality or hardware compatibility is certified.


### 2026-12-08 — Batch #776: benchmark runner UI

- [x] Add the Local AI settings benchmark panel and run/cancel controls.
- [x] Stream live suite progress and identify the current case and warm-up/measured phase.
- [x] Display completion status, run counts, suite/model context and per-case latency/token-rate/memory summaries.
- [x] Guard chat submission and runtime start/stop actions while the benchmark is active.
- [x] Clearly label measurement limitations and that reports are not persisted yet.

**Evidence boundary:** Benchmark reports remain in memory for the current app session. Persistent local history and export are a separate milestone.


- [x] Add private SHA-256 model identity to benchmark history and compare only reports with matching model, suite, context, and repetition settings; retain legacy reports as explicitly non-comparable.


### 2026-12-08 — Batch #782: export privacy-safe benchmark history

- [x] Add a versioned JSON export containing the retained aggregate benchmark reports and export timestamp.
- [x] Add a native save-file flow in Local AI settings; exporting is explicit and remains on the user's chosen local destination.
- [x] Keep prompts, generated answers, raw samples, conversation/memory data, executable/model paths, and process identifiers out of the export.
- [x] Reject empty exports, oversized export documents, and attempts to overwrite the private benchmark-history database.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** Export copies only the already-persisted aggregate history. It does not upload reports, import external reports, change retention, or certify model quality or hardware compatibility.


### 2026-12-08 — Batch #783: explain model resource readiness without claiming fit

- [x] Add deterministic, evidence-only model resource guidance with unavailable, incomplete, critical, caution, and provisional states.
- [x] Prioritise an FP16 KV-cache estimate that alone exceeds current available RAM as a critical warning; distinguish it from the weaker known tensor-payload-plus-KV lower-bound comparison.
- [x] Flag incomplete tensor analysis and limited available-memory headroom; explain practical next steps such as reducing context and benchmarking.
- [x] Surface the guidance beside each model's existing host-memory evidence in Local Model Library.
- [x] Keep GPU inventory separate and do not infer runtime offload support, select/switch models, or change settings automatically.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The advisory is a point-in-time explanation, not a compatibility verdict or model-fit guarantee. Tensor payload is not measured resident RAM; runtime overhead, compute buffers, concurrent workloads, and actual backend placement remain unmeasured. Physical-device benchmarks are still required.


### 2026-12-08 — Batch #785: make local benchmark comparisons evidence-safe

- [x] Compare only fully completed reports with the same verified model SHA-256, suite version, context length, and warm-up/measured repetition settings.
- [x] Require the full configured measured sample count for each compared case; do not compare partial or cancelled runs as if they were complete.
- [x] Compare median generation duration, first-content latency, end-to-end output-token rate, and peak sampled resident memory when both reports contain the required observations.
- [x] Preserve unavailable metrics and zero-baseline percentage changes as unavailable rather than inventing a percentage.
- [x] Explain why same-model reports are not comparable instead of silently omitting the reason.
- [x] Add dependency-free regression tests for model/configuration mismatches, cancelled/incomplete reports, partial case samples, missing optional metrics, and zero baselines.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These comparisons describe observed performance differences for the exact matching model fingerprint and benchmark settings. They do not measure model answer quality, certify hardware compatibility, establish a model-fit guarantee, or prove that a performance change is caused by a particular system change.

### 2026-12-09 — Batch #795: cross-model benchmark evidence

- [x] Add a distinct comparison path for reports with different verified model-file SHA-256 fingerprints; preserve the existing same-model comparison behaviour.
- [x] Require fully completed reports and full configured measured samples for every compared case.
- [x] Require matching reported OS/CPU/processor/RAM context, verified llama-server executable fingerprint, context length, CPU-thread setting, suite version, and warm-up/measured repetitions.
- [x] Display cross-model comparisons in Saved benchmark history with model fingerprint prefixes, model file sizes, and per-case generation, first-content, output-rate, and sampled-memory observations.
- [x] Keep unavailable optional metrics unavailable and explain comparison exclusions.
- [x] Add regression tests for valid cross-model comparison, identical/missing identities, hardware/runtime/configuration mismatch, partial runs, and malformed metric evidence.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This is a pairwise comparison of observed performance under matching reported conditions. It does not rank every installed model, measure response quality, prove that either model fits available memory, certify GPU acceleration, establish universal performance, or automatically select/change a model. Physical-device validation remains outstanding.


### 2026-12-09 — Batch #797: GPU-aware benchmark evidence

- [x] Capture Windows display-adapter inventory and OS-reported local/non-local memory-budget observations in each local benchmark report.
- [x] Preserve adapter names, vendor/device IDs, dedicated-memory figures, software-adapter status, and explicit unsupported/unavailable states; never infer GPU acceleration support.
- [x] Persist GPU evidence inside the existing environment JSON, preserving legacy reports without fabricating missing GPU data or requiring a database schema migration.
- [x] Require complete detected GPU inventory and matching adapter identity before same-model or cross-model comparisons; ignore volatile budget values for identity matching while retaining them as observations.
- [x] Display captured GPU inventory and local memory-budget observations in benchmark history and current reports.
- [x] Add regression coverage for missing GPU evidence and changed adapter identity.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** GPU inventory and OS memory budgets do not prove inference-backend support, active GPU offload, free VRAM, model fit, or performance. Non-Windows platforms currently report adapter enumeration as unsupported; their reports remain readable but are excluded from direct benchmark comparisons until equivalent reliable inventory is implemented.


### 2026-12-09 — Batch #798: close semantic appearance-token gaps

- [x] Define shared semantic aliases for border, muted surface, primary/muted text, danger, and warning treatments so newer model/system panels resolve to the active theme instead of relying on generic fallback colours.
- [x] Make dark colour-scheme behaviour explicit and use a higher-contrast danger token in light and system-light appearances.
- [x] Add regression tests for all five approved theme identities, light/dark palette coverage, system-light variants, accessible theme/mode controls, and local appearance-preference persistence.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** This closes missing semantic CSS-token definitions and adds static regression coverage for the existing appearance controls. It does not complete the overall UI design, prove contrast for every component/state, or replace visual and accessibility testing on physical displays.


### 2026-12-09 — Batch #800: local custom-theme creator foundation

- [x] Add a bounded, validated on-device custom-theme collection (up to 12 themes), with malformed-storage recovery and no account or network dependency.
- [x] Add Simple mode for a base colour and Advanced mode for independently tuning accent and neutral surfaces.
- [x] Generate coordinated light and dark semantic token palettes and choose black/white accent foreground by measured contrast; block saving when neither foreground reaches the 4.5:1 text contrast target.
- [x] Add save/apply, edit, duplicate, delete, rename-through-edit, and a live palette preview in Appearance settings.
- [x] Preserve the five built-in theme identities and the existing appearance mode, text-size, spacing, and motion preferences.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The creator is a first functional palette editor, not final visual approval of every generated palette. Its preview shows the selected palette ingredients in Settings; full-app visual review, broader per-component contrast checks, and refinement against user-provided design references remain necessary. The 60:30:10 principle remains flexible guidance, not a hard constraint.


### 2026-12-09 — Batch #804: visual theme previews

- [x] Add compact miniature interface previews to all five built-in theme choices, showing sidebar, workspace surface, message card, and accent action together.
- [x] Add a generated palette preview to each saved custom theme row.
- [x] Add regression coverage that every built-in theme includes preview tokens and custom themes use generated palette tokens.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** These are compact theme-selection previews, not a full-size interactive application preview. Theme selection still applies immediately; a separate preview-before-apply and cancel/revert flow remains future work. The 60:30:10 balance remains a flexible visual guideline, not a fixed ratio.


### 2026-12-09 — Batch #806: preview themes before applying

- [x] Stage built-in and saved custom theme selections without changing the active appearance.
- [x] Show a larger interface preview with sidebar, workspace, conversation surface, and accent action.
- [x] Add explicit Apply and Cancel preview actions; applying records the prior theme for a one-step Revert.
- [x] Change custom-theme creation to save and preview rather than silently applying the new theme.
- [x] Add regression coverage for staged selection and Apply/Cancel/Revert controls.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The preview is a representative static interface mock-up using the selected theme's dark semantic palette. It is not a live clone of every application screen or a guarantee that every component/state has been visually reviewed. Appearance mode, text size, spacing, and motion controls remain immediate preferences.


### 2026-12-09 — Batch #808: repair theme preview CI regressions

- [x] Replace template-only conditional syntax with valid React TSX conditional rendering (introduced in #807 after the #806 compiler failure).
- [x] Update the existing theme accessibility test to assert the staged preview selection state rather than the former immediate-apply state.
- [x] Add a regression check that the theme preview controls use React conditional rendering and contain no template directives.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**CI findings:** #806 failed TypeScript compilation because template-style conditional blocks were inserted into TSX. #807 fixed the JSX syntax; its three-platform frontend test then exposed an outdated assertion in the pre-existing appearance test. The new batch updates that assertion to the intended staged-selection behavior.


### 2026-12-09 — Batch #813: live full-interface custom-theme drafting preview

- [x] Replace the creator's colour-swatch-only preview with a representative interface preview showing sidebar, workspace, conversation surface, and accent action.
- [x] Rebuild the draft palette from the current Simple or Advanced editor values on every change, without saving or applying the draft.
- [x] Render the draft in the effective Light, Dark, or Follow System mode using the same palette generator as saved custom themes.
- [x] Keep invalid/incomplete hex input safe by previewing a clearly deterministic fallback until valid values are entered; saving validation remains unchanged.
- [x] Add regression coverage for live draft tokens, interface surfaces, and active appearance mode.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The creator preview is a representative static interface mock-up, not a live rendering of every application component or a substitute for physical-display contrast and accessibility review.


### 2026-12-09 — Batch #814: custom-theme text contrast report

- [x] Audit representative text/background combinations generated by the custom-theme palette for the active Light, Dark, or Follow System preview mode.
- [x] Measure contrast using WCAG relative luminance and the 4.5:1 normal-text target.
- [x] Show a concise pass state or list specific foreground/background pairs that need attention, without silently changing user-selected colours.
- [x] Keep existing accent-save validation and theme persistence behaviour unchanged.
- [x] Add regression tests for audit coverage, measured ratios, pass/fail thresholds, and deliberately low-contrast palettes.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** The report checks eight representative text/background combinations in the generated preview palette. It is not a complete WCAG audit of every control, icon, focus state, disabled state, image, or application screen, and does not certify overall accessibility.


### 2026-12-09 — Batch #815: portable custom-theme import and export
- [x] Export saved custom palettes to a versioned JSON file containing only theme names and colour values.
- [x] Import the documented format with strict schema, version, entry-count, colour, and 64 KB size validation.
- [x] Merge imports without overwriting existing themes; skip duplicate names and respect the 12-theme local limit.
- [x] Resolve colliding imported IDs safely while preserving existing theme identity.
- [x] Provide clear success, skipped-item, and validation feedback in the theme editor.
- [x] Add regression tests for export format, malformed/unsupported/oversized files, duplicate handling, ID collisions, and capacity limits.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Privacy boundary:** Export files contain only custom theme names and palette colours. No conversations, memories, account data, model paths, or other application settings are included. Exporting is explicit; imports merge and never silently replace existing themes.


### 2026-12-09 — Batch #816: close import/export regression-test gaps
- [x] Import the new pure theme-transfer helpers directly into the appearance test module so behavior tests execute.
- [x] Use the explicit React ChangeEvent type import for the JSON file input handler.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**CI hardening:** This follow-up addresses test/type integration discovered during source review of #815. Portable import/export behavior is unchanged.


### 2026-12-10 — Batch #858: preserve legacy benchmark history during portable transfer

- [x] Permit versioned JSON import of valid summary-less legacy history entries while continuing to validate all report metadata and hardware context.
- [x] Apply the full evidence validator to every non-empty imported summary set; do not weaken validation for current reports.
- [x] Preserve empty evidence through import/export round-trips and make repeated imports idempotent.
- [x] Keep summary-less completed legacy rows out of comparison selection unless all six case summaries are present.
- [x] Add Rust and frontend regression coverage for legacy round-trips and comparison exclusion.
- [ ] Verify Windows, Linux, macOS, and Gitleaks CI.

**Evidence boundary:** Legacy rows remain available as historical references only. No measurements are reconstructed, and these rows cannot be used to produce same-model or cross-model comparisons.


## Launch-readiness security scanning — deferred until product completion

**Timing decision:** Do not run these two standalone scans during routine feature development or after every implementation batch. Revisit this work only after the midSunday product implementation is complete and immediately before public launch, as one dedicated launch-readiness security-hardening task. This avoids repeatedly interrupting feature work while the repository is still changing.

At that final security pass, create and validate two independent GitHub Actions workflows, separate from the cross-platform build workflow:

1. **Credential and secret history scan (Gitleaks):** scan the complete fetched Git history and all fetched refs, not only the current working tree or latest commit. Use a full-history checkout and Gitleaks Git mode with `--log-opts="--all"`. Detect supported API keys, access tokens, passwords, private keys, connection strings, and other credential patterns. Keep reports redacted; never print matched secret values in CI logs.
2. **Personal-data history scan:** separately inspect added file-content lines across Git history for exposed email addresses and international phone numbers. Do not treat Git author/committer metadata as repository-file leaks. Redact matched values in CI output. Keep placeholder/example domains explicitly exempt and maintain tests for false-positive boundaries. Expand carefully with reviewed patterns for additional personal data; address detection is not claimed until a reliable, tested rule exists.

These launch-readiness workflows must be independent of the cross-platform build workflow so security findings can be triaged separately from packaging. Run the full scans once as part of the final audit, investigate every finding, remediate genuine exposures, document false-positive decisions and scanner limitations, and require clean/approved results before release. If a real credential was committed, revoke/rotate it immediately; rewriting Git history does not make an exposed credential safe. A clean scan is not proof that every possible secret or personal detail is absent.

**Until that final pass:** retain the existing Gitleaks job in the cross-platform build workflow. Do not add the standalone secret-history or personal-data-history workflows to routine CI, and do not repeat the full sensitive-data history scan after each main development batch.

**Outstanding follow-up:** A previous experimental personal-data scan reported one possible international phone-number match in historical added content at `prototype/desktop-shell/src-tauri/src/conversation_store.rs` (commit `31c08464e066`). This has not been confirmed as real personal data or a false positive. Revisit the original historical context during the final security audit; keep the matched value redacted in all notes and logs.

**Status:** Deferred launch-readiness requirement — not implemented or validated as a release gate.

### 2026-12-12 — Batch #950: bind macOS bundle fingerprints to Contents identity
- [x] Include the opened Contents directory's device and inode in the executable metadata fingerprint, alongside the already descriptor-derived bundle-root identity.
- [x] Add a regression test proving replacement of Contents at the same pathname changes the fingerprint even when Info.plist and executable contents are identical.
- [x] Record the verified shared-Contents-descriptor behavior from #949 and the preceding root-identity verification from #946.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI — workflow #950 passed all four checks.

**Security boundary:** Directory identity is a freshness signal for the catalog's bounded metadata fingerprint. It is not code-signature validation, notarization verification, malware detection, or proof of application trustworthiness.


### 2026-12-12 — Batch #951: bind macOS executable-directory identity
- [x] Include the opened Contents/MacOS directory's device and inode in the application metadata fingerprint.
- [x] Add a regression test that replaces the MacOS directory while preserving and moving the original executable file into the replacement directory.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI — workflow #951 passed all four checks.

**Security boundary:** This adds another filesystem freshness signal; it does not establish executable authenticity or trust.


### 2026-12-12 — Batch #952: reject macOS catalog metadata mutation during collection
- [x] Compare descriptor-derived Contents/MacOS directory metadata before and after enumeration; reject the snapshot if its identity, mode, size, or high-resolution change timestamps differ.
- [x] Add regression coverage for a directory entry added after the initial metadata snapshot.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI — the corrected final commit in workflow #953 passed all four checks. The intermediate workflow #952 macOS failure was corrected before #953.
 
**Security boundary:** This detects observable filesystem metadata changes during collection; it is not a transactional filesystem snapshot or application trust validation.

### 2026-12-12 — Batch #953: stable macOS Info.plist reads
- [x] Compare opened Info.plist metadata before and after the bounded read; fail closed if file identity, size, mode, or high-resolution modification/change timestamps differ.
- [x] Add regression coverage for a same-size in-place Info.plist rewrite while preserving the original file inode.
- [x] Verify Windows, Linux, macOS, and Gitleaks CI — corrected final commit workflow #955 passed all four checks; intermediate workflow #954 failed macOS before the test-import correction.


## Whole-codebase review, architecture health, and pre-launch audit

midSunday must be reviewed as one connected product, not only as the files touched by the latest implementation batch. The purpose is to prevent duplicated logic, conflicting responsibilities, hidden cross-module assumptions, and late discovery of security, reliability, or platform gaps. Reviews must protect working behaviour and must not become broad refactors for style alone.

### Ongoing module reviews
- Revisit related modules periodically, approximately every 5–8 substantial implementation batches, and sooner after major architectural changes or repeated failures.
- Check whether new work duplicates an existing helper, validator, permission boundary, persistence operation, or platform abstraction before adding another implementation.
- Maintain a lightweight implementation inventory for major subsystems: module/path, responsibility, public entry points, shared helpers, persistence owner, and platform-specific variants. Update it as part of relevant source batches rather than creating a separate documentation-only workflow.
- Before writing a new helper or feature path, search repository-wide for existing names, equivalent behaviour, call sites, tests, and platform implementations; inspect the full relevant definitions rather than relying on search snippets alone.
- Compare suspected duplicates by contract and side effects: validation rules, bounds, error semantics, permissions, persistence, concurrency, and platform guarantees. Similar syntax alone is not sufficient evidence of duplicate responsibility.
- For each suspected duplicate, record both locations, the shared responsibility (if any), behavioural differences, and a proposed disposition: reuse, consolidate behind a shared helper, keep separate with an explicit reason, or investigate further.
- Prefer one authoritative implementation for genuinely shared policy (for example, validation limits, permission decisions, serialization contracts, and error mapping). Add regression tests before consolidation and preserve platform-specific behaviour where the operating systems expose different capabilities.
- Recheck the inventory and prior duplicate findings during each periodic module review and when a new batch touches an existing subsystem; verify that new code has not recreated logic already consolidated elsewhere.
- Review module responsibility, dependency direction, shared state, lock ownership, error mapping, resource bounds, cancellation, and test coverage.
- Record confirmed defects separately from maintainability concerns and optional improvements. Do not treat large file size, repeated-looking code, or a stylistic preference as proof of a defect.

### Dedicated whole-codebase audit during development
Perform a read-only audit across the complete tracked repository before committing to another major direction, and repeat it when architecture changes materially. Include:
- Frontend components, application state, asynchronous request lifecycles, theme/accessibility behaviour, IPC payload validation, and user-visible error handling.
- Rust/Tauri command boundaries, module responsibilities, blocking versus asynchronous work, worker lifecycle, cancellation, synchronization, and error propagation.
- SQLite stores, schema migrations, data retention, imports/exports, backup/restore, crash recovery, and database access from command handlers.
- Local model inventory, GGUF parsing/fingerprinting, inference process lifecycle, runtime networking restrictions, resource estimates, and model leases.
- Microphone privacy gates, Awareness, Push-to-Talk, Voice Conversation, audio callback constraints, speech-model lifecycle, transcription, and speech output.
- Hardware inventory, adaptive capability assessments, live monitoring, GPU platform support, and unsupported/unavailable evidence states.
- PC Control permissions, approval/consumption lifecycle, selected-folder capabilities, application discovery/launching, filesystem race resistance, and operating-system-specific integrations.
- Tauri capabilities, IPC command registration, build scripts, dependency versions, package configuration, CI workflows, tests, documentation, and release configuration.
- Cross-module interactions, including permission revocation during work, concurrent operations, shutdown, application restart, malformed persisted data, and partial failures.

For each finding, record the affected paths and concrete evidence. Classify it as a confirmed defect, a reliability/security risk, a maintainability concern, an optional improvement, intentional duplication with a reason, or an area reviewed with no change needed. Prioritize by user impact, privacy/security, data integrity, reliability, and platform reach. Preserve existing public behaviour unless a deliberate product change is approved.

### Audit-to-remediation workflow
- Keep the audit read-only; do not mix speculative changes into the inspection itself.
- Fix confirmed and sufficiently important findings through ordinary substantial source implementation batches, with focused regression tests and the existing Windows, Linux, macOS, and Gitleaks checks.
- Do not create an audit-only implementation commit or a separate documentation-only workflow.
- Reuse existing helpers and abstractions when their contracts fit. Introduce a new abstraction only when it removes a real responsibility or safety gap.
- Use the implementation inventory and repository-wide duplicate search as a pre-change checklist; do not create a second helper merely because an existing one is in another module. If reuse would create an unhealthy dependency, document the boundary and keep the implementations separate deliberately.
- Keep implementation status and changelog limited to completed, CI-verified work. Keep audit plans and future review requirements in this Roadmap.

### Comprehensive pre-launch review
Before a public release, repeat the whole-codebase audit with release-specific checks for security and privacy boundaries, local/offline behaviour, data lifecycle and deletion, dependency and licence obligations, installation/update/uninstallation, backup/restore, crash recovery, model and speech asset management, OS-specific permissions, and release packaging. Include physical-device validation for supported Windows, Linux, and macOS environments, including representative low-memory hardware, audio devices, and available GPU configurations. Run the separately deferred full Git-history secret scan and personal-data review as part of the pre-launch gate; ordinary per-batch CI is not a substitute for that final review.

**Evidence boundary:** A source audit and hosted CI do not certify physical hardware compatibility, installer behaviour, real microphone/GPU operation, or production readiness. Record those validations only after they have actually been performed.


## Region-aware default response language

- Keep the user's country/region and response-language choice separate. The region profile may be Automatic, Pakistan, or Other / international; the user can override automatic detection at any time.
- Automatic region detection is local only: use the operating-system/browser locale and region as the strongest hint, with the device time zone as a supporting hint (including Asia/Karachi). Never use IP geolocation or a network lookup.
- On a fresh installation, "Use region default" selects Roman Urdu for a detected or manually selected Pakistan profile, including when the user writes in English or Urdu script. Other / international keeps Automatic message matching unless the user chooses a language.
- Preserve existing installations' saved reply-language choices; adding region support must not silently change an existing user's preference.
- Provide user-controlled response choices: region default, Automatic (match the conversation), English, Urdu script, and Roman Urdu. Apply the same response-language preference to typed chat and Voice Conversation; speech recognition language remains separate.
- A clear language request in the current message (for example, "Reply in English") overrides the saved default for that reply only. It must not modify or persistently replace the user's Settings choice.
- [ ] Validate locale/time-zone detection and manual region override on Windows, Linux, and macOS; verify no network or IP-based lookup is introduced.
- [ ] Evaluate per-message language overrides across typed chat and Voice Conversation, including Roman Urdu, Urdu script, English, and mixed-language messages.

## Natural Pakistani Roman Urdu and Urdu-English conversation

midSunday must support the informal Roman Urdu style commonly used in everyday Pakistani internet and chat conversations, alongside Urdu script and English. This is a language and interaction requirement, not merely a translation feature.

- Understand common spelling variants and informal forms such as "Kia haal chaal hain?", "Kesy ho?", "Kya scene hai?", and "Yaar, that's amazing"; interpret intent from context rather than requiring standardized spelling.
- Understand and generate natural Urdu-English code-switching within the same sentence or conversation.
- When the user writes casually in Roman Urdu, respond naturally in a compatible conversational style; do not force formal Urdu, Urdu script, or English-only replies.
- Avoid exaggerated slang, unnatural imitation, or unsolicited correction of informal spelling. Preserve Urdu script when the user writes in Urdu script unless they request transliteration.
- Evaluate text understanding and generation separately from speech recognition and speech synthesis. Include spelling variation, abbreviations, regional vocabulary, mixed-language turns, and conversational tone in the benchmark dataset, with fluent Pakistani Urdu reviewers.
- [x] Expose clear language/script preferences (Automatic, English, Urdu script, and Roman Urdu) for generated replies; #1045 passed all four CI checks. Voice input/output support must be validated independently; Roman Urdu text support does not prove speech recognition or TTS quality.
- [x] Extend the Greetings Editor and local first-launch/daypart greetings to Roman Urdu, using the saved reply-language preference when explicitly selected; #1047 passed all four CI checks.
- Do not claim quality or dialect coverage based only on a model's multilingual label; record native-speaker and real-device evaluation evidence.



### Companion and local-generation follow-up review (2026-12-14)

- Inventory: `App.tsx` owns companion UI state, sample-preview orchestration, and chat-to-personality selection; `customPersonalityBuilder.ts` owns bounded structured choices, instruction generation, and dirty-field comparison; `companionPrompt.ts` composes chat/Voice Conversation prompts; `companionGreeting.ts` owns local greetings; `companion_settings.rs` owns persisted settings validation; `RuntimeManager`/`llama_runtime.rs` own local inference lifecycle and cancellation.
- No duplicate prompt or greeting engine was found. Keeping prompt composition and local greeting generation separate is intentional because they have different responsibilities and execution contexts.
- Confirmed cancellation-scope risk: `cancel_local_generation` calls the runtime manager's unscoped `cancel_generation`, which signals whichever generation currently owns the shared cancellation slot. A sample preview could be queued behind another local operation, so its Stop button could cancel that other operation. Batch #1068 removes the preview Stop action until cancellation can be scoped to the initiating request. Normal runtime shutdown and existing chat cancellation retain their established controls.
- Reviewed companion settings persistence, legacy profile handling, prompt boundaries, bounded note generation, and temporary preview history: no additional confirmed defect identified in the inspected paths. This is a focused subsystem review, not the comprehensive pre-launch audit.

### Companion subsystem review and implementation inventory (2026-12-13)
- `prototype/desktop-shell/src/App.tsx`: owns companion UI state, chat-level personality selection, and the conversation-to-personality map in browser local storage.
- `prototype/desktop-shell/src-tauri/src/companion_settings.rs`: authoritative device-local settings schema, validation, and persistence for nickname, selected personality, profiles, reply language, and greeting templates.
- `prototype/desktop-shell/src/companionPrompt.ts`: composes chat and Voice Conversation system prompts; `companionGreeting.ts` builds local first-launch and daypart greetings.
- `prototype/desktop-shell/tests/companionPrompt.test.mjs` and `companionGreeting.test.mjs`: cover prompt policy and local greeting behaviour; `conversationCompanions.test.mjs` covers chat-personality mapping.
- Review finding: custom-profile deletion previously changed the chat-personality map before native settings persistence succeeded. The deletion flow now persists the profile removal first, then updates the chat map; failed map persistence leaves a safe fallback path when affected conversations are reopened. No duplicate prompt/greeting engine was found, so those responsibilities remain separate.


- Follow-up companion review: keep in-memory conversation/personality selections aligned with durable local storage. When persistence fails, do not publish an unsaved selection to React state; when restoring a conversation requires changing the active personality, abort opening if the native settings save fails. Keep the local-storage failure visible to the user rather than silently treating it as saved.

- Startup companion recovery previously validated only the most recently opened conversation. Batch #1054 reconciles the complete persisted map against current conversation IDs and available custom profiles, removing stale entries and repairing invalid selections in one startup pass; all four CI checks passed.
- The next review found a cross-store consistency gap: changing the global personality could succeed while saving the active chat's localStorage mapping failed. Batch #1055 now treats those writes as one coordinated operation, restores the previous global setting when the chat mapping cannot be saved, and reports if rollback itself fails. Custom-character creation and conversation restoration use the same guarded path.

- Companion settings review: editable nickname, reply-language, and custom-style fields were changing the React settings object before the user pressed Save. If native persistence failed, those unsaved draft values could remain active and later be included in another save. Keep a last-confirmed native settings snapshot, restore it after failed saves, and test both success and failure paths. This protects all callers of the shared save helper without duplicating per-field rollback logic.


### Diagnostic history storage reliability follow-up (2026-12-15)
- The diagnostics review confirmed bounded parsing/import, privacy-safe fields, and native-log validation. It also identified that Clear history spans several local-storage keys without a transaction.
- Improve failure handling by snapshotting the affected keys before writes and restoring their prior values if a later write/removal fails. Keep the limitation explicit: browser local storage has no multi-key transaction, so rollback is best-effort if the storage provider itself continues failing.


### Diagnostic incident persistence follow-up (2026-12-15)
- The follow-up review found that the history reader intentionally returned an empty list on storage exceptions, but the incident writer reused that fallback. A transient read failure could therefore replace an existing history with only the newest incident.
- Separate the internal unavailable-read result from the public empty-list fallback. Refuse incident writes when the stored history cannot be read, and treat local change-event dispatch as best-effort after persistence.


### Native diagnostic-marker import efficiency and recovery follow-up (2026-12-15)
- Consolidate bounded marker imports into one history write and one import-ledger write, with best-effort restoration of both prior values if either write fails.
- Emit a single local history-change notification after successful persistence rather than one notification per imported marker.
- Keep marker validation, the 50-entry/30-day history bounds, the 4,096-ID ledger bound, and the clear-before suppression rule unchanged.


### Diagnostic history corruption and compatibility handling (2026-12-15)
- Distinguish a genuinely empty history from malformed, oversized, or unsupported stored data. Keep the public display parser's empty-list fallback for compatibility, but prevent incident recording and native-marker import from replacing data they cannot safely interpret.
- Surface unavailable/corrupt history as a distinct privacy-safe UI state instead of reporting that there are no incidents; keep Clear history disabled until stored history can be read.


### Windows Restore — next restricted-token discriminator (2027-01-01)

- [ ] Correct the parent diagnostic allowlist so the synthetic restricting-SID control record and its token snapshot are emitted in the Windows Restore workflow output; require exactly one of each.
- [ ] Re-run the controlled LocalService comparison and validate the synthetic SID is the sole `TokenRestrictedSids` entry, is absent from ordinary `TokenGroups`, and leaves the user SID at `S-1-5-19`.
- [ ] Record the synthetic control's exact `CreateAppContainerToken` result, `RevertToSelf` result, and keeper-process survival. A workflow pass without these records is not an accepted experiment result.
- [ ] If the synthetic SID also reproduces Win32 5, investigate whether Windows permits a meaningful, verifiable restricted-token-state control with no restricting SID entries before drawing a broader conclusion. If it does not, document that API limitation rather than inventing a substitute.
- [ ] If the synthetic SID succeeds, design the next comparison around the differences between the synthetic SID and the four Restore SIDs, changing one controlled property at a time.
- [ ] Preserve the genuine SCM Restore LocalService direct `CreateAppContainerToken` call as the authoritative test. Do not treat bootstrap, SYSTEM broker, disposable clones, synthetic SIDs, or `NtCreateLowBoxToken` as a fix.
- [ ] Do not alter the actual SCM Restore token, add privileges, relax ACLs, weaken broker/Job Object containment, or change production Restore permissions to make a diagnostic pass.

**Acceptance boundary:** The current evidence associates Win32 5 with tested LocalService restricted-token configurations, but the synthetic control result is not yet visible and the original direct Restore call remains failing. Keep the next experiment observational and narrowly controlled; no root cause or production readiness claim is permitted until the original direct route is independently resolved and verified.
