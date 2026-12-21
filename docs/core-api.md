# CX Core 用户手册

[设计与分层](core.md) · [路线图 18](../ROADMAP.md) · [回归程序](../tests/core_api.py)

最低语言级别为 C++23，托管库需提供 `std::expected`。短入口是 `cx::Bounded`、`cx::file` 和 `cx::write`。其余类型放在 `cx::core`，避免与 CX 工具内部的错误类型冲突。下文用 `namespace c = cx::core;`。

## 三个入口

```cpp
#include <cx/core/model.hpp>
#include <iostream>

int main() {
    auto settings = cx::file("port.json").json<cx::Bounded<int, 1, 65535>>();
    if (!settings) {
        for (const auto& issue : settings.error().issues)
            std::cerr << issue.pointer << " " << issue.code << '\n';
        return 1;
    }
    auto copied = cx::write("port.backup", cx::file("port.json"));
    if (!copied) {
        std::cerr << copied.error().cause.code() << '\n';
        return 2;
    }
    std::cout << settings->value() << '\n';
}
```

`port.json` 只需包含数字，如 `8080`。每次消费文件描述都会重新打开路径。上例备份的是第二次打开时的文件。若需要保存刚才校验的值，先用 `c::json::encode(*settings)`，检查结果后写入返回的字符串。

从仓库根目录可脱离 CX 编译 [下标示例](../examples/core/lookup.cpp)。

```sh
g++ -std=c++23 -Isupport examples/core/lookup.cpp -o lookup
./lookup
cx doc reference cx::write --json
cx doc reference 'cx::Bounded::make' --json
```

在安装目录中将 `-I` 指向与 `third_party` 同级的 `support`。CX 构建托管 C++ 目标时自动加入该目录。普通核心头不依赖 JSON。模型头优先取可见的 nlohmann/json，否则读取 SDK 中随附的头。全工程保持该依赖版本和宏配置一致。运行库、编译器及目标 ABI 依旧要匹配。

## 选择头文件

| 头文件 | 内容 | 成本和边界 |
| --- | --- | --- |
| [scalar.hpp](../support/cx/core/scalar.hpp) | `Integer`、`less`、`fits<T,Lo,Hi>`、`valid_slice` | 无分配，支持所测 GCC 无宿主子集 |
| [bounded.hpp](../support/cx/core/bounded.hpp) | `Bounded`、受检算术、切片、错误 | 可单独使用，支持禁用异常 |
| [memory.hpp](../support/cx/core/memory.hpp) | `Arena<N>`、`StaticVector<T,N>` | 需要托管标准库与 PMR |
| [core.hpp](../support/cx/core.hpp) | 上述三组 API | 不启动线程，不链接网络、模型与 I/O 组件 |
| [io.hpp](../support/cx/core/io.hpp) | 文件、UTF-8、字节、流传输 | Linux 和 Windows x64 本地文件 |
| [async.hpp](../support/cx/core/async.hpp) | 任务组、有界队列、异步写入 | 需线程支持，如 GCC 的 `-pthread` |
| [model.hpp](../support/cx/core/model.hpp) | 字段描述、校验、JSON、Schema | 需要异常和 nlohmann/json，按需启用反射 |

在 CX 托管项目中写 `import cx.core;`。CX 从安装目录定位 [模块接口](../support/cx/core.cppm)，将它作为内置命名模块参与依赖扫描和编译。模块和头文件共享同一组全局声明，可在两个翻译单元之间传递 `cx::Bounded`。模块只导出基础库名称，标准类型请自行包含对应头文件。GCC 14 的命名模块消费者若使用 `Arena` 或 `StaticVector`，需在导入之前包含 `<memory>`。无宿主目标请直接包含 `<cx/core/scalar.hpp>`。

独立使用 GCC 14 时也可以先构建头文件单元，再由同一份接口重导出。每个编译器、目标和配置使用新目录，不要混用两种方式生成的模块缓存。

```sh
root="$PWD"
mkdir -p build/core-consumer
cd build/core-consumer
g++ -std=c++23 -fmodules-ts -x c++-header "$root/support/cx/core.hpp"
g++ -std=c++23 -fmodules-ts -x c++ -c "$root/support/cx/core.cppm" -o core.o
g++ -std=c++23 -fmodules-ts -I"$root/support" "$root/tests/core/module.cpp" "$root/tests/core/header.cpp" core.o -o mixed
./mixed
```

## 值、错误与借用

