# 应用 API

[CX Core 提案](../core.md) · [值与内存](values.md) · [文件与流](io.md) · [运行时](async.md) · [验收](evidence.md)

这些 API 由独立的官方模块、应用包或开发包提供。下列例子描述组合后的调用体验。`cx::` 前缀统一，依赖仍由用户选取。应用可以只用模型和 JSON，不必初始化运行时。

## 模型、反射与 JSON

```cpp
struct User {
    cx::Text name;
    cx::Bounded<int, 0, 150> age;
    std::optional<cx::Text> email;
};

// 显式描述路径。实验反射可从同一结构体生成等价成员描述。
constexpr auto user_model = cx::model::describe<User>(
    cx::model::field("name",  &User::name),
    cx::model::field("age",   &User::age),
    cx::model::field("email", &User::email).optional());

auto user = cx::parse<User>(input, user_model);
auto spec = cx::schema<User>(user_model);
if (user) {
    auto encoded = cx::to_json(*user, user_model);
}
```

| 调用 | 返回 | 约定 |
| --- | --- | --- |
| `model::describe<T>(fields…)`、`reflect::describe<T>()` | `Descriptor<T>` | 显式描述符和受支持的静态反射生成相同的字段计划。成员指针校验类型。静态入口为 `consteval`，重复字段名和别名冲突在编译期拒绝。动态入口 `model::try_describe<T>` 返回 `Result<Descriptor<T>>` |
| `model::validate(value, desc, opts)` | `Result<void, ValidationErrors>` | 对现有对象校验，包含自定义跨字段规则。可变对象被修改后重新检查 |
| `parse<T>(input, desc, opts)` | `Result<T, ValidationErrors>` | 读取 UTF-8 JSON，按计划构造对象。成功后值拥有自己的数据。默认不借用输入缓冲 |
| `to_json(value, desc, opts)` | `Result<Text, ValidationErrors>` | 重新验证，按约定处理缺失与空值。输出大小受限。流式输出另用 `json_io::encode(writer, value, desc)` 并报告部分写入 |
| `schema<T>(desc, opts)` | `Result<SchemaReport>` | 输出 JSON Schema、方言、不可表达约束列表和模型摘要。要求完整导出时有遗漏即失败 |

只有能唯一获得描述符时才可省略 `desc`，例如显式注册的 `model::descriptor<T>` 或开启反射的唯一配置。两者并存时显式参数优先，未指定时以已注册描述符为准。反射不能猜测业务别名或跨字段规则。分析和运行使用同一份选定计划，报告来源与版本。

**默认解码策略**

- 严格类型，未知字段拒绝，原始重复键和多个输入键指向同一字段都拒绝。显式选择 `ignore` 或 `collect` 才容纳额外字段。转换白名单逐字段声明，例如十进制字符串到整数，先检查原值再窄化，`Bounded` 复用 `make`。
- 缺失、显式 `null`、默认值分别处理。普通字段缺失报错。`.optional()` 允许缺失，`.nullable()` 允许空值，`.default_value(x)` 仅用于缺失。反射推导的 `std::optional<T>` 默认允许缺失且不接受显式空值。二者同时允许且需保留区别时使用 `model::Field<T>` 三态值。
- 支持嵌套对象、数组、定长数组、字符串键映射与显式标签联合。数字拒绝非有限值和越界。默认限制输入 16 MiB、深度 64、错误 64 条，字段数、元素数和输出也可独立设置上限。解析期间执行预算检查。
- `ValidationErrors` 按输入顺序收集独立错误，缺失项按声明顺序补充。每条含稳定编号、字段或下标组成的路径、可选字节位置与约束，不回显敏感值。语法损坏后停止不可靠的恢复。错误列表带 `truncated` 和终止原因。`ValidationErrors::from_system(Error)` 保留可选的系统根因与进度。文件读取、断连、超时和调度失败不伪造字段错误。
- 序列化沿用同一字段计划。对可无损表示的值验证往返，明确记录默认值、别名和空值规范化。Schema 无法表达的动态约束必须单列。`cx::json` 保留为既有测试别名。

举例，数组第二个用户年龄为 151，第三个用户缺少姓名。调用方一次拿到两项失败。下方是拟议的错误载荷片段。

```json
{
  "code": "cx.model.invalid",
  "errors": [
    {"code": "cx.core.out_of_range", "path": ["users", 1, "age"]},
    {"code": "cx.model.required", "path": ["users", 2, "name"]}
  ],
  "truncated": false
}
```

