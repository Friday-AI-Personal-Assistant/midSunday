# Windows AppContainer process-launch probe

**Batch #602 scope:** a test-only native process-creation proof built on the #601 profile identity probe.

## What is implemented

The Windows-only integration test builds and launches a separate fixture executable through the native process-creation API:

1. Resolve the stable, zero-capability AppContainer profile from #601.
2. Initialize a PROC_THREAD_ATTRIBUTE_LIST and attach PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES with the profile SID and an empty capability list.
3. Call CreateProcessW with EXTENDED_STARTUPINFO_PRESENT and CREATE_SUSPENDED; handle inheritance is disabled.
4. Open the suspended child's token and independently verify TokenIsAppContainer, TokenAppContainerSid, and an empty TokenCapabilities list.
5. Configure a Job Object with JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE.
6. Assign the still-suspended child to the Job Object and independently verify membership with IsProcessInJob.
7. Confirm the child has not completed before resume, resume only after all checks pass, then close the Job Object and require the child to exit within a bounded wait.

The fixture is a separate Cargo binary, not a test thread or code running inside the parent test harness. The test inherits no parent handles and does not pass a user-controlled executable path.

## Evidence boundary and limitations

This is a focused CI proof of native launch ordering and token/job checks. It does **not**:

- establish a private staging directory or prove denial to an unrelated same-user process;
- prove ACL owner-rights, parent traversal, reparse-point, or pre-opened-handle resistance;
- broker archive/destination handles or implement the production IPC protocol;
- prove that arbitrary worker descendants cannot escape the configured job;
- test network denial or all AppContainer resource classes;
- validate a signed/installed midSunday package;
- integrate the launcher into the Restore Worker transport or enable production Restore.

The test uses a persistent per-user profile, grants no AppContainer capabilities, and has no unsandboxed fallback. Any process creation, token, assignment, resume, or cleanup failure fails the test. The fixture only sleeps so the parent can prove that Job Object close terminates it.

The Windows hosted runner provides API regression coverage. It is not a substitute for supported Windows 10/11 hardware testing or verification of the eventual signed installer. Private staging and hostile same-user access remain mandatory stop gates. Restore remains unavailable on every platform.

## CI

Windows builds and executes the integration test. Linux and macOS compile the crate with Windows-only implementation/tests excluded. The existing cross-platform build matrix and Gitleaks scan remain required.
