# Windows Restore service and protected-staging probe (test-only)

Windows-only native Stage A/B proof plus the named-pipe authorization and AppContainer launch differential. The Visual Studio x64 CI job builds this executable and registers a disposable service. The AppContainer profile is provisioned under LocalService; a separate short-lived LocalSystem phase saves the original Session 0 station DACL and installs a narrowly scoped five-ACE allow-list before the restricted LocalService launch. Runs #1277–#1279 passed compilation, Rust tests, Linux, macOS, and the repository secret scan, but Windows stopped because the station DACL was reported as unprotected. #1280 removed that unsupported protection-bit requirement and enforced the exact five-ACE allow-list, but Windows then rejected one ACE as an unexpected SID. The next probe reports the actual SID, ACE index, and mask so the allow-list can be corrected from observed data. The service-SID ACE includes WINSTA_CREATEDESKTOP (0x0008). This diagnostic change is pending CI verification.
Windows-only native Stage A/B proof plus the named-pipe authorization and AppContainer launch differential. The Visual Studio x64 CI job builds this executable and registers a disposable service. The AppContainer profile is provisioned under LocalService; a separate short-lived LocalSystem phase saves the original Session 0 station DACL and installs a narrowly scoped five-ACE allow-list before the restricted LocalService launch. Runs #1277–#1279 passed compilation, Rust tests, Linux, macOS, and the repository secret scan, but Windows stopped because the station DACL was reported as unprotected. Microsoft documents SetUserObjectSecurity as applying the DACL component; its documented component list does not include the protected-DACL control bit, and the hosted runner confirms that bit is not preserved for this user object. The probe therefore no longer claims station-DACL protection: it reads back and requires the exact five ACEs, exact masks, zero ACE flags, no duplicates, and no unexpected SIDs. The service-SID ACE includes WINSTA_CREATEDESKTOP (0x0008). This correction is pending CI verification.

The harness creates two uniquely named disposable local **standard-user** accounts. Both are verified as distinct user SIDs, their LogonUserW token user SID must match the SID resolved for that exact account, and each token must be a member of BUILTIN Users but not BUILTIN Administrators. The no-CRT control executable must start under each account before the pipe test. The accounts are removed during cleanup.

The disposable SCM service object has a protected DACL granting full control only to LocalSystem and BUILTIN Administrators. The harness reads it back and requires exactly those two allow ACEs. A separate standard-user process must receive ERROR_ACCESS_DENIED when requesting service start, stop, configuration change, deletion, DACL change, or owner change rights. The service also creates a protected named pipe with an explicit DACL granting access only to LocalSystem, its exact restricted per-service SID, and the intended test-client SID. The harness verifies the effective DACL is protected and contains no unexpected allow ACE. Before the intended client connects, the unrelated standard-user account attempts to open the pipe and must receive exactly ERROR_ACCESS_DENIED. After the unrelated-account denial, the intended account runs two negative protocol cases: it sends only an 8-byte prefix and disconnects, then sends a complete 36-byte frame with an invalid magic value. The service reads the first available message rather than waiting for a full frame. Both negative-test clients explicitly call FlushFileBuffers before disconnecting. These delivery barriers ensure the service consumes the 8-byte short frame and the complete malformed 36-byte frame before either client closes, avoiding loss of unread buffered data during disconnect. The server rejects each message, returns to listening, and then accepts a valid fixed 36-byte version-1 ping from the intended account, passing impersonated-token SID validation, and returning PONG.

For each accepted connection, the service also captures the OS-reported client process ID and named-pipe session ID. After impersonation, it compares the pipe session ID with TokenSessionId from the impersonated client token, records the process/session pair, and the harness requires the intended and same-SID clients to have distinct process IDs. This binds the impersonation check to the connected logon session and makes the separate process visible; the PID is not used as an authorization credential.

The unrelated-account test proves the tested second local standard-user SID is denied by this pipe DACL on the hosted Windows runner. It does not prove denial for every possible account/token configuration. For the same-SID test, the elevated disposable harness creates the intended client suspended, duplicates a handle to that exact process object into the LocalService service process, and publishes the remote handle value through the test report file. The service checks the pipe-reported PID/session against the impersonated token, opens the pipe-reported process, and uses CompareObjectHandles to accept only the pre-registered process object. A hostile child with the same user SID and logon SID is rejected because its process object differs. This proves the process-object comparison, but the report-file registration and elevated harness are test-only bootstrap; they are not production peer authentication. A user-SID ACE, PID, or logon-session ID alone is not executable authentication.

The LocalService account SID owns the ProgramData parent and staging root. Both directories grant full control to LocalService, the exact service SID, and SYSTEM; the parent additionally permits Authenticated Users read/traverse access, while the staging root has no broad-principal allow ACE. The Stage A identity proof uses a restricted service SID. The Batch #1269–#1270 AppContainer launch attempts also used a restricted service SID but failed when Windows denied the service's attempt to change the Session 0 station DACL (Win32 error 5); adding WRITE_DAC to the replacement DACL did not fix the ordering problem. Batch #1271 prepares the station DACL in a separate LocalSystem phase before starting the restricted LocalService process, persists the exact original descriptor, and adds a LocalSystem recovery phase to the harness finalizer. The restricted service still verifies the exact service SID in both TokenGroups and TokenRestrictedSids, with World and write-restricted SIDs, and the AppContainer package SID on the station and private desktop. The station DACL is checked against the exact five-ACE allow-list; the user-object API does not preserve the protected-DACL control bit, so the probe does not claim inheritance protection.

