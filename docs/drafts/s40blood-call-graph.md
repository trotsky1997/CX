# S40blood　跨翻译单元的调用解释

[离线工具](../../tools/s40blood_call_graph.py) 比较两次普通 Native 测试的实际构建收据。
它只解释在两代项目对象里分别观察到的直接调用。`reusable=false` 和
`skipTests=false` 始终成立。工具不改缓存、构建计划或测试选择，也不运行归档中的程序。

## 复现

使用 Python 3.11 或更新版本。`ARCHIVE` 指向
[真实多文件项目采集器](../../tests/s40blood_lowir_project_cli.py) 生成的完整目录。
保留原始文件名、字节和权限位，包括 `settings.json`、`abi.json`、`inputs`、
各阶段的 `action.json`、`test.*`、`before`、`after` 和 `project/.cx/native-dag`。
使用已有归档时无需重新构建。以下命令在 CX 仓库根目录执行，报告写入归档以外的目录。

```bash
python3 -B tools/s40blood_call_graph.py "$ARCHIVE" --before cold --after body > "$REPORT/cold-body.json"
python3 -B tools/s40blood_call_graph.py "$ARCHIVE" --before body --after position > "$REPORT/body-position.json"
python3 -B tools/s40blood_call_graph.py "$ARCHIVE" --before position --after default > "$REPORT/position-default.json"
python3 -B tools/s40blood_call_graph.py "$ARCHIVE" --before default --after clean > "$REPORT/default-clean.json"
python3 -B tests/s40blood_call_graph_test.py --archive "$ARCHIVE" -v
```

测试脚本不带 `--archive` 时只运行解析与传播单测，实物测试标记为跳过。
提供归档后还会用临时副本对照修改十种原始输入，验证错误摘要被拒绝。
另一个反例仅在内存副本中清除真实调用者的指令，保留符号和重定位，确认原调用点不再成立。

## 怎样读结果

- `changes` 以翻译单元和对象符号为联合键。比较两个 SHA-256 摘要、直接调用名集合和间接调用次数，
  记录新增、移除、接口、定义、调用或解析结果变化。某代没有可用的降级结果时保留
  `unobserved-before` 或 `unobserved-after`。
- `old.directEdges` 和 `new.directEdges` 分别给出每对函数的一处已核验调用，
  `callOffset` 从调用者函数起始位置按字节计算，指向 `E8`。
  一条关系可对应多条机器指令。
- 每代从变化点沿该代调用关系反向广度优先遍历。`paths` 中距离为零的是变化点，
  其余记录的 `via` 指向离变化点更近的直接被调函数。
  每个可达函数只列一条最短路径。新旧路径彼此独立，避免把旧调用点接到新目标。
- `conservative` 对每种未决原因给出计数和一例，区分函数定义、直接调用和间接调用。
  `unresolvedDirectEdges` 仅统计低级中间表示中无法核实的调用者和目标名对。
  `units` 同时保留语义观察是否完整及回退原因。缺少一条可确认路径不能证明行为没有变化。

## 真实记录

本次输入是 `cx-native-analyzer-phi-edge-test`，使用
`tests/cxanalyzer_phi_edge_query.cpp` 和 `support/cx/analyzer/phi_edge_query.cpp`。
该轮 CXC 的驱动 SHA-256 为 `ca0ff6309062e297407e93b2bbec5aa876b88c72c0029352aef5c15f56a6c24e`。
两个翻译单元分别记录 957 和 1,030 个函数，两者的语义观察均保留
`observation-budget` 回退。

| 对照阶段 | 观察到的变化 | 反向解释 |
|---|---|---|
| cold → body | 本地函数 `matches` 的定义 | 两代均为 `matches` → `phi_edge_query` → 另一单元的 `main` |
| body → position | 只移动源文件坐标 | 两代无变化点 |
| position → default | 改变头文件默认实参后，`main` 的定义变化 | 变化点在调用方 |
| default → clean | 相同源码重新冷建 | 两代无变化点 |

cold 与 body 每代各核实 6 条直接关系，含 1 条跨单元关系，另有 4,733 条直接关系未决。
其中 4,579 条因调用者本身是弱定义而保守处理。间接调用另计 6 次。
`main` 内偏移 13,281 和 `phi_edge_query` 内偏移 4,700 均有对应的直接调用指令。
这些记录只表明代码中存在调用，无法从中推断测试实际走过的分支。

## 证据与边界

1. 只接受同一归档内的单包、单测试、无模块、单路 CPU 的
   `test --offline --json -j 1 --mode ordinary-native --bootstrap-stage S40 --compiler cxc --compile-device cpu --impact`。
   对照调度图、原进程轨迹、实际编译和链接参数、程序执行及退出值。核对增量收据和每个已发布文件的
   摘要、大小、路径及生成目录清单。对复用对象沿旧快照查找生产收据，必须唯一匹配。
   复制后的目录仍使用收据中保存的 Linux 设备和 inode 编号复算清单，宿主文件的 inode 不参与比较。
   编译证据缺失、物理字节不符或结构损坏会非零退出。
2. 核对项目内部源文件和头文件的归档字节。系统头、SDK、外部动态库、CX 和 CXC
   只检查采集器保存的身份和上下文。工具不对外部二进制重做来源认证，归档摘要本身也不能认证发布者。
3. 逐对象解析 x86-64 ELF64 小端可重定位文件。`loweredDefinitions` 必须指明直接目标，
   调用者和目标都须有可确认的函数范围。同单元本地符号只在所属对象解析。跨单元还要求调用者
   对象有全局未定义函数符号，项目对象集合中有且仅有一个外部定义，且为强函数定义。
   还须在调用者范围内找到 `E8 rel32`、`PC32` 或 `PLT32` 重定位、匹配的符号索引和 `-4` 加数。
   这项检查针对 CXC 的对象编码，不覆盖其他架构、尾调用、动态分派或运行时符号替换。
   弱定义、分组段、歧义、未知符号、间接调用、缺失的降级记录和未确认的调用点均保守标记。
4. 单元读取上限与当前编译器一致，每个翻译单元 12,288 个函数、32,768 条直接关系、6 MiB
   序列化函数数组。解释器另设每代 64 个翻译单元、32,768 个函数、262,144 条直接关系和
   262,144 个 ELF 符号的上限。每个对象最多 1,048,576 个重定位，单文件最多 64 MiB，
   一次比较累计最多读入 512 MiB 归档材料，含沿历史回查的重复读取。两个阶段合计最多核对
   64 份收据，报告预算 16 MiB。超过预算会拒绝输出，避免将不完整遍历误作完整解释。
