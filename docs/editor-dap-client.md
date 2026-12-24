# DAP client

`cx::editor::DapClient` is a synchronous Debug Adapter Protocol client that uses the existing `read_message` and `write_message` Content-Length framing functions. The caller supplies and owns the input and output streams, typically the streams connected to a debugger process. The client does not launch a process, open a connection, or access the filesystem.

```cpp
#include "editor_dap_client.hpp"

cx::editor::DapClient dap(adapter_stdout, adapter_stdin);
auto init = dap.initialize({{"adapterID", "example"}, {"linesStartAt1", true}});
if (!init.success) {
    // init.message and init.body retain the adapter's failure details.
}
auto started = dap.launch({{"program", "example-program"}});
```

Call `initialize` successfully before `launch` or `attach`. Standard direct initialize capability bodies and the earlier nested wrapper are accepted. Immediate-response adapters can keep using synchronous `launch`. For deferred adapters such as CXDAP, call `begin_launch` to send the request, issue the desired breakpoint/configuration requests, then call `configurationDone` and `await_launch`. The original launch reply is retained even when it arrives while another request is being awaited. This path does not invent an early successful launch result. A successful `configurationDone` marks the configuration phase complete. Command replies always retain the adapter's `success`, `message`, and `body`; an unsuccessful DAP response is not converted into an exception. Local lifecycle violations and malformed local arguments call `cx::fail` with a string error code. Stream/framing failures from the supplied helpers propagate.

Convenience methods cover initialize, launch, attach, configurationDone, setBreakpoints, threads, stackTrace, scopes, variables, evaluate, continue, next, stepIn, stepOut, pause, disconnect, and terminate. Their arguments are passed through as DAP JSON objects and their bodies are returned unchanged in `Reply`. `request(command, arguments)` is available for other commands and applies the same initialization and target lifecycle checks.

During a synchronous request, incoming events are placed in a bounded FIFO queue and can be retrieved with `pop_event()`. If the queue is full, its oldest entry is discarded. Reverse requests are queued as `{ "type": "reverseRequest", "request": ... }`. A configured reverse request handler may return a JSON body for a successful response; absent a handler or when it returns `std::nullopt`, the client sends an explicit unsuccessful response stating that the request is unsupported. It does not synthesize events or debugger data.

`cancel(request_seq)` checks the adapter's initialize capabilities and sends DAP `cancel` only when `supportsCancelRequest` is true. It returns `std::nullopt` when cancellation is unsupported. A `begin_launch` sequence can be cancelled before configuration; `await_launch` then returns its actual cancelled reply. Because individual waits are synchronous, cancel cannot interrupt a `request()` call already blocked on the stream. Stream access must be serialized. `modules` and `exceptionInfo` convenience methods preserve the adapter's actual replies and do not introduce process ownership, attach or memory access.
