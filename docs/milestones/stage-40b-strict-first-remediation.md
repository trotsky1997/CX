# S40B · 历史阶段 Strict-first / Strict-safe-first 清洁补修（独立正式阶段）

**状态：未启动、冻结。硬前置：S40、S40blood、S40header 与 S40strict 真实完成并发布，S40A Modules-first 历史补修真实完成并独立发布。S40B 独立通过并正式发布后才解锁 S40C。** 保留 S01–S64 原编号，增加 S40blood、S40header、S40strict、S40A、S40B 与 S40C，共 70 个正式验收关口。历史 S01–S39 发布与原范围证据保持，不重开旧阶段、不伪造补勾。当前唯一活动仍 S40；不提前启动 S40A/S40B/S40C 或 S41+。

## 独占目标与安全合同

Strict-first 指继承并强化现有 **Strict-safe-first**：对真实声明已支持的历史生产能力，安全语义和可验证证明与功能源码同等先决；unknown、过期、错配、缺少必要 typed/IR/ABI/physical 证明不得产生可用 Native Strict 产物。性能不能绕过证明。普通/Hosted/维护种子不冒充 Strict 成功。允许破坏性更新，禁止旧路径/兼容层、外部前端、默认忽略诊断或宽泛白名单兜底。

S40B 只拥有在经过实际 S40 自举和 S40A 模块化补修后，**S01–S39 历史声明能力中经真实清单发现、仍缺的 Strict 语义/证明/负向/插桩/物理契约**；不重复 S40 当前全源码自举或 S40A 的 module-first 改造，不再实现已实际证明相同范围的安全规则。历史独立阶段原发布事实不变；新增证明以 S40B 自己的代码、测试与新 release 证实。未列为历史支持的标准/平台功能若不属当前真实产品必需，应如实拒绝，不将补修变成全标准实现或提前 CUDA/SIMD/未来 S41+。

1. 权威历史支持清单和 Strict 证明矩阵：实际 source/action identity、所属 S01–S39、已实际确认的范围/证据、未证明语义、现有负例/诊断、真实 owner 与所需依赖。普通 Native 证据不得直接计为 Strict；已证明且未受影响无需重复跑。差距按实际可达生产路径优先，而非静态词法统计或人为减诊断。
2. CXCfronted：实际声明/作用域/类型/模板/约束/常量/转换/重载/对象模型所需的真实安全语义与实体身份；初始化、生命周期、借用、所有权、别名/逃逸、边界、数值语义、异常等按实际类型与使用证明。纯声明存在不自动允许运行体，实际对象/调用才要求对应运行证明；不得通过删除有效功能使测试虚假通过。
3. Typed AST → LowIR/CFG → ABI/MIR/机器码/对象/内链：对所需源码到物理产物的实际身份、布局、调用/返回、控制流、内存操作、整数/浮点边界、重定位和跨单元事实进行闭合验证；实际参数/返回/异常/间接行为不得用未知签名或名称白名单假证。
4. Runtime/SDK/Core/系统：真实分配与释放、资源所有权、失败回滚、FFI/C ABI/SDK 边界、TLS/异常/并发同步/队列和系统 I/O（在历史已支持且实际需要范围），不能以普通各自通过冒充全程序安全。对不可信输入检查真实长度、溢出、活动对象和资源边界；区分合法失败、拒绝及未实现。
5. 跨 TU/模块及缓存：依托 S40A 已交付的模块接口、真实 BMI/DAG/安装。Strict 摘要绑定 CXC 真实类型/entity、target/ABI/features/profile 及实际 provider/consumer/ABI/物理 provenance；相关源、接口、模板可达体、语义和配置变化正确失效。禁止直接使用未验证、过期或普通编译摘要；不重复模块架构实现。
6. 消费：对历史 CLI/SDK/Core/系统、模型/结构化输入、日志测试、Cpp2 的真实公开/生产契约，验证安全表现、精确结构化诊断、受影响 Native Strict 用户与自用。只补必要正反及物理证据，不做无关历史全量测试、无目的性能优化、hash 手审或交叉审查。

## CXCOLA 独立核心模块（S40B 的必交项）

**CXCOLA = CXC Ownership & Lifetime Analysis。** 它是 CXC 内部自有命名语义分析模块（Modules-first），不是另一套 parser、外部分析器或零散 Strict 诊断的集合。CXCfronted 保留语法解析、名字绑定与类型/模板语义；CXCOLA 从真实 typed entity、对象/子对象身份、存储区域、作用域及 CFG 获取事实，统一分析所有权和生命周期。Strict 消费其精确的证明、诊断与未知状态；LowIR/CFG、优化器、ABI/机器码验证消费和核验同一身份绑定的证明；CX 仅负责真实构建、增量失效、跨模块摘要及诊断展示，不重新实现另一套分析器。

