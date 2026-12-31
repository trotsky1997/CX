# S40 与 S40blood 的生产头文件输入差异

本稿使用归档离线整理 H0 的两个历史截面，保持[阶段状态](../milestones/stage-40header-header-scalability.md)不变。两份记录覆盖相同的 CXC N2 自举和 CX X1 冷构建动作，按[原始 S40 清单](s40header-inputs.md)的物理身份及逻辑字节口径计算。以下只统计生产编译输入。

## 结果

| 统计项 | CXC N2，S40 → S40blood | CX X1，S40 → S40blood |
| --- | ---: | ---: |
| 编译动作 | 719 → 719 | 958 → 958 |
| 不同主源路径 | 719 → 719 | 933 → 933 |
| 并发参数 | 3 → 4 | 4 → 4 |
| 物理头与文本片段 | 885 → 894 | 1,378 → 1,386 |
| 头与编译动作的不同组合 | 81,107 → 82,445 | 146,987 → 148,554 |
| 头部唯一字节 | 5,779,888 → 5,926,702 | 6,574,895 → 6,663,070 |
| 头部逻辑输入字节 | 477,643,511 → 489,601,991 | 1,152,457,381 → 1,169,579,067 |
| 头部重复逻辑字节 | 471,863,623 → 483,675,289 | 1,145,882,486 → 1,162,915,997 |
| 全部物理输入 | 1,604 → 1,613 | 2,324 → 2,332 |
| 多拼写物理身份组 | 13 → 13 | 9 → 9 |
| 同一动作内的额外别名行 | 35 → 37 | 48 → 48 |
| 实际查找尝试计数 | 959,450 → 972,774 | 3,950,384 → 3,983,661 |
| 每个动作内按路径去重后查找行数 | 422,013 → 428,467 | 1,427,859 → 1,431,044 |
| 上述行中打开的候选 | 81,142 → 82,482 | 147,036 → 148,603 |
| 上述行中未打开的候选 | 340,871 → 345,985 | 1,280,823 → 1,282,441 |

两仓原有的生产头在新清单中均可配对。CXC 有 34 个既有头的内容摘要变化，22 个既有头的消费者集合变化。CX 分别为 37 和 5，两个集合允许重叠。只按参与生产编译的输入判定新增和移除，不推断文件在仓库中的首次出现时间。

### 重复逻辑字节为何增加

同一物理头的字节数和消费者动作数分别记作 B 和 N，重复逻辑字节为 `B × (N − 1)`。先固定旧消费者数量，计算文件大小变化，再使用新大小计算消费者数量变化。交叉项因此进入第二项。新增和移除文件直接记入各自的全部差额。此分解只用于核对总数。

| 构成 | CXC N2 | CX X1 |
| --- | ---: | ---: |
| 既有头的大小变化 | +9,159,708 | +15,477,043 |
| 既有头的消费者数变化 | +2,644,857 | +1,415,826 |
| 新增头与片段 | +7,101 | +140,642 |
| 合计 | **+11,811,666** | **+17,033,511** |

两边贡献最大的单个头都是 SDK `<iterator>`，从 13,722 增至 19,381 字节。CXC 仍有 694 个消费者，CX 仍有 946 个，重复逻辑字节分别增加 3,921,687 和 5,347,755。另一个例子是 `native_floating_classification.hpp`，大小保持 3,193 字节，消费者分别从 15 增至 708、从 636 增至 952。

### 新增输入影响表

完整动作 ID 存在报告的 `added.csv`，每一行的 `gained` 都列出全部消费者。下表对两个图各自计数，所选 SDK 的同名文件在两图中分别来自 N1、N2 的安装目录。

