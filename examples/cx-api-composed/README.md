# CX API composed routes

这个示例将描述式嵌套路由交给实际 `App::add`，服务和 OpenAPI 使用同一份路由。普通入口是 `cx run -p cx-api-composed-example`，CMake 目标是 `cx-api-composed-example`。这些是使用入口；本轮只提交源码，没有构建或启动服务。

示例的 `[native.api]` 使用本机 `127.0.0.1:8080`。`main.cpp` 复用 CX API 的 runner、文档页和 OpenAPI 输出；`application.hpp` 也被进程内 TestClient 单测直接使用。

| 请求 | 实际行为 |
| --- | --- |
| `POST /v1/ranges`，JSON `{"start":2,"end":5}` | typed 解码后执行跨字段规则，成功返回 `201` 与 `{"length":3}`；负起点或倒序返回 `422` |
| `GET /v1/orders/open?sort=desc`，`X-View: full` | path/query/header 映射为 C++ enum；缺少可选参数使用处理函数默认值；未知值、空值或重复值返回 `422` |
| `GET /v1/messages/greeting`，`Accept-Language: fr` | 返回本地法语表示，并设置 `Content-Language` 和合并 `Vary`；没有可接受语言为 `406`，错误 q-value 为 `400` |
| `GET /v1/catalog?limit=2` | 返回真实本地三条记录的第一页和不透明的 `after-beta` 游标 |
| `GET /v1/catalog?cursor=after-beta` | 返回最后一条本地记录；未知游标返回 `422` |
| `GET /v1/catalog/lookup?name=beta` | `std::expected<CatalogItem, TypedProblem<LookupError>>` 的成功值序列化为 JSON；未知名字映射为 `404` Problem Details |

`RouteGroupComposition` 拥有注册描述和 handler 副本，父/子 group 合并 prefix、operation ID、tags 和参数。完成注册后描述对象可释放；App 拥有实际路由。复用描述的 handler 捕获仍遵循 C++ 的复制/共享规则。此示例没有远程数据请求、认证假设或后台进程。

完整规则和 API 入口见 `docs/api-composition.md`。对应单测源码是 `tests/api_composed_registration.cpp`，本轮未执行。