This remains a disposable CI fixture, not a production Restore service, installer, or production authorization protocol. The protocol accepts only the fixed harmless ping proof; malformed and incomplete frames are rejected, and no arbitrary command, path, file operation, shell execution, or Restore request is exposed. Same-SID hostile-process resistance, Stage D tamper/cleanup proof, signed packaging, and production integration remain open. Restore remains unavailable.


## AppContainer launch differential and current evidence (#1267)

The AppContainer profile is provisioned by a separate LocalService bootstrap phase before the main service is switched to its launch-test configuration. The main launch differential uses `SERVICE_SID_TYPE_UNRESTRICTED`; it launches a no-CRT control and the marker fixture as AppContainer children from LocalService, verifies the package SID and zero capabilities, assigns the fixture to a kill-on-close Job Object before resume, and verifies worker staging access. The final #1267 Windows run passed, including abrupt-exit marker retention and cleanup of the abandoned staging tree. All four CI jobs passed in #1267.

This is not proof of AppContainer launch under `SERVICE_SID_TYPE_RESTRICTED`. It also does not authenticate a same-SID named-pipe peer: both intended and hostile same-SID processes receive PONG. The Session 0 window-station DACL is temporarily adjusted for the child launch and must be restored on every exit path; Batch #1268's capture/restore and reparse-point cleanup hardening passed all four CI jobs. Batch #1271 moves the initial DACL grant into a LocalSystem bootstrap and adds a fallback restoration service for failures before the restricted service's RAII guard runs. Restore remains unavailable.


The Stage D tamper slice additionally requests DELETE access directly on the existing marker file and staging directory handles. Both opens must fail with ERROR_ACCESS_DENIED for the same-user standard-user peer. This complements the existing DeleteFileW and MoveFileExW path-based denial checks; it does not claim protection from administrators, kernel-level access, or a hostile process with the service SID.


## Stage D — abrupt service-exit cleanup probe (Batch #661)

After the existing graceful-stop test succeeds, the harness restarts the same disposable service and waits for it to recreate its protected staging marker and named-pipe readiness. It then terminates the service process directly without sending SERVICE_CONTROL_STOP. The test requires the marker to remain present and its contents to remain intact, demonstrating that the graceful service cleanup path did not run. The parent harness then removes the abandoned staging root and parent and verifies that both paths are absent.

This validates only the disposable harness's bounded cleanup after an abruptly terminated test service on the hosted Windows runner. It is not production crash recovery, startup scavenging, journal recovery, or proof that a production Restore transaction can recover safely. The test service, SCM object, accounts, and remaining temporary files are still handled by the harness cleanup guard. Restore remains unavailable.


### Batch #662 — trusted harness access for crash-fixture verification

The protected staging fixture now grants full access to three explicit principals: the restricted service SID, SYSTEM, and the current CI harness user SID. The unrelated standard-user peer is not added. The directory verifier checks that the harness SID is present and continues to reject broad Everyone, Authenticated Users, and BUILTIN Users access on the protected staging root. This allows the harness to inspect the marker after abrupt service termination and remove the abandoned fixture without weakening the separate-peer denial test.


### Batch #663 — report service readiness while the pipe is listening

The disposable service now reports SERVICE_RUNNING immediately after creating and validating its named pipe, before it waits for a client connection. Previously, the service wrote the `pipe=ready` report but remained in SERVICE_START_PENDING until the entire client-session sequence completed. That made the crash-probe harness observe a ready pipe while SCM still reported a non-running service with no process ID. The crash-probe guard now includes the SCM state, service type, and PID in any failure diagnostic.

This corrects service lifecycle reporting in the test fixture. It does not relax service ACLs, pipe authorization, or production Restore boundaries.


### Batch #664 — synchronize the crash probe on confirmed SCM readiness

The #663 log showed a valid own-process PID while SCM still reported START_PENDING. The harness watched the `pipe=ready` report, which was written immediately before the service called SetServiceStatus(SERVICE_RUNNING); it could therefore query SCM in the gap between those operations. ReportStatus now returns the SetServiceStatus result, the service fails with the Win32 error if publishing SERVICE_RUNNING fails, and it writes a separate `scm=running` checkpoint only after the SCM update succeeds. The restart probe waits for that checkpoint before querying/terminating the service. This fixes the ordering race without weakening service security checks or treating a pipe-ready marker as proof of SCM readiness.


### Batch #665 — wait for SCM-confirmed RUNNING before crash termination

