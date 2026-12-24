# Bounded sequential HTTP connections

The existing synchronous HTTP exchange can serve several requests on one
accepted TCP stream. It uses the same request-head parser, body decoder,
response serializer and socket read/write methods as the single-request path.

Set the positive request limit explicitly:

~~~cpp
cx::http::ServerOptions options;
options.max_requests_per_connection = 16;
options.read_timeout = std::chrono::seconds(5);
options.write_timeout = std::chrono::seconds(5);

auto result = cx::http::serve_one(listener, handler, options);
// Already accepted streams use serve_connection(std::move(stream), handler, options).
~~~

The default limit is one. Zero returns a limit error before request processing,
and serve_one rejects it before accepting a connection. The final permitted
response advertises Connection: close even if the handler or client requested
keep-alive. The existing serve_many iteration/connection accounting is unchanged;
this option changes how many messages one serve_one connection can serve.

Connection persistence follows the HTTP version and Connection token list:
HTTP/1.1 normally permits persistence; HTTP/1.0 needs an explicit keep-alive
token. A close token wins across comma lists and repeated fields, independently
of spelling case. A handler response can also select close. The serializer emits
one canonical Connection field and retains its existing Content-Length and
HEAD/204/304 body rules. These decisions follow the persistence model in
[RFC 9112 section 9.3](https://www.rfc-editor.org/rfc/rfc9112.html#section-9.3).

## Message boundaries

A connection owns one bounded read buffer. The existing parse_request_head
consumed count removes only the current head. BodyDecoder::feed removes only its
reported consumed bytes. No-body requests, zero/fixed Content-Length requests,
chunked data and the complete chunked trailer terminator therefore leave any
next request bytes available for the next iteration.

The handler runs only after its complete request body has been decoded. The
entire response head and permitted body are written before another request is
processed. Already received consecutive requests are handled in that order,
under the same finite request limit. This is sequential processing, with no
parallel request execution, response reordering or unbounded pipeline queue.
When a close decision is made, remaining bytes are discarded and no further
handler is invoked.

Each message retains the existing head, decoded body, chunk/trailer and response
limits. Request framing errors return the existing typed error and close the
stream; an incomplete next request is never treated as a fresh connection.

## EOF, timeout and unsupported exchanges

EOF at an empty request boundary after a successful response ends the connection
successfully. EOF before the first request or during a head/fixed/chunked body
returns early_eof. A known final EOF also prevents advertising another reusable
response when no buffered next request remains.

Configured socket timeouts apply to the whole connection, including subsequent
idle request reads. Timeout/read/write failures return their existing exchange
category, operation and native error; an idle timeout is not reported as a
completed HTTP request. The options are socket operation timeouts, not a total
connection deadline. On a successful close decision the stream shuts down its
write side and closes; all error paths retain the close guard.

The final-response Handler interface does not implement informational response
sequences, protocol upgrade or CONNECT tunnels. Returning a 1xx response or a
successful CONNECT response gives an explicit handler error and closes rather
than interpreting tunnel or upgraded bytes as more HTTP requests. Outgoing
chunked streaming now uses the explicit owned ResponseStream described in
http-streaming-response.md. Expect: 100-continue negotiation and concurrent
pipelines remain separate capabilities.

## Unit source

tests/http_keep_alive.cpp binds only 127.0.0.1 at an operating-system-selected
port. Its independent main covers real sequential round trips, queued no-body,
fixed and chunked requests with following bytes, response order, request caps,
default close, repeated Connection fields, HTTP/1.0 opt-in, handler close,
HEAD/204/304 framing, clean boundary EOF, partial next head/body EOF, idle read
timeout, invalid connection tokens and handler/upgrade/tunnel errors.

The new source uses the same HTTP/network runtime closure as the existing
http_serve_connection unit, plus the platform thread library. No new production
source is required. Source and unit cases were written without compiling or
executing the HTTP server, network fixture or test runner.
