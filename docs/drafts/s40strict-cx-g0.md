# S40strict G0 · CX 生产输入清单

S40 的 W 账本与 S40strict 首次尝试选择了相同的 18 个包、958 个编译动作。根包占 641 个动作，17 个静态依赖包占 317 个。933 条主源路径中有 25 条分别由两个包编译，各自保留独立动作。20 个模块提供者和 27 条有向导入边的名字、顺序与再导出属性在 W 的模块实物和 Strict 的 P1689 扫描之间一致。

[逐项清单](s40strict-cx-g0-inputs.json) 记录源与输入的对应关系。[变更报告](s40strict-cx-g0.json) 按相邻版本列出每个变更文件的新旧 SHA-256、涉及的主源动作、W 中的消费者数和修改理由。两份文件只包含相对路径、动作标识、统计和摘要。

## 冻结结果

| 版本 | Git 快照 | 纳入比对的文件 | 相邻版本主源变化 | 相对 W 的主源变化 | W 曾读入本次变动文件的动作数 |
| --- | --- | ---: | ---: | ---: | ---: |
| S40 | `9f3d8ad` | 2,023 | — | 0 | — |
| S40blood | `105cd16` | 2,030 | 8 | 8 | 517 |
| S40header | `7be1dd9` | 2,030 | 14 | 22 | 458 |
| S40strict | `285c0ef` | 2,031 | 2 | 22 | 3 |

- W 的 958 份原始依赖报告共记录 17,160 个去重后的项目输入与动作配对，涉及 2,004 个项目文件。逐个文件的摘要均与 S40 提交一致。另加入工作区清单及 18 份包清单。SDK、外部 ABI 和生成的 BMI 单独归属，未混入项目源码计数。
- 四个版本的工作区清单和所选包清单逐字节一致。`cx-ipc` 使用 `target.linux.native.sources` 覆盖基础列表，因此还包含 5 个 Linux 实现。其余测试包等项目的改动不会扩大 CX 自身的生产范围。
- S40blood 增加 7 个私有头，S40header 增加 2 个并移除 2 个，S40strict 增加 1 个。新增头通过显式包含位置和实际文件摘要核对。表末列只统计 W 当时实际读过的变动文件，按动作去重，不推算后续版本的失效范围或执行量。报告的 `outsideW` 单列 8 个 W 未使用的支持库文件。
- Strict 首次尝试的 2,031 份物理文件逐字节对应 `285c0ef` 的受查集合。其稳定摘要为 `342bac247152beea0760ecacdbd5b5003664e0767ff1fc24517d5fef33a38eb3`。这是源码和清单的比对范围，尚未执行的编译动作没有实读证明。

## 主源变化与调度

下表使用 `src/` 下的文件名，支持库路径另列。

| 版本 | 主源 | 原因 |
| --- | --- | --- |
| S40blood | `commands.cpp`、`main.cpp`、`diagnostic.cpp`、`runner.cpp` | 增加影响解释、编译事实和真实测试选择结果。 |
| S40blood | `native_api_worker_launch.cpp`、`scenario.cpp` | 用显式时钟和文件服务处理工作进程超时及调用留档。 |
| S40blood | `support/cx/logging.cppm`、`support/cx/test/junit_report.cpp` | 补齐日志模块的全局片段容器声明，解决 JUnit 注册标签歧义。 |
| S40header | `build.cpp` | 记录缓存验证和实际重算工作。 |
| S40header | `content_hash.cpp`、`feature_catalog.cpp`、`path_conversion.cpp` | 收窄字符串、特性目录和路径转换的私有包含。 |
| S40header | `cps_command.cpp`、`cps_component.cpp`、`cps_pkgconfig_export.cpp`、`cps_relocatable_install_paths.cpp` | 拆分 CPS 值类型，将安装实现归回命令单元，直接声明标准库依赖。 |
| S40header | `doc_standard.cpp`、`editor_capabilities.cpp`、`editor_tsp_client.cpp` | 内收文档表，移除编辑器总头依赖，显式包含流接口。 |
| S40header | `msvc_compile_context_for_editor.cpp`、`msvc_config_material_roles.cpp`、`msvc_link_argument_roles.cpp` | 直接引入文件系统与工具头。 |
| S40strict | `commands.cpp`、`main.cpp` | 接入独立的 Strict 构建分派。两条路径在 S40blood 已变动，所以相对 W 仍为 22 项。 |

首次 Strict **计划**中有 5 个位置相对清单顺序移动。为满足 `cx.model.capnp.bound_stream` 对 `cx.model.capnp.stream` 的再导出依赖，前者从索引 108 移至 112（从零计数），中间 4 个提供者各前移一位。详见报告的 `scheduledOrderChanges`。这只说明发现与排程，未授权复用旧 BMI。

实际维护种子混用了普通 S40 对象和新编的驱动单元。独立尝试目录中首个 `--strict` 生产动作 `tu/cx-analyzer/support/cx/analyzer/context.cpp` 被拒绝，报告 64 项诊断。首项为 SDK 的 `cx/cerrno.hpp` 第 299 行第 1 列 `CXN0001`。另 957 项未执行，复用和链接均为零。G0 只核对清单。这里没有 Strict X1、代际通过或自用成功的证据。

## 复核

在保有以上四个提交完整历史的 CX 仓库根目录使用 Python 3.11 或更新版本及 Git。以下操作不会启动编译器。

```sh
python3 -B tools/s40strict_inventory.py verify
python3 -B tests/s40strict_inventory_test.py
python3 -B tools/s40strict_inventory.py verify --check-current
```

默认复核校验公共投影的固定摘要，沿 Git 血缘提取文件，逐项比较发布清单、源码、显式模块声明和变更理由，再重建报告。末条命令还要求当前提交在冻结版本之后，受查生产树没有新增差异，工作区中的 2,031 个文件与实测摘要相同。后续生产修改触发重新审查，不能把旧冻结结果延用到新文件。

保有原始 Linux 物理路径的维护者还可重新提取公开投影。`W` 与 `STRICT` 指向两次各自的 `observation.json`，`OUT` 是独立证据目录。

```sh
python3 -B tools/s40strict_inventory.py capture --ordinary "$W" --strict "$STRICT" > "$OUT/inputs.json"
cmp "$OUT/inputs.json" docs/drafts/s40strict-cx-g0-inputs.json
python3 -B tools/s40strict_inventory.py report --inputs "$OUT/inputs.json" > "$OUT/report.json"
cmp "$OUT/report.json" docs/drafts/s40strict-cx-g0.json
```

采集只读取已交付 W 观察、原始依赖和模块证明，以及已复验 Strict 尝试和相应工作区文件。W 观察摘要与[联合验收单](../milestones/stage-40-native-joint-receipt.md)一致。每个动作的 `receiptRowSha256` 绑定原始动作行，`inputIds` 用从零计数的索引指向 `inputs`。本工具不再执行整套产品验收。Strict 生产命令及证据范围见[生产尝试说明](s40strict-cx-production-attempt.md)。
