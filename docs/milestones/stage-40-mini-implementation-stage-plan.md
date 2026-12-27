# S40 mini-implementation-stage-plan · 16 个可证实的内部交付单元

**当前唯一外层阶段：S40；** S01–S39 已发布，S41+ 冻结。[mini-roadmap](stage-40-mini-roadmap.md) 给出 G0–G6 硬门槛；本文件指定唯一功能所有权、依赖、验证和提速规则。M01–M16 仅为 S40 的内部工作 ID，不是新增正式 releases/milestones，不抢占未来阶段，不改变 64 主计划。

状态截点：2026-12-26 13:24 UTC。双仓 checkpoint 13 真实 partial PR 已推送；S40 原始 CXC 已推进到 <limits>，CX 到 <array>；limits 直接8/8、array 纠正真实单成员 storage 后直接10/10，下一联合候选实际3 CXX+link12.429646993秒、selected SDK 上游真实 installed15 headers pass，本机 gate/原始 source 尚待执行。实际 LP64 refcount kernel4/4、private strong owner6/6；thread runtime 源码实际 compile 成功为5,568B对象，尚无实际链接/多线程运行，公开 shared_ptr 不宣称已支持。以下没有对尚未完整通过的 mini-stage 勾选，也不报告虚假完成比例。

## 1. 16 个 mini-stage 依赖与完成合同

