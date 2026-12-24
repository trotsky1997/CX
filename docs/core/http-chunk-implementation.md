# HTTP/1.1 Bounded Chunked Body Encoder

> Status: source-only implementation (`support/cx/http/chunk.hpp`, `support/cx/http/chunk_impl.cpp`); uncompiled and untested in this authoring pass.

## Overview

`cx::http::ChunkEncoder` provides a pure, in-memory, bounded HTTP/1.1 chunked transfer-coding encoder (RFC 9112 Section 7.1). It performs no socket or file I/O and does not buffer the entire message body: each call returns only the newly encoded chunk bytes so callers can compose stream output incrementally.

## Public API (`support/cx/http/chunk.hpp`)

- `ChunkOptions`:
  - `max_chunk_bytes` (default `1,048,576`): maximum payload bytes per `write_chunk()` call.
  - `max_payload_bytes` (default `67,108,864`): maximum cumulative unencoded payload bytes.
  - `max_encoded_bytes` (default `71,303,168`): maximum cumulative encoded output bytes (hex size lines, CRLFs, payload, terminal chunk, trailers).
  - `max_chunks` (default `65,536`): maximum number of non-empty chunks emitted.
  - `max_trailer_fields` (default `64`): maximum trailer fields passed to `Headers` validation.
  - `max_trailer_bytes` (default `16,384`): maximum trailer byte budget passed to `Headers` validation.
- `ChunkState`: `writing`, `finished`, `failed`.
- `ChunkError`: `already_finished`, `encoder_failed`, `chunk_too_large`, `payload_limit_exceeded`, `output_limit_exceeded`, `too_many_chunks`, `invalid_trailer_name`, `invalid_trailer_value`, `too_many_trailers`, `trailers_too_large`.
- `ChunkEncoder`:
  - `write_chunk(std::span<const std::byte> data) -> Result<std::vector<std::byte>, ChunkError>`
  - `finish(Headers trailers = {}) -> Result<std::vector<std::byte>, ChunkError>`
  - State and counter inspection: `state()`, `is_finished()`, `has_failed()`, `chunk_count()`, `payload_bytes()`, `encoded_bytes()`, `options()`.
- `to_string(ChunkError) noexcept -> std::string_view`

## Semantics & Safety Invariants

1. **Explicit Empty Write Semantics**: When `state() == ChunkState::writing`, `write_chunk({})` is an explicit no-op that returns an empty `std::vector<std::byte>` without emitting `0\r\n`, without incrementing `chunk_count()`, and without terminating the stream. Calls after `finish()` or failure still return an error.
2. **Terminal Lockout & Failure Poisoning**: Once `finish()` succeeds (`ChunkState::finished`), any further `write_chunk()` or `finish()` fails with `ChunkError::already_finished`. Once any `write_chunk()` or `finish()` fails, the encoder transitions to `ChunkState::failed` and subsequent calls fail with `ChunkError::encoder_failed`.
3. **Hex Framing**: Non-empty chunks are formatted as lowercase minimal hexadecimal length (`std::to_chars(..., 16)`), `\r\n`, raw payload bytes, and `\r\n`. Terminal framing is `0\r\n`, followed by any validated `name: value\r\n` trailer lines, and a closing `\r\n`.
4. **Trailer Validation & Repeat Preservation**: `finish()` validates every entry through a bounded `Headers` instance using `Headers::append(...)` (preserving repeated legal trailer field names in order) while rejecting CR/LF/NUL injection, invalid token names, and forbidden RFC 9110 Section 6.5.1 / RFC 7230 Section 4.1.2 trailer names (framing, routing, hop-by-hop, payload-processing, request modifiers/conditionals, authentication/cookies, and response control fields).
5. **Overflow-Safe Accounting**: All size additions check against `std::numeric_limits<std::size_t>::max()` before comparing against `ChunkOptions` limits.
