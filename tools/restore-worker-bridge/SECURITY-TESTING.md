# Restore Worker bridge security testing

The bridge crate is a test-only local process adapter. It translates only the broker Ping operation to the worker Ping operation, invokes the existing bounded worker process transport, validates the worker response, and reconstructs the broker response with the original accepted correlation. It does not implement broker IPC, peer authentication, Restore data access, or a Restore transaction.

## Process boundary

Public execution entry points require a non-cloneable `AcceptedRequest`, so arbitrary decoded broker requests cannot bypass the broker session's version, session/nonce, and monotonic request-ID checks. Unsupported broker operations are rejected before process creation. Worker process spawn, output validation, timeout, cancellation, and containment cleanup remain owned by the worker transport; errors are preserved as transport failures rather than converted into successful broker responses.

The process integration fixture calls the same `run_worker_stdio` function as the production worker executable. It is test-only and is not an additional production worker mode.

## Regression coverage

- Successful accepted broker Ping through a child process, preserving original broker request ID, session ID, and nonce.
- Complete broker/worker codec round trip and rejection of mismatched worker nonce, worker failure result, malformed worker JSON, and cross-session broker input.
- Unsupported broker Status rejected before worker launch.
- Worker spawn failures propagated without fabricating a response.
- Worker timeout propagated through the bridge.
- Pre-cancelled exchanges rejected before child launch.
- Cancellation during an active, non-responsive child execution returns Cancelled and completes within the bounded cleanup window.

Run with:

    cargo test --manifest-path tools/restore-worker-bridge/Cargo.toml --features test-fixtures

These tests exercise a harmless Ping process only. They do not prove authenticated IPC, service identity, sandboxing, private staging, crash recovery, Restore transaction safety, installer protection, or physical-device behaviour. Restore remains unavailable.


The worker protocol crate separately tests the shared production stdio handler with an in-memory reader/writer: exact-limit acceptance, malformed/oversized/concatenated request rejection with no stdout bytes, and the defined Shutdown result. The handler validates and encodes the complete response before writing.
