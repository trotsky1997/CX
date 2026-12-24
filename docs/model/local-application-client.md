# Explicit local Capnp application clients

`<cx/ipc/capnp.hpp>` and `import cx.ipc.capnp.service` expose `CapnpClient`,
the owning application client for existing CXIP/CXS1 sessions. Link CMake
target `CX::IPCCapnpService` or native package `cx-ipc-capnp-service`.

The application supplies its explicitly connected `MessageStream` to
`CapnpClient::from_stream`. The client owns that stream, a
`RequestMultiplexer`, a `CapnpMultiplexer` and its pending-call group. It
performs no endpoint discovery, process selection or background dispatch.
Connection and listener same-user policy remain in the existing local IPC
implementation.

Use `submit(method, encoded_message)` to obtain the actual correlation ID,
`pump()` to receive replies and `take(id)` to obtain an independently owned
Capnp message. Replies may arrive in any order. A completed result is returned
once; a pending, absent or consumed ID returns an empty optional. Retained
result count and payload bytes are bounded until taken. An error response
completes only its corresponding call; a terminal transport/protocol failure
ends outstanding calls. The application session expects replies and rejects
unsolicited notification frames explicitly.

`cancel(id)` sends the existing CXIP cancellation frame and stores a terminal
cancel result for that ID. Late replies for cancelled IDs are discarded by
the existing request correlation state. A pre-requested operation token
changes no correlation state. A stopped `pump()` interrupts that wait and
leaves the owner open. `close()` ends all remaining calls; completed buffers
can still be taken after explicit close. All operations on a client remain
confined to one owning thread.

`call(method, encoded_message, stop)` supplies a synchronous convenience using
the same multiplexer. It retains other calls' completed replies and bounds
the whole request/response wait by the configured session timeout. A stop
request cancels this correlation within the remaining budget. If no deadline
budget remains, or the cancellation write cannot complete, the client closes
the connection. This follows the existing stream rule that partial frame
writes cannot leave a reusable transport. Cancellation is cooperative:
`CapnpServiceSession` consumes cancellation frames between requests and does
not preempt a synchronous handler already executing.

The wire envelope remains CXIP/CXS1 application framing carrying ordinary
Capnp messages. This client does not implement the standard Cap'n Proto RPC
transport protocol. Request and response models continue using the native
`wire_schema` binding; the service registry owns the registered capability
handles.

`examples/ipc-capnp-service/main.cpp` is the normal application consumer. A
server accepts one explicitly selected same-user local endpoint and serves
two greeting calls. Its client submits both requests, pumps the connection,
closes the owner, then consumes both retained payloads. Each response's text
list is consumed through `DynamicListStream`, using an explicit compiled
response schema and pointer slot. The example is available as the existing
CMake target `cx-ipc-capnp-service-example` and native workspace package
`cx-ipc-capnp-service-example`.

`DynamicListStream` and `plan_field_evolution` are public through
`<cx/model/capnp_schema_tools.hpp>` and `import cx.model.capnp.schema`, linked
with `CX::ModelCapnpSchema` or `cx-model-capnp-schema`. The cursor owns its
message and shares an immutable schema owner. It uses the existing standard
Reader and `decode_path`, checks supplied pointer slots against the computed
schema, handles null list defaults and returns separately owned element
values/errors. Cancellation does not advance its position. Ordinary decode
errors consume one element, allowing the caller to decide whether to continue.
Per-element word allowance includes its inline body and traversed descendants;
the already-bounded path/list container is accounted separately. Value/depth
limits also apply to schema defaults.

The field plan pairs known fields by declaration and ordinal. It distinguishes
renames, additions, removals, incompatible types/unions, slot moves and changed
effective defaults. Slot moves and default changes require explicit
decode/re-encode; scalar defaults are XOR masks, so identical field slots alone
do not establish wire preservation. Imports, generic structures, enum
declaration evolution and unknown fields remain explicit unknown boundaries.
The plan does not promise preservation of unrepresented newer wire data.

Unit sources include real local listener/connection round trips with a bound
service session, reordered responses, cancellation frames and late replies,
retained ownership after close, peer EOF and call deadline; cursor sources
cover actual schema/Builder messages, segmented pointers, owned values,
defaults, limits and cancellation. They are registered in the feature test
targets, with a native `cx-ipc-capnp-client-tests` package and an optional
schema-module unit source. This batch only authors source. No configuration,
build, program, test or validation command was executed.