## HTTP 客户端和服务端

```cpp
auto page = co_await cx::fetch("https://example.com/data.json");
if (!page) co_return std::unexpected(page.error());
if (!page->ok()) co_return std::unexpected(page->status_error());
auto text = co_await std::move(*page).text({.max_bytes = 65536});
if (!text) co_return std::unexpected(text.error());
auto user = cx::parse<User>(*text, user_model);
```

```cpp
// 在一个长寿命的应用任务里启动本地服务。
auto server = co_await cx::serve(3000, [](cx::Request req) {
    if (req.path() == "/") return cx::Response::file("index.html");
    return cx::Response::text("Not found", {.status = 404});
});
if (!server) co_return std::unexpected(server.error());
co_return co_await server->wait();
```

| 入口 | 返回和职责 |
| --- | --- |
| `Url::parse(text) → Result<Url>` | 显式解析、分离路径和查询，拒绝非法编码。HTTP 限定允许的 scheme。URL 路径不自动映射成本地路径 |
| `fetch(url, opts) → Task<ClientResponse>` | 默认 GET。选项含 method、headers、body、deadline、redirects、代理和解码预算。字面量输入由任务持有。复用连接时显式持有 `http::Client` |
| `response.status()`、`ok()`、`headers()` | 取得最终响应头即成功。`ok` 表示 2xx。4xx 和 5xx 是可读响应。DNS、TLS 和协议错误走任务失败 |
| `std::move(response).body() → Body` | 取得一次性异步流。`text(opts)`、`bytes(opts)`、`json<T>(desc, opts)` 是互斥的消费入口，分别产生 `Task<Text>`、`Task<Buffer>`、`Task<T, ValidationErrors>` |
| `serve(port, handler, opts) → Task<Server>` | 默认只绑定回环地址，绑定完成才返回。支持同步 `Response`、`Result<Response>` 或异步 `Task<Response>` 处理器。每个请求是服务器作用域的子任务 |
| `Request` | `method()`、`path()`、`query()`、`headers()` 只读借用。请求体按值移交，沿用相同读取限制。`stop_token()` 传播断连和截止时间 |
| `Response::text / bytes / file / stream` | 返回拥有型响应描述。短文本复制，缓冲、文件区间或流移交。延迟打开文件的失败在提交响应头前处理 |
| `Response::json(value, desc, opts)` | `cx-http-json` 提供，返回 `Result<Response, ValidationErrors>`。处理器显式映射模型错误为业务响应，禁止把内部诊断直接发给客户端 |
| `Server::wait()`、`shutdown(grace)` | 均返回 `Task<void>`。`wait()` 仅等待终止，不发起停服。`shutdown(grace)` 停止接收新请求，宽限期内排空，随后取消并等待资源释放。应用取消或销毁外壳时由运行时登记的服务作用域收尾 |

HTTP 包始终提供相同的 `Response::json` 和 `ClientResponse::json<T>` 成员模板，通过依赖模板参数的编解码适配器推导返回类型。适配器由单独的 `<cx/http_json.hpp>` 或 `cx.http_json` 导入，调用时必须可见。桥接包同时依赖 http 和 json。禁止用可选宏改变类定义或布局，混合翻译单元要验证同一定义规则。

请求与响应描述保留可重复字段，校验头字段名和值，保留独立的 Set-Cookie。提议默认不跟随重定向，启用后限制跳数，跨来源剥离凭据，拒绝重放不可回放的请求体。TLS 默认校验目标身份。分别限制头大小、解码后大小、在途请求和等待队列。默认整体读取上限 16 MiB，流式处理另设业务预算。未读完的主体必须在有界排空或关闭后才能释放连接。二次消费由右值约束和已消费状态共同拒绝。

发送响应前可把打开失败映射为 404 或 500。响应头提交后若文件短读或发生断连，终止当前流并报告本地已接受字节，不能再发送第二个状态。静态目录服务必须使用受限目录能力。首轮评审 HTTP/1.1，HTTP/2 和 HTTP/3 单独列支持矩阵。可选 `ws::connect(url)` 与 `ws::upgrade(request)` 返回 `Task<WebSocket>`，限制帧和消息大小，区分文本、二进制与关闭，发送遵守背压。

## 子进程、环境和命令行

