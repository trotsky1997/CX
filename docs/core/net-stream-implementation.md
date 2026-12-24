# Native TCP and UDP implementation

The optional `cx::net` native API provides blocking TCP streams, TCP listeners, and UDP datagrams on Linux and Windows. `Endpoint` is the shared value type; platform handles remain private behind move-only pImpl classes. `NetError` carries a stable code, operation name, and native error number without including request or payload contents.

TCP operations are single-call operations: `read_some` and `write_some` may transfer fewer bytes than requested. A zero-length TCP read request returns `{0, false}` without touching the socket. A positive-capacity read returning zero indicates orderly peer EOF. A zero-length write returns zero. Callers should serialize operations on a stream and handle short transfers themselves. `shutdown_write` closes the sending direction; `close` releases the socket.

UDP preserves datagram boundaries. An empty datagram is a successful receive with count zero; an empty receive buffer is rejected because it cannot distinguish a zero-byte datagram from truncation. `DatagramRead::count` is the copied prefix length. On POSIX, the original datagram length is reported, including when truncated. Windows reports truncation as an error when Winsock signals `WSAEMSGSIZE`; its original length is not available through this implementation.

The API is synchronous and blocking. It does not provide async I/O, TLS, timeouts, retry policy, or cross-thread synchronization. Socket startup is managed internally on Windows. The first implementation supports catalog-independent IPv4 and IPv6 endpoints and relies on the agreed `Endpoint` factories and accessors. Native source has not been compiled or exercised; build integration is owned by the parent.