| ID / G | 独占实施边界（不重叠） | 直接必需前置 | 必须实际通过的交付关口 | 当前状态 |
| --- | --- | --- | --- | --- |
| M01 / G0 | 真实 source/action identity 与证据账本：Make/manifest、target/profile、来源、产物路径、诊断状态和代际身份，收录已有事实。不新增另一个构建器。主责 L6，L4 facts。 | S40 入口 | 已有 authoritative 709/18包938清单和实际 first failure；补可消费 ledger、真实 action/status reconciliation，明确 required/optional/未尝试、不伪造 accepted。对应数据 schema/测试/文档/实际运行。 | 证据已有，账本补齐；未勾 |
| M02 / G1 | 真实 Native 基础 runtime 与 selected SDK provider：C 基础 ABI、errno/TLS/descriptor/stdio/cstdlib、启动/异常 ABI 的必需层、组件/ELF archive 校验。仅底层 provider 与选择。L2 主责、L1 证明。 | M01 的目标及范围 | 干净当前同候选 SDK install/inspect、实际 provider 对象/select/用户内部 link/run、各负例 fail-closed、default 不加载无关组件；底层 ABI/资源/Strict 适用规则实际通过。 | 许多 scoped 真过，完整必要闭包仍开 |
| M03 / G1 | 基础 standard headers、值/类型和显式数组：limits/array/traits/utility/list/algorithm/iosfwd、必要数值及 tuple/variant/optional/span 的基础值语义（以真实 source 所需为准）。不拥有动态内存/容器。L1/4 明确分文件，L2 package。 | M02 中各实际 provider（纯头不等待全部 M02） | 每个头 genuine owned material，当前 compiler 实际 direct+selected installed gate、实际类型/值/ABI/生命周期、真实 unsupported/Strict 正反；实际原始 CXC/CX 头/语义继续推进。 | **当前第一优先：limits/array local installed 和入口** |
| M04 / G1 | 实际动态 owner 与基础连续容器：allocation/typed failure、allocator/traits、unique raw guard、真实 string/vector/迭代边界、移动/复制/扩容/异常回滚。共享所有权归 M05。L3 主责；L4 memory ABI 配合、L1 actual proof。 | M02 alloc/EH/ABI；M03 所需元类型 | 实际 char、string、vector 等真实生产调用（非 toy），实际分配/释放/构造/析构匹配、异常失败保留旧 owner，真实 IR/物理 lifetime 边界；选定 SDK 及原始 source 实际，unknown 精准拒绝。 | 有有限 installed 真过，扩到实际生产未闭包 |
| M05 / G1 | 真实 concurrency/TLS 与 shared ownership：现有 atomic/cxcrt_launch/join、线程创建/退出、TLS/control、强引用计数、真实 derived→base/make_shared、最后 owner 和同步、必要 mutex/condition/thread 语义。只拥有并发与共享，别用 M04 unique 代替。L3 owner、L2 thread runtime、L1 Strict。 | M02 必需 TLS/系统/EH，M04 allocation/typed object (不等 M04 完全结束) | LP64 atomic real physical + actual concurrent distinct owners；真实 native worker 创建、join、TLS、安全获取和 last-owner，单一/并发实际 target、failure rollback；当前 private strong gate 不代表 public std::shared_ptr，真实并发通过后才发布选定 API。 | **当前并行第二优先：真实线程源码 compile 已过，链接/并发待过** |
| M06 / G1 | 实际关联和其他生产容器：map/set/unordered、deque/queue/forward_list 及其实际 iterator/compare/hash/allocator、range 算法；需要的组合值成员在 M03 定义，复用 M04/M05，不另造 fake facade。L3 container，L4 实际调用/接口。 | M03/M04 适用值/owner，M05 若实际使用 shared/thread | 从真实 CXC/CX 生产用法抽出 shared implementation 与真实 affected source；实际空/边界/重复/查找/重排/复杂性计数、异常和所有权、迭代 Strict 及实际消费。仅 actual selected types/operations。 | 未解锁 scope 不先跑测；静态引用频率仅辅助优先级 |
| M07 / G1 | 真实高层 I/O、文本/格式和系统消费：string_view/charconv、流体/streambuf/istream/ostream 或干净等价真实 Native API、fs/path/time/regex、必要 external C ABI 的当前生产集成。只高层生产消费，M02 拥有 raw providers。L2/L3，L4 原始入口。 | M02/03/04 适用，M06 若具体 API 依赖容器 | 实际生产 serializer/parser/driver/FS/stream 等正反，真实资源/错误路径/输出、zero-copy 若真实、Strict bounds/escape；不以 iosfwd 声明或强制 JSON_NO_IO 伪装完整 vendor。 | 已真过部分普通 Native 输出/平台/进程，真正 stream 等仍在 |
| M08 / G2 | 实际生产 C++ 语言语义余闭包：根 manifest 所需 C++29 proposals、reflection/contracts、template/constexpr/pattern/转换/对象/异常/跨 ABI 的实际生产表达式，采用真实 compiler 或等价干净产品源。L1 主责、L4 source。 | G1 对应类型/SDK 基础；任何现时编译器阻断在所属 M02–07 就地修复 | 每一真实 compiler gap 有原始源+精确 diagnostic、相同真实生产 helper 或原始 TU 受影响实际编译运行、typed/LowIR/ABI 正反，feature matrix 有证据；不改低 required 目标或删除有效功能。 | 仅当前依赖必需 gap 即时，完整待解锁 |
| M09 / G2 | 实际全源码跨过程 Strict 集成：真实 typed CFG/LowIR 生命周期/ownership、alias、heap、borrow、模块调用/summary、异常/TLS/atomic、numeric/physical proof，缓存不能绕过证据。各 M02–08 已有适用规则，本阶段只归剩余生产跨上下文和联合 coverage。L1/L4，L5 独立物理。 | M02–08 相关生产能力 | 真实接受/拒绝原始 TU/模块共享函数、effect/summary 来源、真实 object/ABI/MIR/ELF 对照、有界工作；全所需生产安全路径真实证实，unknown 不产可用产品；无普通→Strict 冒充。 | 许多窄规则已过，完整 coverage 未过 |
| M10 / G2 | CXC 完整必需 action DAG 准入与顺序：真实 Make/source-set 和 action mapping，module/provider support/importer/ordinary graph、可消费对象/依赖闭包及内部 link 计划。CX 源清单前置数据属 M01，完整 CX DAG 属 M13。L4/CXC graph、L6。 | G1、M08/M09 required closures | 实际 compiler canonical Native Strict plan 无 ordinary-module 固定入口拒绝；每条 required action 的源/语言/目标/profile、依赖顺序及接受边界可追踪；真实合法计划无 omission/错误假依赖；不增加无关 full dry-run。 | 初始 plan 拒绝仍是全图阻断 |
| M11 / G3 | CXC Native 第一代 N1：维护候选 C0 用自身原生 Strict compiler 对全部 required CXC TU 真正 emit+native internal link。L6 build；L1 编译阻断；L2 runtime。 | G2 | 必要列表每个源码 action accepted，有真实对象，完整内链并实际运行 N1；真实 compiler 产品 tests、精确错误/目标；N1 provenance 与 C0 seed 分开。修复可增量，但 N1 完整 gate 必须实际真实源构建，无 prebuilt copy。 | 冻结 |
| M12 / G4 | CXC Native 第二代 N2：N1 用自己的 Native Strict 重新编译全部 required CXC 源，生成 N2。独占第二代真实性与稳定性验证，不复制 M11 的实现。L6/L5。 | M11 | 真实 N1 actual invocations → 全部 required source objects → N2 内链，N2 实际产品必需 tests；代际身份、源码 action/work/resource、禁止外部前端/旧对象充当新代。无需额外手工 hash 或无关第三代。 | 冻结 |
| M13 / G5 | CX 完整实际 manifest/Native module+ordinary DAG：18包/938项（初始 ledger，更新须真实理由），根621，真实 C++29 feature contract、cx-model 多 public primary、provider/importer/ordinary group、context/ABI/dependencies，消费 N2。L4 graph/L3 project。 | M12、M08/M09 inherited proof | 用 actual CX canonical route/plan 和 N2 真实 module scan/body/target action，消除早期固定 ordinary 2–31 independent provider limitation，完整可执行正确拓扑；不伪用 BMI/小图、无无关扫描。 | 冻结 |
| M14 / G5 | CX Native X1 完整实际构建：使用 N2 Native Strict 真实编全部必需 CX manifest actions，真实内部 link/run；产品测试入口。L3 CX/L6。 | M13 | 真正完整 CX X1 可执行，加实际 project/SDK/包、CLI、必要产品单元/插桩测试，报告/输出准确。既有维护 CX 只可驱动调度而不是证明自身 Native 出产。 | 冻结 |
| M15 / G5 | 新 X1 真正自用与 affected incremental：实际本仓 build/test，真实 local module merge/每 TU 身份与失效、必要 link，变更/恢复/失败保持旧产物，actual work/latency。L3/6/L5。 | M14 | X1 驱动自己的完整真实项目图，cold 实际已有记录且 warm 无需重复，受影响 TU、模块公开/私有变化和实际对象/target provenance 恰当；失败安全、真实 cx test 与必要联动；若生成 X2，记录真实变化范围和来源，不把复用当完整再生。 | 冻结 |
| M16 / G6 | 联合收口与证据、当前阶段发布：两仓 source/tests/doc，真正 N1/N2 与 X1 自用、独立真实物理/行为，必要规范对照与 measured drafts。L6 组织、L1–5 各自证据。 | M01–M15 全部 required gate | 四条件缺一不可；父项及 joint gate 实际 pass，双仓 PR 与各自 source release/milestone；S40 完整实际证明后才关闭并解锁 S41。无 CI workflow、手工 hash、无关复查或未来发布。 | 冻结 |

