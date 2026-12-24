# CX Core API 设计提案

[路线图第 18 项](../ROADMAP.md) · [值与内存](core/values.md) · [文件与流](core/io.md) · [异步与网络](core/async.md) · [应用 API](core/apps.md) · [验证与验收](core/evidence.md)

**状态　基础值与同步流已实现，文件功能继续推进。** 本文和五份分册保留完整设计；具体已落地接口以头文件和各实现说明为准。Core 0.8 已包括值、文本、集合、同步读取和文本写入，独立 `cx.fs` 提供文件端点和身份。下一批文件定位、文件描述与内存快照、原子替换、目录操作从[本地开发工作区](../examples/core-files-next/README.md)接入；本轮为未编译、未运行的源码实现，尚未进入公开 SDK。下文异步、HTTP 和形式化部分继续作为设计。

文件开发入口是 `<cx/fs.hpp>` 或 `import cx.fs;`，基础 `<cx/core.hpp>` 保持独立。普通 CMake 工程可链接 `CX::CoreFS`；本地 CX 示例共用工作区内的 `cxcore` 与 `cxcore-fs`，无须改动现有注册表版本。各入口与返回类型见[文件与流](core/io.md)及对应实现说明。

第二批源码增加有界错误上下文、文本/二进制工具、可续传复制、文件区间和直接文件复制，并以可选 `cx.async`、`cx.app` 接入取消、通道、阻塞作业、进程、环境和参数。[第二批功能入口](core/next-implementation.md)列出真实接口与本地开发包；这一批同样只推进源码，未执行编译或校验。

希望一个普通 C++ 项目从一次文件复制开始，随后能把同一份数据接到流、子进程或 HTTP，直到需要控制复制策略、内存和并发时才接触这些选项。只做整数检查的库仍能独立使用。

## 先看调用点

```cpp
// 同步。file 只保存路径，text 校验 UTF-8，write 允许流式复制。
auto config = cx::file("app.toml").text();
auto backup = cx::write("app.bak", cx::file("app.toml"));
auto saved  = cx::write_atomic("status.txt", "ready\n");

// 显式参数数组。非零退出是进程结果，启动失败才是另一条错误路径。
auto git = cx::run({"git", "status", "--short"});

// 异步。以下两行位于任务体内，使用当前作用域的执行器。
auto pages = co_await cx::all(cx::fetch(url_a), cx::fetch(url_b));
auto first = co_await cx::timeout(2s, cx::fetch(url_c));
```

这些是互相独立的调用片段。例中省略头文件、`std::chrono_literals` 和调用者对结果的处理。下面给出两个带错误路径的完整用法草图。

### 路径一　接收外部下标

```cpp
#include <array>
#include <cx/core/bounded.hpp>

cx::Result<int> lookup(const std::array<int, 100>& table, int raw) {
    using Index = cx::Bounded<int, 0, 99>;
    auto i = Index::make(raw);
    if (!i) return std::unexpected(i.error());
    return cx::at(table, *i);
}
```

`at` 要求整个区间能放进静态长度。把长度改成 99 会在调用点得到约束失败。对当前长度可能变化的容器用 `try_at`，保留每次访问需要的检查。详见[范围与借用](core/values.md)。

### 路径二　把下载流写到文件

```cpp
#include <cx/http.hpp>
#include <cx/async_io.hpp>

cx::Task<cx::Transfer> download(cx::Url url, cx::Path out) {
    auto response = co_await cx::fetch(std::move(url));
    if (!response) co_return std::unexpected(response.error());
    if (!response->ok()) co_return std::unexpected(response->status_error());
    co_return co_await cx::async::write_atomic(
        std::move(out), std::move(*response).body());
}
```

`fetch` 在收到最终响应头时返回。HTTP 错误状态由调用方决定如何处理。`body()` 移交一次性流，文件端通过背压限制内存。写入同目录临时文件，提交后发生的持久化失败须带上“已替换”状态。取消或失败后的恢复见[文件与流](core/io.md)。`Task<T>` 的等待结果是 `Result<T>`，任务体可直接传回同型结果。

## 从三个项目借什么

