# 异步运行时、并发与网络

[CX Core 提案](../core.md) · [流协议](io.md) · [进程与 HTTP](apps.md) · [验收](evidence.md)

对应 18.6。可选并发包的第一批源码已提供 [StopSource/StopToken/Deadline](cancellation-implementation.md)、[有界通道](channel-implementation.md)和[阻塞作业 Executor](executor-implementation.md)，可通过 `<cx/async.hpp>` 或 `cx.async` 使用，集中在[第二批开发工作区](../../examples/core-next/README.md)。这些是未编译、未运行的源码增量。

下文的 `Task`、`scope`、协程 I/O 运行时和网络仍是完整设计。接入宿主事件循环、控制线程或实现新设备时，再使用执行器和后端接口。

## 任务从哪里开始

```cpp
cx::Task<cx::Text> read_page(cx::Url url) {
    auto page = co_await cx::fetch(std::move(url));
    if (!page) co_return std::unexpected(page.error());
    if (!page->ok()) co_return std::unexpected(page->status_error());
    co_return co_await std::move(*page).text({.max_bytes = 65536});
}

// 在同步 main 中，显式进入一次异步环境。
auto result = cx::block_on(cx::timeout(3s, read_page(std::move(url))));
```

本例把下载正文计入三秒的预算。若把 `timeout` 只包在 `fetch` 外层，则只限制取得响应头的阶段。

| 类型或操作 | 创建、执行和结束 |
| --- | --- |
| `Task<T, E = Error>` | 冷启动、只移动、只能消费一次。调用入口可分配任务帧、取得参数所有权，首次调度前不发起底层 I/O。丢弃未启动任务释放参数 |
| `co_await task → Result<T, E>` | 等待值或错误。任务体可 `co_return T`、`std::unexpected<E>` 或同型 `Result`。`Task<void>` 统一传回 `Result<void>`，成功写 `co_return cx::ok()` |
| `block_on(task, opts) → Result<T, E>` | 创建临时运行时，驱动根任务，收尾后返回。成功值与错误均须可脱离该运行时。禁止在正在驱动的循环线程嵌套调用 |
| `Runtime::create(opts) → Result<Runtime>` | 显式复用。`rt.block_on(task)` 可顺序驱动多个根任务。`rt.executor()` 获取轻量投递能力，`rt.shutdown()` 停止接收、请求取消并收尾 |
| `scope(fn) → Task<T>` | 持有 `fn` 至清理完成，调用 `fn(TaskGroup&) → Task<T>`。正常、提前返回、异常与取消都经过异步收尾 |
| `group.spawn(Task<T>) → Result<Join<T>>` | 注册成功后调度。超过组容量在启动前失败。`Join<T>` 只允许一次取结果，丢弃票据不会令任务脱离组 |
| `group.request_stop()`、`group.join() → Task<void>` | 前者可重复。后者关闭新注册，等待子任务和底层请求归还。可等待每个子任务后再关组 |

临时运行时的根结果不得含活跃的 `TcpStream`、`Server`、尚需读取的 `ClientResponse` 等关联资源。静态可判定时拒绝此类结果，其余在根作用域退出前检查、关闭并返回 `cx.async.resource_escape`。需要跨调用复用时，显式保持 `Runtime` 存活，在其执行器上继续操作，关停前先清理所有关联资源。

除非特别指出，组合器首版使用 `E = Error`。自定义错误须有 `from_system(Error)` 转换以表达调度失败、超时和取消。没有转换的类型只能先在任务体内显式映射。托管配置下未捕获的用户异常在任务边界转为 `cx.async.callback_failed`，只保留受限诊断，禁异常配置要求对应回调满足其不抛约定。任务创建时的分配行为另行标注。

### 两个任务共享一个作用域

```cpp
// a 和 b 是拥有型 URL。组保存闭包，子任务按值取得各自的参数。
auto sizes = co_await cx::scope(
    [a = std::move(a), b = std::move(b)](cx::TaskGroup& group) mutable
        -> cx::Task<std::array<std::size_t, 2>> {
        auto left = group.spawn(read_page(std::move(a)));
        if (!left) co_return std::unexpected(left.error());
        auto right = group.spawn(read_page(std::move(b)));
        if (!right) co_return std::unexpected(right.error());

        auto x = co_await std::move(*left);
        if (!x) co_return std::unexpected(x.error());
        auto y = co_await std::move(*right);
        if (!y) co_return std::unexpected(y.error());
        co_return std::array{x->utf8().size(), y->utf8().size()};
    });
```

