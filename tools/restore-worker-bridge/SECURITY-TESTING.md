# Restore Worker bridge security testing

The bridge crate is a test-only local process adapter. It translates only broker Ping to worker Ping, invokes the bounded worker transport, validates the worker response, and reconstructs broker correlation. It does not implement broker IPC, peer authentication, Restore data access, or a Restore transaction.

## Process boundary

Default production execution entry points accept no arbitrary child arguments. A hidden helper for passing a readiness-marker path exists only with the `test-fixtures` feature. The hang fixture validates the complete worker request before creating the marker, so cancellation tests wait for proof that the child received a valid request rather than relying on a scheduling delay. Worker spawn, output validation, timeout, cancellation, and containment cleanup remain owned by the worker transport.

## Regression coverage

- Successful accepted broker Ping through a child process, preserving original broker request ID, session ID, and nonce.
- Broker/worker codec round trip and rejection of mismatched nonce, worker failure, malformed worker JSON, and cross-session broker input.
- Unsupported Status rejected before launch; spawn failure and timeout propagated.
- Pre-cancelled exchange rejected before launch.
- Active cancellation triggered only after the child validates the request and writes a unique readiness marker; parent requires marker, Cancelled, and bounded completion.

Run with:

    cargo test --manifest-path tools/restore-worker-bridge/Cargo.toml --features test-fixtures

These tests exercise a harmless Ping process only. They do not prove authenticated IPC, service identity, sandboxing, private staging, crash recovery, Restore transaction safety, installer protection, or physical-device behaviour. Restore remains unavailable.