- `Result<T>` 是 `std::expected<T, Error>`。检查结果后用 `*result` 或 `result.error()`。错误由 `kind`、原生整数 `native` 和稳定的 `code()` 构成，不保存输入值。语义上的缺值用 `std::optional<T>`。分配失败和用户回调抛出的异常遵循标准库约定。
- `Bounded<T,Lo,Hi>::make(value)` 校验原整数再窄化，返回闭区间内的值。禁止布尔值、浮点值和字符类型（保留 signed/unsigned char 作为八位整数）。`value()` 按值返回。用 `try_add`、`try_sub`、`try_mul` 处理同类型整数，越界返回 `cx.core.overflow`。终止、饱和与回绕接口仍见 [safety.hpp](../support/cx/safety.hpp)。
- `slice(span,offset,count)` 先验证偏移再用减法核对长度。`at(span,index)` 返回单元素借用视图，在使用点重新检查实际长度；对未知对象表示也不省略该检查。源容器销毁或重分配后不得继续用旧视图。示例用 `c::at(std::span(table), *index)`。当编译器支持 `[[cx::returns_borrowed_from(1)]]` 时，这两个接口都会声明结果借自第一个参数。Strict 回归检查局部数组视图逃逸、借用期间写入和范围证据不足，分别要求 `CX2004`、`CX2008` 和 `CX3003`。
- `StaticVector<T,N>::emplace(args...)` 在固定容量内构造。失败不增加长度。`get(i)` 在左值上返回借用视图，追加不重定位，`clear()` 销毁所有元素。容器赋值被禁用。
- `Arena<N>` 是单线程字节区，构造和 `reset()` 通过 PMR 分配整代存储。`allocate(n)` 仅划分空间。缓冲区 `read(i)`、`write(i,b)` 在重置或销毁后返回 `cx.core.expired`。资源须比所有缓冲区和弱引用活得更久。重置可能抛出 `bad_alloc`，失败时保留旧代。

## 文件与流

`file(path)` 按值保存原生路径；`open()` 返回独占的 `Input`。路径拒绝内嵌 NUL。直接调用 `bytes()`、`text()`、`json<T>()` 可设置 `Limits{.bytes=...}`，默认 16 MiB。文本必须为合法 UTF-8，不做规范化。原始数据用 `Bytes` 或 `ByteView`。

| 操作 | 契约 |
| --- | --- |
| `cx::write(path, source, opts)` | 接受字符串视图、只读字节视图、File 或移动的 Input。字符串检查编码，二进制数据不校验 |
| `c::Output::open(path, append)` | 默认独占创建；追加模式允许已存在文件。可移动，不可复制 |
| `input.read(buffer)`、`output.write(bytes)` | 返回本次字节数，允许短读写。对非空读取，0 表示 EOF |
| `c::transfer(in,out,control,fast)` | 从当前偏移传输至 EOF，借用两个句柄，不自动关闭。拒绝相同文件身份 |
| `std::move(output).finish()` | 检查关闭错误；析构只作资源回收。完成不表示数据已持久化 |

默认 `Mode::replace` 在目标目录独占创建临时文件，成功关闭后替换目标。需要可信的父目录，不保留旧文件权限、ACL、硬链接关系或其他元数据。没有跨进程互斥和崩溃持久化承诺。`Mode::create_new` 和 `Mode::append` 直接写入，失败可留下部分结果。所有模式都应检查 `Written`。成功时读取 `bytes`、`accelerated` 和 `peak_buffered`；失败时读取 `cause`、已确认写入数 `confirmed` 和目标是否已直接打开写入的 `committed`。`peak_buffered` 表示复制循环同时持有的最大有效载荷字节数，不含栈空间、文件系统缓存与流内部缓冲。底层 transfer 只报告传输进度，提交由路径接口负责。部分失败时源位置可能领先，不能盲目重试。

Linux 优先试用 `copy_file_range`，不支持时沿已有偏移切换到 64 KiB 缓冲。Windows 使用缓冲路径。用 `{.fast=false}` 强制走回退。控制项 `Control{.deadline=..., .stop=...}` 使用单调时钟，在系统调用之间协作检查，无法打断已进入内核的阻塞调用。

## 并发与背压

```cpp
#include <cx/core/async.hpp>

int main() {
    namespace c = cx::core;
    c::async::Executor tasks(2);
    auto job = c::async::write(tasks, "bytes.bin", c::Bytes{std::byte{42}});
    auto saved = std::move(job).wait();
    return tasks.join() && saved ? 0 : 1;
}
```

`Executor` 是 `TaskGroup` 的别名，每个任务一个 jthread，默认最多启动 8 个任务。容量是组的总启动预算。所有者串行调用 `start(fn)` 和 `join()`。函数接收 stop token；`request_stop()` 可跨线程调用。析构请求取消并等待所有线程退出。禁止任务等待或销毁自己的组。回调抛异常时取消同组任务，`join` 返回失败；异步写任务的异常也可由 `wait` 重新抛出。只允许拥有型字节或输入句柄跨线程写入。自定义回调捕获的引用仍由调用者负责。每个任务只能消费一次结果。再次 `std::move(job).wait()` 会抛出带 `no_state` 的 `std::future_error`。

