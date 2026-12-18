# Windows Restore service and protected-staging probe (test-only)

**Verification status through #1280:** #1267 passed all four CI jobs and proved the LocalService AppContainer launch differential with an unrestricted service SID. #1268 passed all four jobs and added Session 0 station DACL restoration plus handle-based, reparse-point cleanup. #1269–#1276 failed on Windows during Session 0 station access and desktop setup. #1277–#1279 compiled and passed Rust tests, Linux, macOS, and the repository secret scan, but Windows stopped because the prepared station DACL was reported as unprotected. #1280 removed the unsupported protection-bit requirement and enforced the exact five-ACE allow-list; Windows then identified an unexpected SID in that DACL. The next probe reports the concrete SID, ACE index, and mask to ground the allow-list correction. The service-SID ACE includes `WINSTA_CREATEDESKTOP (0x0008)`. Pending CI verification. None of these test-only results enables Restore or authenticates same-SID IPC.
**Verification status through #1279:** #1267 passed all four CI jobs and proved the LocalService AppContainer launch differential with an unrestricted service SID. #1268 passed all four jobs and added Session 0 station DACL restoration plus handle-based, reparse-point cleanup. #1269–#1276 failed on Windows during Session 0 station access and desktop setup. #1277–#1279 compiled and passed Rust tests, Linux, macOS, and the repository secret scan, but Windows stopped because the prepared station DACL was reported as unprotected. Microsoft documents `SetUserObjectSecurity` as applying the DACL component; its documented component list does not include the protected-DACL control bit, and the hosted runner confirms that bit is not preserved for this user object. The correction removes the unsupported protection-bit claim and validates the exact five-ACE allow-list, masks, zero ACE flags, uniqueness, and absence of unexpected SIDs. The service-SID ACE includes `WINSTA_CREATEDESKTOP (0x0008)`. Pending CI verification. None of these test-only results enables Restore or authenticates same-SID IPC.

This native fixture implements the first two stages of the proposed Windows Restore broker proof. It is separate from the product runtime and does not expose Restore operations.

## Stage A — service identity

The harness creates a uniquely named disposable service configured to run as LocalService, sets and reads back SERVICE_SID_TYPE_RESTRICTED, and inspects the actual running process token. It requires:

- Token user SID LocalService (S-1-5-19).
- The exact service SID in token groups and restricted SIDs.
- SCM configuration retained as SERVICE_SID_TYPE_RESTRICTED.
- Bounded start/stop and deletion of only the service created by this invocation.

## Stage B — protected root and same-user peer

The harness explicitly enables SeRestorePrivilege before assigning the LocalService account SID as owner from the hosted runner identity. If the privilege is unavailable, the probe fails closed. It then creates a unique parent and staging root under ProgramData using explicit security descriptors at directory creation. Both are owned by the LocalService account SID (S-1-5-19), a valid Windows filesystem owner, and have protected DACLs that explicitly grant full control to the exact restricted service SID and SYSTEM. The parent additionally grants Authenticated Users read/traverse access. The staging root has no Everyone, Authenticated Users, or BUILTIN Users allow ACE.

The peer startup matrix records these cases:
- Mode 0: unmodified same-user token — startup control.
- Mode 2: privileges removed except SeChangeNotify — strict-token startup control.
- Mode 4: Authenticated Users restricting SID — currently fails before the minimal no-CRT entry point with STATUS_ACCESS_DENIED.
- Mode 5: Authenticated Users plus original user SID — also currently fails before the minimal no-CRT entry point with STATUS_ACCESS_DENIED.
- Mode 6: Authenticated Users, original user SID, and BUILTIN Users (S-1-5-32-545) — diagnostic hypothesis under test. It is required to start before the filesystem assertions can run; no success is presumed.

The mode 6 hypothesis is that executable or loader-resource ACLs on the hosted runner permit BUILTIN Users while not permitting the restricting-SID check to pass for Authenticated Users and the individual user SID alone. The peer keeps Administrators enabled, removes privileges except SeChangeNotify, and includes all three SIDs in its restricting list. The positive-control file explicitly grants read to each restricting principal. The peer's restricted token is verified to contain all three SIDs before filesystem checks.

Once started, the peer must:
- Read an intentionally user-readable positive-control file and enumerate/traverse the parent.
- Receive exact ERROR_ACCESS_DENIED for marker read/write/delete, root enumeration, child creation, DACL change, owner change, root rename, parent child creation/rename, and creating a child under ProgramData.
- After the service deletes its marker and stops, receive ERROR_ACCESS_DENIED when attempting to delete the now-empty staging root.

