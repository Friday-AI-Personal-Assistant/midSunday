## Windows Restore service, AppContainer launch, and private staging

- #1231–#1266 repeatedly failed the Windows Restore service/private-staging job while the other CI jobs generally passed. The failures exposed several distinct issues: AppContainer staging access, service-profile provisioning and process startup, Session 0 window-station access, elevated-runner same-user test assumptions, and abandoned-tree cleanup. The sequence was not evidence that the restricted-service-SID launch had been solved.
- #1267 passed all four CI jobs and verified a LocalService AppContainer child launched with an **unrestricted** service SID, exact package SID, zero capabilities, Job Object containment before resume, staging-marker write, abrupt-exit marker retention, and abandoned-tree cleanup. This remains the last verified launch baseline.
- #1268 passed all four CI jobs. It added capture/restore of the shared Session 0 service-window-station DACL, handle-based no-follow cleanup, fail-closed reparse-point/device rejection, and removed temporary cleanup checkpoints.
- #1269 and #1270 both failed on Windows at `SetUserObjectSecurity` while applying the Session 0 station DACL (Win32 error 5). The #1270 addition of `READ_CONTROL` and `WRITE_DAC` to the replacement DACL did not help because the restricted service could not use a permission that had not yet been installed.
- #1271 moved station-DACL preparation into a separate LocalSystem service phase after LocalService AppContainer profile provisioning. Runs #1271–#1276 still failed on Windows: #1272–#1273 reached CreateDesktopW with Win32 error 5, and #1275–#1276 failed because the restricted LocalService phase redundantly attempted to set the station DACL again. Runs #1277–#1279 compiled and passed Rust tests, Linux, macOS, and the repository secret scan, but Windows reported that the prepared station DACL was not protected. #1280 removed that unsupported protection-bit requirement and validated the exact five-ACE allow-list, but Windows then rejected one ACE as an unexpected SID. The next diagnostic reports the actual SID, ACE index, and access mask so the allow-list can be corrected from observed data rather than guesses. The service-SID ACE includes WINSTA_CREATEDESKTOP (0x0008). Saved-descriptor restoration and LocalSystem fallback remain. Pending CI verification; do not claim restricted launch success until all four jobs pass.
- Neither #1267 nor #1268 authenticates same-SID IPC: both intended and hostile same-SID clients receive PONG. PID/session correlation is not executable authentication.
- The worker staging design remains a test-only proof. Parent-path races, pre-opened handles, local-administrator resistance, signed-package validation, brokered handle authority, authenticated IPC, transaction safety, crash/restart recovery, physical Windows 10/11 validation, and production integration remain stop gates. Restore remains unavailable.

## Windows named-pipe client identity probe

- #1230 captures the named-pipe client's OS-reported PID and session ID, compares the latter with TokenSessionId from the impersonated client token, and requires the intended and same-SID clients to be distinct PIDs. This confirms process/session correlation only; both same-SID clients still receive PONG, and executable authentication remains unresolved. All four CI jobs passed.

## Windows AppContainer proof

- #1229 removes the unreliable child-side numeric-handle query that caused Windows status `0xC0000008`. The launcher still passes `bInheritHandles = FALSE`; the probe does not claim runtime verification of the child's handle table. Token/SID/capability verification, suspended ordering, Job Object assignment, and the first-instruction marker remain. All four CI jobs passed.
- #1228 corrected #1227's Windows API import but then failed at runtime in the handle probe. #1227 initially failed Windows compilation on the misplaced import; Linux, macOS, and the repository secret scan passed.

## Restore Worker bridge

- #1226 replaces timing-based active-cancellation testing with a readiness handshake. The test-only hang fixture validates the request and writes a unique marker before cancellation; arbitrary arguments remain unavailable in default builds. Awaiting verification.
- #1225 tests the shared worker stdio handler at the exact message limit, verifies malformed/oversized/concatenated input produces no protocol bytes, checks Shutdown result mapping, and exercises cancellation during a child with bounded cleanup. All four CI jobs passed.

