# HTTP/1.1 Chunked Response Streaming (`cx::http::send_chunked_response`)

> Status: source authored; uncompiled and untested.

## Overview

`support/cx/http/chunk_stream.hpp` and `support/cx/http/chunk_stream_impl.cpp` provide synchronous, blocking composition over:

- `cx::http::serialize_response_head` (`support/cx/http/codec.hpp`)
- `cx::http::ChunkEncoder` (`support/cx/http/chunk.hpp`)
- `cx::net::TcpStream::write_some` (`support/cx/net/tcp.hpp`)

Each chunk produced by the caller is encoded and written immediately to `TcpStream` without buffering the full response body in memory.

## Ownership and Execution Model

- **Synchronous blocking I/O**: `send_chunked_response` runs entirely on the caller's thread using blocking `TcpStream::write_some` calls.
- **No hidden threads or async claims**: No worker threads, hidden buffers, or TLS state are created.
- **Caller-owned lifetimes**: The caller owns `TcpStream` and the producer callable for the duration of the call. `send_chunked_response` never closes or shuts down the stream.

## Producer Contract

Callers may pass either a `cx::http::ChunkProducer` (`std::function<ChunkResult()>`) or any callable matching `cx::http::ChunkProducerLike` (including move-only callables and callables returning `Result<std::optional<std::vector<std::byte>>, E>` for custom error types):

- Returning `std::vector<std::byte>` (non-empty) encodes and streams that chunk immediately.
- Returning an empty `std::vector<std::byte>` is treated as a no-op via `ChunkEncoder::write_chunk({})` (guarded by `ChunkStreamOptions::max_empty_chunks` to prevent non-terminating loops).
- Returning `std::nullopt` signals EOF, triggers `ChunkEncoder::finish(options.trailers)`, and writes the terminal `0\r\n` chunk (plus optional trailers).
- Returning an error `E` aborts streaming and reports `ChunkStreamErrorCode::producer_failed` with the producer error and partial bytes already written.

## Status, HEAD, and Framing Rules

- **Payload-permitting statuses** (valid `100..599` excluding `1xx`, `204`, `304`):
  - Requires HTTP/1.1 (`HTTP/1.0`, `HTTP/2*`, and `HTTP/3*` are rejected with `ChunkStreamErrorCode::invalid_framing`).
  - Rejects non-`chunked` or duplicate `Transfer-Encoding` headers already present on `ResponseHead`.
  - Removes any existing `Content-Length` headers (case-insensitive) and sets `Transfer-Encoding: chunked`.
  - If `ChunkStreamOptions::head_request` is `false`, streams chunks from the producer followed by the terminal chunk and `options.trailers`.
  - If `ChunkStreamOptions::head_request` is `true`, sends only the serialized head (with `Transfer-Encoding: chunked` and no `Content-Length`); the producer is not called and no chunk payload or trailers are written.
- **Payload-forbidding statuses** (`1xx`, `204`, `304`):
  - Does **not** set `Transfer-Encoding: chunked` and does **not** remove `Content-Length` (preserving valid `304` `Content-Length` metadata).
  - Rejects any pre-existing `Transfer-Encoding` header (and `Content-Length` on `1xx`/`204`) with `ChunkStreamErrorCode::invalid_framing`.
  - Does not invoke the producer and writes no chunk payload or trailers.
- **Validation before socket writes**: Response head serialization (`serialize_response_head`), `HeadOptions::max_head_bytes`, and trailer validation (`ChunkEncoder::finish`) are all checked before writing any bytes to `TcpStream`.

## Write Loop, Limits, and Partial Progress Errors

- **Partial writes**: Every buffer (`head`, each encoded chunk, and the terminal chunk) is written in a loop advancing across partial `write_some` returns until all bytes are sent.
- **Zero writes**: A `0`-byte return from `write_some` on a non-empty span fails with `ChunkStreamErrorCode::zero_write` once `consecutive_zero_writes >= options.max_zero_writes` (default `0`, failing immediately on zero-byte progress).
- **Limits**:
  - `ChunkOptions` enforces `max_chunk_bytes`, `max_payload_bytes`, `max_encoded_bytes`, `max_chunks`, `max_trailer_fields`, and `max_trailer_bytes`.
  - `ChunkStreamOptions::head.max_head_bytes` caps the serialized response head when non-zero.
  - `ChunkStreamOptions::max_total_bytes` caps total wire bytes (`head` + encoded chunks + terminal chunk/trailers) when non-zero.
- **Partial-byte accounting on error**: `ChunkStreamError` records `wire_bytes_sent`, `head_bytes_sent`, `payload_bytes_sent`, `chunks_encoded`, `chunks_sent`, and `head_sent`, and embeds the sent-byte summary into `ChunkStreamError::message`.
