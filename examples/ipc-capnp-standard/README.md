# Standard Cap’n Proto RPC wire example

This example demonstrates a local two-party exchange using the shared CX Cap’n Proto RPC standard message codecs. It encodes and decodes `Bootstrap`, `Call`, `Return`, and `Finish`, and sends an owning typed greeting request and response payload through the standard message envelope.

The two parties exchange `cx::Buffer` values directly in memory. This is a genuine standard wire message round trip, but it is not a session implementation and does not open a socket, connect endpoints, or provide transport. No endpoint or remote process is involved.

Run the package with the normal CX package runner. It prints:

```text
Hello, local CX developer!
```

The greeting method is owned by the example and is identified by the fixed interface and method IDs in `main.cpp`.