The #664 run confirmed that the service had successfully published its readiness checkpoint, but an immediate QueryServiceStatusEx in the crash-termination helper could still observe a transient SCM START_PENDING snapshot. The helper now polls SCM directly for up to ten seconds, exits early with service exit diagnostics if the service stops, and validates the own-process PID only after SCM reports SERVICE_RUNNING. This is bounded synchronization in the disposable CI probe; it does not change service permissions, pipe authorization, or production Restore availability.


### Batch #666 — close the crash marker before abandoned-tree cleanup

The #665 Windows run passed the earlier service-start and crash-recovery checks but failed when removing the abandoned staging tree. The probe had kept its `std::ifstream` for `service-marker.txt` open after validating the marker contents. Windows can reject deletion while that file handle remains open. The probe now explicitly closes the stream and verifies it is closed before removing the staging root. This changes test cleanup only; service permissions and production Restore behavior are unchanged.


### Batch #667 — demonstrate the same-SID named-pipe limitation

The harness now launches a second, distinct process using the exact same disposable standard-user account and SID as the intended pipe client. The first process sends the fixed valid ping and receives PONG. The second process independently sends the same fixed ping and also receives PONG. The service validates the impersonated client user SID, so both processes are indistinguishable at that identity layer.

This is an intentional negative security result: the user-SID pipe ACE and token-SID check authorize the account, not a particular executable. The test passes only when the second process's successful PONG is recorded as evidence of this limitation. It does not treat same-SID access as a security guarantee, add arbitrary operations, or expose production Restore. A stronger production boundary requires a separately protected broker/identity design; Restore remains unavailable.


## Batch #668 — two-session pipe handle lifecycle

The pipe server disconnects the first accepted client but retains its single-instance pipe handle so the second same-SID process can reconnect. It closes the handle after both expected sessions, with exception-path closure retained. This correction was verified by all four CI jobs in #668.

## Batch #669 — explicit disposable-resource teardown

On the successful test path, the harness now explicitly stops and deletes its disposable service, closes service and SCM handles, and verifies that SCM can no longer open the service. It deletes both disposable standard-user accounts and verifies that their names no longer resolve. It then removes and verifies the staging paths, peer fixture, all client progress files, service report, and report directory. The destructor remains a best-effort fallback for failures that occur before the explicit finalizer is reached.

This is test-harness cleanup verification only. It does not prove production Restore cleanup, cleanup after runner termination, or production crash recovery.


## Batch #670 — exhaustive failure-path probe cleanup

The harness now keeps the initial pipe-client progress file in its own tracked field, independently from the later peer progress file. The explicit finalizer attempts service stop/deletion, SCM verification, both account deletions, and every tracked path removal even if an earlier step fails; it reports all observed cleanup failures together. The main probe wrapper invokes this finalizer when setup or a test assertion throws, while the destructor remains a last-resort best-effort fallback.

This remains a hosted CI harness lifecycle improvement. It does not establish cleanup after runner termination or production Restore recovery.


### Batch #670 Windows follow-up

The intended named-pipe client now creates, receives, and reports progress through the dedicated `pipe_progress` path. The later same-user staging-access peer retains its separate `peer_progress` path, initialized immediately before that peer launches. This prevents the named-pipe client from receiving the still-empty staging-peer path and keeps both resources independently removable by the finalizer. CI verification is pending.


## Batch #672 — fault-injected cleanup aggregation

The native probe now exercises the same cleanup-step wrapper used by its real finalizer with injected standard and unknown exceptions separated by a successful operation. It asserts all operations execute and both labeled failures are retained. This validates orchestration and aggregation only; it does not inject failures into the actual Windows SCM, account, handle, or filesystem APIs, and it does not establish production Restore recovery.



## Batch #673 — fault-inject tracked-path cleanup

The real finalizer and the deterministic proof now share a tracked-path cleanup wrapper. The proof creates two isolated temporary directories, injects a failure in the first removal callback, and then performs and verifies a real filesystem removal for the later independent path. It asserts that the failed path remains tracked, the later path is cleared only after successful deletion, and the injected error is retained. The intentionally retained fixture is removed after the assertions, including a catch-path fallback for the temporary root.

This validates tracked-path orchestration and real subsequent filesystem cleanup in a disposable fixture. It does not force Windows to deny a real deletion, inject failures into SCM/account/handle APIs, or establish production Restore recovery.



## Batch #674 — fault-inject tracked-account cleanup

The disposable-account finalizer now uses a tracked-account cleanup wrapper that clears the stored account name only after its cleanup and verification callback succeeds. A deterministic test uses synthetic names only: it injects a cleanup failure for the first name, then completes a later synthetic cleanup and verifies the failed name remains tracked while the successful name is cleared. No local Windows accounts are created, deleted, or modified by this proof.

This validates account-cleanup orchestration and identity tracking, not the behavior of Windows NetUserDel/NetUserGetInfo under genuine operating-system failures. It does not establish production Restore recovery.


## Batch #675 — fault-inject tracked SCM-handle cleanup

