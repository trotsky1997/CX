# cx-api example

This original typed API example registers POST /echo using CX model descriptors and exposes /openapi.json with the registered operation and request/response schemas. The same description can be emitted without starting a service through --openapi. The optional loopback service runner uses the existing CX HTTP and TCP code. Logging writes to stderr via cx-logging.

The CMake target and the normal CX workspace member are both `cx-api-example`.
The native manifest in `packages/cx-api-example/cx.toml` opts into `[native.api]`
with host, port, workers, max-connections, io-timeout and keep-alive-requests.
The normal entry is `cx run -p cx-api-example` from the CX workspace root.

```sh
cx run -p cx-api-example -- --host ::1 --port 9000 --workers 2
cx run -p cx-api-example --json -- --port 0 --openapi
```

Configured fields precede `native.arguments` and CLI tail arguments, so explicit
CLI values override their configured defaults in the actual runner. `--openapi`
emits the registered document without starting a listener. The example's default
endpoint is `127.0.0.1:8080`, and its startup callback reports the actual bound
endpoint when the service runs. See `docs/api/native-run.md` for parameter units,
normal run/report integration and backend boundaries. This example is supplied
as source and was not compiled or run while adding this integration.

## Local managed worker processes

The optional `cx-api-worker-control` component provides `cx::api::run_managed`, which starts the normal foreground runner or a cooperative child according to the service environment. The workspace includes a managed two-process target.

```sh
cx api serve -p cx-api-managed-example
```

The manifest uses `process-count = 2`, `port = 0`, `proxy-port = 0`, `startup-timeout = 15000`, and `shutdown-timeout = 5000`. The proxy owns a separate local HTTP/1 listener and forwards requests to ready worker endpoints in round-robin order. Each independently bound local port appears on the driver's stderr after application startup. The `workers` field controls HTTP request concurrency within each process. The supervisor relays interrupts to application shutdown and enforces the configured shutdown budget. The optional driver timeout applies to the running group. JSON service output includes the worker endpoints and process outcomes after completion.
