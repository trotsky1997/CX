# Local Capnp application service

This example serves two greeting requests over one explicitly selected local
connection. It uses the native owning model binding, method registry,
CapnpServiceSession, owning CapnpClient and dynamic response-list cursor.

Build entry: CMake target cx-ipc-capnp-service-example (output
cx-ipc-capnp-service), or native workspace package
cx-ipc-capnp-service-example. The implementation is shared with the normal
CX::IPCCapnpService and CX::ModelCapnpSchema components.

In one terminal, select a fresh endpoint and start the server:

    cx-ipc-capnp-service server <explicit-local-endpoint>

In a second terminal, supply that same endpoint:

    cx-ipc-capnp-service client <explicit-local-endpoint>

On Linux the endpoint is an absolute Unix socket path in a caller-owned local
directory. On Windows it is a logical single-component named-pipe name. The
existing same-user local IPC policy applies. There is no remote discovery.
The server accepts one connection and handles the two requests, then exits.
The client takes both owning replies after explicit close and prints their
text-list entries.

This is CXIP/CXS1 application framing with ordinary Capnp payloads. It is not
the standard Cap'n Proto RPC transport protocol. The wider client, cancellation,
limits and schema cursor API is described in docs/model/local-application-client.md.

Only source implementation and unit sources were authored in this batch; the
example and tests were not compiled or executed.
