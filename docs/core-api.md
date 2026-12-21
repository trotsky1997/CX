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

模块 [cx.core](../support/cx/core.cppm) 重导出基础头文件单元。以下为 GCC 14 的独立消费示例。在独立目录运行，每个编译器、目标和配置使用新目录。模块构建选项以实际编译器为准。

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
- `slice(span,offset,count)` 先验证偏移再用减法核对长度。`at(span,index)` 返回单元素借用视图，在使用点重新检查实际长度；对未知对象表示也不省略该检查。源容器销毁或重分配后不得继续用旧视图。示例用 `c::at(std::span(table), *index)`。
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

默认 `Mode::replace` 在目标目录独占创建临时文件，成功关闭后替换目标。需要可信的父目录，不保留旧文件权限、ACL、硬链接关系或其他元数据。没有跨进程互斥和崩溃持久化承诺。`Mode::create_new` 和 `Mode::append` 直接写入，失败可留下部分结果。所有模式都应检查 `Written`。成功时读取 `bytes` 和 `accelerated`；失败时读取 `cause`、已确认写入数 `confirmed` 和目标是否已直接打开写入的 `committed`。底层 transfer 只报告字节进度，提交由路径接口负责。部分失败时源位置可能领先，不能盲目重试。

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

`Executor` 是 `TaskGroup` 的别名，每个任务一个 jthread，默认最多启动 8 个任务。容量是组的总启动预算。所有者串行调用 `start(fn)` 和 `join()`。函数接收 stop token；`request_stop()` 可跨线程调用。析构请求取消并等待所有线程退出。禁止任务等待或销毁自己的组。回调抛异常时取消同组任务，`join` 返回失败；异步写任务的异常也可由 `wait` 重新抛出。只允许拥有型字节或输入句柄跨线程写入。自定义回调捕获的引用仍由调用者负责。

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

CXC 实验路径使用 `-std=c++26 -freflection -DCX_CORE_REFLECTION`。无显式描述符的普通公开成员记录走反射；存在描述符时优先采用它。两条路径共用解码与 Schema 逻辑。验收见 [字段及负向测试](../tests/core/model.cpp)。

## 契约与验证

```sh
cx doc reference 'cx::core::try_add' --json
cx doc reference 'cx::Bounded::make' --proof-report results.json --json
python3 tests/core_api.py --modules --examples --bench --out core.json
python3 tests/core_api.py --cx /path/to/cx --sdk /path/to/sdk-root --cxc /path/to/cxc --lean lean --modules --require-all
```

`--sdk` 取包含 support 的实际根目录。模块测试采用 GCC 的头文件单元命令。测试器在独立临时目录执行，编译器路径及工具需由调用方提供。跳过项进入报告；`--require-all` 遇到跳过项会失败。

[契约目录](../support/cx/core/contracts.json)按限定名返回所有已登记重载，按完整签名精确匹配。外部 [检查报告](formal.md) 仅按 theorem 名称关联为 `reported`，标为 `trusted=false`，不会填充 `proofs` 或授权优化。稳定错误码用于对接自动化诊断。[Lean 文件](../formal/core/Core.lean)证明模型性质，不覆盖 C++ 对象表示、编译器、操作系统或机器码。

`--bench` 对两组文件轮换执行标准库、自动与缓冲复制，每组每种方法取五次原始时间并给出中位数。计时不含内容核对。各目标的编译时间和体积用于本机回归，不跨平台推断速度。单独运行 `--sanitize` 检查内存与未定义行为。