两个子任务先启动，再按所需顺序取结果。`co_await std::move(join)` 返回 `Result<T>`。若第二次注册失败，第一个子任务仍由作用域清理。没有通过第二次注册的任务保持未启动。仅需全部结果时优先用下文的 `all`。

**作用域边界。** 组由 `scope` 拥有，不能独立栈构造或返回。正常返回等待剩余任务。首个子任务错误、组回调异常、组回调提前失败返回或父取消触发兄弟取消，然后等待收尾。显式处理单个失败的路径使用 `all_settled`，组默认遇错取消。组报告首个终态错误，其余错误保留在有限诊断中。禁止在循环线程用阻塞析构代替异步收尾。

**借用边界。** 默认按值把参数放入任务帧。直接传入临时 `span`、`string_view` 或捕获短命局部引用的回调不具备跨挂起保证。借用任务所需存储须覆盖整个 `scope` 的收尾，尤其不能依赖组回调中先于收尾销毁的局部对象。普通编译器使用显式拥有者或复制。Strict 可按作用域证明接受更多借用，未知情况拒绝危险重载。执行器、分配器和后端状态同样遵守此规则。

## 组合操作

```cpp
auto both = co_await cx::all(cx::fetch(a), cx::fetch(b));
auto each = co_await cx::all_settled(cx::fetch(a), cx::fetch(b));
auto one  = co_await cx::race(cx::fetch(a), cx::fetch(b));
```

| 调用 | 返回类型 | 发生失败或竞争时 |
| --- | --- | --- |
| `all(Task<A>, Task<B>, …)` | `Task<tuple<A,B,…>>` | 按输入顺序收集。首错取消同伴，收尾后返回主错误 |
| `all_settled(tasks…)` | `Task<tuple<Result<A>,Result<B>,…>>` | 每项单独记录。外层错误只表示组合本身无法完成，如父取消或调度失败 |
| `race(Task<T>…)` | `Task<Winner<T>>` | 至少一项。首个终态获胜，成功带输入序号和值，失败带序号和原因，其余取消并回收 |
| `map_concurrent(items, n, fn)` | `Task<vector<T>>` | `n > 0`，输入有界，最多 n 个活跃任务，按输入顺序输出。无界输入使用流和通道 |
| `sleep(duration)`、`sleep_until(deadline)` | `Task<void>` | 使用单调时钟。负时长报错，零时长让出一次调度 |
| `timeout(duration, task)` | `Task<T>` | 首次调度起算。取父截止时间和本地期限较早者。到期先请求取消，再等待清理 |
| `retry(policy, factory)` | `Task<T>` | 每次由工厂生成新任务。限制总时间、次数、退避与抖动。父取消立即停止新尝试 |
| `spawn_blocking(fn)` | `Task<T>` | 进入有界工作队列，结果投递回原执行器。队列满时按选项等待或失败。已运行的阻塞函数必须自己配合取消 |

组合器的值槽位把 `void` 映射为无数据的 `Unit`，避免构造 `tuple<void>` 或 `vector<void>`。单个 `Task<void>` 和 `all_settled` 内的 `Result<void>` 保持原类型。

首个终态由串行化的完成点决定，同一批就绪事件按输入位置打破平局。取消输家不会撤销它已完成的外部操作。重试默认一次尝试，须明确给出可重放工厂、可重试错误集合及幂等保证。已部分写入、来源已被消费或提交状态未知时，必须提供业务恢复协议。HTTP 方法名不足以证明业务可安全重试。

## 取消和资源归还

`StopSource::request_stop()` 单向、幂等。`StopToken::stop_requested()` 观察请求。子作用域继承父取消，局部取消不自动波及父的其他操作。`request_stop` 的返回值只能说明是否首次发出请求。后端未必能打断已执行的工作。超时后的返回可能晚于指定期限。

| 操作支持的取消保证 | 取消成功时允许得出的结论 | 例子 |
| --- | --- | --- |
| `total` | 没有可见副作用 | 尚未交给后端的排队请求 |
| `partial` | 副作用已知，进度有精确定义 | 已确认前缀的分块传输 |
| `terminal` | 后续状态无法保证，只允许关闭或销毁资源 | 部分帧已发出且协议无法恢复 |