## 2. 当前唯一开放 mini 波：G1 的真实 SDK/所有权依赖

- L1 CXC compiler/Strict：已是真实 limits8/8 等直接证明；针对实际 CXC/CX TU 的新语义拒绝及时补适用规则，真实 typed/LowIR/physical gate，协助 worker TLS/atomic 的实际观察。不得假定 ordinary 核可以安全提升为 Strict，也不提前改善 SIMD 等未来 scope。
- L2 CX Core/SDK/runtime：limits/array 真正选定 header closure 及 actual install，跟进真实线程 provider prerequisite；依赖不解时下一源码/测试/文档准备但不伪造运行。只拥有 SDK 组装/底层 provider，避免与 L3 owner 重复。
- L3 CX CLI/实际 owner：已验证私有 strong owner/atomic，当前 shared concurrency 对应真实 vendor make_shared<Concrete>→base adapter/typed destructor/last owner，真实 cxcrt_launch/join distinct workers；不得在 actual multi-thread gate 通过前公开假 std::shared_ptr。原始 CLI/容器路径必要时实际 adoption。
- L4 生产语义/诊断与图：真实 owning array 及原始 CX 下一头，真实 vendor/实际调用集合与现有 source group。区分 actual C++29 manifest 要求、实际编译障碍与未知。对当前 source frontier 开展独立实际 probe，不切后续 G2 的全图实现。
- L5 独立真实插桩：当前已冻结 device_counter 实际生产 helper 的24精确十进制边界，用真实 limits/array 新选定候选执行唯一实际 gate；之后独立 source family blocker 或 owner concurrence/control 必须有与主测区分的实际意义。没有缺项就不编重复小样。
- L6 bootstrap/platform：一位维护 candidate/SDK 构建所有者，已真实通过3 CXX+link且选定 install；立即并行 installed limits/array/counter（各自独立、同 candidate）与实际原始入口；实际 independent ownership provider 需要时测试，但尽量不让较慢的线程分支拖延已经解锁的 header lane；持续保存真实证据和增量配置缓存。同配置不双开同对象目录，不做无关重建。

