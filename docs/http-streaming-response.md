# Owned bounded HTTP response streams

The normal serve_connection/serve_one path can send an HTTP/1.1 chunked response
without accumulating its entire payload in Response::body. The existing vector
body is still the default. An explicit Response::stream selects the owned
producer path and uses the existing send_chunked_response and ChunkEncoder.

~~~cpp
cx::http::Handler handler = [](const cx::http::Request&) {
    cx::http::Response response;
    response.stream = cx::http::ResponseStream::own(
        [part = 0u]() mutable -> cx::http::ChunkResult {
            if (part++ == 0) {
                return std::optional<std::vector<std::byte>>{
                    {std::byte{'o'}, std::byte{'n'}, std::byte{'e'}}};
            }
            return std::optional<std::vector<std::byte>>{}; // EOF
        });
    response.stream->max_producer_calls = 2; // One data result and one EOF.
    response.stream->chunk.max_chunk_bytes = 4096;
    response.stream->chunk.max_payload_bytes = 1024 * 1024;
    response.stream->chunk.max_chunks = 256;
    return response;
};
~~~

ResponseStream::own moves the callable into owned state, supporting move-only
captures such as a file reader, unique_ptr or future. The response holds that
state until sending, suppression or failure ends its scope. A borrowed pointer
or reference captured by the caller still needs its own lifetime arrangement.
Response remains copyable for existing APIs; copies of a stream made by own
share consuming state and do not replay its contents. Create a fresh producer
for each independently sent response.

## Producer and wire contract

ChunkResult is the existing expected optional vector type. A nonempty vector
is one payload chunk, an empty vector is a no-op, nullopt is EOF, and
unexpected(ProducerError) is failure. Empty vectors never write a zero-length
terminal chunk. max_producer_calls is positive and finite, includes the EOF call,
and counts empty results. At the limit the underlying producer is not called
again. Existing ChunkOptions additionally bound per-chunk size, payload bytes,
encoded bytes and nonempty chunk count.

The server sets Transfer-Encoding: chunked and forbids Content-Length on an
actual streamed body. A nonempty vector body and a stream are mutually exclusive.
A supplied Transfer-Encoding must be one chunked field; other codings or duplicate
fields are rejected before writing. The first subset requires HTTP/1.1 on both
request and response and a final status in 200..599.

The sender writes each encoded payload before asking for the next chunk. EOF
writes the existing encoder's terminal zero chunk and optional owned trailers.
ResponseStream::trailers declares the actual trailers; their names populate the
Trailer header, and the existing encoder checks their permitted names, values
and limits before any response bytes are sent. Manual Trailer metadata without
owned trailers is rejected.

ServerOptions::max_response_bytes includes the response head, chunk framing,
payload and trailers. Its socket write timeout applies throughout the send.
Producer code executes synchronously; the server does not preempt a producer
that blocks inside its own callback.

These transfer boundaries follow the chunked framing model in
[RFC 9112 section 7.1](https://www.rfc-editor.org/rfc/rfc9112.html#section-7.1).

## Bodyless responses and persistent connections

HEAD, 204 and 304 do not invoke a stream producer and do not send chunk or
terminal bytes. They retain the existing status framing rules. A HEAD or 304
response can carry an explicit representation Content-Length; an unknown
unconsumed HEAD stream does not invent Content-Length: 0. A 204 removes it.
Suppressed streams release their owned resources when the response ends.

A successful terminal chunk completes one response. Only then does the existing
bounded keep-alive loop process the next request. Normal vector and streamed
responses can alternate on the same connection, preserving order. The final
allowed response still announces Connection: close.

Producer failure or exception, a finite limit, chunk encoding error or socket
write failure returns an ExchangeError and closes the connection. The server
does not synthesize a successful terminal chunk or another error response after
partial bytes, and does not continue with a later HTTP request. Producer errors
map to handler, finite limits to limit and transport writes to write. Operation
text retains existing chunk-stream progress and producer-code detail; native
socket errors retain native_error. bad_alloc keeps the existing exception policy.
Response-owned resources unwind on each path.

This subset supplies owned HTTP/1.1 chunked sending. File/range helpers remain
their existing buffered helpers, and buffered compression filters do not become
streaming codecs. Protocol upgrade, CONNECT tunnels and informational sequences
remain outside the final-response Handler interface.

## Source and unit integration

Production changes are in support/cx/http/exchange.hpp and server_impl.cpp. The
header aggregate exposes chunk.hpp/chunk_stream.hpp before exchange.hpp for the
cx.http module. A target linking server_impl.cpp now also needs chunk_impl.cpp
and chunk_stream_impl.cpp, which the cx-http package already contains.

tests/http_streaming_response.cpp has an independent main and uses only
127.0.0.1 on a dynamically selected port. Its incrementality fixture owns a
move-only future and waits for the client to receive the first chunk before
allowing the second producer result. Other source cases cover terminal trailers,
keep-alive followed by a vector response, HEAD/204/304 suppression, exact owned
resource release, empty streams, producer errors/exceptions, finite calls/chunk
counts/payload/wire limits, conflicting framing, unsupported versions and
invalid trailers before writing.

The test needs the existing HTTP/net source closure plus chunk_impl.cpp,
chunk_stream_impl.cpp and the platform thread library. The source and fixtures
were written without compiling, running the server or executing a test runner.
