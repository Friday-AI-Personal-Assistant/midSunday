## Windows Restore — canonical bootstrap-versus-SCM token comparison (#565–#573, 2026-12-30)

- #565 failed at the final SYSTEM-broker response-lifecycle assertion: the expected duplicate-ACK client record was absent (duplicate-client=0), even though the token comparison and main diagnostic evidence had run. This was a report-handoff/lifecycle validation failure, not evidence that the AppContainer API denial had changed.
- #566 passed after the SCM source-token comparison was made visible in the workflow output. The diagnostic now reports the bootstrap LocalService token and the actual SCM-created restricted Restore LocalService token using a canonical property record.
- #567 failed because the malformed-handshake client did not confirm closure without response bytes for all three malformed handshakes. The strict rejection requirement was retained; the run did not establish a token/API regression.
- #568 failed because the bootstrap-token identity validator searched for the wrong text shape. The emitted record identified S-1-5-19 correctly; the validation pattern, not the token identity, was wrong.
- #569–#571 failed while the shared bootstrap report was being persisted and validated. The bootstrap service and parent harness both used the same cleanup.report; the parent appended a second copy of a record already present, so strict exactly-once validation rejected duplicated comparison evidence. The workflow's fail-closed count check was not relaxed.
- #572 removed the duplicate parent-side append, leaving the shared report as the single source of truth. It passed.
- #573 normalized an empty token-capabilities list so it is represented as [], rather than a nested empty-list form. It passed with the full comparison and strict report validation.
- The canonical comparison covers user, token type, session, integrity RID, owner, primary group, ordinary groups and attributes, restricting SIDs and attributes, capabilities, privileges and attributes, authentication ID, and AppContainer status. Bootstrap and SCM tokens match for the common identity/type/session/integrity/owner/primary-group/capabilities/privileges/authentication/AppContainer fields, but differ in ordinary groups and restricting SIDs. In particular, the SCM token has S-1-5-33 (Write Restricted SID) in its ordinary groups; the logon SID also differs, and the SCM token has four restricting SIDs while the bootstrap token has none.
- This comparison narrows the investigation but does not prove which group or restricting-SID difference causes the denial. The original direct call still succeeds for the ordinary bootstrap LocalService token (Win32 0) and fails for the actual SCM-created restricted Restore LocalService token (Win32 5, Access denied). An expanded-access DuplicateTokenEx(TOKEN_ALL_ACCESS) duplicate of the SCM source token also continues to fail with Win32 5. The SYSTEM broker and NtCreateLowBoxToken paths remain diagnostic-only; neither fixes the original direct API route.
- No production SCM token, privileges, ACLs, restricting SIDs, Restore permissions, or containment requirements were weakened. Restore remains unavailable.
- Next diagnostic direction: inspect token default DACL, token origin, and additional security metadata on both source tokens, then isolate ordinary-group differences with narrowly controlled disposable experiments. Do not infer causality from comparison alone.
- Runs: [#565](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52702830526) · [#566](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52702838298) · [#567](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52702904436) · [#568](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52702998886) · [#569](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703060083) · [#570](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703067239) · [#571](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703229193) · [#572](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703436317) · [#573](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703446263)

## Windows Restore — disposable LocalService token comparisons and broker-client lifecycle handoff (#558–#564, 2026-12-30)

- #558 failed because the diagnostic attempted to disable `S-1-5-33` (the Write Restricted SID) as an ordinary group. That SID was not available in the requested form: `CreateRestrictedToken` returned Win32 87 (invalid parameter), and `AdjustTokenGroups` returned Win32 1310 (group not present). The original direct restricted-LocalService `CreateAppContainerToken` denial remained Win32 5.
- #559 compiled and ran the disposable-token experiment but failed while validating its report. The parser searched for the literal characters `\\r\\n` rather than actual CR/LF line endings, truncating the report record. The correction preserved the actual SCM restricting-SID list while targeting the Restore service SID in the ordinary group list.
- #560 corrected the newline parsing and passed. Its visible diagnostic confirmed the disposable token had the Restore service SID disabled in ordinary groups while retaining it as an enabled restricting SID; LocalService impersonation and revert succeeded, but the direct AppContainer-token API still returned Win32 5. This was a disposable clone only; the SCM token was not modified.
- #561 passed with the more explicit comparison: the source SCM token, when the caller impersonated the disabled-group clone, still failed `CreateAppContainerToken` with Win32 5; using the disabled-group clone itself as the API source also failed with Win32 5. The clone preserved the restricting SID and correctly disabled only the ordinary-group instance. Disabling that ordinary service-SID group therefore did not resolve the denial.
- #562 passed after adding a `DuplicateTokenEx(TOKEN_ALL_ACCESS)` primary-token comparison. The duplicate matched the source token's user, ordinary groups and attributes, and restricting SIDs and attributes. However, its new diagnostic record was not yet included in the parent harness's printed-marker allowlist, so the result was not visible in the workflow log at that point.
- #563 added the missing diagnostic marker to the allowlist. The expanded-access duplicate was then visibly confirmed: duplication succeeded; user, ordinary groups/attributes, and restricting SIDs/attributes matched; LocalService impersonation and revert succeeded; `CreateAppContainerToken` still failed with Win32 5. The run failed later at strict broker response-lifecycle validation because the final LocalService client records were not present when the parent took its five-second report snapshot.
- #564 increased only that bounded report-handoff wait from five to twenty seconds (400 × 50 ms). The workflow passed, including the strict lifecycle checks requiring exactly one well-formed duplicate-ACK client record and exactly one well-formed one-request-per-session client record. The check remains fail-closed; the longer wait does not create records, retry requests, or relax the expected counts. This supports a timing/handoff explanation for the #563 observation, but does not by itself prove the precise scheduling cause.
- Current conclusion: the tested ordinary service-SID group disablement and expanded-access token duplication do not resolve the actual direct restricted-LocalService `CreateAppContainerToken` failure. #564's expanded-access diagnostic still reports Win32 5, while the SYSTEM-broker diagnostic path succeeds only as disposable CI infrastructure. No production SCM token, privileges, ACLs, restricting SIDs, Restore permissions, or containment requirements were weakened. The original direct API issue remains unresolved and Restore remains unavailable.
- Next diagnostic direction: keep the original direct API failure as the target. Investigate the remaining source-token/caller-context or API precondition differences with narrowly controlled, disposable comparisons and explicit report evidence; do not treat the successful SYSTEM broker or alternate `NtCreateLowBoxToken` route as a fix.
- Runs: [#558](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52695945792) · [#559](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52696635834) · [#560](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52698055678) · [#561](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52698694520) · [#562](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52699177339) · [#563](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52699950517) · [#564](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52700946115)

## Windows Restore — bootstrap token comparison and ordinary service-SID investigation (#546–#557, 2026-12-30)

- #546–#547 passed with the ordinary LocalService bootstrap comparison visible. The bootstrap LocalService token (created without the Restore service's restricted-SID configuration) successfully called `CreateAppContainerToken` and returned an AppContainer token (`Win32 0`). The actual SCM-created restricted LocalService token continued to fail the direct call with `Win32 5` (Access denied). The separate `NtCreateLowBoxToken` route succeeded and produced a contained child, but remains diagnostic-only and does not fix the original API route.
- #548–#550 failed compilation because the new bootstrap matrix referenced an undeclared `service_sid`. #551 corrected the lookup to resolve the Restore service SID from the configured service name and verify it against the bootstrap token's groups; it passed.
- #552–#553 passed while adding the nine-case bootstrap restricting-SID matrix, but the matrix records were not visible in the workflow logs because the Windows service had no attached console. #554 then failed compilation on a malformed newline literal and an out-of-scope report variable. #555 fixed the newline but still failed because `bootstrap_matrix_report` was declared in a narrower scope than the report writer. #556 hoisted the report to the enclosing service scope, corrected the newline and expected count, and passed with all nine matrix records visible. All nine disposable bootstrap combinations successfully created AppContainer tokens (`Win32 0`); this shows that the tested restricting-SID combinations alone do not reproduce the actual SCM-token denial.
- #557 added a disposable comparison that disables the Restore service SID only in a derived token's ordinary group list, checks that the SID remains enabled in the restricting-SID list, and calls `CreateAppContainerToken` while impersonating that derived token. The run passed, but the new `system-broker-service-sid-disabled-ordinary-group-clone=` record was not surfaced: the parent harness's report-prefix allowlist did not include it. Therefore the ordinary-group comparison's result is **unconfirmed**, not a pass or failure. The source token remains unchanged.
- The visible #557 evidence still records the actual SCM-created restricted LocalService direct `CreateAppContainerToken` call failing with `Win32 5`. The ordinary LocalService bootstrap call succeeds, and the nine bootstrap matrix cases succeed, but neither is a substitute for the actual SCM-token test. The SYSTEM-broker and `NtCreateLowBoxToken` paths remain diagnostic alternatives only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Next diagnostic step: expose the #557 ordinary-group comparison record in the parent harness output and require the report to confirm the disposable token shape and API result. Do not infer the result from workflow success alone.
- Runs: [#546](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690093060) · [#547](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690139960) · [#548](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690824663) · [#549](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690875528) · [#550](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690901507) · [#551](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52691352886) · [#552](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692149095) · [#553](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692200902) · [#554](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692974550) · [#555](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52693014461) · [#556](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52693457255) · [#557](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52694810945)


## Windows Restore broker — authenticated response-ACK rejection and recovery (#431–#441)

- #431 passed the late-frame rejection check: a valid Ping sent after the authenticated-pipe frame timeout was rejected with zero Worker launches/response bytes, followed by successful fresh-session recovery.
- #432 failed because the explicit per-handle AppContainer resource-grant proof was repeated per Worker launch, conflicting with the integration's once-per-broker expectation. #433 fixed the lifecycle by running the mandatory proof once per broker process against the first verified AppContainer token; failure remains fatal.
- #434–#435 exposed test sequencing and expected-count mismatches in the malformed-ACK integration. #436 passed with three Worker responses/cleanups, one timeout rejection, one malformed-ACK rejection, and one accepted ACK.
- #437 made malformed-ACK classification independent of earlier timeout counters. #438 failed before reaching its malformed-first ordering assertion because an independent handshake-negative report check failed. #439 corrected the parent-side evidence validation while retaining the broker's exact per-category rejection checks; it passed.
- #440 added fail-closed handling for oversized response ACK messages. An `ERROR_MORE_DATA` result now causes immediate pipe disconnection and malformed-ACK accounting; untrusted trailing message bytes are not drained.
- #441 passed the eight-byte oversized-ACK integration test. The client verified rejection, connection closure, no additional response bytes, and Worker termination. Rust bridge tests passed 7/7; Restore Worker protocol tests passed 31 passed, 0 failed, 1 ignored.
- Evidence boundary: disposable CI broker/protocol tests only. Direct restricted-LocalService `CreateAppContainerToken` still returns Win32 error 5. The successful SYSTEM-broker route does not establish an installed production broker or enable Restore. No production ACLs, token privileges, restricting SIDs, or Restore permissions changed. Restore remains unavailable.
- Runs: [#431](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52306402419) · [#432](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52321133484) · [#433](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52322395835) · [#434](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52323507236) · [#435](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52323554623) · [#436](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52323602199) · [#437](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52324541411) · [#438](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52325147809) · [#439](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52326044288) · [#440](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52326864358) · [#441](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52326875264)

## Windows Restore broker — acquisition-failure cleanup (#395)

- #395 passed the focused Windows probe. It forces `CreateFileW` to fail with the expected `ERROR_PATH_NOT_FOUND` after one and two earlier temporary files have been acquired. During unwinding, handles close before cleanup guards run; the test verifies all acquired paths and the failed target are absent.
- Restore Worker protocol tests: 31 passed, 0 failed, 1 ignored. This extends the #391–#394 exception-cleanup coverage, but remains a disposable CI fixture test, not production broker readiness. Direct restricted-LocalService `CreateAppContainerToken` still returns Win32 error 5; no production ACLs, token privileges, restricting SIDs, or Restore behavior changed. Restore remains unavailable.
- Run: [#395](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52263537481)

## Windows Restore broker — partial-acquisition exception cleanup (#391–#394)

- #391 verified cleanup after a deliberate exception with all three temporary resource files open. #392 failed earlier at the existing pre-frame pipe-disconnect check because client close was asynchronous; it did not establish a cleanup failure. #393 added a bounded wait for the broker's exact disconnect record and passed.
- #394 extends the cleanup test to throw after acquiring one, two, and three files. Scope guards are declared before the RAII handles, so handles close first during unwinding; the test verifies every created path is absent at each stage. The focused Windows probe passed, including Rust broker tests (31 passed, 0 failed, 1 ignored).
- Evidence boundary: this is disposable CI harness cleanup coverage, not production broker readiness. Direct restricted-LocalService `CreateAppContainerToken` still returns Win32 error 5; no production ACLs, token privileges, restricting SIDs, or Restore behavior were changed. Restore remains unavailable.
- Run: [#394](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52262820313)

## Windows Restore Worker helper-cleanup tests — deterministic panic classification (#1354, #1380, #1381)

- #1354 and #1380 failed the same two Windows protocol tests: `successful_helper_cleanup_joins_reader_even_when_writer_panics` and `successful_helper_cleanup_collects_both_panics`. Both observed `Err(TimedOut)` instead of the expected `Err(WriterPanicked)`; synthetic test threads could be delayed by Windows CI scheduling before the production helper's 500 ms bounded cleanup deadline.
- Commit `e06a4e1c45e474d06054988be3d75f9f4f4502bc` adds test-only `wait_for_test_helpers_to_finish` synchronization before those panic-classification calls. Its five-second deadline is only for the synthetic test threads. The production 500 ms cleanup deadline, bounded-timeout regression, reader join, and panic classification remain unchanged.
- #1381 Windows verification: Restore Worker protocol tests 31 passed, 0 failed, 1 ignored; both previously failing tests passed. Windows core tests passed 663/663. Linux and the repository history secret scan passed. macOS was still queued at the last check; do not mark the full cross-platform workflow complete until that job finishes.
- Result: the repeated Windows test failure is corrected in the observed run; another Windows run is still useful to confirm the fix is no longer intermittent. No production cleanup behavior changed, and this work is independent of the AppContainer error-5 investigation.

## Windows Restore broker — authenticated pipe protocol proof (#309–#315)

- #310 verified that a wrong-nonce frame is rejected on the actual authenticated SYSTEM broker pipe with zero Worker launches and zero response bytes; a subsequent legitimate Ping still completed.
- #311 exposed a test-order mismatch: the broker-side unsupported-version rejection occurred before the client-side negative test was ready. #312–#313 aligned the client and broker expectations and passed.
- #314 added unsupported-operation rejection. All three negative frames were rejected without Worker launch or response, but the broker's four-attempt connection loop was exhausted before the legitimate service Ping.
- #315 corrected the harness attempt bound from four to five. The hostile process and all three protocol-negative cases were rejected, then the legitimate LocalService connection authenticated and completed the AppContainer Worker Ping/response/ACK exchange. Rust native bridge tests passed 7/7, release build succeeded, and Worker protocol tests/build succeeded.
- The #315 code change is limited to the disposable test broker's connection-attempt count. No privileges, restrictions, DACLs, token composition, or production permissions were changed.
- Evidence boundary: the successful route is still a disposable LocalSystem CI broker creating a primary AppContainer token from the exact restricted LocalService source token. Direct restricted LocalService CreateAppContainerToken still fails with Win32 error 5. The token matrix is explicitly simulated diagnostic data, not a security proof. This does not authorize backup/restore operations or establish production broker installation, service/configuration protection, safe resource-handle grants, transaction safety, signed-package behaviour, or physical Windows 10/11 validation. Restore remains unavailable.
- Next: test malformed and oversized frames, replay/duplicate requests, disconnects, and bounded timeout/cancellation over the actual authenticated pipe. Each rejected request must prove zero Worker launches and zero response bytes.

## Windows Restore service, AppContainer launch, and private staging

- #1231–#1266 produced 36 consecutive Windows failures across the AppContainer/private-staging and disposable Restore-service proof. The failures exposed several distinct issues, including AppContainer staging access, service-profile/process startup, Session 0 window-station access, elevated-runner same-user assumptions, and abandoned-tree cleanup.
- #1267 and #1268 passed all four CI checks. Important qualification: #1267 verified the AppContainer child under an unrestricted service-SID configuration. It did not prove the intended restricted-service-SID configuration. #1268 added Session 0 station-DACL capture/restoration and reparse-safe crash-fixture cleanup.
- #1269–#1300 continued investigating the intended restricted-service configuration and Session 0 station access. The failure stages changed as diagnostics improved: station DACL updates failed with Win32 error 5; LocalSystem preparation, desktop creation, ACE validation, and AppContainer token assertions were successively examined. #1300 showed ordinary LocalService process creation passed while AppContainer creation failed with Win32 error 5 on the tested desktop/working-directory variants.
- #1301 switched the service SID to `SERVICE_SID_TYPE_UNRESTRICTED` as a diagnostic comparison. That diagnostic setting remained in the probe through #1308. It is not an accepted production configuration and must not be treated as proof of restricted-service isolation. #1302–#1303 exposed further AppContainer token identity assertions; #1304–#1306 improved service-startup failure reporting.
- #1307 exposed a separate crash-recovery DACL lifecycle defect under the unrestricted diagnostic configuration: graceful shutdown restored the original Session 0 station DACL, but the harness restarted the service without preparing it again. The service rejected the original ACE layout with `prepared LocalService station ACE is duplicated or has an unexpected access mask`.
- #1308 passed all four required CI checks, including the Windows AppContainer identity/private-storage probes and disposable Windows Restore-service proof, with the unrestricted service-SID diagnostic still active. Commit `83b159ec01dc2f4d82ce1910fe09c7ca31cc9eb3` re-prepares the station DACL before the crash-recovery restart. This verifies that lifecycle correction under the diagnostic configuration; it does not close the restricted-service launch requirement.
- Assessment: the specific #1307 DACL lifecycle defect is corrected for the tested unrestricted diagnostic path. The intended restricted-service AppContainer launch remains unresolved. The next work must return to `SERVICE_SID_TYPE_RESTRICTED` and preserve all token, DACL, staging, and isolation checks; do not retain unrestricted mode merely to obtain a green CI run.
- The Windows service/AppContainer work remains a test-only proof. Same-SID IPC executable authentication, parent-path races, pre-opened handles, local-administrator resistance, signed-package validation, brokered handle authority, transaction safety, physical Windows 10/11 validation, and production integration remain stop gates. Restore remains unavailable.
- Neither #1267 nor #1268 authenticates same-SID IPC: both intended and hostile same-SID clients receive PONG. PID/session correlation is not executable authentication.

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

**Audit date:** 2026-12-24  
**Audited branch:** `main`  
**Latest checked cross-platform run:** #1381 — Windows, Linux, and the repository history secret scan passed; macOS was still queued at the last check. The Windows Restore Worker protocol tests passed 31/31 (one ignored), and the Windows core suite passed 663/663. This test-only correction does not change Restore readiness. The latest focused Windows Restore security probe, #372, passed its disposable SYSTEM-broker proof, but direct restricted-LocalService `CreateAppContainerToken` still fails with Win32 error 5. Restore remains unavailable.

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

## Windows Restore security probe — current evidence through #251

- #240–#241 require the exact four enabled restricting SIDs and an enabled Restore service SID in the broker source token.
- #242 limits the cross-process source-token handle to TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY.
- #243–#244 bind the duplicated token handle to the active SCM-reported LocalService process by comparing the Windows TokenId.
- #245–#246 initially failed because the probe required SERVICE_RUNNING while the source service was still in SERVICE_START_PENDING during the broker hand-off. #247 accepts only START_PENDING or RUNNING and verifies the exact SCM PID, own-process service type, and SERVICE_SID_TYPE_RESTRICTED configuration.
- #248 exposed a Windows max macro collision in the strict numeric parser; #249 corrected it. #250–#251 verify and expose rejection of malformed, signed, non-decimal, and overflowing PID/token-handle arguments.
- #251 passed the full Windows probe, including the DACL canary, broker worker identity and Job Object containment, and named-pipe hostile same-logon rejection.
- Evidence boundary: this is a disposable CI LocalSystem broker, not production brokered IPC. The direct restricted LocalService CreateAppContainerToken call still returns Win32 error 5. Production peer authentication, request authorization, resource-handle grants, signed packaging, transaction safety, and physical Windows 10/11 validation remain open. Restore remains unavailable.


## Windows Restore security probe — audit checkpoint through #251

The investigation has taken approximately 5–6 days. The user's run history records 120+ failed Cross-platform build workflow attempts before the focused Windows Restore security probe was separated; the focused probe has reached 251 total runs, including both passed and failed runs.

A read-only audit of the current source confirms that the #240–#251 controls are already implemented. Do not repeat them:

- Exact LocalService source-token shape and enabled restricting SID validation (#240–#241).
- Least-privilege cross-process source-token handle rights (#242).
- Binding the duplicated token to the active SCM-reported LocalService process using TokenId comparison (#243–#244).
- SCM source-service PID, own-process, and restricted service-SID configuration checks; accepting only START_PENDING or RUNNING during the hand-off (#245–#247).
- Decimal-only PID and token-handle parsing with malformed and overflow rejection (#248–#251).

The existing service harness also contains a separate named-pipe proof for accepting a registered trusted process and rejecting a hostile process with the same logon SID. This is not a new production broker feature and must not be reimplemented as another standalone test.

The SYSTEM broker remains a disposable CI service started by the test harness. Its command-line PID/remote-token-handle hand-off is test scaffolding, not production IPC. The restore-broker-protocol crate has framing, session sequencing, and typed request/response boundaries, but no transport I/O or peer authentication. These components are not yet wired together.

Audit conclusion: no further DACL canaries, duplicate source-token checks, duplicate PID/TokenId checks, duplicate parser tests, or duplicate named-pipe identity tests are justified now. The next unanswered problem is the production trust boundary that connects an authenticated Restore service request to a narrowly authorized SYSTEM broker operation. Design and threat-model that boundary before writing more code. The original direct restricted LocalService CreateAppContainerToken call still returns Win32 error 5; the diagnostic broker route is not a production fix. Restore remains unavailable.


## Windows Restore broker architecture — design checkpoint (2026-12-23)

The next phase reuses the existing bounded broker protocol, worker bridge, and named-pipe process-object proof. The existing pipe proof is not a missing feature: it authenticates a registered process object with CompareObjectHandles and rejects a hostile child sharing the same user/logon SID. Its trusted process handle is registered by the elevated disposable harness through a report file, so that bootstrap is test-only and is not production broker authentication.

Production design direction: the restricted LocalService Restore service initiates a connection to a single-instance local named pipe owned by the LocalSystem broker. The broker authenticates the pipe client by checking its impersonated token and session, independently querying the fixed Restore service through SCM, opening the SCM-reported and pipe-reported process objects, and comparing those handles with CompareObjectHandles. The trusted process reference must come from SCM, not from a PID or handle value supplied by the client. The broker then opens and validates the primary token from that authenticated process handle.

The current command-line PID and remote token-handle arguments remain test scaffolding only. The production candidate is OpenProcessToken on the authenticated SCM process handle with TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY, followed by the existing exact token validation and TokenId binding. This access path requires one focused Windows proof; failure must be fail-closed, with no fallback to a client-supplied handle.

The native transport must authenticate the peer before creating a protocol session. It will reuse the existing bounded SessionStream/ResponseStream and worker bridge, while preserving the harmless-operation allow-list. No generic command/path interface or Restore authority is introduced. The next implementation slice is the broker-owned pipe plus SCM-derived process-object authentication; then prove source-token acquisition; then connect the existing protocol and worker bridge.

No new code or CI run was added in this design checkpoint. The original direct restricted LocalService CreateAppContainerToken failure remains Win32 error 5. Restore remains unavailable.


## Windows Restore broker — source-token and pipe evidence through #260

- #252 passed after a README correction only; it was documentation-only.
- #253 failed because the broker command-line change landed before the matching harness update. #254 passed after both source changes were present.
- The broker now derives the source service PID from SCM. It opens the SCM-identified process with PROCESS_QUERY_LIMITED_INFORMATION and obtains the primary token through OpenProcessToken with exactly TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY.
- The source token retains the exact enabled restricting-SID and Restore service-SID checks. Its TokenId must match an independent query-only process-token snapshot; SCM must continue to report the same active process.
- #255 passed the broker-owned LocalSystem pipe handshake with an exact protected DACL, remote-client rejection, SCM process-object binding through CompareObjectHandles, and impersonated LocalService token/service-SID/session validation.
- #256–#259 exposed a test-client startup bug: the hostile child called WaitNamedPipeW once and exited immediately on ERROR_FILE_NOT_FOUND before the broker pipe existed. The service then stopped, so the broker correctly refused the missing SCM process. A bounded SCM PID wait, early RUNNING report, and longer timeout alone did not correct the one-shot discovery logic.
- #260 passed after the hostile child adopted bounded retry handling for ERROR_FILE_NOT_FOUND, ERROR_SEM_TIMEOUT, and ERROR_PIPE_BUSY. The broker log records one hostile process-object rejection and successful authentication of the actual SCM service process.
- #260 also passed the existing named-pipe regression, source-token checks and direct token acquisition, AppContainer worker identity/isolation, Job Object containment, and cleanup proofs.

Evidence boundary: The broker-owned pipe and process-object authentication are now demonstrated in a disposable Windows CI service, not an installed production broker. The Rust broker protocol and worker bridge are not yet connected to this native pipe. Production operation allow-listing, safe resource-handle grants, signed installation/configuration protection, Restore transaction/recovery safety, and physical Windows 10/11 validation remain open. The direct restricted LocalService CreateAppContainerToken call still returns Win32 error 5. Restore remains unavailable.


## Windows Restore — Rust native bridge boundary (#261–#262)

The new `tools/restore-native-bridge` crate builds as both an Rust library and a Windows static library. Its C ABI is deliberately narrow: create/destroy one connection state, feed bounded broker-protocol bytes, obtain an encoded Worker request, and validate/encode the correlated broker response. The C header documents the interface and status codes.

The bridge reuses `SessionStream` and `WorkerBridgeExchange`. It rejects invalid, replayed, or unsupported broker requests; it accepts only the existing Ping operation; it validates the worker protocol response against the outstanding bridge exchange before creating a broker response. It performs no IPC, process creation, filesystem access, or Restore operation.

#261 passed the initial four bridge tests and Windows static-library build, along with the existing Windows security proof. #262 passed after removing unused-import warnings, adding input-size guards and the C header, and rerunning the full proof. The #262 logs record four passing bridge tests, a successful release static-library build, one hostile process-object rejection, successful SCM process authentication, and the existing AppContainer/Job Object/cleanup markers.

This is an ABI and protocol-translation milestone, not native transport integration. The static library has not yet been linked into `system_appcontainer_broker.cpp` or `service_probe.cpp`; the broker-owned pipe still exchanges its fixed diagnostic handshake rather than Rust protocol frames. The next implementation slice is to link and call this ABI from the native broker, then replace the fixed handshake with an authenticated session exchange while keeping the C++ broker responsible for all Windows process creation, explicit handle transfer, AppContainer restrictions, and Job Object containment.

The direct restricted LocalService AppContainer token creation call still returns Win32 error 5. No production Restore request is accepted, and Restore remains unavailable.


## Windows Restore — native Rust bridge C++ ABI link (#263–#266)

The Rust bridge's Windows static library is now linked into the disposable native SYSTEM broker. The C++ broker includes the bridge's public header and, only after authenticating the SCM-derived named-pipe peer, calls the Rust session-create function. It verifies nonzero session correlation values and destroys the connection state. The Rust bridge remains responsible only for protocol/session translation; it does not perform IPC or launch processes.

Linker investigation:
- #263: Rust tests and static-library build passed, but C++ linking failed on Windows system imports from Rust's standard library.
- #264: adding Kernel32, Ntdll, and Winsock libraries removed most unresolved imports but left the three address-wait synchronization functions unresolved.
- #265: adding Synchronization.lib resolved those imports. The C++ broker linked and the complete existing Windows security proof passed.
- #266: the harness now requires explicit evidence for exactly one hostile same-token process-object rejection and exactly one successful Rust bridge create/destroy after peer authentication. The complete workflow passed and emitted both markers.

#266 records:
- `system-broker-pipe-hostile-process-rejections=1`
- SCM process-object authentication accepted, with LocalService token, enabled service SID, and session matched.
- `system-broker-rust-bridge-abi=linked;session-created;correlation-values=nonzero`
- `system-broker-rust-bridge-abi=connection-state-destroyed`

This is a native C++/Rust ABI smoke test, not yet protocol transport integration. The broker-owned pipe still uses the fixed diagnostic handshake, and no Rust protocol frame has crossed it. The next slice is to retain the authenticated pipe connection, exchange the Rust session context and bounded broker frames over that connection, and connect the WorkerBridge output to a worker launched only by the native C++ AppContainer/Job Object path.

The investigation has taken approximately 5–6 days. The earlier checkpoint was 251 total focused probe runs; the focused probe has now reached 266 total runs. The 120+ failed Cross-platform build attempts before the probe was separated remain part of the investigation history.

The direct restricted LocalService AppContainer token creation call still returns Win32 error 5. The broker remains a disposable CI diagnostic service. Restore remains unavailable.


## Windows Restore — authenticated Rust Ping transport (#267–#269)

#267 completed the Rust client-side protocol bridge: it can create a correlated Ping request and validate a bounded/fragmented broker response. That milestone was unit-tested only; it did not use the Windows named pipe.

#268 attempted the first Rust Ping transport through the authenticated named pipe. Rust tests and the static-library build passed, but the native service-probe executable failed to link because restore_native_bridge.lib referenced __imp_BCryptGenRandom and the service-probe link command omitted Bcrypt.lib. The proof executable was therefore not produced, and the subsequent token-matrix step correctly failed rather than pretending to run.

#269 added Bcrypt.lib to the service-probe link command. The full Windows workflow passed. It ran 7 Rust bridge tests and emitted the mandatory transport evidence:
- system-broker-rust-protocol-transport=accepted;operation=ping;frame-bytes=36;worker-request-bytes=230
- system-broker-pipe-hostile-process-rejections=1

This proves a 36-byte Rust-generated Ping frame crossed the authenticated Windows broker pipe, was accepted by the Rust server bridge, and produced a bounded 230-byte Worker-protocol request. It does not yet prove that this request reached the actual AppContainer worker, that a Worker response crossed the pipe, or that the client accepted a correlated response over the pipe. The independent worker-isolation/Job Object proof remains a separate proof and must not be conflated with request execution.

The focused probe has reached 269 total runs. The investigation has taken approximately 5–6 days, and the earlier 251-run checkpoint plus 120+ failed Cross-platform attempts before probe separation remain part of the history. The direct restricted LocalService CreateAppContainerToken call still returns Win32 error 5. The broker remains disposable CI diagnostic infrastructure; Restore remains unavailable.


## Windows Restore — authenticated Ping-to-Worker round trip (#270–#308)

#308 passed the full focused Windows Restore security probe after the #307 diagnostic-marker collision was corrected. The broker-owned authenticated named pipe now carries a complete harmless Ping exchange: Rust broker frame accepted, bounded Worker request produced, Worker launched through the SYSTEM broker's CreateAppContainerToken path using the exact restricted LocalService source token, Worker response validated, correlated broker response returned through the pipe, and client acknowledgement accepted.

The #308 log explicitly records the production token marker with caller=LocalSystem, source=restricted-LocalService, SECURITY_CAPABILITIES provided, and a primary AppContainer result. The Worker stdio exchange exited with code 0; cleanup reports stdin closed, stderr nulled, zero active Job Object processes, Job Object closed, and process exited. The Rust protocol/bridge suites and full Windows proof passed.

#307 failed because the diagnostic-only native LowBox control and the broker's production Worker path shared the same report prefix. The exact-one assertion correctly rejected two records; it was not a Windows permission failure. #308 renamed only the diagnostic control's marker, preserving the strict assertion that exactly one production CreateAppContainerToken record exists.

**What is solved:** the disposable CI broker has demonstrated one complete authenticated, sandboxed Ping request/response round trip with the restricted LocalService source token and contained Worker cleanup. **What is not solved:** direct CreateAppContainerToken under restricted LocalService still returns Win32 error 5; the broker is not installed as a production service; no backup/restore operation is authorized; production resource-handle grants, transaction/recovery behaviour, installer/configuration protection, and physical Windows 10/11 validation remain open. Restore remains unavailable.

**Next:** add adversarial protocol cases over the actual authenticated pipe (malformed/oversized frames, invalid session/nonce, replay/duplicate requests, unsupported operations, disconnect and timeout/cancellation). Rejected requests must fail closed, launch no Worker, and produce no fabricated response. Then complete the production broker installation and lifecycle threat model before any production-service implementation.


## Windows Restore security probe — complete run audit (#316–#372, 2026-12-24)

This fills the missing history after #315. Workflow success means the focused CI proof passed; it does not mean direct restricted-LocalService AppContainer token creation is fixed.

### Authenticated-pipe adversarial protocol checks (#316–#323)
- #316 failed — commit 547d94d added malformed broker-protocol magic rejection; mandatory proof did not pass.
- #317 passed — commit 16d8194 aligned service-side verification with malformed-frame rejection; malformed-magic negative case passed.
- #318 passed — commit 44a9a20 added short-frame and oversized protocol-frame tests; both rejected without token creation, Worker launch, or response bytes.
- #319 passed — commit 928deea added named-pipe transport-overflow rejection; oversized transport message rejected with ERROR_MORE_DATA, no Worker launch or response.
- #320 failed — commit 6dab034 began tracking malformed-handshake rejection per connection; mandatory proof still failed.
- #321 passed — commit dbe9b05 added frame-length and negative-test counter diagnostics; malformed/short/oversized rejection checks passed.
- #322 failed — commit 4525bc1 added authenticated client-disconnect handling; disconnect proof did not pass.
- #323 passed — commit 354f4c0 independently verified a disconnect before any protocol frame; broker rejected it with no Worker launch or response bytes.
These runs expanded disposable broker protocol rejection coverage, not AppContainer profile or registry authorization.

### Restricted-token profile DACL canary and AccessCheck investigation (#324–#331)
- #324 failed — commit 9c54094 added a minimal Restore service-SID rights comparison. The profile DACL canary still failed its least-privilege pattern; real LocalService profile directory listing worked, but file/subdirectory creation returned error 5.
- #325 failed — commit 9e0aa2b narrowed the package-SID grant in the disposable canary; mismatch remained.
- #326 failed — commit 419c65b captured the disposable directory DACL before restricted access probes; evidence improved, canary still failed.
- #327 failed — commit c03db1d logged the raw service-SID ACE mask; canary still failed.
- #328 failed — commit 1b3e0f3 isolated the canary from temporary-parent delete rights; canary still failed.
- #329 failed — commit d078d1d added restricted parent DELETE/DELETE_CHILD diagnostics; parent-rights interaction was exposed, but no fix.
- #330 failed — commit 0609755 added independent restricted-token parent AccessCheck diagnostics; DuplicateTokenEx failed with Win32 error 5, so no valid new access decision.
- #331 failed — commit fc23329 switched to the effective LocalService thread token. AccessCheck executed, but the overall profile-object canary still failed.
No actual profile DACL was changed.

### Token-composition and restricted-SID diagnosis (#332–#339)
- #332 failed — commit 94666cc logged the effective token used by profile AccessCheck. The authoritative SCM restricted-token CreateProcessAsUserW attempt failed with error 5; a diagnostic attempt to disable Write Restricted as an ordinary group failed with error 1310. Restricting SIDs were not changed.
- #333 failed — commit b0aaba3 added isolated AccessCheck service-mask controls; authoritative restricted-token launch still failed with error 5.
- #334 failed — commit 614a8dc gave isolated AccessCheck controls a complete security descriptor; matrix and profile-canary failures remained.
- #335 failed — commit 3fcd0ac reported parent DACL ACEs against enabled/restricting SID sets; evidence improved, proof still failed.
- #336 failed — commit 23c9922 corrected SID ACE diagnostic pointer casts; run still failed.
- #337 failed — commit 88f20fc isolated parent DACL ACE AccessCheck results; profile-object canary still failed.
- #338 failed — commit f94cb7c reported effective token restriction state; no token restriction was removed, run still failed.
- #339 failed — commit f80ac00 cross-checked restricted-SID membership with CheckTokenMembership. It reported LocalService membership true although the captured restricting-SID list did not contain the LocalService user SID. This contradiction remains unresolved; it is not proof LocalService is a restricting SID.
The token matrix is diagnostic only and does not justify removing restricting SIDs or broadening permissions.

### Authz cross-checks and exact profile DACL evidence (#340–#346)
- #340 failed — commit 9f0b950 linked Authz for the profile DACL cross-check; existing profile-object canary still failed its mandatory access-pattern assertion.
- #341 failed — commit 4a9e36d initialized Authz before LocalService impersonation; resource-manager context issue was addressed, but canary still failed.
- #342 failed — commit 8eca522 added exact child-directory authorization cross-checks; expected canary pattern was still not correctly isolated.
- #343 passed — commit 7ac84bd fixed the synthetic canary DACL: broad LocalService ACE is included only when explicitly requested, not unconditionally on the parent. Profile-shaped directory/registry descriptors were denied and minimal Restore service-SID comparison allowed. Rust bridge tests (31) and Worker protocol tests (7) passed. This fixed the canary flaw, not token creation.
- #344 passed — commit 9f863aa added actual AppContainer profile DACL capture and Authz checks for file/subdirectory creation plus an in-memory minimal service-SID comparison. New exact-profile records were not yet forwarded by the service-probe allow-list, so those checks were not verified in this run.
- #345 failed — commit b8ba24f forwarded actual-profile DACL/Authz report prefixes through service_probe.cpp. Rust bridge tests/build completed, but native proof exited 1; available logs did not identify the exact failing assertion.
- #346 passed — commit 45cffe1 exposed exact profile evidence. Real LocalService profile directory listing worked, but adding a file (0x2) and subdirectory (0x4) was denied with error 5; Authz independently denied both. An in-memory descriptor copy with only the minimal Restore service-SID ACE allowed them. Real profile ACL unchanged. This strongly identifies a profile-write blocker but does not prove it is the only cause of token-creation failure.

### Registry mapping-key diagnostics (#347–#350)
- #347 passed — commit 34d11a8 forwarded registry Authz output. LocalService could read mapping root/package key but could not open either for required write rights (error 5); actual registry SDDL captured. Authz resource-manager initialization failed with error 5 under restricted impersonation, so allowed=0 was not a valid authorization decision.
- #348 failed — commit 1ea0ca9 moved Authz resource-manager initialization before impersonation and created context from effective restricted thread token. Both initializations succeeded, but AuthzAccessCheck returned error 87; workflow also failed a protocol-negative assertion. No valid registry authorization decision.
- #349 passed — commit 7d776b1 exposed protocol-negative evidence. All seven negative cases rejected exactly once before Worker launch and without response bytes. Authz resource manager, thread token, and context initialized, but AuthzAccessCheck still returned error 87; actual registry write opens remained denied with error 5.
- #350 passed — commit bab2a70 captured registry owner, group, and DACL. AuthzAccessCheck executed successfully and returned a real denial (result error 5) for mapping root and package mapping key for KEY_SET_VALUE | KEY_CREATE_SUB_KEY (0x6). Ordinary DACL grants LocalService full access, but restricted token's separate restricting-SID access check denies writes. Verified authorization finding; no permission change and no fix to CreateAppContainerToken.

### Registry service-SID comparison and exposed results (#351–#353)
- #351 failed — commit 3772b7e added an in-memory-only comparison using a copy of the actual registry DACL with the minimal Restore service-SID ACE. The native proof did not run because the new code referenced `request` outside its scope (C2065). This was a compile error, not an authorization denial or security change.
- #352 passed — commit ddafce3 corrected the request-variable scope and the diagnostic ran. The comparison records were not forwarded by the service-probe allow-list, so the key comparison result remained hidden. Actual registry Authz checks still denied write rights (0x6) with error 5; actual profile file/subdirectory writes were also denied, while the in-memory profile descriptor comparison allowed them. The direct LocalService token-creation failure remained.
- #353 passed — commit 4a8a37c forwarded the registry service-SID comparison records. For both the actual mapping root and package-mapping key, Authz denied `KEY_SET_VALUE | KEY_CREATE_SUB_KEY` (0x6), with `allowed=0` and result error 5. For each in-memory descriptor copy with the minimal Restore service-SID ACE, Authz allowed the same rights, with `allowed=1`, `granted=0x6`, and result error 0. No real registry ACL was modified. Rust bridge tests (31) and Worker protocol tests (7) passed; the disposable SYSTEM broker proof passed.
- Interpretation: this is strong, independently cross-checked evidence that the missing Restore service-SID grant explains the observed restricted-LocalService registry mapping write denials. It does not establish that registry authorization is the sole cause of `CreateAppContainerToken` failing with Win32 error 5, nor does it authorize changing the real registry ACL without a reviewed, narrowly scoped production design.

### Verified position at #353
The disposable CI broker's authenticated protocol, Worker round trip, Job Object containment/cleanup, and resource canaries remain diagnostic evidence. #343 corrected the synthetic profile DACL canary; #346 established actual profile write denials and an in-memory minimal service-SID comparison; #350 established actual registry mapping-key write denials; #353 confirmed that an in-memory minimal Restore service-SID ACE allows the same registry write rights that the actual descriptors deny.

Direct `CreateAppContainerToken` while impersonating restricted LocalService still fails Win32 error 5. SYSTEM broker token creation is disposable CI diagnostic infrastructure, not an installed production broker. No real profile/registry ACL, token privilege, or restricting SID was changed. Production resource-handle grants, transaction/recovery safety, signed installation/configuration protection, and physical Windows 10/11 validation remain open. Restore remains unavailable.


### Disposable registry/profile canary follow-up (#354–#372)
- #354 failed — commit 140863c added a real disposable registry DACL write canary, but the canary failed before a valid LocalService comparison was produced.
- #355 failed — commit 3205867 attempted to forward the canary results; required broker access markers were absent.
- #356 failed — commit d9e9a41 protected the disposable registry DACL canary from inherited ACEs, but the restricted access proof still failed.
- #357 passed — commit 29968fc creates the registry DACL canary as SYSTEM before LocalService access checks. The focused broker proof passed; profile-shaped directory and registry canaries denied access under the base descriptor and allowed the minimal Restore service-SID comparison. This is disposable test evidence only.
- #358 failed — commit 4ae7fb4 attempted minimal service-SID rights on the disposable AppContainer profile; profile-folder resolution failed with HRESULT 0x80070002.
- #359 failed — commit e0e855e preserved existing disposable profile ACLs while adding the service SID; profile-folder resolution still failed with HRESULT 0x80070002.
- #360 failed — commit ade91e9 moved the disposable AppContainer folder resolution under LocalService; opening the disposable mapping root failed with Win32 error 183 (already exists).
- #361 failed — commit 03ce2c0 corrected registry open-status handling to use LSTATUS; opening the package mapping key still failed with Win32 error 87.
- #362 failed — commit 2691f91 corrected LocalService profile report line delimiters; the focused proof still failed.
- #363–#367 failed — commits 6f05826, d5b6aa8, 623525b, d1f6f89, and 2d623bf progressively traced, forwarded, and exposed registry Authz/security-descriptor phase markers. These were instrumentation/reporting attempts; the required registry evidence was not yet reliably reaching the service report.
- #368 failed — commit 67b07a2 corrected registry phase report-line parsing; the mandatory proof still failed.
- #369 failed — commit 0099393 traced actual disposable registry canary operations. This produced useful phase evidence but the overall proof and cleanup still failed.
- #370 failed — commit 541f134 corrected registry canary instrumentation but the native C++ build failed on syntax errors (C2143/C2059).
- #371 failed — commit cc59300 forwarded the phase diagnostics. The trace showed actual LocalService-impersonated registry canary open/write/create-subkey operations returning status 0, but the service report omitted required registry result markers and the disposable service timed out during cleanup. This was not a valid completed proof.
- #372 passed — commit c5e184c aligned the canary with the observed Win32 operations and completed the focused proof. The disposable SYSTEM broker successfully opened/wrote the LocalService AppContainer mapping root and package mapping key (Win32 0). Authz allowed `KEY_SET_VALUE | KEY_CREATE_SUB_KEY` (`allowed=1`, `granted=0x6`, `result-error=0`). The broker-created LocalService+AppContainer child retained the source token's restricting SIDs, was Job Object-contained, verified the staging marker, and remained denied read/write access to the AppContainer canaries.
- Interpretation: #350–#353 were valid denials for the earlier registry descriptors/canary state; #372's disposable registry canary now succeeds. The earlier denial must not be presented as the proven remaining cause of the direct token-creation error.
- Still unresolved: direct restricted-LocalService `CreateAppContainerToken` returns Win32 error 5; attempting the same API while the SYSTEM broker impersonates LocalService also returns error 5. #372's passing route is a disposable CI broker, not a production broker. No production profile/registry ACL, token privilege, or restricting SID was changed. Restore remains unavailable.
- [Focused Windows Restore probe #372](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/51608080189)

## Windows Restore — brokered resource-handle allow-list proof (#373–#388, 2026-12-28)

The focused Windows probe now verifies a two-handle resource grant with distinct rights and a third inheritable decoy excluded from the explicit process handle list. The child can append only through FILE_APPEND_DATA, read through FILE_READ_DATA, cannot write through the read-only handle, cannot truncate, and cannot open the protected resource by path. Job Object containment and cleanup are mandatory.

#373 failed while placing the marker in a SYSTEM-protected staging directory; #374 passed after moving the marker into an AppContainer-writable location. #375–#377 exposed a no-CRT linker/fixture-argument issue; #378 identified the trailing-argument parser failure; #379 corrected the null terminator but exposed a protocol assertion mismatch; #380 passed after adding precise protocol-negative diagnostics and completed the two-handle proof.

#381–#387 were attempts to prove that an inheritable decoy handle omitted from PROC_THREAD_ATTRIBUTE_HANDLE_LIST was unavailable to the child. #381 and #387 reached the native fixture but failed with STATUS_INVALID_HANDLE. #382–#385 were unsuccessful SEH/compiler attempts; #386 compiled but failed linking because SEH introduced the unavailable __C_specific_handler dependency in the minimal no-CRT fixture. No security boundary was relaxed.

#388 passed after replacing the SEH/direct-invalid-handle approach with DuplicateHandle followed by file-identity inspection when a numeric handle exists. The full mandatory assertion passed, covering the two allowed handles, excluded inheritable decoy, least-privilege append/read operations, denied path open and truncation, Job Object containment, and cleanup. This resolves the diagnostic test failures from #381–#387.

**Evidence boundary:** The proof demonstrates explicit handle-list behavior in a disposable CI fixture. It does not establish production Restore resource authorization, installed broker security, transaction/recovery safety, or physical Windows 10/11 validation. Direct restricted-LocalService CreateAppContainerToken continues to return Win32 error 5. Restore remains unavailable.



### Excluded-handle positive control (#389–#390, 2026-12-28)
- #389 failed — commit cd65ac6 added a positive control using the known-valid inherited read handle, and updated the fixture plus mandatory assertion to require its report marker. The broker report producer was not updated until the next commit, so this intermediate commit's expected report and producer were out of sync. Treat this as a commit-sequencing failure, not a failure of the underlying handle-security behavior.
- #390 passed — commit b58f1df updated the broker report producer to match the positive-control marker. The complete focused Windows job passed with the exact mandatory assertion. A valid inherited handle was successfully duplicated as a positive control; the unlisted inheritable decoy remained excluded. Separate append-only/read-only grants, denied path access and truncation, Job Object containment, and cleanup remained enforced.
- This strengthens the disposable CI proof of explicit handle inheritance. It does not establish production Restore authorization, production broker installation/security, transaction or recovery safety, or physical Windows 10/11 validation. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5. Restore remains unavailable.
- [Focused Windows Restore probe #390](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52257772882)


## Windows Restore — exception-path cleanup and pipe-disconnect synchronization (#391–#393, 2026-12-28)

- #391 passed — commit 17de507 added an exception-unwinding test after all three disposable resource files and their handles were acquired. The test requires the handles to close before scope-guard deletion and verifies that all three files are absent afterward.
- #392 failed — commit e1ba603 corrected the cleanup-path variables to be mutable, but the focused proof stopped earlier: the existing authenticated pre-frame client-disconnect check failed before the exception-cleanup assertion ran. The failure exposed a race between closing the client pipe and the broker recording the server-side disconnect.
- #393 passed — commit dda01c4 added a bounded wait for the exact broker disconnect record before opening the next authenticated session. The focused Windows job passed, including the exact mandatory assertions. The Rust broker suite passed 31 tests, 0 failed, 1 ignored; seven protocol-negative cases were rejected; the SYSTEM broker created the contained LocalService+AppContainer child while retaining the source restricting SIDs.
- #393's success also validates the corrected mutable cleanup paths and mandatory exception-cleanup check. The proof covers deliberate C++ exception unwinding for three disposable files only; it does not establish cleanup after abrupt process termination, power loss, filesystem failure, or production deployment.
- Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. The broker is still disposable CI infrastructure, not an installed production broker. No production permissions, ACLs, token privileges, or restricting SIDs were changed. Restore remains unavailable.
- [Focused Windows Restore probe #393](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52259679269)


## Windows Restore — partial resource acquisition and cleanup ownership (#394–#397, 2026-12-28)

- #394 passed — added partial exception-unwinding stages after acquiring one, two, or three disposable resource files. The test checks that handles close before cleanup guards delete acquired files.
- #395 passed — forced CreateFileW to fail after one or two successful acquisitions. It requires the expected missing-parent error and verifies cleanup of earlier files plus absence of the failed target.
- #396 passed — tested a CREATE_NEW collision against a pre-existing sentinel. The collision must not arm cleanup ownership; the original sentinel and its contents must survive.
- #397 passed — added explicit braces to ensure partial-acquisition cleanup guards are armed only after each corresponding CreateFileW succeeds.
- #398 passed — corrected the final third-file acquisition-failure branch; all three cleanup guards now arm only after their respective CreateFileW succeeds. The focused Windows proof passed.
- Evidence boundary: these tests cover controlled C++ exception unwinding and acquisition-failure cleanup in disposable CI files. They do not cover abrupt process termination, power loss, filesystem failure, production resource authorization, or installed broker behavior. No production permissions, ACLs, token privileges, or restricting SIDs were changed. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5; Restore remains unavailable.
- [#394](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52262820313) · [#395](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52263537481) · [#396](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52264437635) · [#397](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52265104161) · [#398](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52265684564)


## Windows Restore — suspended-child cleanup and pipe protocol synchronization (#399–#402, 2026-12-28)

- #399 passed — added an injected exception after creating a suspended AppContainer child and before Job Object assignment. The mandatory assertion verifies child termination by RAII cleanup, the expected ERROR_PROCESS_ABORTED exit, and absence of the marker.
- #400 failed — the seven-case protocol-negative report contained six records; the transport-oversized-frame record was missing. This was an existing protocol-test synchronization issue, not a demonstrated failure of the suspended-child cleanup logic.
- #401 failed — FlushFileBuffers was used to synchronize delivery of the oversized frame, but returned ERROR_PIPE_NOT_CONNECTED (233) after the broker closed the pipe while rejecting the transport-oversized message. Client-side flush is unsuitable for this path.
- #402 passed — replaced the flush with a bounded wait for the exact broker-side rejection report, then retained the client-side closed-pipe/no-response check. The complete focused Windows job passed; the broker recorded all seven protocol-negative cases, including transport oversized (ERROR_MORE_DATA), and the mandatory assertions passed.
- The run continues to report direct restricted-LocalService CreateAppContainerToken failure (Win32 error 5). The SYSTEM broker is still disposable CI infrastructure. These tests do not establish production broker installation, production ACL/authorization correctness, transaction/recovery safety, abrupt-termination cleanup, or physical Windows 10/11 validation. No production permissions, token privileges, ACLs, or restricting SIDs were relaxed. Restore remains unavailable.
- [#399](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52266571379) · [#400](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52266633866) · [#401](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52267517351) · [#402](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52268179907)


## Windows Restore — suspended-child cleanup across Job assignment (#403–#404, 2026-12-28)

- #403 passed — added the injected exception case after suspended AppContainer child creation but before Job Object assignment. The cleanup assertion requires the ChildProcess wrapper to terminate the child, verifies the process-aborted exit through an independent witness handle, and confirms that the child did not execute its marker.
- #404 passed — added the exact mandatory assertion for the post-assignment case. The child is verified as a member of the Job Object, remains suspended, and is unwound while the Job handle remains open. This proves the ChildProcess cleanup path itself terminates the child; Job-handle closure is not the explanation.
- Both focused runs passed the native Rust broker bridge tests (7/7), Worker protocol suite (31 passed, 0 failed, 1 ignored), and all seven authenticated-pipe protocol-negative checks, including oversized-frame rejection with ERROR_MORE_DATA and no Worker launch or response bytes.
- Evidence boundary: controlled exception cleanup in disposable CI only. It does not establish cleanup after abrupt process termination, power loss, filesystem failure, production broker installation/authorization, or physical Windows 10/11 validation. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. No production ACLs, permissions, token privileges, or restricting SIDs were changed. Restore remains unavailable.
- [#403](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52268889306) · [#404](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52268911912)


## Windows Restore — running AppContainer child cleanup (#405–#408, 2026-12-28)

- #405 failed during C++ compilation because the added fixture command string had invalid escaping and an unterminated literal. No runtime proof ran in this attempt.
- #406 passed after correcting the quoted fixture command. It verified the resumed AppContainer child published its readiness marker and remained active before the injected exception; ChildProcess cleanup terminated it while the Job handle remained open.
- #407 passed after adding an exact mandatory assertion for the running-child cleanup report.
- #408 passed after arming the marker cleanup guard before launch. The focused job passed with the complete running-child assertion, seven authenticated-pipe protocol-negative cases, and the SYSTEM broker proof.
- The independent process witness observed ERROR_PROCESS_ABORTED, and the readiness marker was removed. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5. These are controlled disposable-CI tests, not production readiness or abrupt broker-termination validation. No production permissions, ACLs, token privileges, or restricting SIDs were changed; Restore remains unavailable.
- [#405](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52269924419) · [#406](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52269980751) · [#407](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52270028362) · [#408](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52270092003)


## Windows Restore — Job Object owner abrupt termination (#409, 2026-12-28)

- #409 passed — a disposable helper created a Job Object configured with KILL_ON_JOB_CLOSE, launched a child, assigned and verified Job membership, resumed the child, and signaled readiness. The controller confirmed the child was still running, then forcibly terminated only the helper process.
- The Job handle was non-inheritable and was not duplicated to the controller or child. The helper's termination closed the final Job handle; the child then exited and the independent controller witness confirmed it was no longer active (observed exit code 0). The test does not require ERROR_PROCESS_ABORTED for a Job Object kill.
- Evidence boundary: this validates the Windows kernel Job-close fallback in a disposable same-user helper fixture. It does not prove that the production SYSTEM broker's real AppContainer Worker Job is configured or owned identically, nor production crash recovery. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5. Restore remains unavailable; no production permissions, ACLs, token privileges, or restricting SIDs were changed.
- [#409](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52271115105)

### Windows Restore — Job Object owner termination isolation (#410–#411, 2026-12-28)

- #410 failed only at explicit decoy cleanup: the controller's process witness lacked PROCESS_TERMINATE, so TerminateProcess returned Win32 error 5. The assigned-child termination and unassigned-decoy survival checks had already succeeded.
- #411 added PROCESS_TERMINATE to the controller's two process witness handles and passed. The mandatory assertion verifies that helper termination closes its final Job handle, the assigned child exits, the unrelated decoy remains active, and the controller explicitly terminates and reaps the decoy.
- Rust bridge tests passed 7/7; Worker protocol tests passed 31/31 (1 ignored); all seven authenticated-pipe protocol-negative checks and the disposable SYSTEM broker proof passed. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. This is not production broker crash-recovery or installation proof; Restore remains unavailable.
- [#410](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52272106352) · [#411](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52272158882)

### Windows Restore — disposable SYSTEM broker owner-crash containment (#412–#421, 2026-12-28)

- #412–#416 failed because the test assumed the Job Object would still report exactly one total process after the child started. The check was corrected to require that the target Worker remains a Job member and that the Job still has active processes, while recording the actual counts.
- #417 failed when the controller tried to append its result to the protected service report. Controller-side evidence is now written to the CI log. The cleanup fallback now verifies the SCM-reported own-process broker image before terminating that disposable process.
- #418–#419 reached and passed the controller-side broker/Worker termination observation, but the mandatory assertion still expected the old report line from normal Job closure. #420 corrected the assertion and passed the complete workflow; #421 also passed after diagnostic marker cleanup.
- The passing test matched the broker PID to SCM, independently checked broker and Worker image paths and the Worker AppContainer token, confirmed both were live, terminated only the broker, and observed the Worker exit with no Job handle held by the controller. #420 recorded broker PID 6436, Worker PID 3632, Job active/total process counts 2/2, and Worker exit code 0. [#420](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52275329932) · [#421](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52275875687)
- Scope at this stage: this owner-crash proof used the disposable AppContainer fixture executable, not the Rust Restore Worker binary. The follow-up Rust Worker owner-crash proof is now complete; see the next section. Neither test is production broker crash-recovery or installation proof.
- Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. Restore remains unavailable; no security boundary was relaxed.

### Windows Restore — actual Rust Worker owner-crash containment (#422–#427, 2026-12-28)

- Added a test-fixtures-only hold mode to the Rust Worker. It writes a marker only after a valid response has been flushed, then stays alive. The Windows security workflow builds this test-only variant with the test-fixtures feature; normal production Worker builds do not include the mode. The workflow path filter now includes tools/restore-worker-protocol.
- The broker keeps the Rust Worker process and its kill-on-close Job handle after the valid stdio exchange. The separate AppContainer resource-isolation fixture is closed normally before the final broker crash boundary.
- #422 failed due to a Unix-only argument-parser import in the Windows build; #423 fixed it and passed. #424 accidentally used hold mode for diagnostic Worker launches too; #425 separated those launches and passed. #426 had a transient handshake-negative assertion failure because the malformed-handshake record was absent from the report; #427 reran and passed with all three handshake cases present.
- #427 independently verified the staged Rust Worker executable and AppContainer token, confirmed it was live in the broker-owned Job, terminated only the SCM-identified disposable SYSTEM broker, and observed the Worker exit while the controller held no Job handle. It recorded broker PID 8488, Worker PID 8800, Job active/total counts 2/2, request/response sizes 227/224 bytes, and exit code 0. All seven protocol-negative and three handshake-negative checks passed. [#427](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52278333981)
- Cross-platform #1409 passed Windows, macOS, Linux, and Gitleaks. [#1409](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52276595422)
- This is disposable CI evidence, not installed production-broker, service recovery, or physical Windows 10/11 proof. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. Restore remains unavailable; no security boundary was relaxed.


### Windows Restore — authenticated pipe stale-session replay rejection (#428, 2026-12-28)

- #428 passed an end-to-end replay test over the authenticated native pipe. A valid Ping frame created under an earlier authenticated session was replayed on a fresh session and rejected; the broker launched zero Workers and sent zero response bytes.
- The next legitimate Ping completed successfully, including the validated Worker response and client acknowledgement. All eight pipe protocol-negative cases and all three handshake-negative cases passed in the focused Windows job.
- [#428](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52293884095)
- Evidence boundary: disposable CI transport proof only, not installed production broker or production recovery. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. Restore remains unavailable; no security boundary was relaxed.


### Windows Restore — repeated authenticated pipe frame-timeout recovery (#429–#430, 2026-12-28)

- #429 verified that an authenticated LocalService peer that sends no protocol frame is rejected after the bounded frame deadline; the connection closes and the disposable broker continues.
- #430 repeated the case with a second consecutive authenticated connection. The broker required exactly two timeout rejections, each recording zero Worker launches and zero response bytes; the client verified both timed-out connections closed without response data. Stale-session replay rejection and the subsequent legitimate Ping/Worker exchange also passed.
- The focused Windows job passed. [#429](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52304359160) · [#430](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52305376244)
- Evidence boundary: disposable CI transport proof only, not installed production broker or physical Windows 10/11 validation. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. Restore remains unavailable; no security boundary was relaxed.


### Windows Restore — authenticated response-ACK rejection and single Rust Worker owner-crash witness (#431–#452, 2026-12-28)

- #431 passed the late-valid-frame-after-timeout case: the closed authenticated session cannot be revived by a delayed valid Rust Ping; the broker rejects it without a Worker launch or response, then accepts a fresh legitimate session.
- #432–#437 corrected broker-wide resource-handle evidence and Rust Worker lifecycle counts, then made malformed response-ACK classification per connection. #438–#439 corrected an independent parent-side handshake-negative assertion while preserving broker-authored category checks.
- #440–#441 added oversized response-ACK rejection. The broker disconnects immediately on an oversized message and does not drain attacker-controlled trailing bytes; the eight-byte integration test verifies closure, no additional response data, and Worker termination.
- #442 failed compilation due to a mismatched guard destructor name; #443 then exposed stale session counts. #444 corrected the counts and passed the one-byte short-ACK case. #445 passed exact-length wrong-content ACK rejection. #446 correctly rejected a client disconnect after response validation but exhausted the bounded connection-attempt loop before owner-crash proof; #447 increased the test allowance by one and passed.
- #448's three-byte partial ACK rejection worked, but cumulative ACK counters caused multiple subsequent Workers to be retained. #449 introduced one-shot retention but consumed the slot too early; #450 and #451 still failed because multiple Workers reached the held-open state. These failures were in test orchestration/retention selection, not evidence that the malformed ACKs were accepted.
- #452 passed with the retention candidate gated on completion of the expected hostile ACK sequence (four malformed ACKs, one timeout, and one disconnect). The next legitimate connection alone becomes the owner-crash witness. The mandatory service assertions passed: one retained Worker stdio record, one valid response ACK, the Rust bridge suite (7/7), and Worker protocol suite (31 passed, 0 failed, 1 ignored). The controller independently matched the SCM broker, verified the live AppContainer Rust Worker, terminated the disposable broker, and observed the Worker exit through Job Object kill-on-close. [#452](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52344966220)
- Scope remains disposable CI evidence only. It is not installed production-broker, production authorization/ACL, transaction/recovery, or physical Windows 10/11 proof. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; Restore remains unavailable. No production security boundary or containment requirement was weakened.

### Windows Restore — authenticated response-ACK replay rejection (#453–#456, 2026-12-29)

- #453 passed the same-session duplicate-ACK case. After one valid `ACKR`, the client attempts a second valid ACK; the broker closes the one-shot connection, returns no extra response, and accepts exactly one ACK. The live Rust Worker owner-crash witness remains intact. [#453](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52463034417)
- #454 failed as an incomplete intermediate commit: the broker recognized the ACKR-as-request category, but the client-side replay case had not yet been committed, so the expected classification/count was missing and the owner-crash boundary was not reached.
- #455 included the fresh-session ACKR replay attempt. The broker/client logs confirmed rejection, connection closure, zero response bytes, and zero Worker launches. The run failed later because the SYSTEM broker did not authenticate the SCM Restore service process; cleanup also reported failure to stop the disposable service and restore the original Session 0 station DACL.
- #456 passed with the complete cross-session replay test. A prior response ACK sent as the first message on a fresh authenticated connection was rejected with zero Worker launches and zero response bytes. The exact protocol-negative count was nine. The final legitimate Rust Worker remained live in the broker-owned Job Object; the controller matched the SCM broker PID, terminated the disposable broker, and verified the Worker exited on Job Object close. Rust bridge tests passed 7/7; Worker protocol tests passed 31 passed, 0 failed, 1 ignored. [#456](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52463967494)
- Evidence boundary: disposable CI only. These runs do not establish installed production broker behavior, production ACL/authorization correctness, transaction safety, production service recovery, or physical Windows 10/11 readiness. Direct restricted-LocalService `CreateAppContainerToken` still fails with Win32 error 5; Restore remains unavailable. No production security boundary or containment requirement was weakened.


### Windows Restore — authenticated pipe one-request session enforcement (#457–#460, 2026-12-29)

- #457 failed during the initial second-valid-Ping integration because the new attempt conflicted with the existing duplicate-ACK test ordering. #458 corrected the ordering and passed, but the test still attempted the second Ping without first proving that the broker had closed the pipe. [#457](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52465794619) · [#458](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52466402862)
- #459 strengthened the client proof: it waits for an observed broken/not-connected pipe and checks for no extra response bytes before sending a second otherwise-valid Ping. That write must fail with an expected closed-pipe error. #459 passed. [#459](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52466960416)
- #460 added independent Rust bridge enforcement. After the first broker response is produced, the bridge marks the session complete; a second request, even with a fresh valid request ID, is rejected and poisons the connection. The new regression test passed; native bridge tests passed 8/8 and Worker protocol tests passed (31 passed, 0 failed, 1 ignored). [#460](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52467644178)
- The focused Windows Restore workflow passed for #458–#460. These changes do not fix direct restricted-LocalService AppContainer creation: the diagnostic still reports `CreateAppContainerToken` failing with Win32 error 5. Restore remains unavailable; this is not production broker installation or physical Windows 10/11 proof. No security boundary was relaxed.


### Cross-platform build — run ledger (#1409–#1432, 2026-12-28 to 2026-12-29)

- #1409 passed after the cross-platform Worker argument-parsing fix. [#1409](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52276595422)
- #1410–#1431 all passed. They were triggered by documentation/audit commits: Worker owner-crash proof notes (#1410–#1412), broker threat-model updates (#1413, #1417, #1421), Restore and authenticated-pipe run documentation (#1414–#1420, #1423–#1424, #1428–#1431), and repository-audit records (#1422, #1425–#1427). The individual run links are recorded in the matching #1409–#1432 ledger in `CHANGELOG.md`.
- #1432 passed after the #460 shared Rust bridge change. Windows, Linux, macOS, and Gitleaks jobs succeeded. Windows-specific AppContainer and handle-bound deletion checks were skipped on Linux/macOS. [#1432](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52467644189)
- These cross-platform passes do not replace the focused Windows Restore workflow. The Windows Restore #460 job passed its new bridge regression (8/8) and Worker protocol tests (31 passed, 0 failed, 1 ignored), but direct restricted-LocalService `CreateAppContainerToken` still returns Win32 error 5. Restore remains unavailable; no production security boundary was relaxed.


### Windows Restore — AppContainer caller-context diagnostics (#461–#466, 2026-12-29)

- #461 compared unrestricted LocalService, a simulated SCM-shaped token, and the actual SCM-created restricted LocalService token. The simulated token passed direct `CreateAppContainerToken`; the actual SCM token and its duplicate failed with Win32 error 5. The token comparison noted the SCM token's enabled Write Restricted group (`S-1-5-33`), but did not prove causation. `NtCreateLowBoxToken` could create and launch a contained AppContainer Worker; it did not fix the original API route. [#461](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52472162244)
- #462 passed read-only current-user registry, AppContainer mapping-key, and profile-folder checks. The restricted token could read the mapping key but could not open it for write; unrestricted LocalService could. No registry values or ACLs were changed. [#462](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52473134013)
- #463 split mapping write access into `KEY_SET_VALUE` and `KEY_CREATE_SUB_KEY`; both were allowed for unrestricted LocalService and denied for the SCM-restricted token. The observed mapping-key security descriptor was identical in both phases. This is an access symptom, not proof of the internal API failure path. [#463](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52473847120)
- #464 added read-only owner/group/DACL SDDL capture. The run failed at a response-ACK/pipe-closure evidence assertion after the diagnostic reached its lifecycle totals. #465 improved the failure report and passed; its output also revealed that the previous added-LocalService restricting-SID clone did not contain LocalService in `TokenRestrictedSids`, making that earlier experiment invalid. [#464](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52474442864) · [#465](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52475169278)
- #466 passed with the corrected SID-attribute check, but Windows rejected adding the LocalService user SID itself as an additional restricting SID with Win32 error 87 (`ERROR_INVALID_PARAMETER`). The five-SID clone was not created, so no access or AppContainer API test ran under it. Direct `CreateAppContainerToken` from the actual SCM-restricted LocalService token still returned Win32 error 5. [#466](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52475986034)
- Evidence boundary: disposable Windows CI diagnostics only. No production token, ACL, privilege, restricting SID, or Restore permission was changed or weakened. This does not establish production broker installation, authorization/ACL correctness, transaction safety, service recovery, or physical Windows 10/11 validation. Restore remains unavailable while direct restricted-LocalService AppContainer creation is unresolved.


### Windows Restore — AppContainer restricting-SID clone diagnostics (#467–#472, 2026-12-29)

- #467 failed compilation because the diagnostic called an unavailable reporting function. No security result was produced. [#467](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52478110499)
- #468 passed after correcting the diagnostic. The LocalService clone was created, but the resulting token retained only the original four restricting SIDs; the requested LocalService SID was absent. No AppContainer test was run under a five-SID clone. [#468](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52478806796)
- #469 failed compilation while adding the Builtin Users comparison. [#469](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52479428574)
- #470 fixed the reporting compile error and passed, but did not surface the Builtin Users result. #471 added explicit output, but the harness still filtered that report prefix. [#470](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52479838606) · [#471](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52483726681)
- #472 passed after the harness surfaced the result. Both the LocalService-SID and Builtin-Users-SID additions resulted in the original four restricting SIDs only. This matches Microsoft's documented CreateRestrictedToken behavior: when the source token is already restricted, the resulting restricting-SID list is the intersection of the supplied list and the source token's existing list. The experiment therefore does not indicate special handling of LocalService or a broken clone. [Microsoft API documentation](https://learn.microsoft.com/en-us/windows/win32/api/securitybaseapi/nf-securitybaseapi-createrestrictedtoken) · [#472](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52485363742)
- The direct CreateAppContainerToken call from the actual SCM-restricted LocalService process still fails with Win32 error 5. NtCreateLowBoxToken remains a diagnostic alternative only. No production security boundary was changed or weakened; Restore remains unavailable.


### Windows Restore — AppContainer caller-token composition diagnostics (#473–#490, 2026-12-29)

- #473–#477 expanded read-only registry access diagnostics. Component-by-component write opens and the independent Win32 AccessCheck agreed that the restricted service token could not open mapping-path keys for write in the token-matrix process. The SYSTEM broker's Authz and Win32 checks for its effective LocalService impersonation reported allowed access. This contrast did not explain the API failure by itself.
- #478–#480 tied the broker evidence to the actual SCM-created Restore LocalService process. #480 confirmed that the effective LocalService impersonation could open the mapping root and package mapping key for write access, with both AccessCheck and Authz allowing mask 0x6, while `CreateAppContainerToken` still failed with Win32 error 5.
- #481–#482 compared caller privileges and tested selected privilege changes only on disposable diagnostic callers. Disabling SYSTEM `SeDebugPrivilege` did not affect success; enabling `SeAssignPrimaryTokenPrivilege` or `SeIncreaseQuotaPrivilege` in LocalService did not resolve the failure. No production privilege was changed.
- #483–#487 established that restricted status alone is not sufficient to reproduce the failure: a restricted SYSTEM caller with SYSTEM+Everyone restricting SIDs succeeded. The successful caller's token shape was then safely surfaced after an intermediate diagnostic-formatting failure in #485 was corrected in #486–#487.
- #488–#490 narrowed the restricting-SID comparison. A SYSTEM caller with the exact four LocalService restricting SIDs failed; every three-of-four leave-one-out set failed; and each of the four individual SIDs also failed when used alone. These are controlled disposable SYSTEM caller tests, not proof that any one SID is the root cause.
- Some duplicated forms of the actual SCM source token succeeded when passed to `CreateAppContainerToken` by the SYSTEM broker without LocalService impersonation. The original call while impersonating the actual SCM-created LocalService identity still returns Win32 error 5. `NtCreateLowBoxToken` can create and launch a contained Worker but remains diagnostic-only and does not fix the original API route.
- Evidence boundary: disposable Windows CI only. No production LocalService token, privilege, ACL, restricting SID, or Restore permission was modified. No security boundary or containment requirement was weakened. Restore remains unavailable.
- [#473](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52486268654) · [#474](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52487160876) · [#475](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52487879604) · [#476](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52487894463) · [#477](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52488597653) · [#478](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52489385371) · [#479](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52489390482) · [#480](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52490243890) · [#481](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52491068395) · [#482](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52491887312) · [#483](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52492600804) · [#484](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52493475627) · [#485](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52494046556) · [#486](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52494067539) · [#487](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52495824091) · [#488](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52500930764) · [#489](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52501739045) · [#490](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52502312710)


### Windows Restore — AppContainer caller restricting-SID intersection diagnostics (#491–#497, 2026-12-29)

- #491 did not compile: the new diagnostic mixed wide and narrow string types. #492 fixed compilation, but the proof's post-run log check missed a concurrently appended LocalService timer positive-control record. #493 changed the check to rely on the broker-authored aggregate proof marker while retaining the timer-record validation and all other security checks. The authoritative proof passed in #493. [#491](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52504102143) · [#492](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52504630437) · [#493](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52505509062)
- #493's disposable SYSTEM caller matrix found that SYSTEM+Everyone succeeded, while SYSTEM alone and SYSTEM paired with the Restore service SID, Write Restricted, or the logon SID failed with error 5. #494 found SYSTEM+Administrators also succeeded, but SYSTEM+Authenticated Users failed. The result is not explained by restricted status alone or by any enabled group indiscriminately.
- #495 repeated the group comparison using enabled groups from the actual SCM LocalService token. Among the tested candidates, only SYSTEM+Everyone succeeded. Builtin Users, Service, Interactive, Authenticated Users, Restricted Code, Restore service SID, logon SID, Network, Write Restricted, and the other enumerated groups failed.
- #496 showed that SYSTEM+Everyone still succeeded when Everyone was deny-only in ordinary groups, while SYSTEM alone with deny-only Everyone failed. #497 reproduced that pattern with Administrators: SYSTEM+Administrators succeeded with Administrators deny-only, while SYSTEM alone failed. This indicates that ordinary enabled-group membership is not required in these disposable caller tokens; success tracks the candidate SID being present in the restricting-SID list. It remains a diagnostic correlation, not a confirmed explanation of the API's internal access check.
- The direct CreateAppContainerToken call while impersonating the actual SCM-created LocalService token still fails with Win32 error 5. The native NtCreateLowBoxToken alternative can create and launch a contained Worker but is not a fix for the original API route. The SYSTEM broker's successful AppContainer proof is separate from the unresolved direct LocalService call.
- Evidence boundary: disposable Windows CI diagnostics only. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- [#494](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52506631017) · [#495](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52509648516) · [#496](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52510230661) · [#497](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52511289486)


### Windows Restore — AppContainer restricting-SID composition diagnostics (#498–#506, 2026-12-29)

- #498 added each of the three non-Everyone LocalService restricting SIDs individually to the successful disposable SYSTEM+Everyone caller. All three additions succeeded. #499 tested all three possible pairs of those SIDs alongside SYSTEM+Everyone; all three pairs succeeded. #500 tested the complete set of all four LocalService restricting SIDs alongside SYSTEM+Everyone; it also succeeded. This shows that none of those additional SIDs, alone or together, explains the original LocalService denial when Everyone is present in the disposable caller's restricting list.
- #501 tested SYSTEM plus all three non-Everyone LocalService restricting SIDs without Everyone. The complete three-SID combination succeeded. #502 then failed to compile because the diagnostic's move-only SID wrapper was stored in a vector without move operations. #503 added safe move construction/assignment and passed; its exact four-SID LocalService composition test (without the synthetic SYSTEM SID) still failed AppContainer creation with Win32 error 5. The ProcMon artifact showed expected deliberate access-denial canaries, but did not expose an internal AppContainer mapping failure that explains the API result.
- #504/#505 tested a disposable SYSTEM caller with `SeTcbPrivilege` removed. The independent #505 report confirmed the privilege was absent and AppContainer creation still succeeded; SYSTEM callers with the privilege enabled or disabled also succeeded. The mere presence of `SeTcbPrivilege` is therefore not required for the successful SYSTEM caller and does not explain the actual LocalService failure.
- #506 tested each of the three possible pairs of non-Everyone LocalService restricting SIDs with SYSTEM, but without Everyone. All three pairs were created and verified, and all three AppContainer creation attempts failed with Win32 error 5. Combined with #501's successful complete three-SID combination, this narrows the disposable-caller observation to a possible requirement for the full three-SID set in that no-Everyone construction. It does not establish why Windows behaves this way or prove a production fix.
- Throughout #498–#506, the original direct `CreateAppContainerToken` call while impersonating the actual SCM-created restricted LocalService identity continues to fail with Win32 error 5. `NtCreateLowBoxToken` remains a diagnostic alternative only, not a fix for the original API route. The separate SYSTEM-broker proof passed, but that does not mean the direct LocalService route is resolved.
- Evidence boundary: these are disposable Windows CI diagnostics. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable while the original direct LocalService AppContainer creation failure is unresolved.
- [#498](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52512357002) · [#499](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52513612855) · [#500](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52515650808) · [#501](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52516399475) · [#502](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52516941005) · [#503](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52517376429) · [#504](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52518022553) · [#505](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52518761827) · [#506](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52519480370)


### Windows Restore — AppContainer token and registry-access diagnostics (#507–#514, 2026-12-29)

- #507 tested the complete three non-Everyone LocalService restricting SIDs in disposable SYSTEM callers. The three SIDs without SYSTEM failed; SYSTEM plus all three succeeded, both with and without Everyone. The actual SCM LocalService call remained denied. #508 attempted to add SYSTEM to a duplicate of the actual LocalService token, but Windows retained the original four restricting SIDs; the first version stopped on that expected refusal. #509/#510 corrected the experiment to report the unchanged token and only attempt impersonation if SYSTEM was actually present. No real service token was changed.
- #511 added a clearly labelled simulated token-composition diagnostic. Its matrix is not a restricted-service security proof and does not replace the actual LocalService API test. #512 added read-only Win32 AccessCheck and Authz checks for KEY_ALL_ACCESS on the actual AppContainer mapping root and package-mapping key. Both checks denied full access (granted=0), while the narrower set-value/create-subkey access check allowed 0x6. A hypothetical descriptor with an extra Restore service-SID ACE allowed the comparison request, but no ACL was changed and this does not prove that CreateAppContainerToken requires full access.
- #513 added per-right checks for ten registry permissions. The first run recorded these lines in the broker report, but the service-side output filter did not surface them. #514 corrected the filter and exposed the results. For both registry keys, AccessCheck allowed query-value, set-value, create-subkey, enumerate-subkeys, notify, create-link, and read-control; it denied delete, write-DAC, and write-owner. Authz agreed on set-value/create-subkey and the three denied administrative rights, but denied query-value, enumerate-subkeys, notify, create-link, and read-control where AccessCheck allowed them. This disagreement makes those individual results inconclusive until the Authz context is inspected. Both methods still agree that KEY_ALL_ACCESS is denied.
- Throughout #507–#514, the original CreateAppContainerToken call while impersonating the actual SCM-created restricted LocalService identity continues to fail with Win32 error 5. NtCreateLowBoxToken remains a diagnostic alternative only, not a fix for the original API route. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. Restore remains unavailable.
- [#507](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52520174891) · [#508](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52520808824) · [#509](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52521350179) · [#510](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52521373155) · [#511](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52522521948) · [#512](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52523453041) · [#513](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52524094698) · [#514](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52524887329)


### Windows Restore — Authz context and registry-right diagnostics (#515–#525, 2026-12-29)

- #515 added read-only Authz client-context inspection. #516 failed a handshake report-timing assertion; #517 corrected validation to use the broker's aggregate category proof and wait for the three client-side closure/no-response records. #517 confirmed all 19 Authz groups and all four restricting SIDs, including attributes, match the actual kernel token.
- #518 added the Authz user-SID comparison, initially hidden by the output filter. #519 exposed it but failed a separate named-mutex report assertion; #520 corrected that report check without relaxing the underlying mutex proof. #521 later hit a timing-sensitive handshake client-evidence assertion. #522 passed without changing that handling, so it is not counted as the fix for #521.
- #523 added read-only RegOpenKeyExW checks for individual rights on both the AppContainer mapping root and package-mapping key. #524 surfaced the records but failed because the controller read the broker's one-request-per-session aggregate before the client confirmation was appended. #525 now waits for exactly one valid client record and passed.
- #525 confirmed Authz user SID S-1-5-19 matches the kernel token; all 19 ordinary groups and four restricting SIDs also match. Actual registry opens succeeded for query-value, set-value, create-subkey, enumerate-subkeys, notify, create-link, and read-control; delete, write-DAC, and write-owner were denied. Results were the same for both mapping keys.
- Actual opens agree with Win32 AccessCheck, but Authz continues to deny query-value, enumerate-subkeys, notify, create-link, and read-control. It agrees on set-value/create-subkey and delete/write-DAC/write-owner. The Authz discrepancy remains unresolved despite the exact user/group/restricting-SID match; this is not evidence that the API requires or lacks any particular right.
- The original direct CreateAppContainerToken call under the actual SCM-created restricted LocalService identity still fails with Win32 error 5. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. NtCreateLowBoxToken remains diagnostic-only. Restore remains unavailable.
- Runs: [#515](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52525561599) · [#516](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52526160703) · [#517](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52527581502) · [#518](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52528257630) · [#519](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52535796701) · [#520](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52537834711) · [#521](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52538456478) · [#522](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52538476599) · [#523](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52539828576) · [#524](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52539839187) · [#525](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52540569839)


### Windows Restore — restricted-token comparison and diagnostic recovery (#526–#534, 2026-12-29)

- #526 failed compilation on an invalid SID cast and a shadowed variable; #527 fixed both and passed. Its read-only DACL inspection confirmed the Restore service SID's explicit 0x6 mapping-key grant. No ACL changed.
- #528 failed compilation due to the synthetic registry generic mapping's declaration order. #529 corrected it and passed; #530 exposed the synthetic ACL records in the workflow output.
- #531 passed after completing the in-memory security descriptors. AccessCheck allowed the controlled requests; Authz denied the ordinary-user-only case but allowed the service-restricting-SID-only and Everyone-restricting-SID-only controls.
- #532 failed compilation because IsTokenRestricted was called with the wrong signature. #533 corrected it but exposed a runtime issue: DuplicateTokenEx failed with Win32 error 5 because the source thread-token handle had only TOKEN_QUERY access. The optional comparison aborted the broker and caused downstream cleanup failures.
- #534 passed after making that optional comparison non-fatal and opening a separate duplicate-capable source handle. Original and duplicate AccessCheck results matched across all three synthetic ACL controls. The broker reached the intended live-worker owner-crash boundary; closing its job terminated the Worker, and service/profile/staging/report cleanup was verified. This resolves the #533 diagnostic failure, not the underlying AppContainer issue.
- The Authz-versus-AccessCheck discrepancy remains unresolved: in the ordinary-user-only synthetic control, AccessCheck allowed the request while Authz denied it with result error 5. Both methods allowed the two restricting-SID positive controls.
- The actual direct CreateAppContainerToken call while impersonating the SCM-created restricted LocalService identity still fails with Win32 error 5. The SYSTEM-broker success is separate and does not resolve the original route. NtCreateLowBoxToken remains diagnostic-only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#526](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52541482184) · [#527](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52547056599) · [#528](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52549369793) · [#529](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52549433960) · [#530](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52550157123) · [#531](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52551049987) · [#532](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52551847097) · [#533](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52552336549) · [#534](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52553507999)


### Windows Restore — LocalService bootstrap comparison and reporting follow-up (#535–#545, 2026-12-30)

- #535 passed after adding three Authz-context origin comparisons. Contexts created from the original SCM token, the effective impersonation token, and a duplicate of that token made identical decisions for the tested synthetic ACLs. Kernel object canaries agreed with Authz for the tested restricted-token access cases; standalone Win32 AccessCheck still differed on the ordinary-user-only synthetic case. This did not resolve the original direct LocalService AppContainer creation denial.
- #536 failed compilation because `EVENT_QUERY_STATE` was not defined; #537 then exposed a report-timing/count issue for the named Job Object LocalService positive control. #538 corrected the report validation while retaining the broker aggregate proof, AppContainer denial, and cleanup assertions. The LocalService Job Object canary passed and the AppContainer remained denied access to the protected Job Object.
- #539–#541 added and repaired a bootstrap-profile comparison for a LocalService service without `SERVICE_SID_TYPE_RESTRICTED`. #539/#540 initially failed source-identity validation (the report may identify LocalService by SID `S-1-5-19`); #541 corrected the identity check and report line-separator handling. The comparison was validated internally, but its outcome was not visible in the workflow output.
- #542 attempted to expose the comparison label but failed compilation because the label was inserted into the report-building expression, producing an invalid pointer addition. #543 corrected that placement and passed. #544 then failed compilation because the code appended to an out-of-scope `report` variable. #545 removed that unnecessary append; the comparison is already persisted to the report file and the harness later reads that file. #545 passed.
- #545's visible diagnostics still show the original actual restricted LocalService `CreateAppContainerToken` call failing with Win32 error 5. The separate disposable-token matrix also showed direct creation succeeding for its unrestricted LocalService-like control and failing for the actual restricted-token case, but those simulated/derived callers are not a substitute for the original SCM-created service test. Importantly, the expected `localservice-profile-bootstrap-api-comparison=` / `bootstrap-create-appcontainer-token=` outcome was still absent from the successful-run log, despite both prefixes being present in the output filter. Therefore the ordinary-LocalService-versus-restricted-LocalService comparison remains unconfirmed from visible evidence and must not be interpreted as a pass or failure.
- The direct LocalService failure remains unresolved. `NtCreateLowBoxToken` and SYSTEM-broker routes remain diagnostic alternatives only; neither fixes the original direct API route. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#535](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52554673140) · [#536](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52685005244) · [#537](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52685347693) · [#538](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52685774869) · [#539](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52686279712) · [#540](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52686618790) · [#541](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52687811898) · [#542](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52688245715) · [#543](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52688675242) · [#544](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52689157949) · [#545](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52689551158)

### Windows Restore — bootstrap token comparison and ordinary service-SID investigation (#546–#557, 2026-12-30)

- #546–#547 passed with the ordinary LocalService bootstrap comparison visible. The bootstrap LocalService token (created without the Restore service's restricted-SID configuration) successfully called `CreateAppContainerToken` and returned an AppContainer token (Win32 0). The actual SCM-created restricted LocalService token continued to fail the direct call with Win32 5 (Access denied). The separate `NtCreateLowBoxToken` route succeeded and produced a contained child, but remains diagnostic-only and does not fix the original API route.
- #548–#550 failed compilation because the new bootstrap matrix referenced an undeclared `service_sid`. #551 corrected the lookup to resolve the Restore service SID from the configured service name and verify it against the bootstrap token's groups; it passed.
- #552–#553 passed while adding the nine-case bootstrap restricting-SID matrix, but the matrix records were not visible in the workflow logs because the Windows service had no attached console. #554 failed compilation on a malformed newline literal and an out-of-scope report variable. #555 fixed the newline but still failed because `bootstrap_matrix_report` was declared in a narrower scope than the report writer. #556 hoisted the report to the enclosing service scope, corrected the newline and expected count, and passed with all nine matrix records visible. All nine disposable bootstrap combinations successfully created AppContainer tokens (Win32 0); the tested restricting-SID combinations alone did not reproduce the actual SCM-token denial.
- #557 passed after adding a disposable comparison intended to disable the Restore service SID only in a derived token's ordinary group list while retaining it as an enabled restricting SID. However, the parent harness initially omitted the comparison record from its output allowlist, so #557's successful workflow status did not establish the comparison's result. The actual SCM-created token remained unchanged.
- The visible #546–#557 evidence continues to show the actual SCM-created restricted LocalService direct `CreateAppContainerToken` call failing with Win32 5. The ordinary LocalService bootstrap call succeeds, and the nine bootstrap matrix cases succeed, but neither substitutes for the actual SCM-token test. The SYSTEM-broker and `NtCreateLowBoxToken` paths remain diagnostic alternatives only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#546](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690093060) · [#547](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690139960) · [#548](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690824663) · [#549](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690875528) · [#550](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690901507) · [#551](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52691352886) · [#552](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692149095) · [#553](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692200902) · [#554](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692974550) · [#555](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52693014461) · [#556](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52693457255) · [#557](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52694810945)



### Windows Restore — token metadata and ProcMon correlation follow-up (#574–#588, 2026-12-30)

- #574–#578 exposed and narrowed token-information query sizing failures in the LocalService profile/broker diagnostics. The broker failed before its owner-crash proof boundary, and cleanup checks reported incomplete teardown; these were failed diagnostic runs, not security results. #579 corrected the fixed-size token metadata reads and passed.
- #580–#581 added and surfaced the direct LocalService API boundary and caller/source token snapshot. The actual SCM-created restricted LocalService call continues to fail with Win32 error 5.
- #582–#584 added PID/time ProcMon correlation and explicit caller-PID ACCESS DENIED accounting. The direct caller had zero ACCESS DENIED events in the inspected +/-2-second window; this does not rule out an internal API check or another process's operation.
- #585–#588 added high-resolution boundary timestamps and system-wide ProcMon correlation, then corrected successive PowerShell parsing issues. #588 passed all workflow steps. Its trace reported 2,430 direct-caller events within +/-2 seconds, zero caller-PID ACCESS DENIED events, 26 all-process ACCESS DENIED events within +/-500ms, and 973 events in the nominal +/-10ms interval. However, the correlation-target line printed identical before/after values even though the native markers differed, so the precise +/-10ms interval remains unvalidated and must not be used to claim the failing operation has been identified.
- The separate SYSTEM broker's ProcMon trace includes registry and filesystem ACCESS DENIED events while impersonating LocalService. These are diagnostic observations, not proof that they caused the direct LocalService API failure. The direct API still returns Win32 error 5; SYSTEM broker and `NtCreateLowBoxToken` success remain diagnostic-only.
- No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. Restore remains unavailable.

### Windows Restore — API boundary timing and restricted-token adjustment follow-up (#589–#600, 2026-12-30)

- #589 passed the focused workflow with the same unresolved authoritative result: the actual SCM-created restricted LocalService token's direct `CreateAppContainerToken` call failed with Win32 5. The native low-box route succeeded but remains diagnostic-only; ProcMon found zero ACCESS DENIED events from the direct caller PID in its +/-2-second window.
- #590–#592 refined the high-resolution API timing records. #590's before marker still included report-file I/O; #591 moved marker capture directly around the API call but exposed a newline-parsing issue; #592 corrected the emitted line breaks.
- #593 passed with distinct chronological markers. Eight ProcMon events fell inside the exact caller interval, with no ACCESS DENIED result. ProcMon's exported CSV lacked thread IDs, so the evidence supports process-level correlation only, not thread-level attribution.
- #594 failed strict native proof lifecycle validation because the duplicate-ACK client completion count was zero. #595 passed after increasing the bounded client close observation and service-side handoff window while preserving exact lifecycle counts.
- #596's disposable token tests failed before reaching `CreateAppContainerToken`: disabling `S-1-5-33` through `CreateRestrictedToken` returned Win32 87, and attempting `AdjustTokenGroups` on a primary duplicate returned Win32 1310. #597 changed the latter experiment to use a disposable impersonation duplicate, then derive a primary copy; `AdjustTokenGroups` still returned Win32 1310.
- #598 added token type/level logging but again failed the strict duplicate-ACK lifecycle assertion (duplicate-client=0), so its token-matrix evidence was not accepted as a complete run. #599 corrected the handoff loop to 1,200 bounded 50-ms polls (60 seconds) and passed. The duplicate-ACK client completed, and the disposable impersonation duplicate was confirmed as token type 2, level 2; the group adjustment still failed with Win32 1310.
- #600 passed with a control experiment that attempted to disable ordinary group `S-1-5-11` on a separate disposable copy. Both `S-1-5-11` and `S-1-5-33` adjustments failed with Win32 1310 on confirmed type-2, level-2 impersonation duplicates. This broadens the observed adjustment limitation beyond the Write Restricted SID, but does not identify its underlying cause or prove an AppContainer creation result for either derivative.
- The authoritative direct SCM-token API still fails with Win32 error 5. The separate `NtCreateLowBoxToken` and SYSTEM-broker paths are diagnostic evidence only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. Restore remains unavailable.
- Runs: [#589](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52727879629) · [#590](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52728651131) · [#591](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52729484043) · [#592](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52729937761) · [#593](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52730643164) · [#594](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52731358527) · [#595](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52732127296) · [#596](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52733059074) · [#597](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52736217418) · [#598](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52736791095) · [#599](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52741464917) · [#600](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52742189474)


### Windows Restore — token-handle, profile-registry ACL, and caller/source controls (#601–#613, 2026-12-30)

- #601 passed the focused Windows Restore proof with the actual SCM-created restricted LocalService token still unable to complete the direct AppContainer creation path (Win32 error 5). The ordinary LocalService bootstrap/control path remained successful; the SYSTEM broker and native low-box route were diagnostic comparisons only.
- #602 added a disposable token-group adjustment control. Disabling a non-mandatory service-SID ordinary group on a bootstrap impersonation duplicate succeeded, but launching the resulting child failed separately with status 0xC0000142. The SCM token's Authenticated Users and Write Restricted groups were mandatory; the Restore service SID was non-mandatory. This did not establish a safe production adjustment or resolve the original API denial.
- #603 failed because the new CreateAppContainerToken diagnostic condition was not represented in the proof validator. #604 corrected the missing condition and passed. The disposable SCM-token service-SID adjustment succeeded, but the API still returned Win32 5; the child-launch check remained a separate failure. The real SCM token was not changed.
- #605 tested the API against the adjusted impersonation token before and after deriving a primary duplicate; both calls still returned Win32 5. #606 then confirmed that a DuplicateTokenEx(TOKEN_ALL_ACCESS) duplicate of the actual SCM source token could be created, but calling CreateAppContainerToken with it still returned Win32 5. This makes insufficient access on the source-token handle a less likely explanation, without identifying the API's internal denial.
- #607 introduced a disposable AppContainer profile-registry ACL experiment but failed strict broker/client lifecycle validation before its result could be accepted. #608 corrected the report handoff with a separate sidecar and bounded polling while retaining exact-one record checks; it passed. #609 verified the normal LocalService registry access checks and write-canary controls, but the dedicated all-access ACL probe result was not yet visible in captured output. #610 passed without surfacing the probe's dedicated records. #611 corrected the parent report allowlist and exposed the experiment: setup reached the ACL change, but token duplication failed because the probe tried to duplicate from an impersonation handle that intentionally lacked TOKEN_DUPLICATE.
- #612 corrected the diagnostic to use the separately verified SCM primary-token handle, which has TOKEN_DUPLICATE. It passed and showed the disposable duplicate succeeded, both registry keys opened with KEY_ALL_ACCESS, and CreateAppContainerToken still failed with Win32 5. The original registry DACLs were restored byte-for-byte (dacl-restored-exactly=1). Thus the tested registry access was not sufficient to resolve the denial; no production registry ACL change is justified.
- #613 added a 2x2 caller/source comparison: while impersonating the exact LocalService token, call the same API with the broker's verified SYSTEM primary token as the source, alongside the existing SCM-source call. The workflow passed, and the existing SCM-source-under-LocalService call remained Win32 5 with successful revert. However, the new SYSTEM-source control record was not added to the parent output allowlist, so its result was not surfaced in the captured logs and no conclusion can be drawn from that comparison yet. This is a reporting gap, not evidence that the control succeeded or failed.
- Across #601–#613, the authoritative direct API path using the SCM-created Restore LocalService token remains unresolved (Win32 5). NtCreateLowBoxToken, SYSTEM-broker execution, bootstrap tokens, and disposable token derivatives remain diagnostic controls only; none is accepted as a fix for the original direct route. All ACL experiments restored their original descriptors, and no production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. Restore remains unavailable.
- Runs: [#601](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52743152290) · [#602](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52743784492) · [#603](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52744453043) · [#604](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52744502232) · [#605](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52745526545) · [#606](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52746263931) · [#607](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52747609020) · [#608](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52748468554) · [#609](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52749526716) · [#610](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52750792926) · [#611](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52754731822) · [#612](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52758954014) · [#613](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52760153909)



### Windows Restore — LocalService caller context and child-process comparison (#614–#621, 2026-12-30)

- #614 exposed the previously hidden SYSTEM-source-under-LocalService control: it also failed `CreateAppContainerToken` with Win32 5. The SCM source under LocalService remained Win32 5.
- #615–#616 failed the strict SYSTEM-broker live-worker owner-crash boundary. Their diagnostic activity is retained as investigation history, not accepted as a completed proof.
- #617–#618 passed with a disposable LocalService impersonation token verified at `SecurityDelegation` level (3). `ImpersonateLoggedOnUser` and `RevertToSelf` succeeded, while both SYSTEM-source and SCM-source API calls under that context still returned Win32 5. A higher impersonation level did not resolve the denial.
- #619 exposed the original direct caller's token snapshot at the API boundary: the caller was the LocalService process primary token, and no thread impersonation token was present. The captured token composition matched the SCM Restore source token; the API remained Win32 5.
- #620's first fresh-child attempt failed because of incorrect command-line quoting and exited before the full service/broker rendezvous. #621 corrected the quoting and passed the full proof. The fresh child launched under the LocalService process context and was contained in a kill-on-close Job Object, but the child API outcome and child token snapshot were not surfaced. Since the helper returned success for completion regardless of the API's Boolean result, #621 does not establish whether the child API succeeded or failed.
- A follow-up diagnostic now requires and emits exactly one child caller-token snapshot and one child API-result record. Its result is pending; do not infer an API outcome from #621's workflow pass.
- The direct SCM Restore LocalService API remains unresolved (Win32 5). SYSTEM-broker, bootstrap, `SecurityDelegation` impersonation, and `NtCreateLowBoxToken` tests are diagnostic controls only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#614](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52761311176) · [#615](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52762448718) · [#616](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52762472566) · [#617](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52763363984) · [#618](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52763390330) · [#619](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52764685532) · [#620](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52765921020) · [#621](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52765974218)
