# CX Strict 工程级交付路线

严格模式的深入调研和 CXC 实现设计见独立 CXC 仓 docs/strict-development-roadmap.zh.md，关联 CX roadmap 06/14/15/18/19/21/33；CX 负责工程级安全模式、依赖闭包、真实编译器事实、Core API、诊断、CI 和正确缓存失效。

- 保持 ISO C++ 兼容及可解释 profile：[WG21 P1179](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2019/p1179r1.pdf)、[Profiles P3589R3](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2026/p3589r3.pdf)、[Safe C++ P3390](https://safecpp.org/P3390R0.html) 是设计参考，不是把提案认定为正式标准或把现有 Strict 当完整内存安全。保留 legacy/strict/verified/native/portable、明确 unsafe 类别及依赖合同。
- 06A/33A 真实 typed CFG/effect、canonical storage epoch、may/must alias 与 NLL；06B/07A 异常/析构、运行前置检查、异步与跨边界未知。接口就绪才联合测，不从源字符串/警告猜语义。
- 06B/01A/04B：普通 build/run/check/test/CI 对真实退出状态和完整报告、有效 mode、已支持规则、依赖与 unsafe 授权预算执行明确 gate；区分静态证明、runtime check、未证明授权、unknown/rejected。Verified 不把缺能力/超预算/未知当证明；当前只是已有规则集。既有安全政策由用户配置，不新增交叉审查流程。
- 18A/18B：safe owner/view/checked API、资源 RAII/typestate、任务 ownership、明确 synchronization；测试标准/自有库真实 typed contracts，opaque FFI 保守处理。用户可逐步迁移现有 ISO C++ 工程。
- 15/19A/21B/33B：稳定 rule id、origin/invalidation/use、unknown 理由、合同来源和合法修复。CXLSP/CXLINT 消费 CXC 真实事实；返回借用、调用摘要、virtual、callback、跨模块、析构与协程是高价值场景；提示不等于已修复。
- 14A/14B：现有 Lean 证明对所给 typed effects 有条件保证。完善 storage/loan、join、异常、协议、任务/锁、局部优化保持；实际编译 effect 和模型对应、检查插入/消除分别验收。[Lean kernel](https://lean-lang.org/doc/reference/latest/)、[RustBelt](https://plv.mpi-sws.org/rustbelt/popl18/)、[CompCert](https://compcert.org/man/manual001.html) 为参考。
- 04B dogfood：分组件迁移 CX Core/FS/Async/IPC/API；显式必要 unsafe，正例、拒绝负例、受控 trap、异常/取消/线程、跨模块和 optimized 后端单元/证明分别验收；不执行已知含 UB 的负例。检查器成本采用单次 typed facts、局部摘要、有界求解；超预算为不完整/保守拒绝，不为提速跳过安全义务。

此为新增实施计划，尚未实现的条目不得勾选。不核验哈希、不建立无关基线、不交叉审查、不做无关测试，完成小项以实际实现及定向测试/相应证明为准。
