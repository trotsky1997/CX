# HTTP/1.1 Client Implementation Notes

> [!WARNING]
> Source-only handoff: `support/cx/http/client_impl.cpp` has not been compiled or executed yet.

## Overview

`cx::http::request(const Url&, Request, ClientOptions)` in `support/cx/http/client_impl.cpp` implements a single synchronous blocking HTTP/1.1 request/response exchange.

## Implemented Behavior

- **TLS / Scheme policy**: Rejects `https` (`url.secure()` or `https` scheme) with `ExchangeErrorCode::unsupported_tls` before DNS resolution or TCP connect. Non-`http` schemes fail with `ExchangeErrorCode::invalid_request`. Never downgrades TLS, follows redirects, or retries.
- **Authoritative URL & header normalization**: Uses `url.request_target()`, normalized `url.host()` (bracketed IPv6 in `Host` and numeric endpoint formatting; unbracketed for `net::resolve`), and `url.port()`. Rejects `CONNECT`, non-`HTTP/1.1` versions, `Upgrade`, and `Connection: upgrade`. Strips `Transfer-Encoding` and `TE`, forces `Connection: close`, and sets coherent `Content-Length` bounded by `ClientOptions::max_request_bytes`.
- **Endpoints & RAII socket**: Parses numeric IPv4/IPv6 endpoints via `net::Endpoint::parse` before falling back to `net::resolve`. Attempts returned endpoints sequentially, propagating the last native `NetError` on failure. `net::TcpStream` closes via RAII on all exit paths.
- **Writes & bounded reads**: Performs full partial-write loops with zero-write failure detection. Accumulates response heads incrementally within `HeadOptions::max_head_bytes`, rejects `101 Switching Protocols`, caps `1xx` interim responses at 16, preserves unconsumed bytes across head/body boundaries without overread assumptions, and decodes the final body via `BodyDecoder::feed` (including `EOF` and `HEAD`/`204`/`304` empty-body semantics).

## Limitations

- Synchronous blocking I/O only: no per-operation deadlines, timeouts, or async cancellation.
- Untested and uncompiled source pending parent CMake/build integration.