`Channel<T>(capacity)` 要求无抛移动。队列满时 `send(value,control)` 等待，空时 `receive(control)` 等待。超时或取消会丢弃本次发送的按值参数。容量 0 表示关闭。`close()` 唤醒所有等待者，可继续取完已入队数据。先关闭或取消，再等线程退出，最后销毁队列。

## 数据模型

```cpp
#include <cx/core/model.hpp>
namespace c = cx::core;
using Port = cx::Bounded<int,1,65535>;
struct Config { Port port = *Port::make(8080); std::optional<std::string> name; };
template<> struct cx::core::Model<Config> {
    static constexpr auto fields = std::tuple{
        c::field("listen",&Config::port), c::field("name",&Config::name)};
    static bool valid(const Config& x) { return !x.name || !x.name->empty(); }
};
int main() {
    auto x = c::json::parse<Config>(R"({"listen":443})");
    return x && c::json::encode(*x) && c::json::schema<Config>() ? 0 : 1;
}
```

本版支持可默认构造的记录、布尔值、整数、有界整数、字符串、可空字段及向量。显式描述符中的名字是唯一外部键，需静态存储期。可空项允许缺失或 null，其他字段即使有初始化值也必填。拒绝重复键、未知字段和重复别名。字段成功后才执行纯函数 `valid`。若记录被修改，编码会再次校验。仅支持有限嵌套的模型定义，不支持递归 Schema。

严格模式不隐式转换。允许整数字符串时显式传递 `Decode{.conversion=c::Conversion::integer_strings}`。默认深度 64，硬上限 128，最多 32 个问题。`Validated<T>` 返回 `Problems`，逐项含稳定编号和 JSON Pointer，截断时标记 `truncated`。错误不含原始值，路径可能包含输入字段名，不应直接写入公开日志。Schema 描述严格格式；运行时规则以 `x-cx-runtime-rule` 标识。

CXC 实验路径使用 `-std=c++26 -freflection -DCX_CORE_REFLECTION`。无显式描述符、没有基类、成员均为具名公开非位域的聚合记录可走反射；存在描述符时优先采用它。两条路径共用解码与 Schema 逻辑。验收见 [字段及负向测试](../tests/core/model.cpp)。

## 从错误找到契约和证据

```sh
cx doc reference cx.core.out_of_range --json
cx doc reference 'cx::core::try_add' --json
cx doc reference 'cx::Bounded<T,Lo,Hi>::make(U)' --json
python3 tests/core_api.py --cx /path/to/cx --lean lean --out core.json
cx doc reference 'cx::Bounded::make' --proof-report core.proof.json --json
```

[契约目录](../support/cx/core/contracts.json)登记 50 个签名和 21 个错误码。限定名返回相关重载，完整签名只匹配一项。传入诊断码时，结果同时列出触发它的 API、错误含义和头文件位置。`obligations` 给出相关的模型定理。

`--lean` 在空目录用 Lean 检查 [14 个模型命题](../formal/core/Core.lean)和对应证明，逐项读取传递公理，允许 `propext`、`Classical.choice` 与 `Quot.sound`。测试器对 Lean、已安装的模块、策略和检查输入计算摘要，按[第 17 项报告格式](formal/check.schema.json)输出可单独查询的 `*.proof.json`。该文件由 [Core 测试器](../tests/core_proofs.py)生成。`model` 只覆盖数学模型，未绑定 C++ 实现、编译器或机器码。

CLI 校验完整报告和状态汇总，拒绝重复键、重复结果、缺失摘要和矛盾状态。报告须为不超过 16 MiB 的普通文件。外部报告按定理名关联，`reported` 保留状态、摘要、公理和诊断码。即使自称可信或声称已通过变换验证，外来记录一律标为 `trusted=false`，不会填充 `proofs` 或授权移除检查。

## 回归与性能记录

```sh
python3 tests/core_inventory.py -v
python3 tests/core_api.py --modules --examples --bench --out consumer.json
python3 tests/core_api.py --sanitize
sdk=/absolute/path/to/installed/prefix
python3 tests/core_api.py --sdk "$sdk" --cx "$sdk/bin/cx" --cxc "$sdk/lib/cxc/bin/cxc" --lean lean --modules --examples --bench --require-all --out installed.json
```

默认在本机执行。两份 GitHub 工作流仅支持手动触发，推送代码或更新 PR 不会启动它们。使用 Python 3.11 以上版本。`--sdk` 指向带有 `support` 和 `third_party` 的安装前缀。Windows 的两个程序加 `.exe`。`--require-all` 会因任何跳过项返回失败。普通头文件消费无需安装 Lean 或 CXC。

