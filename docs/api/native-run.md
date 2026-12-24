# cx-api startup through a normal native app

The `cx-api-example` workspace member uses the real `cx-api` runner through
the ordinary compiled `cx run` command. Its opt-in project configuration is:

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
```

The application itself still constructs an `App`, calls
`parse_runner_arguments` on its actual argv and calls `cx::api::run`. The
configuration supplies startup parameters to that application; it does not
generate a service, register routes or install/link the API component by itself.
The example's declared workspace dependencies provide its real components.

From the CX workspace root:

```sh
cx run -p cx-api-example
cx run -p cx-api-example -- --host ::1 --port 9000 --workers 2
cx run -p cx-api-example -- --openapi
cx run -p cx-api-example --json -- --port 0 --openapi
```

The last two examples emit the application's OpenAPI document without opening a
listener, using the existing application-owned `--openapi` flag. The JSON command
also retains the normal CX process report, with the document in its `stdout`.
`nativeApi.configuration` contains the explicit normalized configuration and
`nativeApi.arguments` contains the exact application argv, so overrides remain
visible. This report describes the actual process result, including its exit and
captured stdout/stderr.

An explicit `[native.api]` table enables the adapter; it requires
`native.kind = "app"`. Every field is optional. An empty table keeps the actual
runner's defaults and enables the same argument-composition path. Omitted fields
are not synthesized by CX. With the current runner, defaults are loopback
`127.0.0.1:8080`, 16 workers, 1024 accepted connections, a 5000 ms I/O timeout and
one request per connection.

| Project field | Actual runner option | Meaning |
| --- | --- | --- |
| `host` | `--host` | Numeric IPv4 or IPv6 address, including `::1`; parsed by the runner without DNS lookup |
| `port` | `--port` | Integer 0–65535; zero permits the operating system to assign the port |
| `workers` | `--workers` | Positive runner limit for in-flight work |
| `max-connections` | `--max-connections` | Positive total accepted-connection budget |
| `io-timeout` | `--io-timeout` | Positive read/write timeout in milliseconds |
| `keep-alive-requests` | `--keep-alive-requests` | Positive maximum requests handled on one connection |
| `max-request-bytes` | `--max-request-bytes` | Maximum decoded request body bytes |
| `max-response-bytes` | `--max-response-bytes` | Maximum encoded HTTP response bytes |
| `max-head-bytes` | `--max-head-bytes` | Maximum incoming HTTP head bytes |
| `max-header-fields` | `--max-header-fields` | Maximum fields in the HTTP head |
| `listen-backlog` | `--listen-backlog` | Native listener backlog, positive int |

The project fields with hyphens normalize to `maxConnections`, `ioTimeout` and
`keepAliveRequests` in the existing CX model. Invalid types, out-of-range fields
and service configuration on a test/library target produce configuration errors.
Numeric address syntax is interpreted by the real application runner; this
project adapter never resolves addresses or binds sockets while planning.

Argument precedence follows the real parser's last-value behavior. CX emits
configured field flags first, then `native.arguments`, then the CLI tail after
`--`. Each item stays a separate argv entry. For example:

```toml
[native]
kind = "app"
arguments = ["--port", "9001", "--workers", "5"]

[native.api]
port = 8080
workers = 4
```

With `cx run ... -- --port 0 --workers 2`, the real runner selects port zero and
two workers. `native.arguments` can also carry application-owned flags such as
`--openapi`. Unknown or malformed application arguments retain the runner's actual
errors; CX does not turn them into a successful startup. The existing parser uses
separate option and value arguments, such as `--port 9000`.

This adapter is in the normal GNU/CXC native app run path, after its real build.
The existing runner wrappers, target execution rules, working-directory behavior,
timeout, stdio and process exit handling remain in use. Only `run` acquires API
startup arguments; test, benchmark, debug and profile calls retain their existing
arguments. Apps without `[native.api]` retain their prior behavior, including the
prior GNU/CXC caller-tail semantics.

The MSVC project adapter also carries normalized API fields and native arguments
through its normal `project_input`/workspace graph target into `run_action`.
That action applies the same configuration → native arguments → CLI tail order.
Successful API run reports preserve its actual `arguments` and `api` fields.
Its old non-opt-in configured-or-caller argument behavior remains intact. This
is argument-consumption support within the existing MSVC language/material
boundaries; it does not assert that the C++29 CX workspace example or every API
dependency already has an MSVC build. A real MSVC application needs usable,
explicit compatible API headers and libraries as required by that backend.

Unit source `tests/native_api.cpp` exercises the generated argv with the actual
`parse_runner_arguments` API, field and tail precedence, app-only opt-in, the
normal launch-options boundary, real manifest normalization, MSVC project/model
planning and executable run actions. Its MSVC source fixture is for planning and
does not pretend to contain installed libraries. `tests/native_api_cli.py` is an
opt-in command test source requiring explicit local `--cx`, `--workspace` and
optional `--cxc`; it emits real OpenAPI instead of opening a service. These
sources and examples were written without compiling or executing them.

开发时可使用 CX 现有的普通 `cx run -p cx-api-example --watch` 或对应 dev run 路径。监控器完成实际构建后启动产物，并复用 [native.api]、native.arguments 与 CLI 尾参数组合，每次重新启动使用项目配置。此入口沿用 CX 现有监控器的构建/运行平台范围。

显式入口 cx api serve 与 cx api openapi 接受 -p、原生工具链/构建选项和 host/port/workers/max-connections/io-timeout/keep-alive-requests 覆盖项，调用相同的普通 native app 执行图。OpenAPI 命令在参数尾添加 --openapi。服务程序的 -- 后参数可覆盖前面的运行配置。

显式命令现由 `src/native_api_service.*` 拥有项目服务上下文；`--cwd` 选择工程，`--env NAME=VALUE` 与 `[native.api.environment]` 只作用于服务子进程。serve 在真实参数解析后限制为 loopback 地址，复用实际 native/MSVC 构建和应用启动点，worker 输入沿已有 WorkerPlan 保留；workers 保持请求并发含义。完整参数、环境、关闭行为和源码测试边界见 [Local native API project service](service-command.md)。