The disposable-resource finalizer now uses a shared tracked-handle cleanup wrapper for its service and SCM manager handles. The wrapper clears a tracked handle only after the close callback succeeds; a failed close leaves the handle available to the fallback cleanup path and records the labeled error. A deterministic test uses two opaque synthetic handle sentinels, injects failure for the first, and verifies the later synthetic close callback runs and clears only its own handle. The sentinels are never passed to Windows APIs.

This validates handle-tracking orchestration and callback ordering only. It does not inject a genuine CloseServiceHandle operating-system failure or prove recovery from a Windows handle-close failure. The destructor remains a best-effort fallback, and production Restore remains unavailable.


## Batch #676 — tracked crash-probe process handle cleanup

The crash-probe process handle is now owned by the shared disposable-resource tracker. If process termination or waiting fails, the handle remains in the cleanup record and the outer failure-path finalizer attempts to close it. The normal close path uses the same tracked-handle wrapper as the SCM handles; a failed close leaves the value tracked and is reported so finalization can retry. A deterministic synthetic-handle test injects a close failure, verifies retention, and confirms a later independent close callback succeeds. Synthetic values are never passed to Windows APIs.

This validates ownership transfer, close bookkeeping, and fallback-finalizer wiring in the probe. It does not inject a genuine Windows CloseHandle failure or establish production Restore recovery.


## Token-information parsing boundary (Batch #705)

The disposable probe accepts SID-list token information only for TokenGroups and TokenRestrictedSids. It validates the returned TOKEN_GROUPS header and entry count against the actual buffer length, rejects invalid SID entries, and validates the TokenUser structure/SID before converting it to text. A native contract self-test confirms unsupported information classes are rejected and both supported list classes can be queried. These checks harden parsing of Windows API results in the test harness; they do not provide production Restore authorization or recovery.


## Token SID pointer bounds (Batch #706)

The token parser now verifies each SID pointer returned by GetTokenInformation is located wholly inside the API's returned byte buffer. It checks the minimum SID header is available before calling SID validation, then confirms the complete SID length fits before converting it to text. This protects the disposable harness against malformed or inconsistent token-information layouts; it does not authenticate a process or establish production Restore authorization.


## Token-information returned-length validation (Batch #707)

After GetTokenInformation succeeds, the probe now validates the API-reported byte count against the allocated buffer capacity and trims the vector to the actual returned length. Zero-length and over-capacity results are rejected. The native contract self-test covers valid shorter/exact lengths and both invalid cases. This makes subsequent structure and SID bounds checks operate on the reported result length rather than unused allocation capacity; it remains test-harness hardening, not production Restore authorization or recovery.


## SID declared-length validation (Batch #708)

Before calling IsValidSid or GetLengthSid, the parser now reads the SID header only after proving the header itself lies inside the returned token buffer. It calculates the complete declared SID length from SubAuthorityCount and verifies that all declared subauthorities fit inside the buffer. The Windows SID APIs are called only after this structural extent check, and GetLengthSid must agree with the calculated length. The native contract self-test uses synthetic byte buffers to verify exact-length acceptance and rejection of truncated or external SID pointers without passing synthetic pointers to Windows APIs. This remains disposable test-harness hardening, not production Restore authorization or recovery.


## Batch #709 — validate token SID-list parser boundaries

The token SID-list parser is now separated from the live token query so its structure checks can be exercised with bounded synthetic buffers. The native contract test covers a valid SID entry and a valid empty list, plus truncated group headers, missing group entries, excessive GroupCount values, external SID pointers, and SIDs whose declared subauthority data extends beyond the buffer. Malformed synthetic pointers are rejected by the parser before SID conversion APIs are called.

This remains test-harness parser validation. It does not authenticate an executable, establish production Restore authorization, or prove production recovery behavior.


### Batch #709 Windows follow-up — remove duplicate test constant

The Windows compiler caught a duplicate local declaration of the SID header-size constant in the expanded contract self-test. The test now reuses the constant declared at the start of the function; no parser behavior or validation coverage changes.


## Token SID alignment and semantic validation (Batch #711)

Before reading a SID header, the parser now requires the SID address to be DWORD-aligned as well as fully contained in the returned token buffer. The native contract self-test also exercises misaligned SID pointers, an invalid SID revision, and a subauthority count above the Windows SID limit. Each malformed case must be rejected before SID text conversion. These checks harden the disposable Windows probe only; they do not establish production Restore authorization or executable authentication.


## Token SID metadata separation (Batch #712)

SID pointers must now refer to bytes after the enclosing token structure metadata, not merely somewhere inside the returned buffer. TokenUser SIDs must begin after the TOKEN_USER structure, and TokenGroups/TokenRestrictedSids entries must begin after the complete declared SID_AND_ATTRIBUTES array. The parser also rejects unsupported SID revisions and subauthority counts above the Windows maximum before calling Windows SID inspection APIs. Native contract tests cover pointers into the TokenUser structure, TOKEN_GROUPS header, and group-entry array. This remains disposable probe hardening, not production Restore authorization.


## Token SID payload overlap validation (Batch #713)

