# CX 的报错应该告诉你改哪里

**一条诊断的第一屏，要让读者知道哪段代码做了什么、哪个条件没有满足，以及下一步需要做哪个决定。** 人看终端，Agent 读结构化记录。两者使用相同的错误编号、位置、原因和证据。

本文用一个真实的 C++ 例子解释这套设计。终端示例保留英文，方便与工具输出逐项核对。文中区分了已经接通的功能、兼容路径和后续设计。

## 1　同一个程序，三种阅读顺序

保存为 `jobs.cpp`，执行 `cx check jobs.cpp`。

~~~cpp
#include <vector>
#include <memory>
struct Job { int priority; };
int main() {
    std::vector<std::unique_ptr<Job>> jobs;
    auto job = std::make_unique<Job>(4);
    jobs.push_back(job);
    return job->priority;
}
~~~

第 7 行传的是一个有名字的左值。这个调用选中 `push_back(const value_type&)`，容器需要从它构造一个元素。`std::unique_ptr<Job>` 禁止复制。第 8 行还要通过 `job` 读取优先级，因此决定修法之前必须考虑谁在插入后持有对象。

### 原始编译器把关注点放在哪里

下面是同一份源码在 Linux x64 的实测。使用 `LC_ALL=C`、C++23、`-fsyntax-only`，GCC 为 CXC 使用的 GNU 17 开发快照，Clang 22.1.6 配套的 libstdc++ 为 16.1.1。不同标准库和编译选项会影响数字。这里统计整条错误流，范围只限这个例子。

| 读者看到的输出 | 行数 | 主错误指向 | 用户调用所在位置 |
| --- | ---: | --- | --- |
| GCC 17 | 65 | `alloc_traits.h:727:28` | `jobs.cpp:7:19` 在实例化历史里 |
| Clang 22 | 20 | `alloc_traits.h:716:4` | `jobs.cpp:7:10` 在一条 note 里 |
| CX 配合带类型信息的 CXC | 11 | `jobs.cpp:7:20` | 主标记覆盖实参 `job`，并提示第 8 行 |

GCC 的首条错误里出现了类似下面的内部调用。这里略去了路径和前后候选列表。

~~~text
alloc_traits.h:727:28: error: no matching function for call to
'construct_at(std::unique_ptr<Job>*&, const std::unique_ptr<Job>&)'
~~~

这条消息在编译器内部完全合理。约束检查在尝试构造元素时失败，构造函数不可用，候选因此被排除。开发者要倒着走回到自己的代码，再去发现复制为什么发生。编译器已做过重载决议、模板替换和类型检查，使用者却还得从一串打印文本里重建这些关系。

### CX 实际输出

~~~text
   Check  jobs.cpp
error[CX4007] push_back would copy 'job', a std::unique_ptr
  --> jobs.cpp:7:20
 7 |     jobs.push_back(job);
   |                    ^~~
  --> jobs.cpp:8:12  same name appears later
 8 |     return job->priority;
   |            ^~~
  why     This overload copies the element. A std::unique_ptr has one owner.
  help    Check the later use of 'job' before moving it. If the container should own it, read
          through the stored owner after insertion.
~~~

标题给出对象、操作和限制。第一处下划线覆盖应检查的参数。第二处提供容易被漏掉的上下文。后端报告的失败点仍在 `related` 中，`cx check jobs.cpp -v` 能看到原始输出。

这里有两类证据，可信程度不同。

- **编译器确认的事实**包括所选重载、形参绑定为 `const&`、被删除的复制构造函数、参数名及其声明位置。
- **同名线索**来自源文件的有限向后查找。它不会越过明显的作用域或复杂表达式边界，也不能判断分支可达性、遮蔽或别名。记录明确携带 `role=possibleLaterUse` 和 `provenance=spelling`。这条线索只提示复核，不能单独拒绝编译。

### 为什么不能替用户自动补一个 move

如果容器负责持有对象，可以转移所有权，此后通过容器访问。

~~~cpp
jobs.push_back(std::move(job));
return jobs.back()->priority;
~~~

如果调用者还要独立持有原对象，且业务允许复制 `Job` 的值，可以为容器创建独立对象。

~~~cpp
jobs.push_back(std::make_unique<Job>(*job));
return job->priority;
~~~

两种写法的对象身份、分配次数和所有权都不同。只改第 7 行可能把一次编译错误变成第 8 行的空指针解引用。这里的建议必须由人或了解意图的 Agent 审核，不能由自动修复器静默执行。相同的规则也适用于添加 `unsafe`、缩窄转换、改变锁策略、移除约束或更换容器。

## 2　真正影响理解的六件事