## Restore broker protocol

- #1221 separates inbound AcceptedRequest from outbound OutstandingRequest. OutgoingSession registers local requests with shared session/sequence validation; ResponseStream consumes the one-use outbound capability, while WorkerBridgeExchange continues to require inbound acceptance. All four CI jobs passed.
- #1220 binds ResponseStream to a consumed request capability. Its initial use of inbound AcceptedRequest exposed a client/server role mismatch; #1221 replaces it with the distinct outbound capability. All four CI jobs passed.
- #1219 makes public broker response construction consume the non-cloneable AcceptedRequest, preventing the same accepted capability from minting multiple responses through that API. A compile-fail doctest verifies the moved value cannot be reused. All four CI jobs passed.
- #1218 requires the opaque AcceptedRequest for public broker response construction and retains it through worker-bridge completion. All four CI jobs passed.
- #1217 corrects four SessionStream test accesses for AcceptedRequest and constructs the invalid-request test by corrupting a valid encoded frame. All four CI jobs passed; #1216's first run failed all three platform builds on stale test field accesses, while the repository secret scan passed.
- #1216 requires a non-cloneable session-accepted request before the broker bridge can begin; plain decoded requests cannot bypass session/nonce/replay validation. Its first run failed all three platform builds on four stale test field accesses; the repository secret scan passed.
- #1215 makes the session entropy retry/failure policy deterministic to test, covers bounded retry exhaustion and unavailable randomness, and verifies generated values work in SessionStream request validation. All four CI jobs passed.
- #1214 adds OS-random nonzero session ID/nonce construction for Session and SessionStream, bounded generation retries, and read-only correlation accessors. All four CI jobs passed.
- #1213 updates the remaining broker protocol test call sites for the fallible response constructor. All four CI jobs passed.
- #1212 makes broker response construction validate the complete request and shares response-operation mapping with correlation validation. Its first CI run failed on all three platform builds because 11 tests still expected the old infallible return type; the repository secret scan passed.
- #1211 removes the invalid `Copy` derive from `WorkerBridgeError` and distinguishes worker-request creation failures from invalid worker responses. All four CI jobs passed.
- #1210 adds a single-exchange adapter for broker ping to worker ping. Its first CI run failed on all three platform builds because the error enum derived `Copy` despite containing non-`Copy` protocol errors; the repository secret scan passed. The bridge design itself remains under verification.
- #1209 centralises fixed-header parsing across direct request/response decoding and incremental framing; request and response decoders now share identical header-boundary errors. All four CI jobs passed.
- #1208 adds a response-side stream bound to one outstanding request. It accepts exactly one correlated response, rejects malformed/mismatched/duplicate input, preserves coalesced trailing bytes as unconsumed, and distinguishes missing responses from truncated EOF. All four CI jobs passed.
- #1206 integrates framing with session validation, makes EOF terminal, and poisons streams after malformed, replayed, or cross-session requests. #1207 corrects the truncated-frame test fixtures; all four CI jobs passed.
- The broker remains a test-only protocol contract: no I/O, IPC endpoint, process launch, peer authentication, or Restore authority.

# Implementation status

**Audit date:** 2026-12-18  
**Audited branch:** `main`  
**Latest fully verified workflow:** Run #1268 — Windows, Linux, macOS, and the repository secret scan passed. #1267 verified the unrestricted-service-SID AppContainer launch baseline; #1268 verified Session 0 DACL restoration and reparse-safe crash-fixture cleanup. Runs #1269–#1276 have not verified restricted-service-SID launch; the latest correction is pending CI.

## Restore Worker process transport

- #1204 closes the completion-observation deadline race and honours cancellation during bounded helper joins. All four CI jobs passed.

- #1203 checks cancellation and the deadline immediately before and after synchronous process creation; a zero-duration deadline is tested not to launch the child. All four CI jobs passed.