```cpp
// 位于返回 cx::Result<cx::Buffer> 的函数中。
auto result = cx::run({"git", "status", "--short"});
if (!result) return std::unexpected(result.error());
if (!result->status.success()) return result->status.as_error();
return std::move(result->out);
```

| 入口 | 默认语义 |
| --- | --- |
| `env(key) → Result<optional<NativeString>>` | 复制当前值，区分缺失、空串和系统错误。环境值默认脱敏。`env_snapshot()` 生成显式传给子进程的副本 |
| `Command(program, args)` | 立即复制可执行文件及参数，提供 `cwd`、`env`、标准流重定向和继承白名单。拒绝嵌入 NUL。默认无 shell，另设明确的 `shell(script)` 入口 |
| `run(command, opts) → Result<Output>` | 同步等待，默认关闭标准输入，同时排空输出和错误。`Output` 含 `status`、`out`、`err`、两路截断状态。`out` 和 `err` 是字节 |
| `async::run(command, opts) → Task<Output>` | 同一结果，加作用域取消和截止时间。取消时按 `on_cancel` 处理，默认请求终止、宽限后强制停止并回收直接子进程 |
| `spawn(command, opts) → Result<Child>` | 同步创建独占子进程句柄。默认继承终端，不建立无人读取的管道。`wait() → Result<ExitStatus>`，`terminate()`、`kill()` 只请求改变状态 |
| `async::spawn(command, opts) → Task<AsyncChild>` | 等待启动，`child.wait() → Task<ExitStatus>`。`communicate(input, limits) → Task<Output>` 并行写入、关闭输入及排空输出 |
| `cli::parse<Options>(argv, spec)` | 由显式选项表映射位置参数、标志和子命令，返回 `Result<Invocation<Options>, CliErrors>`。帮助和版本是正常分支。解析库不退出进程 |
| `config::load<T>(sources, desc)` | 返回 `Result<T, ValidationErrors>`。默认顺序为模型默认值、文件、显式映射的环境项、命令行。后者覆盖前者，保留来源位置。数组默认整体替换 |

进程结果包含正常退出、信号或平台终止信息。`status.success()` 仅对正常退出码零成立。`status.as_error()` 在失败分支返回 `std::unexpected<Error>`。非零退出仍保留两路输出。每路默认捕获至 1 MiB，超限继续排空并标记截断，可选超限终止。管道组合关闭未使用端，报告每个阶段的状态，禁止只等最后一个阶段导致死锁。

取消一次 `wait` 不自动杀进程，调用方仍持有 `Child`。独立同步子进程的 `wait` 或 `close` 完成回收，遗漏时析构按已声明的终止与等待策略兜底，可能阻塞，禁止在循环线程使用。异步子进程注册到父作用域，由父异步清理。进程树控制须明确请求进程组或 Job 等能力。平台不能保证时报告不支持。Windows 参数编码、可执行文件查找、句柄继承及 Unix 信号语义分别验收。

## 时间、日常工具和观测

| 使用方式 | 包与边界 |
| --- | --- |
| `now()`、`monotonic_now()`、`time::parse(text)`、`time::format(time, zone)` | system。沿用 chrono，墙钟用于时间戳，单调时钟用于耗时与期限。时区数据库可选，夏令时歧义须显式处理 |
| `random_bytes(MutableBytes) → Result<void>`、`uuid() → Result<Uuid>` | 系统随机源和独立 UUID 包。默认 UUID v4。随机源不可用时失败。可重放测试使用单独的带种子引擎 |
| `telemetry::log(level, event, fields)`、`telemetry::start_span(name)` | 结构化字段，作用域记录结束，任务继承关联 ID。默认脱敏，队列有容量，导出失败走独立计数。未链接导出器时不启动后台任务 |
| `testing::case_`、`testing::expect`、`testing::property` | 开发包接入已有 [测试适配器](../../support/cx/test.hpp)。记录随机种子、最小反例和重放参数。可注入虚拟时钟、临时目录、伪传输层 |
| `bench::measure(name, fn, opts)` | 独立开发包。区分预热、采样、校验和计时区间，导出原始结果、平台和构建配置。保留 [trace](../../support/cx/trace.hpp) 的已有语义 |

优先让 `cx test`、文档示例、基准和符号查询消费同一组可重放用例。这里的适配入口均为候选设计。数据库、RPC、GPU 等独立包复用错误、作用域、流和模型契约，按自己的版本与平台矩阵演进。