## 3. 可马上执行的提速改造（仍在 G1）

1. **每轮不止一个首 TU**：沿真实 source sets / manifest 选最多六个独立代表生产族的未验证 TU，一轮只探必要首次真实阻断，已经同一缺失头/类型/ABI 的族直接复用 ledger 中准确 blocker。当前可抉择的 actual source 名称包括 CXC dev/cxc.cpp、dev/src/driver/native_sdk_discovery.cpp、dev/src/sema/native_strict_scope.cpp、dev/src/lower/expression_lowering.cpp、dev/src/native/object/native_strict_abi.cpp、dev/src/opt/optimizer.cpp 及 CX src/main.cpp/实际 cxrt source/cx-model public provider；必须先确认其属于实际 required list 并用真实候选选定命令，非强制全部执行。不是运行尚未成熟的全闭包，不把小样当实际全部 accepted。
2. **由阻断反向合并依赖**：每次 actual diagnostic 归唯一 header/provider/semantic/physical/graph 责任。不知道真实下一缺项时只做必要诊断；当两个原始生产族共同缺 std::map 或 string_view，优先共享实际 implementation，一次真实编译为多调用解锁。词法频率（mini-roadmap）只辅助选择，不把平台可选依赖都提前写入。
3. **候选快照后并行**：当前 limits/array 属于已经 direct 实测可用的 header 族，不等较慢的 thread/shared。待实际 installed 及 original source 结果后，当前同阶段下一个 blocker 可以立刻写源/测试/草稿。线程/共享另一路有可验证前置，依赖解锁才实测。只有 actual compiler producer source 变才重编；同一已生成 compiler 的安装 source-only 修复/observer-only 修复复用精确对象/原始证据，只执行缺失动作。
4. **真实 source-first 与证据复用**：先立 actual source 路径、unsupported diagnostic、target semantics requirement，避免发明 helper 后与实际产品永不相连。小 helper 必须被真实 production call site 采用或作为真实 SDK 依赖，明确 ordinary/Strict scope；恰当的单元/独立 physical test、真实 product consumer 处在同一 gate。
5. **持久恢复**：专用 wslc 本机与已验证维护环境资源按实际可用度使用；实际工具链配置缓存/对象、实际新编译器、精确源码补丁和 raw receipt 保存在 task-owned durable 路径。Cloud 回滚只恢复兼容配置及精确 source，不重新构建已通过的旧代，不清理用户旧 WSL 或不相关文件；任何释放空间仅核准过的任务重复产物。
6. **控制 CPU/GPU 成本**：实际工具链编译时间、TU 数、链接数及必要 pass work/peak memory 或资源计数；同候选的独立 test 分布执行但控制并发避免争抢内存。GPU 只在实际 required GPU 测试且获授权时；可选 CUDA/Windows/Wasm/SIMD 新能力属于未来阶段，不能挪来拖延当前 S40。

