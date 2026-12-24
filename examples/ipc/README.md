# Local IPC example

This example exchanges one framed request and response over a local byte stream. It uses `cx::ipc::Listener`, `Connection`, and `MessageStream`; it does not provide an RPC transport or asynchronous API.

Build this example with the repository's CX toolchain. Start the server and then the client, passing the same fresh endpoint address to both:

```text
cx run --manifest-path examples/ipc/cx.toml -- server /tmp/cx-ipc-example.sock
cx run --manifest-path examples/ipc/cx.toml -- client /tmp/cx-ipc-example.sock
```

On Windows, pass a logical, single-component named-pipe name instead, for example `cx-ipc-example`. The endpoint constructor maps it to the platform named pipe. On Linux, the address must be an absolute filesystem socket path that does not already exist. The listener owns and removes only the socket resource it created. Start the server before the client. The client prints `hello from the local IPC server`.

The stream and listener are owning, move-only resources. The example bounds each frame to 4096 payload bytes and closes the stream and listener after the exchange. Each connection's operations belong to its owning thread.

## Other local IPC interfaces

`cx/ipc/shared_memory.hpp` exposes `SharedMemory::create` and `SharedMemory::open`. For a bounded mapping, choose a unique logical name and a fixed size within the default 256 MiB limit:

```cpp
auto owner = cx::ipc::SharedMemory::create("cx-example-map", 4096);
if (!owner) { /* handle owner.error() */ }
auto view = cx::ipc::SharedMemory::open(
    "cx-example-map", 4096, cx::ipc::MappingAccess::read_write);
if (!view) { /* handle view.error() */ }
auto bytes = view.value().writable_bytes();
if (!bytes) { /* handle bytes.error() */ }
bytes.value()[0] = std::byte{0x2a};
```

The creating owner controls name lifetime; opened views hold independent OS handles. `cx/ipc/semaphore.hpp` similarly provides a named counting semaphore for cooperating local applications. These APIs are local IPC primitives; this example makes no claim about asynchronous operation or RPC behavior.
