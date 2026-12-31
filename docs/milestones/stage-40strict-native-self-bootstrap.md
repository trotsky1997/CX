# S40strict · 双仓 Native Strict 自举

**进行中**　S40 普通 Native 的 G0–G6、[S40blood](stage-40blood-incremental-verification.md) 与 [S40header](stage-40header-header-scalability.md) 已分别完成双仓交付。S40strict 通过后才进入 S40A。原 S01–S64 编号不变，连同 S40blood、S40header、S40strict、S40A、S40B、S40C 共 70 个正式验收关口。

## 归属与证据

本阶段拥有原 S40 的全生产图 Strict 验收，复用 [S40 源码与验收清单](stage-40-mini-implementation-stage-plan.md) 的真实边界。既有安全功能、公开参数、拒绝行为和针对性回归在 S40 持续保留。S40B 单独负责历史 S01–S39 的安全语义补修和 CXCOLA。两个阶段分别验收。

每代分别记录阶段、生产者身份、输入、目标、SDK、动作参数、依赖、诊断、产物及实测工作量。只接受该代真实产物。复制普通产物、修改账本标签、失败后切回普通模式、复用缺少证明的缓存都必须拒绝。已验证的普通行为可以作为差分参照。不得将某次 Strict 拒绝记为成功的正向动作。

## 必须重跑的完整门槛

- [x] G0 固定已交付 S40 的[真实生产清单](../drafts/s40strict-cx-g0.md)，随实际源码和功能变动逐项解释差异，使用独立输出目录和阶段身份。
- [ ] G1 复核运行时、SDK、容器、I/O、线程、TLS、异常和分配路径上的 Strict 前置条件，保留原始生产调用和边界负测。
- [ ] G2 验证下表 M09 的全生产闭包。覆盖模块、普通 TU、导入导出、依赖失效及跨过程证明，未知事实须拒绝。
- [ ] G3 真实 C0 以 Native Strict 编译所有 CXC 必需生产单元，内部链接 N1 并执行产品测试。
- [ ] G4 真实 N1 以 Native Strict 重编全部 CXC 必需单元、内部链接 N2，并独立执行和验证。
- [ ] G5 真实 N2 以 Native Strict 构建完整 CX 清单与模块图，生成 X1。X1 自用构建、测试，验证 BMI、TU、对象及链接的精确失效、恢复和失败保全。
- [ ] G6 复核两仓功能源码、单元与插桩、文档及实际产品与物理证据。全部通过后独立完成双仓交付，再解锁 S40A。

| 内部项 | 唯一归属 | 前置 | 通过证据 | 状态 |
|---|---|---|---|---|
| M09 / G2 | 实际全源码跨过程 Strict 集成：真实 typed CFG/LowIR 生命周期/ownership、alias、heap、borrow、模块调用/summary、异常/TLS/atomic、numeric/physical proof，缓存不能绕过证据。各 M02–08 已有适用规则，本阶段只归剩余生产跨上下文和联合 coverage。L1/L4，L5 独立物理。 | M02–08 相关生产能力 | 真实接受/拒绝原始 TU/模块共享函数、effect/summary 来源、真实 object/ABI/MIR/ELF 对照、有界工作；全所需生产安全路径真实证实，unknown 不产可用产品；无普通→Strict 冒充。 | 许多窄规则已过，完整 coverage 未过 |

## 验收入口

沿用 [CXC 代际及 CX 项目门槛](stage-40-native-self-bootstrap.md) 的源清单和物理测试，显式选择 `--stage S40strict`。生产编译动作必须包含 `--strict`，同一动作的 policy、summary、diagnostic、dependency 和物理产物必须一致。两种阶段的回执不可互换。
