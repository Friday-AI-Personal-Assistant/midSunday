# Windows Restore service and protected-staging probe (test-only)

This native fixture implements the first two stages of the proposed Windows Restore broker proof. It is separate from the product runtime and does not expose Restore operations.

## Stage A — service identity

The harness creates a uniquely named disposable service configured to run as **LocalService**, sets and reads back `SERVICE_SID_TYPE_RESTRICTED`, and inspects the actual running process token. It requires:

- Token user SID LocalService (`S-1-5-19`).
- The exact service SID in token groups and restricted SIDs.
- SCM configuration retained as `SERVICE_SID_TYPE_RESTRICTED`.
- Bounded start/stop and deletion of only the service created by this invocation.

## Stage B — protected root and same-user peer

The harness explicitly enables SeRestorePrivilege before assigning the LocalService account SID as owner from the hosted runner identity. If the privilege is unavailable, the probe fails closed. It then creates a unique parent and staging root under ProgramData using explicit security descriptors at directory creation. Both are owned by the LocalService account SID (S-1-5-19), a valid Windows filesystem owner, and have protected DACLs that explicitly grant full control to the exact restricted service SID and SYSTEM. The parent additionally grants Authenticated Users read/traverse access. The staging root has no Everyone, Authenticated Users, or BUILTIN Users allow ACE.

The running service creates and reads a marker inside the protected root. While the marker exists, a separate peer process is launched with the same user SID as the CI harness. Its Administrators group remains enabled, but all privileges except SeChangeNotify are removed and both Authenticated Users and the original interactive user SID are added as restricting SIDs. The original user SID is included to preserve access to runner-owned executables, DLLs, and profile resources during process startup; Authenticated Users remains in the restricting list to participate in the second access check against ProgramData and the protected staging paths. Windows requires both the normal-token and restricting-SID access checks to succeed, so the Administrators allow ACE on the hosted runner's ProgramData directory cannot independently authorize modifications. The peer must:

- Read an intentionally user-readable positive-control file and enumerate/traverse the parent.
- Receive exact `ERROR_ACCESS_DENIED` for marker read/write/delete, root enumeration, child creation, DACL change, owner change, root rename, parent child creation/rename, and creating a child under ProgramData.
- After the service deletes its marker and stops, receive `ERROR_ACCESS_DENIED` when attempting to delete the now-empty staging root.

The peer is a real child process, not merely an in-process access-check simulation. Its user SID and Administrators membership are verified, and both Authenticated Users and the original user SID are required in its restricting SID list. The positive-control file explicitly grants read access to both restricting SIDs.

## Safety and limitations

- Service, parent, root, report directory, and marker names are unique to each invocation.
- The service account remains LocalService; no LocalSystem fallback is permitted.
- SYSTEM and the restricted service SID have explicit access to the protected directories. A fully privileged local administrator can still control the machine and is outside the peer-token guarantee; the CI peer's restricted SID is specifically intended to prevent the runner's Administrators allow ACE from bypassing the test.
- The staging path is passed to the disposable test service as a command-line fixture argument; this is not a production IPC design.
- The hosted runner's peer token is derived from the runner account. The proof does not replace a test under a separately installed standard-user account or verify an installer-created production directory.
- It does not verify service-object DACLs, named-pipe authorization, hostile IPC, tamper response, signed packaging, or production Restore.

Stages C and D remain mandatory. Restore remains unavailable.
