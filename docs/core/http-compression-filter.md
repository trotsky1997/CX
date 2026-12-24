# HTTP Compression Filter Middleware (`cx::http`)

Header: `support/cx/http/compression_filter.hpp`

## Overview

`compression_filter.hpp` provides an optional, header-only `cx::http::Handler` middleware and response filter that composes `cx::http::gzip_encode` from `support/cx/http/compression.hpp`.

Compression is strictly opt-in:
- `serve_one` and `Handler` do not enable compression automatically.
- Callers wrap an explicit `Handler` via `compression_filter(handler, options)` or invoke `apply_compression_filter` directly.
- Clients must explicitly advertise acceptable coding support via `Accept-Encoding`.

## Dependencies

- `support/cx/http/compression.hpp` (optional zlib-backed codec target)
- `support/cx/http/exchange.hpp` (`Request`, `Response`, `Handler`, `Headers`)

## Public API

- `CodecFailurePolicy`: `fail_response` (default) or `identity_fallback`.
- `CompressionFailureKind`: `codec_error`, `client_rejected_identity`, `body_limit_exceeded`.
- `CompressionFailure`: typed failure record (`kind`, `optional<CompressionErrorCode>`).
- `CompressionFilterOptions`:
  - `enabled` (`true`): allows disabling the wrapper cleanly while preserving opt-in structure.
  - `codec` (`CompressionOptions{}`): forwarded directly to `gzip_encode` (bounds materialized body sizes via `max_input` and `max_output`, default 16 MiB each, and `chunk_bytes`, default 16 KiB).
  - `min_body_bytes` (`1`): skips compression for bodies smaller than the threshold (empty bodies by default).
  - `allow_wildcard` (`true`): allows `Accept-Encoding: *` to match `gzip` when `gzip` is not explicitly listed.
  - `only_if_smaller` (`false`): keeps original body when `gzip` output is not strictly smaller and client allows `identity`.
  - `reject_unacceptable_identity` (`false`): when true, returns `406 Not Acceptable` if neither `gzip` nor `identity` is acceptable.
  - `failure_policy` (`CodecFailurePolicy::fail_response`): controls codec failure behavior.
  - `failure_status` (`500`), `failure_reason` (`"Internal Server Error"`), `failure_body` (`"compression failed\n"`): fixed server error response used on codec failure without fallback.
  - `on_failure`: optional observer callback receiving `const CompressionFailure&`.
- `negotiate_accept_encoding(const Headers&, bool allow_wildcard = true)`
- `apply_compression_filter_detailed(const Request&, Response, const CompressionFilterOptions& = {})`
- `apply_compression_filter(const Request&, Response, const CompressionFilterOptions& = {})`
- `compression_filter(Handler, CompressionFilterOptions = {})`

## Negotiation and Protocol Behavior

1. **Conservative `Accept-Encoding` negotiation**:
   - Missing or empty `Accept-Encoding`: does not compress (`use_gzip = false`, `identity_allowed = true`).
   - `qvalue` parsing follows RFC 9110 (`0`..`1` with up to 3 fractional digits). Malformed `q` values or unknown parameters are conservatively treated as `q=0`.
   - `q=0` disables the matching coding (`gzip;q=0`, `identity;q=0`, `*;q=0`).
   - Explicit `gzip` or `identity` entries override wildcard `*`.
   - Duplicate entries for the same coding conservatively use the minimum `q` value.
   - If explicit `identity` (or `*` when `identity` is absent) has a strictly higher `q` than `gzip`, `identity` is chosen.
2. **`Vary: Accept-Encoding`**:
   - Maintained on negotiated responses (including `HEAD`, `304`, uncompressed `identity` responses, and compressed responses).
   - Preserves existing `Vary` header tokens without duplicating `Accept-Encoding`, and leaves `Vary: *` untouched.
3. **Skipped responses**:
   - Existing `Content-Encoding` header (any value): response and headers are preserved untouched.
   - `HEAD` requests and no-body statuses (`1xx`, `204`, `205`, `304`): body is never compressed.
   - Bodies smaller than `min_body_bytes` (including 0-byte bodies by default): not compressed.
4. **`Content-Length` accuracy**:
   - When compressed, `Content-Encoding` is set to `gzip` and `Content-Length` is updated to the exact compressed `response.body.size()`.
5. **Bounded materialized body & failure handling**:
   - `response.body` is materialized in memory and bounded by `options.codec.max_input` before encoding and `options.codec.max_output` during `gzip_encode`.
   - On codec failure (limit exceeded or codec error):
     - Original response and body are preserved **only** if `failure_policy == CodecFailurePolicy::identity_fallback` **and** the client allows `identity` (not `identity;q=0` or `*;q=0`).
     - Otherwise, returns a fixed `5xx` `Response` (`failure_status`, `failure_reason`, `failure_body`) with exact `Content-Length` and `Vary: Accept-Encoding`, without exposing internal `CompressionError::operation`, `native_error`, or exception text (`std::bad_alloc` propagates).

## Non-Goals

- No ETag rewriting or hash computation.
- No TLS implementation or automatic BREACH/secrets heuristics.
- No response caching or streaming compression.

## Example

```cpp
#include <cx/http/compression_filter.hpp>

cx::http::Handler make_handler() {
    cx::http::Handler base = [](const cx::http::Request&) {
        cx::http::Response resp;
        // populate resp.body ...
        return resp;
    };

    cx::http::CompressionFilterOptions opts;
    opts.failure_policy = cx::http::CodecFailurePolicy::identity_fallback;
    opts.codec.max_input = 4u * 1024u * 1024u;
    opts.codec.max_output = 4u * 1024u * 1024u;
    return cx::http::compression_filter(std::move(base), std::move(opts));
}
```
