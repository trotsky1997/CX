# H3 编译与分析工作负载登记

本登记固定 [H3](../milestones/stage-40header-header-scalability.md) 的输入和计数方式。采用 S40blood 候选 13 的生产动作与 H1 完整包含轨迹。与 S40 原始基线的差异另见 [进入值说明](s40header-transition.md)。当前仅核验工作清单、检索和编辑行为，没有测得 Native 编译或分析提速。

## 真实分母

| 生产图 | 动作 | 不同源路径 | 物理头 | 高扇出头 | 高扇出头消费者并集 | 其中去掉纯系统头后的头数 / 消费动作数 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CXC N2 | 722 | 722 | 890 | 183 | 721 | 83 / 692 |
| CX X1 | 958 | 933 | 1,386 | 218 | 956 | 29 / 821 |

每个场景都给两侧提交该仓的**全部动作**。CX 有 18 个包，按路径合并会遗漏 25 次编译。CXC 的 `wasi_heap.cpp` 和 CX 的 `windows.cpp`、`windows_filesystem.cpp` 在高扇出头的消费者并集之外，仍须进入分母。分别报告整图结果和已登记热点组的观测结果。

- `actions.json` 按 `n2` 与 `x1` 分组，`key` 由图和原始序号组成。保留原始 `id`、`cwd`、`source`、源摘要和 `argv`。H1 的 `capturedArgv` 包含绝对路径和插桩参数。其 `--stats` 之前、驱动之后的选项切片是 `flags`，N2 有 2 组，X1 有 5 组。只用这段选项会漏掉模块参数。重放时显式映射工作区、SDK、驱动、外部头和输出目录，保留参数顺序、宏、查找顺序和目标。存档路径仅表示原机器上的身份。
- `module.scan` 保留扫描规则。X1 的 20 个模块提供者共有 27 条直接导入边。`requires` 的顺序与 BMI 绑定一致，`dependents` 列出直接使用者，`upstream` 和 `downstream` 分别列出传递闭包。各图 `*.cohorts.json` 的 `all.actions` 给出原始顺序，`all.schedule` 给出可用的拓扑顺序，`moduleScans` 标识需要扫描的动作。扫描与 BMI 成本计入原动作的处理，不能由历史扫描记录替代。
- `*.inputs.json` 留存全部物理输入。设备与 inode 只在该次捕获的图内有效，`physical` 也按图使用。路径别名归到同一项。`consumers` 计实际输入动作，`direct`、`transitive` 和 `entered` 另记直接包含、传递包含和进入动作，集合可能重叠。一个动作可以只探测存在性，输入次数不能直接当成展开次数。
- `headerRanking` 包含普通头、无扩展名头和文本包含片段。`highFanout` 的阈值固定为 `10 × inputActions ≥ 本图动作数`，纳入所有并列项。N2 至少 73 个动作，X1 至少 96 个动作。`highFanoutWithoutSystem` 只剔除标成纯系统的输入。两组各自给出全部头身份、消费者并集以及含必要提供者的执行顺序。

## 重建与复核

在 CX 根运行。令 `H` 指向存放 `original.json`、`metrics/report/`、`captured/ordered.json` 和 `captured/h1c-census/` 的 H1 数据目录，`BLOOD` 指向原始的双仓 S40blood 目录，`REG` 指向一个尚不存在的新目录。重建读取完整 H1，核对报告、表格、原命令、捕获记录、解压后的轨迹与依赖、诊断及模块产物。已有登记包可直接从 `verify` 开始。

```sh
python3 -B tools/s40header_workload.py freeze \
  --report "$H/metrics/report" --census "$H/captured/h1c-census" \
  --modules "$H/captured/ordered.json" --original "$H/original.json" \
  --blood "$BLOOD" --output "$REG"
SHA=fa47a0873fac1b8cb6dcfc171d4c8da3b4348d5c7e8b7e79cece6fa993d54ced
python3 -B tools/s40header_workload.py verify --registry "$REG" --sha256 "$SHA"
CX_S40HEADER_WORKLOAD="$REG" CX_S40HEADER_WORKLOAD_SHA256="$SHA" \
  CX_S40HEADER_BLOOD="$BLOOD" python3 -B tests/s40header_workload_test.py -v
```

`SHA` 固定 `manifest.json`，其文件表再绑定 656 个文件。动作表 SHA-256 为 `2e712e9fc3be7b1354893b3fe256bb215033af30ce08f2ef96ece319a0a7e746`。仅有工作清单时，校验可发现已登记文件的缺失、替换或额外文件，无法重新证明 H1 抓取过程。换用新的图或改动编辑锚点需另行登记，不可用本轮测量结果倒选消费者。

## 实际变更

`changes.json` 中每项只变动一个文件。覆盖数来自编辑前的观测。影子头的观察范围只计原先确实先查找该缺失路径、随后找到指定头的动作。