| 回归入口 | 检查范围 |
| --- | --- |
| [消费者](../tests/core_api.py) | 单头、两种模块入口、混合链接、无宿主整数、三段文档程序、错误路径、编译器和文件摘要 |
| [算术](../tests/core/strict_arithmetic.cpp) | 对有符号和无符号 8 位值分别枚举全部 65,536 对输入，逐个检查加减乘并覆盖 16、32、64 位边界。结果表含 393,216 个状态与值对，每条占两个字节。与 Lean 或 CXC 同机运行时直接比较字节，跨平台作业核对摘要 |
| [传输](../tests/core/bench.cpp) | 对 4 KiB 和 8 MiB 文件轮换使用标准流、自动与强制缓冲路径，每项五次。记录原始耗时、吞吐和峰值载荷，计时后逐字节核对 |
| [编译成本](../tests/core_cost.py) | 空程序、标准库与 Core 下标、模块、标准库备份和完整模型示例分别记录冷构建、缓存命中和更改单文件后的耗时、峰值、二进制大小与动态依赖 |
| [托管 SDK](../.github/workflows/core-hosted.yml) | 从固定版本的 CXC 和当前 CX 生成 CMake Runtime 安装树，打包再解压，回放离线头文件、命名模块、Strict 和反射。Linux 同时检查证明报告 |
| [精简包](../tools/core_sdk.py) | 裁剪时检查公开文件与契约并记录体积。用[小型库存](../tests/core_inventory.py)测缺失和篡改。实际自举发行包另由[隔离测试](../tests/core_sdk.py)执行 |

编译成本每阶段取一次样本，缓存由用例自己的输入摘要控制，未清空系统页缓存。Linux 记录子进程的最大常驻集，Windows 记录作业中单进程的最大提交量。不同平台的内存数字不能直接比较。`cx run` 的缓存另外检查，第二次离线运行模块要求 `compiled == 0`。CMake 安装树可能使用宿主动态库。精简包隔离运行需要相应平台的自举产物。


### Linux x64 本机验收

[本机记录](core-validation.json)来自一次解包后的托管 SDK 回放。CX CLI 用 GCC 14.2 编译，编译器取自 [CXC 固定提交](https://github.com/trotsky1997/CXC/commit/18ad946023ecd7d27a814e30a8f86d2a0a01149e)。校验编译器归档摘要后，用 `tools/cxc_sdk.py` 装配编译器，把 CLI、公共头、模块和 JSON 依赖一起打包，解压到有空格的新路径。测试只向独立消费者传入解包后的头文件搜索路径。

| 项目 | 本次结果 |
| --- | --- |
| 离线构建 | `cx run` 分别执行头文件和命名模块程序。模块初次编译两个单元，再次编译零个，复用两个。基础库和模型加通道两个发行配置样例均输出 `42` |
| Strict | 长度为 100 的数组通过。改为 99 报 `CX3003`。借用期间修改所有者报 `CX2008`。从 `slice` 和 `at` 返回局部数组视图均报 `CX2004` |
| 反射 | CXC 的 C++26 反射与显式成员描述对同批输入生成相同的 JSON、Schema 和错误列表 |
| 算术 | 本机 CXC 与 GCC 的结果逐字节一致。整表 SHA-256 与[此前的 Lean 和原生 Windows 记录](https://github.com/trotsky1997/CX/actions/runs/50809489031)一致 |
| 契约 | 把此前 Lean 4.19 生成的报告交给解包后的 CLI，逐个核对全部 50 个签名，对应 14 个模型定理。外部证据仍标记为未受信 |

本机没有安装 Lean，沿用同一份 `Core.lean` 的前次结果。此前 Windows 测试使用 MinGW 15.2，仅覆盖普通消费者和库存用例。此后只在反射分支为成员列表增加了静态存储期。Windows 版 CXC 的 Strict 和反射回放、双平台完整自举包的隔离测试仍未执行。这里的 SDK 大小只描述本次组装的测试目录。

### 一次可复查的测量

[双平台消费者运行](https://github.com/trotsky1997/CX/actions/runs/50808419671)在 `-O2 -DNDEBUG` 下记录了以下结果。这里列的是同一组下标输入的冷构建和未剥离可执行文件。原始样本和依赖列表见运行日志。

| 平台与编译器 | 标准库版 | Core 单头版 | 模块版 |
| --- | ---: | ---: | ---: |
| Linux x64，GCC 14.2 | 109 ms / 15,832 B | 165 ms / 16,024 B | 1,791 ms / 16,096 B |
| Windows x64，MinGW 15.2 | 233 ms / 52,912 B | 335 ms / 52,912 B | 1,477 ms / 53,727 B |

这次两种平台的单头版和标准库版使用相同的动态依赖。模块冷构建包含头文件单元和模块接口的编译。样本用于复查本次开销，不代表其他版本的性能上界。
