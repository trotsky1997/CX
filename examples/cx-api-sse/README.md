# Native finite SSE

This example serves a local EventSource page at / and a native event stream at
/events through the existing cx-api runner. It sends three counter events with
IDs, retry metadata and a final complete event. The browser closes its
EventSource after that final event.

The /events handler uses the typed optional Last-Event-ID header. A reconnect
can continue after counter 1 or 2; an ID at or above 3 returns 204, ending browser
reconnection. That counter-specific policy is example application logic, not an
automatic replay store in the SSE helper.

The producer is owned by ResponseStream. Every event is serialized by the
existing HTTP event serializer and sent as one complete chunk. Event count,
serialized bytes, HTTP wire bytes and socket writes retain finite limits.
OpenAPI metadata describes 200 text/event-stream, 204 completion and typed
parameter errors.

Use the ordinary runner flags for loopback host/port, workers, I/O timeout or
--openapi. This directory supplies source only; the service was not started.
