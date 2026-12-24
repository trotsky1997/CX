# Editor Type Service client

`cx::editor::TypeClient` is an owned-state, synchronous JSON-RPC client for a single editor service connection. Construct it with caller-owned input and output streams; those streams must outlive the client. It only reads and writes the supplied streams. It does not open files, start processes, or connect to a network.

The client exposes `negotiate`, `get_snapshot`, `computed`, `declared`, `expected`, `search_paths`, and `import_query`. Each method sends one request with a monotonically increasing unsigned request id and returns the server's JSON `result`. Request parameters are passed through unchanged; semantic type information comes from the service. An RPC error becomes `cx::editor::RpcFault`, retaining the server's integer code and data.

Lifecycle messages are explicit: call `initialize` and then `initialized` only when the caller chooses to use the LSP lifecycle. No handshake is sent by construction.

While waiting for the matching response, notifications are queued and can be retrieved with `take_notification`. Skipping messages is bounded by `Options::max_skipped_messages`. Responses with another id cause an error rather than being consumed as the current request's reply. A `$/snapshotChanged` notification or stale-snapshot RPC error `-32802` raises `StaleSnapshot`; callers can refresh and make a bounded retry decision themselves. Snapshot ids, when supplied by snapshot or negotiation results, are retained for inspection through `snapshot()`.

This client models one request at a time and one connection. It does not claim multiplexed or multi-connection support. The source is uncompiled and untested.