- **事实与模型（B2）**：定义 owned/borrowed/shared/observer/unknown 角色，真实 place/object/region identity，构造、初始化、销毁、move/copy、所有权转移及 borrow 的起止与可达性。遵循 C++ RAII、析构及真实 moved-from 合同，不能将所有 moved-from 使用一律定为错误，也不能把别名存在直接认作独占。按 CXC 真实受支持语义建立 typed facts。
- **分析引擎（B3）**：按 CFG 路径进行生命周期、loan/alias、escape 与资源状态数据流，处理控制流合流、循环不动点、异常/提前返回、部分初始化/析构、跨函数调用合同；生成可核验的证据、来源位置与失败/未知原因。证明覆盖 dangling reference/view、use-after-end-of-lifetime、所有权重复释放、无效移动/转移、临时对象生命周期、容器失效和必要资源未释放。将原历史分散的同义规则逐项迁入唯一语义权威，不复制检查或放宽已实际证明的范围。
- **边界合同（B4）**：真实 SDK/Core 的 allocator/resource handle、容器/view、借用返回、FFI/C ABI、异常回滚、TLS、并发/共享资源等历史支持范围提供明确效果合同；未知外部调用、未经验证的摘要、无法推出安全所有权或同步的路径 fail-closed。所有权不等同于 data-race proof；并发结论仅限真正有同步和实际插桩证据的范围。
- **消费与增量（B5）**：跨 TU/模块的 owner/borrow/escape/effect 摘要绑定真实签名、typed entity、target/ABI 和实参、provider、BMI/源码身份；调用依赖、接口或实现、配置变化按受影响函数/调用 SCC 及真实模块/单元 DAG 精确失效。Strict、优化器共享同一证明版本，未知或过期不准产生 Native Strict 产物；禁止把 CXCOLA 当作旁路 lint。性能以实际 CFG/函数数、状态/迭代、摘要复用/失效、工作量与构建时间计量；预算不足显式 unknown/refusal，不截断后当作成功。
- **验收（B6）**：必须以历史真实受支持代码及两仓 dogfood 贯通；所有权移动/借用/销毁、逃逸、临时量、容器失效、异常、跨函数/模块、错误/过期摘要等准备明确正负单元与真实插桩控制。物理对象/链接/执行与作用域/资源证据对应，精确原始源诊断，失败保留上次有效产物。交付功能源码、单元与插桩源码、文档草稿、实际 Native Strict dogfood 四条件缺一不可。只证明明确支持的范围，不声称解决任意 C++ 输入或所有并发安全问题。

依赖顺序为 B1 真实历史清单 → B2 CXCOLA 类型/对象事实 → B3 CXCOLA 数据流与摘要核心 → B4 真实 runtime/SDK/Core 效果 → B5 模块/优化/Strict/CX 消费 → B6 真实 dogfood/发行。与 S40 的当前自举必要修复和 S40A 的模块基础不重叠；模块化基础来自 S40A，CXCOLA 的所有权/生命周期证明架构归 S40B，当前仅记录设计，不提前启动任何 S40B 活动。

