# S40blood B2 · 优化前 LowIR 的变更说明

大型编译单元可能已超过前端观察预算。若 CXC 同时提供完整的 `loweredDefinitions`，CX 仍可比较这些函数在优化前的接口、定义和直接调用关系。该说明始终保留 `reusable=false`。它不能授权跳过语义检查、构建或测试，也不改变外层完整重查的判定。

## 比较规则

`cx::definition_impact::lowered(after, before)` 接受两份编译器影响报告，历史报告可缺省。外层动作负责核对工具链、源输入归属、目标、选项和环境。函数仅比较范围为 `pre-optimization-lowir` 的 `cxc.native-lowered-definitions.v1`。有序字符串按可打印 ASCII 字节比较，禁止空名、重复和乱序。每个符号最多 1,024 字节，每代至多 12,288 个函数、32,768 条直接调用边，单个函数的间接调用计数上限为 1,048,576。

| 输出 | 读取方式 |
| --- | --- |
| `changes` | 按链接符号名列出 `added`、`removed`、`interface`、`definition` 和 `calls`。后面三项分别比较两份接口摘要、定义摘要，以及直接调用目标集合和间接调用计数。同一函数可以有多种变化。 |
| `behavior` | 从所有变化点沿新旧两代的反向直接调用边广度优先传播。每个符号最多入队一次。仍存在的函数通过 `via` 追溯一步，起点的 `via` 等于自身。被删除的函数仍可通知旧调用者。 |
| `indirectCalls` | 任一已读取完整图存在间接调用时为真。报告没有为函数指针猜测目标。 |
| `reason` | 成功比较为 `observed-change` 或 `no-observed-change`。后者只说明提供的 LowIR 记录没有差异。 |

外部函数名可出现在调用目标中。如果该符号在另一代有定义，比较仍能识别定义进入或离开本单元的影响。两代都缺少定义的外部函数无法提供行为变更起点。当前比较也不追踪可能发生的内联、全局数据变化、间接调用去向或跨单元定义。

无历史时返回 `no-compatible-history`。旧报告缺少该块、结构矛盾分别返回 `missing-lowered-definitions` 和 `invalid-lowered-definitions`。生产者的 `observation-budget`、`unavailable-lowering`、`ambiguous-symbol` 只在未完成且函数数组为空时接受。比较结果最多合计 1,024 行，并对转义后的行文本采用 256 KiB 的保守预算。超过任一上限即返回 `comparison-budget`。上述无法比较的情况均不发布局部变化或传播结果。

## 复验

在 CX 仓库根目录编译专项测试。无参数时测试新增、删除、递归环、间接调用、外部符号、损坏输入与边界。传入 CXC 的 `dev/tests/native_s40blood_lowered_cli.py` 输出目录时，读取已保存的真实报告，检查 Cpp2 源码映射器及其调用程序。

```sh
clang++ -std=c++23 -Isrc -Isupport -Ithird_party/include \
  tests/s40blood_lowered_impact.cpp -o /tmp/cx-lowered-impact
/tmp/cx-lowered-impact
/tmp/cx-lowered-impact /path/to/cxc-lowered-reports
```

真实报告的用例分别检查二分查找中心点、函数体、参数宽度、宏选择的直接调用目标和仅移动源码位置的编辑。前端观察预算不足与 LowIR 是否可比较分开验证。生产者超限时，消费者必须停止传播。

## CX 项目级比较

`tests/s40blood_lowir_project_cli.py` 复制生产包 `cx-native-analyzer-phi-edge-test` 的源码、清单和依赖，在独立目录中调用五次 `cx test --impact`。原测试文件始终保持不变。验证器从 CXC 原始报告独立计算差异和反向调用关系，逐项核对 `build.impact.checkPlan[].loweredChanges`，并检查编译输入、缓存代际、ELF 定义和引用、链接记录与实际运行的程序。

Linux x86-64 验证需要 `strace`、`readelf`、普通 Native 工具链和只选择 libc 的显式 ABI 文件。输出目录首次运行时须不存在。需要隔离运行器时可增加 `--runner /path/to/runner`。保留原始路径、文件设备号和 inode 后，给相同命令增加 `--verify-only` 可只读复核。

```sh
python3 tests/s40blood_lowir_project_cli.py \
  --cx /path/to/cx --compiler /path/to/cxc \
  --abi /path/to/libc-abi.json --output /path/to/new-recording
```

使用 CX blood4 和 CXC build10 的一次连续实验中，测试单元观察到 957 个函数定义和 2,314 条直接调用边，查询实现单元观察到 1,030 个定义和 2,425 条边。两者各有 3 次间接调用。测试从每份原始报告计算这些数量，避免将特定工具链版本的总数写成常量。

| 操作 | 编译单元 | 链接次数 | LowIR 与产物 |
| --- | --- | ---: | --- |
| 冷构建 | 两个 | 1 | 无可比较历史 |
| 将 `matches` 的短路返回改成显式分支 | 查询实现 | 1 | 仅 `matches` 定义变化，影响沿直接调用边到达 `phi_edge_query` |
| 在查询实现开头增加注释和空行 | 查询实现 | 0 | 生成新对象，内容和影响报告均与上一步一致，复用已校验的可执行文件 |
| 将头文件 `record_limit` 默认值从 16384 改成 8192 | 两个 | 1 | 仅测试单元的 `main` 定义变化，仅测试对象内容改变 |
| 隔离已有缓存后对最终源码干净构建 | 两个 | 1 | 两个对象、可执行文件、诊断、影响报告及测试结果均与上一步一致 |

五次均执行原测试并通过。测试单元的 `main` 引用外部符号 `phi_edge_query`，实现单元定义该符号并调用本地 `matches`。修改默认参数时，两边都读取头文件，省略实参的调用方将新值编入自身，函数接口和已有直接调用目标保持不变。修改 `matches` 时，单元内传播只到 `phi_edge_query`，无法据此断定外部调用方的行为不受影响。该观察也不能穷举所有省略默认实参的调用。实验中八次编译的前端观察都达到预算上限，仍执行完整翻译单元检查，LowIR 说明始终保留 `reusable=false`。
