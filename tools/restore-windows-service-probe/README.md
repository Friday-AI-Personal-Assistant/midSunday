# Windows Restore service and protected-staging probe (test-only)

Windows-only native Stage A/B proof fixture. The Visual Studio x64 CI job builds this executable and registers it temporarily as a LocalService service with a restricted per-service SID.

The harness creates a unique parent and staging root beneath ProgramData with explicit protected DACLs at creation. The LocalService account SID (S-1-5-19) owns both directories; protected DACLs grant full control to the exact restricted per-service SID, SYSTEM, and Administrators recovery. The parent permits Authenticated Users only read/traverse access; the staging root grants access to the exact service SID, SYSTEM, and Administrators recovery. The service creates, reads, and deletes a marker using its actual restricted service token.

A separate peer process is launched with the same user SID as the CI harness but with the Administrators group and privileges removed. It must read an intentionally user-readable positive-control file, traverse the protected parent, and receive exact ERROR_ACCESS_DENIED results for staging-root reads, enumeration, writes, deletes, DACL/owner changes, child creation, rename, and empty-root deletion, as well as protected-parent and ProgramData modification attempts.

This is a disposable CI fixture, not a production Restore service, installer, IPC endpoint, or authorization protocol. The peer token is a constrained derivative of the hosted runner identity; it does not substitute for validation under a separately installed standard-user account. Restore remains unavailable.
