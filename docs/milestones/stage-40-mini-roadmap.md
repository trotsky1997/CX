# S40 mini-roadmap · 双仓真实 普通 Native 自举

**2026-12-31 执行顺序**　[S40 双仓联合验收单](stage-40-native-joint-receipt.md) 已通过。交付后由 [S40blood](stage-40blood-incremental-verification.md) 验收增量检查、测试选择、服务与错误约束、借用诊断、并发验证和编译期生成。[S40header](stage-40header-header-scalability.md) 随后治理头文件增长，编译与分析分别以 10 倍提速为目标。再由 [S40strict](stage-40strict-native-self-bootstrap.md) 独立验收全生产图 Strict 证明、Strict 双代与 CX 自用。后续依次为 S40A、S40B、S40C、S41。

本文件保存 S40 的内部验收合同。当前生产清单为 CXC 719 项、CX 958 项。G0–G6 均已通过。以下早期调查和待办使用当时的清单，结果以[S40 双仓联合验收单](stage-40-native-joint-receipt.md)为准。

## 1. 为什么需要 mini-roadmap

S40 是实际生产编译器和工具链的 **依赖闭包、语言能力、安全证明、构建与代际来源的交点**。一个 SDK 头的普通 Native 示例成功，不等于该头的所有生产调用均可编译；普通物理机器码正确运行，不等于 Strict 能证明该程序；某个单元通过，不等于整个项目图能链接；用宿主编译得到的维护候选，也不等于 Native 自举。

**历史证据截点：2026-12-26 13:22 UTC。** 两仓 S40 draft PR（CX #44、CXC #42）已推送第十三批真实部分验收和未来 SIMD 规划。已观察的真实编译器维护增量常仅 6–14 个 CXX 及链接，最近一轮 6 CXX+link 14.365859475 秒；真实新的 selected process/memory SDK 同候选修正后安装通过。这是维护效率，不是完整自举代际。

| 维度 | 当下真实情况 | 不可混淆 |
| --- | --- | --- |
| CXC 完整生产源 | 现有权威 Make 记录 709 个必要 TU；最近完整入口原始 source probe 1 尝试/0 接受/708 尚未尝试，当前缺 <limits>（直接8/8；新联合 selected SDK 上游实际安装已通过，待同一实际本机 gate/原始源再试）。 | 709 是已观测当前必要闭包，不是整个目录所有文件。变更后重新从真实声明得到新清单；不删必需功能来缩小分母。 |
| CX 完整生产源 | 真实项目 plan 18 packages、938 declared source actions，根包621；原始 src/main.cpp 进入实际 vendored nlohmann，现到 <array>（真正直接10/10；同一新联合 selected SDK 上游实际安装已通过，待本机对应 gate/原始源再试）。 | 不能将局部 graph/单元 fixture 或根入口头文件通过当全图。 |
| 模块/编译图 | 原始 canonical admission 曾在编译前拒绝；已实测窄范围同一 Program、dependent providers、multi-source、multi-primary packages、严格 body/physical 证明。 | 真实 cx-model 的 8 PUBLIC primaries、根普通多 TU 和全生产依赖尚无完整安全准入。 |
| SDK/Strict | 真实已选 errno/system/stdio/cstdlib/headers/output/platform/functional/string/vector/list/iosfwd/process/memory finite unique 等局部；最近另有真实原子 count 4/4 和私有 strong owner 6/6。 | shared_ptr 尚未因真实并发 distinct owners 通过而公开；一般 STL/生命周期/指针、C++29、模块证明仍不可外推。 |
| 真实代际 | C0 是专用维护种子及修复候选，S40 产品 N1/N2/X1 全部未确认完成。 | 不用旧 release、hosted 前端、预制对象、复刻 toy 或复制二进制冒充任何代。 |

