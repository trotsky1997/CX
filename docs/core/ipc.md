# Core IPC

The public IPC headers are under `cx/ipc/`:

- `endpoint.hpp` defines endpoint construction, connection and listener ownership, peer information, and connect/listen options.
- `frame.hpp` defines the CXIP v1 frame format, `FrameDecoder`, and synchronous `MessageStream` operations over a `Connection`.
- `shared_memory.hpp` defines bounded named mappings with read-only or read-write views.
- `semaphore.hpp` defines named counting semaphores with timed, cancellable waits.
- `named_event.hpp` provides manual-reset and automatic-reset named events.
- `named_mutex.hpp` provides owning named process-shared mutexes with timeout/cancellation, current-user namespace, and an explicit acquired-after-owner-exit result so the cooperating caller can repair its protected data.
- `file_lock.hpp` provides cooperative advisory file locks.
- `mailbox.hpp` combines a mapping and semaphores into a bounded single-producer/single-consumer message channel.
- `pipe.hpp` exposes Core App anonymous pipes for a parent and its child.
- `model.hpp` binds framed JSON and Cap’n Proto payloads, and `async_exchange.hpp` provides the optional executor-backed asynchronous request path.

`Endpoint::unix_socket` accepts an absolute filesystem socket path on Linux. `Endpoint::named_pipe` accepts a logical single-component name on Windows. The API is scoped to those local transports; it does not target remote hosts. A `Listener` removes only endpoint resources it created. A `Connection` owns one local byte stream, and operations on each instance are confined to one owning thread. `MessageStream::send` and `receive` are the framed interface; The timed methods and executor-backed exchange are explicit entry points.

Frames carry a kind, payload format, correlation id, and owned `cx::Buffer` payload. `FrameLimits` bounds payload size and frames emitted by one decoder push. `FrameDecoder` retains incomplete bytes and reports a sticky parse failure until reset. A successful `Connection::read_some` returning zero bytes indicates EOF.

## Shared mapping example

Create a named 4096-byte mapping, open another view with write access, and check every `Result` before using the returned view:

```cpp
auto owner = cx::ipc::SharedMemory::create("cx-example-map", 4096);
if (!owner) { /* handle owner.error() */ }
auto view = cx::ipc::SharedMemory::open(
    "cx-example-map", 4096, cx::ipc::MappingAccess::read_write);
if (!view) { /* handle view.error() */ }
auto writable = view.value().writable_bytes();
if (!writable) { /* handle writable.error() */ }
writable.value()[0] = std::byte{0x2a};
```

The mapping's default maximum is 256 MiB. The creating owner controls name removal, while opened views retain independent OS handles. `NamedSemaphore` provides a separate local coordination primitive; its creating owner controls name lifetime. See `examples/ipc/` for the two-role framed stream example.

## Packages and local transports

`cx-ipc` / `CX::IPC` includes local byte streams, frames, mappings and synchronization primitives. `cx-ipc-async` / `CX::IPCAsync` links the Core executor; `CX::IPCModel` adds model serialization. `cx ipc capabilities` reports the platform's built-in transport and primitive availability. CXLSP and TSP can explicitly select IPC instead of stdio with a local endpoint.

Optional `CX::IPCCapnpService` / `cx-ipc-capnp-service` binds the native local Cap’n Proto dispatcher to an explicitly configured application method over CXIP. The caller selects a local endpoint and supplies the method binding; request frames carry bounded encoded model data and correlation IDs. The greeting example under `examples/ipc-capnp-service` uses a real model bind and same-user local connection.

The base `MessageQueue` is a bounded SPSC FIFO over named mappings, role mutex leases and native semaphore permits. It has explicit slot count and payload capacity. A failed peer during an operation may strand a permit, so a cooperating application recreates the queue in that case. The optional `AsyncListener` permits one executor-backed accept at a time; it retains ownership until asynchronous cancellation or completion can safely release the local endpoint. Native modules `cx.ipc.async` and `cx.ipc.capnp.service` expose the optional user APIs.
