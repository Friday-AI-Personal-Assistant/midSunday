# Restore broker protocol security testing

The broker protocol remains a test-only contract. It performs no I/O, opens no named pipe, launches no process, and authorizes no filesystem or Restore operation. Worker process orchestration and protocol translation live in the separate `restore-worker-bridge` crate.

## Bounded stream framing and EOF

FrameDecoder accepts arbitrary byte-stream fragments and emits at most one complete frame per call. It reports the exact number of bytes consumed so a caller can preserve coalesced trailing frames. It retains at most one maximum-sized frame (HEADER_LEN + MAX_PAYLOAD), rejects invalid magic/version/oversized lengths before buffering a payload, and becomes permanently failed after a malformed header.

EOF is terminal. A clean finish closes the decoder and all later input is rejected. EOF with a partial header or payload poisons the decoder, clears buffered bytes, and rejects any later attempt to complete the frame.

## Session stream and replay handling

SessionStream couples incremental framing to one session. Each complete frame is decoded and checked against the configured session ID and nonce, and request IDs must increase strictly. A malformed frame, cross-session request, or duplicate/out-of-order request permanently poisons that stream; no byte-level resynchronisation is attempted. The session retains only its last accepted request ID, which is sufficient for strict monotonic replay rejection.

These values are correlation and sequencing fields only. Session IDs and nonces are not authentication credentials and do not establish a security boundary. `Session::new_random` and `SessionStream::new_random` generate nonzero 64-bit values using the OS-backed random generator, with bounded retries if either reserved zero value is produced. The read-only `session_values` accessor exposes the pair for a future transport handshake. A future broker must authenticate the peer before establishing the session, protect the handshake in the authenticated transport, and apply OS-level isolation independently. Random correlation values do not authenticate the peer.

## Bidirectional correlation

Responses use separate response operation codes and must match the request ID, session ID, and nonce, as well as the expected operation. Requests and responses reject unknown operations, nonzero payloads, invalid versions, and zero correlation values.

ResponseStream applies the same bounded incremental framing and terminal EOF rules on the response side. It consumes an `OutstandingRequest` registered by the sending endpoint, not an `AcceptedRequest` produced by the receiving endpoint. These are separate non-cloneable capabilities: inbound requests are accepted by `Session`, while outbound requests are registered by `OutgoingSession`. The receiver accepts exactly one matching response, reports coalesced trailing bytes without consuming them, and permanently rejects malformed, mismatched, duplicate, or post-completion input. EOF before a response is reported as MissingResponse; partial response EOF retains the more specific truncated-header/frame error.

Regression tests cover every request fragmentation boundary, multiple frames delivered in one input buffer, partial-frame EOF, clean EOF closure, malformed-header poisoning, session sequencing, replay/cross-session poisoning, response fragmentation, response correlation, coalesced trailing data, duplicate response rejection, and EOF without a response. Random session generation is tested deterministically for a reserved-zero retry followed by success, exhaustion of the fixed retry budget, immediate entropy-source failure, and successful use of the generated values in a SessionStream request.

Run the tests with:

    cargo test --manifest-path tools/restore-broker-protocol/Cargo.toml

CI compilation and these protocol tests do not prove a Windows named-pipe implementation, service identity, private staging ACL, or a functioning Restore transaction. Restore remains unavailable.


## Shared frame-header validation

Direct request decoding, direct response decoding, and incremental stream framing now use one fixed-header parser. It applies the same magic, version, payload ceiling, and checked frame-length rules before request- or response-specific operation/correlation validation. Regression coverage compares request and response decoder outcomes for truncated headers, invalid magic, unsupported versions, oversized payload declarations, and trailing bytes. This reduces the risk that one direction accepts a frame shape rejected by the other; it does not add transport I/O, peer authentication, or Restore authority.


## Checked response construction

The broker response constructor is fallible and validates the complete request before creating a response. Request-operation to response-operation mapping is shared with response correlation validation, so unsupported operations cannot produce a placeholder response with an invalid operation code. Regression coverage rejects unsupported versions, zero request/session values, unknown operations, and unexpected request payloads before response construction.