## 4. 证据账本建议的最小字段（可直接复用已有 JSON/trace）

每个实际 source action 具备 repo/source_path，当前实际 target/language/profile/mode，candidate_id（代际及具体受验证 artifact 身份，非手工哈希核验），action_kind(scan/compile/link/run/inspect)，requires/provides、artifact_identity、status（planned / blocked / not_attempted / accepted / rejected / failed）、actual_diagnostic+source location、Strict 核心 facts/物理 gate 状态、actual work/time、required/optional rationale、对应 source/test/draft 路径与 actual receipt reference。更新来源为生产 compiler/SDK/runner 的实际记录和实际诊断；不生造一条假 accepted。必要诊断码/边界分类可作为聚合键，但不能丢失实际原始 path/line/column。

每个 mini-stage 关联其实际 required actions 与 source、unit+instrument source、draft、actual 四个复选项。当前任何局部 direct gate pass 只更新该真实范围；同一项的 ordinary pass 加 Strict rejection 标记为 ordinary 已验、Strict 仍未支持（如果真实生产需要则是 blocker），不勾完整 Native Strict 项。计划文字不算实现。真实明确 unsupported 可作为负例 gate 的通过，而不是把真实 required positive 当成 checker 拒绝就已完成。

## 5. 真实代际、风险和停止条件

- C0 是维护开发种子（包括必要内部 GNU++23 维护工具），不得把宿主生成的 C0 冒充 Native N1 或在实际产品路径中 Hosted 兜底。N1、N2、CX X1 的真实源/输出/runner provenance 单独记录，不做手工 hash 或无关二进制比较。
- N1/N2 每一 required TU 最终必须有真实接受产物、完整内部 link、真实运行和必要产品测试；M01 ledger 明确实际源重组引入的必要 action 增删及其真实功能保留，不人为减少分母。X1 必须真实 CX project build/test dogfood 和安全 incremental，不将 toy、prebuilt 或其他 target 的 artifact 当本代。
- 两族主要风险：标准库的普通可运行语义与 Strict 的证明能力不完全等价；CX C++29 real manifest、模块 provider body identity 和全文生产图远比目前小图证据复杂。只有实际失败反向定位规则补齐，禁止白名单全部绕过。S40 真正完成可能需要比前序阶段更多工作；mini-stage 是识别和缩短真实 critical path，不承诺总时长或相同小时数。
- 发现真实 blocker 需用户配置/硬件/权限才可继续时，保存精确诊断，将独立真实工作继续推进，并只报告具体阻断和需要的动作；不得绕过自动安全检查。防止无限重复失败/配额浪费，容量不足只处理授权的任务重复缓存并保留当前证据。
- 发布：S40 完整四项 + N1/N2 + X1 实际自构建/增量和联合 gate 过，才在两仓 PR 记录真实清单、测试索引与 measured drafts，使用既有 release/milestone 管理。Mini-stage 只有 PR 进度，不单独发正式 release，也不创建 GH workflow；S41 发起以 S40 真正完成为唯一前置。

规范与工程研究依据见 [mini-roadmap](stage-40-mini-roadmap.md)；外层 [64 阶段合同](0.1.0-m2-native-strict-roadmap.md) 优先。

