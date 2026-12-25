# Milestone 0.1.0-m1：64 路依赖驱动交付计划

目标：C++ 世界的 Bun/Cargo/uv。CX 与 CXC 在各自仓库、各自 milestone/0.1.0-m1 分支维护，依赖通过稳定、实际接口和产物衔接。本计划从功能分工恢复；实际完成以 roadmap 的明确测试通过记录为准，不把源就绪当完成，不假定同时起 64 个编译进程。

## 执行和验收

- 依赖未解锁前，先编写独立实现和正负、回归测试源码。依赖接口/产物实际就绪后编译和跑测。只有功能、对应测试源码和实际通过结果三者齐备才勾选；仅编译或源码均不算完成。父项还需要实际联合验收。记录入口、平台和结果；历史记录和当前恢复运行区分。
- 独立执行任务使用 GPT-6.2 Astra，按实际依赖解锁与可用执行槽分工。64 路活动不是 64 个同时运行命令。
- 最小完整实现；ast-grep 结构检索、Ponytail 精简、RTK 例行输出保留原始构建/测试日志、omp-lsp-codex 实际符号导航，omp-dap-codex 仅在必要调试时使用。
- 不做手动哈希核验、交叉审查、无关基线或提前优化；实际功能所需测试不能省略。GPU 仅在 CPU/设备测试批准备完毕后以经许可的 Colab 算力执行，及时释放。
- 积极使用 CX 构建和测试 CX 自身、CI、普通用户工程。真实工具链验收不是种子替代；平台或前置未就绪则继续独立源码工作。
- 性能目标面向任意用户 C++ 工程，见 [编译性能计划](../compile-performance-roadmap.zh.md)；Strict 见 [严格模式计划](../strict-development-roadmap.zh.md)。

## 64 个独立交付线

