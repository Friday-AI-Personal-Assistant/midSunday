# Windows Restore service and protected-staging probe (test-only)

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

The harness now provisions two distinct disposable non-administrator standard-user accounts. It verifies both accounts can launch the no-CRT control executable. The service pipe's protected DACL grants the intended client SID, the restricted service SID, and LocalSystem only. Before the intended client connects, the second account attempts to open the listening pipe and must receive exactly ERROR_ACCESS_DENIED. The intended account then runs two negative protocol cases: it sends an 8-byte message and disconnects, then sends a complete 36-byte frame with invalid magic. The server uses bounded nonblocking message-mode ReadFile calls rather than PeekNamedPipe followed by a blocking read. Both negative-test clients call FlushFileBuffers before closing: the 8-byte client waits for the short message to be consumed, and the malformed-frame client waits for the complete invalid message to be consumed. These delivery barriers prevent unread buffered bytes from being discarded on disconnect. ERROR_NO_DATA is polled until the deadline, the short message is rejected by its actual byte count, and a broken connection is rejected explicitly. The server resumes listening before the malformed-frame case. Finally, the intended account sends the valid fixed 36-byte ping, passes impersonated-token SID validation, and verifies PONG. The harness fails if either rejection is missing or the valid request cannot complete afterward.

This is a hosted-runner proof for the exact second local account created by the test. It does not establish denial for every possible account/token configuration, nor does it distinguish the intended application from a hostile process with the same permitted user SID.

## Safety and limitations

- Service, parent, root, report directory, pipe, both local accounts, progress files, and marker names are unique to each invocation and are cleaned up by the harness.
- The service account remains LocalService; no LocalSystem fallback is permitted.
- SYSTEM and the restricted service SID have explicit access to the protected directories. A fully privileged local administrator can still control the machine and is outside the peer-token guarantee.
- The staging path is passed to the disposable test service as a command-line fixture argument; this is not a production IPC design.
- The proof does not verify service-object DACLs, hostile same-SID IPC isolation, tamper response, signed packaging, or production Restore.

Stage C now includes a bounded partial-disconnect and malformed-magic proof. Additional protocol fuzzing, same-SID limitation testing, and Stage D remain mandatory. Restore remains unavailable.
