# HTTP MediaType and ContentDisposition Implementation

> Status: Source delivered uncompiled and untested. Parent performs CMake, module manifest, and test integration.

## Overview

- Header: `support/cx/http/media.hpp` (`namespace cx::http`)
- Implementation: `support/cx/http/media_impl.cpp`

Provides bounded, allocation-propagating C++23 parsers, owned value types, mutators, and serializers for HTTP `MediaType` (`Content-Type` / `Accept`-style media types) and `ContentDisposition` (`Content-Disposition` fields) without network, payload, or external charset conversion dependencies.

## Grammar and Normalization

- **Tokens & Quoted Strings (RFC 9110)**:
  - `type`, `subtype`, `disposition_type`, and parameter names must be valid non-empty ASCII `token` (`1*tchar`) values and are normalized to ASCII lowercase.
  - Regular parameter values accept either `token` or `quoted-string` (ASCII `qdtext` and `\`-escaped `quoted-pair`), with case and unescaped contents preserved.
  - Non-ASCII bytes (`>= 0x80`) in raw field inputs or regular ASCII parameters are rejected.
- **Control & CRLF Rejection**:
  - Raw inputs and serialized regular values reject CR, LF, NUL, DEL (`0x7F`), and all other C0 controls (`< 0x20`, except `HTAB` when `allow_htab` is enabled) with `MediaErrorCode::control_char` and exact byte offset.
  - Decoded `ext-value` strings reject all C0 controls (`< 0x20`, including `HTAB`) and `0x7F`.
- **Bounds**:
  - `max_bytes` bounds input field length on parse and output length on serialize (`MediaErrorCode::too_many_bytes`).
  - `max_params` bounds parsed parameter count before deduplication (`MediaErrorCode::too_many_params`).

## Duplicate Parameters

`DuplicateParameterPolicy` controls handling of case-insensitively repeated parameter keys:

- `reject` (default): rejects any duplicate parameter name with `MediaErrorCode::duplicate_parameter`.
- `reject_conflicts`: ignores identical repeats and rejects differing values/languages.
- `keep_first`: keeps the first occurrence.
- `keep_last`: replaces the stored entry with the latest occurrence.
- `preserve_all`: preserves all repeated parameters in parse order.

## Content-Disposition Filenames & `filename*`

- `filename()`, `ascii_filename()`, and `ext_filename()` return `std::optional<std::string_view>` metadata strings only; values are never converted to `std::filesystem::path`, normalized for directory traversal, or checked against a filesystem.
- When both `filename` and `filename*` are present, `filename()` prefers `filename*` per RFC 6266 while keeping both entries in `parameters()`.
- Extended parameters (`ext-token` ending with `*`, including `filename*`) require strict RFC 8187 `charset "'" [language] "'" value-chars` syntax (unquoted):
  - Only `UTF-8` (case-insensitive) is supported; other valid `mime-charset` names fail with `MediaErrorCode::unsupported_charset` (no charset guessing).
  - Optional `language` is validated against RFC 5646 tag shape.
  - `value-chars` permits only `attr-char` and `%HEXDIG HEXDIG`; decoded bytes are checked for control chars and strict RFC 3629 UTF-8 validity (`invalid_percent_encoding`, `control_char`, `invalid_utf8`).
  - Setting `decode_filename_star = false` or `decode_ext_params = false` rejects extended parameters with `MediaErrorCode::unsupported_ext_param`.

## Serialization

- `MediaType::serialize` and `ContentDisposition::serialize` enforce `MediaFormatOptions::max_bytes`, validate token/UTF-8/ASCII/control invariants, escape `\` and `"` inside quoted strings, quote `filename` by default (`quote_filename = true`), and percent-encode non-`attr-char` bytes in `ext-value` (`utf-8'<lang>'<value-chars>`).