- #1202 replaces panic-on-failure helper thread creation with fallible named builders. Reader- and writer-thread startup failures now close pipes and perform bounded child termination/reaping; writer-start failure also observes stdout EOF and joins the existing reader. All four CI jobs passed.

- #1201 gates the Unix executable-permission API correctly; the launch-target checks now pass on Windows, Linux, and macOS. #1200 passed macOS, Linux, and the secret scan but failed Windows; #1201 passed all four jobs.

- #1200 validates worker targets before launch: absolute and canonical paths, regular-file type, final-component link/reparse-point rejection, and Unix execute permissions. These are preflight checks, not binary authentication or race-free file pinning. All four jobs passed in #1201.

- #1199 corrects the missing-worker regression to use an absolute nonexistent path, keeping it distinct from the relative-path rejection test. All four CI jobs passed.

- #1195 clears inherited environment variables before worker launch; #1196 replaces the contaminated harness fixture with a dedicated executable and verifies environment isolation. #1196 passed all four CI jobs.

- #1194 joins both completed helper handles before classifying panic outcomes, preventing an early panic return from detaching the other helper. All four CI jobs passed.

- #1193 distinguishes successful-path writer and reader panics from cleanup timeout; bounded joins report panicked cleanup helpers as incomplete. All four CI jobs passed.

- #1192 bounds successful helper completion with a shared cleanup grace and replaces unbounded waits in post-spawn pipe-setup failures. All four CI jobs passed.

- #1191 distinguishes invalid caller requests from invalid worker responses and bounds successful helper-thread completion. All four CI jobs passed.

- #1190 hardens process cleanup: failed termination requests are surfaced, output-reader failure cannot trigger an unbounded writer join, and helper-thread cleanup is bounded. All four CI jobs passed.

- #1189 verifies rejection of operation-inappropriate and failure result codes in real child-process responses. All four CI jobs passed.

- #1188 verifies end-to-end rejection of mismatched request IDs/nonces, unsupported versions, zero correlation values, and unknown response fields. All four CI jobs passed.

- #1186 adds process-level duplicate-response coverage for version, request ID, nonce, and result. Each duplicated field is tested independently; all four CI jobs passed.

- #1187 extends duplicate-field coverage to JSON-escaped field-name spellings for requests and responses, preventing alternate spellings from bypassing duplicate detection.

- #1184 exercises the real worker with each security-relevant request field duplicated (version, request ID, nonce, and operation); ambiguous requests fail closed without protocol output. All four CI jobs passed.

- #1183 exercises the actual worker at the exact request-size ceiling, one byte over it, and with a second JSON value appended; ambiguous and oversized requests fail closed. All four CI jobs passed.


- #1182 verifies that a valid response cannot bypass the execution deadline while the worker remains alive; the parent terminates and reaps the child. All four CI jobs passed.


- #1181 verifies that a valid response flushed by a still-running worker is not accepted early; the parent enforces its deadline and terminates/reaps the child. All four CI jobs passed.

- #1180 verifies that a valid, correlated response cannot override an unsuccessful worker exit; the parent reports WorkerFailed. All four CI jobs passed.

- #1172 verifies bounded cancellation cleanup when a Unix descendant escapes its process group but retains the worker output pipe; incomplete cleanup is surfaced. Windows Job Object containment is covered separately.
- #1173 rejects malformed and oversized child responses while retaining only a bounded output prefix.
- #1174 retries transient interrupted output reads and verifies an 8 MiB child response is drained without unbounded retention.
- #1175 verifies non-interrupted child-output read failures are propagated instead of being mistaken for EOF.
- #1177 removes the operation-mismatch child fixture whose Rust test-harness output contaminated the protocol stream; direct protocol unit tests retain the mismatch validation coverage. #1179 restores end-to-end transport coverage with a dedicated test-only executable that emits a validly encoded but operation-inappropriate result; the parent rejects it as UnexpectedResult.