| 线 | 负责人功能面 | 真实依赖与交付 |
|---|---|---|
| 01A | Linux CLI、工程模型与依赖解析 | CX 独立工程与构建入口→01B 来源接入、28；07 SDK 消费。 |
| 01B | 统一注册表目录、采集与查询 | CX 目录/版本/覆蓋→01A 依赖选择；外部目录只读采集与本地测试独立。 |
| 02A | Windows 工程与系统平台桥接 | CX Windows 文件、进程、终端、路径及 JSON，接口给 02B/20。 |
| 02B | Windows 安装、运行时与发行消费 | CX 安装、运行/升级、目标环境验证；02A/07/20 就绪后实机。 |
| 03A | CXC 词法、语法、类型与模板 | CXC 语言前端实际语义→03B/06A/12A/33A；词法独立。 |
| 03B | CXC typed AST、Lowering 与语言库 | CXC typed IR/标准语义→07A/25A/27A；接受语法不等于正确 lowering。 |
| 04A | CX/CXC 新工具链自举与 dogfood | 03B/07A/01A/28A→新 CX，旧种子只作桥接；两仓独立提交。 |
| 04B | CI、组件装配与发行候选 | 04A 新工具、31A/31B 测试、28B 包安装→真实 CI、装配/升级；不提前发布。 |
| 05A | 用户与开发者文档 | CX 文档源、命令/配置说明，等待 01A/13B/04A 真正接口后验收。 |
| 05B | 项目主页与可执行使用示例 | CX 页面、教程源码及真实可复制 demo；05A/04B 产物，发布另授权。 |
| 06A | CXC Strict 规则、资源和生命周期 | 03A/B typed AST/CFG，规则和正反例；向 33A/25B。 |
| 06B | CXC Lean 语义模型与 Strict 证据 | 06A 已稳定的规则证明及边界证据；先功能，不提前基线。 |
| 07A | 原生 LowIR ABI、运行时与链接 | CXC 03B IR→实际 ABI/链接/运行，给 07B/10A/20A/22A；CX named native link graph。 |
| 07B | CX 自包含 SDK、目标工具链与用户消费 | CX SDK 打包和项目目标解析使用 07A 真实产物，联合 28B/04A。 |
| 08A | CUDA/cuDNN 用户工具链集成 | 07B SDK/25B 设备接口，CUDA 编译运行调用源码与测试。 |
| 08B | LFM2.5-350M DAPO 运行 | 26B 张量模型与 08A 真实设备路径，训练功能和测试；GPU 节约使用。 |
| 09A | xmake/CMake/Ninja 前端与工程 IR | 解析、变量/条件、source model 可独立编写；01A 公共工程契约。 |
| 09B | 迁移 lowering、输出与真实消费 | 09A IR→CX 工作区转换、迁移产物→07B/28A/04B 联合。 |
| 10A | CXC Wasm/WASI Lowering 与 ABI | 03B/07A IR、ABI、WASI runtime 与 linker 源码。 |
| 10B | CX Wasm 目标、SDK、运行与测试 | 10A 真实产物→07B 和 CX 项目 target/link/run/test。 |
| 11A | 组件依赖必要性与边界 | 依赖声明和功能边界，04/07/28 功能稳定后实际验收，不做无关校验。 |
| 11B | 二进制体积、最小 SDK 与交付 | 11A 稳定链接闭包后再做体积及交付；不作早优化和基线。 |
| 12A | CXC Cpp2 前端、类型及约束 | 03A 语义、06A Strict；Cpp2 parser、类型、语法正反例。 |
| 12B | Cpp2 lowering、互操作、源映射 | 12A+03B/07A→Lowering、原生 ABI、精确源映射→13A/15A/19A。 |
| 13A | CX 符号索引与声明身份 | 03A/12B/33A 真实符号位置→索引；01A 工程。 |
| 13B | CX API 文档、符号出处与可查询参考 | 13A 索引及本地文档→用户/Agent reference、05A/19A 实际调用。 |
| 14A | CXC IR/规则的 Lean 形式模型 | 03B/06B/07A 稳定 IR 语义后证明，不提前做基线。 |
| 14B | 优化变换证明及后端验证 | 14A 形式模型、25B transform→可验证等价性，功能后阶段。 |
| 15A | CX 诊断事实模型和结构化报告 | 03A/06A/12B 真实报告，18A Error；提供稳定 schema。 |
| 15B | 诊断建议、源映射及编辑器消费 | 15A + 13A 源定位→19A/21B/33B 消费；unknown 保留。 |
| 16A | CX Model 描述符与 JSON 编解码 | 18A 字节/错误/拥有→显式 model 与 JSON/schema。 |
| 16B | Cap’n Proto Schema、绑定、RPC/stream | 16A model+18B IO→Capnp codecs/生成/runtime；29B/32B 消费。 |
| 18A | CX Core Result、拥有、文本与集合 | 底层错误/生命周期/文本/数字；真实 native 测试给 16A/18B/31A。 |
| 18B | CX Core FS、Async、Net、HTTP 资源 | 18A 基础契约→I/O、进程、异步、网络与 HTTP；29A/23A/32A。 |
| 19A | CX LSP/TSP 语义协议与工程服务 | 13/15/21/24/33 真实语义；stdio 与消息独立。 |
| 19B | CX DAP、IPC/stdio 会话及客户端 | 22B 调试器、29A/B IPC、19A 共用会话→真实 DAP 与传输。 |
| 20A | MSVC 工具、CXC ABI 与依赖发现 | 03B/07A/02A，MSVC 工具链发现、编译/链接 target。 |
| 20B | CX MSVC 构建、诊断与 Windows 联合 | 20A+02B/15A 真实诊断、模块、PDB、安装与 Windows 验收。 |
| 21A | CXLINT 词法与本地规则 | 独立词法规则、配置、正反例；不等待 CXC 全语义。 |
| 21B | CXLINT typed facts、fix 和 CI 消费 | 33A/B/15A 事实 → 语义规则、fix/19A/24B/04B；实际联合 CLI。 |
| 22A | CXDBG 进程、断点、目标与栈 | 07A/20A/12B target ABI/source map；进程/断点真实执行。 |
| 22B | CXDBG 符号、变量、表达式与 DAP | 22A/13A/19B stack/符号、变量、表达式、DAP 消费。 |
| 23A | GPUI 核心布局、状态、平台输入 | 18A/B 资源，状态、输入、布局与平台 adapter，独立 native 单测。 |
| 23B | GPUI 编辑器、绘制、可访问与应用 | 23A+16A/29B，编辑/渲染/可访问真实窗口与应用。 |
| 24A | CXFMT 词法、保护区和基本规则 | 词法分段、保护区、样式的独立 CLI 单测。 |
| 24B | CXFMT 结构化格式、range、fix 与集成 | 24A+03A/12A 真实语法，范围、edit 与 19A/21B/04B 集成。 |
| 25A | CXC CPU/GPU 词法、语义与共享 IR | 03A/B/06A/07A 真实共享阶段，CPU 测试先行，设备接口源。 |
| 25B | CXC CUDA 设备调度、分析、机器码与链接 | 25A 共享 typed IR+07A ABI→nvcc、真实 GPU 调度/机器码/链接；小批测试。 |
| 26A | CX Tensor CPU、dtype、算子与图 | 18A/16A 内存模型，CPU 算子、图、梯度、独立 native 单测。 |
| 26B | CX Tensor 模型、训练及 CUDA 后端 | 26A+25B/08A，GPU 算子/模型/训练消费；08B DAPO。 |
| 27A | CXC LowIR 解释器与标准库调用 | 03B/07A typed IR、有界 Memory、真实标准调用；独立定向测试。 |
| 27B | CXC REPL、脚本、CX CLI 和 SDK 集成 | 27A/07B/18B，REPL 独立、脚本与正常 CX CLI/SDK 消费。 |
| 28A | CX CPS 模型、组件与依赖选择 | 01A/16A 工程图和模型，CPS 格式解析与组件依赖。 |
| 28B | CX CPS 安装布局、BMI/ABI 与真实消费 | 28A+07A/B→文件/资源/BMI/运行时、离线安装与实际用户消费。 |
| 29A | CX IPC 共享内存、同步与传输 | 18B FS/Async，资源所有权/退出、平台通道与 frame 基础。 |
| 29B | CX IPC 帧、请求、Capnp RPC 和消费 | 29A+16B、30B可选，消息 RPC 服务与客户端，19B/23B/32B。 |
| 30A | CX Logging 核心、字段、sink/filter | 18A 错误模型、独立 sink/filter/格式与测试。 |
| 30B | Logging 异步生命周期、报告与应用接线 | 30A+18B 取消/异步→轮换、报告、真实 29B/31B/32B/04B 使用。 |
| 31A | CX Test Registry、Runner、fixture 与断言 | 18A/B 可复用测试 API、参数化/属性/隔离与独立 runner。 |
| 31B | CX Test 报告、并行、CLI 和自身 CI | 31A+16A/30A 报告/并行和创建真实测试入口→04B 自身 CI。 |
| 32A | CX API 服务运行时与网络请求 | 18B HTTP/Async、29A/30A 可选；服务生命周期和请求。 |
| 32B | CX API 类型化模型、OpenAPI 与客户端 | 32A+16A/B/29B/31B 类型、OpenAPI、客户端及实际应用。 |
| 33A | CXC 真实 typed facts/CFG 生产端 | 03A/B/06A/12B 真实类型、CFG、调用、源映射；不生成未知结论。 |
| 33B | CX CxAanalyzer 语义消费、查询与集成 | 33A+01A/13A/15A 引擎消费→21B/19A/04B 实际联合。 |

