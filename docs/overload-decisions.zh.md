# 追踪调用实际选中了谁

同样的 `decode(1)`，升级库以后可能换了实现。要确定发生了什么，最好保留调用点、参与比较的声明、每个实参的转换及编译器最终选择。

使用具有 `cxc.overload.v1` 能力的 CXC。`cxc --version --json` 应包含 `"overloadReport": "cxc.overload.v1"`。老版本或其他编译器无法提供这类证据时，CX 会报错。

## 一次可复现的变化

```sh
cx new choices
cd choices
```

先把 `src/main.cpp` 写成下面这样。

```cpp
#include "codec.hpp"

int main() {
    return decode(1) == 1 ? 0 : 1;
}
```

在 `src/codec.hpp` 只提供一元长整数版本和二元版本。

```cpp
inline int decode(long) { return 1; }
inline int decode(int, int) { return 0; }
```

```sh
cx inspect query resolutions decode --save before
```

保持调用者原样，向头文件追加一行。

```cpp
inline int decode(int) { return 2; }
```

```sh
cx inspect query resolutions decode --since before
cx inspect query resolutions decode --since before --json
cx inspect query resolutions decode --cached --require-match --json
```

新版本的一元 `int` 函数胜出。调用 `long` 版本仍可行，实参要做标准转换。二元函数参数个数不符。此时再运行示例，程序会返回 1，说明新绑定可以改变行为。

## 读取自动化数据

```sh
cx inspect query resolutions decode --json |
  jq '.rows[] | select(.kind == "resolution") |
      {location, candidates: [.candidates[] | {signature, selected, viability, reason, conversions}]}'
```

- `lookup` 展示普通查找的结果 `ordinary`、实参依赖查找（ADL）后的集合 `combined` 和搜索范围 `searched`。即使没有新声明，关联命名空间也可能出现在这里。只有进入 ADL 的查找才有这种事件。
- `resolution` 展示重载决议。`selected` 标记胜出者。没有胜出的可行函数仍保留 `viability = "viable"`。`ignored` 表示编译器走了捷径，未继续尝试该候选。不能由此断言某个约束不满足。
- `conversions[].slot`、`argument` 从零计数。隐含对象参数有独立标记。`location.column` 从一开始按字节计算，缺失声明位置可以是 `null`。模块归属可能显示为 `decode@codec`。
- `imports` 是编译单元记录的导入项。`instantiations` 记录实例化上下文。一个位置可能有多个实例。查找与决议由不同编译阶段产生，位置可能分别落在一对括号的两端。
- `changes` 按源位置、调用方、事件种类与编译组比较。报告增加、移除和改变。增加一个参数个数不对的函数，或者把声明下移一行，都可能改变候选记录。
- 对每个决议位置，`selection.before` 和 `selection.after` 分别列出排序后的胜出签名，保留重复项。`same-signatures` 表示签名集合未变，`changed-signatures` 表示同等数量的调用选中了不同的签名组合。`unpaired` 表示调用数不同或一侧缺失，`unknown` 表示缺少足够的胜出信息。同位置的多个实例仍需查看 `instantiations`。同名签名不能证明定义、行为和 ABI 一致。
- `--save` 保存当次编译覆盖的所有函数名。`--cached` 只读最近一次已完成记录，支持 `--limit`、`--overlay` 和 `--require-match`。要在自动化里阻止使用已知过期结果，应指定 `--require-match`。检查只涵盖记录在案的输入，外部状态另列。

## 多次实例化的归因

每行的 `instance` 给出 `id`、`basis`、`context`、`observations` 和 `status`。`compiler-reported-context` 使用 CXC 实际提供的实例化上下文；`instantiation-request` 只关联请求位置及其记录的源码摘要，不能当作完整模板实参。缺少足够上下文时为 `insufficient-context`。同一身份有多条观察时保持 `ambiguous`，即使用 `--limit 1` 显示一行也不会被误认为唯一实例。

带 `--since` 的响应还提供 `instanceComparisons`，包含所有匹配位置的逐实例对照，涵盖原始事件集合没有变化的位置。每项分别给出 `pairing`、`change`、前后证据和决议的 `selection`。只有唯一可配对的观察才可报告 `same-signatures` 或 `changed-signatures`。碰撞或缺少上下文时为 `unknown`，一侧缺失或请求源码已变化时为 `unpaired`。原有 `changes` 仍表示原始事件集合的变化，原有位置级 `selection` 仍是签名多重集对照。

例如两个类模板静态初始化在同一源码位置调用 `decode`，头文件变更使两个实例交换 `int` / `long` 重载，位置级签名集合可能相同。逐实例证据可以将唯一请求点的改选分别列出；参数包展开使请求点和上下文都重合时，报告无法归因。即便两个集合完全相同，也不能用它证明各实例、行为或 ABI 未变化。[端到端回归](../tests/resolutions.py) 同时包含这些正反例和缺失摘要、事件重排、请求源码变更。

## 开销和限制

首次查询会对缺少决议证据的 C++ 单元重编译。CXC 在同一趟编译里写出目标文件和决议记录。再次查询会核对编译动作与记录摘要。对象命中而决议记录缺失或损坏时，CX 会重新取证。记录开关及私有临时文件名不会写进 `compile_commands.json`。

开发者可以单独检查无法通过编译的文件。保留返回码并分别读取两份 JSON，决议文件按行存储，最后一条记录给出事件总数。一次命令只传入一个 C++ 翻译单元。

```sh
cxc -std=c++29 -fsyntax-only example.cpp -fcx-overload-report=decisions.jsonl --json
```

这里报告实际发生的具名函数和成员重载决议，省略系统头内部调用、试探性查找、尚未实例化的依赖表达式和部分专用运算符路径。选中某个声明也不能保证调用最终合法，例如该函数可能已被删除。项目级查询要求所选单元通过编译。需要搜索同名声明时仍可用 `cx inspect query overloads decode --compiler clang`。跨版本比较时必须保持编译器、目标、根包和构建配置一致。

可查看[端到端用例](../tests/resolutions.py)、[协议](../schema/automation.schema.json)和[实现](../src/resolutions.cpp)。
