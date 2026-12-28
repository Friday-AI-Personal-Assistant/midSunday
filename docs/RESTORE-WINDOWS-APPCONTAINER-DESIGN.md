# Windows Restore Worker AppContainer launch design

**Status:** Engineering design and proof plan; this document does not enable Restore.

## Evidence update through focused probe #372 (2026-12-24)

The earlier #1267 differential launch remains historical evidence only: it used `SERVICE_SID_TYPE_UNRESTRICTED` and did not prove the intended restricted-service configuration. It must not be treated as a production launch solution.

The focused probe has since established a separate disposable SYSTEM-broker route. In #372, the broker created a LocalService+AppContainer child from the restricted LocalService source token, retained the source token's restricting SIDs, verified Job Object containment and the staging marker, and confirmed that the AppContainer child was denied access to the disposable read/write canaries. The source LocalService control could access the corresponding canaries.

#372 also completed the disposable AppContainer registry mapping canary: the mapping root and package mapping key could be opened/written under LocalService impersonation (Win32 0), and Authz allowed the requested `KEY_SET_VALUE | KEY_CREATE_SUB_KEY` rights (`allowed=1`, `granted=0x6`, `result-error=0`). This supersedes the earlier #350–#353 denial result as the latest disposable-canary observation; those earlier denials applied to the earlier descriptor/canary state. No production profile or registry ACL was modified.

**The direct restricted-LocalService `CreateAppContainerToken` call remains unresolved and still returns Win32 error 5.** The same API also fails with error 5 when attempted by the disposable SYSTEM broker while impersonating LocalService. The successful broker-created child is a diagnostic route only; it is not an installed production broker and does not enable Restore.

The remaining stop gates are unchanged: production broker installation and authenticated transport, narrowly authorized resource-handle transfer, service/configuration protection, transaction-safe Restore and recovery, signed-package validation, and physical Windows 10/11 validation. Restore remains disabled.

## 1. Objective and security boundary

The Windows candidate combines two independent mechanisms:

- **AppContainer identity at process creation** restricts the worker's access to files, registry, devices, processes, windows, and network resources unless explicitly granted.
- **A Job Object** supervises the worker and its descendants, with kill-on-close and no breakaway configuration.

The AppContainer must be established by the operating system when the worker process is created. Assigning an ordinary child to a Job Object after it starts does not establish an AppContainer identity and is not an acceptable substitute.

The existing `command-group` transport remains a prototype only. Its Windows Job Object behavior is not yet a verified AppContainer launcher, and it must not be treated as one.

## 2. Required native launch sequence

The future Windows launch adapter must implement and audit the following sequence. Any failed step aborts the operation; there is no unsandboxed fallback.

### A. Resolve a stable, per-user AppContainer profile

1. Use a stable, application-specific profile moniker with a documented versioning policy. Do not derive it from an untrusted request, archive name, or arbitrary path.
2. Call `CreateAppContainerProfile` with an empty capability list for the first prototype. The worker does not need network, camera, microphone, location, or broad device capabilities.
3. If the profile already exists, resolve its SID using `DeriveAppContainerSidFromAppContainerName`; do not treat every profile-creation error as "already exists".
4. Validate the returned SID and retain its allocation for the full launch/ACL operation. Free SID and profile-related allocations with the matching Windows APIs.
5. Profile creation denial, malformed SID, unsupported API, or unexpected HRESULT is a hard failure.

The profile is per user and per application. Its persistent lifecycle and cleanup policy must be explicit; do not delete/recreate it during every worker exchange.

### B. Prepare private staging and brokered IPC

1. Create a fresh, unpredictable staging location before launching the worker.
2. Construct and inspect the security descriptor/DACL using the exact AppContainer package SID. Grant only the minimum file and directory rights needed by the worker.
3. Do not assume that adding an AppContainer allow ACE alone defeats an unrelated process running as the interactive user. Windows access checks involve both the user/group and AppContainer identities, and owner rights can affect the result.
4. Prove with a separate ordinary same-user process that staging cannot be opened, listed, read, written, renamed, replaced, or deleted. Include tests for inherited ACLs, parent-directory traversal, owner rights, reparse points, and handles opened before ACL changes.
5. The broker must retain only the handles needed for cleanup and transaction coordination. The worker must not receive ambient access to the user's profile or arbitrary path authority.
6. The existing worker protocol deliberately has no path or password fields. Preserve that property. Transfer selected archive/destination authority through narrowly scoped handles or another documented brokered grant, not a path string alone.

If the required private staging ACL cannot be created and independently verified, do not launch the worker.

### C. Create the AppContainer process before any worker code runs

1. Build a `SECURITY_CAPABILITIES` structure containing the AppContainer SID and zero capabilities for the initial prototype.
2. Allocate and initialize a `PROC_THREAD_ATTRIBUTE_LIST`; add `PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES`.
3. Configure standard I/O only through an explicit, minimal inherited-handle list if the protocol requires redirected pipes. Do not inherit the broker's ambient handles. Validate handle inheritance flags and the exact handle list.
4. Call `CreateProcessW` for the pinned worker executable with `EXTENDED_STARTUPINFO_PRESENT` and `CREATE_SUSPENDED`. The security-capabilities attribute must be present on this creation call; do not launch normally and attempt to lower the token afterward.
5. Immediately open/query the new process token and verify `TokenIsAppContainer` and `TokenAppContainerSid` match the expected profile SID. Verify the effective capability set is exactly the approved empty set.
6. Keep the primary thread suspended until Job Object assignment and all launch invariants are verified.

The attribute list, security-capabilities structure, SID, capability array, command line, and handle list must remain valid for the full `CreateProcessW` call. The worker executable path must be resolved from trusted installation metadata, not user-controlled input.