## 关键顺序

03A → 03B → 07A → 07B + 01A/28A → 28B/04A → 04B。18A → 18B/16A/30A/31A → 16B/29A/29B/30B/31B/32。03A/B → 33A → 33B/21B → 19A；12A/B + 13A/15A/24B。07A/20A → 22A → 22B → 19B。25A → 25B → 26B+08A → 08B。21A、24A、独立 REPL、23A、05A、09A 可提前实现并写测试。按实际接口解锁，不等待整个父模块完成。


## 03:55 四项门槛 / Four-part gate

Each independent activity owns its module documentation draft as assigned in [draft ownership](../drafts/README.md). Prepare implementation, corresponding tests and documented draft before compilation; unresolved prerequisite means write all three first, compile and test once prerequisites are real. Check only after actual implementation, corresponding test source, actual passing execution and draft completion. Mark unverified scope explicitly. 05A/05B organize and integrate without replacing the module owner. No publication or deployment.


04:09 user-approved scope exception: DAPO-only workstream 08B is closed by acceptance waiver; do not schedule DAPO training/GPU or cross-platform training runs. [Draft](../drafts/08B.md) records no claim of passed training. Keep general CUDA/cuDNN, compiler GPU, Tensor functions and other workstreams under the four-part gate.

### 12:39 SGT delivery gate: unit and instrumentation tests

