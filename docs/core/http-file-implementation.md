# HTTP File Response Adapter (`cx/http/file.hpp`)

> Status: Uncompiled source specification and header-only implementation.

## Overview

`support/cx/http/file.hpp` provides an optional, header-only adapter `cx::http::file_response` that constructs a `cx::http::Response` from a caller-selected `cx::fs::FileRef`.

The `cx::fs` dependency is isolated to `<cx/http/file.hpp>` so base HTTP headers (`<cx/http/exchange.hpp>` and `<cx/http.hpp>`) do not depend on filesystem APIs.

## Public API (`namespace cx::http`)

- `FileResponseOptions`
  - `unsigned status = 200`
  - `std::string reason = "OK"`
  - `std::string content_type = "application/octet-stream"`
  - `io::ReadOptions read{}`
- `FileResponseError`
  - `std::variant<fs::ContentError, HeaderError>`
- `file_response(const fs::FileRef& file, FileResponseOptions options = {}) -> Result<Response, FileResponseError>`

## Design & Guarantees

1. **Caller-selected `FileRef` only**: `file_response` accepts only `const fs::FileRef&`. It never parses URLs, request targets, or routes into paths, never traverses directories, and never serves directory listings.
2. **Bounded read & owned body**: Uses `FileRef::bytes(options.read)` to perform a synchronous bounded read via `io::read_bytes` and copies/moves the resulting bytes into `Response::body` (`std::vector<std::byte>`). Allocation exceptions propagate.
3. **Explicit `Content-Type` & coherent `Content-Length`**: Uses `options.content_type` (defaulting to `"application/octet-stream"`) without extension-based MIME inference or content sniffing, and sets `Content-Length` from `response.body.size()` after body population.
4. **Lossless typed errors**: Preserves full `fs::ContentError` (open, read, or close failure metadata) and `HeaderError` in `FileResponseError`.
5. **No unsupported guarantees**: Does not compute hashes or `ETag`s, does not emit `Last-Modified` proofs, does not claim durable or atomic snapshot reads against concurrent external writers, and performs no filesystem writes or network I/O.
6. **No metadata-only `HEAD` optimization**: `cx::fs::FileRef` (in `support/cx/fs/ref.hpp`) exposes only `path()`, `bytes(io::ReadOptions)`, and `text(io::ReadOptions)` and provides no metadata-only size query without reading file contents. Accordingly, no `HEAD` metadata-only special path is implemented or claimed.

## Integration Notes

The definitions of `<cx/http/headers.hpp>` (`Headers` mutator API and `HeaderError`) and `<cx/core/read.hpp>` (`Buffer` accessor API and `io::ReadOptions` fields) were not supplied in this batch context. `support/cx/http/file.hpp` uses C++23 `if constexpr (requires ...)` helpers (`detail::copy_owned_bytes` and `detail::set_header`) to bind against standard `Buffer` byte-view accessors and `Headers` mutators (`set`, `append`, or `add`) without inventing fixed unverified method names. Parent integration should compile against the repository headers and verify both bindings.
