# Windows Restore production broker threat model and transport design

Status: design proposal only. This document does not authorize implementation, service installation, or enabling Restore. All existing Windows Restore gates remain in force.

## 1. Purpose and security boundary

The disposable CI SYSTEM broker now demonstrates that it can launch the actual Rust Restore Worker from the restricted LocalService source token, exchange one bounded Worker request/response, and contain that Worker in a kill-on-close Job Object. The CI owner-crash test also demonstrates that forcibly terminating the disposable broker closes its final Job handle and terminates the live Rust Worker.

Those results are useful component evidence. They do not establish a production broker, installed service, production IPC authority, safe Restore transaction, signed installation, or crash recovery.

The original direct `CreateAppContainerToken` call made by restricted LocalService still fails with Win32 error 5. The successful LocalSystem broker route is a diagnostic route using the same restricted LocalService source token; it is not permission to bypass the unresolved production gates.

The production design must preserve the existing principle: every boundary fails closed. There is no unsandboxed Worker fallback, no privilege or ACL broadening to make a test pass, and no generic command or arbitrary filesystem operation exposed to the client.

## 2. Assets and security objectives

Protect:

- User backup data, restore targets, and any file contents or metadata handled during Restore.
- The integrity of the installed broker, Worker executable, configuration, service registration, and update package.
- The restricted LocalService identity and its enabled service SID and restricting SIDs.
- Broker-to-Worker authority, including process handles, file handles, pipe handles, and Job Object ownership.
- Restore transaction state, rollback data, and recovery decisions.
- User privacy: no backup contents, credentials, tokens, or private paths in routine logs.

Security objectives:

1. Only the intended LocalService process instance can establish the broker client connection.
2. A connection receives only the fixed operation authority explicitly granted to that connection.
3. The broker obtains process and token identity from SCM and kernel process objects, never from client-supplied PID or numeric handle values.
4. The Worker receives only the minimum explicit handles required for one operation.
5. The Worker remains AppContainer-isolated, low integrity, zero-capability unless a separately reviewed capability is essential, retains the required restricting SIDs, and is assigned to a kill-on-close Job Object before it resumes.
6. Any malformed, unauthorized, replayed, disconnected, timed-out, or ambiguous request fails closed and cleans up the Worker.
7. A Restore transaction either reaches a verified committed state or a verified rollback/recovery state. A process exit alone is not proof of transaction safety.

## 3. Threat model

### In-scope threat actors

- An untrusted process running as the same interactive user or in the same logon session.
- A different unprivileged local user.
- A hostile child process that inherits or obtains the LocalService service token but is not the SCM-identified service process.
- A compromised or malicious LocalService client process attempting to exceed its intended request authority.
- A malformed or malicious local IPC peer attempting replay, request confusion, resource exhaustion, or connection-lifecycle abuse.
- An untrusted process attempting to replace, redirect, or race broker inputs, staging objects, or restore targets within its filesystem permissions.

### Explicitly privileged trust boundaries

- LocalSystem, the Windows kernel, SCM, and the trusted installer/administrator boundary are part of the platform TCB. A malicious administrator or kernel compromise is not solved by this broker design.
- The installed broker binary, its parent directories, service configuration, and update mechanism must be protected so an unprivileged actor cannot replace or reconfigure them.
- The LocalService client is authenticated as a specific service process, but it is not treated as inherently trustworthy for request content. Its requests still require strict operation and resource authorization.

### Required threat responses

| Threat | Required control | Evidence still required |
|---|---|---|
| Same-user hostile process connects to pipe | Explicit pipe DACL, remote-client rejection, impersonated token checks, pipe-client PID/process-object binding to SCM service process | Integrate the existing standalone pipe identity proof with the production broker transport |
| PID reuse or client process substitution | Hold the opened process handle; compare the pipe client process object with the SCM-derived service process; bind the validated token identity for the connection | Production lifecycle and reconnect tests |
| Client sends arbitrary PID, token handle, path, executable, or command | Do not accept these as authority-bearing protocol fields; derive identity through SCM and open resources inside broker | Static/API review and negative IPC tests |
| Replay, duplicate, cross-session, or malformed frames | Existing bounded SessionStream/ResponseStream rules; monotonic request IDs; one connection session; terminal stream poisoning | Exercise the Rust protocol over the actual native pipe |
| Client disconnects or times out | Bounded I/O; close session; cancel and terminate the associated Worker; close Job handle; no detached Worker | End-to-end disconnect/cancellation tests at every lifecycle stage |
| Worker inherits unintended handles | Explicit `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`; non-inheritable handles by default; inspect the exact granted handles | Production handle-table and negative inheritance tests |
| Worker escapes or survives broker loss | Assign before resume; Job Object with exactly the required kill-on-close policy; no breakaway; broker owns the final Job handle | Installed-service and physical Windows crash tests |
| Path substitution or reparse-point race | Broker resolves and validates the target, pins object identity, and passes a narrowly scoped opened handle; never trust a path string as authority | Reparse-point, rename, hard-link, and parent replacement tests |
| Broker or Worker binary replacement | Protected installation directories and service object; signed publisher/package validation; secure update and rollback policy | Installer, ACL, signature, and upgrade tests |
| Crash during Restore | Transaction journal, durable checkpoints, idempotent phases, verified rollback/recovery | Separate transaction design and fault-injection suite |

