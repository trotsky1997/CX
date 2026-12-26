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

Actual first-candidate ordinary Native HTTP gate passed 3/3 in
0.147157113 s. Actual Course object compile 36.509583 ms, internal
link 5.618618 ms and execution return 42 in 2.514615 ms. Validated
actual internal link accepted 3 objects, 2 archive inputs, 3 decoded
and 1 selected archive member, 469 relocations, and a 24576-byte
executable. Native runtime requests=3/hits=1/built=2, core=1/EH=1.
Regular SDK runtime archive decoded2 selected0; explicitly selected
loopback network archive decoded1 selected1. No external endpoint
or Hosted compiler is involved.

Execution success requires actual loopback request/response binary
three-byte echo including NUL/255, actual transferred byte totals
equal to the serialized frame sizes, request/response header fields
3/2, body bytes 3 each, each frame examined once, and multiple actual
socket I/O calls under the chosen chunk sizes. The second local pair
returns incomplete after write shutdown and real EOF, actual
decoder body bytes 2, exact examined bytes of the truncated frame,
closed receiver, and preserved prior output. The executable also
requires the controlled duplicate/oversize/unsupported input failures.
This is actual ordinary Native local protocol behavior, not a full
dynamic parser/socket Strict proof.

Separate pure normal host reference unit compile 0.135295626 s,
run 0.009491010 s exit zero. Its actual receipt reports
malformedCases=9, requestBytes=87, responseBytes=65, with one-byte
incremental framing and unchanged previous output on all rejects.
These numeric request/response sizes are from that reference unit,
not inferred for the actual dynamic-port Native peer. Retained actual
Native process observations and linker receipt are in the stage HTTP
evidence directory. No independent rerun or redundant compiler build.

## Final corrected selected runtime

A later necessary Native network runtime correction was completed by
the runtime owner. The exact same HTTP gate was executed once on the
fresh corrected installed network component, preserving the first
actual pass and reference evidence above. Actual final 3/3 pass in
0.140240239 s; compile 38.858168 ms, Native internal link 5.603123 ms,
execution exit 42 in 1.796920 ms. The corrected installed network
archive contains 9086 bytes (actual object 8808, header 818).
Actual accepted validated physical link: 3 objects, 2 archive inputs,
3 decoded/1 selected member overall, 486 relocations, 28672-byte
executable; actual network archive decoded1/selected1, regular SDK
archive decoded2/selected0. Runtime requests3/hits1/built2 and EH1.
All unchanged execution checks still hold (actual own loopback
request/response, incomplete EOF closes and preserves prior message,
bounded framing/transfer/parse work). Raw final observations and
link receipt retained separately from initial receipts. The separate
host reference unit was not repeated; no additional execution or
compiler build followed this final gate.


## Terminal selected runtime receipt

The runtime owner made one further necessary terminal correction;
the final fresh selected archive is 9134 bytes (actual object8856,
header818). The same affected actual HTTP gate passed 3/3 in
0.152524026 s, compile40.414733 ms, Native internal link7.610274 ms,
execute exit42 in 1.892664 ms. Actual terminal validated link
3objects/2archive inputs/3decoded1selected/486relocations/28672-byte
image; text20984 bytes, rodata656, BSS1592. SDK minimal archive
decoded2 selected0, network archive decoded1 selected1; runtime
requests3/hits1/built2/EH1. All original actual binary echo, incomplete
EOF/preservation, and strict framing-work statements are still
tested by the unchanged fixture on this exact terminal candidate.
The previous actual candidate receipts remain preserved, as does
the once-run host reference. Terminal raw observations and link
receipt retained in the separate terminal evidence directory.
No independent extra run or build was performed.