The token SID-list parser now validates every SID extent before converting any entry to text, then rejects overlapping byte ranges between distinct SID entries. Equal SID values remain valid when each entry has its own non-overlapping copy of the SID bytes. Native synthetic-buffer tests cover both cases, alongside the existing metadata, alignment, revision, and declared-length checks. This remains disposable Windows probe hardening; it does not establish production Restore authorization or recovery.


## Service SID lookup returned-length validation (Batch #714)

The service-account SID lookup now preserves the sizing-call error, passes explicit capacities matching the allocated SID and domain buffers, and validates the API-reported output lengths before using either result. The returned SID buffer is trimmed to its reported length and checked for a structurally valid, fully contained Windows SID before conversion to text. The shared returned-buffer-length contract tests cover zero, exact, shorter, and oversized lengths. This remains disposable probe hardening and does not establish production Restore authorization.


## Disposable peer SID and path buffer validation (Batch #717)

The second LookupAccountNameW path used to resolve the disposable standard-user peer now preserves the sizing-call error, passes capacities matching the allocated SID/domain buffers, validates both returned lengths, and validates the returned SID structure before conversion. The service harness also obtains its temporary directory and ProgramData path with dynamically sized buffers instead of assuming MAX_PATH is sufficient; API-reported required lengths are handled with bounded growth and explicit error reporting. These changes remain test-harness hardening and do not establish production Restore authorization or executable authentication.


## Executable path and SCM query buffer contracts (Batch #719)

The harness now resolves its own executable path with a dynamically growing buffer instead of rejecting paths at MAX_PATH. Growth is checked for zero and DWORD overflow, and the native contract self-test exercises both valid growth and invalid-capacity rejection. The service SID configuration query also captures the sizing-call result and Win32 error immediately, checks the required structure size before allocation/use, and passes the actual allocated capacity to the second call.

These checks improve the disposable Windows test harness only. They do not establish production Restore authorization, executable authentication, or recovery behavior.


## Exact ACL allow-list verification (Batch #720)

The disposable probe now validates the SID header and declared byte extent inside each simple allow ACE before comparing its principal. The named-pipe DACL must contain exactly three non-inheriting allow ACEs: SYSTEM and the restricted service SID with full access, and the intended peer SID with read/write access only. Deny ACEs, duplicate principals, unexpected principals, and unsupported ACE types fail the check.

Staging-directory verification now requires exact service, harness, and SYSTEM full-access ACEs with the expected object/container inheritance flags. The parent directory may additionally contain only the explicitly configured Authenticated Users traverse ACE; the staging root may not. Unexpected or duplicate ACEs and mismatched masks fail closed.

This is stronger evidence about the disposable test fixture's ACLs only. It does not authenticate a particular client executable or establish production Restore authorization or recovery behavior.


## Named-pipe access-mask mapping correction (Batch #721)

Windows maps generic access rights to the file-object-specific access mask when applying a named-pipe security descriptor. The verifier therefore checks the mapped masks: `FILE_ALL_ACCESS` for SYSTEM and the service SID, and `FILE_GENERIC_READ | FILE_GENERIC_WRITE` for the peer. It still requires exactly the three intended non-inheriting allow ACEs and rejects every unexpected, duplicate, deny, or unsupported ACE.


## Service-object DACL exactness (Batch #722)

The disposable SCM service object's read-back DACL is now validated with the same bounded simple-allow-ACE SID parser used for the pipe and staging-directory checks. Each ACE must have no inheritance flags, a structurally valid SID that exactly fills its ACE payload, and an exact `SERVICE_ALL_ACCESS` mask. The protected DACL must contain exactly one SYSTEM ACE and one BUILTIN Administrators ACE; duplicate, extra, deny, unsupported, malformed, oversized, or undersized ACEs fail closed.

This strengthens verification of the disposable Windows test service only. It does not implement production Restore, authenticate a specific executable, or change the documented same-SID limitation.


## Defensive ACL diagnostics (Batch #723)

The staging-directory ACL diagnostic no longer converts or dereferences SIDs embedded in allow/deny ACEs while formatting an error report. It reports ACE type, flags, size, and—only when the ACE header is large enough—the access mask. Failed `GetAce` calls are recorded rather than silently omitted, and a missing or invalid owner SID is reported explicitly.

This prevents malformed ACE payloads from making diagnostic reporting perform a second unsafe SID parse. The authoritative staging-directory verifier remains responsible for strict ACE/SID validation. This is disposable CI probe hardening only; production Restore remains unavailable.


## ACL-bounded allow-ACE parsing and synthetic contracts (Batch #724)

The simple allow-ACE SID parser now receives its containing ACL and proves that the ACE header and the complete declared ACE size fit inside the ACL extent before reading the access mask or SID payload. This closes the gap where a hostile ACE could claim a size larger than the remaining ACL bytes. All three disposable DACL verifiers use the bounded parser.

A native synthetic-ACL self-test covers a valid allow ACE and rejection of deny ACEs, truncated SID headers, padded SID payloads, invalid SID revisions, excessive subauthority counts, and ACE sizes that overrun the containing ACL. The tests use in-memory fixtures only and do not alter Windows security descriptors. This remains disposable probe hardening, not production Restore authorization or recovery.