| 问题 | 读者的成本 | CX 的处理 |
| --- | --- | --- |
| 失败点与决策点分离 | 调进分配器或标准库实现，误以为要改上游 | 优先展示有证据的项目调用点，保留原始失败点 |
| 错误的因果关系散在多行 | 必须把候选、约束、实例化和注释拼回一条理由 | 将相关记录组织在同一条诊断下，标注声明、起点、失效和使用 |
| 编译器内部类型名占满屏幕 | 很难找到几十个相同模板参数里差异最大的一个 | 类型转换优先给出 `expected`、`actual` 和约束声明，有歧义时保留候选 |
| 报错位置暗示了错误的改动 | 漏写分号时读者怀疑下一行正确的 `return` | 同时显示上一行与发现异常的 token，只给出有根据的定位精度 |
| 建议缺少副作用和使用条件 | 为了编过而引入悬垂、窄化或所有权变化 | 明确列出需要复核的前提，不把高风险操作当作可自动执行的补丁 |
| 输出没有稳定的消费协议 | Agent 按文案、引号、颜色或缩进匹配，不同环境立刻失效 | 版本化记录、稳定编号、显式证据来源和坐标单位，未知类别保留原始诊断 |

GCC 和 Clang 都有相当成熟的诊断基础。GCC 支持源范围、模板类型差异、路径、修复与独立格式的输出。Clang 可以突出表达式范围，解释类型，并给出修复。问题集中在复杂错误的**信息优先级**。完整 SARIF 适合交换证据，但仅仅更换序列化格式，依然无法决定哪一处需要用户作出选择。参考 [GCC 诊断输出选项](https://gcc.gnu.org/onlinedocs/gcc/Diagnostic-Message-Formatting-Options.html) 与 [Clang 的诊断示例](https://clang.llvm.org/diagnostics.html)。

## 3　借鉴 Rust、JavaScript 工具链与 Python

| 借鉴对象 | 值得借的机制 | CX 如何使用 |
| --- | --- | --- |
| [Rust 编译器诊断指南](https://rustc-dev-guide.rust-lang.org/diagnostics.html) | 主范围单独显示时也能解释问题，附加范围承担不同角色 | 第一个标记圈出要检查的表达式，相关位置解释由来 |
| [rustc JSON](https://doc.rust-lang.org/rustc/json.html) | 位置、子诊断、建议及适用性可以独立读取 | 人和 Agent 共享一次编译产生的证据，修复的可信度使用明确字段 |
| [Node.js 错误码](https://nodejs.org/api/errors.html#errors_error_code) | 稳定的错误种类与可改写的显示文本分开 | 按 `code` 分派，文案可以改进和本地化 |
| [Babel code frame](https://babeljs.io/docs/babel-code-frame) | 以局部源码和范围为中心展示问题 | 可直接复制到终端、CI 日志和纯文本聊天 |
| [TypeScript 错误说明](https://www.typescriptlang.org/docs/handbook/2/understanding-errors.html) | 把类型不相容拆成有层次的理由 | 先指出调用要求，再给约束失败原因，必要时保留候选声明 |
| [Python PEP 657](https://peps.python.org/pep-0657/) | 同一行内可以有多个会出错的子表达式 | 有可靠列信息就圈出具体表达式，只有源行映射就只标行 |

JavaScript 运行时、TypeScript 类型检查器和 Babel 属于不同工具。Python 的 traceback 是运行时定位。这里借用的是它们对证据的组织方式，不能用一次运行中的堆栈替代 C++ 的静态证明。


## 4　同一套风格怎么处理不同错误

| 情形 | 先回答什么 | 保留的证据和修复限制 |
| --- | --- | --- |
| `CX4004` 实参转换 | `publish(int)` 收到 `const char*` | 分列 `expected`、`actual` 和形参声明。解析字符串与改变函数签名是不同选择 |
| `CX4005` 重载 | 哪个调用没有匹配 | 保留相关声明。候选均不可行时，不能挑出一个假装已经选中 |
| `CX4006` 约束 | `steps` 要求整数，这里推导为 `double` | 只有确认 `std::integral` 时才解释整数约束。直接转型会丢失小数 |
| `CX4013` 缺分号 | 语法分析器在 `return` 处遇到问题 | `detectedAt` 与上一行分别展示。没拿到可靠的插入点就不生成编辑 |
| `CX2002` 移动后使用 | 哪个值已经被消费，在哪里再次读取 | 保留创建、消费与使用的位置，不能将所有 `std::move` 一律当作移动 |
| `CX1003` 经过 Cpp2 转译的裸指针访问 | 源文件哪一行触发 Strict | 只有行号映射时使用 `columnUnit=line`，不把生成的 C++ 列号套到原文 |
| `CX4010` 链接失败 | 哪个符号找不到定义 | 检查哪些目标实际参加链接。只有符号时不虚构 C++ 源码位置 |

下面是另外三个测试的实际定位。每个建议都保留开发者需要判断的部分。

~~~text
error[CX4006] 'steps' requires an integer type, got 'double'
  --> concept.cpp:3:19
 3 | int main(){return steps(2.5);}
   |                   ^~~~~~~~~~
  why     The parameter is constrained by std::integral.
~~~

~~~text
error[CX4013] Expected ';' before the next token
  --> syntax.cpp:3:5  detected here
 3 |     return count;
   |     ^~~~~~
  --> syntax.cpp:2  previous line
 2 |     auto count = 42
~~~

~~~text
error[CX1003] raw pointer access requires unsafe(pointer_deref)
  --> bad_nested.cpp2:1
 1 | int value(int* p) { return *p; }
  help    Accept a reference or a checked view with a valid owner.
~~~

## 5　给 Agent 的契约

~~~sh
cx check jobs.cpp --json
cx inspect explain CX4007 --json
cx check jobs.cpp -v
~~~

第一条命令预期返回非零。调用方应先接收输出，再判断成功状态。对这里的 `check` 失败，外层沿用 `cx-error/1`，诊断结构独立声明为 `cx.diagnostics.v1`。以下只摘录示例中的字段。为了阅读把源路径缩成了文件名。

~~~json
{
  "command": "check",
  "ok": false,
  "exitCode": 1,
  "diagnosticSchema": "cx.diagnostics.v1",
  "diagnostics": [{
    "code": "CX4007",
    "severity": "error",
    "source": "jobs.cpp",
    "line": 7,
    "column": 20,
    "columnUnit": "byte",
    "endColumn": 23,
    "primaryRole": "argument",
    "classification": "frontend",
    "provenance": "cxc",
    "expected": "copy-constructible element",
    "actual": "std::unique_ptr<Job>",
    "related": [{
      "role": "possibleLaterUse",
      "provenance": "spelling",
      "line": 8,
      "column": 12
    }],
    "actions": [{
      "applicability": "review",
      "title": "Transfer ownership to the container",
      "requires": [
        "ownership transfer is intended",
        "the original value is no longer needed"
      ]
    }]
  }]
}
~~~

1. **先看结果。** 同时检查进程状态、`ok`、`format` 和 `diagnosticSchema`。没有结构化诊断也可能因为驱动或依赖故障而失败。聚合命令可能把诊断放在对应的 `steps` 中。
2. **按规则与位置定位。** `code` 是错误类别，不是这个错误的唯一实例。多处同类错误都要保留。`title`、`message` 和 `explanation` 供阅读，文本允许变化。未知字段保留，未知代码展示原始原因。
3. **分清证据来自哪里。** `provenance` 标明当前位置的来源。`classification` 标明这次归类的依据。位置可以来自 SARIF，类型判断同时来自前端。不能仅凭 `code` 断定获得了有类型的证据。
4. **明确坐标。** CX 的源码行列从 1 开始，范围右端不包括在内。`byte` 表示 UTF-8 字节列，`display` 表示显示列。制表符、多字节字符及组合字符会影响换算。只有 `line` 或后端精度未知时不可直接编辑。CXC 底层事实中的 `endInclusive` 需要按其自身协议处理。
5. **把建议与授权分开。** `review` 要求复核，不能直接执行。即使拥有 `edits`，也要核对读取时的源文件是否仍然一致、编辑是否相交以及能否安全定位。未经授权不能放宽 Strict、扩大 unsafe 范围或删除断言。修改后重新编译并执行相关测试。

## 6　证据从哪里来

CXC 在编译现场记录选定的类型、绑定、约束、构造函数和实例化位置。支持这一能力的托管前端通过 `cxc --version --json` 声明 `diagnosticFacts`。在 CX 内部，原始诊断、SARIF 和逐条前端记录分开接收。匹配会核对本次编译中的诊断编号、严重性和位置。冲突、缺失和版本不兼容时保留能确认的结果。

| 可用证据 | 可以做什么 | 不能推断什么 |
| --- | --- | --- |
| 有类型的前端事实 | 说明触发的绑定、类型、被删除的复制或失败的约束 | 业务是否要求所有权转移 |
| SARIF | 读出原始范围、相关位置、候选和后端修复 | 每条 note 都是独立根因 |
| 旧工具或兼容编译器文本 | 保留原文与可识别位置，用 `backend-pattern` 标明模式归类 | 文本匹配等同于语义分析 |
| 同名源码线索 | 提醒检查影响范围 | 同一实体、必经路径或非法读取 |

Strict 的编译决定仍由安全检查器作出。诊断层只解释已有决定。Cpp2 先由 CX 维护的前端转译，涉及原生代码的错误要保留生成位置与原始位置的区别。启用诊断采集不能污染调试信息、LTO 选项、构建缓存键或最终产物。已有测试分别比较开关前后的退出状态、普通错误流、Strict 记录和有代表性的目标文件。

## 7　怎么继续改进

- 用同一份错误样例比较人类首次定位到正确表达式的用时、初次修改是否正确、Agent 需要读取的日志量和重新编译次数。记录编译器、标准库、系统和语言模式。第 1 节的行数只衡量输出量。
- 把互相依赖的级联诊断折叠，保留无关的独立错误。只有能解释关联时才折叠。继续扩展到嵌套约束、宏展开及跨模块声明。
- 将修复前提变成可以验证的检查，并在重跑后再次判断。任何需要改变所有权、权限、运行时成本或公开接口的选择都要保留为待评审。
- 维护 [诊断结构](../schema/diagnostics.schema.json) 和 [回归用例](../tests/diagnostics.py)。新错误类型需有真实触发用例、相似但不应匹配的反例和兼容路径。
