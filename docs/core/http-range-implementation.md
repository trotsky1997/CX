# HTTP Bytes Range and Content-Range Implementation

This document describes the bounded HTTP `bytes` `Range` parser, range resolver, and `Content-Range` parser/formatter implemented in `support/cx/http/range.hpp` and `support/cx/http/range_impl.cpp`.

## Scope and Boundaries

- Pure value-oriented HTTP byte-range logic in namespace `cx::http`.
- No filesystem access, no TLS, no hashing, no ETag or `If-Range` evaluation, and no access to source representation bytes.
- Header guard `#ifndef CX_HTTP_BUILDING_MODULE` around `#include "cx/core/prelude.hpp"` in `range.hpp` and `#include "cx/http/range.hpp"` in `range_impl.cpp`, matching `support/cx/http/headers.hpp`.

## Bounded `Range` Parsing (`parse_range`)

`parse_range(header_value, options)` parses an HTTP `Range` header value under `RangeOptions`:

- `max_header_bytes` (default `8192`): rejects oversized inputs with `RangeParseError::too_many_bytes`.
- `max_ranges` (default `16`): bounds the number of parsed range specs in O(`max_ranges`) and returns `RangeParseError::too_many_ranges` when exceeded.
- **Range unit handling**:
  - `range-unit` must be a non-empty HTTP `token` (`1*tchar`) immediately followed by `'='` with no surrounding whitespace.
  - `"bytes"` is matched ASCII case-insensitively.
  - Any other valid `token` unit with valid non-empty field content returns `RangeParseError::unsupported_unit`.
- **Grammar-only whitespace**:
  - Only HTTP `OWS` (`' '` `0x20` and `'\t'` `0x09`) is accepted, and only at leading/trailing field value edges and around `','` separators (`OWS "," OWS`).
  - Whitespace around `'='`, inside `first-last` or `-suffix`, or before the first element (`bytes= 0-1`) is rejected as `RangeParseError::invalid_syntax`.
  - Empty comma-separated elements (`bytes=,`, `bytes=0-1,`, `bytes=0-1, ,2-3`) are rejected as `RangeParseError::invalid_syntax`.
- **Range spec forms**:
  - Closed: `first-last` -> `ClosedByteRange{first, last}`; rejects `first > last` with `RangeParseError::invalid_range`.
  - Open: `first-` -> `OpenByteRange{first}`.
  - Suffix: `-length` -> `SuffixByteRange{length}`.
- **64-bit bounds**:
  - Unsigned integers exceeding `UINT64_MAX` return `RangeParseError::number_overflow`.

## Resolving Against `representation_size` (`resolve_ranges`, `resolve_range_spec`, `parse_and_resolve_range`)

- **Zero-length resource (`representation_size == 0`)**:
  - Every valid byte-range spec is unsatisfiable. `resolve_ranges` returns `ResolvedByteRanges` with `status == RangeSatisfaction::unsatisfiable`, `representation_size == 0`, and empty `ranges`.
- **Satisfiable vs. unsatisfiable distinction**:
  - Syntax/unit/overflow/cap failures return `RangeParseError`.
  - Syntactically valid `bytes` ranges with zero matching byte intervals return `ResolvedByteRanges` with `status == RangeSatisfaction::unsatisfiable` (appropriate for HTTP 416 with `format_unsatisfied_content_range(representation_size)`).
- **Inclusive end and `uint64_t` overflow safety**:
  - `ResolvedByteRange` records inclusive `start`, inclusive `end_inclusive` (`start <= end_inclusive < representation_size`), and `length == (end_inclusive - start) + 1`.
  - All clamping and length arithmetic operates strictly within `[0, representation_size - 1]` so even `representation_size == UINT64_MAX` or `last == UINT64_MAX` cannot overflow or underflow `std::uint64_t`.
  - `SuffixByteRange{0}` is syntactically valid and resolves to unsatisfiable.
- **Order preservation**:
  - Resolved ranges preserve exact request order; overlapping or adjacent ranges are never sorted, deduplicated, or merged.

## `Content-Range` Parsing and Formatting

- `parse_content_range(header_value, max_bytes)` enforces `max_bytes`, leading/trailing OWS only, exact `SP` (`0x20`) after `range-unit`, explicit `ContentRangeError::unsupported_unit` for non-`bytes` tokens, and `uint64_t` overflow checks.
- Supported `bytes` forms:
  - `bytes first-last/complete_length`: requires `first <= last`, `complete_length > 0`, and `last < complete_length`.
  - `bytes first-last/*`: requires `first <= last`.
  - `bytes */complete_length`: `is_unsatisfiable = true`, accepts `complete_length == 0` for zero-length resources.
  - `bytes */*` is rejected as invalid.
- `format_content_range` and `format_unsatisfied_content_range` validate invariants before formatting.