## Synthetic ACE test compile correction (Batch #725)

The synthetic allow-ACE test now views the ACE's SidStart storage through a SID* before mutating its revision and subauthority-count fields. SidStart itself is a DWORD field in the Windows SDK structure, not a nested SID object. This is a test-fixture compile correction only; the bounded ACL parser behavior is unchanged.


## Service-object ACL argument correction (Batch #726)

The service-object DACL verifier now passes its queried `actual_dacl` pointer to the shared ACL-bounded ACE parser. The prior argument name referred to no variable in that function and caused MSVC C2065. The named-pipe and staging-directory verifier calls already use their local `dacl` variables. No authorization rules changed.


## ACL entry-boundary and sequence validation (Batch #727)

The ACL-bounded ACE parser now validates the ACL revision and walks the complete declared ACE sequence before accepting a supplied ACE pointer. Every entry must have a complete header, a DWORD-aligned size, and an extent contained by the ACL. The pointer must identify an actual entry boundary—not an aligned address inside an ACE payload or unused ACL storage—and the declared AceCount must fit the available bytes.

The native synthetic-ACL contract test now covers both supported ACL revisions, unsupported revisions, zero/excessive AceCount values, malformed trailing entries, misaligned ACE sizes, pointers into an ACE payload, and pointers into unused ACL space, in addition to the existing SID and ACL-overrun cases. This remains disposable Windows probe hardening; it does not implement production Restore or resolve the documented same-SID executable-authentication limitation.


## Safe diagnostic ACL enumeration (Batch #728)

Directory ACL diagnostics now validate the complete declared ACE sequence once and enumerate only bounded ACE headers from that validated sequence. Malformed ACL metadata or truncated/misaligned ACE entries produce a concise `dacl=<malformed>` diagnostic rather than attempting further ACE reads. The diagnostic continues to avoid dereferencing ACE SIDs. This is diagnostic hardening for the disposable probe, not production Restore behavior.


## Single-pass ACL verifier snapshots (Batch #729)

The named-pipe, SCM service-object, and staging-directory DACL verifiers now validate each complete ACE sequence once and iterate the resulting bounded header snapshot. Per-ACE SID validation consumes the already-established remaining ACL extent rather than rescanning the full sequence. The strict principal allow-lists, exact access masks, inheritance checks, protected-DACL requirements, and malformed-ACE fail-closed behavior remain unchanged. Diagnostic enumeration continues to use the same bounded snapshot approach.

This is disposable Windows probe hardening and does not implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


## ACL snapshot allocation bounds (Batch #730)

The reusable ACL sequence validator now checks whether the declared ACE count can physically fit in the ACL's remaining storage using the minimum ACE-header size before reserving its snapshot vector. Synthetic native tests verify that a valid snapshot preserves the declared entry and that an impossible count is rejected before allocation. Existing per-entry bounds, alignment, revision, SID validation, and fail-closed verifier policies remain unchanged.

This is disposable Windows probe hardening, not production Restore implementation or executable identity authentication.


## Multi-entry ACL snapshot contract tests (Batch #731)

A dedicated native contract test now exercises the reusable ACL sequence snapshot with three structurally distinct ACE headers. It checks that the snapshot preserves every entry's identity and order, accepts a sequence ending exactly at the ACL boundary, and does not mistake unused ACL slack for a declared ACE. It also confirms that an empty ACL produces an empty structural snapshot while policy verifiers remain responsible for requiring their exact ACE allow-lists.

Negative cases cover a declared count that runs beyond the actual sequence, a mis-sized middle ACE, and a final ACE whose declared extent exceeds the remaining ACL bytes. These are in-memory parser tests only; production Restore remains unavailable and the documented same-SID process limitation is unchanged.


## Remaining ACE extent contract tests (Batch #732)

The multi-entry ACL snapshot test now also verifies the exact remaining byte extent reported for each declared ACE entry. With trailing ACL slack present, each result includes the bytes from that ACE through the ACL's declared end; when the same sequence is tested with its final ACE ending exactly at the ACL boundary, the reported extents shrink to the remaining declared ACE bytes with no slack.

This directly exercises the bound consumed by the simple allow-ACE SID parser and protects against off-by-one or wrong-entry extent calculations. The tests remain synthetic parser contracts only; production Restore is unavailable.


## ACL header metadata and physical-capacity contracts (Batch #733)

The ACL sequence validator now rejects nonzero reserved header fields and ACL sizes that are not DWORD-aligned before walking ACE entries. The native synthetic contract test exercises both reserved fields, a misaligned declared size, the exact maximum count of minimum-sized ACE headers that fit in the ACL, and a count one beyond that capacity.

These checks strengthen structural validation in the disposable Windows probe only. They do not change the authorization policy, implement production Restore, authenticate a particular client executable, or resolve the documented same-SID process limitation.



## ACL base-pointer alignment contract (Batch #734)