## Fresh session correlation values

The protocol can construct a session with caller-supplied values for deterministic tests or with fresh OS-random nonzero values for future service use. The random constructor rejects unavailable randomness and bounds retries if the reserved zero value is produced. SessionStream exposes the same read-only pair so a future authenticated transport can communicate the correlation context. Tests cover zero-value rejection, little-endian decoding, nonzero construction, and stable values during a stream lifetime.

The generated values are freshness/correlation data only. They are not a peer-authentication token, access-control decision, or substitute for a protected handshake and OS-level isolation.


## Accepted-request boundary

The receiving session returns an opaque `AcceptedRequest`, not a plain decoded `Request`. Its fields are private and it can only be created after session ID, nonce, and strictly increasing request ID checks. `SessionStream` returns the same accepted type. The separate `restore-worker-bridge` crate consumes it, preventing ordinary callers from passing an arbitrary decoded request or reusing one accepted value for multiple exchanges. The type is intentionally not Clone.

The sending endpoint uses a separate `OutgoingSession` to register requests before transmission. Registration validates version, shape, session/nonce, and monotonic request-ID invariants, then returns a non-cloneable `OutstandingRequest`. `ResponseStream` consumes this outbound capability. Keeping the types distinct prevents an inbound acceptance token from being mistaken for a locally sent request awaiting a response.

This is an in-process API guard, not peer authentication or IPC isolation. The future native broker must authenticate and isolate peers independently.


## Accepted-request response construction

The broker response constructor exposed to callers accepts only an `AcceptedRequest`; the plain-`Request` constructor is private to the crate. The separate worker bridge retains the accepted value for the full exchange and uses it to construct the broker response after validating the worker response. This carries the session-validation boundary through both sides of the broker exchange. Internal protocol tests may use the private constructor to generate arbitrary valid response fixtures; this is not part of the public API. The type boundary remains in-process only and does not authenticate peers.


## One-shot accepted-request response construction

The public response constructor consumes the opaque `AcceptedRequest` rather than borrowing it. This prevents the same accepted capability from being used repeatedly to mint multiple broker responses through the public constructor. A compile-fail doctest verifies that the accepted value cannot be reused after construction.

This is deliberately a narrow in-process API invariant. A caller can still duplicate or retransmit an already-created response if a future transport permits it; transport-level write-once behaviour, peer authentication, IPC isolation, and request lifecycle ownership must be designed and tested separately. The broker crate remains test-only and has no transport I/O or Restore authority.


## Accepted-request response receiver boundary

`ResponseStream::new` now consumes an opaque `AcceptedRequest` instead of accepting an arbitrary decoded `Request`. This ensures the public response receiver can only be bound to a request that has passed the session's version, shape, session/nonce, and monotonic request-ID checks. The capability is consumed when the receiver is created, so the same accepted value cannot also be used to create a second receiver or construct a response through the public accepted-request constructor. A compile-fail doctest checks reuse rejection.

This is an in-process API boundary. It does not authenticate the peer that supplied the request, ensure that the transport routes bytes to the correct receiver, or prevent duplication of a response after it has been created. A future broker must enforce those properties at the authenticated IPC and connection-lifecycle layers.


## Separate inbound and outbound request capabilities

Regression coverage verifies that OutgoingSession rejects wrong-session, invalid, duplicate, and out-of-order requests without consuming an ID on validation failure. Random outgoing-session values are exercised through registration. Compile-fail examples prove ResponseStream rejects AcceptedRequest and that an OutstandingRequest cannot be reused after receiver construction.


## Cross-protocol wire integration

The `worker_bridge_wire_roundtrip` integration tests exercise the complete typed bridge across both serialized contracts: broker request encode/decode and session acceptance, worker request encode/decode, worker response encode/decode, bridge validation/mapping, and broker response encode/decode with original correlation preserved. Negative cases verify that a decoded worker response with the wrong nonce or a failure result is rejected, malformed worker JSON is rejected before bridge completion, and a cross-session broker frame never reaches the bridge. These tests do not launch the worker process or implement broker IPC.
