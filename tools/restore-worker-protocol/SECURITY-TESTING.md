# Restore Worker protocol security testing

## Deterministic mutation coverage

The protocol crate includes fixed-seed mutation campaigns for both request and response decoding. The request campaign starts from a valid encoded ping and applies bounded byte mutations, truncations, and appended invalid bytes. It also includes a small structural corpus covering empty input, wrong JSON shapes, malformed JSON, invalid UTF-8, duplicate fields, unknown operations, and an input just over the configured size ceiling.

The response campaign mutates a valid response and verifies that any accepted response retains the supported protocol version. The actual one-shot worker executable is also exercised with malformed and oversized inputs; each case must exit unsuccessfully and emit no stdout protocol response. A separate executable, enabled only by the test-fixtures Cargo feature, returns a structurally valid response with the wrong operation result; the parent transport must reject it as UnexpectedResult. This fixture is not part of the normal worker binary. A second test-only executable emits a correctly correlated, operation-appropriate response and then exits unsuccessfully; the parent must reject the exchange as WorkerFailed rather than accepting the response.

Run the normal Rust test suite for this crate:

```sh
cargo test --manifest-path tools/restore-worker-protocol/Cargo.toml --features test-fixtures
```

The mutation seed and iteration counts are fixed in source so CI results are repeatable across Windows, Linux, and macOS.

## Security boundary

This is deterministic fuzz-style regression coverage, not coverage-guided fuzzing. It does not prove the decoder is free of all panics or vulnerabilities, and it does not fuzz the native Windows named-pipe transport. It does not authenticate an executable, isolate hostile processes sharing a user SID, create an OS sandbox, or authorize filesystem Restore operations.

The Windows service probe remains a separate disposable test fixture that accepts only a harmless fixed ping request. Production Restore remains unavailable pending the remaining security, crash-recovery, physical-device, packaging, and integration gates.
