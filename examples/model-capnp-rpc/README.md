# Local Cap'n Proto RPC example

This example binds a typed `GreetingRequest` to `GreetingResponse` service method using CX's local Cap'n Proto model codec and in-process RPC session. The schema uses a Cap'n Proto struct with one pointer slot for UTF-8 text in each direction.

The request is encoded to a Cap'n Proto message, submitted to a registered local capability, dispatched when the caller pumps the session, and returned as encoded response bytes. The example then consumes and decodes the result and prints:

```text
Hello, local developer!
```

`LocalRpcSession` is an in-process lifecycle and dispatcher. This example does not use a network transport or implement a separate RPC wire format. It expects the CX headers that provide the model codec and local RPC APIs to be available through the workspace's normal include configuration.
