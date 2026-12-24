# HTTP TLS Client (`request_tls`) Design Notes

> Status: Source authored uncompiled and untested; parent CMake integration wires optional `libcurl` linking.

## Public Interface

- Header: `support/cx/http/tls.hpp` (independent of `<curl/curl.h>` and all libcurl types).
- Implementation: `support/cx/http/tls_curl.cpp`.
- Types in `namespace cx::http`:
  - `TlsOptions`: optional `ca_bundle` (`std::filesystem::path`), bounded `connect_timeout` (default 10 s) and `total_timeout` (default 30 s), `follow_redirects` (default `false`), `max_redirects` (default `5`, capped at `max_tls_redirects_cap = 10`), optional `proxy`, and `allow_env_proxy` (default `false`).
  - `TlsClientOptions`: composes `ClientOptions`, `TlsOptions`, `HeaderOptions response_headers`, `max_response_bytes` (default 16 MiB), and `max_status_line_bytes` (default 8 KiB).
  - `tls_supported()`: ensures global curl initialization and reports readiness.
  - `request_tls(const Url&, Request, TlsClientOptions = {})`: synchronous HTTPS-only request returning `Result<Response, ExchangeError>`.

## Security and Protocol Guarantees

- **HTTPS-only, no downgrade**: rejects any `Url` where `!url.secure()` or scheme is not case-insensitively `https`; validates host/port and origin-form `Request::target`; configures `CURLOPT_PROTOCOLS_STR`/`CURLOPT_REDIR_PROTOCOLS_STR` (or `CURLPROTO_HTTPS` on libcurl < 7.85.0) to `https` only.
- **Certificate and TLS enforcement**: unconditionally sets `CURLOPT_SSL_VERIFYPEER = 1L`, `CURLOPT_SSL_VERIFYHOST = 2L`, and `CURLOPT_SSLVERSION = CURL_SSLVERSION_TLSv1_2` (TLS 1.2 or higher). Uses default system/curl CA trust unless `ca_bundle` is supplied (`CURLOPT_CAINFO`).
- **Redirects and proxies**: redirects are off by default (`CURLOPT_FOLLOWLOCATION = 0L`, `CURLOPT_MAXREDIRS = 0L`). When enabled, `max_redirects` is bounded by `max_tls_redirects_cap` and redirects remain restricted to HTTPS. Proxies are disabled by default via `CURLOPT_PROXY = ""` unless `proxy` is explicitly set or `allow_env_proxy` is enabled.
- **Redacted typed errors**: `ExchangeError::operation` uses fixed operation identifiers and `native_error` carries numeric `CURLcode`; URLs, proxy strings, headers, and credentials are never included.

## Ownership, Callbacks, and Lifetime

- **Global and handle lifetime**: `curl_global_init(CURL_GLOBAL_DEFAULT)` is guarded by a function-local static RAII wrapper (`CurlGlobalGuard`) with `curl_global_cleanup()` on destruction. `EasyGuard` and `SlistGuard` release `CURL*` and `curl_slist*` on every exit path.
- **Request body**: `Request::body` (`std::vector<std::byte>`) uses binary-safe `.size()` semantics via `CURLOPT_READFUNCTION`, `CURLOPT_SEEKFUNCTION` (for 307/308 redirects), and `CURLOPT_INFILESIZE_LARGE`, bounded by `ClientOptions::max_request_bytes`. Embedded NUL/control characters in string metadata (method, target, headers, proxy, CA path) are rejected.
- **Response headers and body**: `CURLOPT_HEADERFUNCTION` line-buffers partial chunks, parses status lines (preserving `status`, `reason`, and `version`), resets collected `Headers` on each new `HTTP/` status block (discarding `1xx` interim responses and intermediate redirect hops while enforcing cumulative header byte bounds), and verifies a final non-`1xx` status block completed before returning `Response`. `CURLOPT_WRITEFUNCTION` appends body bytes up to `max_response_bytes`.
- **HTTP version metadata**: leaves libcurl free to negotiate protocol versions without promising HTTP/2, then records the actual negotiated version from `CURLINFO_HTTP_VERSION` when supported.