操作声明支持的保证，结果记录实际后果。若调用者设置 `require_cancel` 且能力不够，在开始前拒绝。默认尽力取消。期限先赢时返回超时和最终已知进度，即使后台随后完成写入也保留提交状态。正常结果先赢则后续计时器无效。清理错误作为相关诊断保留。

```mermaid
flowchart TD
    A["创建任务"] --> B["注册请求并持有资源"]
    B --> C["后端执行"]
    B --> D["启动失败"]
    C --> E["正常完成或错误"]
    C --> F["超时或取消请求"]
    F --> G["等待回调或确认未提交"]
    E --> H["仲裁结果并收集进度"]
    G --> H
    D --> H
    H --> I["解除借用并回收操作资源"]
    I --> J["发布一次结果"]
```

同一请求可收到取消信号、底层回调和关闭通知。图中的汇合点记录获胜事件及后续副作用，预先登记的计时器和回调必须撤销或隔离。操作私有存储要等最后一次底层访问结束才能释放。返回给调用者的拥有型结果和可复用长寿命句柄继续有效。关闭资源还需等待相关请求归还及最终关闭通知。没有“每次取消都立即完成”的假设。

## 执行器与背压

- `RuntimeOptions` 提供循环线程数、工作线程数、队列容量和缓冲预算。首版默认单循环，按需启动有界工作池。后端若使用共享池，必须披露实际隔离与配额。计算密集任务显式指定工作执行器。
- `Executor::post(fn) → Result<void>` 排队，允许跨线程投递。关联句柄的完成在所属执行器串行化。立即完成也不在启动函数内部重入用户代码。`Executor::current()` 只在运行时作用域内有效。
- `channel<T>(capacity) → Result<pair<Sender<T>, Receiver<T>>>`。容量必须为正。`send(T) → Task<void, SendError<T>>` 满时等待，`try_send(T) → Result<void, SendError<T>>` 满时立即失败。`SendError<T>` 含根因、交付状态和可选未交付值。操作已接管值且确认未入队时交还原值。`recv() → Task<optional<T>>` 在所有发送端关闭且排空后返回空。接收端关闭唤醒生产者。入队即提交。取消或超时不能把已交付值退还给发送方。
- `AsyncMutex::lock() → Task<Guard>` 和 `Semaphore::acquire(n) → Task<Permit>` 返回作用域令牌，取消的等待者不消耗配额。禁止拿着阻塞锁跨挂起。默认流队列同时限制块数量和总字节，满时暂停上游读取。丢弃策略只在显式允许丢失的事件流启用并记录数量。

## 网络与适配层

| 接口 | 约定 |
| --- | --- |
| `net::Endpoint::parse(text) → Result<Endpoint>` | 仅解析数值地址和端口。主机名解析显式使用 `net::resolve(host, service) → Task<vector<Endpoint>>` |
| `net::connect(endpoint, opts) → Task<TcpStream>` | 返回独占流。每方向最多一个活跃操作。`split()` 消费流并返回读写半部。`shutdown_write()` 等待已接受的输出 |
| `net::listen(endpoint, opts) → Task<Listener>` | `accept() → Task<TcpStream>`。停止接受后唤醒挂起请求，已建立连接由各自所有者管理 |
| `net::bind_udp(endpoint) → Task<DatagramSocket>` | `send_to`、`recv_from` 保留数据报边界、来源、截断标志与长度。零字节报文有效 |
| `tls::connect(stream, server_name, opts) → Task<TlsStream>` | 单独依赖提供方，默认校验证书链与目标名称。未配置所需能力时连接失败。禁止自动降级到明文 |

适配器需要提供执行器投递、定时器、请求启动、取消、关闭和能力查询。启动只有两种结果。拒绝表示后端未接管且不会回调，成功表示后端接管并最终送回一个完成通知。若底层有多次事件，由适配器聚合为单次操作。流订阅的每次 `next` 独立满足该规则。句柄保持后端要求的稳定地址，移动 C++ 外壳只转移所有权。

可选 libuv 适配器处理循环亲和性、请求寿命与延迟关闭。可选 Asio 适配器转换执行器、完成签名和取消能力。原生适配器允许独立评估系统接口。宿主可借入驱动中的执行器，须约定宿主持续推进到收尾结束。CX 不接管借入的循环。公共头文件不暴露 `uv_*`、Boost 模板或平台句柄布局。