The reusable ACL sequence validator now checks that the ACL base address is DWORD-aligned before reading any typed ACL header fields. A synthetic test copies a valid ACL header to a deliberately misaligned address and confirms the validator rejects it at the pointer boundary. This complements the existing checks for aligned ACL sizes and ACE entries.

The test uses an in-memory byte buffer and does not pass the malformed pointer to Windows security APIs. This remains disposable probe hardening; production Restore and executable identity authentication remain unavailable.



## Null and truncated ACL header contracts (Batch #735)

The native ACL sequence contract test now verifies that a null ACL pointer is rejected and that a declared ACL extent smaller than the fixed ACL header is rejected, including zero bytes and a one-byte-short header. The undersized cases use an otherwise valid in-memory ACL fixture with zero declared ACE entries, isolating the fixed-header size check from ACE parsing.

These tests exercise the disposable probe's structural parser only; they do not change authorization policy or enable production Restore.


## Exact ACE flag and type contracts (Batch #736)

The named-pipe and SCM service-object verifiers now share an exact non-inheriting ACE-flag predicate, while the staging-directory verifier uses the same predicate with its required object/container inheritance flags. Synthetic native tests cover the two accepted flag sets and reject inheritance-only, no-propagate, already-inherited, audit, and mixed flag combinations.

The simple allow-ACE contract tests now also reject object, callback, audit, and mandatory-label ACE types, in addition to deny ACEs. The verifier continues to accept only the explicitly supported simple allow-ACE format and retains its existing principal and access-mask policy.

These tests harden the disposable Windows probe only; they do not implement production Restore, authenticate a particular client executable, or resolve the documented same-SID limitation.


## Simple allow-ACE SID boundary contracts (Batch #737)

The lower-level simple allow-ACE SID parser now explicitly rejects a null ACE-header pointer before reading its fields. Native synthetic contract tests call this parser directly to verify its null-pointer handling, acceptance when the supplied remaining extent exactly matches the ACE size, and rejection when that extent is shorter than the declared ACE.

Additional cases exercise SID subauthority-count metadata that does not match the bytes actually present in the ACE payload, including a zero count paired with a non-empty payload. These checks ensure malformed SID length claims fail before Windows SID validation helpers are called.

This is parser hardening for the disposable Windows probe only. Authorization principals and masks remain unchanged; production Restore and executable identity authentication remain unavailable.


## Windows #737 compiler follow-up

The direct null-header contract test explicitly selects the `PACE_HEADER` overload to avoid ambiguity with the ACL-based overload. The synthetic SID view and its valid subauthority count are declared before the malformed-count cases so all checks use the same initialized fixture. This is test-only compile correction; parser behavior and authorization policy are unchanged.


## Windows #738 compiler follow-up

The baseline SID subauthority count is captured once before all malformed-count cases and reused after each temporary mutation. The later excessive-count test no longer redeclares that local, avoiding an MSVC same-scope redefinition. This is a test-only correction; parser behavior and authorization policy are unchanged.


## Protected DACL security-descriptor control contract (Batch #740)

The disposable named-pipe, SCM service-object, and staging-directory verifiers now share one check for the security-descriptor control metadata. A DACL is accepted only when the descriptor reports the supported security-descriptor revision and both `SE_DACL_PRESENT` and `SE_DACL_PROTECTED` are set. Each verifier still separately requires a non-null ACL and validates its exact ACE allow-list, masks, SID payloads, and inheritance flags.

A native in-memory contract test covers a null descriptor, absent DACL, present but unprotected DACL, protected DACL, cleared protection flag, and unsupported descriptor revision. This is disposable Windows probe hardening only; it does not implement production Restore or resolve executable identity authentication and the documented same-SID limitation.


## Security-descriptor representation contract (Batch #741)

Security descriptors returned by the probe's Windows security-information queries are required to be self-relative. The shared DACL metadata validator therefore requires the supported descriptor revision together with `SE_SELF_RELATIVE`, `SE_DACL_PRESENT`, and `SE_DACL_PROTECTED`, before each verifier evaluates its existing exact ACE allow-list.

The native contract test rejects absolute descriptors and self-relative descriptors with an unprotected DACL, accepts a self-relative descriptor with a present protected DACL, and rejects an unsupported descriptor revision. Authorization principals, access masks, and inheritance policy are unchanged. This remains disposable Windows probe hardening; it does not implement production Restore or executable identity authentication.


## Windows compiler follow-up (Batch #743)

The unsupported-revision regression case now changes the first descriptor byte through a `BYTE*` view. This avoids relying on a relative-descriptor pointer typedef that is not available in the Windows SDK used by CI. The test still changes only the revision byte; descriptor validation and authorization policy are unchanged.

## Windows self-test fixture correction (Batch #744)

The unprotected self-relative descriptor test now clears `SE_DACL_PROTECTED` on the absolute source descriptor before calling `MakeSelfRelativeSD`. The API copies the source descriptor's control flags, so the previous fixture accidentally produced a protected relative descriptor while labeling it unprotected. The validator itself was correctly rejecting unprotected descriptors; the regression fixture was wrong.


## Required security-descriptor control-bit matrix (Batch #745)

