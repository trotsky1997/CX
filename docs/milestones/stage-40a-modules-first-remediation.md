# S40A · 历史阶段 Modules-first 清洁补修（独立正式阶段）

**状态：未启动、冻结。硬前置：S40strict 完整真实 Native Strict 自举与其两仓正式 release/milestone；S40A 实际通过并正式发布后才解锁 S40B。** 原 S01–S64 编号保持，增加 S40blood、S40header、S40strict、S40A、S40B、S40C，整体 70 个正式验收阶段（64 个原编号 + 三项专项 + 三项补修），不重新打开历史发布或伪造历史勾选。S40 当前仍唯一执行阶段，六个活动不得提前切至 S40A。

## 目标和独占边界

将历史 S01–S39 所有自有 C++ 产物/消费者按 Modules-first 重新审视并实际补齐其遗留模块化差距；S40 出产的真正 CXC N2/CX X1 是必要真实工具和验证入口。不是重写历史全部功能、不复刻已有 provider/importer、批编/增量/SDK/CPS 实现、不是提前执行 S40B+。只修复实际发现的历史模块接口、依赖、公开消费、类型/Strict 证明、安装和真实自用缺口。允许清洁破坏性更新，不建旧接口兼容层、无 Hosted 或外部前端 fallback。

1. 对 S01–S39 实际源码/manifest/已发布 scope 建立可追踪模块化补修清单（所属原阶段、当前 source/action ID、实际可用 module/头边界、缺口、唯一 owner、必要验收）；只列真实缺口，不使用历史计数当新通过。
2. 自有公共 C++ API/SDK 以命名模块为默认消费路径。整理稳定 interface、必要 partition 与 implementation；去除重复 facade、重复定义、无关传递 include 和宏污染；自有适合独立的内部组件按真实依赖/高扇出组织。C ABI、系统 SDK、第三方或确实需文本边界必须明确登记原因、归属和安全约束，禁止以边界名义隐藏自有公共 API 或假 module。CXC 真标准库模块能力严格按已实证 scope 命名，不能以局部 `std` 假冒完整标准库。
3. 在 S17–S26 的已有真实设施上补缺：命名模块 identity、exports/reachability、语义 BMI/对象、真实 provider/importer/partition、图扫描/顺序、匹配 target/ABI/feature/Strict context、模块合并与 TU 级精确失效。无重复构建器或缓存格式另起炉灶；不以不兼容 BMI/文本拼接替代 Native。
4. 补足历史跨模块所有权、借用/生命周期、ABI、类型/调用/诊断及事实摘要的 Strict 缺口。真实源→typed/LowIR/CFG→物理对象/机器码证明，unknown/过期/错配拒绝并保持上次有效产物。不能以模块导入自动推出安全。
5. 原 S27–S39 SDK/CPS、Core、系统、数据、日志测试、Cpp2 等各既有公共消费者实际 import 自有模块；干净安装目标配置的真实 BMI/源码及 ABI/resource，独立消费者离线编/链/运行；文本外部边界可验证，不宣称任意平台/语言全支持。实际历史模块清单必须消项，不得仅测一个玩具。
6. S40A 结尾用补修后 CX/CXC 自身真实 module-first dogfooding，实际原项目/测试、真实受影响 TU 和跨模块行为，必要 SDK/工具模块真实消费；记录当前实际工作量、错误和未支持外部边界。若新补修改变语义，须记录新测试及接口变更，不重发旧 release 来掩盖差异。

## 内部六个依赖有序 mini-gates（仅在 S40A 解锁后）