| 案例 | 工作区相对路径 | 观测动作 | 修改 |
| --- | --- | ---: | --- |
| `n2.single-header` | `dev/src/support/memory/arena.h` | 585 | 利用已校验的幂次对齐量改写补齐表达式 |
| `n2.single-implementation` | `dev/src/native/asm/module_symbols.cpp` | 1 | 改写数字范围判定 |
| `n2.missing-candidate-insert` | `dev/src/lowir/support/memory/arena.h` | 431 | 在 831 次相对查找原先未命中的位置放入同名头 |
| `x1.single-header` | `support/cx/json_hex.hpp` | 496 | 改写数字与字母的分支 |
| `x1.module-header` | `support/cx/core/result.hpp` | 352 | 调换条件表达式两臂并反转条件，覆盖 20 个提供者 |
| `x1.single-implementation` | `src/cps_installed_component_query.cpp` | 1 | 调换两个点路径判断的先后 |
| `x1.missing-candidate-insert` | `src/cx/json_profile.hpp` | 461 | 在 481 次有序头目录查找原先未命中的位置放入同名头 |

两个影子头转入原命中路径，并增加可在预处理结果中识别的声明。每次缺失查找的拥有者、源行、请求和原命中状态见 `witnesses`。重测必须确认新的命中路径、依赖记录与恢复后的缺失候选。对象相同也可能有查找变化。`observedActions` 是原图见证的动作，`withDownstream` 再包含下游，`includingPrerequisites` 加上前置模块。三者均不能作为裁剪提交集合或跳过重算的证明。

令 `COPY` 为独占的一次性源码副本根目录，N2 使用整个 CXC，X1 使用整个 CX。每项从相同初态独立开始。不要使用硬链接副本或在登记包内编辑。工具核对编辑前后文件摘要，恢复时若有意外更改会拒绝覆盖。文件恢复保留内容，时间戳与 inode 可能改变，新增的空目录可能保留。

```sh
python3 -B tools/s40header_workload.py edit --registry "$REG" --sha256 "$SHA" \
  --case x1.missing-candidate-insert --workspace "$COPY"
# 在此执行变更后的实际处理并与干净对照核验，再恢复并复查。
python3 -B tools/s40header_workload.py edit --registry "$REG" --sha256 "$SHA" \
  --case x1.missing-candidate-insert --workspace "$COPY" --restore
```

## 增长曲线输入

`synthetic/index.json` 定义 4 个系列，各取 N = 2、4、8、16、32。每点有 8 个独立翻译单元，共 160 个动作。下表为每个动作应观察的头请求、进入和不同文件数，包含 `priority.hpp`，不计主文件。这里列的是结构上的预期计数。

| 系列 | N 的含义 | 请求 | 进入 | 不同文件 |
| --- | --- | ---: | ---: | ---: |
| `fanout` | 满二叉树的叶数 | 2N | 2N | 2N |
| `diamond` | 逐层共用带保护前级的菱形深度 | 4N + 2 | 3N + 2 | 3N + 2 |
| `repeat` | 以不同宏重复包含同一个无保护片段的次数 | N + 2 | N + 2 | 3 |
| `branch` | 每个翻译单元选择的宏分支数 | N + 2 | N + 2 | N + 2 |

每个动作都给出真实 CXC 选项、源、导出函数和各状态期望值。单头修改时重复包含的返回值增加 4N，宏分支仅 4 个翻译单元增加 4，其他系列全部增加 4。分支常量采用内部链接。单实现修改仅让首个单元增加 9。同名遮蔽经 `-Iearly -Ilate` 使每个单元增加 16。可单独运行 `python3 -B tools/s40header_workload.py synthetic --output "$NEW"` 生成全套输入。把单个点目录复制到 `COPY` 后可沿用上述编辑命令，例如 `--case synthetic.diamond-08.single-header`。

单测可用 Clang 检查所有点的包含次数，在最大宽度下对每个系列的初态与三种改动链接并检查函数返回值，另取两个原始包含指令检查真实头的同名遮蔽和恢复。没有 Clang 会跳过相关检查。宿主预处理与行为对照不能说明 Native 下的耗时或正确性。

## 后续测量边界

先另行固定机器、核心绑定、并行数、内存限额、编译器及源码与 SDK 摘要、路径映射、诊断和分析规则、缓存初态。若布局和工具都改动，分别交叉新旧布局及工具，保留同一动作身份。每仓、每项指标、每个场景预定基线先跑与候选先跑交替共 6 轮配对。冷全量、热强制全量、单头、单实现、遮蔽、恢复和无变化分开记录。

编译从提交动作集到全部对象、依赖与诊断可用，包含必要扫描和 BMI。分析从提交相同源码与规则到完整诊断、语义和依赖事实可用，计入必要的上游工作。缓存建立与更新既要单列也要计入对应端到端时间。记录墙钟原值、中位数、尾延迟、CPU 时间、峰值内存、缓存体积、命中来源与实际重算，并与变更后的干净全量做输出对照。未完成、失败、无改动、零重算或仅合成结果均不得用来证明 H3 达标。