All 64 A/B work streams must prepare implementation, unit-test source, applicable instrumentation-test source, and their own draft before compiling/running that scope. Instrumentation is focused on real execution: instrument an actual operation boundary with a test-local probe, counter, trace/event sink, callback, timing/coverage hook, controlled fault-injection seam, or use an existing production instrumentation interface. Assert observed behavior against the expected contract (for example compile/link action count and dependency invalidation, diagnostic disposition, allocation/ownership lifecycle, callback ordering, wire/IPC frames, optimizer update/rollback and device launch/synchronization). A passing output-only unit test is not automatically an instrumentation pass. Where a separate probe is inapplicable, record why and what real runtime observation establishes the relevant contract; do not fabricate a signal or build an unrelated baseline.

Record unit and instrumentation test sources, the actual commands and results separately, and update the module draft with the verified scope. Source-ready, compile-only, skipped, unavailable-platform and failed results remain pending; a previous unit-pass row is evidence only for its tested scope, not implicit coverage of newly required instrumentation. Prioritize missing applicable instrumentation for previously accepted scopes without losing their historical test evidence. Parent closure requires the actual dependent and integrated tests. Do not weaken Strict, introduce hash verification, perform cross-review, create unrelated baselines, or prematurely optimize. Use real CX self-dogfooding/CI and only necessary authorized Colab GPU runs; direct DAPO waiver remains confined to DAPO.

### 12:50 SGT primary-source research
All 64 activities actively consult relevant public internet primary sources (language standards drafts, official protocol and tool documentation, upstream implementations and tests) before resolving an unfamiliar behavior or design decision. Record URL, concrete contract, and which implementation/test/draft it informs. Check version/feature differences; keep the scope driven by actual roadmap work and blockers. Research conclusions are not acceptance; no external publication, arbitrary benchmark baselines, or cross-review.


### 18:57 SGT CX-Index product delivery: existing 64 lanes

New 01.26–01.29 [website/DB/API design](../cx-index-product-design.zh.md) extends 01.19–01.23; no new lane count. 01B owns normalized DB, provider identity, provenance, snapshot publication and SQLite/offline parity. 01A owns CLI/resolution/lock compatibility and metadata-only safety. 32A owns genuine local HTTP service and read-only DB transactions; 32B owns typed API, OpenAPI and real HTTP/CLI contracts. 05B owns npm/crates.io-inspired pages and browser/accessibility tests; 05A owns bilingual UX/API/CLI docs and executable examples. 04B and 31A/B own CI and independent unit/instrumentation acceptance with the actual CX and local DB/API/browser. DB→API→page/CLI integration uses real dependencies; each lane may prepare implementation, test sources and draft before its dependencies link. P0 read-only, P1 snapshot/offline/resolution, P2 authenticated maintenance and publication only with later explicit permission. No design-only checkbox, no public deployment or external publishing.