## 4. Trusted bootstrap and installed service

The production broker is intended to be an own-process LocalSystem Windows service. It must not be started as an arbitrary child of the LocalService client, and the client must not supply a broker PID, source PID, token handle, executable path, or service configuration.

The trusted installer must:

- Install the broker and Worker into protected directories.
- Configure an explicit SCM service-object DACL that prevents unprivileged reconfiguration, replacement, or control beyond the intended service lifecycle.
- Protect the executable, parent directories, configuration, and update metadata against writes by ordinary users and the LocalService client.
- Verify the expected publisher and package signature before install and update; reject unsigned, invalid, unexpected-publisher, or downgraded packages according to a documented version policy.
- Keep service startup parameters fixed and minimal. Secrets and authority-bearing handles must not be placed on command lines or in world-readable files.
- Define recovery actions that cannot create a second broker instance, bypass authentication, or start an unsandboxed Worker.

The broker must validate its own expected service identity and configuration at startup. The LocalService client must authenticate the broker endpoint using OS-protected service identity and the expected pipe ACL; a pipe name alone is not authentication.

## 5. Authenticated native transport

The first production transport should reuse the existing broker-owned local named-pipe design and Rust protocol contract, not create a second independent framing implementation.

Required connection sequence:

1. Broker creates a single-instance local pipe with an explicit protected DACL granting access only to SYSTEM and the intended restricted LocalService service SID. Enable remote-client rejection.
2. LocalService connects. Broker obtains the pipe-reported client PID and session from the operating system, impersonates the pipe client, and validates the expected user SID, enabled service SID, session, and restricted-token properties.
3. Broker independently queries SCM for the named source service, requires own-process service type and the expected restricted service-SID mode, obtains the SCM-reported PID, and opens that process.
4. Broker compares the pipe client process object with the SCM-derived service process object. It also binds the validated process/token identity to the connection and rejects a process restart or identity change.
5. Only after peer authentication succeeds does the broker establish fresh nonzero session/nonce correlation values and begin the protocol session. These values are not credentials and never replace OS authentication.
6. The broker and client exchange bounded frames through the existing SessionStream/ResponseStream rules. Enforce one active session, strictly increasing request IDs, exact response correlation, maximum frame size, and terminal failure on malformed or unexpected input.

No client-supplied PID, numeric token handle, raw process handle, or session value may grant authority. Do not accept remote named-pipe clients.

## 6. Request authorization and protocol scope

The current protocol and Worker bridge support a harmless Ping exchange. The broker must initially expose only that operation. Status is not authorized unless the Worker and bridge have a separately reviewed implementation. No Restore operation is authorized by the current protocol.

Every future operation must be a typed, fixed allow-list entry with:

- A documented purpose and exact request/response schema.
- A bounded payload and bounded execution time.
- A defined caller identity requirement.
- Explicit resource scope and minimum access rights.
- A cancellation and cleanup rule.
- A clear success result that is independently verifiable.

Never expose a generic shell, arbitrary command, caller-selected executable, arbitrary path read/write/delete, generic process launch, or arbitrary token operation. Session IDs, nonces, request IDs, and opaque in-process request capabilities provide framing/correlation discipline only; they do not authenticate a peer or authorize a Restore action.

## 7. Worker launch and resource-handle authority

The C++ broker remains responsible for native Windows process creation and containment. The Rust Worker bridge must not use a generic process launcher that bypasses the broker's AppContainer and Job Object controls.

Required launch order:

1. Validate the authenticated request and its operation-specific authorization.
2. Open only the exact resource objects required by that operation. Resolve and pin object identity before use; do not treat caller-supplied path strings as authority.
3. Create the Worker with a verified AppContainer token derived from the validated restricted LocalService source token.
4. Create the Worker suspended with handle inheritance disabled by default.
5. Use an explicit `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` containing only the intended standard-I/O handles and separately reviewed resource handles. All other handles remain non-inheritable and unavailable.
6. Assign the suspended Worker to a Job Object configured with kill-on-close and without breakaway. Verify membership and limits before resume.
7. Resume only after all token, executable, handle, and Job checks succeed.
8. Exchange one bounded Worker request/response. Validate the response against the accepted request and operation schema.
9. Close the session's resource handles and terminate/reap the Worker on completion, failure, timeout, or disconnect.

The Worker retains the current security requirements: AppContainer identity, low integrity, no unnecessary capabilities, preserved restricting SIDs, minimal executable access, no arbitrary profile access, and no unsandboxed fallback. Resource handles must carry the minimum rights needed for the specific operation; read-only handles must not permit writes, append-only handles must not permit truncation, and unlisted inheritable handles must not reach the Worker.

## 8. Connection lifecycle, failure, and recovery

Use one authenticated connection for one bounded session initially. Do not multiplex independent callers or operations until ownership and cancellation semantics are separately designed.

The broker must close the connection and fail closed on:

- Authentication failure or process identity change.
- Invalid magic/version, oversized or truncated frame, unknown operation, unexpected payload, cross-session values, replay, duplicate/out-of-order request, or mismatched response.
- Timeout, cancellation, disconnect, unexpected EOF, trailing data, Worker crash, or Worker response validation failure.
- Resource identity change, access mismatch, unexpected handle count, Job membership/limit mismatch, or cleanup failure.

Every failure path must have bounded waits and explicit ownership for process, Job, pipe, and resource handles. The broker must not report success until the Worker response is validated and the caller receives the correlated response. Cleanup failure is a hard failure and must be observable without leaking sensitive data.

Broker crash containment and Worker termination are now proven in a disposable CI service. Production recovery still needs to define how SCM restart policy, in-flight request state, staging cleanup, and Restore transaction recovery interact. A restarted broker must not replay or resume an ambiguous request.

## 9. Restore transaction is a separate authority gate

The current Ping-only protocol grants no Restore authority. A future Restore operation requires a separate transaction design covering:

- Exact source and destination identity, including protection against reparse-point and replacement races.
- A durable journal with explicit states and crash-consistent transitions.
- Idempotent steps and safe retry rules.
- Staging, validation, commit, and rollback ordering.
- Preservation of existing user data until the replacement is fully validated.
- Recovery after broker crash, Worker crash, power loss, disk-full, sharing violation, and partial cleanup.
- Verification that rollback or commit actually completed before reporting the result.

No generic file-handle grant is sufficient by itself to authorize a Restore transaction.

## 10. Implementation gates and recommended sequence

Do not install or enable a production broker until all gates below are complete:

1. Review and approve this threat model and resolve the open design decisions.
2. Integrate the existing Rust SessionStream/ResponseStream and WorkerBridgeExchange with the authenticated native pipe, keeping the allow-list Ping-only.
3. Add end-to-end hostile-peer, malformed-frame, replay, disconnect, timeout, identity-change, and cleanup tests over that exact integrated transport.
4. Design and test operation-specific resource-handle grants with explicit rights and object-identity pinning.
5. Complete protected service installation, service-object and filesystem ACLs, signature validation, update, downgrade, and recovery design.
6. Complete the separate Restore transaction and crash-recovery design before adding Restore authority.
7. Validate the installed signed package on physical supported Windows 10/11 systems, including service restart and broker/Worker crash scenarios.

Cross-platform protocol unit tests, the disposable SYSTEM broker probe, and simulated token matrices cannot substitute for these gates.

## 11. Current status

- The disposable CI SYSTEM broker's actual Rust Worker owner-crash proof passed in #427. #428 passed authenticated-pipe stale-session replay rejection: an old valid Ping frame was rejected on a fresh session with zero Worker launches and zero response bytes, and a subsequent fresh Ping succeeded. #429–#430 passed authenticated frame-timeout recovery, including two consecutive timed-out connections that were closed without responses while the broker continued to reject stale replay and process a fresh Ping.
- Cross-platform #1409 passed Windows, macOS, Linux, and the Gitleaks history scan. Documentation-only verification runs #1410–#1412 are still in progress or queued.
- The direct restricted-LocalService `CreateAppContainerToken` call still returns Win32 error 5.
- The protocol crate remains an in-process contract; it does not itself provide transport I/O, peer authentication, or Restore authority.
- No installed production broker, production IPC authorization, Restore transaction, or production crash recovery is established.
- Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs have been relaxed.