| 图 | 新增头或片段 | 字节 | 动作数 | 消费者 |
| --- | --- | ---: | ---: | --- |
| N2 | SDK `<version>` | 263 | 28 | 详见清单 |
| N2 | `dev/src/driver/native_lowered_impact.hpp` | 6,791 | 1 | `driver/toolchain` |
| N2 | `dev/src/sema/native_borrow_bounds.inc` | 6,916 | 1 | `sema/native_typed_facts` |
| N2 | `dev/src/sema/native_borrow_facts.hpp` | 27,489 | 1 | 同上 |
| N2 | `dev/src/sema/native_borrow_owners.inc` | 22,104 | 1 | 同上 |
| N2 | `dev/src/sema/native_borrow_switches.inc` | 8,482 | 1 | 同上 |
| N2 | `dev/src/sema/native_definition_facts.hpp` | 17,470 | 1 | 同上 |
| N2 | `dev/src/sema/native_impact_facts.hpp` | 3,197 | 1 | 同上 |
| N2 | `dev/src/sema/native_observed_declarations.hpp` | 31,009 | 1 | 同上 |
| X1 | SDK `<version>` | 263 | 525 | 详见清单 |
| X1 | `src/capnp_cli_location.hpp` | 2,836 | 1 | `capnp_command.cpp` |
| X1 | `src/native_declaration_impact.hpp` | 16,459 | 1 | `build.cpp` |
| X1 | `src/native_definition_impact.hpp` | 10,733 | 1 | `build.cpp` |
| X1 | `src/native_lowered_impact.hpp` | 6,631 | 1 | `build.cpp` |
| X1 | `src/scenario_observation.hpp` | 3,280 | 1 | `scenario.cpp` |
| X1 | `src/service_clock.hpp` | 2,830 | 2 | `native_api_worker_launch.cpp`、`scenario.cpp` |
| X1 | `src/worker_deadline.hpp` | 927 | 1 | `native_api_worker_launch.cpp` |

### 头部逻辑输入最密集的动作

CXC 的 `driver/toolchain` 读取清单中有 472 个头或文本片段，合计 2,698,317 字节。增长最多的是 `sema/native_typed_facts`，增加 27 个头及片段、233,571 字节。CX 根包的 `src/cache.cpp` 有 214 个头或片段，合计 2,577,443 字节。增长最多的是 `src/build.cpp`，增加 5 个头及片段、78,686 字节。这些动作可用来选择后续测量样本。原始平面依赖没有直接包含关系或预处理开销，无法推出实际磁盘读取、词元、耗时、内存和提速结论。

## 复核

在 CX 仓库根目录使用 Python 3.10 或更新版本。`BASE` 指向原版提取器生成并保留的报告目录。如果尚未提取，先按[S40 清单说明](s40header-inputs.md)运行一次。`FINAL` 应含 `n12`、`stage12` 和 `src12`。联合收据、原清单、两代编译器和工程产物身份、[S40blood 全图核验报告](s40blood-graph.md)及其冷、热、收据摘要均固定到本次归档。输出使用不存在的新目录。

```sh
RAW=/path/to/s40-final/raw
BASE=/path/to/header-baseline/report
FINAL=/path/to/blood-dev/final
OUT=/path/to/header-entry/report
python3 tools/s40header_entry.py --raw "$RAW" --baseline "$BASE" \
  --final "$FINAL" --graph /path/to/整图.json --output "$OUT"
S40HEADER_ENTRY_REPORT="$OUT" python3 tests/s40header_entry_test.py -v
```

- `summary.json` 保存两个截面的清单摘要、组件差额、热点和各表摘要。`entry/` 的七张表采用原归档的编号方式。X1 的 `recordedArguments` 是增量收据保存的编译参数，不包含进程跟踪所需的完整命令行。
- `headers.csv` 逐头给出两代的所有别名、内容摘要、消费者数、增减消费者、逻辑字节和差额分解。`tus.csv` 对齐全部 1,677 个动作。`lookup-changes.csv` 列出路径打开状态或消费者集合变化的候选。CXC 新增 6,454 个动作与路径组合，CX 新增 7,649 个、移除 4,464 个。
- 同一图内沿用设备号和 inode 合并别名。跨归档只替换源码、SDK 和外部包含目录的根前缀，再用所有原始拼写做一对一配对，保留路径中的 `..`。不跨阶段比较 inode。别名组拆分或合并无法唯一配对时拒绝。TU 按动作 ID 和根相对主源路径配对，保留同一源在不同包中的独立使用。
- S40blood 的 CXC 逐条核对 1,447 条源码树输入路径、181 条 SDK 路径。CX 核对 2,038 条源码树路径、278 条 SDK 路径及 12 条已发布 BMI。另有 31 个外部头在本批归档中只有依赖记录，逐条列入 `entry.externalRecordOnly`，未用其他版本原件替代。原 S40 的材料边界见对应说明。