### D. Assign lifecycle containment before resuming

1. Create a Job Object with a restrictive security descriptor.
2. Set `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`; do not set breakaway or silent-breakaway flags.
3. Assign the still-suspended process to the Job Object.
4. Query the process/job state and verify assignment succeeded. If the process is already constrained by an incompatible parent job, or nested-job assignment is unavailable, abort.
5. Only after AppContainer token verification and Job Object assignment succeed may the broker resume the primary thread.
6. On timeout, cancellation, broker crash, explicit shutdown, or protocol failure, close/terminate the Job Object and verify the complete process tree has exited within a bounded cleanup deadline.

A Job Object is lifecycle containment, not the filesystem/identity sandbox. AppContainer and Job Object acceptance must be measured separately.

## 3. Required native proof harness

Add a Windows-only integration probe before modifying the production transport. It should launch a dedicated fixture executable through the exact native sequence above and expose test-only modes:

- **Identity report:** return only the process's AppContainer flag, package SID, integrity level, and effective capability SIDs. The parent compares these against the expected profile.
- **No-network check:** attempt a controlled network operation and require denial when no network capability is granted. A network denial alone is not proof of filesystem isolation.
- **Private-staging access:** worker can access its explicitly granted staging; a separately launched ordinary same-user process cannot access it.
- **Handle minimization:** worker can use only the explicitly inherited/brokered IPC handles; unrelated inheritable parent handles are absent.
- **Descendant containment:** worker creates a descendant that retains an inherited pipe and then exits. Timeout/cancel/Job Object close must terminate both and release the pipe.
- **Pre-execution ordering:** fixture writes a marker immediately on its first instruction. The parent proves the process was already in the expected AppContainer and Job Object before that marker can be produced.
- **Failure injection:** profile creation failure, invalid SID, ACL failure, attribute-list failure, process creation failure, token mismatch, Job Object creation/assignment failure, resume failure, and cleanup timeout all fail closed.

The harness must use a separately built fixture binary, not only an ignored Rust test running inside the test harness process. Tests must run on supported Windows 10 and Windows 11 environments where possible. Hosted Windows CI is useful for API regression coverage, but it does not replace packaged-installer verification.

## 4. Windows-specific hazards and explicit stop gates

- **Same-user access is the decisive test.** A package SID on a DACL is not by itself evidence that an unrelated process under the interactive user cannot reach staging. Test the actual effective access using a separate ordinary process and adversarial directory operations.
- **Owner rights must be examined.** The staging owner and parent-directory ACL may allow the interactive user to rewrite permissions or replace the directory. The design must establish a safe owner/ACL arrangement without requiring undocumented assumptions or broad administrator privileges.
- **Inherited handles are authority.** Default handle inheritance is prohibited. Any IPC handle list must be explicit, minimal, and tested.
- **No network capability by default.** Do not add capabilities merely to make tests or worker startup pass.
- **No post-start token conversion.** The process must be created as an AppContainer through the security-capabilities process attribute.
- **No breakaway.** Job Object breakaway flags are prohibited. Descendant creation and nested-job behavior must be tested.
- **No fallback.** If AppContainer creation, private staging, token validation, Job Object assignment, or cleanup fails, Restore is unavailable for that operation.
- **Actual package matters.** The final proof must inspect the signed/installed Windows application and the worker executable it launches. An unsandboxed CI test process cannot certify the packaged product.

## 5. Acceptance checklist

A Windows prototype is accepted only when all of these are independently demonstrated:

1. The worker is created with the expected AppContainer SID before its first instruction.
2. Its capability set is the explicitly approved minimum (initially empty).
3. An unrelated same-user process is denied all access to private staging and control handles.
4. The worker can access only the validated resources explicitly brokered to it.
5. The worker and every descendant remain in the Job Object and are terminated on timeout, cancellation, broker crash, and shutdown.
6. The broker never accepts a response until the worker group has exited and all protocol pipes have reached EOF.
7. Every setup, validation, or cleanup uncertainty returns a typed failure and leaves Restore disabled.
8. The same checks pass against the signed/installed Windows package, not just a development executable.

## 6. Current decision

Windows is the first platform for a native AppContainer proof because the operating system exposes a documented process-creation attribute for AppContainer identity and a separate Job Object lifecycle mechanism. This is a prioritization decision, not evidence that the boundary has been achieved.

No production launcher, AppContainer profile, staging ACL, brokered resource transfer, or native Restore transaction is implemented by this design. Linux and macOS remain subject to their separate platform-specific gates. Restore remains unavailable on Windows, Linux, and macOS.

## 7. Primary Microsoft references

