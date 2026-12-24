# cx-api

CX 的原生 C++/Cpp2 API 框架。使用 `CX::API`、`cx-api` workspace 依赖或 `import cx.api;` 消费。应用由 `App` 管理路由并通过 `RouteSpec` 声明方法、路径和模型。

## 原生工程入口

```text
cx run -p cx-api-example -- --host 127.0.0.1 --port 8080 --workers 4 --keep-alive-requests 32
cx run -p cx-api-example -- --openapi
```

示例注册 POST /echo，接受和返回 `{"message":"hello"}`，在 GET /openapi.json 暴露 OpenAPI 3.1 文档，在 GET /docs 提供本地 HTML 路由说明。

工程的 [native.api] 配置可声明 host、port、workers、max-connections、io-timeout 和 keep-alive-requests，普通 cx run 使用实际 runner 参数，见 [原生运行配置](native-run.md)。

服务入口接受连接总量、工作线程数量、单连接请求上限和读写超时。RunnerCallbacks 在绑定成功后和连接处理结束后获取生命周期信息，示例将结构化日志写入 stderr。通过 App 注册依赖和 middleware；typed JSON 请求与响应共用 cx-model 描述符。

原生运行器目前以 HTTP/1.1 TCP 为服务范围。HTTP/1.1 流式响应通过 `Response::stream` 和 `ResponseStream::own()` 提供真实逐块传输，producer 拥有自身状态，App 的请求上下文与依赖作用域保留到响应释放。更多协议和部署集成继续按 roadmap 推进。

## Cpp2 示例

`cx run -p cx-api-cpp2-example` 的入口由 CXC 内建 Cpp2 前端处理，并调用原生 typed route 和 OpenAPI 文档生成。

命令示例通过 `run_interruptible` 将程序 SIGINT/SIGTERM 转为服务 stop token，结束接受连接并等待当前有界请求处理。文档输出模式直接生成 JSON。应用也可直接调用 `run` 并提供自有 stop token。

## 应用单元测试

`cx::api::TestClient` 直接调用真实 App::dispatch。借用 App，构造拥有型 TestRequest，支持 method/path、query、headers、byte/JSON body，并在指定上限内收集流式响应及 trailer。适用于类型化路由、依赖替换与 middleware 的进程内测试。

## 协作异步 handler 与访问策略

`add_async` 使用 Core Async 的 EventLoop 和 Task<http::Response>。调用者提供接受 RequestContext、EventLoop 和 stop token 的协程，适配器为当前请求驱动协作式任务及其取消处理，超时或调用预算耗尽返回 504。

`authorize` 支持显式 route-local AccessPolicy、401/403 结构化错误及可选 challenge。OpenApiInfo 可描述 HTTP bearer/basic、apiKey、全局及 operation-specific security requirements。应用可将实际策略和 OpenAPI 元数据一起配置。

通过 `cx run -p cx-api-parameters-example -- --openapi` 可使用包含 path/query/header/cookie 类型化参数的原生示例。参数描述与实际 handler 绑定及文档生成共用，见 [类型化参数](../api-parameters.md)。

`cx run -p cx-api-sse-example` 提供实际有限 Server-Sent Events 响应，sse_response 复用 Core HTTP 事件编码及 ResponseStream，每次产生完整事件后进行 HTTP chunked 发送，拥有 producer 与显式事件/字节上限。示例包括本地 EventSource 页面，见 [SSE](../api-sse.md)。

应用可以显式抛出拥有型 HttpError，提供 HTTP Problem Details status/title/detail/errors 等公开信息。普通、typed JSON、typed parameter 及协作异步 handler 使用统一响应，OpenAPI typed JSON 路由自动声明实际 400/413/415/422/500 问题响应，可由 RouteSpec 显式覆盖。

可选 CX::APIFiles / cx-api-files / import cx.api.files 提供 stream_file_response：调用者显式选择本地 File/Path/FileRef，按块读取真实 file handle 并通过 ResponseStream 发送，支持 content type、有限数据/块上限、下载名称及 EOF/错误资源管理，见 [文件响应](../api-files.md)。

HTTP 公共类型区分 URLencoded FormEntry 与拥有型 FormDataEntry，multipart legacy 描述使用 MultipartContentDisposition，媒体头使用 ContentDisposition。应用可同时包含 cx/http.hpp 和 multipart 表单、文件响应以及通用媒体接口。

mount_docs 的 interactive_requests 选项提供本地 Try request 表单，仅注册路由上的用户显式发送操作，适用 path/query/header 与 JSON body。同源请求、有限响应展示和超时，原生 cx-api-example 已开启。

