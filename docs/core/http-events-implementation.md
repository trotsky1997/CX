# HTTP Server-Sent Events Implementation

## Overview

Implements incremental, bounded Server-Sent Events (SSE) parsing and serialization in namespace `cx::http`:

- Header: `support/cx/http/events.hpp`
- Implementation: `support/cx/http/events_impl.cpp`

No network I/O, threads, JSON dependencies, or global event loops are used.

## Data Model and Error Reporting

- `cx::http::Event` owns `event` (`std::string`), `id` (`std::string`), `data` (`std::string`), and `retry` (`std::optional<std::uint64_t>`).
- `cx::http::EventError` is a fixed-size value error type modeled after `cx::TextError` with `domain()` (`"cx.http.events"`), `code()`, `kind()`, `operation_id()`, `operation()`, `byte_offset()` (exact stream or field byte offset), and `chunk_offset()` (offset within the failing `feed()` chunk).
- Errors never echo caller payload bytes.

## Incremental Parser (`EventParser`)

`EventParser::feed(cx::Bytes)` processes arbitrary byte chunks across:

- **UTF-8 boundaries**: Strict RFC 3629 / Unicode scalar validation buffers incomplete 2- to 4-byte UTF-8 sequences across chunks and reports `invalid_utf8` at the start byte offset of the invalid or truncated sequence.
- **Leading BOM**: Strips a single leading `U+FEFF` (`0xEF 0xBB 0xBF`) even when split across chunks.
- **Line endings**: Supports `LF`, `CR`, and `CRLF` (`pending_cr_` swallows the `LF` of a split `CR`/`LF` pair without delaying dispatch on `CR`).
- **SSE field rules**:
  - Comment lines starting with `:` are ignored.
  - Lines are split on the first `:` (or treated as field name with empty value when no `:` is present), stripping at most one leading ASCII space `' '` from the value.
  - `data` lines append `value + '\n'` to the event data buffer; on blank-line dispatch, one trailing `'\n'` is stripped. Blank lines with an empty data buffer reset the pending event type and retry without dispatching an event.
  - `event` defaults to `"message"` on dispatch when omitted or empty.
  - `id` updates `last_event_id` (and persists across events) unless the value contains `U+0000` NUL, in which case the `id` field is ignored.
  - `retry` accepts non-empty ASCII decimal integers fitting in `std::uint64_t`, updating both `EventParser::retry_ms()` and the pending per-event `Event::retry`; malformed or overflowing `retry` values are ignored.
- **EOF (`finish()`)**: Fails with `invalid_utf8` if a multi-byte UTF-8 sequence is truncated at EOF; otherwise discards any unterminated line or incomplete event block without inventing a completed event, while keeping all previously queued events and persisted `last_event_id()` / `retry_ms()` intact.

## Boundedness and Partial-State Preservation

`ParserConfig` configures:

- `max_line_bytes` (default 64 KiB)
- `max_event_bytes` (default 1 MiB, bounding combined `event`, logical `data`, and `id` payload bytes)
- `max_event_fields` (default 65,536 non-comment field lines per event block)
- `max_queue_events` (default 1,024 queued events)
- `max_queue_bytes` (default 4 MiB queued `Event` string payload bytes)

Queue-cap errors (`queue_events_exceeded`, `queue_bytes_exceeded`) are checked before consuming the blank-line terminator or clearing partial event buffers, so callers can drain `pop_event()` / `take_events()` and resume feeding from `chunk.subspan(err.chunk_offset())` with zero loss of queued events or partial state. Protocol/line/event errors transition the parser to a faulted state while keeping already-queued events and partial buffers intact until `reset()`.

## Serializer (`serialize_event`, `serialize_event_into`)

- Validates UTF-8 across `event`, `id`, and `data` via `cx::detail::find_first_invalid_utf8`.
- Rejects C0 controls (`0x00..0x1F`, including `\r`, `\n`, `\0`), `DEL` (`0x7F`), C1 controls (`U+0080..U+009F`), and Unicode line/paragraph separators (`U+2028`, `U+2029`) in `event` and `id`.
- Rejects raw `\r` in `data` to prevent SSE line injection (since SSE `data` lines only join on `\n`).
- Emits `event:`, `id:`, `retry:`, multiline `data: ...` lines (at least one `data: \n` even when `data` is empty), and the terminating blank line `\n`.
- Computes exact output byte length before appending and rejects outputs exceeding `SerializerConfig::max_output_bytes` without modifying the destination string.

## Status

Source authored under `CX_HTTP_BUILDING_MODULE` / ordinary C++23 header-plus-implementation conventions; uncompiled and untested in this session.