## Diagnostic history

- #1170 centralises the native panic notice's retention and future-skew bounds with diagnostic history; #1171 corrects the boundary-test fixture to a canonical report ID. All four CI jobs passed in #1171.

- #1168 bounds native panic notice selection to the newest 4,096 markers and selects the latest valid marker in one pass. #1169 corrects the regression-test index matcher; all four CI jobs passed.

- #1167 validates the incident code, canonical report ID, and occurrence timestamp before local-storage reads or writes; invalid incident attempts are rejected without notifications. All four CI jobs passed.

- #1166 verifies both diagnostic incident entropy paths: Web Crypto is preferred, with the non-security fallback used only when Web Crypto is unavailable or throws. All four CI jobs passed.

- #1165 centralises incident-ID entropy generation, preferring Web Crypto and retaining a clearly non-security fallback; UI call sites no longer duplicate entropy generation. All four CI jobs passed.

- #1162 normalizes generated Base36 suffixes; #1163 rejects trailing line terminators and validates native panic marker identity; #1164 corrects the synthetic test fixture without weakening validation. All four CI jobs passed in #1162 and #1164.

- #1160 tightens the shared report-ID validator to require canonical Base36 u64 bounds for both ID components. #1161 corrects a synthetic native-marker fixture to use a valid canonical ID; the validator remains strict. The final #1161 workflow passed all four CI jobs.


- #1159 corrects the own-property catalogue checks to use a TypeScript-target-compatible API while retaining protection against inherited keys; it carries forward the #1158 regression tests. All four CI jobs passed.

- #1157 reuses one canonical report-ID validator across history, native-marker import, serialization, and panic-notice paths; clear-cutoff metadata now rejects noncanonical numeric text. All four CI jobs passed.

- #1156 corrects the Node test-runner import for the shared native panic revision validator; all four CI jobs passed.

- #1152–#1154 harden native panic clear-revision validation: #1152 introduced strict validation, #1153 corrected the escaped digit matcher, and #1154 corrected the marker-versus-clear-cutoff test expectation. The final workflow passed all four CI jobs.
- #1151 acknowledges native panic markers only after successful history persistence or intentional suppression by a valid clear cutoff; it discards late responses after a concurrent clear. All four CI jobs passed.
- #1150 validates all four stored diagnostic-history values before an incident write, refusing to mutate history when recovery metadata is unreadable; all four CI jobs passed.

- #1149 validates native-marker clear cutoff and history-clear revision metadata before imports and destructive clearing; malformed recovery metadata is surfaced as unavailable. All four CI jobs passed.
- #1147 protects the native-marker import ledger: malformed, oversized, unsupported, or invalid-ID metadata is treated as unavailable, and import/clear operations refuse to overwrite it. #1148 removes an unused local binding without changing behaviour; both runs passed all four CI jobs.
- #1143 makes Clear history snapshot its affected local-storage keys and attempt best-effort rollback after a partial storage failure; all four CI jobs passed.
- #1144 prevents incident recording from overwriting existing history when the storage read fails; local change-event dispatch is best-effort after persistence. All four CI jobs passed.
- #1145 batches native marker imports into one history write and one ledger write, with best-effort restoration after partial failure. All four CI jobs passed.
- #1146 distinguishes unreadable, oversized, or unsupported history from a genuinely empty history; incident writes and marker imports preserve unreadable data, and the Diagnostics view warns instead of claiming the history is empty. All four CI jobs passed.
- #1140–#1142 preserve millisecond native panic timestamps while continuing to read legacy second-based records; the corrected final workflow #1142 passed all four CI jobs.