| ID | 独占范围 | 直接依赖 | 实际通过合同 |
| --- | --- | --- | --- |
| A1 | 两仓 S01–S39 历史模块遗留清单/owner 边界 | S40strict 完整通过 | 真实 manifest/source/action 对照、依赖和 header 边界，现存真实支持与缺口区分；无伪通过。 |
| A2 | CXC module 语义/BMI/ABI 与 Strict proof 真实缺口 | A1 | 真实 module provider/importer、exports/可达、named/partition/ordinary，跨模块安全正反，实际 compile/internal link/target；非匹配拒绝。 |
| A3 | CX build/DAG/合并与增量失效遗留 | A1,A2 的相关可用契约 | 真实扫描图、分区和对象身份、BMI 复用、接口/实现及配置变更传播、失败保持产物；不重复 S25/S26 已实证合同。 |
| A4 | SDK/CPS 安装、历史 Core 与系统公共模块消费补修 | A1,A2,A3 必需前置 | 实际选定 target 安装、独立离线 import/构建/链接/运行；真实 API/所有权与可追踪外部边界。 |
| A5 | 剩余历史 Model/日志/测试/Cpp2 及自有高扇出模块消费 | A2–A4 相关依赖 | 真实原项目和 module-first 用户，不修改真实功能要求；实际受影响语义与安全、构建工作测量。 |
| A6 | 双仓合入、实际自用模块、联合发布 | A1–A5 全部必需 | 四项通过及完整历史遗留清单消项；真实原生 dogfood/CI（本地、不使用 GH workflow），独立 source release/milestone，才解锁 S40B。 |

六路活动仍只执行当前已解锁阶段；进入 S40A 后再按当前 gate 唯一源码分工：CXC 语言/Strict、SDK/Core、CX CLI/DAG、历史公共 API 与工具消费、独立物理/语义验证、联合构建/发布。依赖未解锁只写当前范围的实现、测试、草稿，不提前跑后续 gate。源码与实际证据物理保存，释放真实依赖后集中必要编测；不增加无关验证、手工哈希、交叉审查或基线。

## 必须实际证明的 Modules-first 收口矩阵

- 真实 public module/implementation/partition、至少两个不同 importer、实际普通单元及合法外部边界；CXC 真 BMI/typed graph 与对象，CX 真 DAG/缓存与内部链接；实际程序和功能测试，非 header-only façade。
- 实际冷路径，未改输入 warm 0 编译；仅 implementation 且公开语义/ABI/可见优化内容/Strict 摘要不变时不重编无关 importer；实际公开接口/模板/config/Strict facts 变化准确传播。记录真实 BMI/TU/object/link、动作 count/parallel span/wall/resource。只测真实当前交付，不设无关性能基线、不许牺牲 Strict 换速度。
- 缺省 import、非导出、宏隔离、重复/循环/缺失 provider、错 ABI/target/config、失效摘要、ownership/生命周期安全负例，拒绝不发布坏产物；恢复仍有正确可用原输出。
- 真实独立安装消费及 self-use；历史每一条实际补修必须功能源码、单元+真实插桩测试源码、文档草稿和真实 Native Strict dogfood 编译执行同时完成才勾。没有全量重验已通过且未受影响历史功能的要求，必要受影响回归不能省略。

## 发布关口

当前 S40 仍开，S40A 暂不创建活动或开始实现，不创建未来发布资产。S40strict 实际全自举完成后，两仓 S40A 各开独立 milestone/PR；S40A 所需功能真实通过后，各发布一次 `stage-0.1.0-m2-s40a` source release 并关闭 milestone。S40B 不得在 S40A 正式通过前启动；S41 不得在 S40C 正式通过前启动。其余 S41–S64 功能及 SIMD 专项所有权保持原样。

参考：[Modules-first 通用原则](0.1.0-m2-modules-first-plan.md)、[70 阶段主路线](0.1.0-m2-native-strict-roadmap.md)、[S40 mini-roadmap](stage-40-mini-roadmap.md)。

## 历史 Comptime-first 补修 S40C

[S40C](stage-40c-comptime-first-remediation.md) 冻结于 S40B 完整真实发布之后，S41 之前；专补历史 S01–S39 既有编译期合同，不重开历史、不提前 S54 或扩大 S40。本阶段原有 scope、当前六活动和验收不变。70 正式阶段。
