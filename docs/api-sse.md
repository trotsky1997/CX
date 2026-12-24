# Native owned Server-Sent Events

cx/api/sse.hpp adapts an owned event producer to the normal HTTP ResponseStream.
It uses cx::http::Event and serialize_event rather than assembling SSE field
syntax in application code.

~~~cpp
cx::api::SseOptions options;
options.max_events = 10;
options.max_bytes = 64 * 1024;
auto response = cx::api::sse_response(
    [next = 0u]() mutable -> cx::api::SseEventResult {
        if (next == 3) return std::optional<cx::http::Event>{};
        cx::http::Event event{"update", std::to_string(next), "value", 1000};
        ++next;
        return std::optional<cx::http::Event>(std::move(event));
    }, options);
~~~

sse_response returns expected<Response, SseError> for setup errors. The callable
and its state are owned, including move-only captures. SseEventResult is expected
optional Event with the existing HTTP ProducerError. nullopt is source EOF;
unexpected is a failed stream. Copies share consuming ResponseStream state and
are not a replay cache. App's existing wrapper retains an owning RequestContext
when a producer captures that context.

Successful responses use status 200, Content-Type: text/event-stream and
Cache-Control: no-cache, no-transform. Content-Length, Transfer-Encoding and
Connection are left to the ordinary HTTP server. sse_response_spec creates the
RouteSpec success response with text/event-stream and a string schema. The media
type, UTF-8 data and event framing follow the
[HTML Server-Sent Events specification](https://html.spec.whatwg.org/multipage/server-sent-events.html).

## Sending and finite budgets

Each returned Event is serialized once with SerializerConfig and emitted as one
complete nonempty HTTP chunk, including the event's final blank line. The
existing blocking chunk sender writes that chunk before requesting another.
There is no additional application buffer waiting for the complete stream and
no background producer thread. This does not promise TCP packet boundaries or
override buffering in external proxies.

max_events is positive and finite. At that many serialized events, the adapter
returns normal EOF without asking the source for another event. The HTTP sender
then writes its terminal chunk and can continue the existing bounded keep-alive
loop. Early source EOF has the same normal completion path.

max_bytes bounds serialized SSE text, including field prefixes and blank lines.
SerializerConfig bounds each event. The ResponseStream carries the matching
chunk/payload/count bounds and max_events+1 callback budget; the HTTP server's
wire-byte and socket timeout limits still apply independently.

Invalid limits or an empty producer fail during response setup. A source error
keeps its ProducerError message/code. Serialization errors carry the existing
EventError code and byte position without copying invalid payload fields.
Serialized-byte failures use SseErrorCode::byte_limit in ProducerError::code;
serialization and producer-exception codes are also distinct. Once an adapter
has failed it returns the same error without calling the source again. Exceptions
become an opaque producer error, with bad_alloc retaining the existing policy.

An error after response bytes started closes the HTTP connection under the
normal stream rules. It does not forge SSE completion or a successful terminal
HTTP chunk. Owned resources release when the response is destroyed, on success,
suppression and failure. HEAD/204/304 suppression is supplied by the existing
HTTP writer and does not consume event producers.

The first helper supports finite Event sequences. Heartbeat comments, scheduled
async producers, replay storage and automatic Last-Event-ID policy are not added.
Last-Event-ID is available through the ordinary typed header binding. Browsers
normally reconnect after a finite EOF; application code can send 204 to stop or
close EventSource in a final-event listener. examples/cx-api-sse demonstrates
both a bounded counter resume policy and the final-event listener.

## Unit and integration source

tests/api_sse.cpp uses actual App dispatch and TestClient. It covers owned context
and move-only source lifetime, literal multiline/id/retry output, EventParser
consumption, OpenAPI media metadata, early EOF, a clean event cap, setup errors,
sticky serialization/byte failures and TestClient limits/error resource release.

tests/api_sse_loopback.cpp binds only 127.0.0.1:0. Its second source event waits
until the client has received the first complete serialized event, then the
fixture consumes the real HTTP chunked output with BodyDecoder and EventParser.
It checks the terminal chunk and owned-resource release without running any
generated program.

The implementation is header-only and needs existing http/events_impl.cpp at
link time. cx-http already includes that source. The App/TestClient unit needs
their existing runtime closure plus events_impl; the loopback unit additionally
needs the server/chunk/net closure and platform thread library. No test, example,
compiler, server or network fixture was executed while writing these sources.
