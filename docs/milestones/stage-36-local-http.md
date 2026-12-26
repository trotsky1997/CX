# S36 - Bounded HTTP local protocol and transport

## Exact scope

The public cx/http/local_http.hpp owns bounded wire bytes and actual
request/response content; cx/http/local_http_transport.hpp uses only
the same task-owned Native loopback listener and stream. No resolver,
arbitrary IP/host destination, outbound internet, public listener,
TLS, redirect, proxy, file mapping, authentication, or generalized
HTTP server. Host is exactly localhost with optional explicit
decimal loopback port, and method GET or POST. The origin path is
slash plus zero through 31 ASCII letters/digits/underscore/hyphen
(a single local route segment, no percent decoding or traversal).
GET is empty-body only. Response status lines are precisely 200 OK,
400 Bad Request, 404 Not Found and 413 Content Too Large.

The wire limit is 256 bytes, header section 192 bytes, line 96 bytes,
body 64 bytes. HTTP/1.1 with exact CRLF, one Host for requests and
none for responses, exactly one Content-Length and Connection: close
are required. Header names and close token are ASCII case-insensitive,
values have one separating space. Content-Length is canonical
decimal, checked before arithmetic can overflow; lengths >64 are
too_large. Missing, duplicate, malformed or ambiguous length/framing
is rejected. Unsupported transfer encoding and unknown headers,
non-local Host, unsupported versions/methods/status, folding and
line controls are rejected rather than interpreted as a more general
protocol. Body is binary octets including NUL; no Unicode decoding,
sentinel body or inferred length. A complete frame accompanied by
trailing bytes in the same supplied wire/chunk is rejected; a
connection is used for one request and one response, not pipelining.
The decoder cannot claim to have inspected future bytes that were not
received. Caller closes the ordinary successful one-message session.

The incremental decoder keeps one bounded header line and owned
message candidate. It never reparses a partial chunk. Each accepted
fed byte is counted once; work includes first offending byte,
separate header/body bytes and observed header lines. Truncation
retains incomplete and first missing offset; malformed/unsupported
status has exact offset. A candidate is copied to public output only
after complete framing. Serializer validates path/status/method/body
and builds a separate bounded frame before replacing output.
There is no dynamic allocation, retained raw view or recursive parse.

The explicit adapter chunks the wire through lane3 ByteBuffer
partial read/write, advancing only by actual positive transfers;
each successful continued operation consumes at least one byte.
No retry on timeout/would-block/cancel/error. Actual receive feeds
chunks directly, closes the one-message stream on malformed,
incomplete EOF or transport error, and retains the old caller
message. Reports actual transferred bytes, socket calls/waits and
I/O calls, closure and parser work; timeout is bounded per call,
not a claimed absolute end-to-end deadline. The bounded frame
gives a fixed maximum progress budget, independent of public network
input. Genuine ordinary Native and selected network archive only,
not a broad Strict external-call or arbitrary network proof.

Primary standard framing references: [RFC 9112 sections 2, 5, 6](https://www.rfc-editor.org/rfc/rfc9112.html)
and [RFC 9110 HTTP Semantics](https://www.rfc-editor.org/rfc/rfc9110.html).
This is a deliberately restricted local profile, not full RFC compliance.

## Independent evidence

Actual ordinary Native fixture binds only its own ephemeral
loopback listener, connects through that live listener, and exchanges
a POST /echo binary body of three bytes, including NUL and 255, in
real bounded chunks. Internal local service validates port/header/
body and returns an exact binary echo; actual client checks status,
values, transferred counts and one-byte-per-parser-examined work.
A second real owned local pair sends a deliberately incomplete body
and shuts down its write side; adapter must reject incomplete EOF,
close receiver, and preserve prior decoded request. Pure controlled
invalid header length, duplicate header and transfer-encoding
fixtures are never sent outside this process. A separate normal host
reference unit verifies one-byte fragmentation, canonical
serialization, nine malformed/unsupported/incomplete/trailing
framing cases and transactional output, not Native evidence.

Actual shared candidate process measurements pending. No guessed
throughput or full Strict claim.