Windows requires both the normal-token and restricting-SID access checks to succeed. The Administrators allow ACE on the hosted runner's ProgramData directory therefore cannot independently authorize modifications unless one of the restricting SIDs is also granted the requested access.

## Stage C — unrelated local-account pipe denial (Batch #651)

The harness now provisions two distinct disposable non-administrator standard-user accounts. It verifies both accounts can launch the no-CRT control executable. The service pipe's protected DACL grants the intended client SID, the restricted service SID, and LocalSystem only. Before the intended client connects, the second account attempts to open the listening pipe and must receive exactly ERROR_ACCESS_DENIED. The intended account then runs two negative protocol cases: it sends an 8-byte message and disconnects, then sends a complete 36-byte frame with invalid magic. The server uses bounded nonblocking message-mode ReadFile calls rather than PeekNamedPipe followed by a blocking read. Both negative-test clients call FlushFileBuffers before closing: the 8-byte client waits for the short message to be consumed, and the malformed-frame client waits for the complete invalid message to be consumed. These delivery barriers prevent unread buffered bytes from being discarded on disconnect. ERROR_NO_DATA is polled until the deadline, the short message is rejected by its actual byte count, and a broken connection is rejected explicitly. The server resumes listening before the malformed-frame case. Finally, the intended account sends the valid fixed 36-byte ping, passes impersonated-token SID validation, and verifies PONG. For every accepted connection the service captures GetNamedPipeClientProcessId and GetNamedPipeClientSessionId, then compares the pipe session ID with TokenSessionId from the impersonated client token. The report records the connected PID/session pair, and the harness requires the intended and same-SID clients to appear as distinct process IDs. The harness fails if either rejection is missing, the session/token correlation fails, or the valid request cannot complete afterward.

This is a hosted-runner proof for the exact second local account created by the test. It correlates the named-pipe session with the impersonated token and records the connected process ID, but it does not validate the executable image or signature. Both same-SID processes still receive PONG; the process ID and session ID are observations, not authentication credentials. It does not establish denial for every possible account/token configuration or distinguish the intended application from a hostile process with the same permitted user SID.

## Stage C — protected service-object permissions (Batch #658)

Before the disposable service starts, the harness applies and reads back a protected service-object DACL containing exactly two full-control allow ACEs: LocalSystem and BUILTIN Administrators. The unrelated disposable standard-user account opens the Service Control Manager for connection, then independently attempts SERVICE_START, SERVICE_STOP, SERVICE_CHANGE_CONFIG, DELETE, WRITE_DAC, and WRITE_OWNER access to the test service. Every request must fail with exactly ERROR_ACCESS_DENIED. The test retains the creator's already-open service handle for bounded startup, shutdown, and cleanup.

This proves the configured service-object DACL denies the tested standard-user account those control and security rights on the hosted Windows runner. It does not protect against a local administrator, establish same-SID process authentication, or prove a production service installer/configuration.

## Safety and limitations

- Service, parent, root, report directory, pipe, both local accounts, progress files, and marker names are unique to each invocation and are cleaned up by the harness.
- The service account remains LocalService; no LocalSystem fallback is permitted.
- SYSTEM and the restricted service SID have explicit access to the protected directories. A fully privileged local administrator can still control the machine and is outside the peer-token guarantee.
- The staging path is passed to the disposable test service as a command-line fixture argument; this is not a production IPC design.
- The proof does not establish hostile same-SID IPC isolation, tamper response, signed packaging, or production Restore.

Stage C now includes a bounded partial-disconnect and malformed-magic proof. Additional protocol fuzzing, same-SID limitation testing, and Stage D remain mandatory. The protected service-object DACL and unrelated standard-user control-right denials are covered by Batch #658. Restore remains unavailable.


## Protocol mutation campaign (Batch #659)

The Restore Worker protocol crate now runs fixed-seed deterministic mutation campaigns against request and response decoding. The request corpus includes malformed JSON, invalid UTF-8, wrong JSON shapes, duplicate fields, unknown operations, truncation, appended garbage, byte mutations, and an oversized message. The response corpus mutates a valid correlated response and checks that any accepted response still carries the supported protocol version. A separate child-process regression sends a bounded malformed-input corpus to the actual one-shot worker and requires a failing exit with no stdout protocol response.

