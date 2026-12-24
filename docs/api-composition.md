# API 模型校验、路由组合与请求绑定

`<cx/api.hpp>` 和 `import cx.api` 公开本文接口。它们使用实际 `App::add`、请求上下文、Problem Details、JSON 模型编解码和 OpenAPI 生成路径。`examples/cx-api-composed` 提供可调用的本地应用源码，workspace 包名为 `cx-api-composed-example`。

`RouteGroupComposition` 保存一个可复用的注册描述；`group(RouteGroupOptions)` 创建它拥有的子组，`add(RouteSpec, Handler)` 返回注册结果，`register_into(App&)` 或 `register_into(const RouteGroup&)` 将所有描述交给实际 App。组继承路径 prefix、operation ID prefix、tags 和参数。参数按 location/name 覆盖，header 名忽略大小写；单层重复声明、非法 prefix、重复 operation ID 和明确的同 method/path 冲突会返回错误。App 对实际 router 的歧义及容量保留最终决定权，插入期间的 App 错误可能留下此前已经插入的路由。

`add_typed`、`add_validated_typed`、`add_parameters`、`add_enum_parameters`、`add_language_negotiated`、`add_cursor_paginated` 和 `add_problem_route` 都可用于 App、借用 App 的 RouteGroup 或拥有描述的 RouteGroupComposition。它们最终使用相同的注册函数，不引入另一个路由引擎。描述和已注册 handler 的复制不意味着深复制用户捕获的共享状态。

## typed 模型的跨字段规则

`add_validated_typed<In, Out>(application, spec, validator, handler, status)` 在现有 JSON 解码成功后调用 `validator(const In&, ModelIssues&)`。规则用 `{path, code, message}` 记录问题；有问题时返回 `422 application/problem+json`，业务 handler 不执行。解码失败时 validator 和 handler 都不执行。路径由应用明确给出，例如 `items[2].end`，没有推测源位置。公开响应最多包含 64 个问题；验证器和 handler 可以拥有 move-only 状态。显式 HttpError 保留公共错误，其他异常经现有边界返回私有 `500`。

## enum 参数与 path 参数

用 `EnumMapping<E>{{"wire-value", E::value}, ...}` 声明公开拼写，再通过 `enum_path<E>`、`enum_query<std::optional<E>>`、`enum_header<E>` 建立 owning 描述。`add_enum_parameters(application, spec, std::tuple{...}, handler)` 实际绑定请求并生成相同的 OpenAPI 字符串 enum。它不把字符串强转为枚举底层整数。处理函数接收 `(Context, values...)` 或 `(values...)` 并返回 Response。

拼写精确匹配。未知值、必填缺失、重复 query/header 和有值但为空的可选参数是 `422`。缺少可选 query/header 则得到空 optional；path 参数始终必需。空映射和重复公开拼写在注册时返回元数据错误。

`openapi_path_parameters` 是正常 App 和 OpenAPI 共有的 path 模板/声明合同。每个完整 `{identifier}` 段必须有且只有一个 path ParameterSpec，不允许多余声明或重复模板名字；path 元数据在实际 App 注册和直接 OpenAPI 输出时均标记为 required。查询、header、cookie 的 required 状态不受此规范化影响。

## 明确的语言表示

`add_language_negotiated` 接收多个 `{language, optional BodySpec, Handler}`。请求的 Accept-Language 根据 q-value、通配符、大小写无关的精确匹配及基本前缀匹配选择明确声明的本地表示，例如 `en` 可选择 `en-US`。无偏好时按表示声明顺序选择；显式 q=0 排除适用表示。当前实现是上述语言范围子集，不进行完整语言注册表查询。

成功响应设置 Content-Language 并合并 Vary: Accept-Language，保留已有 Vary 字段；无法匹配返回 `406`，语法错误返回 `400`，两者也携带 Vary。重复语言标签、无效表示、重复成功状态或空 handler 在注册时失败。OpenAPI 描述实际成功媒体及 Vary/Content-Language 响应 header。表示处理函数仍可返回普通 HTTP Response，包括拥有完成任务的响应。

## typed errors 与 cursor page

`TypedProblem<ErrorEnum>` 配合 `ErrorProblemTraits` 或 owning `ErrorProblemMap` 将显式应用错误映射为 Problem Details。`add_problem_route` 将返回 `std::expected<ResponseOrModel, ErrorEnumOrTypedProblem>` 的函数接入正常 App，并登记成功模型和声明的错误响应 schema。runtime map 拥有其标题、详情及 type 文本；复制/移动后注册的 handler 不借用临时配置字符串。未知枚举、无效映射或未知异常使用现有私有 `500` 边界；typed extension 只能通过已声明的 Problem 字段/投影接口进入公共响应。

`CursorPageQuery` 拥有默认/最小/最大 limit、游标字节长度和参数名配置。`add_cursor_paginated` 绑定实际 query，失败为 `422`，成功时将 owning CursorPageRequest 交给处理函数。不透明游标不会被解码为宿主对象或凭空生成；应用决定游标对应的数据位置。`CursorPage<T>` 和 CursorPageRequest 提供实际模型字段，可通过同一 JSON 编解码入口使用。OpenAPI 包含 limit 的边界/default；游标的 UTF-8 字节边界明确记在 `x-cx-minBytes`、`x-cx-maxBytes`，避免把多字节值的字节数误报为 Unicode 字符下限。

本批只写入实现、示例及单元源码，没有运行构建、测试、服务或任何校验流程。