**执行动态 13:31 UTC：** 同一实际新 limits/array 候选在本机真实 selected runtime 安装通过；limits 安装后6项必要正例、array10/10、真实 production device_counter 24边界独立 gate4/4 全部首次实际通过。仅实际原始入口下一诊断仍待验证，不将已安装头当整个生产闭包已通过。

**13:32 UTC 真实原始入口更新：** CX 越过 array，实际 nlohmann/json.hpp:173:2 缺 forward_list；CXC 越过 limits，进入语义分析而不再停于首个缺头，实际 selected cx/native_vector.hpp:311:5..17 finite supported<T> static_assert 拒绝，须定位真实生产类型并实现适用的真实 ownership/container，不放宽 predicate 或冒充 generic vector。此证据说明 G1/M04/M06 必须按真实源码推进；CXC required709仍 attempted1/accepted0/708，CX 原始入口无 object。

## Modules-first 当前 S40 执行补充（2026-12-26）

第四正式准则详见 [Modules-first 专项准则与阶段验收计划](0.1.0-m2-modules-first-plan.md)。当前 G1 只解锁真实源码、选定 SDK 和 Strict 声明证明；已有头若是当前必需依赖保留明确边界，先剥离未使用的大型传递声明，不机械全仓改名。M02–M07 完成真实 selected provider、模板/值/生命周期与适用 proof；新增可验证的自有公开接口默认命名模块，边界必须记录真实原因和退出条件。M08/M09 仅完整原生 typed/LowIR/ABI/Strict 模块证据，M10/M13 真实 provider/importer/partition/TU DAG；M11/M12 必须真实全部 N1/N2 而非已有 BMI 或玩具；M14/M15 真实 CX X1 自用命名模块、实际 implementation/interface/config 变化产生正确 BMI/TU/objects/relink；M16 不省略四条件。已发布历史不回填虚假验收，M01–M16/G0–G6 编号和 S40 唯一当前、不提前 S41 均不变。真实 429 受共同头影响构建动作作为当前优化动机，不作为无关基线；实际后续用已发生的工作记录计量，不重复旧编译。

## S40A 历史 Modules-first 补修阶段（2026-12-26 新增）

[S40A 独立补修计划](stage-40a-modules-first-remediation.md) 为 S40 完整实际发布后、S40B 前的独立 Modules-first 正式补修阶段（原 64 编号 + S40A + S40B + S40C = 67 正式验收）。它独占 S01–S39 历史模块化遗留补修，不重开历史、不提前 S41、不扩大当前 S40 范围。**当前仍只执行 S40，本 mini-plan G0–G6 / M01–M16 不变；S40A/S40B/S40C 全部冻结，完成 S40 后才开启 S40A。** S40A 完成真源码、单元/插桩、草稿、实际 Native Strict module-first dogfood 四项及独立双仓 release/milestone 后才解锁 S40B；S40B 完成才解锁 S40C，S40C 完成才解锁 S41。

## S40B 历史 Strict-first 专项补修（2026-12-27 新增）

[S40B 独立阶段](stage-40b-strict-first-remediation.md) 位于 S40A 实际发布后、S41 前，硬依赖 S40、S40A 的真实完成。原 S01–S64 编号保持，追加 S40A/S40B/S40C 共 67 正式阶段。S40B 只解决历史 S01–S39 实际 Strict 语义/证明与真实测试遗留；不重开历史、不重复 S40 自举或 S40A 模块改造，不降低已支持真实要求。**当前 S40 G0–G6/M01–M16 不变且唯一；S40A/S40B/S40C 和 S41+ 冻结。** S40B 真四条件及双仓独立 release/milestone 完成后才解锁 S40C。

## 历史 Comptime-first 补修 S40C

[S40C](stage-40c-comptime-first-remediation.md) 冻结于 S40B 完整真实发布之后，S41 之前；专补历史 S01–S39 既有编译期合同，不重开历史、不提前 S54 或扩大 S40。本阶段原有 scope、当前六活动和验收不变。67 正式阶段。
