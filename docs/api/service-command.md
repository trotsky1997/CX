# Local native API project service

`cx api serve` selects one authored native API app, uses the ordinary native
build and runtime graph, then launches its actual executable. The executable
owns its `App`, routes and `cx::api::run_interruptible` call. CX supplies
configuration and child-process inputs; it does not synthesize an application
or substitute another HTTP server.

The existing runnable workspace application is `cx-api-example`:

```sh
cx api serve -p cx-api-example
cx api serve -p cx-api-example --host ::1 --port 9000 --workers 2
cx api serve -p cx-api-example --env "CX_API_SERVICE_NAME=Local service"
cx api serve --cwd /path/to/cx-workspace -p cx-api-example -- --port 0
cx api openapi -p cx-api-example --env "CX_API_SERVICE_NAME=Document title"
cx api client -p cx-api-example
```

An explicit app configuration enables the entry:

```toml
[native]
kind = "app"
sources = ["examples/cx-api/main.cpp"]

[native.api]
host = "127.0.0.1"
port = 8080
workers = 4
max-connections = 1024
io-timeout = 5000
keep-alive-requests = 8
protocol = "http1"

[native.api.environment]
CX_API_SERVICE_NAME = "Local API"
EMPTY_VALUE = ""
```

Runner values are resolved in this order: explicit `native.api` fields,
`native.arguments`, API command options, and the original arguments after `--`.
The real `parse_runner_arguments` parser consumes the resulting argv before
the native build is dispatched. Port zero, connection limits, timeouts, HTTP
body/head budgets, backlog and protocol keep that runner's actual meanings.
Unknown runner arguments and conflicting serve/document modes are errors.

This explicit development service accepts numeric `127.0.0.0/8` and `::1`
addresses. DNS names, wildcard and external binds fail before build dispatch.
The default remains the actual runner's `127.0.0.1:8080`. The ordinary `cx run`
entry preserves its existing authored host behavior. The API entry requires a
matching local target, one selected manifest app and its declared dependencies;
it rejects standalone files, workspace-wide runs, cross runners and the
networkless isolated runner. GNU/CXC use the existing native launch boundary;
MSVC keeps its normal build, runtime DLL staging and selected application
action before passing the service inputs to the child launcher. These source
paths do not claim that every application dependency already supports MSVC.

Environment precedence is inherited application environment, backend runtime
environment, `[native.api.environment]`, then repeated `--env NAME=VALUE` in
command-line order. Names use ASCII letters/digits/underscores with a letter or
underscore first. Values may be empty and retain spaces, Unicode, equals signs
and line breaks; NUL is rejected. Windows merges names case-insensitively and
uses its existing UTF-16 environment block; POSIX constructs an explicit
environment vector for `posix_spawn`. No parent `setenv` or process-global
environment change is used, and service values do not enter compiler
arguments, child argv or verbose command lines. The public service report
lists overridden environment names and omits their values. An application can
still deliberately print its own environment; its stdout/stderr are ordinary
application output.

The service owns one OS child process. `workers` is the existing in-flight
request limit inside that server; `max-connections` is its accepted-connection
budget. The child launch consumes `native_api_worker_plan` with the actual
executable, argv, complete named environment and runner limits. It does not
claim a multi-process supervisor, shared listener inheritance, automatic port
reuse or worker restart policy.

The compiled application retains its normal interrupt/shutdown path.
`run_interruptible` translates SIGINT/SIGTERM into the runner stop token;
the server drains active workers, calls runner shutdown callbacks and releases
application lifespan actions. The workspace example has a real logger-flush
lifespan action and shutdown callback. An application can use its existing
`ShutdownHooks` API for further owned cleanup. TOML does not name shell
commands or arbitrary shutdown executables. The worker plan's shutdown budget
is metadata; this command does not enforce a separate hard drain deadline.
Application code that ignores cooperative stop retains the runner's existing
behavior. Source watching continues through the existing `cx run --watch`
entry and is not implemented by this single-run service command.

Structured GNU/CXC process reports add `nativeApiService` with the requested
endpoint, resolved arguments and limits. MSVC run reports add the same service
object under `run.service`. A requested port zero remains a requested port;
the application's startup callback reports the actual bound endpoint. Exit
status and captured output come from the real process result. Printing a plan
is not treated as a successful native build or service startup.

Implementation is in `src/native_api_service.hpp/.cpp`, with the normal
`native_app_run_options`, native runner and MSVC application-action hooks.
`tests/native_api_service.cpp` uses owning inputs, the real runner parser and a
mock dispatcher. It also loads an authored fixture through the actual Project
entry without invoking a compiler or child. `tests/native_api_worker_inputs.cpp`
constructs the real worker plan and checks its retained request/HTTP inputs.
The fixture `tests/fixtures/native-api-service` is for this mock command
boundary; it is not the runnable API example. No build, test or service was run
while writing these sources.