The shared descriptor check now delegates to a small predicate that requires all three policy bits: `SE_DACL_PRESENT`, `SE_DACL_PROTECTED`, and `SE_SELF_RELATIVE`, together with the supported descriptor revision.

A native contract matrix exercises all eight combinations of those three bits and accepts only the complete combination. It also confirms that optional DACL metadata flags do not cause false rejection and that zero or unsupported descriptor revisions fail. The existing Windows API-backed fixtures continue to verify the actual self-relative descriptor representation and its protected/unprotected cases.

This is test coverage and refactoring for the disposable Windows probe only. It does not implement production Restore or change the documented same-SID executable-authentication limitation.


## Exhaustive ACE flag and type byte-domain contracts (Batch #747)

The ACE-flag self-test now checks every possible one-byte flag value against both accepted policies: exactly no inheritance flags for the named-pipe and service-object ACEs, and exactly object-plus-container inheritance for staging ACEs. All other values must be rejected.

The simple allow-ACE SID parser test likewise checks every possible ACE type byte. Only ACCESS_ALLOWED_ACE_TYPE is accepted, and the accepted path must return the expected validated SID; all other type values fail closed.

These are exhaustive synthetic contract tests for the disposable Windows probe. They do not broaden the ACL allow-list, change access masks or principals, implement production Restore, or resolve the documented same-SID executable-authentication limitation.


## Exhaustive ACE flag matrix assertion correction (Batch #748)

Corrected the matrix assertion so both accepted ACE flag policies are compared against their expected boolean result. The earlier expression for the staging-inheritance policy used the inverse comparison and would have rejected the valid value. This is a test assertion correction only; the ACE verifier is unchanged.


## Exhaustive ACL revision byte-domain contract (Batch #749)

The ACL sequence snapshot self-test now exercises every possible value of the one-byte ACL revision field using a structurally valid empty ACL. Exactly ACL_REVISION and ACL_REVISION_DS are accepted; all other values are rejected, including zero and unknown future values.

This is structural parser regression coverage for the disposable Windows probe. It does not alter ACL authorization policy, implement production Restore, or resolve the documented same-SID executable-authentication limitation.


## Exhaustive reserved ACL metadata contracts (Batch #750)

The ACL sequence snapshot self-test now exercises every possible value of both reserved ACL metadata fields using an otherwise structurally valid empty ACL. It checks all 256 values of the byte-sized Sbz1 field and all 65,536 values of the word-sized Sbz2 field. Exactly zero is accepted for each field; every nonzero value is rejected.

These are synthetic structural-parser regression tests for the disposable Windows probe. They do not change ACL authorization policy, implement production Restore, or resolve the documented same-SID executable-authentication limitation.


## Reserved ACL metadata test fixture correction (Batch #751)

Corrected the exhaustive reserved-field self-test setup to restore ACL_REVISION on the dedicated empty-ACL fixture after the revision-byte matrix. The earlier reset targeted a different ACL fixture, so the subsequent Sbz1 and Sbz2 checks were unintentionally running with an unsupported revision. The validator and authorization policy are unchanged.


## Exhaustive ACL and ACE size word-domain contracts (Batch #752)

The ACL sequence self-test now exercises every possible WORD value for both the declared ACL size and the declared ACE size. The ACL-size matrix uses a bounded zero-entry fixture and accepts only extents large enough for the fixed ACL header and aligned to DWORD boundaries. The ACE-size matrix uses a maximum-sized ACL fixture and accepts only extents that meet the minimum ACE-header size, are DWORD-aligned, and fit entirely within the remaining ACL storage.

These are synthetic structural-parser regression tests for the disposable Windows probe. They do not change authorization policy, implement production Restore, or resolve the documented same-SID executable-authentication limitation.


## Exhaustive ACL AceCount word-domain contract (Batch #754)

The ACL sequence self-test now exercises every possible WORD value for AceCount against a bounded fixture containing exactly eight complete, minimum-sized ACE headers. Counts from zero through eight are accepted; every larger count is rejected before the parser attempts to walk entries beyond the declared storage.

This is synthetic structural-parser regression coverage for the disposable Windows probe. It does not change authorization policy, implement production Restore, or resolve the documented same-SID executable-authentication limitation.


## Session 0 station DACL principal correction (Batch #1282)

Run #1281 reached the prepared station DACL validator and reported the explicit LocalService SID (S-1-5-19) at ACE 0. The descriptor SDDL already grants that principal access, but the validator incorrectly expected LocalSystem instead. Update the validator to require the actual LocalService ACE and the mapped mask observed from GetUserObjectSecurity (0x000F006E), while retaining the exact five-ACE count and rejecting every other unexpected principal. This is a test-only validation correction; pending all four CI checks.


## Station DACL validator compile correction (Batch #1283)

Run #1282 passed Linux, macOS, and the repository secret scan. Windows compiled the Rust tests but the native C++ service proof failed to compile because the final five-ACE assertion still referenced the removed `system_station_access` flag after the LocalService principal correction. Replace that stale reference with `local_service_station_access`. No runtime ACL policy changes; pending CI verification.
