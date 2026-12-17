# Restore Worker protocol security testing

## Deterministic mutation coverage

The protocol crate includes fixed-seed mutation campaigns for both request and response decoding. The request campaign starts from a valid encoded ping and applies bounded byte mutations, truncations, and appended invalid bytes. It also includes a small structural corpus covering empty input, wrong JSON shapes, malformed JSON, invalid UTF-8, duplicate fields, unknown operations, and an input just over the configured size ceiling.

The response campaign mutates a valid response and verifies that any accepted response retains the supported protocol version. The transport requires an absolute worker executable path, rejects final-component symlinks/reparse points and non-regular files, checks Unix execute permission bits, and canonicalizes the accepted path before launch. This prevents PATH/current-directory lookup and rejects ambiguous target types; it does not authenticate the binary or eliminate replacement races after preflight. The transport clears the inherited process environment and starts the child from `/` on Unix or `SystemRoot` on Windows (falling back to the resolved executable parent only if `SystemRoot` is absent). A dedicated test-only executable (not a Rust test harness) confirms that a parent-only Cargo environment variable is not inherited and that the child working directory is the expected system directory. The transport rejects invalid caller requests and invalid worker executable targets before attempting to spawn a child and reports request-validation failures separately from invalid worker responses. Successful exchanges receive a shared 500 ms helper-thread cleanup grace after both result messages have arrived; stalled helpers are detached and reported as incomplete cleanup, while writer/reader thread panics are surfaced through their dedicated transport errors. Both completed helper handles are always joined before classifying panic outcomes, so a first panic cannot silently detach the other helper. Pipe-setup and helper-thread creation failures use bounded process-group termination, output EOF observation, and helper joins; a failed thread creation is reported with safe text only after cleanup succeeds. A cleanup uncertainty is surfaced as ContainmentCleanupFailed. Worker-input boundary tests cover an exactly maximum-sized request delivered in small chunks, a request one byte over the limit, and rejection of a second JSON value after the one-shot request. The actual one-shot worker executable is also exercised with malformed and oversized inputs; each case must exit unsuccessfully and emit no stdout protocol response. Process-level regressions duplicate each security-relevant request field (version, request ID, nonce, and operation) and each response field (version, request ID, nonce, and result), using both literal names and JSON-escaped spellings that decode to the same names. Ambiguous JSON is rejected. Test-only executables, enabled only by the test-fixtures Cargo feature, verify rejection of wrong request IDs/nonces, unsupported versions, zero correlation values, unknown fields, operation-inappropriate and failure result codes, a valid response followed by a second JSON value, a correctly correlated response followed by an unsuccessful process exit, and a valid response from a child that remains running beyond the deadline. These fixtures are not part of the normal worker binary.

Run the normal Rust test suite for this crate:

```sh
cargo test --manifest-path tools/restore-worker-protocol/Cargo.toml --features test-fixtures
```

The mutation seed and iteration counts are fixed in source so CI results are repeatable across Windows, Linux, and macOS.

## Security boundary

This is deterministic fuzz-style regression coverage, not coverage-guided fuzzing. It does not prove the decoder is free of all panics or vulnerabilities, and it does not fuzz the native Windows named-pipe transport. It does not authenticate an executable, isolate hostile processes sharing a user SID, create an OS sandbox, or authorize filesystem Restore operations.

The Windows service probe remains a separate disposable test fixture that accepts only a harmless fixed ping request. Production Restore remains unavailable pending the remaining security, crash-recovery, physical-device, packaging, and integration gates.


Executable-target regressions verify that directories are rejected on every platform, final-component symlinks are rejected on Unix, and regular Unix files without execute permission are rejected. These checks are preflight validation only; they do not pin an executable file handle across process creation or establish binary authenticity.


Helper-thread startup regressions exercise cleanup after reader creation failure and after writer creation failure. The latter verifies the already-running stdout reader reaches EOF and is joined after the child is terminated. These tests cover the cleanup paths without relying on exhausting the CI runner's thread quota.



Launch-deadline regressions verify that an already-expired (zero-duration) budget does not start the worker. The transport checks cancellation and the deadline immediately before process creation, then checks again as soon as synchronous process creation returns and before helper threads are started. If the budget expires during process creation, it closes the pipes and performs bounded child cleanup. The operating-system process-creation call itself cannot be interrupted.




Completion-boundary regressions cover the case where the main polling loop begins an iteration before the deadline but only observes both child exit and complete stdout after it. The transport now classifies cancellation/deadline at the exact completion-observation boundary, then performs bounded helper joins; cancellation arriving during those joins is also honoured before returning a response. The bounded helper-join grace is cleanup time, not additional worker execution time.


## Worker stdio handler boundary

The production worker and the bridge process fixture share the same generic one-request I/O handler. Direct I/O tests verify an exactly maximum-sized valid request is accepted, malformed/oversized/concatenated requests fail without emitting any protocol bytes, and Shutdown receives its distinct defined result. The handler reads at most one byte beyond the configured limit and completes request validation and response encoding before writing to stdout.