- [Launch an AppContainer](https://learn.microsoft.com/en-us/windows/win32/secauthz/implementing-an-appcontainer) — profile creation, SID, security capabilities, and process launch sequence.
- [CreateAppContainerProfile](https://learn.microsoft.com/en-us/windows/win32/api/userenv/nf-userenv-createappcontainerprofile) — per-user profile and returned package SID.
- [UpdateProcThreadAttribute](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-updateprocthreadattribute) — `PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES`.
- [SECURITY_CAPABILITIES](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-security_capabilities) — AppContainer SID and capability list.
- [CreateProcessW](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw) — extended startup information and process creation.
- [AppContainer isolation](https://learn.microsoft.com/en-us/windows/win32/secauthz/appcontainer-isolation) — file, process, and network isolation properties.
- [Job Objects](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects) — descendant lifecycle and kill-on-close configuration.


## 8. Shared pre-execution proof gate (Batch #1227, 2026-12-17)

The Windows AppContainer probe now uses one shared test-only launcher for process-lifecycle and profile-storage checks. The launcher creates the separate fixture suspended with the AppContainer security-capabilities process attribute and explicitly disables handle inheritance. Before returning a resumable child, it verifies the AppContainer token flag, validates that the returned package SID pointer and declared SID extent are contained in the returned token-information buffer, compares the exact SID with the expected profile, validates the capability-list count against its returned buffer, and requires zero capabilities. It then configures a kill-on-close Job Object, assigns the still-suspended process, and confirms job membership. Any failure returns an error and the process guard terminates the child; no unsandboxed fallback is introduced.

The fixture writes a marker as its first application-level action. The launch-order test proves the marker is absent while suspended and appears only after token verification and Job Object assignment have completed and the parent explicitly resumes the thread. The shared launcher passes `FALSE` for `CreateProcessW`'s `bInheritHandles` parameter. An earlier attempt to verify this by querying the parent event's numeric handle inside the child was removed: Windows may reuse the same numeric value for an unrelated child handle, so that probe was not a sound handle-table test and caused the fixture to terminate with `STATUS_INVALID_HANDLE`. The probe now records the API-level no-inheritance setting without claiming an independent child handle-table observation. Both existing tests use the shared launcher rather than maintaining independent process-creation and Job Object implementations.

**Evidence boundary:** This improves the probe's launch-order and token-verification evidence. It also makes the no-inheritance setting explicit at the CreateProcessW call, but does not independently enumerate the child's handle table. It does not establish private staging ACLs, same-user staging denial, network denial, descendant containment under every Windows condition, brokered IPC, signed-package/installer behaviour, or production Restore safety. The AppContainer profile local-data directory remains an explicitly rejected private-staging candidate. Restore remains unavailable.


## 9. AppContainer-only private staging ACL proof (Batches #1231–#1232)

A Windows-only integration test creates a unique staging parent and child directory owned by LocalService. Their protected DACL grants the current interactive user SID for the ordinary token access check, the exact AppContainer package SID for the restricted-token access check, and SYSTEM. The broad ALL APPLICATION PACKAGES ACE is deliberately absent. An inheritable Low mandatory-integrity label permits the Low-IL AppContainer to write; the same-user process still lacks the package SID required by the restricted-token check. SeRestorePrivilege is enabled for owner assignment and SeSecurityPrivilege for the mandatory label.

The dedicated AppContainer fixture must write and delete a marker inside the staging root. The same-user test process must be denied marker reads, directory enumeration, and peer-file creation. The initial #1231 descriptor omitted the user SID needed for the normal access check and lacked a Low mandatory-integrity label; Windows denied the fixture's marker creation. Batch #1232 corrects both conditions and awaits CI verification.

**Evidence boundary:** The test covers only the configured DACL, mandatory label, and tested hosted-runner token. It does not yet prove resistance to reparse-point substitution, parent-path replacement races, pre-opened handles, local administrators, signed installed packages, or production brokered handle transfer. Cleanup grants the elevated harness access only after isolation assertions. Production Restore remains unavailable.

## 10. Restricted LocalService CreateAppContainerToken differential and broker identity proof (runs #225–#251, 2026-12-23)

The restricted LocalService service still cannot call CreateAppContainerToken directly: the authoritative Windows probe records Win32 error 5. The native NtCreateLowBoxToken diagnostic succeeds, and a separate LocalSystem broker test can create and verify an AppContainer worker from a duplicate of the exact restricted LocalService primary token. This is a diagnostic route around the failing API context, not a production fix or an enabled Restore path.

The probe now verifies the source-token and broker hand-off more strictly:

- The source token must be a primary LocalService token with the Restore service SID enabled in its normal groups and exactly four enabled restricting SIDs: the Restore service SID, Everyone, the service logon SID, and Restricted Code.
- The broker independently opens the SCM-reported source process and inspects that process's own primary token. The token ID of the separately duplicated handle must match the process primary token ID, and the source process must remain active across the hand-off.
- The broker independently queries SCM for the named source service and requires an own-process service whose PID matches the supplied PID and whose service SID mode is SERVICE_SID_TYPE_RESTRICTED. During this test hand-off, SCM may legitimately report SERVICE_START_PENDING or SERVICE_RUNNING.
- The source token handle is opened with only TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY. Broker startup PID and handle arguments accept decimal digits only and reject signs, empty values, trailing characters, and overflow.
- The disposable directory and registry DACL canary records denial with the profile-style trustee list and success when the Restore service SID is added to the equivalent test DACL. The actual profile ACLs are inspected diagnostically; no real AppContainer profile DACL is modified.

Runs #243–#244 verified process-token identity binding. #245–#246 exposed an incorrect assumption that the source service must already be SERVICE_RUNNING during its startup hand-off; #247 corrected the check to accept only SERVICE_START_PENDING or SERVICE_RUNNING while retaining PID, own-process, and restricted-service-SID validation. #248 exposed a Windows max macro collision in the strict numeric parser; #249 corrected it. #250–#251 passed the parser and exposed its explicit validation marker. The final #251 log includes the SCM service validation, source-process token binding, strict source-token validation, directory/registry DACL canary, and successful broker worker proof. The direct LocalService CreateAppContainerToken error 5 remains present.

**Evidence boundary:** The LocalSystem broker is a disposable CI service created by the harness. It is not a production broker, does not implement the authenticated Windows IPC transport, and does not accept production Restore requests. The separate restore-broker-protocol crate remains an in-process protocol contract with no transport I/O. Same-SID executable authentication, broker service installation/configuration protection, production request authorization, safe handle-based resource grants, signed-package validation, complete network/handle isolation, transaction safety, and physical Windows 10/11 validation remain open. Restore remains unavailable.



## 11. Read-only implementation audit and no-duplication baseline (2026-12-23)

The investigation has taken approximately 5–6 days. The user's run history records 120+ failed Cross-platform build workflow attempts before the focused Windows Restore security probe was separated; that probe has reached 251 total runs, a mixture of passed and failed attempts.

A read-only audit of tools/restore-windows-service-probe/system_appcontainer_broker.cpp, service_probe.cpp, tools/restore-broker-protocol, the probe README, and the existing security evidence confirms that the following are already implemented and must not be repeated as new work:

- #240–#241: exact LocalService primary-token identity, enabled Restore service SID, and exactly four enabled restricting SIDs.
- #242: source token handle limited to TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY.
- #243–#244: broker independently inspects the SCM-reported process primary token and compares its TokenId with the duplicated handle.
- #245–#247: SCM validation of source-service PID, own-process type, and SERVICE_SID_TYPE_RESTRICTED; START_PENDING is accepted during the hand-off as well as RUNNING.
- #248–#251: strict decimal-only PID/handle argument parsing and rejection of empty, signed, malformed, and overflowing values.
- Existing service_probe.cpp named-pipe harness: explicit pipe DACL, client-token/session checks, and a separate trusted-process versus hostile same-logon process proof using process-object comparison. This proof is not connected to the SYSTEM broker.
- Existing disposable SYSTEM broker worker proof: child LocalService identity, AppContainer package SID, Low integrity, no capabilities, retained restricting SIDs, Job Object assignment before resume, kill-on-close, and cleanup checks.

The architecture boundary is the important finding. The SYSTEM broker is created as a disposable CI service by the harness. The test harness supplies a source PID and a numeric remote token-handle value on the broker command line; this is not a production hand-off design. The separate restore-broker-protocol crate provides bounded framing, session sequencing, and typed accepted/outstanding request capabilities, but explicitly has no transport I/O, peer authentication, or Restore authority. The pipe identity proof and protocol crate are not integrated with the SYSTEM broker.

Therefore, do not add another test for token SID shape, TokenId binding, SCM state, numeric argument parsing, or the already-proven named-pipe trusted/hostile process distinction. The next work item is a production broker threat model and transport design: trusted bootstrap, authenticated peer/process binding, fixed request authorization, safe resource-handle transfer, protected service installation/configuration, bounded connection lifecycle, and fail-closed behavior. Implement only after the design resolves those questions and reuses existing tested components.

Current failure status: direct CreateAppContainerToken from restricted LocalService still returns Win32 error 5. The SYSTEM broker result is diagnostic only. No production broker IPC or enabled Restore path exists; Restore remains unavailable.


## 12. Broker-owned pipe and same-token hostile-process rejection (#255–#260, 2026-12-23)

The diagnostic LocalSystem broker now creates a single-instance local named pipe using a protected explicit DACL. The effective DACL is read back and required to contain exactly SYSTEM full access and the Restore service SID read/write access. PIPE_REJECT_REMOTE_CLIENTS is enabled.

The restricted LocalService service connects as the pipe client. The broker reads the pipe-reported client PID/session, impersonates the client, validates the LocalService user SID and enabled Restore service SID, checks the token session against the pipe session, and compares the pipe client process object with the independently opened SCM-reported service process using CompareObjectHandles. The source PID is derived from SCM; neither PID nor token-handle numbers are accepted from the client.

The harness also starts a hostile child from the LocalService service process. The child inherits the same service token, so the service-SID DACL admits it. The broker rejects that connection because its process object does not match the SCM service process, disconnects it, and then accepts the actual service process. #260's output records exactly one hostile process-object rejection and successful trusted-process authentication. This is the broker-owned pipe proof; the earlier standalone pipe proof remains as separate regression coverage.

Run history for this slice:
- #255 passed the broker-owned pipe DACL and trusted SCM-process handshake.
- #256–#259 failed while adding the hostile child. The child helper called WaitNamedPipeW once; ERROR_FILE_NOT_FOUND is returned immediately if the broker has not yet created the pipe. The child therefore exited before the broker was ready. The fix was to retry ERROR_FILE_NOT_FOUND, ERROR_SEM_TIMEOUT, and ERROR_PIPE_BUSY within a bounded 30-second window, matching the existing service client behaviour.
- #260 passed the full Windows proof, including the hostile-child rejection, actual service acceptance, source-token validation/acquisition, AppContainer worker isolation, Job Object containment, and cleanup.

**Evidence boundary:** This is still a disposable CI broker and a test-only fixed handshake. It does not yet use the Rust broker protocol over the pipe, authorize a production Restore operation, transfer restore-resource handles, or prove installed-service/configuration integrity. The worker bridge's generic process launcher must not bypass the native broker's AppContainer and Job Object controls. The direct restricted LocalService CreateAppContainerToken call still returns Win32 error 5. Restore remains unavailable.

## 13. Rust native bridge boundary (#261–#262, 2026-12-23)

The new `tools/restore-native-bridge` crate provides a narrow C ABI around the existing `restore-broker-protocol` and `restore-worker-bridge` crates. It builds as a Windows static library and has a matching C header. Its responsibilities are limited to:

- Create and destroy per-connection protocol state after the native broker has authenticated its peer.
- Generate nonzero session correlation values; these values are not credentials and do not replace pipe authentication.
- Feed bounded broker-protocol frames through `SessionStream`, enforcing session and monotonic request-ID checks.
- Convert an accepted Ping into the existing Worker protocol request through `WorkerBridgeExchange`.
- Validate the Worker response against the outstanding exchange and encode the correlated broker response.
- Reject unsupported Status requests, malformed replies, replayed requests, and oversized inputs.

The bridge performs no pipe I/O, process creation, filesystem access, or Restore operation. It does not call the worker bridge's generic process launcher. The native C++ broker must retain control of AppContainer token construction, process creation, explicit handle inheritance, Job Object assignment before resume, and cleanup.

#261 passed four bridge tests, the release static-library build, and the existing Windows security proof. #262 passed after removing unused-import warnings, adding input-size guards and the public C header, and repeating the full proof. Its logs record exactly one hostile process-object rejection, successful authentication of the SCM-reported LocalService process, and the existing worker isolation, Job Object, and cleanup markers.

**Integration boundary:** The static library is built and tested but is not yet linked into the C++ broker or LocalService harness. The broker-owned named pipe still uses the fixed diagnostic handshake; no Rust protocol frame has crossed it. The next step is to link and call the bridge from the native code, then replace the fixed handshake with a versioned session exchange. Only after that should the worker request be sent to a real AppContainer worker through explicitly controlled standard-I/O handles.

The direct restricted LocalService AppContainer token creation call still returns Win32 error 5. The SYSTEM broker remains a disposable CI diagnostic service. Restore remains unavailable.

## 14. Native Rust bridge linked into the Windows broker (#263–#266, 2026-12-23)

The Rust native bridge static library is now linked into the disposable C++ SYSTEM broker. The broker includes the public C header and calls the Rust ABI only after the existing named-pipe peer authentication succeeds. It creates a fresh protocol session, verifies both correlation values are nonzero, and destroys the state. The native broker still owns all Windows process and security operations.

The linker sequence was evidence-driven:
- #263: Rust tests and static-library build passed; C++ link failed on Windows system imports from Rust's standard library.
- #264: explicit Kernel32, Ntdll, and Ws2_32 libraries removed most unresolved symbols, leaving the three address-wait synchronization imports.
- #265: adding Synchronization.lib resolved the remaining symbols. The native broker linked and the complete Windows security workflow passed.
- #266: added mandatory harness assertions for the SYSTEM broker's hostile process-object rejection and the Rust bridge ABI create/destroy markers. The full workflow passed.

The #266 log confirms exactly one hostile process-object rejection, successful authentication of the SCM-reported LocalService process, Rust bridge session creation with nonzero correlation values, and Rust bridge state destruction. The four Rust bridge unit tests and optimized Windows static-library build also passed.

**Current boundary:** This proves the native C++ broker can link and call the Rust ABI after authenticating its pipe peer. It does not prove Rust protocol framing over the pipe: the pipe still uses the fixed diagnostic handshake, and no broker-protocol request or worker-protocol response has crossed it. The next slice is to keep the authenticated pipe connection open, exchange the Rust session context and bounded protocol frames, and only then route the worker request through C++-controlled AppContainer process creation, explicit standard-I/O handle transfer, and Job Object containment. Do not use the Rust bridge's generic process launcher.

The investigation has taken approximately 5–6 days. The earlier documented checkpoint was 251 total focused probe runs; the probe has now reached 266 total runs. The 120+ failed Cross-platform runs before the focused probe was separated remain part of the history.

The direct restricted LocalService AppContainer token creation call still returns Win32 error 5. The SYSTEM broker remains disposable CI diagnostic infrastructure. Restore remains unavailable.


## 15. Authenticated Rust Ping transport (#267–#269, 2026-12-23)

#267 added the Rust client-side session bridge and tests for Ping creation, response correlation, fragmented responses, and rejection of mismatched request IDs. This was unit-level protocol evidence, not named-pipe transport.

#268 attempted the first authenticated pipe transport. The Rust tests and release static library built, but the service-probe executable failed to link because the Rust library's getrandom dependency referenced BCryptGenRandom and the service-probe link command omitted Bcrypt.lib. No Windows security proof ran in that attempt; the later token-matrix step correctly reported that the probe executable was missing.

#269 added Bcrypt.lib to the service-probe executable's link libraries. The complete workflow passed and recorded exactly one hostile process-object rejection plus this mandatory marker:

system-broker-rust-protocol-transport=accepted;operation=ping;frame-bytes=36;worker-request-bytes=230

The marker means a 36-byte Rust Ping frame crossed the authenticated named pipe, was accepted by the SYSTEM broker's Rust bridge, and produced a 230-byte bounded Worker-protocol request. The native broker still owns all Windows process creation and containment; the Rust bridge remains a protocol translator.

**Current boundary:** This is authenticated one-way request transport, not an end-to-end worker exchange. The newly generated Worker request has not yet been shown delivered to the actual AppContainer worker. No Worker response has been passed to midsunday_restore_bridge_complete_worker, returned as a correlated broker frame, or accepted by the Rust client over the named pipe. The existing worker-isolation/Job Object test remains independent of this request. The next implementation step is to inspect and reuse the existing native C++ worker launch and I/O path so the bounded Worker request is delivered without using Rust std::process, while preserving explicit handle inheritance, suspended creation, Job Object assignment before resume, and cleanup. Then add the correlated response path and mandatory end-to-end markers.

The focused probe has reached 269 total runs. The investigation has taken approximately 5–6 days; the 251-run checkpoint and 120+ failed Cross-platform attempts before probe separation remain recorded history. Direct restricted LocalService CreateAppContainerToken still fails with Win32 error 5. Restore remains unavailable.


## 16. Authenticated Ping-to-AppContainer Worker round trip (#270–#308, 2026-12-23)

The authenticated broker-owned pipe now carries a complete harmless Ping exchange through the Rust protocol bridge and the native C++-controlled AppContainer Worker path. The broker accepts the bounded Ping only after authenticating the connected process against the SCM-reported restricted LocalService service process. It creates a fresh Rust protocol session, validates the broker frame, translates it into the bounded Worker request, and launches the Worker through the existing SYSTEM broker token-construction and native process-control path. The Worker receives only its explicit standard-I/O handles and remains contained by its kill-on-close Job Object. The broker validates the Worker response, constructs the correlated broker response, writes it to the authenticated pipe, and requires the client acknowledgement.

The evidence-driven implementation included several intermediate corrections: #286 proved the native LowBox diagnostic route and child containment; #299 corrected Job Object lifetime accounting and completed the diagnostic Worker exchange; #301–#302 investigated nondeterministic process-drain and response-lifecycle checks; #303–#305 corrected response diagnostics and a C++ ABI constness mismatch; #306 passed the broker Worker exchange and cleanup. #307 then failed because the diagnostic-only native LowBox test and the production broker Worker used the same report prefix, causing an exact-one assertion to count both records. #308 renamed the diagnostic-only marker and passed the strict production-token assertion.

The #308 log records the exact production token route: CreateAppContainerToken called by LocalSystem with the restricted LocalService source token and SECURITY_CAPABILITIES, returning a primary AppContainer token. It also records successful Worker stdio exchange (exit code 0), validated broker response, pipe response sent, client acknowledgement accepted, and Worker cleanup with zero active Job Object processes. Rust bridge tests and the native Windows security proof passed.

**Evidence boundary:** This is a complete harmless Ping round trip in a disposable CI broker/service harness. It is not an installed production broker and does not authorize backup or restore operations. The direct CreateAppContainerToken call made while impersonating restricted LocalService still returns Win32 error 5; the successful route is the SYSTEM broker using the same restricted LocalService source token. The next validation slice is adversarial transport testing over the actual authenticated pipe: malformed and oversized frames, wrong session/nonce, replay/duplicate requests, unsupported operations, disconnects, and bounded timeout/cancellation. Each rejected request must fail closed and prove that no Worker was launched and no response was fabricated. Production broker installation, service-object and executable/configuration protection, request authorization, safe resource-handle grants, transaction safety, crash recovery, and physical Windows 10/11 validation remain open. Restore remains unavailable.

## 17. Authenticated SYSTEM broker protocol negative cases and valid-request sequencing (#309–#315, 2026-12-23)

The disposable CI SYSTEM broker's actual authenticated named pipe now exercises three protocol-negative cases before completing a legitimate Ping:

- A valid-shaped Ping frame with the wrong nonce is rejected.
- A valid-shaped Ping frame with an unsupported protocol version is rejected.
- A valid-shaped frame with an unsupported operation is rejected.

For each case, the broker records rejection with zero Worker launches and zero response bytes. The broker then accepts the legitimate SCM-authenticated LocalService connection, creates a primary AppContainer token as LocalSystem from the exact restricted LocalService source token, runs the Worker through explicit standard-I/O handles, validates the Worker response, sends the correlated pipe response, receives the client's validation acknowledgement, and confirms Job Object cleanup with zero active processes.

The sequence required five broker connection attempts: one hostile-process rejection, three protocol-negative rejections, and the final legitimate connection. #314 correctly rejected all three invalid protocol frames but exposed that the four-attempt harness loop stopped listening before the legitimate request. #315 changes only that disposable harness loop bound from four to five. It does not alter token privileges, restricting SIDs, service configuration, pipe DACLs, or production permissions. The Rust native bridge tests passed 7/7 and the release build and Worker protocol checks succeeded.

**Evidence boundary:** This verifies sequencing and rejection behaviour for these three cases in a disposable CI broker. It does not prove handling of malformed/oversized frames, replay/duplicate requests over the actual pipe, disconnects, or all timeout/cancellation paths. The simulated token matrix is not a security proof. The SYSTEM broker is not an installed production broker. Direct CreateAppContainerToken while impersonating restricted LocalService still fails with Win32 error 5. No backup/restore operation is authorized; Restore remains unavailable.

**Next proof slice:** Add malformed and oversized frame cases, replay/duplicate request cases, and disconnect/timeout/cancellation cases to the actual authenticated pipe harness. For every rejection, require zero Worker launches, zero response bytes, bounded connection cleanup, and a later legitimate request where the test is intended to continue. Keep the existing source-token and AppContainer restrictions unchanged.


## 18. Suspended-child cleanup across Job assignment (#399–#404, 2026-12-28)

The disposable SYSTEM broker now has mandatory exception-unwinding checks for two suspended-child lifecycle points. #399 verifies cleanup when an AppContainer child is created but has not yet been assigned to a Job Object. #403 adds the later point: the child is assigned to the Job Object and membership is verified, but the child has not yet been resumed. #404 adds the exact mandatory assertion and proves the ChildProcess wrapper terminates the child while the Job handle remains open; this distinguishes process-wrapper cleanup from KILL_ON_JOB_CLOSE. The tests use an independent witness handle, require the process-aborted exit, and require the execution marker to remain absent.

#400 and #401 exposed and then corrected an unrelated oversized-frame test synchronization issue; #402 passed with all seven authenticated-pipe protocol-negative cases. #403 and #404 also passed the native Rust bridge tests and Worker protocol suite.

**Evidence boundary:** These are controlled exception-unwinding tests in disposable CI. They do not prove cleanup after abrupt broker termination, power loss, filesystem failure, or production deployment. The SYSTEM broker is not installed production infrastructure. Direct restricted-LocalService CreateAppContainerToken still fails with Win32 error 5; Restore remains unavailable. No production permissions, ACLs, token privileges, or restricting SIDs were relaxed.

**Next proof slice:** Exercise the same ChildProcess-owned cleanup after the child has been resumed and is demonstrably running, while keeping the Job handle open during unwinding. Require independent proof of termination, expected exit classification, and no post-failure completion marker. Preserve the existing suspended-before/after-Job cases and all protocol-negative assertions.


## 19. Running-child cleanup and abrupt-owner-exit boundary (#405–#408, 2026-12-28)

The lifecycle test now covers a child that has actually resumed and is demonstrably running. #406 passed the runtime proof after #405 exposed invalid C++ quoting; #407 made the running-child report a mandatory exact assertion; #408 moved marker cleanup protection ahead of launch. The passing case verifies Job membership, successful resume, readiness-marker creation, and that the child remains active at exception injection. ChildProcess cleanup terminates the process while the Job handle remains open; an independent witness observes ERROR_PROCESS_ABORTED, and the marker is removed. The seven authenticated-pipe protocol-negative cases and SYSTEM broker proof also passed in #406–#408.

**Evidence boundary:** This is controlled exception unwinding while the broker process remains alive. It does not prove behavior when the broker process itself is forcibly terminated or crashes. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; the SYSTEM broker is disposable CI infrastructure, and Restore remains unavailable. No production permissions, ACLs, token privileges, or restricting SIDs were relaxed.

**Next proof slice:** Isolate Job Object ownership in a disposable helper process. Have that helper create a child, assign it to a Job Object configured with KILL_ON_JOB_CLOSE, signal readiness, and remain alive. The test controller should verify the child is running, forcibly terminate only the helper, and then require the child to exit because the helper's last Job handle closed. Use non-inheritable Job handles, no shared or duplicated Job handle in the controller, an independent child-process witness, bounded waits, and cleanup guards. This proves the kernel Job-close safety net for abrupt owner termination; it must not be described as proof of production broker crash recovery or AppContainer token creation.


## 20. Job Object owner abrupt termination (#409, 2026-12-28)

A disposable helper-process test now exercises the Windows kernel Job Object fallback when the process that owns the Job terminates unexpectedly. The helper creates a Job Object configured with KILL_ON_JOB_CLOSE, launches a child suspended, assigns and verifies membership, resumes the child, and publishes readiness. The controller opens an independent process witness, confirms the child is running, and forcibly terminates only the helper. The Job handle is non-inheritable and is not duplicated to the controller or child. Closing the helper's final Job handle terminates the child; the witness confirms process exit (observed exit code 0).

**Evidence boundary:** #409 proves the kernel Job-close behavior in a disposable same-user helper fixture. It does not yet prove the production SYSTEM broker's actual AppContainer Worker ownership, job configuration, or production crash recovery. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; Restore remains unavailable. No production permissions, ACLs, token privileges, or restricting SIDs were relaxed.

**Next proof slice:** Add an unrelated decoy process that is deliberately not assigned to the helper's Job. When the helper is forcibly terminated, require the Job member to exit while the decoy remains active. Then explicitly terminate and reap the decoy. This verifies that KILL_ON_JOB_CLOSE is limited to the intended Job members and does not terminate an unrelated process.

## 21. Job Object owner termination isolation (#410–#411, 2026-12-28)

#410 extended the disposable helper test with an unassigned decoy process. The Job member was terminated when the helper was forcibly stopped, while the unrelated decoy correctly remained running. The run then failed during explicit decoy cleanup because the controller's OpenProcess witness handle did not include PROCESS_TERMINATE; TerminateProcess returned Win32 error 5. This was a controller-rights defect after the isolation behavior had already been observed.

#411 added PROCESS_TERMINATE to both controller witness handles while retaining the synchronization and query rights required by the test. The complete focused Windows job passed. Its mandatory report confirms helper termination, Job-handle non-inheritance/non-duplication, assigned-child termination, unassigned-decoy survival, and explicit decoy reaping.

**Evidence boundary:** This validates Job Object member isolation in a disposable same-user helper fixture. It does not prove abrupt termination of the actual SYSTEM broker while its AppContainer Worker is running, installed production broker ownership, or production crash recovery. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; Restore remains unavailable. No production permissions, ACLs, token privileges, or restricting SIDs were relaxed.

**Next proof slice:** Exercise abrupt termination at the actual disposable SYSTEM broker/Worker boundary. The controller must observe a live AppContainer Worker before terminating only the broker owner, then independently verify that the broker's real Job handle closure terminates that Worker. Keep staging cleanup bounded and independently verified, and preserve the authenticated-pipe negative assertions. Do not infer production crash recovery from the CI harness.

## 22. Disposable SYSTEM broker owner-crash containment (#412–#421, 2026-12-28)

The probe now tests abrupt termination of the actual disposable LocalSystem SCM broker process while its broker-owned AppContainer child is live. The broker creates the Job Object with JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE, verifies membership, and keeps its Job handle open. The child is launched with handle inheritance disabled. The broker reports its own PID and the child PID only after the child has published its private staging marker and is confirmed alive. The controller matches the broker PID to QueryServiceStatusEx, independently opens both process objects, verifies their executable image paths, verifies the child token is an AppContainer token, and confirms both processes are still active. It then terminates only the SCM-identified broker process. The controller holds no Job handle and does not duplicate one. SCM must report the broker stopped, and the independently opened child process must become signaled within the bounded wait.

The successful #420 record was:

system-broker-worker-owner-crash-ready=broker-pid=6436;worker-pid=3632;worker-active=1;appcontainer-token-verified=1;job-contained=1;job-active-processes=2;job-total-processes=2;job-kill-on-close=1

The controller then reported:

system-broker-worker-job-close=broker-terminated=1;broker-pid=6436;worker-pid=3632;worker-was-live-before=1;worker-terminated-on-broker-job-close=1;worker-exit=0;controller-held-no-job-handle=1;verified

Runs #412–#416 exposed an incorrect exact-one process-count assumption. #417 exposed a controller write to the protected report file and inadequate cleanup after an early test failure. #418–#419 reached the actual broker termination and observed the child exit, but failed the overall run because the mandatory assertion still expected the old normal-Job-close report. #420 corrected the assertion and passed the complete workflow. #421 passed after removing obsolete report-scan entries for controller-only diagnostics. [#420](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52275329932) · [#421](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52275875687)

Evidence boundary: the child used for this owner-crash test is the broker-launched AppContainer fixture executable (appcontainer-fixture.exe). It does not itself prove termination of the Rust Worker. That follow-up proof is now implemented in section 23. This fixture test remains disposable CI evidence, not production broker crash-recovery or installed-service proof.

Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5. Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs were relaxed.

## 23. Actual Rust Restore Worker owner-crash containment (#422–#427, 2026-12-28)

The test-built Rust Worker now has a test-fixtures-only hold mode. After processing a valid bounded request and flushing the response, it writes a readiness marker inside the AppContainer-private staging directory and remains alive. The mode is enabled only in the Windows security workflow's test-fixtures build; the normal production Worker build does not accept this argument. The workflow path filter also includes the Worker protocol crate so changes to this test path trigger the security probe.

RunAppContainerWorker launches the actual staged Rust Restore Worker with the hold-mode argument, sends the normal valid request, closes stdin, and waits for the post-flush marker. It reads and validates the bounded response, verifies the Worker remains alive and in its broker-owned Job Object, deletes and verifies removal of the readiness marker, then transfers the process and Job handles to the broker's lifetime owner. The separate AppContainer fixture used for resource-isolation canaries is closed normally before the final owner-crash boundary.

The final readiness record from #427 was:

system-broker-rust-worker-owner-crash-ready=broker-pid=8488;worker-pid=8800;worker-active=1;appcontainer-token-verified=1;job-contained=1;job-active-processes=2;job-total-processes=2;job-kill-on-close=1;rust-worker-image=1;explicit-stdio-handle-list=3;broker-owns-final-job-handle=1

The controller matched the broker PID to SCM, independently opened the broker and Rust Worker processes, verified both executable image paths and the Worker's AppContainer token, and confirmed both were live. It then terminated only the disposable SYSTEM broker. It did not hold or duplicate a Job handle. The Worker process became signaled after the broker's final Job handle closed:

system-broker-rust-worker-job-close=broker-terminated=1;broker-pid=8488;worker-pid=8800;worker-was-live-before=1;worker-terminated-on-broker-job-close=1;worker-exit=0;controller-held-no-job-handle=1;verified

The Worker handled a 227-byte request and produced a 224-byte response before entering hold mode. All seven protocol-negative cases and all three handshake-negative cases passed.

Run history: #422 failed because the initial test argument parser used a Unix-only import on Windows. #423 fixed the parser and passed. #424 applied hold mode to diagnostic Worker launches too; #425 restricted hold mode to the target Worker and passed. #426 had a transient missing malformed-handshake record in the report and failed the mandatory assertion; #427 reran and passed with all three handshake records present. Cross-platform #1408 failed on the temporary Unix-only import; #1409 passed Windows, macOS, Linux, and the Gitleaks history scan. [#423](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52276595508) · [#425](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52277772322) · [#427](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52278333981) · [#1409](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52276595422)

Evidence boundary: this proves the disposable CI SYSTEM broker's actual Rust Restore Worker process is terminated when the broker's final Job handle closes. It does not prove the installed production broker, production service crash recovery, or physical Windows 10/11 behavior. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5. Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs were relaxed.


## 24. Authenticated pipe stale-session replay rejection (#428, 2026-12-28)

The disposable SYSTEM broker pipe test now preserves a valid 36-byte Rust Ping frame created under an earlier authenticated session. The client closes that source session before sending the frame, authenticates a fresh session, and replays the old frame. The broker requires the replay's session identifier and nonce to differ from the current authenticated values, records one stale-session rejection, closes the connection, and verifies zero Worker launches and zero response bytes. The test then opens another fresh session and completes the normal Ping/Worker exchange, including response validation and acknowledgement.

#428 passed with all eight pipe protocol-negative cases and all three handshake-negative cases. [Run #428](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52293884095)

Evidence boundary: this validates stale-session replay rejection in the disposable CI transport. It does not establish installed production broker readiness or production recovery. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs were relaxed.


## 25. Repeated authenticated pipe frame-timeout recovery (#429–#430, 2026-12-28)

An authenticated LocalService peer may complete the broker handshake but send no protocol frame. The broker now treats expiration of its bounded five-second frame deadline as a per-connection rejection: it records the timeout, disconnects that pipe, and continues its authenticated connection loop rather than terminating the disposable broker.

#429 tested one such timeout. #430 repeated the case with a second independently authenticated connection. The broker required exactly two timeout records, each specifying rejection with zero Worker launches and zero response bytes. The service probe verified that both timed-out connections closed without receiving response data. The test then continued through stale-session replay rejection and a fresh legitimate Ping/Worker exchange.

Both runs passed. [Run #429](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52304359160) · [Run #430](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52305376244)

Evidence boundary: this is repeated timeout-recovery evidence for the disposable CI broker only. It does not establish installed production broker readiness, production crash recovery, or physical Windows 10/11 behavior. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs were relaxed.
