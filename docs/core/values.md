# 值、错误与内存

[CX Core 提案](../core.md) · [文件与流](io.md) · [模型与应用](apps.md) · [验收](evidence.md)

对应 18.2–18.4。公共接口先采用标准 C++23 的值、视图和分配器语义。下面给出额外约束及其失效条件。

## 错误与返回值

| 调用约定 | 用途 | 例子 |
| --- | --- | --- |
| `T` | 前提由类型保证的普通值 | `index.value()` |
| `std::optional<T>` | 合法缺失 | `queue.try_pop()` 返回的空队列结果 |
| `Result<T, E = Error>` | 托管配置下为 `std::expected<T, E>` 的别名 | `try_add`、`file(...).text()` |
| `Result<std::optional<T>>` | 查询可能失败，成功也可能没有值 | `env("PORT")` |
| `Result<T, ValidationErrors>` | 需要一次报告多处错误 | `parse<User>(input)` |
| `Task<T, E>` | 等待后得到 `Result<T, E>` | `fetch(url)` |

使用 `Result<void>` 的成功捷径 `ok() → Result<void>` 不分配且不抛出。所有返回结果的函数标记 `[[nodiscard]]`。`Result` 不隐含 `noexcept`。普通标准容器的分配失败遵循目标配置，禁异常构建不得伪造成功。调用者可选不分配的 `*_into` 或固定容量接口。明确列出回调是否允许抛出。可抛回调的异常在任务边界按[任务规则](async.md)收束，C 边界只能返回状态。

`Error` 的最小记录是稳定域和编号、可选平台及原生码、操作名 ID、可选源位置和截断位。固定大小，不持有临时字符串。`code()` 供分支判断，`native_code()` 供排查，`format_into(buffer)` 延迟格式化并报告所需容量。`with_context` 只接收有界、脱敏的键值，溢出保留根因并标记截断。禁止默认保存原始输入、完整 URL、令牌、环境值或响应体。机器协议使用稳定字符串编号，展示文案可翻译。

| 域与示例编号 | 携带信息 | 调用方决定 |
| --- | --- | --- |
| `cx.core.out_of_range`、`cx.core.overflow` | 目标类型、可表示边界 | 纠正输入或显式选择其他算术策略 |
| `cx.text.invalid_utf8` | 首个非法字节偏移 | 按二进制处理或拒绝 |
| `cx.io.partial`、`cx.io.commit_unknown` | 原生原因、传输进度、提交状态 | 核对目标，避免重复写入 |
| `cx.async.cancelled`、`cx.async.timeout` | 取消起因和已知副作用 | 检查能否恢复 |
| `cx.model.invalid` | 分离的字段错误列表 | 逐字段修正 |

`Error::progress()` 可选地按值返回固定大小的 `Progress`。无记录表示未提供进度，不能当作零字节。多条错误使用专用错误类型，不把任意对象塞进基础错误。算法传播原始编号，添加操作上下文时保留进度。已发布编号不得复用。

## 整数和范围

`Integer` 在表中代表现有 `cx::integer` 接受的类型，排除布尔及现有概念排除的字符类型。枚举和浮点值必须先走单独的显式转换。工厂按原实参推导并约束输入类型，禁止通过隐式转换绕开检查。

| 接口 | 结果与规则 |
| --- | --- |
| `Bounded<T, Lo, Hi>::make(U x) → Result<Bounded>` | 要求上下界可表示且 `Lo <= Hi`。先以原值比较，再窄化。禁止无效默认状态。内建整数工厂不分配且不抛出 |
| `b.value() → T` | 按值返回。私有表示，禁止暴露可写别名。复制、移动、赋值、反序列化保持不变量 |
| `try_cast<T>(x) → Result<T>` | 负数转无符号和其他不可表示的值失败 |
| `try_add/sub/mul/div/mod(a, b) → Result<T>` | 两个同类型输入。先排除溢出、除零和有符号最小值除以负一等非法情形，再计算。混合类型先显式转换 |
| `try_shl(x, n) → Result<T>` | 计数须在位宽内。按数学左移检查结果的可表示性，拒绝负的有符号输入 |
| `at(array, bounded) → T&` | 内建数组、`std::array` 或静态长度视图，整个区间必须满足 `0 <= Lo <= Hi < N` |
| `try_at(range, i) → Result<std::reference_wrapper<T>>` | 兼容普通整数和有界整数。用当前长度比较原值，返回真实元素的借用。拒绝代理引用和临时拥有者 |
| `slice(view, offset, count) → Result<std::span<T>>` | 验证 `offset <= size` 再比较 `count <= size - offset`，允许尾端空片段 |

`try_add/sub/...` 表示分别命名的函数，例如 `try_add`。静态访问和动态访问都保留元素的 const 限定，拒绝右值拥有型容器。`std::expected` 不直接存引用。用 `Bounded` 做运算要显式取值或选择受检运算，结果仅在重新校验后才能构造新区间。`checked_*`、`saturating_*`、`wrapping_*` 以及 `cx::span::at` 沿用[已有语义](../../support/cx/safety.hpp)。首批不引入隐式区间代数。

```cpp
using Slot = cx::Bounded<unsigned, 0, 99>;
auto slot = Slot::make(raw);                   // -1 与 100 均失败
if (!slot) return std::unexpected(slot.error());
auto cell = cx::try_at(dynamic_table, *slot);
if (!cell) return std::unexpected(cell.error());
return cell->get();                            // 此例按值返回元素
```

