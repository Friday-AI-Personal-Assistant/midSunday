# Restore broker protocol security testing

The broker protocol remains a test-only contract. It performs no I/O, opens no named pipe, launches no process, and authorizes no filesystem or Restore operation.

## Bounded stream framing

FrameDecoder accepts arbitrary byte-stream fragments and emits at most one complete frame per call. It reports the exact number of bytes consumed so a caller can preserve coalesced trailing frames. The decoder retains no more than one maximum-sized frame (HEADER_LEN + MAX_PAYLOAD), rejects invalid magic/version/oversized lengths before buffering a payload, and becomes permanently failed after a malformed header. EOF with a partial header or payload is rejected rather than treated as a complete message.

Regression tests cover every split point of a request frame, multiple frames delivered in one input buffer, partial payload buffering, truncated EOF, malformed-header poisoning, and the configured buffer bound.

## Bidirectional correlation

Requests support only the fixed ping and status operations with empty payloads. Responses use separate response operation codes and must match the request ID, session ID, and nonce, as well as the expected operation. Both directions reject unknown operations, nonzero payloads, invalid versions, and zero correlation values.

Session IDs and nonces are correlation values only. They are not authentication credentials and do not establish a security boundary. A future broker must authenticate the peer and apply OS-level isolation independently.

Run the tests with:

    cargo test --manifest-path tools/restore-broker-protocol/Cargo.toml

CI compilation and these protocol tests do not prove a Windows named-pipe implementation, service identity, private staging ACL, or a functioning Restore transaction. Restore remains unavailable.