| 参考 | 采用的做法 | 在 CX 中的决定 |
| --- | --- | --- |
| [Boost 库目录](https://www.boost.org/libraries/) 与 [Safe Numerics](https://www.boost.org/doc/libs/latest/libs/safe_numerics/doc/html/safe_range.html) | 按需组合库，把值域放进类型 | 先复用标准类型。只为额外不变量、资源协议或可恢复失败增加类型 |
| [Boost.Iostreams](https://www.boost.org/doc/libs/latest/libs/iostreams/doc/functions/copy.html) 与 [Asio](https://www.boost.org/doc/libs/latest/doc/html/boost_asio/overview/core/cancellation.html) | 来源和目标可组合，取消有不同强度 | 同步借用双方时不擅自关闭。进度、可恢复性和取消后果对调用者可见 |
| [libuv 的运行模型](https://docs.libuv.org/en/v1.x/design.html)、[句柄](https://docs.libuv.org/en/v1.x/handle.html)与[请求](https://docs.libuv.org/en/v1.x/request.html) | 区分执行环境、长寿命资源、单次操作 | 循环归属、稳定地址、回调与关闭顺序在适配层处理。对外暴露拥有型资源和结构化任务 |
| [Bun 文件](https://bun.sh/docs/runtime/file-io)、[进程](https://bun.sh/docs/runtime/child-process)、[服务](https://bun.sh/docs/runtime/http/server) | 常用操作有短入口，文件与响应体可直接组合 | 默认参数有界，阻塞方式从名称可见，短入口直接使用同一组底层契约 |

以上是设计参照。Boost、libuv、Bun 均不成为基本安装的强制依赖。异步后端通过同一组契约测试和性能实验选型。

## 如何找到 API

| 用户任务 | 最常用的表达式 | 进一步控制 |
| --- | --- | --- |
| 校验数值、切片、管理内存 | `Bounded::make`、`at`、`try_at`、`slice` | [错误、算术、视图、集合、文本](core/values.md) |
| 读写、复制、压缩、遍历目录 | `file`、`write`、`write_atomic`、`glob` | [偏移、短写、恢复、流适配](core/io.md) |
| 并发、超时、限流、通信 | `scope`、`all`、`timeout`、`retry`、`net::connect` | [运行时、调度、取消、通道、TCP、UDP](core/async.md) |
| 配置、命令、进程、测试 | `env`、`run`、`spawn`、`cli::parse` | [平台服务与开发工具](core/apps.md) |
| 数据与 Web | `parse<T>`、`schema<T>`、`fetch`、`serve` | [模型、JSON、HTTP、WebSocket](core/apps.md) |
| 了解开销、失败和证明范围 | 符号记录、诊断编号、义务 ID | [Strict、Formal、Agent 和验收矩阵](core/evidence.md) |

## 包与依赖

每行列出拟议的安装单元、入口与直接依赖。`cxcore` 随 SDK 提供，也允许普通编译器独立消费。其他包独立声明和锁定。短名随所属包导出，`import cx.core;` 只引入第一行。

| 包 | 示例头文件 / 命名模块 | 直接依赖和边界 |
| --- | --- | --- |
| `cxcore` | `<cx/core/bounded.hpp>`、`<cx/core.hpp>` / `cx.core` | 标准库、目标 ABI。细粒度头可单独使用 |
| `cx-io` | `<cx/io.hpp>` / `cx.io` | core，文件、路径、流、同步终端 |
| `cx-system` | `<cx/system.hpp>` / `cx.system` | core、io，时钟、环境、同步进程与主机服务 |
| `cx-async` | `<cx/async.hpp>` / `cx.async` | core、选定执行后端，任务、定时器、通道 |
| `cx-async-io` | `<cx/async_io.hpp>` / `cx.async_io` | async、io，异步传输。进程桥 `cx-async-process` 另依赖 system |
| `cx-net` | `<cx/net.hpp>` / `cx.net` | async-io，地址、DNS、TCP、UDP。TLS 单独适配 |
| `cx-model` | `<cx/model.hpp>` / `cx.model` | core，显式描述、校验计划、可选反射 |
| `cx-json` | `<cx/json.hpp>` / `cx.json` | model，JSON 编解码与 Schema |
| `cx-http` | `<cx/http.hpp>` / `cx.http` | net，HTTP 客户端与服务端。`cx-http-json`、WebSocket、TLS 按需加入 |
| 应用包 | `cx-cli`、`cx-config`、`cx-codec`、`cx-digest`、`cx-uuid` | 按功能声明依赖。数据库、RPC、张量、GPU、FFI 和 Agent 工具可独立发布 |
| 开发与观测 | `cx-testing`、`cx-bench`、`cx-telemetry` | 测试与基准只进开发依赖。应用可显式链接观测组件。Lean 只用于验证 |

`core` 等简称指表中对应包。`io` 的通用接口不引用网络或 HTTP。高层包持有适配器，例如响应体自身实现异步读取能力。传输方向可逆，依赖方向保持单向。同步文件复制不初始化运行时。基本库不隐式装入 JSON、网络、证书、线程池或 Lean。已有 C ABI、运行库、分配与异常机制由目标工具链提供。

## 读签名时的约定

1. 分册用 `f(args) → T` 表示 C++ 调用形状，默认在 `cx::` 下。`T&` 借用，`T&&` 消费，拥有型值按值传入。`opts` 表示相应的具名选项结构体，可用指定初始化。文档以最少参数展示默认调用。省略的模板约束由表内契约给出。
2. `Result<T, E = Error>` 表示可恢复失败，`optional<T>` 表示正常缺失。`Task<T, E = Error>` 等待后得到一个 `Result<T, E>`。两者均要求消费结果。`void` 表示成功不携带数据。错误和缺失不得混用。
3. 同名操作的阻塞属性固定。`write`、`run` 同步，`async::write`、`async::run` 异步。只提供异步入口的 `fetch` 等直接返回任务。禁止按调用上下文偷偷切换。异步入口接管参数，跨挂起借用限于有明确收尾协议的作用域。
4. 默认不无限收集数据、不自动重试副作用、不启用 shell。显式区分字节、文本与系统路径。文件和网络写入都需要报告可确定的副作用。平台缺少必需能力时返回 `unsupported` 或编译期约束失败。
5. 用户可从短入口逐步下沉到句柄、流和执行器。自定义类型通过最小能力接口接入。禁止向 `std` 添加通用声明。命名模块与头文件共享声明来源，不把某一编译器的 BMI 当作跨工具链资产。

## 兼容性和发布次序

- 托管基线为 C++23。独立头文件以标准编译器为验收对象。CXC 可附加 Strict 诊断和实验反射。无宿主子集只承诺探测通过的、无分配的整数检查、固定视图与简单错误记录。缺失标准设施时列明缺项。
- [CLI 私有头](../src/cx.hpp) 的异常与子进程返回值在首批实现中移入 `cx::internal::Failure`、`cx::internal::ProcessResult`，释放 `cx::Error` 与 `cx::Result<T>` 公共名称；两种头文件包含顺序分别编译核对。`Path`、`env`、`write` 等现有工具名称在对应公共 API 落地前继续隔离，不能靠包含顺序解决 ODR 冲突。其余表中接口仍按各分册计划验收，见[首批实现范围](core/bounded-implementation.md)与[字节与文本视图增量](core/text-implementation.md)。
- 保留 [safety.hpp](../support/cx/safety.hpp)、[boundary.hpp](../support/cx/boundary.hpp)、[test.hpp](../support/cx/test.hpp) 和 [trace.hpp](../support/cx/trace.hpp) 的路径与行为。`cx::json` 已是测试别名，JSON 响应用 `Response::json`。`cx::trace<N>` 继续支持常量求值，运行期追踪用 `cx::telemetry`。
- 同一 C++ ABI 可传标准类型。Cpp2 以同一声明调用，验证移动、输出、失败与源位置映射。跨 CRT、插件或编译器 ABI 时使用带版本的 C 接口、长度明确的缓冲和创建方释放函数。异常不能越界。异步桥还需约定回调线程与最终释放通知。
- **首批**验证有界下标和同步文件传输两条路径。**第二批**验证任务作用域、进程、网络和模型。**第三批**验证 HTTP 组合与应用包。每批执行相应的 18.8 和 18.9。先用原生和候选适配器比较编译、体积、吞吐与取消行为，再定后端。所有路线图项继续保持未勾选。