对动态容器，`slot` 并不记录容器身份。`resize`、重分配、别名写入或未知调用可能使长度事实或借用失效。即使编译器能保留整数范围，也必须重新建立容器前提。普通编译器遵循相同的标准约束和运行时校验。Strict 只能采用有证据的额外推理。

## 字节、文本与路径

| 类型与入口 | 约束 |
| --- | --- |
| `Bytes`、`MutableBytes` | 分别为 `std::span<const std::byte>` 和 `std::span<std::byte>`。只借用，长度为字节，允许内嵌零 |
| `Buffer` | 拥有字节的可移动容器。`bytes()` 借用，`clone(resource)` 显式复制，`reserve` 可能使旧视图失效。跨任务转移拥有者 |
| `Text::from_utf8(Bytes) → Result<Text>` | 拥有经检查的 UTF-8。拒绝非法序列，默认不替换、不正规化。`utf8()` 返回只读 `std::string_view` |
| `TextView::check(string_view) → Result<TextView>` | 临时借用。调用者须保持底层内容不变。`byte_size()`、`code_points()` 区分单位。`slice_bytes` 需落在编码边界 |
| `Path::native(native_string)`、`Path::from_utf8(text)` | 都返回 `Result<Path>`。保留系统原生表示，拒绝嵌入 NUL。`to_text()` 对不可无损转换的路径返回错误 |
| `path.join(relative)`、`parent()`、`filename()` | 只处理路径表示。`join` 拒绝绝对右操作数。规范化拼写不证明路径在授权目录内 |

从 `cxcore@0.6.0` 起，直接 `char[N]` 数组／字符串字面量的 `TextView::check`、`Text::from_utf8`、`Path::from_utf8` 按 N 定界，仅当最后元素为 NUL 时去掉恰好一个终止符；内部或额外末尾 NUL 保留在校验长度中，未终止数组读取全部 N 字节。因此 `Text::from_utf8("a\0b")` 保留三字节，而 `Path::from_utf8("a\0b")` 返回 embedded_nul 与 byte offset1。N=1 的空字面量仍为空。

TextView 只借用仍存活且内容不变的左值数组／字面量，直接右值 char 数组重载已删除；拥有型 Text/Path 会在返回前复制有界输入。把数组先擦成 `const char*` 后，仍遵循现有 C-string 的首 NUL 规则，无法凭指针恢复长度；需要完整长度的调用者须显式传 `string_view(pointer, length)` 或 Bytes。UTF-8 算法、错误 ID 和对象布局均未因数组入口改变。

`std::string_view` 默认只说明一段字符，UTF-8 接口须检查编码。字素、正规化、区域化和分词属于可选 Unicode 包，报告数据版本。`TextView` 只在线性扫描校验时付出完整验证成本，外部可变别名写入后重新验证。路径短入口接受 UTF-8 字面量或 `Path`。普通路径字符串不会自动成为文件数据源。[文本视图](text-implementation.md)已进入 `cxcore@0.2.0`；[拥有型 Text](owned-text-implementation.md)和 [Buffer](buffer-implementation.md)已进入 `cxcore@0.3.0` 及 `cx.core` 导出。`Path` 已进入 `cxcore@0.4.0` 及 `cx.core`；上层文件与 OS 能力继续独立开发。

## 集合和分配

[拥有型字节 Buffer](buffer-implementation.md)已随 `cxcore@0.3.0` 提供：显式 copy/clone、移动、仅限左值的视图、reserve/resize/clear。当前使用标准分配器，PMR 扩展继续单独推进。

[StaticVec](static-vec-implementation.md) 和 [FIFO Ring](ring-implementation.md) 已纳入 `cxcore@0.5.0` 与 `cx.core` 导出。集合属于18.3；它们是可实际消费的有界单线程组件，不代表后续 Arena 或并发容器已完成。

优先使用 `std::array`、`std::vector`、`std::unordered_map`、`std::unique_ptr` 和 `std::pmr`。仅为有独立约束的场景评审下列补充接口。

| 接口 | 资源与失败行为 | 复杂度与失效 |
| --- | --- | --- |
| `StaticVec<T, N>::try_push(T&&) → Result<void>` | 内联存储。先检查容量，满时保留输入，元素自身构造另计 | 尾插常数时间，移除、移动或销毁影响对应借用。`try_pop() → optional<T>` |
| `Arena::from(MutableBytes)`、`try_allocate(n, align)` | 调用者持有底层缓冲。对齐或空间不足时保持原位置。只提供原始存储 | 单调分配。`reset()` 要求对象已结束生命周期且无未完成操作，所有视图失效 |
| `Ring<T, N>::try_push`、`try_pop` | 固定容量单线程队列，不覆盖未读值 | 常数时间。复用槽位前结束旧值生命周期。并发生产者用 [Channel](async.md) |

所有从拥有者返回借用的成员，如 `Buffer::bytes()`、`Text::utf8()`，仅在左值上可用，删除右值借用重载。`TextView::check` 拒绝直接传入临时拥有者。若调用方提前擦除为裸视图，仍须承担底层寿命义务。

分配器由调用者显式提供或使用标准默认资源。借用资源须存活到最后一次析构和异步收尾之后。跨不同资源的移动若需要重新分配，必须在接口中标明。共享所有权不隐含线程安全。持久集合、图、多精度和数值计算分别以应用包提出需求和基准。无宿主子集只纳入可证明不分配且目标设施齐备的接口。