- #1129 rejects oversized serialized input before JSON parsing and caps normalization scans at 500 entries, retaining the 50-entry and 30-day policies.
- #1131 also bounds the append path's copy of existing entries and reserves capacity for the newly recorded incident.
- #1134–#1135 make clearing durable across native-marker imports; #1136 also suppresses pre-clear markers that had not yet been imported. #1136 and #1137 passed all four CI jobs.
- #1138 makes native panic report IDs process-aware and preserves compatibility with legacy IDs; all four CI jobs passed.
- #1139 aligns native report-ID validation with the frontend's bounded canonical format; all four CI jobs passed.
- New native panic markers use millisecond timestamps so Clear history can distinguish incidents created later in the same second. The reader continues to interpret legacy second-based timestamps correctly; #1142 passed all four CI jobs and verifies this correction.

## Startup diagnostics

- #1114 centralises stable diagnostic-code mapping and validates native status values against each health check's supported contract.
- #1116 replaces native free-form detail strings with frontend-owned, privacy-safe guidance.
- #1118 prevents stale requests from overriding newer retries or reopening dismissed notices; pending requests are invalidated on unmount.
- #1119 bounds the startup notice's wait to 15 seconds and offers retry after a stalled check. The timeout releases the UI but does not cancel the native operation.
- #1120 adds a lightweight model-library registration check to startup diagnostics. It checks canonical path membership only; full SHA-256 verification remains user-triggered.
- #1121 keeps canonical model registration lookup on a blocking worker; symlink aliases resolve to the same registered model path.
- #1122 moves startup runtime status and settings reads to a blocking worker.
- #1123 moves manual Diagnostics catalogue, runtime, and settings reads to a blocking worker; the catalogue ownership correction in #1124 passed all four CI checks.
- #1125 bounds the manual Diagnostics UI wait to 15 seconds and protects retries from stale responses. The timeout does not cancel an in-flight native operation.
- #1126 adds native single-flight protection for manual health checks, preventing duplicate work after a frontend timeout.
- #1127 shares the native single-flight gate between startup and manual checks, preventing concurrent diagnostic snapshots.
- Startup checks remain read-only. They inspect database integrity, runtime status, configured server/model readiness, storage headroom, and available system memory. They do not launch the engine, access the microphone, or hash large model files.

## Native diagnostic-log protection

- #1103 creates Unix diagnostic JSON exports with owner-only permissions (0600) from initial file creation.
- #1104 rejects existing and dangling symlink export destinations.
- #1105–#1107 harden native log file access, diagnostics-directory validation, and rotation against final-component symlinks/reparse points and substituted rotation entries.
- #1108–#1109 add Unix hard-link rejection for active and rotated logs.
- #1110–#1111 validate the diagnostics directory before panic-marker reads without creating it as a read side effect.
- #1112–#1113 add Windows hard-link validation using `GetFileInformationByHandle` on opened handles.

## Evidence boundaries

- #1119's startup timeout does not cancel an in-flight native operation; it only releases the frontend wait.
- #1122 moves runtime status inspection and engine-settings reads to the blocking-worker pool, so a slow runtime/session lock cannot stall a Tauri async executor thread.
- #1125's manual Diagnostics timeout releases the frontend wait only; #1126 keeps the native manual-check gate held until that operation finishes.
- Native log path checks do not eliminate every parent-path time-of-check/time-of-use race.
- Startup model readiness checks use file metadata and the GGUF header only; full registered-model SHA-256 verification remains in the user-triggered Diagnostics workflow.
- CI verifies builds and automated tests on Windows, Linux, and macOS. Physical-device, microphone, GPU, installer, and operating-system permission behaviour still require real-device validation.

- #1281 isolated the remaining disposable Windows service-proof failure to a mismatch between the prepared station DACL and its validator: the SDDL grants LocalService (S-1-5-19), while the validator expected LocalSystem. Batch #1282 aligns the expected principal and observed mapped mask; CI verification is pending.

- #1282's Windows failure was a C++ compile error: the final station-DACL assertion retained the removed `system_station_access` identifier. Batch #1283 changes it to `local_service_station_access`; pending CI.