证据：当前真实运行记录及源码草稿、两仓 [CX PR #44](https://github.com/trotsky1997/CX/pull/44) / [CXC PR #42](https://github.com/trotsky1997/CXC/pull/42)，[S40 原验收计划](stage-40-native-self-bootstrap.md)。

## 2. 源码调研：依真实依赖与影响面优先

从该截点的实际 CX src/、packages/ 和 CXC dev/cxc.cpp、dev/src/ 做静态直接尖括号 include 统计，仅为**安排依赖族**，不是完整预处理结果、必需清单、性能基线或接受量。CX 174 种、2903 次；CXC 75 种、3047 次。条件分支、宿主/Windows/GPU、gtest/外部和未选源可能在统计内，故真正工作必须由实际目标的 P1689/depfile/原始诊断确认。

| 依赖族 | 实际直接引用例（CXC / CX） | 处理顺序与边界 |
| --- | --- | --- |
| 基础类型/小头 | cstdint 419/104，cstddef 202/91，limits 205/115，algorithm 293/374，utility 130/141，array 33/63 | 真实当前 limits/array 安装；元编程/迭代和常量语义逐项由实际生产需要，不能假宏或 include_next。 |
| 动态拥有型与文本 | vector 411/206，string 315/187，string_view 60/152，memory 25/19 | 已验证的有限 string/vector/unique 作为底座；共享 owner 必须实际并发、对象析构/异常/调整指针，完整使用需要后才加对应能力。 |
| 关联/组合容器 | map 59/119，set 28/184，unordered_map 33/8，optional 31/100，tuple 10/48，variant 3/10，deque 6/10（实际 CXC 表中位置以源 census 为准） | map/set/unordered、optional/variant/tuple 等使用共同 allocator/lifetime；只实现实际声明/使用范围，全图 Strict 证明移交 S40strict，不造同名空类型。 |
| I/O/平台/格式 | cstring 162/9，sstream20/58，fstream17/55，filesystem10/38，stdexcept33/67，chrono7/30 | 既有真实 libc/文件/进程/输出/exception 能力复用到实际 std 或明确 Native API；不能凭 iosfwd 声明冒充 streambuf/istream/ostream。 |
| 并发与外部 | CX atomic7、thread9、mutex9；CXC cuda_runtime.h73、gtest31；CX windows.h30、archive/sqlite 等 | 真实 LP64 原子与 thread source 是当前 shared ownership 的前置；仅处理实际 Linux x64 CPU 必需动作和必要产品测试，不启动 OS/GPU/GUI 后续阶段或随意把所有条件 include 纳入 closure。若指定根实际要求某外部 C ABI，仅在当前必要闭包内接好真实 provider/消费，其他明确不支持。 |

实际根合同：CXC dev/cxc.cpp → cxc_platform.h / cxc_interpret.h / native SDK 和 module discovery / gpu_compile stages metadata；真实源组在 dev/frontend_source_sets.mk，sema、lower、native、lowir、driver、opt、preprocess 等按实际 Make 选集。CX packages/cx/cx.toml 声明 cpp=29、reflection/contracts、P2688R7/P2841R7/P2996R13/P3097R3、modules=true、reproducible=true 和 workspace dependencies/link order。CX src/main.cpp 真实经过 CPS/model、SDK、build state、CLI、诊断和工具接口；不能因移植困难把实际 manifest 的规范随意调低。真实 required 语言特性须实现，或者清洁地将**真实产品**重构为等价 Native 代码并用其真实测试验收（不得删功能或偷偷更改 required contract）。

## 3. 七个 mini-roadmap 门槛（G0–G6）

- [x] **G0 生产边界与证据契约（M01）**：记录权威目标/必需 actions、真实选定输入、各代命名、当前 first blocker、来源/失败产物。已有 inventory/entry receipts 可复用，不重新建立无关基线。完成证据 ledger 的可执行校验，而非只画图。
- [x] **G1 真实依赖/语义生产闭包（M02–M07）**：已知 SDK 与实际平台/所有权/线程/容器/文本/IO/header 语义，以及其必须的实际编译器规则。局部实现四条件实时勾选，但只有完整真实所需闭包方可通过 G1；不要求实现全部未来 C++ 标准库。
- [x] **G2 完整 普通 Native 语义/项目图准入（M08、M10）**：真实 typed→LowIR→CFG→ABI/MIR/物理验证；真实全部必要 CXC 模块/普通 TU 依赖图和必要跨 TU 事实；CX 已知生产依赖作为当前闭包约束，最终完整 CX graph 归 G5；CXC 真实入口与图能提交合法 action，未知或非法仍明确拒绝。保留原产品功能，不得以缩小程序替代生产图。
- [x] **G3 第一代 N1（M11）**：用维护候选 C0 的**真正 普通 Native**路径，从实际完整 CXC 必需生产源码编出/内链新 CXC N1；实际运行与有针对的真实编译器产品测试通过。宿主构建 C0 永远不算 N1。
- [x] **G4 第二代 N2（M12）**：使用新 N1 的 普通 Native 真正再编全部必要 CXC 源及内链 N2；真实 provenance/action/test 对应实际运行，无 legacy/Hosted 编译外援或复制预制对象冒充代际。
- [x] **G5 CX 完整自构建/自用（M13–M15）**：真实 N2 使用完整 CX 原 manifest/DAG 普通 Native 编译/link/run CX X1；X1 自己能真实调度/构建/测试自己的真实项目，精确实际增量动作与必要重新链接、失败隔离，实际产品测试通过。若 X1 重建产生 X2，记录真实生成动作；不能把复用未变化对象当成全新完整代。
- [x] **G6 联合验收（M16）**：CXC N1/N2、CX X1/自用、全部必要项目测试（适用子集实际范围清楚）、独立真实物理证据；功能源码+单元/插桩源码+文档草稿+真实 dogfood 编译测试全部通过，才关闭 S40 双仓 milestone/发布对应 release，才解锁 S40blood。任何缺一项拒绝勾选。

G1 可并行复编所有必需单元以暴露真实阻塞。正式确认代际前必须通过 G2，后代仅接受已验证的上一代。各阶段单独记录来源与失败，普通结果不得填入 Strict 证明。

## 4. 提速关键：不再只按一个入口线性暴露依赖

每轮保持实际必需源的全局 ledger；用同一实际候选、同一已声明 SDK/target、明确 action identity。选择少量互不重复的真实生产族（最高优先级入口，frontend/sema、LowIR/lower、native/link、CX root/module provider、真实 runtime/owner）各取一个实际可达的代表 TU 来**发现不同当前阻断**，控制在六路总并发与资源预算内；若当前已知缺 header/feature 完全相同则跳过该族，复用准确的阻断，而不是重复失败几十次。需要确认新的实际诊断时只执行一次原始源码的必要命令，不运行整个缺失闭包。每轮按实际发现的 distinct blocker 合并同源依赖，明确哪个模块 owns 修复。

这不是用代表 TU 替代完整 G3/G5：最终仍以完整真实必需 actions 为分母。也不在当前阶段为了加速而做无关基线、交叉审查、手工哈希、全面旧测试重跑、提前 SIMD/Windows/GPU 或仿造 Hosted fallback。只在目标能力实际改变时跑受影响的已验 gate。保持一个 CXC 维护增量生产 build/SDK candidate 所有者，多个真实消费者并行；源/测试/文档齐后集中 build，使用同一候选，不为一次纯 SDK header/source/observer 修复重新编译不变 CXC。暂时缺依赖的源可先准备，不抢跑实际执行。

## 5. 研究参考与选用原则

- [LLVM bootstrap builds](https://llvm.org/docs/AdvancedBuilds.html) 与 [GCC native bootstrap](https://gcc.gnu.org/install/build.html)：把引导 compiler 和后续由新 compiler 生成的代际分开；采用真实代际构建与实际产品测试思想，不照搬外部编译链、额外对象哈希/无关全量比较。
- [WG21 P1689R5](https://open-std.org/JTC1/SC22/WG21/docs/papers/2022/p1689r5.html) / [Clang named modules](https://clang.llvm.org/docs/StandardCPlusPlusModules.html)：真实 source provides/requires 与依赖拓扑、模块 artifact provenance。仅借鉴其依赖合同；实际扫描器/编译器是 CXC，实际调度是 CX。
- [C++ object lifetime](https://eel.is/c%2B%2Bdraft/basic.life) / [shared ownership](https://eel.is/c%2B%2Bdraft/util.smartptr.shared) / [Itanium ABI](https://itanium-cxx-abi.github.io/cxx-abi/abi.html)：真实对象完成/销毁、shared ownership 线程语义、指针调整与 ABI/异常，不把普通原生运行等同于 Strict 证明。
- [LLVM IR reference](https://www.llvm.org/docs/LangRef.html)：参照其内存/值语义与未定义行为约束提醒 LowIR 证明必须和真实实际操作一致；不引入 LLVM/GCC 前端作 Native。
- [Ninja manual](https://ninja-build.org/manual.html) / [LLVM testing guide](https://www.llvm.org/docs/TestingGuide.html)：动作图、有效依赖变更和回归/单元/整程序测试分层；仅借鉴工程思想，CX 自身 dogfood 与一组真实有效候选是 S40 目标。

详细编号、唯一所有权、测试/插桩、逐项验收与六路安排见 [S40 mini-implementation-stage-plan](stage-40-mini-implementation-stage-plan.md)。未来 [SIMD 专项](0.1.0-m2-native-simd-plan.md) 已独立纳入 64 主阶段，不改变本路线。

**执行动态 13:31 UTC：** 同一实际新 limits/array 候选在本机真实 selected runtime 安装通过；limits 安装后6项必要正例、array10/10、真实 production device_counter 24边界独立 gate4/4 全部首次实际通过。仅实际原始入口下一诊断仍待验证，不将已安装头当整个生产闭包已通过。

**13:32 UTC 真实原始入口更新：** CX 越过 array，实际 nlohmann/json.hpp:173:2 缺 forward_list；CXC 越过 limits，进入语义分析而不再停于首个缺头，实际 selected cx/native_vector.hpp:311:5..17 finite supported<T> static_assert 拒绝，须定位真实生产类型并实现适用的真实 ownership/container，不放宽 predicate 或冒充 generic vector。此证据说明 G1/M04/M06 必须按真实源码推进；CXC required709仍 attempted1/accepted0/708，CX 原始入口无 object。

## Modules-first 当前 S40 执行补充（2026-12-26）

第四正式准则详见 [Modules-first 专项准则与阶段验收计划](0.1.0-m2-modules-first-plan.md)。当前 G1 只解锁真实源码、选定 SDK 和普通 Native 生产依赖；已有头若是当前必需依赖保留明确边界，先剥离未使用的大型传递声明，不机械全仓改名。M02–M07 完成真实 selected provider、模板/值/生命周期与适用 proof；新增可验证的自有公开接口默认命名模块，边界必须记录真实原因和退出条件。M08/M09 仅完整原生 typed/LowIR/ABI/Strict 模块证据，M10/M13 真实 provider/importer/partition/TU DAG；M11/M12 必须真实全部 N1/N2 而非已有 BMI 或玩具；M14/M15 真实 CX X1 自用命名模块、实际 implementation/interface/config 变化产生正确 BMI/TU/objects/relink；M16 不省略四条件。已发布历史不回填虚假验收，M01–M16（M09 归 S40strict）/G0–G6 编号和 S40 唯一当前、不提前 S41 均不变。真实 429 受共同头影响构建动作作为当前优化动机，不作为无关基线；实际后续用已发生的工作记录计量，不重复旧编译。

## S40A 历史 Modules-first 补修阶段（2026-12-26 新增）

[S40A 独立补修计划](stage-40a-modules-first-remediation.md) 为 S40strict 完整实际发布后、S40B 前的独立 Modules-first 正式补修阶段（原 64 编号 + S40blood + S40header + S40strict + S40A + S40B + S40C = 70 正式验收）。它独占 S01–S39 历史模块化遗留补修，不重开历史、不提前 S41、不扩大当前 S40 范围。**当前仍只执行 S40，本 mini-plan G0–G6 / M01–M16（M09 归 S40strict） 不变；S40A/S40B/S40C 全部冻结，完成 S40strict 后才开启 S40A。** S40A 完成真源码、单元/插桩、草稿、实际 Native Strict module-first dogfood 四项及独立双仓 release/milestone 后才解锁 S40B；S40B 完成才解锁 S40C，S40C 完成才解锁 S40strict。

## S40B 历史 Strict-first 专项补修（2026-12-27 新增）

[S40B 独立阶段](stage-40b-strict-first-remediation.md) 位于 S40A 实际发布后、S41 前，硬依赖 S40、S40blood、S40header、S40strict、S40A 的真实完成。原 S01–S64 编号保持，追加 S40blood/S40header/S40strict/S40A/S40B/S40C 共 70 正式阶段。S40B 只解决历史 S01–S39 实际 Strict 语义/证明与真实测试遗留；不重开历史、不重复 S40 自举或 S40A 模块改造，不降低已支持真实要求。**当前 S40 G0–G6/M01–M16（M09 归 S40strict） 不变且唯一；S40A/S40B/S40C 和 S41+ 冻结。** S40B 真四条件及双仓独立 release/milestone 完成后才解锁 S40C。

## 历史 Comptime-first 补修 S40C

[S40C](stage-40c-comptime-first-remediation.md) 冻结于 S40B 完整真实发布之后，S41 之前；专补历史 S01–S39 既有编译期合同，不重开历史、不提前 S54 或扩大 S40。本阶段原有 scope、当前六活动和验收不变。70 正式阶段。
