# CX Cpp2 语言规范 `cx.cpp2/1`

[English](cpp2-language.md) · [可执行语义与证明](../formal/cppfront/README.md) · [双向互操作工程](../tests/cppfront_fixtures/interop)

CX 自主定义此版本的 Cpp2。首先对齐 CX C++ Strict 的初始化、借用、转移和生命期规则。
已有 C++ API 的引用绑定和重载选择优先于末次使用优化。
每条新增规则都要给出可复现的源程序、诊断或可观察结果，并测试相邻的合法写法。

## 版本与编译

前端源码、支持头文件、许可和 `source.json` 清单统一维护在
[CXC 源码树](https://github.com/trotsky1997/CXC) 的 `sdk/frontends/cpp2` 中。
导入的 CX 历史提交 `3370abdc74` 从
[上游 086c43d](https://github.com/hsutter/cppfront/tree/086c43db03c6654d079d8ef57947772789078145)
起步；现在随 CXC 同工程构建和版本化，不再作为独立项目安装。
转译器解析 Cpp2、绑定名称，在语法树上检查 CX 规则，然后生成标准 C++。
CXC 用相同的目标平台、标准库、ABI 和链接配置编译生成文件及普通 C++ 编译单元。
CX 要求 Cpp2 工程至少使用 Strict，不能通过 `legacy` 降级。Verified 还需满足额外条件。
原版上游转译器仅作独立差分测试。

CX 识别 `.cpp2` 源文件和被包含的 `.h2`，要求 C++20 或更高版本。下面是互操作测试工程的显式设置。

```toml
[package]
name = "bridge"
cpp = 23

[cppfront]
dialect = "cx"
language = "cx.cpp2/1"
mode = "mixed"

[safety]
mode = "strict"
```

`mixed` 允许同一文件包含 C++ 和 Cpp2。`pure` 启用前端的纯 Cpp2 限制和标准头文件支持。
运行 `cx tool cppfront info --json` 可以核对可执行文件、支持头文件、语言号和哈希。
其中 `provider` 为 `cxc`。完整的基础 CX 工具链默认包含宿主 CXC 的内建组件：
程序在 `libexec/cxc/cppfront`（Windows 为 `cppfront.exe`），支持文件在 `include/cxc/cpp2`。
组件清单 `share/cxc/cpp2.json` 由主 `share/cxc/sdk.json` 绑定，
CX 会在两份清单中核对程序、头文件和许可。交叉构建也从选定的宿主 CXC SDK 获取前端，
不通过 PATH 或旧 `CX_CPPFRONT*` 变量选择独立程序。
升级和离线移交使用完整工具链。CX 通过 `-cx-version` 探测方言号 `cx.cpp2/1`，
`-version` 保留上游版本与署名。普通用户无需 Lean、Python 或额外安装前端。
CXC 自己的 C++29 workspace 和自举流程负责构建封存；每代实际生产者与命令留在 SDK 外的构建凭证中。

## 初始化与对象生命期

延迟初始化的局部对象和 `out` 形参都要先完成一次写入，才能读取内部值。
先计算右侧表达式，再让左侧值可读。若首次赋值是 `value = value + 1`，
即使某个调用方传入了已初始化对象，定义处也应报 `CX2007`。
读取前所有能到达该处的正常路径都必须完成初始化。下例的两个分支都完成了写入，
因此后续的 `value += 1` 合法。

```cpp2
fill: (out value: int, first: bool) = {
    if first {
        value = 41;
    } else {
        value = 17;
    }
    value += 1;
}

main: () -> int = {
    local: int;
    fill(out local, true);
    return local - 42;
}
```

支持库中的 `cpp2::impl::deferred_init<T>` 预留满足对齐要求的存储。首次成功构造
才开启内部对象的生命期。后续写入对仍存活的对象赋值。`out<T>` 中的标记指明
联合体中当前有效的是普通对象指针还是延迟存储指针。首次构造不会改变该标记。
因此延迟存储即使已经构造，后续也要经由延迟存储访问。嵌套输出先检查父指针非空，
再读取父对象的标记。

转发同一目标的多个 `out` 包装对象共享一个首次构造标志。异常传播时，最先看到标志的
包装对象销毁本次新建的值并清空标志，外层不会再次销毁。目标原本已有存活值时，
已完成的赋值保留。例如把 1 改为 9 后抛出异常，调用方仍看到 9。
若赋值操作本身抛出异常，保证取决于 C++ 类型。证明假定析构正常、没有并发修改，
也没有模型外的别名改变同一存储。

## 参数、借用与转移

下表描述常规函数类型调整之后的 C++ 接口。详细类型选择见配套头文件。

| Cpp2 形参 | C++ 接口 | 使用条件 |
| --- | --- | --- |
| 默认或 `in` | `cpp2::impl::in<T>` | 只读。测试中的 `int`、`bool` 按值，包含 `std::string` 的类类型按 `const T&`。 |
| `in_ref` | `const T&` | 共享读取，引用目标必须存活。 |
| `copy` | `T` | 形参由被调方拥有。真实的移动构造可能消耗源值。 |
| `inout` | `T&` | 调用方提供已初始化对象，在本次调用中独占可写。 |
| `out` | `cpp2::impl::out<T>` | 调用处写 `out x`。读取前构造或赋值。 |
| `move` | `T&&` | 仅绑定右值引用不会消耗值，实际操作决定是否转移。 |
| `forward` | 转发模板 | 转发时保留调用方的值类别，结合最终接收者判断副作用。 |

前端按声明识别具名对象。如果一个实参通过 `out`、已识别的 `inout` 或已知转移独占目标，
同次调用的其他实参不能访问该对象，嵌套表达式中的读取也受限。
即使普通 C++ 最终会复制某个标量，源级检查依然保守。需要旧值时，先在另一条语句中求值，
再传递独占实参。传入两个不同对象是合法的。

普通具名局部对象传给外部函数、重载集合或无法解析的目标时，最后一次使用仍保持左值。
`update(a, b)` 因此能绑定两个可变引用。遇到普通的 `int&` 与 `int&&` 重载，
`probe(x)` 和 `probe(move x)` 应选中不同函数。转发形参可以保留调用者的值类别。
当 Cpp2 能确定接收者为无歧义的 `copy` 或 `move` 时，仍可使用安全的末次移动。
若不透明的 C++ API 需要取得只能移动的对象，应显式写出 `move`。

前端对一种可明确判断的转移进行跟踪。可写且显式声明为 `std::string` 的局部对象以
`move` 传给同类型的 `copy` 形参后，再次读取前必须完整赋值或正常完成一次输出写入。
条件分支中发生转移且该分支能到达汇合点时，汇合后仍需恢复。
仅做右值转换、引用绑定或标量复制不能证明转移。CXC 还会根据实际选中的 C++ 操作做类型检查。

## C++ 接口与异常

让定义方和调用方包含同一份普通 C++ 声明。双方需要对齐限定名、语言链接、返回类型、
引用类别、异常说明、ABI 选项、依赖库和所有权约定。仅匹配链接符号不足以验证返回类型。
测试会依次更改返回声明、把 `const int&` 改为 `int`，两次都必须在编译阶段失败。
公开接口宜采用普通 C++ 类型。输出包装器和转发模板宜留在内部，或随工程统一分发匹配的头文件。

[互操作工程](../tests/cppfront_fixtures/interop/src) 在 `bridge` 命名空间内提供
C++ 和 Cpp2 定义，覆盖 C++ 调用 Cpp2 后再回调 C++、整数和布尔引用写回、类对象、
跨编译单元的 `.h2` 模板转发、双向异常传播以及可观测的资源释放。
测试检查 x86-64 ELF 和 MinGW COFF 环境使用的 GNU C++ 符号，并用独立转译产物交叉链接静态库。
异常跨库传播要求兼容的本机运行库。这些测试不能证明不同编译器、标准库、构建选项或 C 边界
之间的 ABI 一致。返回给调用者的引用必须在使用期间保持有效。局部对象、按值形参和生命期已结束的临时对象不能满足此条件。

## 用具名模块导出模板定义

具名模块请使用常规 `[package]` 工程依赖图安排编译顺序。
[模块工程](../tests/cppfront_fixtures/modules) 使用这条路径和混合模式。
若单独指定 `[native]` 源清单，用 `modules = true` 启用模块编译。
这条路径可以用单个模块接口构建静态库，调用方仍需配套的模块接口文件。
这个开关不负责安排导入顺序。把示例中的三个源文件写进手工清单时，
如果先编译调用方，会收到 `CX4012`。直接在 `flags` 中填写 `-fmodules` 会被拒绝。
普通 C++ 模块 `relay.native` 提供重载函数和模板。`relay.cpp2` 导入该模块，
并导出 Cpp2 头文件中的模板。C++ 和 Cpp2 调用方都写 `import relay.api;`。
模块声明和每条字面量包含指令各占一行。

```cpp
module;
#include "ticket.hpp"
#include <utility>
export module relay.api;
import relay.native;

export {
#include "templates.h2"
}
```

头文件里的两个定义分别演示转发和引用写回。

```cpp2
route: (forward value) -> int = classify(value);
update: <T: type> (inout value: T) -> int = change(value);
```

接口文件只有普通 C++ 指令时，最早的 Cpp2 定义可能出现在导出块包含的头文件中。
若在那里首次包含 `cpp2util.h`，标准库声明可能归属具名模块，与普通 C++ 声明冲突。
CX 在进入具名模块前，先在全局模块片段中加载带保护的支持头文件。
导出头文件依赖的普通 C++ 头文件也应放在全局片段中。
CX 会根据插入位置调整物理行映射。修改头文件中的模板定义后，
CX 重建模块接口以及实例化该模板的 C++ 调用方。
若 `stamp(41)` 实例化时查找依赖名称失败，`CX4002` 指向 C++ 调用点，
关联位置记录原始 `.h2` 定义行。接口文件中的 `static_assert` 失败时，
`CX4009` 指向原始 `.cpp2` 行。

工程验证 `int&`、`const int&`、`int&&` 三种重载选择以及 `inout` 对原对象的写回。
转发模板返回的引用仍然借用输入对象。将独占所有者转发给只读观察函数后仍可使用它，
移动构造按值形参则会转移所有权。若调用抛出异常且处理器继续执行，再次读取前必须恢复所有者。
两种语言的[反例](../tests/cppfront_fixtures/module_calls) 都要求失效读取报 `CX2002`，
局部对象或临时对象的引用逃逸报 `CX2004`。
[复验](../formal/cppfront/README.md#module-checks) 在整个依赖图中共用 CXC 和标准库。
分发源码后，使用目标工具链重新构建模块接口。

## 借用视图与异常路径

[所有权工程](../tests/cppfront_fixtures/ownership) 在两种语言间共用一份 C++ 头文件。
C++ 与 Cpp2 函数从调用方的 `const std::string&` 和 `const std::vector<int>&`
借用存储，分别返回 `std::string_view` 和 `std::span<const int>`。
CXC 声明上的 `[[cx::returns_borrowed_from(1)]]` 指定借用来自第一个显式形参，
定义必须符合这个约定。复制视图后仍需保持原存储有效。

[只编译的反例](../tests/cppfront_fixtures/borrow) 包括通过 C++ 引用中转的返回值和
反方向调用。局部或临时对象的视图逃逸会触发 `CX2004`。字符串仍被借用时替换内容会触发
`CX2008`。清空向量后继续使用原区间会触发 `CX2003`。正例在最后一次观察后修改所有者。
同一工程还让 `std::unique_ptr<int>` 在两种语言之间按值传递。转移后再次读取前必须恢复，
包括异常被捕获后继续执行的路径。

[异常路径样例](../tests/cppfront_fixtures/exit) 区分抛出分支和能继续执行的分支。
当 `take` 的参数为 `copy std::string` 时，下面的正常返回路径读取的是原字符串。

```cpp
if flag {
    take(move s);
    throw (42);
}
return cpp_observe(s);
```

旧版 `db1bcd98cb` 会在最后一行误报 `CX2002`。它还会在一种相反的情形中漏报。
若 `take(move s)` 已取得所有权并抛出异常，紧随其后的重新赋值就不会执行。
异常被捕获且处理器能继续执行时，后续读取需要恢复。CXC Strict 会在生成的 C++ 中拦截这个反例。
当前锁定的 `3370abdc74`在转译前处理这两种情况。对可能继续执行的处理器，
前端保留进入保护块时和块内发生的转移。末尾无条件返回或抛出的分支不参与正常汇合。
若控制跳转可绕开末尾语句，则不作这个推断。

源级检查无法根据尚未绑定的处理器内名称推断对象已经恢复，
因此可能保守地拒绝处理器内重新赋值的程序。完整重载决议、异常类型、处理器内部副作用、
任意循环和析构函数均不在异常路径证明范围内。详见[复验步骤](../formal/cppfront/README.md#ownership-and-exception-checks)。

## 诊断与证据边界

| 源级规则 | C++ 端检查 | Lean 定理 |
| --- | --- | --- |
| `CX2007` 首次赋值先算右侧，分支必须完成初始化 | CXC 跟踪可识别的输出及延迟存储操作 | `rhs_first`、`weak_admits_self_read`、`join_rejects_partial`、`outputs_ready` |
| `CX2001` 同次调用禁止冲突访问同一声明 | CXC 分析带类型的借用和输出参数。普通 C++ 引用本身不包含 Cpp2 参数意图 | `exclusive_unique`、`same_argument_is_not_two_objects` |
| `CX2002` 真实转移后需要恢复 | CXC 识别选中的移动操作和恢复操作 | `transfer_evidence`、`binding_does_not_transfer`、`transfer_requires_recovery` |
| 区分正常与抛出分支 | CXC 跟踪调用取得所有权后抛出、处理器继续执行的路径 | `may_continue`、`after_sound`、`read_after_continuation`、`call_before_reset` |
| 到达 C++ 调用边界时保留普通具名实参类别 | CXC 执行实际重载决议和引用绑定 | `last_use_inout_binds`、`external_named_stable`、`implicit_move_changes_overload` |
| 按当前有效的目标指针写入，按生命期回滚 | 支持库维护有效的联合体成员与首次构造标志 | `stale_selector_counterexample`、`output_refines_call`、`writes_and_nested_unwind`、`unwind_preserves_initialization` |
| 具名模块导出 Cpp2 模板 | 支持头文件首先归属全局模块片段，导入方保留转发类别和所有者生命期约束 | `global_before_export`、`same_overload`、`relay_lifetime`、`exactly_one_release` |
| 共用声明，引用目标必须存活 | CXC 核对声明并拒绝其能识别的借用逃逸，包含 `CX2004` 的部分情况 | `boundary_sound`、`bidirectional`、`borrowed_lifetime`、`mismatch_hidden_by_name` |

前端能识别简单具名对象及同一声明上下文中参数数量无歧义的 Cpp2 调用。
复杂别名、指针、依赖重载的转换、外部代码和任意控制流仍需要进一步检查。
转译成功不能单独保证整个程序的内存安全。Lean 证明覆盖槽位、调用副作用、控制流证书、
输出存储及接口等价的可执行抽象，预设名称绑定和副作用摘要正确。
实际解析器、发射器、C++ ABI、优化器、分配器、CXC 实现和机器码均在证明范围之外。
[证明说明与命令](../formal/cppfront/README.md) 给出可复验步骤。

派生版的 `-cx-map` 在每份输出旁写入 `.cxmap`，每行由制表符分隔从 1 开始的生成行号与
原始物理行号。生成行严格递增，取该行首个有来源的记号。纯生成内容可以没有映射。
发射器不插入用于定位的 `#line`。CX 保留下游原始诊断位置，映射回源码时明确标记为行级精度。
前端错误可直接报告源文件的行和列。
