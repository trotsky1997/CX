# HTTP `multipart/form-data` Implementation

## Scope

This module implements an in-memory, bounded, non-streaming `multipart/form-data` parser and serializer in `cx::http` (`support/cx/http/multipart.hpp` and `support/cx/http/multipart_impl.cpp`).

Non-goals:
- No streaming/incremental body state machine.
- No disk I/O, filesystem path interpretation, form upload execution, or network/TLS operations.
- No JSON or external MIME/TLS dependencies.

## Public Types and API

- `Part`: `{ Headers headers; std::vector<std::byte> body; }` owning per-part HTTP headers and binary payload bytes.
- `MultipartOptions`: Bounds and policy controls (`max_total_bytes`, `max_parts`, `max_part_header_fields`, `max_part_header_bytes`, `max_total_header_bytes`, `max_part_body_bytes`, `max_total_body_bytes`, `allow_preamble`, `allow_epilogue`, `require_content_disposition`).
- `MultipartError`: Typed error enum covering boundary/header/content-disposition syntax, framing, limits, and serializer delimiter collision.
- `ContentDisposition` & `ContentDispositionParameter`: Parsed `Content-Disposition` metadata (`type`, optional `name`, optional opaque `filename`, and ordered `parameters`).
- Boundary utilities:
  - `is_valid_boundary` / `validate_boundary`: Enforces RFC 2046 `bchars` (1..70 characters, non-space trailing character).
  - `extract_boundary` / `format_content_type`: Parses and formats `multipart/form-data` `Content-Type` header values (rejecting duplicate or invalid boundaries).
- Content-Disposition utilities:
  - `parse_content_disposition`, `part_content_disposition`, `format_content_disposition`, `set_content_disposition`.
- Body codec:
  - `parse_multipart(std::span<const std::byte> body, std::string_view boundary, MultipartOptions options = {})`
  - `serialize_multipart(std::span<const Part> parts, std::string_view boundary, MultipartOptions options = {})`

## Framing and Safety Semantics

- **Legal delimiter recognition**: A delimiter (`--<boundary>` at offset 0 or `\r\n--<boundary>` thereafter) is only recognized when followed by optional linear whitespace (`' '` / `'\t'`) and `\r\n`, or by `--` plus optional linear whitespace and either `\r\n` or end-of-input. Boundary substrings elsewhere inside part payloads are preserved verbatim as binary data.
- **Per-part headers**: Parsed with strict `\r\n` line endings (rejecting bare LF, bare CR, and obs-fold) and validated through `Headers::append` alongside wire-level per-part and total header byte caps.
- **Serializer collision rejection**: `serialize_multipart` scans each `Part::body` (accounting for the preceding header-separator `\r\n` and the trailing `\r\n` before the next boundary) and fails with `MultipartError::boundary_collision` if any payload byte sequence would create a legal delimiter position in the serialized output.
- **Opaque metadata**: `ContentDisposition::filename` is preserved as raw unquoted header text and is never interpreted or normalized as a filesystem path.