add_multipart 在普通 App route 中实际解析有界 multipart/form-data。MultipartFieldSpec 声明文本或上传文件、required/repeated/max_count，同一声明生成 OpenAPI；上传拥有 bytes 与文件名/媒体/part metadata，文本可复用 field<T> 或 cx-model 的 form 解码。原生 cx-api-upload-example 提供本地表单与摘要响应，见 [Multipart](../api-multipart.md)。

add_form<In,Out> 提供原生 application/x-www-form-urlencoded 类型化 model handler 与 JSON 输出，复用 CoreHTTP 的真实 form_model codec、Problem Details 和 OpenAPI。

通用 http_problem_schema 为 typed body、参数、multipart 与协作式 async handler 提供统一的 Problem Details JSON Schema，异步超时声明 504 响应。

## 应用生命周期

通过 `app.lifespan().add(...)` 注册拥有型 startup hook。每个 hook 可获取应用存活期资源并返回释放动作。正常 runner 在监听绑定后、开始请求处理前按登记顺序启动，在停止接收、等待工作线程以及 shutdown callback 结束后按逆序释放。发生 startup 部分失败、callback 失败或服务错误时，也会释放已经取得的资源，并尝试所有 cleanup。OpenAPI-only 调用仅生成文档。

```cpp
app.lifespan().add([logger] {
    // 可以在这里获取应用级资源。
    return [logger] { (void)logger->flush(); };
});
```

## 内容协商

`add_negotiated(app, route, representations)` 允许一个 operation 显式声明多种响应媒体类型。每个 `ResponseRepresentation` 包含 BodySpec 和实际 Handler。Core HTTP 按 Accept 及其 q 值选择一个 representation，缺省采用声明中的首项。成功响应带有对应 Content-Type 和 Vary: Accept，未找到可接受媒体类型返回 406，无法解析已支持的 Accept 语法返回 400；OpenAPI 同一 status 的 content 同步包含每种媒体与 schema，文档页面也显示各项。首批适用于参数为空的具体媒体类型、通配范围及 q 权重。

原生测试工程 cx-api-test-example 由 cx-test 提供用例注册、断言与报告，调用真实 TestClient。可通过 cx test -p cx-api-test-example 使用，覆盖 typed JSON、模型字段类型错误及 /openapi.json 内容。

## 请求访问日志

可选 `cx-api-logging` / `cx.api.logging` / `CX::APILogging` 通过 `access_log(shared_logger, options)` 返回普通 App middleware。每次准备响应时生成结构化 method、status、handler_us、streaming 字段，以及按配置省略或截断的 query-free path；4xx/5xx 使用相应日志级别。记录的是 handler 完成时间，流式 body 的发送时间由服务传输阶段承担。普通 `cx-api-example` 已实际使用此 middleware，日志写 stderr。 sink 的失败不会改变 HTTP 响应。

DocsPageOptions 可指定普通本地文档路由 path、OpenAPI JSON 链接 openapi_path 与交互开关。RouteSpec::include_in_schema=false 保留真实 HTTP 路由，同时将其从 OpenAPI 和文档页面移除；文档端点自身也采用该声明。

显式命令 cx api serve -p cx-api-example --host 127.0.0.1 --port 8080 进入相同普通原生构建/启动图。cx api openapi -p cx-api-example 输出应用的 OpenAPI 文档。命令要求被选择应用声明 [native.api]；普通 cx run 与 cx dev run 入口也继续使用同一配置。

[native.api] 和显式 cx api 命令还提供 max-request-bytes、max-response-bytes、max-head-bytes、max-header-fields、listen-backlog。启动器将这些参数传给真实 TCP listener 和 HTTP head/body/response 预算。

ResponseSpec.headers 支持显式响应 header schema、required 和描述，OpenAPI 与本地文档会同步展示。内容协商的 Vary 和文件 Range 的 Content-Range、Accept-Ranges、Content-Length 已采用此声明。

BackgroundTasks 提供拥有型有界任务集合，在实际响应发送完成后按注册顺序执行，同一响应副本共享一次性 completion。TestClient 使用相同收集完成路径。详情见 background-tasks.md。

正常服务 stop token 现在传入每个实际 HTTP Request/RequestContext。异步 handler 在服务取消时唤醒当前 EventLoop 并释放协程，返回 503；请求尚未调用 handler 时也可取消。TestRequest::cancel_with 支持同一进程内调用契约。服务端不接受取消后的后继 keep-alive 请求，已存在的阻塞 socket I/O 仍由配置超时约束。
