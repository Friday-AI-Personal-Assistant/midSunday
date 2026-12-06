# Windows Restore service and protected-staging probe (test-only)

Windows-only native Stage A/B proof plus the first Stage C named-pipe authorization slice. The Visual Studio x64 CI job builds this executable and registers it temporarily as a LocalService service with a restricted per-service SID.

The harness creates two uniquely named disposable local **standard-user** accounts. Both are verified as members of BUILTIN Users and not BUILTIN Administrators, and the no-CRT control executable must start under each account before the pipe test. The accounts are removed during cleanup.

The service creates a protected named pipe with an explicit DACL granting access only to LocalSystem, its exact restricted per-service SID, and the intended test-client SID. The harness verifies the effective DACL is protected and contains no unexpected allow ACE. Before the intended client connects, the unrelated standard-user account attempts to open the pipe and must receive exactly ERROR_ACCESS_DENIED. The intended account must then connect, send the fixed 36-byte version-1 ping frame, pass impersonated-token SID validation, and read the fixed PONG response.

The unrelated-account test proves the tested second local standard-user SID is denied by this pipe DACL on the hosted Windows runner. It does not prove denial for every possible account/token configuration, and it does not distinguish the intended application from another process running under the same permitted SID. A user-SID ACE is not executable authentication.

The LocalService account SID owns the ProgramData parent and staging root. Both directories grant full control only to the exact restricted service SID and SYSTEM; the parent additionally permits Authenticated Users read/traverse access, while the staging root has no broad-principal allow ACE. The service creates, reads, and deletes a marker using its actual restricted service token. The separate standard-user peer retains the existing positive-control and protected-filesystem denial checks.

This remains a disposable CI fixture, not a production Restore service, installer, or production authorization protocol. The protocol accepts only the fixed harmless ping proof; no arbitrary command, path, file operation, shell execution, or Restore request is exposed. Same-SID hostile-process resistance, service-object permissions, Stage D tamper/cleanup proof, signed packaging, and production integration remain open. Restore remains unavailable.
