# HTTP Server Primitive (`serve_one`)

> **Note:** Source-only implementation; not compiled, linked, or tested in this environment.

`cx::http::serve_one` in `support/cx/http/server_impl.cpp` implements a blocking, single-connection, single-request HTTP/1.x primitive:

```cpp
Result<void, ExchangeError> serve_one(
    net::Listener& listener,
    const Handler& handler,
    ServerOptions options = {});
```

## Behavior

- **Validation & Accept:** Validates `handler` and non-zero `ServerOptions` limits (`read_chunk_bytes`, `head.max_head_bytes`, `head.max_line_bytes`, `max_response_bytes`) before calling `listener.accept()`. `listener` remains owned by the caller and is never closed by `serve_one`.
- **Connection Lifetime:** An RAII guard closes the accepted `net::TcpStream` on every return path and exception exit.
- **Incremental Request Decode:** Reads up to `min(read_chunk_bytes, max_head_bytes - buffered)` while parsing the request head with `parse_request_head`, distinguishing incomplete-head `early_eof` from `max_head_bytes` limit errors. Decodes `Framing::none`, `Framing::content_length`, `Framing::chunked`, and `Framing::close_delimited` via `BodyDecoder`, stopping immediately once the single request completes without reading further or retaining pipelined traffic.
- **Handler Exceptions:** `std::bad_alloc` propagates so memory exhaustion follows the core allocation policy. Any other `std::exception` or non-standard exception thrown by `handler` is caught and returned as `ExchangeError{ExchangeErrorCode::handler, ...}`.
- **Response Serialization & Write:** Forbids `Transfer-Encoding` on owned fixed-body responses, enforces coherent `Content-Length` and `Connection: close`, omits response payloads for `HEAD` and status codes `1xx`, `204`, and `304` (and omits `Content-Length` on `1xx`/`204`), checks `max_response_bytes`, and loops on short writes while treating zero-byte `write_some` results as `ExchangeErrorCode::write`.

## Limitations

- Single blocking connection and single request per call; no keep-alive reuse, pipelining, async I/O, or worker pooling.
- Plain TCP only (no TLS, authentication, directory serving, remote administration, or process execution).
- Untested source awaiting integration and test execution.