The campaign is deliberately deterministic and dependency-free. It is useful regression coverage, but it is not coverage-guided fuzzing, a native named-pipe fuzzer, an executable-authentication mechanism, an OS sandbox, or evidence of same-SID process isolation. The Windows service probe still exposes only its harmless fixed ping proof. Restore remains unavailable.


## Stage D — handle-based deletion-intent denial (Batch #660)

The same-user standard-user peer now attempts to open both the service-created marker file and the protected staging directory with DELETE access requested directly through CreateFileW. The file and directory opens must each fail with ERROR_ACCESS_DENIED. These checks complement the existing path-based DeleteFileW and MoveFileExW attempts and help cover callers that request deletion rights through a handle rather than using a path helper.

This remains a disposable hosted-Windows access-control proof. It does not establish resistance to local administrators, kernel access, the service SID, or hostile processes running with the same permitted service identity. It does not prove crash recovery or production Restore.


## Stage D — abrupt-exit cleanup evidence (Batch #661)

The Windows probe now runs a second lifecycle after its graceful-stop assertions. It restarts the disposable LocalService executable, waits until the marker has been recreated and the pipe is ready, and then terminates that service process directly without issuing SERVICE_CONTROL_STOP. The harness requires the marker to remain and verifies its exact fixture contents after the process exits. It then removes the abandoned staging root and parent and checks that neither path remains.

The evidence is deliberately narrow: this proves the disposable hosted-Windows test harness can identify an abruptly terminated service and clean its abandoned staging tree. It does not implement production startup recovery, restore-transaction journaling, recovery-marker handling, or automatic cleanup of arbitrary stale directories. Production Restore remains unavailable.


### Batch #662 — crash-probe harness access correction

The first abrupt-exit run exposed a harness permission mismatch: the staging ACL intentionally excluded the CI runner, but the parent harness then attempted to inspect the marker and clean the abandoned tree. Batch #662 explicitly adds the current harness token's user SID to the disposable staging-directory ACL and verifies that ACE. The separate standard-user peer remains excluded, and broad Everyone, Authenticated Users, and BUILTIN Users ACEs remain rejected for the protected staging root.

This is a test-fixture access grant, not a production ACL recommendation. It does not authorize the unrelated peer and does not expand the production Restore security claim.


### Batch #663 — correct SCM readiness reporting for the crash probe

The service now reports SERVICE_RUNNING once its restricted identity, staging marker, and named-pipe listener are ready, rather than waiting until the client-session loop has finished. This aligns SCM state with the actual service lifecycle and ensures the harness can query the service process ID while the restarted service is listening for its next client. Failure diagnostics now include the SCM state, service type, and PID.

This is a test-harness lifecycle correction only; it does not change production Restore behavior or weaken the existing authorization checks.


### Batch #664 — synchronize the crash probe on confirmed SCM readiness

The #663 log showed a valid own-process PID while SCM still reported START_PENDING. The harness watched the `pipe=ready` report, which was written immediately before the service called SetServiceStatus(SERVICE_RUNNING); it could therefore query SCM in the gap between those operations. ReportStatus now returns the SetServiceStatus result, the service fails with the Win32 error if publishing SERVICE_RUNNING fails, and it writes a separate `scm=running` checkpoint only after the SCM update succeeds. The restart probe waits for that checkpoint before querying/terminating the service. This fixes the ordering race without weakening service security checks or treating a pipe-ready marker as proof of SCM readiness.


### Batch #1282 — match the prepared station DACL's actual LocalService principal

Run #1281 passed Linux, macOS, and the repository secret scan. Windows reached the prepared Session 0 station DACL validator, which rejected the LocalService SID (S-1-5-19) even though the LocalSystem preparation SDDL explicitly grants that principal an ACE. The validator incorrectly expected LocalSystem in that slot. It now validates the LocalService ACE and the mapped access mask observed in the Windows run (0x000F006E), while preserving the exact five-ACE contract and rejecting unknown principals. Pending CI verification; this remains test-only and does not enable Restore.


### Batch #1283 — repair stale station-DACL assertion identifier

Run #1282 failed Windows at native C++ compilation: the final five-ACE assertion still referenced `system_station_access` after Batch #1282 renamed the expected principal flag to `local_service_station_access`. Update the assertion to use the declared LocalService flag. This is a compile-only consistency correction; no ACL policy change. Pending all four CI checks.
