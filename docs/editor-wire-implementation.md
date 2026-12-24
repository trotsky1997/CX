# Editor Wire Framing Implementation

> Status: Source uncompiled and untested; written against `src/editor_protocol.hpp`.

## Scope

`src/editor_wire.cpp` implements `cx::editor::read_message` and `cx::editor::write_message` for `Content-Length`-framed UTF-8 JSON streams shared by LSP/TSP and DAP transports without validating JSON-RPC or DAP message envelopes.

## Reader Behavior (`read_message`)

- **Clean EOF vs. incomplete frames**: Returns `std::nullopt` only when EOF occurs before any header byte of a frame is read (and the stream is not in `bad()` state). EOF after any header byte or before all `Content-Length` payload bytes are read throws `cx::fail("editor.wire.incomplete_frame", ...)`.
- **Bounded ASCII CRLF headers**: Reads headers byte-by-byte up to `WireOptions::max_header_bytes` (covering all header lines and terminating `\r\n`). Rejects bare `\n`, `\r` not followed by `\n`, non-ASCII bytes, NUL, and disallowed control characters.
- **Header field parsing**: Requires valid HTTP token characters before `:` and trims optional horizontal whitespace around field values.
  - `Content-Length`: Case-insensitive, required, non-duplicate, parsed strictly as unsigned decimal `std::size_t` with exact pre-multiplication overflow detection (`editor.wire.content_length_overflow`), and checked against `WireOptions::max_message_bytes` before any payload buffer allocation.
  - `Content-Type`: Case-insensitive, non-duplicate when present; permits `application/vscode-jsonrpc` and `application/json` with no charset or `charset=utf-8` / `charset=utf8` (case-insensitive, optionally quoted), rejecting unsupported media types or non-UTF-8 charsets.
  - **Unknown headers**: Well-formed ASCII headers outside `Content-Length` and `Content-Type` are explicitly ignored after token/ASCII/byte-budget validation so LSP/DAP extension headers do not break framing.
- **Payload parsing**: Allocates `Content-Length` bytes only after bounds validation, reads exact byte count (chunked up to `std::streamsize::max()` if needed), rejects empty payload, and parses UTF-8 JSON via `nlohmann::json::parse` (`editor.wire.invalid_json` on parse errors).

## Writer Behavior (`write_message`)

- Serializes JSON via `Json::dump()` (UTF-8 strict mode), validates `payload.size() <= WireOptions::max_message_bytes` and header bounds, combines `"Content-Length: <n>\r\n\r\n"` and payload into a single buffer, verifies `output.good()`, performs a single `output.write(...)`, calls `output.flush()`, and checks stream error state after both write and flush.

## Error Codes

All framing/serialization errors report string codes via `cx::fail(...)` (`editor.wire.*`) without writing any bytes to `stdout`.
