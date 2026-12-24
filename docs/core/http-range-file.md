# `cx::http::range_file_response`

Header-only optional filesystem helper in `support/cx/http/range_file.hpp` that composes `support/cx/http/range.hpp` and `support/cx/http/file.hpp` to build ordinary `GET` HTTP responses for a caller-selected `cx::fs::FileRef`.

## API Summary

- `range_file_response(const fs::FileRef& file, std::optional<std::string_view> range_header, RangeFileOptions options = {})`
- `range_file_response(const fs::FileRef& file, const Headers& request_headers, RangeFileOptions options = {})`
- `range_file_response(const fs::FileRef& file, RangeFileOptions options = {})`

## Behavior

1. **Absent `Range` header** (`std::nullopt` or no `Range` entry in `Headers`): delegates to `file_response` and returns `200 OK` with `Content-Type` and `Content-Length`.
2. **Single satisfiable `bytes` range**: parses and resolves the range against the bounded file representation size, slices the materialized body, and returns `206 Partial Content` with:
   - `Content-Type`: `options.content_type`
   - `Content-Range`: `bytes <start>-<end_inclusive>/<representation_size>` (via `format_content_range`)
   - `Content-Length`: sliced byte length
3. **Unsatisfiable `bytes` range** (including any byte range against a `0`-byte file): returns `416 Range Not Satisfiable` with an empty body, `Content-Length: 0`, `Content-Range: bytes */<representation_size>` (via `format_unsatisfied_content_range`), and removes `Content-Type` after `file_response` validation.
4. **Multiple ranges** (`ByteRangeSet::specs.size() > 1` or more than one `Range` header field in `Headers`): controlled by `RangeFileOptions::multiple_ranges` (`MultiRangePolicy`):
   - `MultiRangePolicy::reject` (default): returns `RangeFilePolicyError::multiple_ranges_unsupported` or `RangeFilePolicyError::multiple_range_headers_unsupported`.
   - `MultiRangePolicy::ignore_to_full_response`: ignores `Range` and returns the normal `200 OK` full response.
5. **Optional `Accept-Ranges`**: when `RangeFileOptions::advertise_accept_ranges` is `true` (default `false`), sets `Accept-Ranges: bytes` on `200`, `206`, and `416` responses.

## Limits and Typed Errors

- `RangeFileOptions::read` (`io::ReadOptions`) bounds file materialization in `file_response`.
- `RangeFileOptions::range` (`RangeOptions`) bounds `Range` header size (`max_header_bytes`) and spec count (`max_ranges`) in `parse_range`.
- `RangeFileError` retains all underlying typed errors without erasure:
  - `fs::ContentError`
  - `HeaderError`
  - `RangeParseError`
  - `RangeResolveError`
  - `ContentRangeError`
  - `RangeFilePolicyError`

## Limitations and Non-Goals

- **Materialized bounded read**: `file_response` reads the bounded file bytes into memory before slicing; this helper does not perform ranged or seek-based OS file I/O.
- **Ordinary `GET` only**: callers are responsible for method selection (`GET`), conditional headers (`If-Range`, `If-None-Match`, `If-Modified-Since`), and `HEAD` body suppression.
- **No routing or metadata guarantees**: no URL-to-filesystem mapping, MIME inference, hashes, ETags, `multipart/byteranges`, snapshot isolation, or durability guarantees.
