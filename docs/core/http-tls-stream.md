# HTTP TLS Streaming (`cx::http`)

## Overview

`support/cx/http/tls_stream.hpp` and `support/cx/http/tls_stream_curl.cpp` provide an optional libcurl-backed HTTPS streaming client that delivers response body chunks directly to a caller-provided `std::span<const std::byte>` sink without buffering the full response body in memory.

The base HTTP module (`exchange.hpp` / `headers.hpp`) and public `tls_stream.hpp` header remain isolated from `<curl/curl.h>`, which is included privately only inside `support/cx/http/tls_stream_curl.cpp`.

## Public API

Declared in `support/cx/http/tls_stream.hpp` inside `namespace cx::http`:

- `bool tls_stream_supported() noexcept` — initializes libcurl globally (via RAII) and reports whether SSL support is compiled into libcurl.
- `Result<StreamReport, StreamError> request_tls_stream(std::string_view url, Request request, StreamWriteCallback on_chunk, TlsStreamOptions options = {}, StreamHeadCallback on_head = {})`
  - `StreamWriteCallback`: `std::function<Result<void, StreamError>(std::span<const std::byte>)>`
  - `StreamHeadCallback`: optional `std::function<Result<void, StreamError>(const StreamResponseHead&)>` invoked once the final non-`1xx` response head is complete (before the first body chunk or on completion for empty-body responses).
  - `StreamResponseHead`: owns `status`, `reason`, `version`, and `Headers` (bounded by `TlsStreamOptions::response_headers`).
  - `StreamReport`: owns `head`, `body_bytes`, `body_chunks`, `header_bytes`, and `redirect_count`.
  - `TlsStreamOptions`: reuses `TlsOptions` and `HeaderOptions` with explicit `max_request_bytes`, `max_write_bytes`, `max_response_bytes`, `max_status_line_bytes`, and `max_header_line_bytes` budgets.

## Security & Budget Guarantees

- **HTTPS-only, no downgrade**: URL validation requires `https://`, rejects embedded `@` userinfo, control characters, and invalid ports. Libcurl protocols and redirect protocols are restricted to `https`, HTTP/0.9 is disabled, and minimum TLS version is `CURL_SSLVERSION_TLSv1_2`.
- **Mandatory peer and hostname verification**: `CURLOPT_SSL_VERIFYPEER = 1L` and `CURLOPT_SSL_VERIFYHOST = 2L` are unconditionally enforced, and `CURLINFO_SSL_VERIFYRESULT` and `CURLINFO_SCHEME` are verified after transfer completion.
- **Safe defaults**: `TlsOptions::follow_redirects` defaults to `false` (`max_redirects` capped at `max_tls_redirects_cap`), and `TlsOptions::allow_env_proxy` defaults to `false` (explicitly disabling environment proxy lookup unless enabled or `proxy` is set).
- **Bounded budgets**: Enforces request body size, per-write chunk size (`max_write_bytes`), total streamed response body size (`max_response_bytes`), status/header line sizes, `HeaderOptions` field/byte limits, and cumulative cross-hop header byte budgets.
- **Safe C-callback boundary**: Header and write callbacks catch all C++ exceptions into `std::exception_ptr`, record typed `StreamError` causes, abort the transfer by returning `0`, and propagate the typed `StreamError` after `curl_easy_perform` returns.
- **Sanitized diagnostics**: `StreamError::message` avoids echoing raw URLs, credentials, headers, or payload bytes.