设计参考（仅研究，不作为外部运行时依赖或借用现有实现）：[WG21 P1179R1](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2019/p1179r1.pdf) 的 C++ 生命周期分析、[WG21 P3390R0](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2024/p3390r0.html) 的跨函数生命周期合同讨论、[Clang Lifetime Safety Analysis](https://clang.llvm.org/docs/LifetimeSafety.html) 的原点/借用分析。CXCOLA 必须由 CXC 自有 Native 实现和验证；不把其他编译器的警告当成 Strict 证明。


## 独立六个 mini-gates（仅 S40B 解锁后）

| ID | 独占范围 | 硬前置 | 真实验收 |
| --- | --- | --- | --- |
| B1 | 历史支持范围与真实证明缺口清单 | S40A 全部实际发布 | 真实源码/manifest/证据矩阵逐项可追踪，缺口按当下实际生产类型与边界分类；不伪造/重复历史通过。 |
| B2 | 前端类型、声明、模板/约束、常量与 CXCOLA typed 所有权/区域事实 | B1 | 真实 typed identity/constraint/初始化/数值/lifetime 正反，源诊断，unsupported/unknown 明确拒绝；真实生产调用及编译运行，不宽泛豁免。 |
| B3 | CXCOLA 独立分析核心、LowIR/CFG 跨过程 lifetime/ownership、ABI/MIR/机器码/物理证明 | B2 各相关可用前置 | 实际 IR/布局/调用/控制流与物理对象、链接/行为对应验证，精确错误输出保留上次有效产物，支持范围只按真实编译。 |
| B4 | 历史 runtime、SDK/Core、CXCOLA 资源/EH/TLS/并发/系统效果合同 | B2/B3 相关可用前置 | 真 allocation/free、rollback、thread/TLS/EH resource、安全输入/错误/引用/边界；物理插桩与实际目标正反。 |
| B5 | CXCOLA 摘要、Strict/优化器与 CX 构建实际消费；历史跨模块 Strict 合同 | B2–B4 相关前置，S40A | 原 CLI/SDK/Core/系统/Model/日志测试/Cpp2 必要真实 typed source 和 native user；跨模块摘要和 BMI 身份的实际合法消费、错误缓存/失效拒绝、正确增量，不能用绕过或预构建替换。 |
| B6 | CXCOLA 独立模块真实验收、两仓 dogfooding、消项与独立出版 | B1–B5 全部所需门 | 真实必要全产品自用/受影响 Native Strict 测试，通过功能源码+单元/插桩源码+文档草稿+实际编链跑四项，历史遗留清单与明确边界完全可追踪， paired release/milestone，才解锁 S40C。 |

六个独立活动仅在 S40B 成为当前阶段时展开；当前仍全部集中 S40。届时按 gate 依赖分配：CXC typed/Strict 前端；Core/SDK/runtime；CX 构建/摘要身份与真实消费者；IR/ABI/对象/诊断；独立实际物理/运行插桩；统一构建与 release。明确源码及测试所有权，依赖未就绪先完成当前范围源码/测试/草稿，待依赖通过再编测，共享实际候选一次编链，保留精确证据。禁止简单重复全部历史版本的测试或同时推后续阶段。

## 实际验收与退出标准

- 对每个 B1 实际差距，建设真实正向功能与精确负向样例；确定性范围/身份、引用、初始化、越界、use-after-lifetime、逃逸、失配、溢出、错误数值、未知/不匹配摘要、ABI/target/config 等只针对实际支持的形状进行拒绝验证；异常/回滚、必要资源与输出安全，实际运行和物理证据。
- 真实编译链不得静默转普通/Hosted；错误保持先前有效对象/BMI/target，无坏产物发布。使用真实 typed → LowIR/CFG → 物理证据和实际 CX 本地 dogfood，不声称形式证明所有 C++ 或所有输入，不用无关 toy 替代真实源。
- 记录每条安全证明的适用范围、来源、诊断、实际工作量和资源；无证明的范围明示，受影响功能必须完成支持合同或明确不具备，不能将原已承诺真实历史支持降格为 unsupported 以制造通过。真正错误或未证明必需路径是阻断。
- 每小项四条件：功能源码、安全/Strict/Native 实现及性能适用合同；对应单元+真实插桩测试源码；文档草稿；实际 Native Strict dogfood 编译测试通过。按各受影响真实工作计数，不建无关基线，不重复无关已验功能、不使用 GitHub Actions workflow、手工哈希、交叉审查。

## 独立发布

S40B 当前冻结；S40A 完整实际发布后才开两个 S40B milestones/PR，所有必需 B1–B6 通过时两仓各发布一次 source release `stage-0.1.0-m2-s40b` 并关闭 milestone。S41 必须等待 S40A、S40B、S40C 完整通过并正式发布。后续 S41–S64 任务及 SIMD 归属不变。

参考：[64+S40blood+S40header+S40strict+S40A+S40B+S40C 主路线](0.1.0-m2-native-strict-roadmap.md)、[S40A Modules-first 历史补修](stage-40a-modules-first-remediation.md)、[S40 当前自举计划](stage-40-native-self-bootstrap.md)。

## 前沿安全技术的唯一归属

[Native 前沿技术专项计划](0.1.0-m2-experimental-native-technology-plan.md)：CXCOLA 核心吸收 Clang lifetime / C bounds safety / GNU 静态分析的适用思路，在 S40B 历史真实语义范围内统一所有权、边界、资源、作用域、跨函数/模块事实。只使用 CXC 自有证明；不等同 warning、符号执行启发式或已弃用 MPX。并发只证明实际有同步合同和测试的范围。S49/S50 仅消费，S54/S60 的新增 VM、元编程、显式并行、事务功能不归 S40B。仍冻结。

## 历史 Comptime-first 补修 S40C

[S40C](stage-40c-comptime-first-remediation.md) 冻结于 S40B 完整真实发布之后，S41 之前；专补历史 S01–S39 既有编译期合同，不重开历史、不提前 S54 或扩大 S40。本阶段原有 scope、当前六活动和验收不变。70 正式阶段。
