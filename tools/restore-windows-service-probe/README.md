# Windows Restore service and protected-staging probe (test-only)

Windows-only native Stage A/B proof fixture. The Visual Studio x64 CI job builds this executable and registers it temporarily as a LocalService service with a restricted per-service SID.

The harness creates a disposable local **standard user** account for the peer process. The account is explicitly a member of BUILTIN Users and is verified not to belong to BUILTIN Administrators. A no-CRT control executable must launch under that account before filesystem checks begin. The temporary account is removed during cleanup.

The LocalService account SID (S-1-5-19) owns the ProgramData parent and staging root. Both directories grant full control only to the exact restricted per-service SID and SYSTEM; the parent additionally permits Authenticated Users read/traverse access, while the staging root has no broad-principal allow ACE. The service creates, reads, and deletes a marker using its actual restricted service token.

The separate standard-user peer receives a positive-control file ACL for Authenticated Users and its own user SID, and must be able to traverse the protected parent. It must then receive exact ERROR_ACCESS_DENIED results for staging-root reads, enumeration, writes, deletes, DACL/owner changes, child creation, rename, empty-root deletion, protected-parent modification, and creating a child in ProgramData. This uses a genuinely separate non-administrator account rather than a CreateRestrictedToken derivative of the hosted runner's administrator identity.

This is a disposable CI fixture, not a production Restore service, installer, IPC endpoint, or authorization protocol. Restore remains unavailable until the production service, installer, broker, and authorization design are independently implemented and reviewed.
