# CX 与 CXC 开发路线图

**用 CX 开发自己的 C++ 项目。** 用户取一个对应平台的精简发行包，就能创建、构建、测试和运行自己的程序。重建 CX、CXC 及其内建前端所需的维护工具另行提供。

保留既有编号和任务，按实际测试通过证据维护完成勾选；第 16 项追加原生 capnp，第 19 项采用 CXLSP/CXDAP 默认目标，追加第 21–24 项 CXLINT、CXDBG、GPUI 与 CXFMT；第 20 项继续推进 MSVC。第 18 项承接 [PR #2](https://github.com/trotsky1997/CX/pull/2) Core 提案，独立推进。新增任务随实际实现更新；列入计划不代表能力已经实现。每个既有勾选只覆盖该行写明的能力；历史平台结果不外推为完整标准支持、任意工程兼容或所有程序安全。

## M2 四十八阶段：严格唯一合同归属与依赖

当前只推进 **阶段 02 修订 r2**（重新验收安全、性能和真实 Strict）。阶段 01 已验收并发布；已发布 S02 v1 历史保留，不把旧普通验收当作新安全门通过。每个子合同仅归一个阶段，近似等量划分并依赖实际能力逐阶段解锁；历史已获证据保留，不外推到后期完整交付。

**Native-first 验收依赖（S02-r2）**：CXC 原生前端 **CXCfronted** 独立从合法源、结构 AST、原生对象到可执行结果，并有当前真实 Strict 正负安全入口；禁止使用 Hosted GNU 前端替代。当前 `cx build/run --native`（CXCfronted-only）的单本地非模块工程、无 GNU 前端真实进程与原生链接是必要前置，不代替阶段18完整 CLI 或阶段20完整 TU/模块图；公开 Core 及其消费必须依赖 Native 类型/模板、标准库与 ABI 真实可用，历史 Hosted 证据仅作对照。S02-r2不预勾。

| 阶段 | 唯一归属 | 解锁证据 |
| --- | --- | --- |
| [x] 01 词法预处理与 Core 基础 | 03A PA1–4 词法预处理、dependency scanner；18A Error/Result、共同拥有/allocator、纯数值标量策略；18.1最小消费作证据 | 已实际验收并发布 |
| [ ] 02 结构语法与容器 | 03A结构语法/AST；18A具体容器、矩阵、范围及其实际 allocator-value 安全修订与单一自有 Result/Unexpected 必要基础修订（不含后续字节域）；06A owned-expected alternative provenance 与 PMR allocator 值/resource lifetime provenance（仅这两个实际必需 Strict 子域） | 真实语法AST正负、具体容器消费者运行 |
| [ ] 03 字节与文本 | 18A纯字节/文本/UTF8/CSV record（非FS，排除已归 S02-r2 的两个 06A 规则） | 真实文本和记录操作、错误路径 |
| [ ] 04 正则及公开Core | 18A Regex 18.10/11及完整Core公开头/module（非CPS） | 正则行为和完整公开Core实际消费 |
| [ ] 05 名字与类型 | 03A名字/类型查找、转换、重载、调用 | 真实语义正负用例 |
| [ ] 06 模板与约束 | 03A模板替换、约束、特化 | 真实实例化及约束选择/拒绝 |
| [ ] 07 常量及剩余前端语义 | 03A constexpr、C++23/26/29 前端语义剩余 | 实际语言特性正负和运行 |
| [ ] 08 中间表示 | 03B Typed AST/LowIR | 真实前端输出到IR及对应消费者 |
| [ ] 09 文件与环境 | 18B FS/进程环境/文件事务 | 真实文件和进程行为、事务故障路径 |
| [ ] 10 异步网络与资源 | 18B Async/Net/HTTP资源 | 真实异步和网络消费者 |
| [ ] 11 Model 基础 | 16A | 实际序列化及模型消费者 |
| [ ] 12 日志与测试基础 | 30A、31A | 实际基础库正负消费者 |
| [ ] 13 ABI | 07A | 实际 ABI 互操作和目标对象 |
| [ ] 14 Strict | 06A（排除 S02-r2 已归属的 owned-expected alternative 与 PMR allocator/resource lifetime provenance 两个子域） | 安全语义与明确拒绝/未知 |
| [ ] 15 Cpp2 前端 | 12A | 内建前端转换真实输入 |
| [ ] 16 Cpp2 映射整合 | 12B | 实际编译与源映射 |
| [ ] 17 事实和诊断 | 33A、15A | 真实 producer 事实与源定位 |
| [ ] 18 CLI 与工程清单 | 01A canonical CLI/manifest/workspace；18.12/13 CLI/config消费 | 新版唯一路径、实际工程发现和配置 |
| [ ] 19 包图和构建调度 | 01A包解析/动作图/编译链接调度 | 真实包解析、动作和运行 |
| [ ] 20 模块与 TU 增量 | 01A模块批编/BMI/TU增量缓存 | 真实后端批编、独立产物及精确失效 |
| [ ] 21 CPS解析 | 28A | 实际版本/组件解析与图消费 |
| [ ] 22 SDK | 07B | 干净安装前缀和真实消费者 |
| [ ] 23 CPS交付 | 28B及Regex CPS | 安装迁移及离线真实消费 |
| [ ] 24 Model 应用 | 16B | 实际模型应用与协议 |
| [ ] 25 IPC 基础 | 29A | 真实 IPC 消费 |
| [ ] 26 IPC 扩展 | 29B | 真实跨进程与错误路径 |
| [ ] 27 日志及测试应用 | 30B、31B | 实际 runner 与应用日志 |
| [ ] 28 API 基础 | 32A | 真实服务与消费 |
| [ ] 29 自举 | 04A | 新源码双仓真实自举运行 |
| [ ] 30 注册表 | 01B | 真实索引、解析及查询 |
| [ ] 31 API交付 | 32B | 真实HTTP端到端、分页及错误 |
| [ ] 32 工程迁移 | 09A、09B | 真实迁移工程构建运行 |
| [ ] 33 语义查询参考 | 13A、13B | 实际符号语义与材料 |
| [ ] 34 诊断与事实消费 | 15B、33B | 真实传递、不伪造缺失事实 |
| [ ] 35 Lint | 21A、21B | 真实源码诊断及修复 |
| [ ] 36 格式化 | 24A、24B | 实际格式化与不支持输入 |
| [ ] 37 LSP | 19A | 真实协议往返 |
| [ ] 38 调试 | 22A、22B、19B | 真实产物调试、变量、DAP |
| [ ] 39 REPL 和解释器 | 27A、27B | 真实交互、执行和失败 |
| [ ] 40 平台基础 | 02A、20A | 真实平台工具及用户工程 |
| [ ] 41 平台扩展 | 02B、20B | 声明目标平台实际验证 |
| [ ] 42 平台应用 | 10A、10B | 真实对应平台应用 |
| [ ] 43 GUI | 23A、23B | 实际 GUI 示例交互 |
| [ ] 44 异构和张量基础 | 25A、26A | 真实设备/张量能力 |
| [ ] 45 异构及 Wasm | 25B、08A | 对应真实设备及运行时 |
| [ ] 46 张量扩展与 Wasm | 26B、08B | 真实设备与运行时，不以CPU代GPU |
| [ ] 47 形式证明与验证 | 06B、14A、14B、11A及18A Lean/Strict联合证明 | 声明边界的真实证明、验证与正负结果 |
| [ ] 48 最终交付 | 11B、04B、05A、05B | 真实本地CI、文档、打包及安装升级 |

- [x] S02 联合实际通过：CXC 精确阶段源码原 PA5 341/341、4 direct parser/AST units、4 个真实现代 AST CLI 正反组（无效多TU不发布）、S01 P1689 六项与 GNU 对照必要回归；CX Ring/StaticVec/Matrix/typed-range 15/15，动态 Buffer 精确组合 GNU 4/4 / Hosted 2/2，正式 CoreBase 一次安装、跨TU纯头与安装 named importer→header bridge 11/11。S03字节文本CSV、S04 Regex/完整公开模块等后期不计。

每阶段实现、单元与适用插桩源码、草稿、实际通过同时满足才验收，随后按授权在双仓独立发布相应 milestone/release。不得以 GitHub Actions 替代真实本地测试，不擅自部署；前置构建引导不重复归后期，不重排或预勾原有功能清单。

**四项完成与测试门槛（2026-12-25 03:55）**　功能实现、对应正反/回归测试源码、实际编译及跑测通过、对应文档草稿完成，四者同时满足才勾选功能小项；编译前先使实现、测试源码、文档草稿就绪，依赖未解锁先写三者，依赖具备后再编译跑测。仅实现、仅测试源码、仅草稿、仅编译、依赖/平台未具备或实际测试未通过均不勾选。记录实际测试入口、结果、适用平台及草稿文件；文档尚未实际验证的示例明确待验证，实际通过后记录。历史验收仅保留原有范围，缺对应草稿/测试证据不得冒充最新四项验收，随模块补齐或保留未完成。父任务需全部必需子项与联合验收通过。64 个独立活动各自主责 [对应模块草稿](docs/drafts/README.md)，05A 负责双语/参考统一组织，05B 本地站点与文档 CI 集成，不代替模块主责；不急于发布，不擅自部署或 push。使用 CX 自身 dogfooding/CI；不执行哈希核验、交叉审查、无关校验、无关基线或过早优化。


**自有工具与框架目标**　按最新要求，默认能力采用以下实现；新增路线以源码、接线和单元测试条目分别记录完成状态。

| 能力 | 默认目标 | 路线 |
| --- | --- | --- |
| 静态分析 / Lint | 自有 CXLINT（cxlint），接管 cx lint / cx fix | 21 |
| Fmt | 自有 CXFMT | 24 |
| DBG | 自有 CXDBG | 22 |
| LSP | 自有 CXLSP | 19 |
| DAP | 自有 CXDAP，连接 CXDBG | 19／22 |
| GUI | 自有 GPUI 框架，参考 [gpui.rs](https://gpui.rs/)，按需应用组件 | 23 |
| Cap’n Proto | cx-model 原生 capnp 编码、Schema 与模型接口 | 16.6–16.15 |
| 编译执行设备 | CXC CPU/GPU 异构编译，目标仍可为 CPU ISA | 25 |
| 张量与模型运行 | cx-tensor，参考或复用 ggml 的实际后端 | 26 |
| 解释执行与交互 | CXC 解释语言模式、持续 REPL | 27 |
| 软件包开放接口 | CX 原生 CPS 消费、解析和导出 | 28 |
| 进程间通信 IPC | CX Core 自有 cx-ipc，消息、共享内存和本地同步 | 29 |
| 日志 | 自有 cx-logging | 30 |
| 测试 | 自有 cx-test | 31 |
| API 服务 | 自有 cx-api，参考 FastAPI、Uvicorn 与 OpenAPI | 32 |

**Cpp2 前端归属**　按用户最新要求，CX 派生的 cppfront 是 **CXC 源码与工具链的内建前端组件**，与 CXC 放在同一工程和基础 SDK 中，统一构建、校验、分发、安装及升级。用户安装 CX 即获得 Cpp2 能力，无需单独项目、扩展包、安装步骤或工具路径配置。内部仍采用 Cpp2 → 标准 C++ → CXC Strict 检查与原生编译，不新增直接编译 Cpp2 的后端。12.5–12.8 已完成源码、双平台编译器 SDK、完整 CX 包、离线安装生命周期和包含新前端的联合双代验收；公开 HTTPS 安装入口也已通过 05.4、07.6 验收，见[当前集成记录](CX/docs/delivery-2026-12-22.md)。

**自举与最佳实践模范**　CX 和 CXC 项目代码本身必须成为**代表、引领并使用 CX 最佳实践的模范**。自举既包括 CX/CXC 构建自身的工具链闭环，也包括工程、代码、库、Strict、测试、文档和发布的实际采用：新能力在两个项目中获得真实使用反馈，推动 CX 的约定和实现改进，再形成用户可以复用的范例。以源码、日常开发路径及发行流程验收这层要求；两代二进制一致不代表它已经完成。既有偏离、迁移债务和引导边界明确登记，随各路线并行整改，见 04.7–04.12。

**统一全量上游索引**　对受支持的上游包管理器注册表做全量包元数据索引，规范化引入 **cx-index**，成为统一搜索、版本选择、依赖解析和离线查询的数据基础。按来源分别报告当前目录、可公开取得的历史版本、修订与平台覆盖，保留来源、原始语义和完整性证据；已索引、可构建源码、可消费二进制和仅元数据的能力分别声明。完整目录不可得时明确 partial 或 blocked，不将截断结果报告为全量。见 01.19–01.23；该路线独立推进，不阻塞当前 CXC、内建 Cpp2、自举或安装工作。

**当前工作**　完整宿主补丁 `0.1.0-preview.20261222.1` 已公开，包含首批 runtime Strict 与 Neon 的 safety 查询修复。两平台联合双代、完整包和真实旧版到新版的本地升级/回退已验收；新版真实公网下载、升级、回退、再升级、用户开发和卸载均通过：Linux 20 次调用／165 项检查，原生 Windows 27 次调用／50 项检查。见[公开验收摘要](https://github.com/trotsky1997/CX/releases/download/v0.1.0-preview.20261222.1/CX-public-acceptance.json)。原固定预览的归档与记录保持不变，见[版本记录](CX/docs/preview-20261222-1.md)。当前只有 preview 渠道。

首批 Core 有界值、Result 和 cxrt 实际采用已合入源码，两平台各完成 119 单元、零缓存的完整源码重建及新产物回归。后续 `cxcore` 原生包和 `cx.core` 模块已完成 Windows 初验与独立 Linux 验收，见[实现范围与验收](CX/docs/core/bounded-implementation.md)。包输入改变了比较定义与头文件组织，不能沿用旧 119 单元结果作为新源码重建证据；后续 Core 和新 SDK 继续开发，本批未进入上述补丁发行。首个 vcpkg 真实全当前目录采集器已合入。各未完成路线继续并行。

当前并行增量　02 的原生 Windows 目录遍历、长路径离线恢复和清理，以及 GNU 链接依赖文件的原生扩展路径修复均已进入源码；03／12 的所选 `std::expected` 分支和全局模块类型合并修复已公开，CXC Portable 新增捕获长度与剩余长度 guard 的通用下标证明，完整文本头的成员 receiver 与双对象边界继续开发；09 正将 Ninja 生成器约束纳入产品 IR 和 verify/stage/apply 门禁；18 已实现 TextView、拥有型 Text、Buffer 及 Error::format_into，并以独立 `cxcore@0.2.0`／`0.3.0` 材料保留版本。0.3 的模块在两平台实际 Strict C++29 离线用户工程中编译运行通过；13 的 Core 符号离线参考已从随包头文件提供真实签名与出处。缓存／清理及 index-add 的 JSON 合同已用两平台实际响应修复。每条路线独立集成，不等待 01 收尾；这些源码增量尚未替换已有公开 SDK。

**如何跟踪**　代码仓库里的 `ROADMAP.md` 是任务清单。勾选前满足四项门槛，保留对应实现、测试源码、实际通过结果及文档草稿；适用的证明入口另行记录。发布记录按工具链摘要区分。执行 `python3 tools/roadmap.py` 可生成面向 CI 的 JSON，`--open` 只列未完成项，`--item 6` 只查 Strict。这个脚本供维护者使用。

**分支复用**　已核对 CX 的 28 个分支 / 27 个工作树及 CXC 的 23 个分支 / 19 个工作树。已集成的等价补丁不再重复移植；未集成代码、未提交草稿和新包复验分开跟踪。见 [分支成果与复用](CX/docs/branch-reuse.zh.md)。


功能与测试源码就绪不是完成；实际对应测试通过后才勾选。综合平台、联合运行和标准符合性分开记录。

## 01　Linux 版 CX、自动化和统一注册表
- [x] 01A：真实自举后的 CX v7 实跑 named lookup incremental shadow 创建/撤销、无关 hidden 文件 warm 与新链接真实输出 fixture 通过；named link retry 仅改链接参数后真实扫描/对象复用与可执行运行通过（两 Python CLI fixtures、01A草稿）；非通用编译速度测量。
- [x] 01A：真实第二代 CX C++29 用户工程 module interface/impl 四 TU 实测编译数4→0→1→3，输出22/22/28/30；仅实现变动复用接口和 importer，公开常量改动正确失效，独立 TU 保持 warm。源码 fixture、01A草稿与本地 workflow metadata 已通过；非速度基线/远程 CI。
- [x] 01A/04B：真实 v8 CX workspace lock --offline lifecycle，缺失/过期锁拒绝且不改写，list、混合1 pass/1 fail、-p alpha、修正后2 pass，workflow metadata 通过；01A/04B草稿，无网络/远程 CI。
- [x] 01A/04B：真实 v9 CX production/dev lock offline 区分，production lock 拒绝 dev test、显式 --dev graph 加 fixture、真实 C++29 output17/test通过、production 不能 import dev-only，锁未改写；workflow metadata 与草稿通过，无网络/远程 CI。
- [x] 01A/04B：真实 v9 本地 feature lock contexts 独立，缺 feature selection 拒绝，显式 enabled 才链接 static extra；真实 C++29 输出11/23/11，locked bytes 未改写，workflow metadata 与草稿通过；无跨 registry unification 全声明。
- [x] 01A/04B：真实 v9 offline 本地 dependency add/remove transaction，dry-run 不改文件、实际 authored fragment 注释保持，duplicate 拒绝、cycle rollback 恢复锁和图；实际 CLI 与 workflow metadata/草稿通过，非远端安装。
- [x] 01A：真实新 v10 CLI --manifest-path build 独立目录/相对 -C 后选择，实际两个 executable output11/22 与 caller无 build state，错误路径及旧 config/metadata/discovery通过；01A草稿及 workflow metadata，不含 run/check。
- [x] 01A/04B：真实 v10 --manifest-path workspace/cx.toml build -p chosen --locked offline，从无关 caller 选择指定 member 并实际链接 static dependency 输出37，default 未编译、bad member拒绝/caller无 .cx/锁未改；metadata与草稿通过。
- [x] 01A/04B：真实 v10 explicit workspace manifest nondefault selected config provenance feature override 精确原文件/行列、base nonmatch，policy C++26允许/C++29拒绝、其他 member unknown feature 拒绝；无 caller state/lock，实际 CLI 和 workflow metadata/草稿通过。
- [x] 01A/04B：真实 v10 offline local update/why 生命周期，生产 public/private 两路径与 dev 第三路径，变更传递版本 stale lock 拒绝，dry-run不改锁，真正 update后双路径浮现0.2.0，独立 dev context 保持 stale；实际 CLI/metadata/草稿通过，无远端。
- [x] 01A/04B：真实 v10 owned temp project local clean preview/actual 删除指定 products、保留 source/lock/cache/caller retained dirs；下一 offline locked build compiled0/linkStatus restored 真恢复 exe并运行，metadata/草稿通过，非性能基线。
- [x] 04B/01A：真实 v11 native application resource staging，selected app/static依赖，resource-only compiled0与 executable light:42→dark:42；缺资源失败保留前次提交/锁；actual CLI/metadata/草稿通过。
- [x] 04B/31A/31B：真实 v11 native registered runner 选择/list no-build、affected conservative rerun、重复逻辑 pass/setup teardown、失败/skip/调用上限 typed结果，actual real checkout runtime与 workflow metadata通过，草稿齐备；锁不改，无全 plan 重跑。
- [x] 01A：named native link graph 缺失/malformed native metadata 与 linkOrder 返回带 node ID 的 module error，重复 archive operand 和传递 consumer-before-provider 保留，实际 host（tests/native_named_link_metadata.cpp、01A草稿）；非实际 linker/性能验收。
- [x] 01A：ready graph 使用现有 CX ABI pool，内部自动 nested parallel 不额外分配 auto pool；实际 host 预算/同线程回调、显式 override、依赖发布和异常传播（tests/ready_graph_nested_jobs.cpp、01A草稿）；非实测编译提速。
- [x] 01B：Conda incremental local metadata update 不隐式改变已声明 name/version/build/subdir 身份，允许显式 remove/add，失败原始不变，实际 GNU C++23 3 正5负（01B草稿）；非网络 registry 获取。
- [x] 01B：Conan anonymous name/version#revision 允许省略 user/channel，不伪造 owner，保留显式 pair/opaque revisions/packageId；真实 SDK C++29 parser + local variant adapter 2/2，metadata-only/合并/负例，01B草稿；无远端 recipe/全索引声明。
- [x] 01B：vcpkg historical local manifest 仅版本 scheme/value/port revision 同一身份才附 metadata/deps，错配保留 coordinate 但不借错资料；真实 SDK C++29 五记录1命中4不匹配测试通过，01B草稿，partial 安全语义，无远端或 hash 核验。
- [x] 01B：vcpkg local dependency host bool 与 version>= 原生含 #port revision 意图保留，发 generic >= 要求，错型/空 bound partial，真实 SDK C++29 collector fixture 2 records×6 deps/6负例通过，01B草稿；不自动授权 resolver/install。
- [x] 01B：Homebrew local formula variations structured deps 与 native requirement 保留，替换列表不借错 positional OS bounds，显式 bounds/空删除/缺省继承，真实 SDK C++29 2 fixture（10记录+3 platform）通过，01B草稿；无本机 brew/远端/publish 验收。
- [x] 01B：Conda local repodata explicit info/subdir 与 logical path 一致，错误 index/removed 排除，错误 package 独立排除，legacy 保留；真实 SDK C++29 two retained/five diagnostics/native registered fixture通过，01B草稿；无远端 resolver 授权。
- [x] 01B：BCR local yanked-only 版本保留、object/array 与 reason/order/去重，缺材料/非法 shape partial，真实 SDK C++29 native fixture 四 unique yanked/four diagnostics通过，01B草稿；无 resolver 授权/远端声明。
- [x] 01B：Git local release map/list malformed row typed invalid-release & partial，合法 sibling/current fallback 保留，tag-only identity/provenance 不丢；真实 SDK C++29 四记录/六诊断 fixture 与既有回归通过，01B草稿；无远端 fetch/授权。
- [x] 01B：Scoop local depends/suggest 未版本化 requirement 空字符串，malformed type/package/bucket 发 invalid_dependency+partial，合法 sibling/arch override/empty replacement保留；真实 SDK C++29 2 arch+1 history/4负例通过，01B草稿；无 Windows/new CLI/远端 claim。
- [x] 01A：dispatch_graph canonicalize 重复 provider IDs，避免虚假 fanout 优先级；真实 CX ABI/runtime -j1 顺序、不同消费者、-j2 依赖/一次执行及 cycle/index 拒绝实际 host（tests/ready_graph_dependencies.cpp、01A草稿）；非编译提速测量。
- [x] 01B：catalog alias 元数据坐标总数独立限额、同 alias 重复坐标拒绝，保留版本/平台限制及来源顺序，实际 Linux C++23 2 组正例4负例（01B草稿）；未 fetch/publish。
- [x] 01A P0：generator plan 从正规化已声明 input/orderOnly 路径推导跨 action 生产依赖，显式顺序优先、去重、不推自身、保留 orderOnly 并拒绝 inferred cycle；实际 host C++23 正反模型测试通过（`tests/generator_plan_input_edges.cpp`、01A草稿），未执行生成命令/编译/缓存或测提速。
- [x] 01A：命名模块静态链接闭包每一实际遍历节点 host/target role 必须一致，直接/传递混用拒绝、合法全 host 链接图顺序保持，独立 host C++23 regression PASS（`tests/native_named_graph.cpp`、01A 草稿）；正确性而非提速测量。
- [x] 01B：本地 catalog dependency version 超出 uint64_t 数值比较、前后零等价/文本精确、prerelease 有序拒绝及跨 provider 排除，实际 host C++23 测试通过（`tests/catalog_dependency_choices.cpp`、01B 草稿），未涉及外部 registry/lockfile。

- [x] 真实新 CX catalog_local_publication_cli.py 3/3 本地测试通过：发布/移动/按 snapshot 选择及离线查询，实际 collection publication 保留观察边界，复用 snapshot 不覆盖。未声称全上游在线索引。
- [x] 真实新 CX catalog_flow_cli.py 7/7 通过：正确 cx-index/1 native-index、typed candidates/adapter identity 与 no consumption/fetch，错误退出与本地离线 fixture 按现行协议。


执行安排　planned · 已完成增量只做收尾，剩余设计缺口不阻塞其他路线。

- [ ] **01.1** 在 Linux x86-64 用 `cx.toml` 从单文件、模块和包扩展到工作区，覆盖构建、运行、检查、测试、文档和缓存。
- [ ] **01.2** 提供命令发现、机器可读的成功与失败记录、JSON Schema 及退出状态测试。记录版本和覆盖命令，避免调用方解析终端文案。
- [ ] **01.3** 统一 CX 索引、vcpkg、BCR、xmake-repo、Conan Center 和 Conan 远端的包身份与来源。保留各家版本、修订、依赖和材料限制。
- [ ] **01.4** 接入 Homebrew / Linuxbrew、conda-forge、WinGet、Chocolatey 和 Scoop。分别识别可构建源码、可消费二进制和仅能查询的元数据。拒绝无法可靠还原的安装步骤。

    - [ ] 功能源码：真实 Linux x86-64 CX/CXLSP/CXTSP/CXDAP/CXDBG/CXFMT/CXLINT 已链接并运行。覆盖自有 stdio、CX 默认 DAP、CXLINT 8 项和本地 SQLite 目录查询。
- [ ] **01.5** 支持 `cx add ../libabc --ref main` 直接加入单库 Git 项目，支持独立 Git 注册表及 `cx registry link` 共享索引。分别锁定索引和库的提交。
- [ ] **01.6** 支持按程序或示例选取构建、选择测试和重跑失败用例，提供 C++ 交互会话、项目求值和片段保存。
- [ ] **01.7** 通过 `cx fetch --all-locked --check` 只读核对锁中的多目标、多配置依赖，使用 `--out` 和 `--from` 收集及恢复 `cx-offline/2` 源码包。覆盖缺包、损坏、重复内容和索引移动。用 `cx lock --prune-stale --dry-run` 预览过期声明。
- [ ] **01.8** 逐节核对完整设计中的程序与场景、跨编辑器语义、增量决策、协作评审和性能预算。把缺口落实为具体命令和端到端测试。
- [ ] **01.9** 统一 `--json` 布尔值、全局位置、帮助、版本与失败路径，重复指定时最后一个值生效，保留 `--` 之后的子程序参数；在 Linux 新构建上运行参数回归和机器接口验收。

    - [ ] 功能源码：离线 catalog 查询计划由真实分片读取执行，provider/完整记录索引缩小查询读取集合；缺失片和旧索引明确结果，包含 CLI 及单元测试源码。
- [ ] **01.10** 为统一的 `cx-package/1` 提供独立 Schema，并以全部内置上游的真实适配器响应核对协议；明确源码、二进制材料和仅元数据的不同支持范围。
- [ ] **01.11** 检查源码中的显式构建输入和证据链接，生成带逐文件清单的源码归档；在独立检出和归档还原后拒绝缺件、损坏及混入旧文件的交付。
- [ ] **01.12** 静态读取共享 CMake configure presets，处理受支持的继承、include 和 Debug/Release 选择；在空工具搜索路径下迁移、刷新和检查来源变化，对私有预设、环境依赖及不可解释步骤明确拒绝。
- [ ] **01.13** 读取预先准备的安装清单，与迁移后实测产物及接口对照，核对安装布局与来源；比较入口只读，保留链接、ABI、重定位和安装流程等未覆盖项，参考测试在独立临时目录准备安装树。
- [ ] **01.14** 分离同源文件的编译上下文；逐实例比较重载选择并明确标记证据碰撞；独立重放场景附件并拒绝试验期间过期样本；恢复冻结的 Wasm 评审参数，以宿主和 WASI 的同接口正反例核对未运行与失败的区别。
- [x] **01.15** 复用已审查的迁移路径身份与库查找补丁，在 Linux 按全局 `-static` 选择声明的归档，保留默认动态查找和单独静态运行库选项的区别。以真实 GNU 链接 map、候选构建运行及完整迁移/安装回归验收；Windows PE 专项保留到 02.3 复验。
- [x] **01.16** 将语义索引绑定到本次完成构建的输入观察，以 v2 协议拒绝旧索引和污染 facts；native 路径检查实际头文件与查找目录，并将目录身份纳入编译动作。Clang 只读复用本次 CXC 严格检查通过的 native static Cpp2 混合单元，核对原文件、生成物、映射、支持头文件、工具与上下文，失败保留旧索引。模块路径仅建立工作区观察，外部范围未完全核对；Cpp2 模块、PCH、生成器和 LSP replay 明确拒绝，pure 待验。
- [ ] **01.17** 依据实际编译目录解释 Clang-Tidy 的相对文件路径，保留修复建议及诊断行列；以真实工具和独立修复结果对照，检查同名文件、工作区、默认 `.cx` 编译目录、预览、源文件变化和允许修改的文件范围。写入和验证前后核对源码，失败只回滚本次仍保持候选内容的写入。
- [ ] **01.18** 复用已审查的内部 unified diff 组件，移除 AST 与 Tidy 改写预览对外部 `diff` 的依赖。整个多文件 patch 累计限制 16 MiB，追加前拒绝超限；控制字符标签和 binary summary 分别处理。Git 正反应用、GNU 对照、组件及 sanitizer、无 `diff` 的实际预览与应用均已验收；该预算不代表总进程内存上限。
多上游采集器源码增量　新增 xmake、BCR、Scoop、Conan Center、Homebrew/Linuxbrew、Conda、WinGet、Chocolatey 和约定式 Git 注册表的全目录采集器源码。Git 型入口读取显式固定的本地提交；Conda 与 Chocolatey 读取显式本地批量资料。保留原始配方、版本/变体/依赖观察和来源，分别报告 current/history/target 覆盖；动态内容不执行，当前目录能力不冒充全部历史或可消费配方。本轮未运行采集器、未真实导入，也未执行任何校验；01.19–01.23 保持未完成。入口见[采集器功能说明](CX/docs/upstream-collectors-implementation.md)。

统一目录工具源码增量　`tools/catalog.py` 接入各采集入口及离线 query、delta、shards、pipeline。查询提供来源限定的搜索/详情/版本/依赖观察；增量保留新增、变化、删除与撤回；分片提供有界压缩资料和本地同步；流水线提供受限任务、重试、恢复与状态。当前是维护者本地源码工具，未生成真实目录快照或公开发布，也未接入 CX 原生客户端；01.20–01.23 继续未完成。入口见[统一工具文档](CX/docs/catalog-tools.md)。

原生本地目录源码增量　新增 `cx catalog` 的本地读取、search/show/versions/dependencies/dependents/exports、双快照 diff 与显式 import/list store，接入 none/gzip 分片及 producer ingest 元数据。查询保留来源、coverage 和 metadata-only 边界，压缩复用已有 libarchive，不运行采集器或消费配方。入口见[原生目录客户端](CX/docs/native-catalog.md)。本批为未编译、未运行、未校验源码，未替换公开 CX 二进制，也未完成真实全量导入或发布，01.20–01.23 保持未完成。

- [ ] **01.19** 为 vcpkg、BCR、xmake-repo、Conan Center/远端、Homebrew/Linuxbrew、conda-forge、WinGet、Chocolatey、Scoop 和符合约定的 Git 注册表建立全目录采集器。枚举包、公开版本、修订、构建变体及平台，分别记录 current/history/target 的覆盖、计数、边界与失败；不以搜索结果、最新版本子集或分页截断替代全量。

    - [x] 功能源码：原生 cx catalog collect 的本地命令用例已扩展至十类上游，包含 vcpkg 文件系统历史、Conan 多修订和 WinGet 单文件清单。 真实 v9 linked CLI `tests/catalog_collect_live_inventory_cli.py` 11/11（十类 local inventories + Conda explicit removal/delta），01B 草稿；metadata-only/inputScopeOnly，非完整远端索引。

    - [x] 功能源码：vcpkg 文件系统注册表读取历史版本目录的清单与依赖，Conan 远端库存按配方修订区分二进制与依赖角色，WinGet 单文件清单沿用多安装器选择路径。十个提供方的定向单元均已通过。

    - [x] 功能源码：Git 索引支持相对包文档引用、平台变体及其独立依赖。Scoop 多架构历史、conda 精简索引回退、Chocolatey 本地连续页、BCR 补丁来源、Homebrew 平台变体和 xmake 条件声明均接入真实 cx catalog collect，七个提供方的本地目录命令用例通过。

    - [ ] 功能源码：普通 Windows CX CLI 对原始 WinGet YAML 安装器架构和多种本地目录适配器正式运行，保留 x64/arm64 selected variant 和实际依赖。

    - [x] 功能源码：正常目录入口及原生 Conan 远端 inventory recipes/results、二进制 ID、配方与包修订、settings/options、依赖元数据，目录采集模块全部 9 项测试通过。

    - [ ] 功能源码：ConanCenter 原生 recipes/{package}/config.yml 与版本映射/conandata.yml 元数据采集，正常本地目录入口测试覆盖 Conan/WinGet 等提供方。

    - [x] 功能源码：WinGet 原始清单 YAML 家族及真实目录层级采集，安装器变体、区域、依赖和静态目录去重；目录采集模块 6/6。

    - [x] 功能源码：Homebrew Formula/ 原始 Ruby 源目录本地 collect-adapter，静态稳定版本、URL、revision、依赖角色和平台条件，明确动态/未支持资料；定向目录 3/3。

    - [ ] 功能源码：Conan 用户显式离线 recipe/package revision/settings/options coordinate 进入正常 collect adapter，保留多份实际观察和 dependency metadata。

    - [ ] 功能源码：普通离线 catalog collect 的 xmake-version-coordinates 与 vcpkg-feature-records 适配器，显式历史版本/variant 坐标及逐版本 feature、默认 feature、依赖元数据。

    - [ ] 功能源码：真实 cx catalog collect 接入 vcpkg 版本历史、BCR source versions、brew aliases、Conan revisions、conda removed entries、WinGet family、Chocolatey nuspec、Scoop arch manifest 八种上游材料适配器。

    - [ ] 功能源码：Homebrew stable/version/variation、WinGet installer 继承和平台、vcpkg port 修订、BCR 多行 MODULE 依赖已接实际收集器并配套 canonical record 单元测试源码。

    - [ ] 功能源码：10 类显式本地元数据采集器（vcpkg、BCR、xmake、Conan、Homebrew、conda、WinGet、Chocolatey、Scoop、Git）已接 CollectionBuilder 与 cx catalog collect；保留版本/构建变体、来源及 input-scope coverage，并编写相应单元测试源码。

    - [ ] 功能源代码：本地固定资料采集器源码已覆盖 vcpkg、BCR、xmake、Conan Center/远端、Homebrew/Linuxbrew、Conda、WinGet、Chocolatey、Scoop 和约定式 Git 注册表；提供历史/变体/目标观察及 partial/blocked 覆盖报告。
- [ ] **01.20** 将采集记录规范化引入 cx-index，与 CX 原生发布共同提供统一检索与解析视图；扩展清单和 Schema 并兼容既有原生记录及锁。复用 `cx-package/1` 约定，保留上游坐标、版本规则、条件依赖、来源提交/快照及原始材料；跨上游别名与等价关系另行证实，不把同名包或不同 ABI 版本自动合并。
    - [x] 真实 Linux CX 本地 catalog 清单分流与 metadata-only 边界：修复 Git oneOf 抢分支及 catalog format 校验；`tests/catalog_registry_cli.py` 在隔离重新链接的真实 CX 5/5 通过，涵盖来源、双架构变体、拒绝无材料消费且不改清单/锁、Git 兼容、非法格式拒绝。

    - [ ] 功能源码：普通 Windows CX 的统一 catalog search/show 与实际 SQLite index/query-index 本地消费通过，保留已收集的精确身份及元数据范围。

    - [ ] 功能源码：原生索引精确版本坐标、平台和候选状态，以及统一目录真实组件依赖投影已接入目录详情查询。

    - [ ] 功能源码：普通 catalog collect 的 homebrew-cask-coordinates 和 conda-multi-platform 适配器，真实声明的 cask 历史/OS/架构、多 subdir repodata 和显式本地补丁的 withdrawal 证据。

    - [ ] 功能源码：普通 search/show/versions/dependencies 读取规范化 observation shards 与显式版本选择，保留来源、版本、历史撤回及平台数据，未拥有材料的条目仅提供元数据。

    - [ ] 功能源码：新增显式用户声明的跨提供方 catalog aliases 查询，保留独立包坐标、scope、provenance 与原记录，新增 CLI 和单元源码。

    - [ ] 单元测试源码：已补统一目录查询、原生索引、离线 SQLite、更新与 pipeline 用例和 CLI fixture；登记相应本地入口，未运行。

    - [ ] 功能源代码：普通 search/info/show 已接入显式 --catalog、--store、--database；目录与原生 index.json 可以在统一查询中保留各自身份。
    - [ ] 功能源代码：format=catalog 注册表、provider/registry/精确版本选择、依赖候选和显式 adapter/native-index 材料转交已接入原解析器及原生传递依赖；旧锁与原消费保护路径继续复用。
- [ ] **01.21** 实现固定快照的全量建立与增量更新流水线，按上游使用 Git 变更、批量 API、repodata/增量资料或批准的批量导出。提供断点恢复、重试、限流、变更/删除/撤回、校验、原子发布和可重放来源。受限 API 或无法枚举的远端明确报告缺口，不通过无界抓取伪造完整性。

    - [x] 功能源码：显式文件移除已进入 collection-delta、snapshot-delta 和 union-delta。局部更新从活跃记录移除指定平台上的条目，保留其他平台的同名文件，后续完整观察不会再次将已移除记录列为撤回。持久状态与联合分组单元及真实命令用例通过。

    - [x] 功能源码：conda 目录增量根据显式 removed 条目的子目录与文件名识别已移除的旧记录。精简索引保留缺少撤回证据的记录，并区分其他平台仍在使用的同名文件。增量单元通过。

    - [ ] 功能源码：正常 cx catalog collect-bundle 逐个来源成功/失败、合并记录与明确来源完整边界，union-delta 按精确 provider/registry/scope 分组并仅在来源覆盖允许时处理 withdrawal，实际 .json.gz 元数据输入展开，整条工作流单元源码。

    - [ ] 功能源码：本地目录 snapshot-delta 命令按 provider/registry/scope 持久增量状态，partial 保留未观察旧记录，failed 不替换已接受记录，撤回使用同范围完整观察；实际 update delta 形状、原生入口和单测源码。

    - [ ] 功能源码：持久化本地 catalog resume-page CLI 使用真实 shard reader，page 输出完成后推进 owning Cursor，固定 query 和 snapshot 边界及缺失片保留位置，提供单元源码。

    - [ ] 功能源码：本地 cx catalog history 已接 caller-ordered cx-catalog-view/1 资料，记录首次/末次观察、不同 scope、显式完整覆盖下的撤回与恢复，无实际远端采集运行。

    - [ ] 功能源码：本地采集视图的 collection-delta 已接既有 update 流程，按稳定身份生成新增、变化和有明确可比覆盖时的撤回记录。

    - [ ] 功能源代码：cx catalog 已接入 sync、update、publish 和可恢复 pipeline 的实际调用；增量元数据视图可以保存后继续查询，删除与撤回独立表达。
- [ ] **01.22** 为 cx-index 的上游目录提供分片、压缩、版本化发布与客户端本地索引，支持按需获取和完整离线同步；统一搜索、详情、版本及依赖查询提供 JSON 和快照身份。元数据索引与源码/二进制载荷按需获取分离，控制客户端体积、下载量、索引时间与查询资源预算。

    - [x] 功能源码：普通 CX 产品穿通本地多源 collect-bundle、gzip publication、pinned snapshot sync-local 与离线依赖查询；实际注册表产品用例通过。

    - [x] 功能源码：离线原生索引精确坐标与组件依赖投影两个模块测试通过，查询保留记录版本、平台和明确的候选状态。

    - [ ] 功能源码：正常 collect-bundle 接显式 identity/cursor 分页和持久 checkpoint 恢复，记录各 provider/registry/scope 的已接受页与失败重试状态。

    - [ ] 功能源码：正常 publish-local/shards 使用显式 compression=gzip 真实有界 libarchive gzip，支持 sync-local 指定 publication snapshot 的完整本机离线复制、selected version 与原始压缩材料；正常查询保留来源 issues，CLI 及单元源码。

    - [ ] 功能源码：cx catalog publish-local/publication-info 启用元数据 observation 分片的版本化 publication roots 与离线查询，并保留既有受保护发布格式和消费边界。

    - [ ] 功能源码：cx catalog publish-local / publication-info 复用正常 shard planner 生成版本目录、根 publication active snapshot 和相对可重定位分片；普通 catalog search/show/versions/dependencies、cx search/info 和 offline-plan 实际消费显式 snapshot 及本地目录。单元与 CLI 源码。

    - [ ] 功能源码：catalog provider-summary/local-export CSV/JSONL/complete 实际入口，保留 upstream provider/registry/version/revision/variant，源码与测试。

    - [ ] 功能源码：离线 catalog suggestions 保留 provider/registry/native ID，reverse-dependencies 复用真实传递依赖图并保留歧义/未解析与截断信息，新增两条普通命令和单测源码。

    - [ ] 功能源码：目录 search/show/versions/dependencies 接入离线分片读取、传统 search/info 桥接及分页有界结果，缺失分片明确报告部分可用状态；单测源码。

    - [ ] 功能源码：正常 Catalog 命令 shards、facets、transitive、timeline、page，实际分片目录写出、依赖和被依赖查询、游标/版本时间线以及 CLI/单元源码。

    - [ ] 功能源码：本地 SQLite 目录新增增量 index-update 入口，使用明确提供的完整目标目录记录，在事务里更新已有索引，新增查询单元源码。

    - [ ] 功能源代码：已实现 SQLite 本地目录索引与 query-index 入口，并把原生 index、目录输入、分片/gzip资料与离线 store 接入客户端源码。
- [ ] **01.23** 对每个支持的上游实际导入并与源快照核对包数、版本、修订、条件及平台；验证增量与重建一致、撤回/删除、恢复、损坏拒绝、混合原生记录、旧锁兼容和离线查询。逐记录区分已索引、可构建、可消费或仅元数据，缺少可验证配方与材料时明确拒绝消费；保留覆盖报告及真实发布证据。

首个采集增量　[vcpkg 当前目录采集器](CX/docs/vcpkg-catalog.md)已实现并在固定官方提交 `0cd8f102740ded67d1f23db399054666f3b95c90` 验收：2,947 个当前目录/baseline/记录一致，保留 3,185 份历史文档和 42,619 条引用，6,133 个 metadata blob 与独立 Git archive 逐字节核对。两平台各 11 组测试及采集四文件、producer 两文件的跨平台比较通过。历史歧义不静默选树；所有当前记录为 metadata-only，历史材料与依赖、平台求值和原生客户端未完成，因此 01.19–01.23 保持未勾选。

核对入口　[注册表约定](CX/docs/registries.md) · [自动化协议](CX/docs/automation.md) · [上游实测](CX/tests/live_registries.py) · [整锁移交](CX/tests/locked_sources.py) · [索引快照](CX/tests/native_snapshot.py) · [Linux 全流程](CX/tests/e2e.py) · [逐章对照](CX/docs/design-coverage.zh.md) · [候选依赖试验](CX/tests/dependency_trials.py) · [重载决议](CX/docs/overload-decisions.zh.md) · [资源预算](CX/docs/resource-budgets.zh.md) · [反馈时间](CX/docs/feedback.zh.md) · [包协议 Schema](CX/schema/package.schema.json) · [跨上游合同](CX/tests/registry_contract.py) · [源码交付](CX/docs/source-delivery.md) · [安装清单对照](CX/tests/migration_install.py) · [实项目迁移对照](CX/tests/migration_upstream.py) · [读取预算回归](CX/tests/codec.py)

核对入口　[全量上游索引设计](CX/docs/upstream-index.zh.md)。该设计尚待实现；现有单包查询、原始目录缓存与有限快照读取不等同于 cx-index 已完成统一全量导入。

01.14 复查入口　[编译上下文](CX/tests/analysis_context.py) · [重载实例](CX/tests/resolutions.py) · [独立场景交接](CX/tests/scenario_handoff.py) · [宿主与 WASI 依赖](CX/tests/dependency_wasi.py)。这些用例限定所选工程、目标与固定后端，不代表跨设备或任意程序的完整验证。

01.16 复查入口　[输入与位置约定](CX/docs/semantic-inputs.zh.md) · [头文件变动](CX/tests/analysis_headers.py) · [旧缓存自然升级](CX/tests/analysis_headers_upgrade.py) · [原生输入边界](CX/tests/analysis_native_inputs.py) · [Cpp2 生成物](CX/tests/cpp2_index_replay.py) · [原始 Cpp2 输入](CX/tests/cpp2_cached_inputs.py) · [编译前同名头文件](CX/tests/cpp2_preexisting_shadow.py)。输入观察与只读缓存的时效范围分别报告，尚未提供任意并发写入下的原子快照保证。

01.17 复查入口　[真实 Tidy 与路径边界](CX/tests/lint_paths.py) · [修复协议](CX/docs/automation.md)。真实 LLVM 正例与合成协议负例分别标记，覆盖 Linux 选定工程；原生 Windows 仍待第 02 项复验。

- [ ] **01.24** 优化 CX 编译任意 C++ 用户工程的端到端速度，CX 自身是 dogfooding workload 之一。联合 03.5、04.11、07、20、25、28；详见 [编译性能一手资料调研与分工](docs/compile-performance-roadmap.zh.md)。
    - [x] 普通三 TU C++ 用户工程的真实增量失效测试：冷编译 3、无变化 0、单 TU 修改 1、共享头修改 2；运行结果正确，采集 CX 报告中的构建阶段时间。此用例为功能验收，不宣称整体速度已改善。
    - [x] 真实条件 include 与撤销复用：两个 TU 初次编译 2，非活动头变更 0，切换宏分支 1，再改非活动头 0，恢复原始源码和活动头 0；真实 CX 构建、程序运行通过。
    - [x] 真实新 CX 用户工程 __has_include 生成头由不存在→出现→移除，两个 TU 实际编译 2→1→0；可执行输出 17→31→17，旧动作正确复用。
    - [ ] P0 01A/28A 持久化工程/包/动作图、精确局部求值与变化传播；生成物不变不触发无关动作，文件事件遗漏有可靠回退。
    - [ ] P0 01A/03A/20B 接真实编译器 depfile、P1689、MSVC/CXC 依赖事实，动态提供/消费、条件 include、搜索目录、生成头和模块分区失效；补全精确增量与错误路径单测。
    - [x] 01A：why rebuild 精确记录 group/label 与 source path 筛选，保留 group/package/label substring，重复 generated label 区分；实际 SDK synthetic history 六正/未匹配拒绝通过（01A草稿），非真实新 linked CLI/生成编译。
    - [x] 01A：why rebuild PCH/prefix 同 action id 显式 closure key 变化报告 precompiled-header/upstreamPrefix，缺失/歧义保持 generic；真实 SDK explain+fixture 4种 synthetic history 通过，01A草稿，非新 linked CLI/实际 PCH 构建或速度。
    - [x] 01A：ready graph 缺 prerequisite 精确请求/提供索引、真实闭环排除无环前缀；失败前置不执行 consumer/保留真实异常，实际 SDK C++29 runtime fixture通过（01A草稿），非调度性能声明。
    - [x] 04A/01A：真实 dogfood 缓存 rollback 错误后修复 transaction primary error 遮蔽；SQLite autocommit guard 非抛出回滚，实际 SDK save_snapshot RAISE(ROLLBACK/ABORT) 保留原错误与已提交数据、后续写入成功，04A 草稿；未注入磁盘耗尽，其他调用未独立运行。
    - [ ] P0 01A/07B 原生动作/对象/BMI/PCH/归档/链接缓存，安全跨工程、分支、撤销和配置复用；编译器、语义/目标、依赖和工具链兼容性完整，失败不入缓存。
    - [ ] P0 01A/04A CPU/内存/IO 统一预算、关键路径/实际任务耗时、独立 PCH/编译/链接流水调度；错误/取消/资源耗尽不死锁；不盲目提高并行度。
    - [ ] P0 01A/04B/03B/07A 普通构建 JSON 统一阶段与关键路径 trace、排队、实际工作量/缓存、进程与进程树内存观察；用实际计时定位瓶颈，不能将重叠时间相加。
    - [ ] P1 01A/03A/07B/28B 复用兼容 PCH、标准库/第三方模块及包组件；按真实 BMI 公共语义依赖分离对象和接口变化，后端不支持时保守重建。
    - [ ] P1 01A/03A 快速依赖扫描、编译器发现、本地文件观察/读映射、减少重复暂存与进程启动；按真实热点优化，不损害正确性。
    - [ ] P1 07A/20B 功能探测及适配快速 lld/mold/平台链接器，保留正确的链接缓存、链接顺序、资源/debug 信息、系统回退。
    - [ ] P2 01A/03A/03B 可选持久项目/CXC worker 在实际启动或重复工作成为瓶颈时实现隔离、内存预算、变化失效、退回普通进程；P2 07A/20B 可用平台增量链接与并行 LTO backend 缓存。
    - [ ] P2 01A/28B 本地动作合同稳定后可选共享缓存/远端执行适配 REAPI 或现有后端；用户显式许可、资源预算、命中/miss 和本地回退；不将网络作为默认依赖。
    - [ ] P3 01A/03A Unity/批大小仅明确 opt-in、排除模块/特殊 flags；25A/25B GPU 仅合法适用批量阶段实际收益且保留 CPU fallback，不作为通用编译前置。
    - [ ] 04A/04B 用普通真实 C++ 工程（多 TU、重模板、模块、生成头、第三方依赖）及 CX 自身，验收冷、无变化、单 TU、共享头、模块私有/接口、配置切换和撤销；报告总耗时、阶段时间、CPU/RSS、实际任务数与关键路径；实际编译运行和失效测试通过才勾选。无无关基线、哈希核对、交叉审查、无关测试或提前优化；不牺牲语言语义、诊断、优化级别与功能。

- [ ] **01.25 CX 统一 CLI 重设计**：用户第一入口借鉴 Cargo 项目工作流、uv 资源/状态分组、Bun 快捷运行。详见 [CLI 设计与实际验收计划](docs/cli-redesign.zh.md)。CXC 独立驱动规范归 CXC；不混合项目依赖与编译器 flags。
    - [x] 已基于真实新 CX help 与 UV/Bun/Cargo/rustc 一手资料完成命令分层、兼容语义、迁移映射以及具体测试门槛的设计文档。
    - [x] 用户批准：详细 [CX CLI 命令合同](docs/cli-command-contract.zh.md) 已交付，覆盖真实 84 个旧入口、规范路径、参数作用域、副作用、兼容、P0–P5 验收；以下为未完成的功能。
    - [ ] P0 01A/15A：真实新 CLI 接通完整无歧义 path→legacy handler 归一，未知路径拒绝、保留原 action 与 `--` 字面边界；逐路径单测及实际 CLI 等价测试。
        - [x] 真实重新链接的 CX：精简根/完整/分组与规范路径叶帮助、84 个遗留命令机器发现输出和 13 组新路径多位置 --json 兼容；未知路径、旧裸命令、`--` 边界及实际 schema/target handler 执行均通过 `tests/cli_paths_cli.py`。独立 `cli_paths.cpp` C++23 单测通过；其他业务 handler 联合验收仍保留。
    - [x] P0 01A/15A：默认帮助只列日常入口与资源组；help --all、组/叶帮助、兼容路径发现、无需 manifest，实际人类与机器帮助回归。 实际上述 CLI 回归通过（无项目目录、不执行隐式脚本）。
    - [ ] P1 01A：类型化参数 arity/位置/重复规则、全局 scope、值所有权；包括 `--json` 作为参数值与 `--` 后透传的实际测试。
        - [x] Known-command help 交给真实 Command parser，不再 raw scan 绕过缺值：实际 `migrate cmake --out --help --json` 必须错误；三组新 host regressions `cli_help_ownership.py`（含分组、协议、attached option、-- 边界）、`cli_manifest_cli.py`、`cli_paths_cli.py` 均通过。-C/manifest-path 等尚未完成。
    - [ ] P2 01A/04B：-p/--workspace/--exclude/--bin/--target/profile/-C/--manifest-path 统一且不默认猜测；双 workspace 多 bin 歧义、真实文件/项目运行回归。
        - [x] `-C/--directory` 全局前缀：真实 cwd 后项目发现、路径含空格、JSON 交错、缺值/重复/无目录错误、子程序 `--` 后原样 -C/--json/--directory；源码、`cli_directory_cli.py` 和 [01A 草稿](docs/drafts/01A.md) 先就绪，再实际宿主+真实 CXC SDK 编译/运行通过，manifest/ownership/path 3 套回归也通过。保留旧 --json=false 与 --toml 冲突；叶后全局位置待实现。
        - [x] 01A：真实 selfbuilt v12 explicit path machine-discovery live contract/config/metadata 与 lock/check/run 阶段已实际通过；本地 run 保留 caller argv/cwd。完整 native test 仍 pending。
        - [x] 01A：实际 v12 native selected member test exit8；修复后真实 selfbuilt v13 完整 manifest run/test regression PASS（选中 member default cwd/显式目录/legacy root/replay/lock/standalone拒绝），01A草稿。
        - [x] `--manifest-path` 初期仅 project config/metadata 及旧别名，明确 cx.toml 文件，不改变 cwd；-C 后解相对路径，无效目录/文件/符号链接/未支持 run 拒绝，真实新 host `cli_manifest_path_cli.py` 两项目与 workspace root/member 查询、错误/机器发现/旧 v1、新 v2 及目录子程序回归通过；[01A 草稿](docs/drafts/01A.md) 就绪在测试前。build/run/test 等仍待实际接入。
    - [ ] P3 01A/01B/28A：明确 add/remove/lock/update/fetch/sync 生命周期；--locked、--offline 与原 ci --frozen 分离；过期锁、不改写、缺缓存、真实物化及回滚。
    - [ ] P4 15A/13B：保留 cx-cli/1、cx-process/1 和旧退出码；新显式版本命令描述、JSON/JSONL/纯协议与实际 consumer 测试。
        - [x] `cx help --format=json-v2` 实际 cx-cli/2 canonical path、alias、category、legacy handler 与真实 typed Fields、约束和 stream 描述；实际新 host `cli_manifest_cli.py` 对旧 cx-cli/1 discovery byte equality、逐真实路径与 fields、旧帮助/输出兼容回归通过。完整新事件/consumer 仍 open。
    - [ ] P5 04B/05A：生成补全/文档，迁移 CX 自身 build/test/CI 与外部调用；旧路径不删，按真实功能验收。
    - [ ] P0 01A/15A：扩展现有 Catalog/Field/Command 为 canonical command path、compatibility route、output/side-effect metadata，同一 parser/handler；实际帮助、路径、旧路由与退出码/JSON、-- 后参数边界回归。
    - [ ] P0 01A/04B：高频 new/init/add/build/check/run/test/fmt/lint/ci 一致项目、工作区、包/目标选择，显式目录/清单，适用 options；真实用户项目及 CX 自身 CLI 测试。
    - [ ] P1 01A/01B/07B/28A：pkg/toolchain/cache/project group 与 lock/fetch/sync 的精确副作用，--locked/--offline 独立，不重新定义已有 ci --frozen；实际过期锁、无网络/漏缓存、取消与不改写测试。
    - [ ] P1 13A/B/15A/B/19/21/22/24/33：inspect/ide/dev/evidence group；保留旧行为和实际 stdio 协议，结构化输出 schema 及真实消费者回归。
    - [ ] P1 08/09/10/20/25/26/28/29/32：backend/interop/tool/remote 等低频入口；平台、授权、设备和数据边界不放宽，实际适用功能测试。
    - [ ] P2 04B/05A/13B：同一命令规格生成分组 help/help --all/completion、文档与显式机器 schema v2，保留 cx-cli/1；自身 CI 逐步迁移，旧命令兼容期明确。每项实际实现+对应测试源码+实际通过，才勾选。

- [ ] **01.26 CX-Index 网站与页面设计（npmjs.com / Cargo crates.io）**：独立公开只读包索引网站，与 CX 文档共享品牌与导航；详见 [CX-Index 网站、数据库和 API 产品设计](docs/cx-index-product-design.zh.md)。05B 页面、05A 文档，依赖 01B/32A/32B；未真实实现与本地验收，不提前发布。
    - [ ] P0 页面设计系统：借鉴 npm 持续搜索、列表和 README/安装信息右栏，crates.io 版本表、features/依赖及开发者工作流；CX 独立标识、语义 status、桌面 1440/手机320、键盘/焦点/对比度、双语、代码复制。实现首页、导航和真实可访问性/响应式/浏览器测试。
    - [ ] P0 首页、统一搜索：搜索词、provider/registry、target、capability、license、status 的 URL 状态、稳定分页/排序和空/partial/error；纵向结果列表保留同名不同源的独立身份和当前 snapshot，实际 API 结果及浏览器验收。
    - [ ] P0 包详情：README 主栏、右栏确切依赖命令/仅元数据原因，版本/修订/平台变体、features/条件、ABI/材料可消费性；标签页及可固定深链，不自动安装；真实元数据、安全 README 渲染及正反用户流程。
    - [ ] P1 依赖/被依赖与 provenance/Artifacts：分角色和条件、候选/未解析/截断、有界图及表格替代，真实来源 snapshot/checkpoint/原始公开材料/授权证据，不虚构构建、热度、owner、下载量或 ABI 兼容；实际依赖图/API 同源验收。
    - [ ] P0/P1 provider/current-history-target 覆盖、不可变 snapshot、diff、撤回/恢复、状态/错误说明、API/离线说明及 sitemap/canonical/hreflang；真实发布快照数据、部分覆盖、离线缺片、兼容旧入口与 no-JS/键盘测试。
    - [x] P0 网站 fixture 范围：npm/crates.io 风格首页及纵向搜索结果、本机固定 snapshot/筛选/同名跨来源/partial 与 malformed 参数的静态模型和页面源；实际 Node 5/5，草稿完成。仅固定测试资料，真实浏览器未启动、DB/API 与响应式验收仍开放。
    - [x] P0 SnapshotPage UI history/pin transport scoped：原真实 C++ 数据重放 S3→S2→S1、S2固定范围，显式 snapshot 而非 current fallback，旧响应 token取消/分页重置、coverage为各项自行数据；实际 Node3/3+syntax，草稿；非真实 browser overlap/HTTP。
    - [x] P0 SourcePage/SourceDetail UI transport scoped：实际原始 native JSONL + Node3/3，S1 2+2/S2 5，精确 source scope 与 blocked checkpoint、nullable/unknown、缺声明404；same pin 与 no demo fallback，草稿；非真实 HTTP/browser。
    - [x] P0 reverse DependentPage UI transport scoped：真实 native reverse JSONL+注入 Node3/3，明确 selected source target binding 与 ownerReleaseId，S1 A/C 两页 host filter、S2空 coverage unknown、同名不同源区分；无 resolver/安装/fixture 兜底，草稿，非 HTTP/browser。
    - [x] P0 direct DependencyPage UI transport scoped：真实原始 native JSONL + 注入 Node3/3，S1 2+1与 host 筛选、source asserted/unknown/unresolved、空 S2 coverage warning；原 role/condition/group/source/cursor、无 resolver/安装/fixture fallback，草稿，非真实 HTTP/browser/reverse。
    - [x] P0 pinned ReleaseDetail UI transport + actual-response boundary scoped：Node3/3，未修改 C++ App/TestClient 五份原生 JSONL 真实输入（独立 A current、S1 page→detail→versions→release，原 raw stable ID 编码），同 pin/owner、metadata-only、no fallback，无 artifact payload；草稿。注入传输非 socket/browser 联调。
    - [x] P0 pinned ReleasePage UI transport fixture：实际 /versions 合同、原 stable-ID 顺序、同 pin/cursor、真实响应 metadata-only/variant/unknown、可聚焦表格无虚构安装；实际注入 Node3/3 和 syntax，草稿，网络 HTTP/browser 另验。
    - [x] P0 pinned PackageDetail UI API transport fixture：真实 contract 来源限定 deep link、opaque segment、404 快照/包与422覆盖未知区分、同 pin retry，无 fixture fallback/虚构 release；实际注入 Node4/4，草稿；真实 HTTP/browser 待测。
    - [x] P0 包搜索 UI API transport fixture：固定 snapshot 与不透明 cursor、来源限定身份、literal query、取消/刷新、400/409/410/422/503 无 demo fallback；实际 Node 注入传输3/3，草稿；真实 HTTP、页面浏览器/其余路由待测。
    - [x] P0 CurrentSnapshot UI API transport fixture：显式 API mode、同源 GET、schema/coverage/未知值及错误/取消校验，无 demo fallback；实际注入传输 Node 3/3（非真实 HTTP/SQLite/browser），草稿完成。
    - [x] P1 有界依赖/被依赖 UI fixture：明确 synthetic 边、source/role/condition、unknown/unresolved、循环终止与截断，保留原依赖表和可聚焦替代；实际 Node 3/3 插桩，草稿；非生产 DB/API/浏览器。
    - [x] P1 快照历史及来源覆盖 fixture 范围：共享 S1/S2 固定数据，3/4 来源、revision/ABI 变化、partial 与 unknown、固定深链及超限/非法参数，实际 Node 2/2 通过及草稿；实际浏览器、DB/API 与 dependency graph 仍开放。
    - [x] P0 包详情 fixture 范围：source-qualified 固定快照路由、README 双栏、版本/变体/功能/依赖/来源、unknown/未观察/撤回与纯文本边界；本机 Node 9/9（新增4），文档草稿完成。真实 DB/API、SSR、浏览器和部署仍开放。
- [ ] **01.27 CX-Index 数据库与采集发布模型**：01B 主责服务端 SQLite canonical catalog（独立数据库文件），保留本地 SQLite 离线投影索引与既有 cx-package/1、cx-index/1、cx-catalog-publication/1；01.19–23 采集/分片依赖，01A 旧锁与 resolver 消费。
    - [x] P0 SQLite 运行合同：版本化迁移、每连接启用外键、文件数据库读写分离、WAL 读/单写者、可配置有界 busy timeout 与 SQLITE_BUSY、回滚与独立进程关闭重开后的提交持久化；实际当前 DB 全套 13/13（含导入桥 2、独立进程 busy/reopen 2），01B 草稿，无外部 DB daemon；不含崩溃/断电、HTTP。
    - [x] P0 cx-index-db/1 canonical DB 表和迁移：provider/registry/package/version/revision/variant/artifact，稳定外部 ID、原始 comparator/namespace/variant、外键唯一约束及 typed unknown；实际生产 SQLite SQL 与跨 provider 同名、不可比版本及多 ABI 测试通过，01B DB 草稿。旧 index/SQLite read 的同源联调留在 01.29。
    - [x] P0 canonical DB feature/component、原始 dependency clauses/alternatives/role/condition/target，未解析和冲突、显式 alias/provenance，授权与 availability/capability 分离；真实生产 SQL 结构化 fixture（vcpkg port revision、Conan RREV/PREV、conda subdir 等）通过，01B DB 草稿。非实时上游采集。
    - [x] P0 canonical DB source checkpoint/raw observation/coverage/ingest_run/page：current/history/target、时间、失败、断点幂等，partial 保留 last known good；实际生产迁移和真实数据库事务 fixture 通过，01B DB 草稿。真实 canonical 导入桥接和旧 CLI 回放另测。
    - [x] P0 canonical DB snapshot/scope/record delta、withdraw/remove/restore 与唯一 active pointer，真实 SQLite 5 快照事件、事务发布/晚期失败回滚、独立 WAL reader 固定 snapshot、历史不可变、相对 shard 引用建模，01B DB 草稿；真实分片验证/导出及外部发布未做。
    - [x] 离线 SQLite identity projection 修复范围：nested observation identity、旧 v1 read-through、冲突与过期列拒绝、实际写入/查询/事务升级插桩及旧增量回归 3/3，01B 草稿；v18 公开快照联合失败保留，待重新链接，非服务端 canonical 数据库完成。
    - [x] P0/P1 canonical SQLite 生产迁移与查询 scoped：真实 SQLite 3.55.0 9/9，包含迁移顺序错误回滚、外键、实际 FTS5/exact/prefix/keyset、并发事务及只读拒绝；01B DB 草稿。进程重启/busy 见独立运行合同，生产 API/CLI 尚开放。
    - [x] P1 canonical exact feature assertion query scoped：真实 SQLite2/2（unit、独立 SQL trace），S1 A/B/C 与 S2 A/AA/B、大小写 feature 区分、旧 retained 不提升 active；来源 registry/provider/scope/token、enabled/disabled/unknown、固定发布快照与本地结构化 keyset cursor，材料拒绝，01B草稿。非完整 feature inventory、HTTP/CLI/native parity。
    - [x] P1 canonical exact variant ABI assertion query scoped：真实 SQLite2/2（unit、独立 SQL ancestry trace），固定快照 exact ABI-one/two、known-empty/unknown/NULL variant 区分、旧 retained 不提升 active；来源/原始 variant key 与 typed OS/arch、local structured keyset cursor，材料拒绝且不推断兼容性，01B草稿。非 HTTP/CLI/native parity 或完整变体 inventory。
    - [ ] P1 search/reverse/feature/variant 派生索引，exact/prefix/全文与稳定排序 keyset；SQLite 事务增量、gzip/分片导出兼容离线 CLI。实际服务端 SQLite/离线 SQLite/CLI 同源记录、版本/来源/关联系统与分页对照、资源预算/错误边界；不提前做无关基线。
- [ ] **01.28 CX-Index 公开 HTTP API 与 CLI 同源契约**：32A/32B 主责 cx-api/typed Model/OpenAPI，01B 只读查询接口、01A resolver/锁契约。/api/v1 与 cx-catalog-http/1 设计，无公共任意 URL/命令执行入口，未授权不发布。
    - [ ] P0 OpenAPI 3.1/JSON Schema 2020-12 与实际 typed query/response 生成：snapshots/current/manifest、sources/coverage、packages/search/details/versions、releases/variant/artifact/provenance；真实本地 HTTP、CLI、DB、文档同源正负例。
    - [ ] P0 dependencies/dependents/exports/facets/suggestions、snapshot diff/shards 与真实 manifest 引用、snapshot pin、stable opaque cursor+filter/order、预算 limit/depth/nodes，明确 duplicate/stale/partial/unknown；实际分页跨发布、同名/多变体、深度及错误边界。
    - [ ] P0 RFC 9457 结构化错误、400/404/409/410/422/429/503、partial coverage 与 unavailable 区分，ETag/conditional304、不可变 snapshot 与 active 短缓存、只读 DB/scope、输入与资源预算；实际 HTTP status/响应/分页/缓存及失败插桩。
    - [ ] P1 CLI 与 API/SQLite 同身份及 resolver；bounded resolve-preview 仅只读、需要明确 target/config/features/constraint；metadata-only 不下载/改锁/执行，旧 CLI/锁/离线查询兼容。实际查询与可消费/禁止消费正反例和端到端 dogfood。
    - [ ] P2 私有维护端/原生发布、账号权限、显式授权材料与审核作业另行隔离，状态变更审计及回滚；匿名入口只读，外部部署/提交需用户另行授权；本地作用域与权限正反例实际执行。
    - [x] P1 SnapshotDiff contract/native reader scoped：真实 schema11/11，native two TU SDK SQLite link/run PASS，真实发布 parent pair change_event，保留历史未观察不伪删；S2 add AA/C-r2、S3同 stable update，原始 revision/variant/evidence、cursor和非父错误；32B 草稿。App/TestClient 单独见下一项；真实 HTTP 仍未验。
    - [x] P1 SnapshotDiff App/TestClient scoped：真实 v19 normal API archive group 与 frozen SDK 3TU compile/link/run，实际 canonical SQLite 发布/导出/SQL/schema oracle 全部通过；S2 两个 recorded add，S3 before/after exact update，不推断未观察为删除，nonparent422/pin404/from400/stale cursor409，32B 草稿；非真实 HTTP、多跳或全事件。
    - [x] P0 SQLite SnapshotPage scoped：真实 reader/route/TestClient 三 TU compile/link，实际 canonical S1→S2→S3 发布 parent lineage、固定旧 pin、每项真实时间/coverage、2+1分页；未发布 S4、独立 U1 与错误 pin/cursor 拒绝，32B 草稿；非长4096边界独立验收、manifest/HTTP。
    - [x] P0 SQLite SourcePage/SourceDetail scoped：真实三 TU 原生 App/TestClient + canonical importer/SQL checkpoint/coverage/export/schema，S1四/S2五来源，blocked 独立 scope保留真实 checkpoint、精确 pin/分页、null counts/locator与 unknown，缺声明范围404及400/409；32B 草稿。非全球完整性/真实 HTTP。
    - [x] P1 SourceDetail 独立 pinned ETag scoped：真实新 reader/route/unit 3TU SDK 编译/链接、App/TestClient７个条件响应，旧 S1 pin304空体/不同来源或快照200/新pin304/unpinned200 no-store/非法400/缺快照404，九条真实 scope SQL/export/schema；32B 草稿。非网络HTTP/全服务。
    - [x] P1 ReleaseDetail exact pinned conditional scoped：真实 SDK3TU/phase09 API archive、实际 canonical S1–S3 SQL/export/schema及 TestClient 8条件；opaque slash/% ID一次解码、他variant/同ID新checkpoint200、新pin304空体、unpinned与历史 partial422/scoped404/malformed400 no-store/no ETag，32B草稿。非真实网络/全部API。
    - [x] P0 SQLite Reverse DependentPage scoped：真实三 TU/原生 archive/实际 TestClient+trusted structured source bound fact SQL/export/schema，S1两条明确 B binding、同名 unresolved/ambiguous 不算边、S2历史 owner 排除、role/cursor 错误和 coverage warning；直接 dependency projector 实际回归2/2，32B 草稿。非完整解析器/反向覆盖/真实 HTTP。
    - [x] P0 SQLite Direct DependencyPage scoped：真实 native reader/route/TestClient 三 TU、canonical trusted structured facts / published_dependency_facts SQL/Schema oracle 实测通过；分组/条件/role/raw target binding 或 unresolved/unknown、固定 keyset/role scope、空集合明确 coverage unknown、历史排除，32B 草稿。非自动 importer 依赖提取/reverse/resolve/真实 HTTP。
    - [x] P0 SQLite exact ReleaseDetail scoped：真实 reader/route/TestClient 三 TU 编译链接实际通过，真实 canonical importer/export/schema、五个 raw stable ID/编码及 checkpoint，S2 partial422/S3 complete scoped404、历史隔离、bad query400；直接受影响 ReleasePage 真实回归通过，32B 草稿；非 artifact payload/完整 API/network HTTP。
    - [x] P0 SQLite ReleasePage scoped：真实 3 TU SDK 编译、原生 API archive 链接、App/TestClient + canonical importer/export/schema oracle；S1 2+1版本/变体、S2 C-r2 active，历史三条保留但不提升；稳定 native ID keyset、明确 null/unknown 与 metadata-only、400/409/422，32B 草稿。非 release detail/provider comparator/真实网络 HTTP。
    - [x] P0 SQLite exact PackageDetail scoped：真实 native reader/route/TestClient 三 TU 编译链接运行，实际 S1–S4 canonical importer/export schema oracle，同名来源精确身份、partial 未观察422、完整当前范围未观察404、历史保留、missing snapshot404及参数400；32B 草稿。非 ReleasePage/版本变体/cache/真实网络 HTTP。
    - [x] P0 SQLite current/packages 实际 App/TestClient 进程内路由 scoped：真实新 route/reader 四 TU 编译与实际同 profile CX API 静态组件链接，canonical importer/export fixture、200/304/400 与固定分页两组2/2；错误 fixture query API 修正并保留原失败，32B 草稿。非真实 socket HTTP/浏览器/全服务。
    - [x] P0 SQLite current GET repeated If-None-Match scoped：真实 SDK 3TU compile/link，phase09 API/TestClient+canonical 发布，8个条件请求（重复字段第二匹配/弱比较/list/wildcard、空体304同ETag/策略、非法400/no-store、A→B旧tag200新etag），原固定A保留；32B草稿。非网络HTTP或所有资源缓存。
    - [x] P0 SQLite 原生只读 adapter scoped：实际 CXC SDK 编译/链接、current 与 packages 真实生产迁移/导入/导出 reader 2/2；A→B pinned、S1→S2 keyset、同名来源身份、历史 C-r1 排除及 cursor 负例，32B 草稿；非 App/HTTP/full P0。
    - [x] P0 SQLite API 持久层契约 fixture：OpenAPI 扩展、只读连接/固定 snapshot 与原子发布合同、实际 Python/jsonschema 10/10；独立真实 SQLite WAL 双连接观察 A→B、C 回滚及禁止只读写入通过，32B 草稿；非生产 migration/adapter/HTTP 联调。
    - [x] P0 API 契约源码范围：真实本地 Python/jsonschema 9/9 通过 generated OpenAPI/Schema 与正反 fixtures（含实际未知时间 nullable 合同），涵盖 manifest/shards、直接依赖及 facet/suggestions；文档草稿完成。仅静态协议契约，不代表 DB/HTTP/真实 cursor 验收。
- [ ] **01.29 CX-Index 真实联调、离线分发、文档和 CI**：01B/01A/32A/32B/05A/05B/04B 按数据库→API→页面/CLI→实际发布候选的真实依赖推进；源/测试/插桩和草稿可先就绪，完成门槛不降低。
    - [x] 本机 Luna 离线目录文档/contract scoped：真实 stdlib 原始记录 membership 与 partition 2/2，先前 raw 顺序与 reader 预期不同的失败已修复，云端集成复跑通过；未验真实 reader 排序或网络。
    - [x] P0 canonical native-shaped Conda 文件 artifact scoped：真实 SQLite5/5（unit、独立 SQL ancestry/export trace、直接回归3）；两个快照三种文件格式/subdir 精确身份，source-emitted build/nullable size、未知 package revision、无材料 locator 且 denied；冲突原始坐标或证据回滚，旧 NULL artifact 身份不重写，01B草稿。固定本地 fixture，非 native executable/上游/HTTP/installer parity。
    - [x] P0 canonical 原始 native-shaped Conda 显式移除/恢复 scoped：真实 SQLite 固定 A/B/C/D、同 filename 不同 subdir 保留，重复删除去重，真实重新观察恢复，checkpoint/evidence/path负例与事务回滚、pinned export active only，2/2，01B 草稿；非真实上游、推断全量撤回/HTTP。
    - [x] P0 canonical native cx-index/1 明确 yank/restore scoped：真实 v18 native-index→SQLite A/B/C/D，source-qualified stable ID、明确 yanked FLAG 与真实观察、重复去重、历史保留和 pinned active export；相互矛盾/缺失证据事务回滚，真实 4/4，01B 草稿；非真实上游或 HTTP。
    - [x] P0 canonical 空来源 scoped：真实 SQLite3.55.0 2/2，source declaration raw_document/page 且 zero observations/search，complete/unknown 范围区分、token 冲突事务回滚、5个独立 receipt/checkpoint SQL trace、导出不推断全局完整。01B 草稿；非真实上游/HTTP/CLI。
    - [x] P0 canonical 显式 current/history/target coverageDimensions scoped：真实 SQLite4/4，三维 typed 状态/范围/计数/problem、重复 token 冲突回滚、独立9行SQL trace、固定导出和新数据库重新导入；缺失未知，不推断历史/目标或上游完整，01B 草稿。
    - [x] P1 canonical exact source-scope export scoped：实际 SQLite3/3含直接 SQL和普通 Python CLI，S1 C-r1/S2 C-r2+旧 retained、排除同 provider/registry 其他 scope，missing/no pin/row-budget 拒绝、current pointer 不变；01B草稿；非 external native shard/offline parity/HTTP。
    - [x] P0 canonical metadata-only envelope scoped：实际 SQLite5/5（unit、独立 SQL/pinned export trace 与3回归）；已知多层 CX flags 必须为 bool 并一致，缺省 legacy 兼容，原始上游 opaque metadata 保留，矛盾 candidate 回滚，material_authorization 仍拒绝；01B 草稿。非授权/安装或历史改写。
    - [x] P0 canonical 非空来源 provenance scoped：实际 SQLite7/7（unit+独立 SQL/export trace+5回归）；来源声明与页面/观察分开，same token 冲突 snapshot ID拒绝，S2 retained-only 保留原始声明/快照身份且未提升 active，旧无声明才派生；材料仍拒绝，01B草稿。非真实上游、HTTP或native parity。
    - [x] P0 canonical 自动依赖入库 scoped：真实 SQLite importer 识别支持的 native-shaped feature/component/依赖 list、原 host/约束/条件/feature intent、source unresolved；不支持 raw 保留并标 partial，view-import/2 与旧 sealed v1 分离。单元、独立 SQL published trace/失败回滚及直接旧 ingest/export 回归5/5，01B 草稿；固定本地资料，非真实上游/网络/完整解析器。
    - [x] P0 native collector→canonical adapter unit scoped：inputScopeOnly/completeForInput 不提升全源覆盖，精确 source token/owner 与 resolver 权限拒绝，实际 synthetic unit1/1 及草稿；真实官方 vcpkg 固定元数据下载503，入口联合验收保持开放。
    - [x] P0 canonical 导入/发布桥接 scoped：共享 S1/S2 真实 SQLite 迁移与导入，2/2（含独立只读 WAL transaction），S1 读固定、S2 A/AA/B/C-r2、历史 C-r1 保留未观察，ABI/source 变化、材料拒绝、错误回滚且无推断撤回；01B 草稿完成，HTTP 与实际 CLI/offline 联调待完成。
    - [ ] P0 两个真实可重放快照实际入库，条件依赖/来源冲突/同名/withdraw-restored/partial/read-before-publish 测试；服务端 canonical SQLite 与旧本机 SQLite、CLI 列表/详情/精确版本/权限一致，独立数据库事务及 HTTP 事件插桩。
    - [ ] P0 实际浏览器访问真实本地后端/DB，搜索→包→版本/variant→依赖→来源/快照，metadata-only 拒绝安装、partial/404 区分、320px 移动端和无 JS、键盘与文档示例；不把 mock 或静态 demo 当联合完成。
    - [x] P1 canonical→本地 gzip 发布桥接 scoped：真实 SQLite 导出固定 S1/S2 3/4 条 active，历史 C-r1 与覆盖保留，实际 v18 publisher 生成 manifest/gzip shard、固定 native search/detail 验证 ABI/source，2/2；01B 草稿。离线 SQLite 精确查询 v19、网站/HTTP 仍开放。
    - [ ] P1 实际发布候选的 manifest/metadata 分片/离线静态站，固定 snapshot 的 CLI 离线搜索与 deep link、缺片 partial、供应方覆盖状态和双语 API/手册；只在真实本机网络/文件隔离中测，不启动外部未授权发布。
    - [ ] P1 CX 自身 CI dogfood：真实 cx 编译服务/查询组件、cx test、前端本地浏览器测试、服务端与离线 SQLite fixtures、typed OpenAPI references、快照发布事务与并发回归，保存实际运行证据；先功能后资源/性能优化。

## 02　原生 Windows 版 CX
- [x] 02B：Windows 安装 selector 重复 scalar option 拒绝（包括相同值），opaque 值与 --json 诊断保留，实际 Linux host 2 正9负（02B草稿）；非 PowerShell/Windows 实际安装，不做 hash 校验。
- [x] 02B：Windows 安装器参数规划实际 Linux host 6 正7负及结构化冲突诊断测试通过（`tests/windows_install_selector_plan.cpp`、02B 草稿），拒绝冲突 rollback/uninstall/purge 组合；不代表真实 Windows 安装/升级/回退/卸载。
- [x] 02A：纯 Windows UTF-16 argv planner 空参数/空格/引号/斜杠/元字符、UTF-16 长度与空 exe/NUL 检查，实际 Linux host C++23 模型测试通过（`tests/windows_command_line_model.cpp`，`docs/drafts/02A.md`）。真实 Windows CreateProcessW、命令行及平台集成仍待。

执行安排　active · 复用现有 UCRT64 与 CXC 前缀，构建并运行当前原生 Windows 版本。

- [ ] **02.1** 提供 x64、UCRT 和原生进程执行，支持 Windows 路径、依赖缓存、离线用户项目和 PowerShell 使用。
- [ ] **02.2** 使用原生 Windows 可执行文件验证构建、JSON、迁移、Strict 和双代自举的已有用例。
- [ ] **02.3** 在最新发行包上回放 Linux 对应用例，逐条记录平台差异、跳过原因和 Windows 专用功能，修复影响实际项目的差异。

    - [ ] 功能源码：Windows x64 GNU 构建完整 CX、自有 CXLSP/CXTSP/CXDAP/CXDBG/CXLINT/CXFMT 正常产品，七项实际产品集成通过。

    - [ ] 功能源代码：Windows 源码补齐原生宽字符长路径、文件状态/创建/删除的 error_code 重载和同卷原子替换式 rename；保留 reparse 边界。
- [x] **02.4** 原生构建当前 CX 源码，修复 Windows HANDLE 路径封装的错误码重载；运行 132 次 JSON、统一注册表与目录、4 项用户核心用例和 8 项 Win32/COFF/sanitizer 用例。默认 Strict 和 unsafe 逃生舱实际编译运行；旧 CXC 的完整 Strict 缺口明确保留。
- [x] **02.5** 生成包含当前 GNU 前端能力及标准库补丁的完整 Windows CXC SDK，修复旧安装树摘要不一致。原生通过 922 项 safety、290 项 hosted、156 项 optional、39 项诊断事实及 CX 101 项 Strict；封存并在中文空格路径解包，以无开发工具 PATH 完成最激进 C++29、Strict 的离线编译运行和负例拒绝。该归档是 CXC SDK，CX 联合分发另行验收。

长路径源码增量　原生宽字符目录枚举和逻辑路径保留已进入源码，四个根的离线恢复、校验和再导出通过。GNU 链接依赖文件已改用原生扩展绝对路径，根路径 225 字符、工作目录 248 字符的冷构建、运行、缓存和变更重链接通过；源码缓存路径覆盖 324 字符，暂存路径覆盖 354 字符。该后续增量只重编 link.cpp 并重新链接，02.3 的完整范围继续未勾选。见 [Windows 验收](CX/docs/windows.md#2026-12-22-长路径源码增量)。

核对入口　[Windows 指南](CX/docs/windows.md) · [原生测试](CX/tests/windows.py) · [包目录](CX/tests/windows_catalog.py)

## 03　CXC、cppgm 与 C++29
- [x] 03A：P0848 inherited all-deleted copy/move native call ABI indirect/sret vs direct eligible，真实两 CXC TU 与 host scalar runner 实际通过，explicit copy 拒绝；GCC class ABI 不兼容不验收（03A草稿）。
- [x] 03A：C++20 enclosing implicit copy/move eligible set 非空统一属性，actual native relink、继承 empty/ordinary controls 与 prior copy/dtor 两回归全部通过（03A草稿），pre20 不变。
- [x] 03A：C++20 implicit enclosing deleted destructor from constrained subobject 排除 trivially copyable，实际 native relink、base/member/array 与普通控制及 prior copy existence 均 exit0（03A草稿），非完整 macro。
- [x] 03A：P0848 选中 constrained base/member copy/assignment 传播 enclosing implicit operation trivial/nontrivial，真实 traits/ELF payload、2 copy/2 assign 与 selected deleted 负例通过（03A草稿）。
- [x] 03A：P0848 constrained union prospective destructor 选择、trivial/copyable 与 nontrivial variant deletion，真实 native ELF 清理运行+硬负例通过（03A草稿），非完整 macro。
- [x] 03A：outer friend constraint 经 class static constexpr member initializer 直接外围依赖，实际 native relink、新 CLI 三负例与 prior expression regression 通过（03A草稿）；传递/qualified/inherited 尚待。
- [x] 03A：CXC immediate overlapping empty member 修复，真实 native relink、最小标量回归和真实 packaged SDK span typed facts/LowIR/runtime/负例通过（CXC 03A 草稿）；无全量 Concepts macro 声明。
- [x] 03A：CXC 非模板运算符 viability 复用约束 gate，真实 C++20 独立 operator 正负例及 packaged C++23 std::pair reference proxy 运行通过；CXC 03A 草稿，非全量 Concepts macro。
- [x] 03A：CXC C++23 different-cv mixed-ref member overload correspondence，真实新 native language 正负/constexpr/runtime PASS；实际 SDK ranges 后续 typename 阻塞保持 pending，CXC 03A 草稿。
- [x] 03A：CXC nested out-of-class class-body owner-specifier 隔离，真实 C++20/23 dependent alias 正负和真实 packaged C++23 ranges bounded iota native runtime 通过；CXC 03A 草稿，非完整 ranges/feature macro。
- [x] 03A：friend-introduced constrained class template 复用原 lexical bindings 重映射，真实 language single/pack before/after 正负及 native runtime通过；SDK zip 下一 static assert 仍 pending，CXC03A草稿，非完整 ranges。
- [x] 03A：CXC declared conditional explicit deduction guide AST/parse/CTAD copy-init filter，真实新 native 条件构造/转换与 declared guide 正负回归通过（CXC03A草稿）；synthesized/macro及 SDK zip 仍 pending。
- [x] 03A：CXC synthesized conditional explicit guides 保留 lexical class/ctor depth/converting filter，实际新 native synthesized/declared/ctor/conversion 3 fixture正负通过（CXC03A草稿）；macro/SDK zip独立 pending。
- [x] 03A：CXC conditional explicit immediate-context substitution failure 保留 SFINAE 与 viable fallback，真实新 native substitution+prior synthesized/declared/ctor-conversion 四 fixture 通过，CXC03A草稿；macro/SDK zip 独立 pending。
- [x] 03A：真实 P0892 语言前置回归后标准 __cpp_conditional_explicit=201806L C++20+，actual macro dialect & copy-list tests PASS；独立真实 C++23 SDK bounded ranges zip native runtime PASS（CXC03A草稿），Concepts201907L保持，非完整 ranges 声明。
- [x] 03A：CXC ordered structural constraints equivalence 左结构不同即不形成无关 suffix alias key，真实新 native语言与实际 packaged SDK C++23 filter/transform bounded runtime PASS（CXC03A草稿），非全 subsumption/ranges。
- [x] 03A：CXC dependent requires original scope 与非依赖 bare variable-template hard diagnostic，真实新 language fixture正负/runtime及 packaged SDK C++23 bounded take/drop PASS（CXC03A草稿），非完整 Concepts/ranges。
- [x] 03A：真实 CXC packaged C++23 SDK bounded reverse 和 enumerate 两独立 native constexpr/runtime fixture 正负通过（CXC03A草稿），mutation/index/empty/composition exact，非全 ranges。
- [x] 03A：真实 packaged C++23 SDK bounded chunk view constexpr/native runtime PASS，groups2/2/1、mutation/oversize/empty/invalid scalar controls，CXC03A草稿，非完整 ranges。
- [x] 03A：真实 C++20 ordinary/conditional explicit copy 构造 direct/list、explicit(false) 隐式、constexpr/native、禁止 true/ordinary explicit copy实际通过（CXC03A草稿），非 CWG3234 eligibility/triviality。
- [x] 03A：真实 SDK filesystem UTF8/UTF32 合法 scalar 2/3/4 byte exact roundtrip 与错误 input type 拒绝，实际 SDK libstdc++ native PASS（CXC03A草稿），非 malformed/locale/OS 编码。
- [x] 03A：真实 C++23 SDK filesystem lexical path normalize/relative/components/composition/empty，实际 SDK libstdc++ native 与非法 constructor 拒绝通过（CXC03A草稿），非文件 IO/平台覆盖。
- [x] 03A：真实 C++23 SDK asinh/acosh/atanh finite 合法域 float/double/integral、参考值、回环与错误类型实际 native/libm 通过（CXC03A草稿），非 constexpr/long double/special value。
- [x] 03A：真实 C++23 SDK cmath ilogb finite nonzero float/double/int 重载、符号对称性、负指数、错误类型实际 native/libm 通过（CXC03A草稿），非 special/subnormal/long double 或 constexpr。
- [x] 03A：真实 C++23 SDK bounded stride，非整除步长、随机访问、选中可变引用、超长步幅/空范围、constexpr/native 和非法输入实际通过（CXC03A草稿）。
- [x] 03A：真实 C++23 SDK bounded chunk_by，谓词分组、反向迭代、可变引用、单元素/空、constexpr/native、非法输入实际通过（CXC03A草稿）。
- [x] 03A：真实 C++23 SDK bounded repeat 与 unbounded 经有限 take，size/reference、空范围、constexpr/native、非法 count 实际通过（CXC03A草稿）；非全库。
- [x] 03A：真实 C++23 SDK bounded adjacent_transform，值与引用返回、懒求值及原地 mutation、空范围与非法 callable/range 实际通过（CXC03A草稿），非完整 ranges。
- [x] 03A：真实 C++23 SDK bounded views::adjacent<2/3/5> 重叠窗口、可变引用、短/空范围、constexpr/native、无效 scalar 拒绝通过（CXC03A草稿），非全库/macro。
- [x] 03A：真实 C++23 SDK optional monadic transform/and_then/or_else callback laziness,const lvalue,constexpr/native与无效非optional负例通过（CXC03A草稿），非全库/macro。
- [x] 03A：outer friend decltype/value expression placeholder 按原定义 scope direct names，实际 native relink、四负例、own/fixed 正例及 prior dependent-member 回归通过（03A草稿）；一般传递映射仍待。
- [x] 03A：outer constrained friend dependent member qualifier T::type/Box<T>::type/nested 身份识别，实际 native relink、四精确负例及 prior class arguments 回归通过（03A草稿）；dependent expression/decltype 尚待。
- [x] 03A：outer friend class-template type arguments alias/parameter/nested/packs 识别外围依赖，实际 native relink、CLI 正负与 prior indirect 回归均 exit0（03A草稿）；value/decltype 尚待。
- [x] 03A：outer friend constrained sizeof... parameter-pack 依赖识别，实际 native header rebuild/CLI 正负及 prior indirect friend 回归 exit0（03A草稿），非完整 Concepts。
- [x] 03A：indirect outer friend constraint alias/parameter canonical enclosing type 与 pointer/ref/array，实际 native relink、四负例及 prior direct friend 回归均通过（03A草稿）；其他间接依赖图仍待。
- [x] 03A：direct outer-dependent friend function template 的 trailing/head/constrained parameter 必须定义，实际 native relink、新 CLI 正负及 prior friend 回归均 exit0（03A草稿）；间接依赖/sizeof-pack 仍待。
- [x] 03A：non-template friend trailing requires 必须 definition，与约束满足无关，实际 native relink/CLI 三负例、有效 hidden ADL/template friend 宿主运行通过（03A草稿）；外层依赖 own-template friend 仍待。
- [x] 03A：implicit virtual override/derived virtual destructor 禁 trailing requires，实际 native relink、六精确负例与有效宿主运行、prior prospective destructor 回归均 exit0（03A草稿）；非完整 Concepts。
- [x] 03A：C++20 unevaluated class ellipsis 的 copy/selected destructor access/deletion 与无 ODR body demand，实际 native relink、新 CLI 正负及先前 ellipsis access 回归均 exit0（03A草稿），非通用 ABI/完整 macro。
- [x] 03A：任意 constrained special member 的 trivially copyable 要非空 eligible copy/move set，实际 native relink、空集合/有效控制 CLI 与 selected deleted dtor/copy eligibility 两回归均 exit0（03A草稿），非完整 Concepts。
- [x] 03A：P0848 selected deleted constrained prospective destructor 排除 trivially copyable，实际 native relink、新 CLI 安全宿主及负例、prior constrained copy eligibility 与 prospective destructor 回归均 exit0（03A草稿），非完整 Concepts。
- [x] 03A：requires-expression 已知空包非法一元 fold 按 substitution false，实际 native rebuild、真实 CLI 正负和安全宿主运行通过；C++20 normalization/subsumption 另有 8 精确重载/3 歧义负例真实 native ELF 通过（03A草稿），非完整 feature macro。
- [x] 03A：named constrained member explicit instantiation 唯一满足签名、互斥 body、两 TU extern 与 unsatisfied 正负例，实际 native relink 和 prior class 回归 exit0（03A草稿）；multiple satisfied 明确暂不支持，不宣称标准非法或完整 Concepts。
- [x] 03A：约束 class explicit instantiation 只实例化满足约束的直接非模板成员，实际 native relink、精确 LowIR 与宿主计数、selected invalid 拒绝和既有 prospective destructor 回归均 exit0（03A草稿）；非 extern/named explicit/full Concepts。
- [x] 03A：P0848 constrained noneligible first-defaulted default ctor deletion，实际 native relink、真实 instantiated graph 两顺序/不同默认参数/stronger deleted controls 与既有 eligible trait 原生回归均通过，03A草稿；非完整 Concepts202002。
- [x] 03A：P0848 非选中 defaulted prospective destructor deletion，实际 native CXC rebuild 与真实 SyntaxUnit/Analyzer graph flags 两顺序/条件/删除控制测试 exit 0，源码与草稿。
- [x] 03A：evaluated ellipsis selected destructor access/deletion，真实 native CXC relink、宿主有效控制及 private/deleted 负例 CLI exit 0，03A草稿。
- [x] 03A：evaluated ellipsis caller temporary cleanup，真实 native CXC relink、lvalue/prvalue/函数指针、trivial/nontrivial 及 host throw unwind 清理计数 CLI exit 0，03A草稿；非通用 varargs ABI/完整 Concepts202002。
- [x] 03A：P0848 eligible default-constructor 类属性与表达式重载歧义区分，实际 native CXC 重新编译及对应 CLI 回归 exit 0（ELIGIBLE_DEFAULT_TRAIT_PASS），有效宿主运行、约束/删除负例与 03A 草稿完成；不宣称完整 Concepts202002/expected。
- [x] 03A：P0848 prospective destructor named/class explicit instantiation，真实 native CXC 强弱约束/两声明顺序精确 LowIR call，selected-invalid 拒绝、unselected body 不实例化及有效宿主 ELF 析构计数通过（CXC `native_prospective_destructor_instantiation_cli.py`、03A草稿）；其余条件成员实例化/Concepts202002仍待。
- [x] 03A：[class.temporary] constrained eligible trivial copy/move，真实新 CXC native LowIR direct/indirect 参、direct/sret 返回、不同参数负例及实际 host ELF 运行通过（CXC `native_constrained_copy_call_cli.py`、03A草稿）；非 full ABI/variadic/Concepts202002/expected。
- [x] 03A：P0848 ineligible first-defaulted constrained copy/move 特殊成员 deletion，真实 native CXC 析构/赋值安全 runtime、copy deleted、defaulted-deleted move 按标准 ignored/no target、explicit deleted 精确诊断以及前两组 copy/default 回归均实际通过（CXC `native_ineligible_defaulted_copy_move_cli.py`、03A草稿）。全 Concepts202002/expected/ABI 仍待。
- [x] 03A：C++20 constrained non-template default constructor 选择，真实新版 CXC 两顺序、trait/init、named concept 胜出、模板 fallback、实际 ELF host runtime 及无/歧义/deleted 负例通过（CXC `native_constrained_default_constructor_cli.py`、03A草稿）；全 Concepts202002/expected仍待。
- [x] 03A：P0848R3/CWG2595 constrained special-member trivially_copyable eligibility 范围，实际 CXC rank/order、不同参数、deleted blocker、move/assign trait 控制、有效 ELF host runtime 和负例通过（CXC `native_constrained_copy_eligibility_cli.py`、03A草稿）。其余 default/implicit deletion/ABI/Concepts202002仍待。
- [x] 03A：P0848R3 prospective destructor 可行约束选择与较严格 concept 胜出、两声明顺序、宿主 ELF 实际析构清理、无/歧义/deleted 负例均真实 CXC 测试通过（CXC `native_prospective_destructor_cli.py`、03A草稿）；其他 copy/move eligibility/Concepts202002/expected 未验收。
- [x] 03A：真实 CXC 原生 C++29/POSIX2008 profile SDK <variant> 编译事实：size/alternatives、get 引用返回、index 精确 span，越界 alternative 真 SDK static_assert 拒绝；CXC `editor_variant_sdk_cli.py` 与03A草稿。<expected> 真 Concepts 202002 gate 仍开。

执行安排　active · 从真实 CXC 源基线复用独立标准库及运行时能力补丁，进行实际正反编译。

组件约定　CXC 同时拥有标准 C++ 编译能力和内建 Cpp2 转译前端；cppfront 源码、支持头文件、版本及许可随 CXC 管理，纳入 12.5–12.8 的构建与发行验收。

- [ ] **03.1** 保留 cppgm 的 GitHub fork 关系，以 CXC 作为默认驱动，区分 cppgm 原生后端和经修改的 GNU 托管前端。
- [ ] **03.2** 提供 C++29 实验配置及反射、契约、模式匹配等特性的独立编译样例。保留 C++23 和 C++26 回归。
- [ ] **03.3** 按工作草案与实验提案分别跟踪语言、库、ABI 和负向用例。补齐缺失语义并区分后端支持，不能以接受 `-std=c++29` 代替符合性。

    - [ ] 功能源码：Linux x86-64 从本项目源集编译原生 CXC/C++29 工具，实际生成并检查 x86-64/AArch64 ELF，内建 Cpp2 翻译、源映射和标量执行通过。

    - [x] 功能源码：真实原生 CXC 全量前端与后端产品在普通 C++29 源文件上生成 Linux x86-64/AArch64 ELF 对象；C++29 与 C23 实际解释执行以及编辑器事实 CLI 三项端到端测试通过。

    - [ ] 功能源码：CXC 自有 ranges concat_view 输入/前向迭代、可选 sized 与 const view、非 common sentinel、空范围和拥有型范围，通过标准接口导出。

    - [x] 功能源码：C++23/26 范围查询及 expected、数值库的自有实现新增 4 项 SDK 编译/运行测试，SDK 模块现为 10/10 通过。

    - [x] 功能源码：CXC 原生 ranges adjacent_transform（相邻二项）与有限 repeat_view、整数/浮点 midpoint；三个模块单元测试通过。

    - [ ] 功能源码：原生 SDK std::mdspan 子视图、full_extent 和半开区间选择，以及 cx::polymorphic 动态拥有值语义，接入普通 mdspan/memory 头和独立源单元。

    - [ ] 功能源码：CXC 自有标准头与 std 模块新增 complex/random/function_ref/copyable_function/generator/indirect/valarray/any/spanstream/bit/format/linalg/hive/numbers，并登记独立、模块及错误路径单测源码；尚有未实现的标准能力与目标覆盖。

    - [ ] 功能源码：原生 SDK 标准流 ios/streambuf/istream/ostream/sstream/iostream/iomanip、complex/random/function_ref/copyable_function/generator/indirect/valarray 和标准头/模块/单元源码，native FILE 的真实 fstream 文件流读写/定位/所有权及单元。

    - [ ] 功能源码：native std::list/forward_list 自有节点容器，迭代/节点寿命/splice/稳定排序/merge、标准头模块及 SDK 单元源码。

    - [ ] 功能源码：自有 SDK stack、queue、priority_queue 容器适配器复用 deque/vector/heap 算法，范围构造、push_range、allocator 组合、模块和标准头及六组 SDK 单元源码。

    - [ ] 功能源码：自有 C++26 inplace_vector<T,N> 固定容量对象内连续存储、元素寿命、插入/删除/范围操作、N=0 专门实现与 try_* 的 optional<T&> 借用语义，标准头/std 模块及 SDK 单元测试源码。

    - [ ] 功能源码：自有 SDK native std::bitset<N> 固定容量、constexpr 位代理/修改、跨 word 位移、文本和整数转换、公开标准头/std 模块和 SDK 单元测试源码。

    - [ ] 功能源码：自有 SDK 的 C++23 flat_set/flat_map 初版采用有序唯一存储、随机访问代理、透明二分查询、插入/赋值/删除、extract/replace、公开头和 std 模块，附单元测试源码。

    - [ ] 功能源码：自有 C++23 std::mdspan、extents/dextents、layout_right/left/stride、default_accessor 与多维借用视图的原生头/模块、SDK 单元源码。

    - [ ] 功能源码：自有 std::pmr pool_options、unsynchronized_pool_resource、synchronized_pool_resource 已实现实际 upstream chunks/free-list、release、过对齐分配及跨线程归还，SDK 单元源码。

    - [ ] 功能源码：自有 std::pmr memory_resource、default/new-delete/null resource、polymorphic_allocator、monotonic_buffer_resource 已接原生 SDK 头/模块，包含拥有与对齐、上游资源及释放单元源码。

    - [ ] 功能源码：自有 SDK 已新增 packaged_task、async/launch、latch/barrier、timed/recursive mutex、stop_source/token/callback、jthread 及 condition_variable_any 协作停止的真实头/模块入口与 SDK 单元源码。
- [ ] **03.4** 复用真实源码基线上的 `any_view` 约束与构造修复、`latch/barrier` 运行库实现，实际编译和运行正反例；将 ranges 纳入可检查库存，官方重建标准头和运行库，并封存、解包复验独立 SDK。该增量不代表全 C++29 或新 GNU 前端。

- [ ] **03.5** 优化 CXC 编译任意 C++ 用户程序的速度，联合 01.24 和 07；覆盖正常 C++23/26/29 及实际支持目标，不局限自举。参见 [研究与阶段分工](docs/compile-performance-roadmap.zh.md)，CXC 仓 docs/performance/user-project-compilation-roadmap.md。
    - [ ] P0 03A 产生真实预处理/header/module 依赖和公共材料事实，兼容 P1689 等已有格式；宏/目录及生成物变化准确，重用合法，缺证保守。
    - [ ] P0 03A/03B/07A 结构化 compile phase time、任务/内存观察接入 CX；预处理、语法、名称/类型/模板、constexpr、模块、LowIR、优化、代码生成和对象。
    - [ ] P1 03A 避免重复 token/解析/查找、canonical type、真实上下文下的模板实例化/约束/constexpr；保留宏/ADL/可见性/实例化边界及实际诊断。
    - [ ] P1 03A/03B PCH/模块前端材料序列化和按需载入；对象/公共 BMI 分离，后端支持时单次编译并产出，私有实现体修改非级联、有影响的导出模板/inline/constexpr/约束/ABI 必须失效。
    - [ ] P1 03B/07A/25A typed AST、LowIR、分析/pass、对象写入和后端真实热点提速；减少重复 lowering、解析和文本 I/O，不暗降优化级别/语义/代码质量。
    - [ ] P1 07A/20B 快速兼容链接器选择和正确链接缓存；P2 07A 支持可用增量链接与并行 LTO 后端复用，保持 release 语义。
    - [ ] P2 03A/03B/01A CXC worker 在具有隔离、内存预算、明确失效与非驻留回退时按收益启用；P3 25A/25B GPU 仅在 CPU 功能成熟、实际可测端到端收益且用户允许时用于适用批量，不要求 GPU 才能编译普通 C++。
    - [ ] 03A/B/07A 和 04B 联合验收真实 C++ 工程每阶段与端到端编译/链接时间、峰值内存及正确性；不以宿主自举、已有历史或未实测数字替代普通用户工程，不建立无关基线。

核对入口　[CXC](https://github.com/trotsky1997/CXC) · [上游 cppgm](https://github.com/vishvananda/cppgm) · [编译器样例](https://github.com/trotsky1997/CXC/tree/HEAD/sdk/tests)

## 04　用 CX 和 CXC 自举并发布
- [x] 04B：core registry 与 CLI runner main 两额外 native members 真实自举 v7 C++29 offline 各1 PASS，30-command plan metadata actual（04B/31A/31B草稿）；非全30重跑。
- [x] 04B/31B：新增 JSONL/event listener 及 JSON/JUnit report native CI 成员，实际 v8 自举 CX offline 两 package 均通过，JSONL 8 inner case、0 failed/0 skipped，metadata 32 命令计划验证通过；04B/31B 草稿。非整个扩展计划一次重跑或远程 CI。
- [x] 04B/30A/30B：StreamSink 任意 stream callback 异常归一 typed I/O error，async cancel barrier native CI 成员；实际 v8 offline 两包各 1 pass/0 failed/0 skipped，34-command metadata 通过（04B/30A/30B草稿）；非完整计划一次重跑。
- [x] 04B/18A/18B：core buffer ownership 与 app argument contract 两 native CI 成员，实际自举 v8 C++29 offline 各 1 pass/0 failed/0 skipped；36-command metadata 与三草稿齐备，不是整套一次重跑或 Strict 全能力。
- [x] 04B/16B/32B：重复 API query owning/解码、Capnp model field ordinal/重复/缺口/别名冲突两 native CI 成员，真实自举 v8 C++29 offline 各1 pass/0 fail/skip，38-command metadata 与草稿通过；非 wire/RPC 全验收。
- [x] 04B/29A/33B：IPC request 生命周期状态及 analyzer phi-edge selector native CI 两成员，真实自举 v8 C++29 offline 各1 pass/0 failed/skip、40-command metadata 与草稿通过；非真实 socket 或全 producer 验收。
- [x] 04B：property cancellation 与 workspace reports 两新增 native tests 用真实 v7 C++29 offline 各1 PASS/0 fail/skip，27-command plan metadata actual（04B/31A/31B草稿）；非全部27重跑/远程。
- [x] 04B：named-label/parallel listener/named-link metadata 三新 C++29 native members 在真实 selfbuilt v7 的隔离当前源实跑各1 PASS，0 failed/skipped；25-command plan metadata actual（04B/31A/01A草稿）；非全部25重跑或远程。
- [x] 04B：temporary lifecycle/parallel filter snapshot/grouped cancellation 三新增 native members 真实自举 v7 CX 隔离 C++29 offline 3/3、无失败，22 命令 plan metadata（04B/31A/31B草稿）；非整套22重复运行/远程。
- [x] 04B：setup failure gate 与 parameterized owned-range 两新增 native members 由真实自举 v7 CX 在隔离当前源实际 C++29 offline 各1 passed、0 failed/skipped；19 命令 plan metadata 实测（04B/31A草稿）；未再跑全部 19 或远程。
- [x] 04B：真实 v7 自举 CX 的本地 offline dogfood 17/17 命令实际 exit0：cxlint/cxfmt 两工具新构建、15 native test 成员全部 1 passed/0 failed/0 skipped，另两 named incremental CLI 通过；04B草稿和完整实际日志。非远程 CI、发布或跨平台全验收。
- [x] 04B：真实 v7 自举 CX 对六个新增 native CI 成员逐一 C++29 offline 实跑，table names/parameterized fixture/TAP UTF8/ready graph dependencies/nested jobs/cancelled summary 6/6、0 failed/0 skipped，各一实际 native unit（04B/01A/31A/31B草稿）；两 named incremental fixtures 也实际通过，非远程 CI/完整 roadmap。
- [x] 04A：真实集成 CX v7 自举 build -p cx -j4 --json exit0，323 compiled/593 cached，896 Check/343 Compile（含 module）和实际 native cx 输出，匹配 packaged SDK loader --version 成功；04A 草稿与完整日志。非发布/Windows/SDK CLI 全部。
- [x] 04A：用真实 v7 自举 CX 执行最新集成源码 build -p cx -j4 --json，第二代 v8 链接 exit0，19 compiled/897 cached；真实 native 产物以匹配 packaged SDK loader --version 返回 cx 0.1.0-dev。04A 草稿、实际日志和产物已保存；非速度基线、发布或完整 roadmap。
- [x] 04A：真实第二代 v8 CX 构建当前集成源码并链接第三代 v9 exit0，最终33 compiled/883 cached，匹配 SDK loader --version cx 0.1.0-dev，04A草稿/实际日志及产物。非速度基线、发布或完整 roadmap。
- [x] 04A：真实第三代 v9 CX 构建最新集成源码第四代 v10 exit0，最终23 compiled/895 cached，实际 SDK loader --version 运行通过；公开 manifest build 与 graph shape/index CLI 实测通过（04A草稿/日志/产物）。非速度基线或发布。
- [x] 04A：真实第四代 v10 CX 自举最新集成源码第五代 v11 exit0，最终21 compiled/897 cached，实际 SDK loader --version，公开 graph updates/CPS configured CLI 2+1通过，04A草稿/实际日志与产物。非速度基线/发布。
- [x] 04B：本地 dogfood 显式计划成员预检缺失/越界/错误 native kind/畸形 manifest 在任何 build 前拒绝，实际 local CLI 14 项计划及负例通过（tests/develop_dogfood.py、04B草稿）；不声称实际成员/远程 CI 已跑。
- [x] 04B：本地 develop.py JSON 执行计划、显式离线选项，实际现有工作区11成员及无效 override；真恢复 CX+seed SDK 微型工程 check/test 成功与失败状态传播、编译失败停止 test 实测通过（04B 草稿）；无全量新自举、远程 CI 或发布。
- [x] 04B：本地 runtime assembly 真实 Python 脚本 5 次正反测试，Linux/Windows 目标 exact 或 Windows case-only basename 冲突在 copy 前拒绝、Linux case-distinct/Windows normal 文件实复制；04B 草稿，不是完整编译产物发版或远程 CI。

执行安排　active · 使用可用种子推进当前源码的 C++29 双代构建，不等待其他路线全部完成。

验收维度　工具链闭环与最佳实践模范分别给出证据。两个项目既是 CX 项目，也是其工程和代码实践的首批生产使用者；可复现构建、工程质量、接口示范及持续使用反馈分别验收。

- [ ] **04.1** 将两个程序及其运行库声明为 CX 项目。CX 组织构建，CXC 使用 C++29 实验配置编译适用的 C++ 目标。
- [ ] **04.2** 在已有 Linux 和 Windows 快照上执行两代构建，比较程序、锁和产物摘要。单独记录 GNU 引擎、引导种子和外部 C 代码的构建边界。
- [ ] **04.3** 本轮编译器事实、诊断、内建 Cpp2 和缓存实现已进入双平台联合双代：每代 119 个 CX、565 个 CXC 单元、零缓存，包含 CXC 工程内建前端的全部对象、产物与 compiler SDK 树一致。最终完整包已发布，并通过真实公开 HTTPS 用户安装与开发。历史不含前端的双代结果另存；不声称整个 GNU 引擎重建，见[交付记录](CX/docs/delivery-2026-12-22.md)。
- [ ] **04.4** 继续消除仍需外部构建系统的引导环节，明确每个后端和目标的可复现范围。

    - [ ] 功能源码：原生 CXC 产品及自有编译/解释/Cpp2/stage 组件经 CPS 独立交付并可下游直接运行；实际本机 Windows x64 自用组合通过。
- [ ] **04.5** 用当前 CX 源码和固定 CXC，以 C++29、反射、模块、契约 enforce、模式匹配配置执行两代无缓存构建；CX、worker、launcher、cxabi、cxrt 的对象和产物均一致，并用第二代创建、编译运行用户项目。
- [x] **04.6** 在独立冻结源码上用更新的标准库 SDK 执行 Linux 和原生 Windows 的 CX/CXC 联合双代，核对零缓存、全部对象和六组产物、完整编译器 SDK 树及实际生产者链；独立编译运行用户项目并验证 Strict 拒绝。该轮使用内建 Cpp2 引入前的快照，不含新前端，不代表整个 GNU 引擎重建；当前新增能力继续按 04.3 验收。
- [ ] **04.7** 将 CX 与 CXC 的源码组织、工作区、组件边界、模块与公共接口、配置、测试和示例落实为统一且可复用的 CX 工程范式。盘点现有代码偏离并实际整改；日常开发和发布均由原生 CX 项目模型驱动，外部种子及必要第三方构建边界单独记录。

    - [ ] Named native graph 恢复 member 显式 requires 与省略字段区分，继承同一编译环境时拒绝显式冲突和缺失 proposal；CX 原生语言政策单测、host project.cpp/plan.cpp 编译通过。
    - [ ] 真实新 CLI diamond + target flags + reflection negative fixture 源码就绪，待新工具链构建后运行。

    - [x] 恢复 named-native 的 target common/link 选项与 reproducible source/SDK 路径设置、完整静态依赖闭包依 consumers-before-providers 的顺序、确切本地 PUBLIC SDK extension 提供者（不替换 std 或 cx.runtime）；实际 CX 原生策略测试通过，host build.cpp 编译成功。新 CLI 联合验收待自举。

    - [x] 修复 host bootstrap CMake 真实链接遗漏的五个产品实现源（pattern CXC facts、folding、type hover、workspace edit、DWARF scope 类型）；新 host 重新链接及三项实际构建 CLI 测试通过。各编辑器功能的独立单测继续按其功能项验收。
    - [x] 原生模块 metadata 的迭代代理不再引用临时 JSON：缺失、非法接口结构、多个 private/public 条目均由新增测试覆盖；实际宿主 GNU++23 与 CX 原生 policy 单元运行通过。新 host 构建/联合 CLI 仍待重链接验收。
    - [x] 修复新 host 编译实际报告 named graph/interface 与 feature overlay 同类临时生命周期缺陷；真实新 CX named diamond 静态链接顺序、语义要求冲突及条件 feature 变更正反例 CLI 测试通过。
    - [x] 自有 named native module 图支持真实 native.kind=test 根，复用 Suite::run_native，声明 test metadata 与 list/实际执行；实际新 CX module fixture 成功、失败及列举三路径通过。cx-test registry runner 真实用户包专项待独立验收。
    - [x] Native 配置 target/feature/conditional overlay 允许局部字段，并对根/解析完成的 native 保留 kind/sources 必填及未知值拒绝。实际 CX 原生解析/往返和正反例通过（8 翻译单元）；host project.cpp 编译通过。

    - [ ] 恢复原生 PUBLIC module library 的 exports 与 consumer-cpp 元数据合同；允许消费者低于 provider 自身编译 edition，拒绝重复/缺失 provider 模式、PRIVATE-only、app 与未启用 modules；实际 CX 原生定向测试及 host project.cpp 编译通过。
    - [ ] 以新 CX 原生 CLI 自举联合验收这些合同。

    - [ ] 功能源码：自有 cx-model 0.3／capnp 编解码、模型绑定、Schema 与 streams，以及 GPUI 已进入 native 工作区包与按需 CMake 入口。

    - [ ] 功能源代码：Core、Regex、FS、Async、App、Net、HTTP 已形成正式原生工作区组件，声明实际模块源、公开接口及 workspace 依赖，基础 Core 独立。
- [ ] **04.8** 两个项目自身采用最激进的可验证 C++29 配置，并实质使用适用的模块、反射、契约、模式匹配及自有库能力。逐项核对代码中的使用、正确性、可维护性、编译与运行代价，将实际问题反馈到 CXC/CX 实现和约定中。
- [ ] **04.9** 将自身代码纳入 CX Strict 的工程实践：落实默认策略、拥有与借用、资源释放、错误处理和并发约定；必要的 unsafe 低层边界局部声明、可审计并有正反例。现存 legacy 或大范围豁免作为整改债务，不以全工程放宽检查替代模范验收。

    - [ ] 功能源代码：cxrt 派发使用 Core Result 表达回调错误并保留失败索引，C ABI 映射原有状态码；资源归属与回调生命周期继续局部声明。
- [ ] **04.10** 在自身依赖、配置、数据模型和运行时中采用已交付的统一注册表、锁定、离线移交、组件与自有库能力；对保留的第三方组件逐项论证，核对最小链接闭包、ABI、许可及体积。使自身使用路径能验证并改进向用户推荐的依赖与模型实践。

    - [ ] 功能源码：原生 build 产物报告驱动五个自有运行库及新 SDK 头/模块/overlay 的装配，真实产物身份进入装配报告。

    - [ ] 功能源码：原生 build 输出 cx-build-artifacts/1 产物报告，CXC native --cx 消费本次真实报告，将五个运行库与公共头/overlay事务装配到新prefix；GNU首代种子保留独立入口。
    - [ ] 单元测试源码：已写原生SDK装配的命令边界、组件/目标选择、缺失产物、暂存中断和报告失败用例；未运行。

    - [ ] 功能源代码：新功能源已接入 CX 原生包清单和按需 Core 构建目标；可选 libcurl HTTPS、zlib HTTP 压缩分别声明依赖。
- [ ] **04.11** 将自身格式、检查、测试、语义工具、文档与符号参考、诊断、JSON 自动化、性能测量、打包、安装和升级接入 CX 的实际开发及 CI 流程。检查规则、错误体验及可复现证据覆盖自身源码，发现缺口直接反馈修复，并区分测试维护工具与用户运行依赖。

    - [x] CX 自身 dogfood：2 真实工具构建及 7 原生测试目标（含 Core、模块语言、overlay、named graph）实际测试全部通过；Python 入口 4 项通过。托管 CI 验收仍作为独立未完成事项。
    - [x] 真实新 CX 原生 registry 补齐 7 包：Core Text/数值/IO、IPC Frame、CXLINT/CXFMT、Logging 共 44 例实际通过，无失败/跳过。完整自举及其他测试包继续独立验收。
    - [x] IPC frame limits 与 CXLINT fact importer 两目标独立真实 native 测试通过，纳入 dogfood 九目标列表；Python 入口 4 项测试通过。完整九目标 CI 联合运行仍待新 CX。

    - [x] CX 自身 CI dogfood 恢复：真实原生构建 cxlint/cxfmt 与 GPUI、Cap’n Proto、cx-test merge 三目标，全部通过；4 项 Python 入口测试通过。托管 runner 尚待实际运行。

    - [ ] 功能源码：当前源码构建的 CXFMT/CXLINT/CxAanalyzer 自研工具由实际安装后独立消费测试使用，CPS 选择安装目录的工具入口。

    - [ ] 功能源码：cx-test 自身的 Registry、Runner 重复用例与结构化报告由安装后的实际独立消费应用使用。

    - [ ] 功能源码：独立 CXFMT 与 CXLINT 原生 workspace manifest 跟随其实际 CMake 实现源集合，新增 CPP2 import/params/contracts、Lint scope/LowIR fact 规则进入自有工具正常构建入口。

    - [ ] 单元测试源码：已编写并登记 Core Regex、派发 Result、catalog registry、生成文件，以及 SDK FILE/整数格式化/流格式化/std 模块/runtime values 用例；未编译、未运行。
- [ ] **04.12** 从两个真实项目提炼可执行的最佳实践文档与示例，示范工程结构、现代 C++、Strict/unsafe、互操作、依赖及发布。让文档与实际源码和命令对应，以新检出、离线、Linux/Windows 及最终发行包持续复验；对“已采用、待迁移、引导例外”分别列证据，形成持续引领和修订实践的机制。

自身采用增量　冻结 CX `8117f74b` 的 cxrt/cxabi 局部 Strict 与 safety 查询修复已通过两平台新联合双代：每代 119 + 565 单元、零缓存、每平台 1,368 个实际对象及完整编译器树一致。第二代 C++/Cpp2、Strict 和运行时独立验证通过，见[交付记录](CX/docs/delivery-2026-12-22.md)。仅覆盖首批运行时整改，04.7–04.12 仍全部未完成。后续 Core 候选在独立源码中隔离 CLI 私有错误/进程返回类型，并由 cxrt 实际采用有界转换和乘法；全工程构建验收与新发行另行记录。

核对入口　[自举说明](CX/docs/bootstrap.md) · [双代构建](CX/tools/self_host.py) · [编译器引擎自举](https://github.com/trotsky1997/CXC/blob/HEAD/sdk/bootstrap_full.py)

## 05　公开仓库、Mintlify 文档与项目主页
- [x] 05B：中英 native-case guide 直接提取真实文档源码与命令，恢复版 host CX+seed SDK 两独立项目共 6 次实际执行、list 两用例/选定成功 0/选定失败程序 7，05B 草稿完成；非最新 v5/站点发布。
- [x] 05B：当前双语 manual 导航接入后，任务内实际 Node/npm test 完整静态生成/检查 60 页、26双语对应导航、搜索分类/代码复制 markup/安装器 fixture 通过（05B 草稿）；无远程发布，浏览器交互本轮未复测。
- [x] 05B：实际 CX manual/docs.json 26 双语对应项、逆序 locale 仍规范导航、9 个畸形 locale/index/page/prefix 拒绝，Node 本地真实 preflight 测试通过，npm test 已登记（05B 草稿）；当前未重新完整渲染或浏览器验收，更未发布。
- [x] 05A：参考生成器 dependentSchemas/prefixItems 布尔 schema、JSON Pointer 转义、递归引用保留与显式 null/false 默认值，实际 Python 生成器单测通过（`tests/reference_catalog.py`、05A 草稿）；合成 schema，不代表额外实际 API 生产端或发布。

执行安排　active · 两套文档通过官方 Mintlify 校验；源码、Pages 与预览下载按实际发布结果更新。

- [x] **05.1** 公开 CX、CXC 与各自的中英文项目主页，保留 CXC 的上游关系。
- [x] **05.2** 维护两套 Mintlify 文档源及导航，在 GitHub Pages 提供可访问的上手页。
- [x] **05.3** CX/CXC 的 `v0.1.0-preview.20261222` 已公开，资产服务端摘要逐项核对，发布来源、示例、校验和与已知限制。两套中英文站点均在 GitHub Pages 构建并通过公开响应逐字节对照；Mintlify 源码通过官方本地校验，未宣称已部署 Mintlify 托管站点。Cpp2 文档统一归属 CXC，缺件的历史资产不作为新基础包。
- [x] **05.4** 已在现有 GitHub Pages 项目路径部署实际 `install.sh` / `install.ps1`，preview 与固定版本记录绑定同一完整宿主包及摘要。真实 HTTPS 验收 Linux 12 调用/36 断言、原生 Windows 21 调用/46 断言通过，涵盖下载、两种激活前 smoke、用户开发、幂等升级和卸载。中英文安装/升级说明与平台边界已发布；当前没有 stable 资产，见[交付记录](CX/docs/delivery-2026-12-22.md)。

- [ ] **05.5 Bun 风格的文档 / 手册 / 教程 / API 参考网站**：按用户 03:41 指示，保留独立 CX/CXC 双语 Mintlify / Pages 源与 URL，见 [一手调研及实施规范](docs/bun-docs-roadmap.zh.md)。
    - [x] 本机 Luna CXI 页面静态文档/contract scoped：empty/error/partial、slash/focus、named scroll region 与5负例，本机及云端集成真实 Python 检查通过；未验真实浏览器交互/HTTP。
    - [x] CXI 三条 authored GET pin recipe scoped：实际从双语文档提取并由真实 v19 API/TestClient 执行；S1 固定分页在 S2 发布后保持不变、未固定查询见 S2、真实 cursor 和过滤条件边界拒绝409，SQL/export/schema oracle，native SDK 3TU compile/link/run 与 stdlib 契约真实通过。非全部示例、真实网络/浏览器或部署。
    - [x] 已调研官方 Bun Docs、Quickstart、Guides、命令手册及由真实公开类型生成的 API Reference；结合实际两仓 manual/site 与 CX doc/CLI 接口确定分工和验收。
    - [ ] P0 05A 双语 Docs/Guides/Reference 信息架构、Quickstart、用户手册与任务教程，保留旧文档，真实小项目 CX/CXC 编译及运行通过。
        - [x] CX 双语首批 quickstart、增量构建指南、guide index 与 CLI 参考；`tests/manual_quickstart_cli.py` 真实 CX 3/3 测试（两语言示例和 CLI/schema/符号查询，真实增量 2/0→0/2→1/1 并运行 43）。保留旧页面；后续完整教程与站点联合验收仍 open。
        - [x] 05A：双语 CPU tensor gradients 新教程、真实图源及命令提取测试、05A 草稿；真实第二代 v8 CX 两语言均输出 square=[1,4,9]、loss=14、gradient=[2,-4,6]；实际导航 27 对与9负例通过，完整 renderer/browser 另验。
        - [x] 05A/05B：真实 v13 依赖生命周期双语示例1/1、manual CI 3+1+1+1+1 PASS，实际 Node68页/30路由对/9负例与 search/code copy/install，05A草稿；未发布。
        - [x] 05A/05B：应用资源更新双语教程提取实际源码，v11 light→dark compiled0，声明资源缺失真实失败且旧提交仍可运行；manual CI 3+1+1+1、29路由对及9负例、隔离 Node 66页通过，05A草稿，无发布。
        - [x] 05A/05B：显式 manifest 选择双语教程和源码提取测试；真实 selfbuilt v11 从 sibling cwd 构建运行两个示例且 caller 无构建状态，导航 28 对/9 负例、manual CI 3+1+1、实际 Node renderer 64 页与搜索/复制/安装 fixture 全通过；05A 草稿，browser/发布另验。
        - [x] 05B：真实 Node 生成并验收 62 页含 CPU 梯度双语路由、搜索，doc_ci manual 增设从教程源码运行的回归，真实 v8 CX 3+1 tests 全通过（05A/05B草稿），无新浏览器/部署声明。
    - [ ] P0 05B 既有静态 Pages renderer 的导航、阅读页 TOC、搜索、代码复制、双语/移动、键盘、旧 URL；实际站点构建和可操作验收。
        - [x] 双语 Docs/Guides/Reference 分类与原 /guide/ URL、页内目录、代码复制 markup 与搜索分类、旧/新增页/安装入口；实际当前两仓 npm test 通过（CX 60 页，CXC 34 页）。API 符号索引仍 open。
        - [x] `site/browser-test.mjs` 真实 Chromium 桌面及 390px 移动端：键盘 Enter 导航、/ 搜索 quickstart、ArrowDown/Enter、实际 Clipboard 复制、双语同页/分区切换、页签和移动菜单通过；两仓均实际本地通过。未部署。
    - [ ] P1 05A/01A/15A CLI/配置真实注册与 schema 生成 reference、版本兼容及机器输出，CXC 低层 driver/协议分仓。
        - [x] `tools/reference_catalog.py`、`tests/reference_catalog.py`、[01A 草稿](docs/drafts/01A.md) 和 [05A 索引](docs/drafts/05A.md)：草稿就绪后实际新 CX CLI v2 + schema producer 生成 83 个规范命令/1,382 个配置节点，真实测试通过，未知属性明确标注并保留原 JSON。站点完整集成及 CXC reference 仍待完成。
    - [ ] P1 05A/33A/18/29/32 从真实公开声明、module exports 和 typed facts / api.json 生成模块与符号/重载 API 参考；私有排除、真实符号检索、源码链接及实际 examples。
        - [x] API index consumer `tools/docs_public_index.py` 实际 CLI 7/7 合同回归（合成明确 producer schema 入参；拒绝未知/private/重载冲突/错误报告，真实 lexical `cx doc reference` 拒作 export 证据）。真实 `cx doc` 生产端因缺 clang++ 失败，真实全链/API 网站仍未勾选。
        - [x] 独立 `site/api-reference.test.mjs` 实际调用 Python generator 再由 Node 渲染合成明确公开 producer 合同输入，模块/符号页、重载 anchor、reference/search JSON、版本/源链接/unknown/私有输入拒绝通过；未接真实 compiler producer 或主站。
    - [ ] P2 05B/04B 可执行教程与文档 CI，使用 CX 自己 build/run/test/现有 doc --test；CXC 真 driver/sidecar 验证，未支持平台/设备明确标注。
        - [x] `tools/doc_ci.py`/`tools/doc_ci_test.py` 与本地 workflow、[05B 文档草稿](docs/drafts/05B.md) 完成：实际本地站点 60 页、实际 CX/SDK 双语手册 3/3、真实 Chromium 桌面和移动；缺依赖明确失败不吞 skip。GitHub hosted workflow、Windows/macOS 仍待验收，不部署。
    - [ ] P2 05A/05B/04B preview/stable 版本与真实交付资产对应、兼容和旧 URL、完整本地站点验收，后续经授权部署；无虚构功能或性能，按实现+对应测试源码+实际跑测通过勾选。

核对入口　[CX 主页](https://trotsky1997.github.io/CX/zh/) · [CXC 主页](https://trotsky1997.github.io/CXC/zh/) · [CX 手册](CX/manual/) · [CXC 手册](https://github.com/trotsky1997/CXC/tree/HEAD/manual)

## 06　ISO C++ Strict 与 Lean 4
- [x] 06A/04B：真实 v8 CX Strict report clean fixture ok/complete/1 TU、completeMemorySafetyProof=false；替换为拒绝源码 report CX1003 pointer_deref useLine1、check exit1；未执行拒绝源码。实际 CLI 测试和 workflow metadata、06A/04B草稿，非完整安全证明或审计基线。
- [x] 03B/06A：CXC native local-initialization advisory 支持普通 switch default/all case CFG 边，实际新编译器 syntax-only typed facts 正负与 direct LowIR malformed graph 7 控制通过；间接访问继续 unsupported，CXC 03B草稿，非完整 Strict 证明。
- [x] 03B/06A：CXC local-init advisory direct numeric by-value Symbol call bounded/no address exposure，真实新 CXC syntax-only clean/missing/four unsupported 加 direct graph10 malformed通过；指针/间接/EH保守 unsupported，CXC03B草稿，非全 Strict 证明。
- [x] 03B/06A：CXC memoryInitialization copy/zero exact placed exclusive local offset/extent；真实 compile facts zero/whole/field32/dynamic omission 与 corrected direct unit negative/outside/unplaced/ambiguous实际通过，CXC03B草稿；sourceKnown非初始化证明。
- [x] 03B/06A：CXC copyLifetimeEffects exact exclusive slot/offset/extent 与 sameRange，动态/不确定保持 unknown；真实 native compile-facts disjoint/identical/dynamic 及直接 unit link/run通过，CXC03B草稿，非全 overlap 或 Strict proof。
- [x] 03B/06A：CXC transferOverlap 仅 proven in-slot range，真实 native disjoint/sameRange/dynamic unknown + scoped direct partial/malformed通过，CXC03B草稿，非完整 copy legality/alias proof。
- [x] 06B：抽象 transport destination permission 合并 max、choice/bundle/branch 四个构造性 Lean 定理、14 guards 与 focused audit 实际通过（06B草稿）；非实际 C++ capture/调度/同步对应性。
- [x] 06B：moved-from owner 正常生命周期结束 vs explicit protocol close，真实 Lean4.32.2 三定理、13 guards 与定向公理检查通过（CXC `formal/Strict/MovedRetirement.lean`、06B草稿）；不宣称 actual C++ destructor/异常清理/ABI 全证明。
- [x] 06B：抽象两 canonical root 条件移动候选恢复，实际 Lean4.32.2 两定理、8 guard 与定向公理检查真实通过；单一恢复不足，两候选恢复可读，非法初态仍拒（CXC 06B草稿）；不证明任意根集合或实际 C++）。
- [x] 06B/14A：共享借用部分释放和最终释放条件抽象模型实际 Lean4.32.2 两定理、9 guard、定向公理检查通过（CXC `formal/Strict/LoanInvalidation.lean`、06B 草稿）；涵盖 sibling/旧 loan/owner resize/consume/分支和 grant 边界，不代表实际 C++ 全安全证明。
- [x] 06A：实际新版 CXC native CPU 3 项事实测试，已初始化局部无需诊断、未初始化 advisory 精确变量/行、不支持的间接地址明确 unknown 而不冒充证明（CXC `native_strict_lifetime_driver_cli.py`、06A 草稿）；仅编译事实，不执行潜在 UB、不替代安全强制。
- [x] 06B：官方 Lean 4.32.2 抽象 frame/revoke 顺序组合与 final heap evidence 三定理、14 guard 和定向公理依赖检查实际通过（CXC `formal/Strict/EffectComposition.lean`、06B 草稿）；非完整 C++ 安全证明。

- [ ] **06.1** 使用标准 C++ 属性表达 `[[cx::unsafe]]` 边界。把危险原语、初始化、转换、算术、边界和生命周期诊断接入编译及发布构建。
- [ ] **06.2** 在有类型的表达式与控制流上跟踪部分移动、借用、容器失效和返回值义务。保留可审计的授权范围、错误编号和反例。
- [ ] **06.3** 以 Lean 4 描述选定规则，验证模型性质并用实际 CXC 样例对照。区分模型证明、编译器实现与执行测试。
- [ ] **06.4** 扩大异常、析构、跨模块别名、内部可变性、线程和数据竞争的覆盖。对无法证明的跨边界行为给出可核查的拒绝或运行时检查。

    - [ ] 功能源码：CXC LowIR 真实显式 EH cleanup handler 与既有可达 block projection 的 Return/Throw/Resume/Unreachable exit observations，保留原指令/源位置和未知，纳入正常 compiler facts 及源单测。

    - [ ] 功能源码：CXC LowIR 原生 Strict 局部 stack epoch 规则将直线已知失效访问和 CFG may-invalid、覆盖缺失分开报告；声明式 EhTry/EhCleanup handler 路径保留实际 block/instruction、初始化位点和生命周期观察。

    - [ ] 功能源码：CXC Strict 引入 variant 拥有对象判定，赋值/emplace 失效及异常路径状态传播，追加正反语义测试源码。

    - [ ] 功能源码：数组元素构造成功后立即计入已构造前缀，默认实参临时析构抛异常时清理刚完成元素；平坦实参按活跃异常记录逐个销毁，再进入数组和外层逆序清理。
    - [ ] 单元测试源码：已写首元素/小数组/大数组、构造函数抛出、正常/异常作用域退出及双实参析构顺序四组用例与共享支持头，并登记SDK入口；未运行。
- [ ] **06.5** 检查从源语言到模型的对应关系，缩小可信边界。尚无覆盖整个 ISO C++、外部库与机器码的内存安全证明。
- [ ] **06.6** 修复 optional 引用跨调用写入与 opaque 调用后的 presence 失效，实际重编 GNU 前端；同组 156 例由 124 例提升至全部通过，修复 22 条漏拒、9 条误拒和 1 条诊断不符，完整 hosted Strict 922 例通过。现有模型随补丁同步，未将本轮称为新 Lean 证明或完整程序安全证明。

- [ ] **06.7** 形成可组合的 ISO C++ Strict 安全合同与准入矩阵（见 [Strict 工程路线](docs/strict-development-roadmap.zh.md)，CXC 仓 docs/strict-development-roadmap.zh.md）。区分支持规则/静态事实/运行前置检查/授权义务/unknown 或不完整；Verified 不因缺能力、超预算或未知而当作已证明。当前仍非完整程序安全证明。
    - [ ] P0 06A/33A 统一真实 typed CFG/effect/coverage，canonical place/storage epoch、may/must alias、NLL 固定点、部分初始化/移动及所有可达析构/异常路径。Hosted/native 分别实际测试，不能猜语义。
    - [ ] P0 06B/07A/25A 完成支持的 native/portable 动态前置检查保真实现：检查在 UB 前执行，消除须证明，debug/release/目标分开；未证明 provenance 不能靠非空代替。
    - [ ] P1 06A/33A/19A 跨 TU/module/API 调用摘要，明确 normal/exception effects、读写/移动/失效/捕获/返回来源、虚函数及 opaque 边界；消费者依据真实语义身份和依赖变化准确失效。
    - [ ] P1 06A/18A/18B/07B 真实 std/自有 SDK owner/view/borrow、range/optional/variant、checked API 和必要 FFI wrapper 合同；不误识别用户同名类型。
    - [ ] P1 06B/18B/29A/33A 受支持的资源 typestate、owned task transfer/share、内部可变性/锁 capability、join/cancel、coroutine suspend/destroy；先证明有限域，不承诺任意原子/无锁、线程或终止。
    - [ ] P0 01A/04B/06B/15/19A/21B/33B 真实 CX 功能入口严格按 compiler capability、退出状态、完整报告、mode/依赖及授权预算 gate；稳定 diagnostics origin/invalidation/use/unknown、合同来源和修复提示。分组件 CX 自身 dogfood；状态/策略变化不复用旧结果。
    - [ ] P1 06A/03A/01A 安全检查开销依据实际 trace 改良，单次 typed facts、增量摘要和有界求解；超预算保守拒绝/不完整，不因提速取消检查。

核对入口　[Strict 测试](CX/tests/strict.py) · [Lean 模型](https://github.com/trotsky1997/CXC/tree/HEAD/formal) · [范围循环证明](https://github.com/trotsky1997/CXC/blob/HEAD/formal/Strict/Range.lean) · [Safe C++ 参考](https://safecpp.org/draft.html)

## 07　面向用户项目的自包含工具链
- [x] 07B：SDK inventory row size nonnegative integral/executable boolean/link string 形状 typed error，实际 host 4正14负（07B草稿）；不执行 SDK hash/file/install/Windows 验证。
- [x] 07B：native cross descriptor Windows GNU/arm64 GCC+qemu 坐标 typed target error，actual host 2正23负（07B草稿）；callsite source-ready，非实际 cross target。
- [x] 07B：native SDK descriptor host/files/platform/native format/entry 形状错误返回 typed SDK error，实际 Linux host 4 正17负、合并 native/WASM/profile callsite 的 sdk.cpp 真实 SDK C++29 TU compile 通过（07B草稿）；非 Windows/CLI 安装。
- [x] 07B：core SDK linker-name helper 保留三 native SONAME，生成 relative sqlite3/archive/yaml 链接名及 host-glibc mirror，缺失/conflict typed error，实际本地 Python production helper 5/5（07B草稿）；完整 SDK packaging/new link 分开。
- [x] 07B：WASM target-pack descriptor typed format/pack/entry/runner/presets 形状错误统一 target diagnostic，实际 host C++23 2 正21负（07B草稿）；callsite source-ready，非真实新 inspector CLI/SDK 安装/WASM 执行。
- [x] 07B：SDK host full/default/core、cross full-only、typed invalid profile/version、required material missing/nonobject 拒绝且 optional 保持，实际 Linux host 6正11负通过（`tests/sdk_profile_materials.cpp`、07B草稿）；无 digest 校验/实际安装/Windows/GPU。
- [x] 07A：CXC 实际 SysV x86-64 两方向聚合 ABI（混合寄存器、memory/sret、寄存器耗尽整体 spill 与后续 SSE、负例）独立对象和 GNU C++ host harness 运行通过；CXC `native_sysv_aggregate_abi_cli.py` 及 07A 草稿，不代表所有 ABI。
- [x] 07B：SDK 目标规范目录单一来源、12 canonical/5 alias 唯一与查找一致，GNU/MSVC/WASI 区分及未知目标，实际独立 host C++23 模型测试通过（`tests/sdk_target_catalog.cpp`，`docs/drafts/07B.md`）；CLI 安装/执行状态集成待新版 CX。

- [x] 实际 CXC native codegen driver 生成 x86-64 与 AArch64 ELF64 LE relocatable 和真实公开符号；x86-64 同宿主 C++ 消费者链接、三个输入实际运行通过。AArch64 仅格式/符号，未执行。


执行安排　active · 实现 Bun 风格安装，先以固定资产完成安装到离线首建的可运行流程。

- [ ] **07.1** 按平台交付精简目录包。用户解压后可以离线创建、编译、链接和运行自己的项目，基础路径无需预装 GCC、Clang、Visual Studio、CMake 或 Python。
- [ ] **07.2** 将 CX 侧的 `cxrt`、`cxabi` 和 CXC 侧的 `cxcrt`、`cxcabi`、`cxcunwind`、`cxclinker` 分开。标准库及编译器组件使用 `cxlibc`、`cxlibcpp`、`libcxc`。
- [ ] **07.3** 将可选目标、GPU 工具、重建源码和维护者工具与基础安装分离。保留实际采用的系统 ABI、第三方库与许可说明。cppfront 属于 CXC 基础编译能力，不属于这些可选组件；其新增整包验收见 12.5–12.8。
- [ ] **07.4** 扩大自研 libc、标准库、异常与栈展开、链接和目标运行时的实现范围，逐目标验证。现有托管路径仍使用第三方组件。

    - [x] 功能源码：CXC 自有 freestanding 标准库的 std::out_ptr/std::inout_ptr 适配 raw/unique/shared（适用边界）、类型擦除和 constexpr 标量流程；使用 CXC freestanding 实际编译并运行单元。

    - [x] 功能源码：cxlib++ make_shared/allocate_shared 支持 const 限定标量和非复制对象，复用分配器控制块与 weak_ptr 生命周期；CXC 自有 freestanding SDK 编译运行 const 对象、allocator、const 数组生命周期用例成功。

    - [ ] 功能源码：实际 CXC freestanding SDK 运行新 std::generator elements_of 和 make_format_args/vformat/vformat_to 测试；动态宽度/精度和参数生命周期，使用当前自有头文件及原生运行时。

    - [x] 功能源码：自有 std::generator elements_of 支持递归、借用/拥有 range、move-only、异常传播与销毁，SDK 定向模块 17/17（直接自有实现头）。

    - [ ] 功能源码：cxlib 自研 ranges::join_with_view / views::join_with 前向范围子集，覆盖标量和范围分隔、空内部范围、rvalue 所有权与可复用管道；接入 ranges 头文件及 std 模块。

    - [x] 功能源码：CXC SDK 新增右折叠、starts/ends_with、混合整数 checked/saturating 算术和 Unicode 转换长度 API，自有 SDK 14 项测试通过。

    - [x] 功能源码：自有 ranges contains/contains_subrange、find_last 系列、expected 值/错误回退、带符号和无符号的整数 gcd/checked_lcm 与既有 SDK 功能组成 10 项模块测试并通过。

    - [x] 功能源码：cxlibc UTF-8/UTF-16 跨分片双向转码、cxlibcpp 有界十进制字符转换、round-to-integral；三项实际单元测试通过。

    - [ ] 功能源码：自有运行时新增 filesystem recursive/relative/space/permissions/timestamp/links/canonical，正常 stdio FILE adoption、fpos/mbstate、ungetc、宽字符与 UTF16 转换；原生 std.hpp/std.cppm、cxlibc 源表、Windows bcrypt 与 SDK source cases 已登记。

    - [ ] 功能源码：新增 binary32/binary64 remquo、expm1、log1p、cbrt、erf/erfc、scalbln、自有 reallocarray、上下文排序/二分查找、拥有错误文本和时钟分辨率源码，接 SDK 普通头和源测试。

    - [ ] 功能源码：CXC 自有 SDK 十六进制浮点输入和 streambuf 传输、正常文件/内存流、模块单元测试源码。

    - [ ] 功能源码：SDK 原生流扩展 xalloc/iword/pword、回调、copyfmt、移动生命周期及模块单元测试源码。

    - [ ] 功能源码：自有 SDK ios/locale 扩展和 std::quoted 字符串流代理、模块导出及测试源码。

    - [ ] 功能源码：CXC 自有 classic locale facet 拥有生命周期、ctype/numpunct/collate、ios locale/streambuf/format L 路径与标准库源码测试。

    - [ ] 功能源码：CXC SDK 原生 wctype/strings/stdbit/stdckdint/ratio/source_location/numeric、浮点 charconv 入口及模块、C23/标准库单测源码；原生 regex 类型与捕获、查找、迭代、替换持续推进。

    - [ ] 功能源码：自有 filesystem 增真实 Linux getdents64 与 Windows FindFirstFileW 目录迭代、directory_entry、directory_iterator、is_empty、句柄释放／共享单次消费语义，SDK 单测和模块源登记。

    - [ ] 功能源码：CXC 自有 filesystem、system_error/stdexcept 首批路径及 Linux64/Windows64 真正文件系统 status/目录创建/删除/rename/copy/resize/cwd/absolute/temp 入口，fstream(path) 与 std 模块/常规头/单测源码接入。

    - [ ] 功能源码：自有 list/forward_list、ios/streambuf/iostream/stringstream/iomanip、fstream 和 syncstream 已接普通标准头、模块和 SDK 单测源码；同步输出采用共享目标互斥、拥有缓冲、emit 和部分写入保留。

    - [ ] 功能源码：自有 FILE 运行时已接 char 标准输入输出与文件流，包含打开模式、append/ate、双向定位、短读错误及移动语义。

    - [ ] 功能源码：自有 std::packaged_task、std::async/launch，以及 latch/barrier、timed_mutex/recursive_mutex/recursive_timed_mutex 真实线程、等待和标准模块源码已追加，各自 SDK 单元源码已登记。

    - [ ] 功能源码：CXC 自有 freestanding runtime 新增真正拥有 move-only callable 的 std::packaged_task，单次执行、reset/broken promise、thread-exit ready、value/reference/void 及 std module 接线，4 组单测源码已入 SDK。

    - [ ] 功能源码：自有 promise/future/shared_future owning 共享状态、值/引用/void、单次交付、等待、broken_promise、TLS exit deferred publication 与可恢复 expected 接口接 std 模块，四组单测源码。

    - [ ] 功能源码：自有 SDK 新增 shared_mutex/shared_timed_mutex/shared_lock 和 counting_semaphore 的真实等待、定时/取消边界及标准模块接线，三组单元源码。

    - [ ] 功能源码：新增自有 move_only_function 全 12 组非 volatile const/ref/noexcept 形式、unordered_map/unordered_set owning 节点与迭代器、默认文本 key 支持、标准 overlay/std module 及四组单测源码。

    - [ ] 功能源码：自有标准库新增 function 与 deque 的拥有型容器/类型擦除、迭代器及 C++ 模块接线，补齐单元测试源码。

    - [ ] 功能源码：自有 C++ SDK 新增 string_view、expected、charconv 源码与运行时用例入口，复用现有自有覆盖包。

    - [ ] 功能源码：继续新增自有 std::variant 与 std::span（拥有判别存储/多参数 visit、静态动态 extent 与借用切片），hypot/pow 和反三角函数的 C ABI、标准 overlay、import std 及 5 组单测源码。

    - [ ] 功能源码：自有 SDK 已接 IEEE f32/f64 scale/remainder/sqrt/nextafter、十进制及十六进制 strtof/strtod、UTF-32、ISO-8601 解析、getline/getdelim，以及 exp/log/sin/cos/tan 等明确数值范围的真实 C ABI；自有 std::array、std::optional 已接标准 overlay、import std 与原生清单，均有单元测试源码。

    - [ ] 单元测试源码：chrono 值、模块、guard、绝对等待、Core consumer，以及 math、字符串、日期、环境和标准模块单测已编写并接入 SDK runner；未运行。

    - [ ] 功能源码：自有 system/steady chrono now、from_time_t、condition_variable wait_until 与实际 EventLoop 消费入口已交付；增加基础 libm fmin/fmax/fdim、UTC 日期格式化、getenv 启动环境和宽字符串缺失函数。

    - [ ] 功能源代码：自有 libc 已补入字符串复制/搜索、整数转换、排序、ctype、FILE 基础流及字符/整数格式化源码；errno、UTC 日历、时钟和 UTF 转换已进入组件装配。
    - [ ] 功能源代码：线程退出 ABI __cxa_thread_atexit_impl 已接到原生运行时支持成员及链接成员选择，仍沿用已声明的线程模型边界。
- [ ] **07.5** 验证更多受限 Linux 环境下的启动与隔离。当前 Linux 包用到用户命名空间、挂载命名空间和 `/proc`。
- [x] **07.6** Bun 风格 Linux shell / Windows PowerShell 一条命令安装已公开，免管理员权限提供 CX、内建 Cpp2 的 CXC、宿主标准库、ABI、运行时与链接工具。固定版本、stable/preview 协议、原子激活/升级/回退、卸载、PATH、JSON、离线归档及独立目标包边界已实现；首个公开渠道只有 preview。两平台本地生命周期与实际 HTTPS 安装后，普通 C++/Cpp2 均在无系统开发工具 PATH 下冷构建运行，见[安装参考](CX/install/README.md)。
- [x] **07.7** 实现 Linux 用户目录安装的首个完整流程：固定资产、整树核验、安装、离线 smoke 后原子激活；两个 SDK 的安装升级及无系统 GCC/Clang/CMake/Ninja/Python 路径下的新用户项目实际编译运行。测试明确采用 host-glibc 模式，未自动降低隔离要求。

核对入口　[发行包清单检查](CX/tests/core_inventory.py) · [隔离使用测试](CX/tests/core_sdk.py) · [CXC 组件](https://github.com/trotsky1997/CXC/tree/HEAD/sdk/packages) · [自带运行时](CX/tests/runtime.py)

## 08　CUDA、cuDNN 和 LFM2.5-350M 的 DAPO
- [x] 08A：CPU 侧 CUDA scan plan 实际 host 测试：NVCC 单扫描、Clang host/各架构扫描顺序和实参、无架构拒绝与请求标记（`tests/cuda_scan_planning.cpp`、08A 草稿）；非实际 NVCC/CUDA/cuDNN/GPU，不涉及 DAPO。

**04:09 用户明确例外：** DAPO 专项（08B）已按用户验收决定收口（08.2–08.4 与仅为该专项的 26.9 子项）；不再申请 GPU 训练资源或安排 DAPO 检查。保留通用 CUDA/cuDNN 08.1、CXC GPU 与 Tensor 其他通用功能的四项验收，不将该例外外推。见 [08B 本地草稿](docs/drafts/08B.md)。

- [ ] **08.1** 在 Linux 与 Windows 提供 CUDA 项目构建、cuDNN 检查和运行库发现。GPU 驱动、相应开发组件及模型权重单独准备。
- [x] **08.2** 提供 C++ 和 CUDA 实现的 [LFM2.5-350M](https://huggingface.co/LiquidAI/LFM2.5-350M) 训练项目，包含权重读取、采样、奖励、策略更新、全参数训练、LoRA 与恢复。 **用户豁免：04:09 指定 DAPO 专项不再跑训练测试，按范围验收收口；不宣称实际完整训练、跨系统或恢复结果通过。**
- [x] **08.3** 用真实模型跑短程检查。分别记录数值对照、更新和恢复一致性，单 token 恢复样例只回答能否续训。 **用户豁免：04:09 指定 DAPO 专项不再跑训练测试，按范围验收收口；不宣称实际完整训练、跨系统或恢复结果通过。**
- [x] **08.4** 用四批多 token LoRA 训练核对 Linux 与原生 Windows 的连续执行、同系统续训和互换检查点。保留采样、奖励、更新、默认 CUDA 内存池峰值和中断恢复记录。另在 Linux 对照三次全参数更新。 **用户豁免：04:09 指定 DAPO 专项不再跑训练测试，按范围验收收口；不宣称实际完整训练、跨系统或恢复结果通过。**

核对入口　[训练项目](CX/examples/lfm2-dapo/README.md) · [CUDA 适配测试](CX/tests/cuda.py)

## 09　把 xmake Lua、CMake 和 Ninja 编译到 CX
- [x] 09A：CMake 静态 cmake_path(RELATIVE_PATH) 实现普通可移植词法相对路径、显式/默认基目录及独立/原位输出；不涉及文件系统解析或改变路径边界。SDK C++23 3TU 编译、单测及真实 parse_cmake → Graph 2/2 通过（6 正、2 新负、两配置各2源文件/4来源记录、异常源码位置6:3）。09A 草稿及 CMake 测试源码登记完成；更新的公开 CLI fixture 尚待实际新版本，未验证迁移后编译。
- [x] 09A：CMake 4.2 静态 string(REGEX QUOTE) 对普通文字精确转义、多输入拼接、不改变 CMAKE_MATCH；缺失输入/输出与 NUL 结构化拒绝。真实 SDK C++23 3TU 编译、独立 unit/真实 parse_cmake → Graph 2/2 通过（4 正、1 近似字面不匹配、3 负；两配置各2源文件和4来源记录、实际错误6:3）；09A 草稿及 CMake 测试源码登记完成。未验证公开 CLI、全部 regex 语义或迁移后编译。
- [x] 09A：CMake 静态 string(ASCII) 支持十进制 1–127 字节精确生成，NUL/非 ASCII 及非法数值明确拒绝并保留原变量。实际 SDK C++23 3TU 编译及单测/真实 parse_cmake → Graph 2/2 通过（4 正8负、Debug/Release 各两个源文件、四条真实声明来源、两类错误源码行定位）；09A 草稿及 CMake 测试源码登记完成。未验证完整二进制字符串、公开 CLI 或迁移后编译运行。
- [x] 09A：CMake 静态 list(SORT COMPARE NATURAL) 支持不含多位前导零的普通十进制数字段排序（不转为固定宽度整数、保留 CASE/ORDER；前导零明确拒绝）。对应 SDK C++23 单测及真实 parse_cmake → Graph 独立插桩 2/2 通过：Debug/Release 各三个源文件顺序与六条声明来源记录，非法用例实际定位 CMakeLists.txt:6:3；09A 草稿及 CMake 测试源码登记完成。未验证完整 strverscmp、公开 CLI 或迁移后编译运行。
- [x] 09A：migration JSON preflight 在 container entry 检查深度，空对象/数组不会绕过限制，实际 GNU C++23 6 正13负通过（tests/migration_json_depth.cpp、09A草稿）；仅实际 parser helper，不声称迁移 CLI 全通过。
- [x] 09A：xmake static numeric syntax 正常 decimal/hex integer/concat AST、0x/e/E 缺数字在条件未选中也拒、合法 Lua hex float 明确 CX subset 不支持，实际 GNU C++23 parser 正反位置诊断通过（`tests/xmake_number_syntax.cpp`、09A草稿）；不执行 Lua/xmake 脚本。
- [x] 09A：CMake static parser 内嵌 NUL 在准确行/byte列拒绝而非静默截断，合法 bracket/quoted/conditional/空输入，五个 NUL 位置负例实际 GNU C++23 parser 测试通过（`tests/cmake_syntax_binary_input.cpp`、09A草稿）；未执行外部 CMake/新版集成 CLI。
- [x] 09B：实际恢复版 CX+seed SDK 本地 CMake export/verify 四次：Debug 候选2原生测试、无 allow-build 拒绝、仅 build 时 tests not-run/canStage=false、显式允许 build+两测试均过/canStage=true；09B草稿。未 stage/apply、非当前新版精确 inventory/Ninja parser CLI 集成。
- [x] 09B：迁移候选 test inventory 以目标与标签完整标识、计数与整数 status 验证实际模型 2 正8负通过（`tests/migration_test_inventory.cpp`、09B 草稿），真实迁移 CLI 未验收。
- [x] 09A：Ninja 实际 parser 逻辑行续接，末尾未闭合续行结构化拒绝、空白/注释/位置及 escaped dollars，独立 host C++23 测试通过（`tests/ninja_logical_lines.cpp`、09A 草稿）。

- [x] 真实新 CX xmake scores 用户迁移 fixture 3 次实际迁移调用、7 项断言通过：metadata、目标闭包/菱形顺序、included target origin、option scope、Debug/Release generated header、空目录保留。上游 xmake/native 编译未执行，单独验收。

- [ ] **09.1** 为三种输入分别实现语法处理、求值与转换，生成统一的 TOML 项目结构，保留可追踪的源信息。
- [ ] **09.2** 对已支持的条件、源文件、目标、选项、依赖及生成规则测试迁移后构建。区分静态解释、外部图导入和未支持的动态行为。
- [ ] **09.3** 扩大真实工程差分，比较原始构建图与生成项目的目标、编译参数、链接顺序、生成文件及程序行为。遇到不可表示的命令要指出源位置。

    - [ ] 功能源码：Ninja dyndep 真实 local 已有材料进入所选 migration/generate graph，普通生成源/头 implicit outputs、材料 inputs 和 build-only compiled dependency；原位拒绝无法表达的额外BMI/validations。restat 原生字段及真实输出时间戳报告和单元源码。

    - [ ] 功能源码：CMake/Ninja 静态生成文件动作已贯通 typed IR、候选导出、按配置合并、未来源选择及 NativeBuild 成功后消费；纯配置头继续使用原路径。
    - [ ] 单元测试源码：已编写生成动作的顺序/配置/输出/依赖/许可/错误位置等 10 个用例和固定 fixtures，并登记可选测试入口；未运行。

真实工程增量　固定 fmt 12.2.1 的 CMake 迁移在 Linux 完成两个配置、三个目标、七组目标／源文件差分和实际冷构建运行，38 项检查／23 次调用通过；原生 Windows 完成相同源码的七次静态解释与 Schema 检查。生成 Ninja 快照另在 Linux 完成 99 项检查／24 次调用，比较原始 Ninja、CMake 迁移和 Ninja 迁移的参数、归档成员顺序、链接与客户端输出。静态解释不执行上游构建程序；Ninja 清单再生成约束现已进入产品 IR 与候选记录，保留 producer 位置、边界、受限输入摘要和 freshness；verify/stage/apply 在执行或写入前拒绝未经验证的生成流程，旧 receipt 也重新解释并撤销旧批准。普通 Ninja 的迁移、验证、应用和运行已通过，fmt Release/Debug 仅做关键静态门禁回放。这个门禁不执行上游生成器，也不等同于已支持其生成语义。该范围不代表完整 CMake／Ninja 语义、Windows 原始构建或全部生成文件差分，09.3 保持未完成。见 [CMake 实项目验收](CX/docs/migration-fmt.md)与 [Ninja 快照验收](CX/docs/migration-fmt-ninja.md)。

文件集与模块增量　CMake `FILE_SET HEADERS` 已保留 BASE_DIRS、PUBLIC/PRIVATE/INTERFACE 使用范围和声明目录的源文件属性；`CXX_MODULES` 接入实际编译器扫描、模块依赖图、BMI 顺序及显式导出检查。真实迁移工程完成三单元冷/热构建及运行，并拒绝公共模块依赖私有接口。最终应用只链接一次所选 `std`/内建模块 provider 对象，静态归档只含自身对象；app→A、A→B 的实际归档和应用链接顺序也已核对，不要求用户重复声明 B。该增量限本地 hosted C++ static/app，其他原生能力给出明确拒绝；09.3 的更广工程差分保持未完成。见 [HEADERS](CX/docs/migration-header-sets.md) 与 [CXX_MODULES](CX/docs/migration-cxx-modules.md)。

核对入口　[CMake](CX/src/cmake_lower.cpp) · [Ninja](CX/src/ninja_lower.cpp) · [xmake Lua](CX/src/xmake_lower.cpp) · [迁移测试](CX/tests/migration.py) · [上游差分](CX/tests/migration_upstream.py)

## 10　WebAssembly 与 WASI
- [x] 10A：WASM export declarations object/array/string 形状检查、sorted dedup 与 extern-C 名称规则，实际 Linux GNU C++23 4 正14负（10A草稿）；backend callsites source-ready，非真实 target 编译或 runtime。
- [x] 10B：实际 CXC bare wasm32/WASI p1 C++23/C23 四个 linking-v2 目标文件和六个负例通过（CXC `native_wasm32_driver_layout_cli.py`、10B 草稿）；非 SDK link/runtime。
- [x] 10A：wasm32 内存规划严格数值、页对齐/顺序/stack/4GiB 上限实际纯 host 模型 4 正11负通过（`tests/wasm_memory_plan.cpp`、10A 草稿）；非实际 WASI 链接/运行。

- [ ] **10.1** 将裸 `wasm32-unknown-unknown` 与 WASI 分开建模，提供独立的 Linux 和 Windows 目标包及摘要。
- [ ] **10.2** 在 Linux 检查 WASI Preview 1、2、3 的目标识别、构建和适用的执行路径，核对导入导出与运行权限。
- [x] **10.3** 在同一版 Windows 完整 Core 包上重跑各目标的冷缓存、增量与运行权限测试：95 次实际调用、44 次链接观察通过，覆盖四个目标、同大小/时间戳修改、损坏/CAS 恢复、权限授予/撤销与运行限额，前后完整核对宿主及目标库存。组件模型、Preview 边界和宿主限制按实测记录，见[本轮交付](CX/docs/delivery-2026-12-22.md)。

核对入口　[目标实现](CX/src/wasm.cpp) · [示例工程](CX/examples/wasm-aurora/) · [宿主测试](CX/tests/wasm.py) · [冷启动、复用和恢复](CX/tests/wasm_matrix.py)

## 11　依赖必要性与二进制体积
- [x] 11B：SDK host-tool runtime closure 文件坐标接受规范化正例、host/target collision 与 12 种无效文件路径精确拒绝，实际 Linux C++23（11B草稿）；非实际 loader/SDK 安装/Windows。
- [x] 11B：最小 runtime closure artifact 要求绝对文件路径，拒绝相对/目录、host role、重复 provenance 及 Windows basename 大小写冲突；实际 host C++23 模型测试通过（`tests/cps_native_component_runtime.cpp`、11B 草稿），不代表实际 SDK stage 或体积。
- [x] 11A：候选依赖组件必须解析为同包同显式组件/配置，防止另一组件错误继承 ABI 元信息，实际 host CPS 正反回归通过（`tests/cps_dependency_component_selection.cpp`、11A 草稿）；非二进制体积或平台 ABI 验收。

- [ ] **11.1** 记录第三方依赖的用途、交付位置和替代约束。隔离维护者工具、可选目标和默认包。
- [ ] **11.2** 在默认发行包上核对文件、运行依赖与校验清单，保留精简后的离线编译和执行用例。
- [ ] **11.3** 对保留的第三方组件逐项比较自研替代的收益、兼容性、维护成本及压缩前后体积。替换后重测 ABI、错误路径和干净环境。

核对入口　[依赖用途表](CX/tools/dependency-roles.json) · [审计工具](CX/tools/dependency_audit.py) · [回归测试](CX/tests/dependency_audit.py)

## 12　CX 自主定义 Cpp2 和原生互操作
- [x] 12B：实际 cppfront 与当前原生 CXC 的物理源映射测试通过：生成声明/定义、合成 include、负例原始行、#line 不污染和失败不遗留 output/map（CXC `dev/tests/cpp2_physical_source_map_cli.py`、`docs/drafts/12B.md`）；CX 自动消费与完整 ABI 仍待。
- [x] 12A：CXC 原生 scalar Cpp2 支持头保留真实 requires 语义；实际 cppfront 转译及当前 CXC C++29 syntax-only 正负例通过（CXC `dev/tests/cpp2_constraint_cli.py`、`docs/drafts/12A.md`），不代表 hosted、Strict 或运行时验收。

执行安排　active · 将 CX 派生 cppfront 纳入 CXC 内建前端及基础发行包，并修复当前 Strict SDK 的真实 Cpp2 optional 引用转发边界，不等待第 01 项完成。

- [ ] **12.1** 已在 [CX 派生源码](https://github.com/trotsky1997/cppfront/tree/cx-language-v1) 实现以 CX Strict 为基准的语言规则，以及 Cpp2 转译、生成 C++、CXC 检查及原生链接路线，不提供直接编译 Cpp2 的后端。该分支仅作为导入 CXC 的历史代码来源，内建组件归属与分发按 12.5–12.8 单独验收。
- [ ] **12.2** 锁定方言、前端及头文件，验证 C++ 与 Cpp2 的双向调用、静态库、移动、输出参数与错误源行。
- [ ] **12.3** 在 Lean 4 中为声明、初始化、所有权和调用边界建模，使用编译器与反例核对选定规则。
- [ ] **12.4** 在更多异常路径、跨语言引用、区间和模板场景中寻找误拒及漏拒。对兼容矩阵逐项给证据，保留未覆盖的 ABI 情形。

    - [ ] 功能源代码：Cpp2 已接通已解析 out 调用的正常恢复与异常处理器状态保留，不把异常前未完成的写入视为初始化完成。
- [ ] **12.5** 将派生 cppfront 的实现、支持头文件、语言规则、来源与许可纳入 CXC 的 `sdk/frontends/cpp2`，由 CXC 工作区内部 `cxc-cpp2` 目标维护。保留上游归属、锁定源码和版本记录，不另设用户可见的独立项目、扩展产品或独立发行流程；两平台实际构建与库存证据见[集成记录](CX/docs/delivery-2026-12-22.md)。
- [x] **12.6** 在 CXC 的构建、自举和 SDK 封存流程中接入内部前端目标，统一记录语言版本、源码、程序、支持文件、双清单及外部真实构建 receipt。CX 只从选定的同版本 CXC 定位，不搜索外置前端；Linux 54、Windows 53 项实际命令及两平台各 101 项 info Schema 检查通过，自举验证器各 20 项正反例通过。新增完整联合双代与最终发行安装仍按 04.3、12.7–12.8 验收。
- [x] **12.7** Linux 与 Windows 基础 CXC/CX 包强制包含该前端及支持文件；完整宿主包在安装、校验、升级、回退、卸载和离线归档中统一处理。实际两平台 `/2` 安装结果要求普通 C++ 与内建 Cpp2 两次激活前 smoke 均成功，旧包缺件或当前组件损坏时拒绝激活。Windows 原始 User PATH 及类型在生命周期结束后精确恢复。公开下载另按 05.4、07.6 跟踪。
- [ ] **12.8** 两平台最终 Core 包在无系统开发工具、无外置 cppfront 配置的离线新用户环境中通过 `cx new --cpp2`、check/build/run/test 和标准 C++/Cpp2 原生互操作。两代分别编译 119 个 CX 与 565 个 CXC 单元、零缓存，包含内建前端的全部产物、对象和 SDK 树一致；独立验证 Strict 拒绝、unsafe、异常/ABI 与错误源行。Linux 验收显式使用 host-glibc 模式，未宣称命名空间隔离。

核对入口　[语言规则](CX/docs/cpp2-language.zh.md) · [Lean 4](CX/formal/cppfront/) · [互操作测试](CX/tests/cppfront_interop.py) · [所有权与异常](CX/tests/cppfront_ownership.py) · [上游语法参考](https://github.com/hsutter/cppfront) · [双向模块调用](CX/tests/cppfront_modules.py)

## 13　符号参考和出处
- [x] 13B：API reference sourceBase 与路径编码/行号一致性，实际 Python generator 和 Node renderer 本地 3 正15负通过（13B草稿）；明确 synthetic producer contract，非真实 CXC API 生成、浏览器或发布验收。
- [x] 13B：引用 URI 归一化、space/#/%/UTF8 转义及正/无效坐标，实际 host 测试通过（`tests/doc_citation_coordinates.cpp`、13B 草稿），无 CXC 生产端宣称。
- [x] 13A：层级符号识别真实 URI/版本、拒绝错误文档父项/过期版本、重复 ID 歧义及后代过滤，独立 host C++23 测试通过（`tests/editor_hierarchical_symbols.cpp`、13A 草稿）。

- [ ] **13.1** 实现 `cx doc reference`，通过限定名与签名检索本地 API 文档、源码注释和 [cppreference](https://cppreference.com/) 资料。
- [ ] **13.2** 提供 JSON、来源与位置、重载候选和离线资料查找。找不到精确匹配时明确报告，保留来源限制。
    - [x] 本机 Luna API reference source location 文档契约 scoped：独立 Python 2/2 实际通过，集成复跑通过；不代表真实编译器索引/全部 API 检索。
- [ ] **13.3** 本轮两平台最终 Core 包分别通过符号参考 251 项检查、58 次实际调用，覆盖索引更新、重名/重载、离线缓存、过期资料与引用位置；测试显式禁用网络及外部编译器，结束后整包深校验通过。Core 省略的 Clang API 生成不在此项验收范围，见[交付记录](CX/docs/delivery-2026-12-22.md)。

核对入口　[检索实现](CX/src/doc_reference.cpp) · [来源与离线测试](CX/tests/doc_reference.py)

## 14　用 Lean 4 验证编译提速与代码优化
- [x] 14A：真实 native O3 bit recurrence table 普通/反相四步各 generated table、三步 control 无 table，48 安全运行值通过（14A草稿）；非完整 optimizer。
- [x] 14A：真实 native scalar abs/fabs masks/arithmetic 无 libcall，26 安全 literal/bit cases 含负零、Inf、qNaN/subnormal/errno 与整数表示边界，实际 native ELF（14A草稿）；非 fenv/不可能表示 signed min。
- [x] 14A：真实 native guarded constant power 四种 F64/F32 mul/div+libm fallback，23 安全值/errno/溢出/下溢/signed poles 运行通过（14A草稿）；非 fenv/general rounding 完整证明。
- [x] 14A：真实 guarded sqrt LowIR unary+negative fallback，已知 nonnegative 无 fallback；host libm MATH_ERRNO、19 值/errno 运行通过（14A草稿），非 fenv/signaling NaN。
- [x] 14A：CXC unsigned alignment quotient/remainder 合并，真实新 native CXC 默认 LowIR gate 四 add/mask bodies 和47 runtime values 通过（CXC 14A 草稿）；非速度倍率或全变换证明。
- [x] 14A：真实 native strict F32/F64 conditional min/max lane LowIR、inclusive signed-zero control 保留，36 精确 result-bit runtime 含 quiet NaN payload 通过（14A草稿）；非 fenv/signaling/完整证明。
- [x] 14A：真实 native bounded pointer-distance same-root sign extended 消除地址算术，fullwidth 保守 control，28 安全 array/one-past 运行值通过（14A草稿）；非完整优化器。
- [x] 14A：真实 native copy-snapshot 生命周期，源变更前捕获、合法 scalarization/direct copy 边界、6 完整对象安全运行通过（14A草稿）；非全优化器。
- [x] 14A：兼容 mixed-bit masked tests 合并到单 compare，真实新 native relink、五 LowIR single-compare 和 86 安全运行值实际通过（14A草稿）；非编译提速测量。
- [x] 14A：真实 native floor remainder correction signed masks 三模式/54 安全运行值，与 bounded return table signed/unsigned holes/effect 35 安全运行值均实际通过（14A草稿）；非全优化器。
- [x] 14A：真实 native O2 invariant multiply 在 PHI loop 前、volatile stores 与 guarded division 保留，7 完整安全 buffer/guard 运行通过（14A草稿）；非完整 optimizer。
- [x] 14A：真实 native tail-recursion direct/accumulative PHI loop，无 self-call；初始化 ancestor slot control 保留 recursion，13 安全运行包括 wrap 通过（14A草稿）；非全优化器。
- [x] 14A：真实 native O3 dynamic branch edge facts 去除矛盾谓词 impossible calls，marker 和 merge predecessors 保留，11 安全运行实际通过（14A草稿）；非完整 CFG/优化器证明。
- [x] 14A：真实 native aggregate zero/copy field alias LowIR 已知零读取消除、写入与潜在 source mutation/load 保留，6 安全实际 ELF 运行全字段通过（14A草稿）；非完整优化器。
- [x] 14A：真实 native select formation safe add/XOR→select，guarded div/load/external call 保持控制流，实际 CXC LowIR 与 14 安全宿主运行通过（14A草稿）；非全优化器证明。
- [x] 14A：真实 native memory forwarding 五项 LowIR 边界与 7 安全运行，直接/字段 forwarding、may-alias/opaque call/volatile 保留（14A草稿）；非全优化器证明。
- [x] 14A：真实 native O3 unsigned range bounded add nowrap 与 wrapping add unflagged、volatile stores 保留，实际 ELF 146 数据+4 guards 运行通过（14A草稿）；非完整范围推理证明。
- [x] 14A：真实 native scaled-counter C++23 -O2 I64 PHI/add13 无 I64 mul、volatile store 保留，实际 CXC ELF 7 组完整 buffer 与边界哨兵运行通过（14A草稿）；非完整优化器。
- [x] 14A：真实 native possible-bits mask 六个 LowIR 简化与 43 安全运行值，部分位掩码和 sign-extension 控制实际通过（14A草稿）；非全优化器证明。
- [x] 14A：真实 native narrowing arithmetic C++23 -O2 四种 U32 算术 LowIR、无残余对应 U64，CXC object 宿主 38 安全值检查通过（14A草稿）；非完整优化器证明。
- [x] 14A：真实 native CXC affine difference 32/64 位同根同尺度常量折叠，实际 LowIR/object、21 安全运行输入与不同根/尺度控制通过（14A草稿），非独立 pass 因果归因。
- [x] 14A：真实新版 CXC C++23 -O2 LowIR 正向 UShr4/And15 并链接宿主执行 11 安全输入，覆盖有符号负值/非二幂与分支效果，实际 CLI exit0（CXC native_lowir_tested_division_cli.py、14A草稿）；非完整 optimizer 对应。
- [x] 14B：已证明非负 signed BitVec 除/余 positive power-of-two 到 UShr/And 的两个条件 Lean 定理，16 guards 与 focused audit 实际通过（14B草稿）；非真实 CFG 判定/flags/机器码对应。
- [x] 14B：scaled counter 单步、有限步递推、共享步差值三个 Lean 定理，14 guards 和 focused audit 实际通过（14B草稿）；仅固定步/因子/偏移及 unflagged 等宽模型，非 SSA/CFG/实际提速证明。
- [x] 14B：无符号区间 add/sub/mul 的顺序、包含与可表示性四个构造性 Lean 定理、15 guards 及 focused audit 实际通过（14B草稿）；仅 sound range 模型假设，不证明 SSA/PHI/编译器对应性。
- [x] 14B：实际 narrow_truncation 优化的无 flag modular add/sub/mul 窄位模型；真实 Lean4.32.2 四定理、14 guard incl 宽度/carry/borrow/wrap/错误 operand 和 signed overflow 区别、定向公理检查通过（CXC `formal/Strict/LowIRNarrow.lean`、14B草稿）；不证明 flag/poison/SSA/机器码与速度。
- [x] 14B：实际 LowIR affine_difference 模式的 unflagged literal add/sub/mul modular bitvector 条件模型，真实 Lean4.32.2 四定理、14 guard incl wrap/root/scale 反例、定向公理检查通过（CXC 14B草稿）；未证明实际 SSA/flag/poison/codegen 或性能。
- [x] 14A/06B：whole-object 同根 store 初始化、不同根不会初始化的条件模型实际 Lean4.32.2 两定理、9 guard、定向公理检查通过（CXC 14A 草稿）；不证明 actual byte/partial field alias 或 LowIR 对应。
- [x] 14B：unflagged LowIR possible-bits AND identity 的条件模型，真实 Lean 4.32.2 两定理、14 guard 和定向公理检查通过（CXC `formal/Strict/LowIRMask.lean`、14B 草稿）；实际可能位分析正确性与机器码等价/速度未证。
- [x] 14A：实际官方 Lean 4.32.2 对 OptionalRef.two_calls_cover 形式模型组合定理、七个可执行 guard 及该定理传递公理依赖检查通过（CXC formal/Strict/OptionalRefComposition.lean、14A 草稿）；非全程序 C++ 对应性或性能证明。

- [ ] **14.1** 对公共头文件依赖块复用证明键输入序列等价，检查重复、重排、失效和并发。交错测量高复用与低复用负载。
- [ ] **14.2** 验证运行时宽整数除法的选定快速路径，保留有符号边界、反例和宿主差分测试。
- [ ] **14.3** 把形式化结果接回正式构建。按冷启动、热缓存、单文件与公共头变更分别报告耗时和波动，检查结果等价和回退成本。
- [ ] **14.4** 对真实大型工程继续剖析调度、剪枝、预取和优化生成代码的成本。实测提速与理论上界分开记录。

- [ ] **14.5** 06B/14A/B/03B/07A：基于现有 Strict Lean 条件定理，逐项证明 storage/loan、join 与 EH、summary 合成、资源/受控并发、运行检查和局部 LowIR 变换保持；实际 typed C++ → effect 对应及受支持 lowering/优化分别验收，明确 TCB 和未知边界，不声称整个 ISO C++ 或机器码证明。详见 [Strict 路线](docs/strict-development-roadmap.zh.md)。

核对入口　[构建证明](CX/docs/build-proof.md) · [测量记录](CX/formal/build/measurements.json) · [运行时证明](https://github.com/trotsky1997/CXC/tree/HEAD/formal/Division) · [冷、热和增量对照](CX/tests/performance_matrix.py)

## 15　人和 Agent 共用的诊断
- [x] 15B：关联诊断 reason 同 material/context 仅过期快照时报告 stale 而非 missing；当前同 ID 可用、不相关 material 不混入；实际 host C++23 正负例与递归/循环/限额原回归通过（tests/cxanalyzer_diagnostic_related_paths.cpp、15B草稿）。
- [x] 15B：真实 packaged hosted CXC C++29 syntax-only conversion failure 原始 stderr+JSONL facts→实际 CX consumer CX4004 typed actual/expected，移行/重复 occurrence/坏 sidecar 不附加且保留原错误，真实 host 联合测试通过（`tests/diagnostic_actual_facts_cli.py`、15B草稿）；非同坐标全源新鲜性/语义证明。
- [x] 15B：实际 CXC prospective destructor 无候选与歧义原始 ERROR: filename:line:column 消息，真实 host 消费保持错误、行列及 JSON exit1，并拒绝零/溢出/畸形坐标；真实 SDK C++29 修改 TU 编译通过（`tests/diagnostic_native_prefix.cpp`、15B草稿），不推断额外语义。
- [x] 15B：针对实际 SDK C++29 primary conversion ambiguous 新 CX4016 分类，保留原消息/位置、人类建议显式目标构造、不自动编辑，JSON exitCode1 与 ordinary/#error/warning 反例独立 host 实测通过（`tests/diagnostic_conversion_ambiguity.cpp`、15B草稿）；未宣称实际新版 CLI 整体通过。
- [x] 15B：真实 SDK C++29 editor_facts.cpp 的 const mapped range→optional 歧义独立复现，显式 in-place 后 SDK 源编译和 host 正反 mapped diagnostic regression 通过，主/相关范围映射、未映射舍弃及原记录保留（`tests/editor_mapped_diagnostics.cpp`、15B草稿）。
- [x] 15B：诊断 byte/tab/UTF8 display 坐标、未知或 line-only 不推断精确性、review/help 渲染保留 action，实际 host C++23 测试通过（`tests/diagnostic_location_review.cpp`、15B 草稿）。
- [x] 15A：结构化诊断消费者严格整数 ordinal、连续序号、位置类型与 group 协议，保留原始诊断；合成 sidecar 正反用例实际 host C++23 测试通过（`tests/diagnostic_facts_schema.cpp`，`docs/drafts/15A.md`），不代表 CXC 语义生产端验收。

- [ ] **15.1** 对照 GCC、Clang、Rust、JavaScript 工具和 Python，用项目调用、原因、相关源位置和带前提的修复建议组织第一屏。
- [ ] **15.2** 从 CXC 接收带类型的诊断事实，区分编译器证据、兼容文本和同名线索。终端和 JSON 使用同一份记录。
- [ ] **15.3** 覆盖类型、约束、不可复制所有者、语法、Strict 与 Cpp2 等诊断样例。检查新增诊断不会改变所测目标文件。
- [ ] **15.4** 为独立 `cxc --json` 编译提供机器协议，覆盖驱动、前端和链接失败、非 UTF-8 输出及兼容模式。保留进程状态和原始输出。
- [ ] **15.5** 诊断实现与编译器 typed facts 已进入本轮双平台联合自举及最终 Core；每平台 34 次实际诊断调用通过，覆盖 JSON Schema、人类终端/verbose、Unicode 列、隐私、链接、copy/conversion/concept 语义归因和内建 Cpp2 源行，前后整包深校验一致。配置查询的独立 safety 已知问题及下一批修复仍明确登记，持续扩大回归范围。

核对入口　[诊断设计](CX/docs/diagnostics.zh.md) · [JSON Schema](CX/schema/diagnostics.schema.json) · [诊断回归](CX/tests/diagnostics.py) · [独立编译驱动](https://github.com/trotsky1997/CXC/blob/HEAD/sdk/tests/compile_json.py)

## 16　cx-model：数据模型、JSON 与原生 Cap’n Proto
- [x] 16B：Capnp model alias 应用独立拥有嵌套输入与来源 map、保留未映射字段、重复 canonical 精确 duplicate_field，实际 C++23 正负例（tests/capnp_model_alias_ownership.cpp、16B草稿）；非 wire/RPC 验收。
- [x] 16A：JSON 模型诊断 max_errors=0 非空错误、单错误精确限量、多错误截断及有效输入、结构化格式与不回显拒绝负载，实际 host C++23 测试通过（`tests/model_variant_json.cpp`，`docs/drafts/16A.md`）。

- [x] 16A Model JSON owning 字符串源改写后不失效、重复 variant tag roundtrip 与嵌套 required/type 精确路径：实现、`tests/model_variant_json.cpp`、[16A 草稿](docs/drafts/16A.md) 先齐，实际定向 C++23 host 测试通过；不外推 Capnp/全模型。

- [ ] Cap’n Proto wire schema 显式槽位校验的 tuple extent 从类型取得，支持多字段实例化；重复 ordinal、重叠、越界标量及指针拒绝用例由实际 `cx test -p cx-native-capnp-wire-layout-test` 通过。
- [x] 16B：原生 descriptor union layout 独立 host C++23 测试通过（不同 tag 共用 scalar slot 合法、重复 tag/selector 位置冲突/越界拒绝；`tests/capnp_wire_union_layout.cpp`，`docs/drafts/16B.md`）；完整 wire/RPC 与 Windows 验收仍待完成。

- [ ] **16.1** 提供可独立使用的 C++ 库。以普通结构体为模型，支持显式成员描述和 CXC 静态反射，避免重复声明模型或依赖 Python 运行时。
    - [x] Luna 16A 新增 nested UTF8 所有权限定验收：实际 CXC SDK C++29 链接真实 phase09 Model/Core，source destroy 后拥有值和多错误诊断保留，记录2/UTF8字节6/内嵌NUL3/errors2/invalid offset2/index1 label；native 1/1 与 Python marker2/2，草稿完成。不重计旧 u8string 行，非完整 reflection/Windows/CLI。
- [ ] **16.2** 从 JSON 校验嵌套对象、数组、可空字段、必填项、默认值、别名、额外字段、数值范围和自定义跨字段规则。显式区分严格类型与允许的转换。
- [ ] **16.3** 一次返回多个带稳定编号、字段名和数组下标的错误。限制输入大小、递归与错误数量，默认避免回显敏感数据。
- [ ] **16.4** 由同一个模型序列化 JSON、生成 JSON Schema，验证往返、边界值和无法静态表达的约束。
- [ ] **16.5** 接入 CX 内置索引和离线项目，提供 Linux 和原生 Windows 样例、文档、错误协议与兼容说明。


原生 capnp 路线　cx-model 自身提供 Cap’n Proto 消息与模型接口，复用 Core 的有界字节、文本、拥有/借用、Result 与可选异步能力；常规消费通过原生头文件/模块及 CX 包完成。消息编码、Schema/IDL 与 RPC/capability 分别交付。格式约定依据 [Cap’n Proto 编码规范](https://capnproto.org/encoding)、[Schema 语言](https://capnproto.org/language) 和 [RPC 协议](https://capnproto.org/rpc)。

- [ ] **16.6** 在 cx-model 原生组件内提供 capnp 能力与独立按需链接入口，定义头文件/模块、Reader、Builder、拥有型模型转换及统一错误接口。JSON 与 capnp 共用模型描述，格式选择明确。
    - [x] 16B：直接 binding 公开命名模块真实 v16 aggregate import/link/test 1/1，215 transport bytes、4 composite rows、2 owning models、3 aggregate errors、1 bounded error、default XOR；16B 草稿完成，独立安装/CMake另计。
    - [x] 16B：独立 CMake 安装 Wire/Bindings/Streams，实测缺 cx/safety.hpp 后精确修正安装声明；官方 CMake3.31.6/Ninja1.11.1，独立 prefix-only BoundStreams 消费者 Host C++23 compile/link/CTest 1/1，221 字节/2帧/2拥有模型/2 writer rejects；草稿完成，CPS及其他包另计。
    - [x] 16B：独立 split native Stream→Wire→Core 工作区真实 v16 C++29 7 compiled/8 cached、两真实独立 archives、import/link/test1/1，83字节/4帧/2 owning/2EOF/2 interrupted；草稿完成，不替代 aggregate CPS 或 CMake。
    - [x] 16B：split Binding→Model native/Wire 重复模块提供者真实失败，窄化 cx-model-native 包并保留 aggregate 后实际 v16 import/link/test1/1，215 bytes/4 composite/2 owned/3 aggregate errors/1 budget，草稿完成；非 CPS、其他 split 包。
    - [x] 16B：独立 split Schema 重复模块提供者真实失败后窄化 Model 依赖，实际 v16 45 compiled/13 cached、独立 Schema archive、import/link/test1/1，四种查询、源 offset、3 errors、4 owning；草稿完成，非 CPS 或 RPC。
    - [x] 16B：独立 split RPC 实际 v16 窄化 Binding/Schema closure、13 compiled/58 cached、独立 RPC archive 和 import/link/test1/1，本地 batch 顺序/retained6,8/unknown/limit/cancel3/stop0；草稿完成，非 CPS/CMake/网络。
    - [x] 16B：独立 split StandardRPC 实际 v16 C++29 17 compiled/70 cached、独立 archive/import/link/test1/1，本地 bootstrap3/deliver2/callback1/cancel1/unknown1/queue0/owning answer；草稿完成，无额外 manifest 修改，非 CPS/网络。
    - [x] 16B：独立 split BoundStream Binding+Stream/narrow Model/Wire/Core 实际 v16 2 compiled/16 cached、独立 archive/import/link/test1/1，232 bytes/6 frames/4 decoded/2 rejects/2 writer/2 transport/2 owning；草稿完成，非 aggregate CPS。

    - [ ] 功能源码：原生模型 0.3、cx.model.capnp、cx.model.capnp.binding、cx.model.capnp.stream 的头文件、模块、workspace 包与独立 CMake 组件已交付。
- [ ] **16.7** 实现原生消息读取：segment framing、struct/list、基本数值、Text/Data、相对/far pointer 与 composite list；处理消息/segment/深度/遍历预算、截断及非法引用，返回带模型字段和消息位置的结构化错误。

    - [x] 功能源码：Reader 已接入完整消息指针树复制（含空 composite list 的结构布局）及单测源码。（Linux Host C++23/SDK C++29 native unit/Reader actual PASS：7段、224→200字节，空composite保留2data+1ptr结构，2复合行/2指针/3bit，源释放后拥有结果；草稿完成。）

    - [x] 功能源码：标准 segment framing Reader、相对/远指针、struct/list/composite、Text/Data、默认 XOR 及位置与预算错误已提供原生接口。（Linux Host C++23/SDK C++29 实际 native unit/Reader 368字节、1/5 segment、相对/跨段目标各1、16真值包括默认XOR、2位置与2预算错误通过；注册及草稿完成。）
- [ ] **16.8** 实现消息 Builder、arena/segment 归属与输出，明确对齐、默认值、列表及指针写入；Reader 借用生命周期和拥有型物化分别建模，保留部分失败信息。

    - [x] 功能源码：原生 Schema 解析匿名 union、动态列表插入/替换/删除、动态路径/union 更新、默认值与枚举查询模块 8 项测试通过。

    - [x] 功能源码：Capnp 动态 ListStream 复用真实 Reader/decode_path、schema pointer slot、union/default、逐元素预算与取消；field evolution 记录默认值变化及重新编码，native/module 和单测源码。（实际 v16 aggregate C++29 public schema import/link/test 1/1：默认列表7,8、停止未消费、inactive arm、element budget，40→56字节重编码逻辑值7不变、XOR0→14；16B 草稿完成，安装/CMake 另计。）

    - [x] 功能源码：拥有型分段 Builder、arena 别名/跨段引用、已失效/跨 Builder 句柄错误及标准消息输出入口已交付。（Linux Host C++23/SDK C++29 原生组合 unit/Reader 插桩通过：4 segment、104/104/34字节快照、独立456/789真值、foreign/expired各1、3输出拥有寿命；注册及草稿完成，非互操作保证。）
- [ ] **16.9** 实现 .capnp Schema/IDL 的原生读取与类型图，覆盖文件/类型身份、字段 ordinal、struct、enum、union、嵌套/import、默认值和分阶段的泛型/annotation；保留原始来源及演进约定。

    - [x] 功能源码：原生顶层常量提取与标量/enum 常量解析，保留位置及尚不支持的常量诊断；cx capnp constants 入口与单测源码。（16B Linux：此前真实 native SDK 与 fresh v17 expanded public13/13，标量/enum 三值、精确源位置、未解析诊断及草稿完成。）

    - [x] 功能源码：原生 capnp Schema evolution 诊断报告与 source-level owning JSON schema 元数据，包含嵌套类型、ordinal、默认值/union/annotations/定位和单元源码。（Linux Host C++23/SDK C++29 实际 owning source JSON + nested diagnostic unit/位置插桩通过：1427/1331 JSON字节、1默认、2 union、1 ordinal、1 annotation、5精确诊断位置；草稿完成，非wire/CLI。）

    - [x] 功能源码：已实现 struct 泛型参数/嵌套类型实参的解析与格式化、显式本地 generic derivative 专门化，配套类型替换与错误单测源码。（Linux Host C++23/SDK C++29 实际 parse/emit/specialize/emit/reparse/native layout 组合单测插桩 PASS；原始101/具体111字节、3字段、嵌套2层替换、两位置错误，草稿完成；非CLI。）

    - [x] 功能源码：Cap’n Proto schema 已接实际 bounded annotation declaration/application、目标和表达式元数据、保留源位置的 emitter 与 CLI JSON、原生单元源码。（此前真实 SDK 原生与独立插桩，fresh v18 public 已实际通过，草稿完成。）

    - [x] 功能源码：Interface parser 读真实 using/import 与标准 dotted 类型名称；跨 schema 的方法 request/result 类型复用 import graph linker/native bound codegen，写解析和生成单元源码。（16B Linux：实际 CXC SDK C++29 原生生成器、新生成头文件独立真实编译/执行均通过，导入结构列表/枚举和独立所有权插桩、草稿完成，非 CLI 或远程 RPC。）

    - [x] 功能源码：Cap’n Proto import graph 的跨文档类型名称解析、确定性链接及来源映射接入实际 layout 与 generate-bound，保留根声明名和真实字段 ordinal，追加测试源码。（16B Linux：实际 SDK C++29 生成器及独立生成头文件消费通过，4 来源/8 provenance/4 root ordinal，真实 208 字节 wire 与拥有数据插桩，草稿完成；非 CLI。）

    - [x] 功能源码：Cap’n Proto 本地 import graph、声明来源、别名及 standalone interface/method IDL parser 已接 cx capnp imports/interface。（16B Linux：此前真实 native SDK 解析与链接，以及 fresh v17 extended public 7/7，真实 using token byte offset/column、来源及接口查询，草稿完成。）

    - [x] 功能源码：明确文件 ID、十进制 ordinal、struct/enum/nested、匿名 union、List、默认表达式及 import 引用的原生 IDL 解析、Schema 输出与结构化位置接口已写入。（Linux Host C++23/SDK C++29 原生实际 IDL parse/emit/reparse unit+source position 插桩通过：332→336字节、4字段、2嵌套、1 import、真实正常字段和错误位置；草稿完成，非CLI/link。）
- [ ] **16.10** 将显式描述符与 CXC 反射模型映射到 capnp，显式声明稳定字段编号、类型与默认值；支持数组/列表、嵌套、可空策略、别名和多个字段错误。

    - [x] 功能源码：cx-model 原生 JSON std::variant 带显式 alternative index/value 及 oneOf schema，支持重复类型、monostate、嵌套/递归模型与结构化错误。（Host/SDK 实际递归树、重复类型0/1、monostate2、owning text、4 schema branches、嵌套和缺失错误；草稿完成，native JSON 非 Capnp variant。）

    - [x] 功能源码：Cap’n Proto List 元素类型与声明元数据查询接入原生 Schema 工具及单元测试源码。（16B：Host/SDK 真实 primitive/struct/nested enum Reader 合并单元与拥有元数据/ID/深度插桩通过，草稿完成。）

    - [x] 功能源码：原生 nested descriptor 产生实际 Schema Document，动态编码与 bound codegen 消费同一模型；聚合 alias、enum、Data 字节、union、必填字段及嵌套字段路径错误。六组单元及综合 workflow 测试源码已接入。（Linux Host C++23/SDK C++29 实际 generator+新生成header consumer均编译运行通过：3183源码、240→240 wire、2模型、真实enum/Data/union/嵌套默认、5聚合错误+1必填；原有单测与workflow源码登记、草稿完成；非RPC重测。）

    - [x] 功能源码：原生描述符 Schema 输出、模型输入别名及冲突处理，动态编码使用显式结构和字段编号（含单元测试源码）。（16B：Host C++23/SDK C++29 真实 emitted schema 重解析、动态 wire 与 Reader/别名冲突插桩 PASS，草稿完成；非 CLI/RPC。）

    - [x] 功能源码：CXC/cx-model 显式字段序号 descriptor 生成器支持 wire type override（包括显式嵌套和 list 类型）、默认表达式、alias metadata、重复/缺失的多字段诊断和实际 schema CLI 默认字段输出及源码测试。（16B Linux：真实 SDK 显式 descriptor 生成 141B schema，独立 fresh v17 public layout/encode/decode 实际 144B、稳定 ordinal、默认7、alias 及错误汇总，草稿完成；非自动反射。）

    - [x] 功能源码：capnp constants 支持原生 pointer 常量及嵌套 list/struct 数据字节、bits/字段名输出，已有 scalar 路径保持，源码测试。（16B Linux：此前实际 native SDK 常量测试与 fresh v17 public expanded11/11，真实6常量、bits42、Data3字节、signed list及 nested struct/诊断、stdout/file一致，草稿完成。）

    - [x] 功能源码：动态 schema 路径选择从 wire Reader 直接定位指定字段、活动 union、结构列表/元素并只物化最终值或子树，保留路径错误与边界；单测源码。（16B：真实 Host/SDK 组合 native unit/Reader 活动 union、list/element/subtree 与精确实际访问量、边界/所有权插桩 PASS，草稿完成；非 RPC/CLI。）

    - [x] 功能源码：动态 schema 布局驱动 JSON 与 Cap’n Proto 消息 encode/decode，支持精确整数、默认标量、Text/Data、列表、嵌套结构、union、枚举与字段路径错误；普通/packed CLI 及单测源码。（16B Linux：既有 native SDK Reader/布局单测及 fresh v17 extended public11/11，真实112/45字节 unpacked/packed、UInt64 max、三默认值、嵌套及 union/字段错误保留输出，草稿完成。）

    - [x] 功能源码：显式 wire_schema、scalar/pointer field、稳定 ordinal 与物理 slot 分离、拥有模型转换及原有字段规则和多错误汇总已接入。（16B：Host/SDK 实际组合 unit/Reader 四物理 slot 与 XOR default、拥有模型、多错误三路径插桩 PASS；草稿完成，非 RPC/第三方。）
- [ ] **16.11** 提供 .capnp 到模型/模块以及模型到 Schema 的原生生成入口，纳入 CX 生成文件图和配置，记录生成来源；普通用户消费接口由自身实现承担。

    - [ ] 功能源码：Native generator actions builtin capnp 进入普通生成文件依赖图、实际 IDL/header/module 生成及编译输入，保留真实导入/产物来源，配套原生示例与单元源码。

    - [x] 功能源码：原生 Capnp generated-files planner 保留 source identity、依赖与实际 header/module/interface source，组件和单测源码。（实际 Host C++23/SDK C++29 13-TU 双编译链接运行通过，真实 Person/Row/Status/import，669/703/3562 字节、依赖2/1去重、missing loader/identity、真实生成内容比对；16B 草稿完成，CLI graph/downstream module另计。）

    - [x] 功能源码：cx capnp generate-module 通过原生 standalone/bound 生成器拆出 C++ global fragment 与 export 正文，真实普通 CLI 入口和源码测试。（真实 v18 public 输出、独立 SDK/模块编译链接运行及插桩均通过，草稿完成。）

    - [x] 功能源码：原生 schema Markdown 引用文档生成（嵌套/enum/union/位置/布局）接 cx capnp docs；新增拥有型内存 schema bundle 的导入图解析和按接口身份/方法 ordinal 的继承索引，附单测源码。（16B Linux：此前实际 SDK 本地 schema bundle/继承 ordinal 单测及 fresh v17 extended public9/9，1302B Markdown 和实际 file/JSON、一致来源与拒绝，草稿完成。）

    - [x] 功能源码：导入图驱动生成索引，保留拓扑顺序、模块/头文件名、依赖、生成内容和失败信息；cx capnp codegen-index 与单测源码。（此前真实 SDK 原生与独立插桩，fresh v18 public 已实际通过，草稿完成。）

    - [x] 功能源码：cx capnp specialize 接实际解析、具体类型实参替换与 schema emitter；具体 schema 可继续 layout/generate-bound，CLI 用例源码。（16B Linux：既有 SDK specialization 单测及实际 fresh v17 extended 9/9，具体 TextBox parse/layout/generate-bound、1294B C++、精确 ordinal 和错误不覆盖输出，草稿完成。）

    - [x] 功能源码：cx capnp generate-interface 复用实际显式本地 loader 和导入声明的 native wire model，附可读 interface imports 来源，保留独立接口生成的实际入口。（16B Linux：此前 SDK 真实生成头/消费者单测及 actual v17 public targeted 2/2，显式 local imports、source path/line、重复文件及错误保留，草稿完成。）

    - [x] 功能源码：生成 bound 类型前直接复用本地 import graph linker 与原有 native wire layout；导入来源与链接名称在 layout JSON 中公开。（16B Linux：真实 SDK linker/layout/generator 与 actual v17 public targeted2/2，8 provenance/3 imports、layout 与 bound file equality，草稿完成。）

    - [x] 功能源代码：原生 cx capnp generate-interface 已使用实际 Schema layout 生成带稳定字段 ordinal 的拥有型 request/result、cx_capnp 描述和本地 ServiceMethod 绑定；导入类型解析源码已纳入 schema 组件。（16B Linux：实际 SDK 新生成头独立 codec 消费及 actual v17 public targeted2/2，3516B真实 request/result 代码、稳定 ordinal 与绑定，草稿完成；非远程 RPC。）

    - [x] 功能源码：显式 model field/ordinal 的 .capnp 描述符生成 API 已写入 CX Model，包含模型到 schema 的单元测试源码。（Linux Host C++23/SDK C++29 原生 emit_model 单测与实际 .capnp source reparse 插桩通过：79 字节、2 显式序号字段、默认9、2 missing 诊断、1 拒绝；草稿完成。）

    - [x] 功能源码：原生 Cap’n Proto wire layout 与 generate-bound 生成器已接 cx capnp layout / generate-bound，支持首批真实 struct、字段默认值和 union 描述符，并编写 schema layout / bound codegen 单元测试源码。（16B Linux：既有 native SDK 替换布局/绑定生成和独立真实消费，以及 fresh v17 public targeted2/2，6 ordinals、1 enum default、2 union discriminants、6546B 真实代码，草稿完成。）

    - [x] 功能源码：cx capnp parse/format/generate 已消费原生 IDL AST，生成 owning C++ 类型及 ordinal 元数据；自动 wire 布局与实际绑定生成继续推进。（16B Linux：实际 v17 public parse/format/generate 与独立 SDK 编译运行真实1274B生成头，6稳定 ordinal、模型拥有数据、错误保留输出，草稿完成；新显式默认值 CLI 另验。）
- [ ] **16.12** 支持标准消息流与 packed/unpacked 形式的明确选择，处理分片输入、多消息边界、部分读写与预算；先完成格式行为和资源释放。

    - [x] 功能源码：动态 wire patch 复用原 Reader/Writer，支持 inactive union、null struct 默认值、结构/列表路径更新以及失败保留原消息。独立包源和测试源码。（16B：Host/SDK actual native unit/Reader composed three edits、三失败消息保持及原消息 owning 插桩 PASS，独立源登记及草稿完成；非包安装或 RPC/CLI。）

    - [x] 功能源码：运行时 union 成员选择与 discriminant 实际接入动态编码，支持独立读取/设置及字段错误（含单元测试源码）。（16B：实际 Host/SDK unit/Reader discriminant 单字节修改、普通字段保留、字段错误与 conflicting arm 插桩 PASS；草稿完成，非 RPC/CLI。）

    - [x] 功能源码：原生 MessageSequence 拥有输入缓冲，逐条读取 packed/unpacked 帧并保留有限消息数量、partial 成功/错误；公共 wire 模块及单测源码。（Host/SDK 原生通过，恢复后鲜 v16 三成员 workspace 实际公共 wire import/link/test 1/1，frames4、partial2、limits2、owned2；草稿完成，独立 CMake/CPS 另计。）

    - [x] 功能源码：BoundStreamReader/write_bound_message 复用实际 wire FrameDecoder 和 typed model codec，packed/unpacked、多帧、独立 wire/模型诊断，独立公开模块及测试源码。（Host/SDK 原生及实际 v16 三成员 aggregate workspace 90 编译动作，八个命名接口，import/link/test 1/1；232 字节、6 帧、4 解码、2 拒绝、2 writer、2 transport errors、2 owning survivors；草稿完成，安装/CMake 另计。）

    - [x] 功能源码：packed/unpacked 标准消息、增量 FrameDecoder、StreamReader 与 write_message，包含部分输入/输出、截断、EOF 和预算错误。（Linux Host C++23 / SDK C++29 原生编译运行均通过：68 分片字节、64 等待、4 增量及4 stream 真值帧、4 EOF、短写23/24、截断及限额错误各1；单测插桩及草稿完成。）
- [ ] **16.13** 单列 Cap’n Proto RPC/capability 阶段：interface 调用、导入/导出引用、promise/cancellation、pipelining 与连接生命周期，按实际实现声明范围。消息序列化完成状态与 RPC 完成状态分别记录。

    - [ ] 功能源码：原生 cx-model 静态包清单纳入 73 个完整 Cap’n Proto 实现源及 8 个命名模块接口；实际安装后的 C++23 消费者编码和解码拥有的结构和列表。

    - [x] 功能源码：已交付的 RPC 范围为 caller-owned 单连接和同用户本地 IPC，支持标准消息、senderHosted 根/结构体字段能力、问答、取消、承诺管线与释放；序列化和 RPC 模块独立记录。标准 RPC/IPC 最新 9 项测试通过。

    - [x] 功能源码：Cap’n Proto StandardClient/StandardServer 可将尚未消费的结果承诺作为根能力或结构体 pointer-field 路径调用，使用实际 Finish/Release 和本地会话生命周期。（真实 Host C++23/SDK C++29 18-TU native 双运行通过，server field42/callback1，local field42/root100/callback2，4 delivery、3 Finish/Release、queue/pending/exports0、2 owning；16B 草稿完成，非网络/第三方。）

    - [x] 功能源码：原生 Cap’n Proto interface/extends、方法参数/返回类型、声明索引、源码导出、JSON、文档和依赖类型引用已实测，模型模块 13 项测试全部通过。

    - [x] 功能源码：实际 schema 接口声明、方法及 extends 解析，基于源声明构建继承索引和 RPC 返回 capability 路径，原生 Model 模块 8 项测试通过。

    - [x] 功能源码：调用者拥有的 Cap’n Proto RPC 返回 payload capability 路径选择与 public module 入口已实现。（实际 v16 aggregate C++29 import/link/test 1/1，160 wire bytes、值42、字段/根 descriptor、两种 absent path、payload release 后两独立结果；16B 草稿完成，无网络/CMake/CPS 声明。）

    - [x] 功能源码：Schema enum 与 enumerator 名称/ordinal 的拥有型查询、compiled layout 默认字段值/嵌套/union policy 查询、现有动态消息的显式 union alternative patch 已接公开模块和原生包，含单元源码。（实际 v16 aggregate C++29 import/link/test 1/1，enum ordinal1、nested default9、2错误、union tag0→1/value55、保留 title、原72/更新88字节；16B 草稿完成，安装/CMake另计。）

    - [x] 功能源码：普通 StandardServer bootstrap 及显式 caller-owned capability result 使用 PayloadExporter 管理 wire ID、pending Finish、引用计数和拥有型结果，可直接调用收到的 root result capability。（真实 Host C++23/SDK C++29 17-TU 双运行，1496 wire bytes、两返回复用 wire ID、first Release 后可调用42、4 Finish/3 Release、final pending/exports0、2 owner results；16B 草稿完成，非 CPS 或外部网络。）

    - [x] 功能源码：原生 Cap’n Proto Schema 拥有型声明路径/ID 查询、嵌套声明及实际 interface index 的方法；动态字段/列表路径查询提供稳定 PathError 类型并保留已有 decode_path 和 streaming API。（16B：Host C++23/SDK C++29 实际组合 unit/真实 owning 声明与 method index、wire 查询和流式值生命周期插桩通过，草稿完成。非 RPC/CLI/module。）

    - [x] 功能源码：Schema 解析后的声明路径或显式 ID、字段名或序号的拥有型精确字段查询已纳入模块、头文件和原生包。（实际 v16 aggregate workspace C++29 import/link/test 1/1，四种精确查询、三种错误、真实 source offset、四个拥有结果跨文档销毁；16B 草稿完成，安装/CMake 另计。）

    - [x] 功能源码：标准 RPC 调用端支持已取得的 capability、Bootstrap 待决调用、显式引用释放和消费，提供有界 StandardLocalSession 消息队列、取消和单元测试源码。（实际 Host C++23/SDK C++29 18-TU native compile/link/run 双通过，Factory acquired call90、bootstrap/pending limit、消费/取消/显式 release/过量与释放后拒绝、callback 真实计数/最终 queue0 pending0；16B 草稿完成，非 external/CPS。）

    - [x] 功能源码：新增 cx-model-capnp-standard-rpc 与命名模块，真实 Capnp rpc.capnp Bootstrap、Call、Return、Finish、Release、拥有 payload/能力指针、问答/引用生命周期、typed StandardClient/StandardServer 和根 bootstrap 目标，实际原生 Greeting 示例及单元源码。（实际 v16 aggregate module 1/1 与独立 CMake3.31.6 Host C++23 六组件 prefix-only install/consumer，152 producer actions，Greeting 和 StandardStream CTest 2/2，176 wire bytes/3 messages/typed lifetime；16B 草稿完成，CPS/网络/第三方另计。）
    - [x] 16B：标准 RPC aggregate 独立公开命名模块，实际 v16 C++29 import/link/test 1/1、3 bootstrap、2 call/return、1 callback、1 cancel、1 unknown method、最终 queue 0、结果独立所有权；16B 草稿完成，本地内存路径，CMake/CPS/外部传输另计。

    - [x] 功能源码：原生 Capnp PointerReader/Builder 提供明确 RPC capability index 读写，原 data codec Struct/List 继续拒绝 capability，检查 wire tag/reserved bits 与 owning arena 范围，实际消息及错误单元源码。（真实 Host C++23/SDK C++29 actual wire TU+registered unit 双运行，root/struct/list 3索引、4 data拒绝、null/reserved各1、arena bounds2/expired1、scalar17、16/64字节 owner；16B 草稿完成，普通本地数据，非外部调用。）

    - [ ] 功能源码：实际 CapnpClient 拥有明确本地 MessageStream、Request/Capnp Multiplexer 与 pending group，实现乱序多调用、取消迟到响应、单次拥有结果、deadline/预算和连接生命周期；普通 greeting 例子与本地 RPC 源单测已接。标准 Cap'n Proto transport 保留后续。

    - [x] 功能源码：本地 typed client、promise fanout 及真实 interface dispatch/method table bridge 已接现有 LocalRpcSession 与引用表，处理 fulfilled 响应释放、fanout 回滚、取消和 RAII；综合 Schema→wire→typed RPC 测试源码已登记。（Host/SDK 实际 Schema→104B wire→7 dispatch、4 callback、fanout children2/rollback1、explicit cancel、fulfilled/pending RAII、pending0；草稿完成，本地非网络。）

    - [x] 功能源码：本地 interface/ordinal 分派表、拥有型结果解码与 typed continuation 接入现有 RPC pipeline（含单元测试源码）。（Host/SDK 实际2 routes、真实拥有 hello world!、未知 route、重复 consume、pending0；草稿完成，仅本地。）

    - [x] 功能源码：原生 Capnp CapabilityRefs 的 move-only owning retention lease 接既有 generation/resolve/release，实际 local 引用寿命 API 和单测源码。（Host C++23/SDK C++29 实际通过；3 对象析构、move/assignment、重复 release、旧 generation 拒绝与新代替换；草稿完成，本地非 RPC 验收。）

    - [x] 功能源码：LocalCancelSession owning queue 与 Questions、deadline/stop，本地同步 pump 后取消或释放真实响应，源码测试。（Host C++23/SDK C++29 实际3 dispatch、消费/释放各1、dispatch后抑制1、调用前取消2、真实 Reader 32B/42、pending0；草稿完成，仅本地同步非抢占。）

    - [x] 功能源码：Local RPC 批量调用带 deadline/stop 与实际本地 session pump/cancel，单测源码。（Host C++23/SDK C++29 实际6 dispatch、3 有序响应、partial/queued/unsubmitted cancel、expired/zero budget、pending0 与保留44；修复 pending 提前丢弃，草稿完成，仅本地。）

    - [ ] 功能源码：本地 Capability/ServiceRouter 新增拥有型有界顺序批调用，逐请求保留结果并处理取消，公共 RPC 模块及单测源码。

    - [ ] 功能源码：能力表的导入/导出 ID、代际引用计数和连接关闭释放已接本地 RPC 公共 API/模块/单测源码；跨进程 RPC 协议仍待拓展。

    - [x] 功能源码：LocalPipeline 根据父 RPC owning 结果衔接后继调用，限制队列、保留取消和结果单一归属，接实际 LocalRpcSession 与单测源码。（Host/SDK 实际4 dispatch、2 callback、chain13/independent101、queue limit/cancel、remaining0；pending 状态修复、草稿完成，本地非远程。）

    - [x] 功能源码：interface codegen 生成 make_router 与逐方法 add API，真实多方法 route 组合和生成器源单元。（Host/SDK 实际生成4965B header 并独立编译运行，两路由 hello Ada/42、callback 各1、未知 route 拒绝；草稿完成，仅本地 native。）

    - [x] 功能源码：ServiceRouter 实际按 interface_id/method_id 组合多个本地 typed ServiceMethod，只使用一个 CapabilityTable entry，真实 LocalDispatcher 与重复/预算/取消单元源码。（Host/SDK 实际单 entry 双 route，同 ordinal 不同 interface，结果13/42，重复/route/table/request budget、取消、代际释放复用；草稿完成，仅本地。）

    - [x] 功能源码：本地 capability promise/pipeline 已接真实 LocalRpcSession、CapabilityTable、排队、解析、取消与关闭；独立 RPC 包及单测源码已登记。（Host/SDK 实际4 dispatch、pre/post resolve FIFO 结果11/33/55、取消/failed/rollback/close 及 pending0；草稿完成，独立安装和远程另计。）

    - [x] 功能源码：LocalRpcSession 已连接实际 CapabilityTable retain/release、FIFO pump、Question 生命周期、取消、关闭及响应预算；typed service binding 与独立 cx-model-capnp-rpc 原生入口已写入。（Host/SDK 实际 FIFO 10/20、typed11、响应预算32B、retain/release、cancel/close、pending0；草稿完成，独立安装/网络另计。）

    - [x] 功能源码：本地 capability 引用表、question 生命周期、直接方法分发与成对有界内存 transport 已实现，包含取消、关闭、资源释放和单元测试源码。标准网络 RPC wire 继续推进。（Host/SDK 实际32B frame、dispatch value11、背压恢复20、peer拒绝30、取消/预算、对象析构及 pending0，草稿完成；不声称网络 wire。）
    - [x] 实际新 CX native_capnp_cli.py 1/1 通过：真实 C++ 头及模块生成、MSVC 构建计划生成/编译阶段；没有宣称 Windows 实际 MSVC 编译执行。
- [ ] **16.14** 编写原生编码、Reader/Builder、Schema 演进、union/default、Text/Data、消息边界、预算/错误与借用生命周期的单元测试源码，以及 C++/Cpp2 使用例。

    - [ ] 单元测试源码：wire、Builder、stream、model、artifact report、Schema/parser/emitter/codegen 及 CLI 用例与 C++/Cpp2 使用例已写入；未运行。
- [ ] **16.15** 将 capnp 原生能力用于适合的 CX/CXC 结构化模型和按需 GPUI 应用数据，接入离线包、文档和错误协议；现有 JSON、LSP/DAP 等公开格式继续按各自协议使用。

    - [x] 功能源码：实际 cx-build-artifacts/1 构建报告及 GPUI owning view-model 已采用原生 capnp；cx capnp artifacts-encode/artifacts-decode 接 packed/unpacked 显式格式，普通 JSON 仍可用。（真实 v18 public 输出、独立 SDK/模块编译链接运行及插桩均通过，草稿完成。）

核对入口　[模型手册](CX/docs/model.zh.md) · [模块源码](CX/cx-index/sources/cx-model/) · [示例](CX/examples/model-team/) · [错误协议](CX/schema/model-errors.schema.json) · [回归测试](CX/tests/model.py) · [reflect-cpp](https://github.com/munich-data-engineering/reflect-cpp) · [Pydantic 模型](https://docs.pydantic.dev/latest/concepts/models/) · [Pydantic 错误](https://docs.pydantic.dev/latest/errors/errors/)

## 18　CX Core：现代 C++ 基础库与应用 API
- [x] 18B：OwnedLineStream 同步 LF/EOF read 中 stop 在行/EOF 前观察且 terminal 不再读取，实际 host 正负控制（tests/owned_line_stream.cpp、18B草稿）；非 OS cancellation 证明。
- [x] 18A：Ring<T,N>::try_at FIFO 逻辑索引、环绕/常量与可变 lvalue 借用/临时拒绝/out_of_range，实际 host 102 检查（tests/core_ring.cpp、18A草稿）；非 Strict 完整证明。
- [x] 18A：ByteCursor 长度前缀逐记录 max_payload 限额、payload_limit 精确前缀 offset、原子失败/零/截断区分、旧 no-arg 保持，实际 host（tests/core_byte_cursor.cpp、18A草稿）。
- [x] 18B：SpanReader/SpanWriter seek 有界绝对定位、endpoint、越界不修改与 EOF 后 rewind，实际 host 80 检查通过（tests/core_memory_stream.cpp、18B草稿）。
- [x] 18A：Buffer::copy_slice 独立拥有字节切片、endpoint empty/超界/溢出 ErrorCode::out_of_range 与 operation slice，实际 host（tests/core_buffer.cpp、18A草稿）。
- [x] 18A：TextBuilder append_repeat(TextView,count) 完整预算预检查、UTF8/内嵌 NUL、空/零、超预算不修改、take 独立所有权实际 host C++23（tests/core_text_builder.cpp、18A草稿）；非 native module 执行。
- [x] 18B：分离式重复选项错误索引指向选项而非值，非法值仍指自身；选项形值所有权和 -- 缺值实际 C++23 通过（tests/core_app_arguments.cpp、18B草稿）。
- [x] 18A：ErrorAccumulator 错误路径拥有、读取后同路径稳定顺序、容量/零容量、Result 及 clear 保留 limit，真实独立 host C++23 回归通过（`tests/core_error_accumulation.cpp`，`docs/drafts/18A.md`）。

- [x] 18A `tests/core_owned_text_slice.cpp` 相对 UTF-8 子切片合法字符末端 split 与续字节 invalid_boundary，真实 GNU C++23 host 运行通过，[18A 草稿](docs/drafts/18A.md) 完成。
- [x] 18B `tests/core_http_default_trailers.cpp` 非空 trailer exact budget、少一字节拒绝、失败重试与重复结束，真实两实现单元 host compile/run 通过，[18B 草稿](docs/drafts/18B.md) 完成；不外推所有 HTTP/资源。

- [x] OwnedTextSlice 的正确 split prefix/suffix、UTF-8 边界与空切片；move 后清空 owner 描述，避免空视图指针差。实际 CX 原生边界及所有权单测通过。

让普通 C++ 项目从有界下标和一次文件复制开始，按需接入异步运行时、进程、网络、模型与 HTTP。参考 Boost 的按需组合、libuv 的资源生命周期与 Bun 的常用入口。基础 SDK 不强制引入事件循环、网络、GPU 或 Lean。有界值、Result 已由 cxrt 实际采用；迁移安装的路径组件 UTF-8 检查也已改用 Core，并在 JSON 错误中报告脱敏的字节偏移。

源码包 `cxcore@0.7.0` 与 `cx.core` 已包括 TextView、拥有型 Text/Buffer、原生 Path、同步 exact/transfer、SpanReader/SpanWriter、StaticVec 和 FIFO Ring；直接字符数组保留长度及内部 NUL。新增 `read_bytes/read_text` 有整流大小上限、最多一字节超限探测和跨块 UTF-8 检查。0.4–0.7 的相应用户项目已在 Linux、Windows 完成离线依赖、Strict 六项 C++29 配置编译运行。所有旧材料保持不可变。`cx-model@0.2.0` 增加复用的叶类型校验/序列化/Schema 定制点；`cxcore-model@0.2.0` 以 `cx.core.model` 对接 Text/Path，两平台均已完成五单元冷构建、运行和头文件/模块混合调用。Windows 模块局部静态常量的 COMDAT 链接缺陷通过 CXC 正规补丁解决，真正的全局重复定义仍拒绝。CX 的 JSON 进程流也已采用 Core UTF-8 检查，避免先序列化完整输出来试探编码。Arena 的可变重借用独立跟进，不因此放宽 Strict。最终 SDK、文件身份与快照、原子替换、异步及各行的完整验收仍未完成，18.1–18.9 保持未完成。

第一批文件功能源码增量　复用已有 Core 0.8 的同步文本写入及文件身份，在 `cxcore-fs` 0.4 开发工作区接入 `File::position/seek`、拥有路径的 FileRef、有大小上限的整体读取、可重复读取的内存 Snapshot、路径目标 `write_bytes/write_text`、同目录暂存的 `write_atomic`，以及元数据、创建目录、重命名、非递归删除和有限目录遍历。提供 `<cx/fs.hpp>`、`cx.fs` 模块、独立 CMake `CX::CoreFS` 目标及五个本地 CX 示例；基础 Core 不引入文件后端。实现和调用入口见[文件功能开发工作区](CX/examples/core-files-next/README.md)。本轮按用户要求不编译、不运行、不测试、不核验哈希、不交叉审查、不建立基线；这是未验证的源码增量，未更新公开 SDK 或注册表发行记录。内存快照不声明源的时间点一致性，原子替换未请求崩溃持久化。18.1–18.9 的大项保持未完成。

第二批并行功能源码　16 个 Luna 任务按 8 个并行槽位补位，接入有界 ErrorContext、UTF-8 文本分割、整数解析、端序二进制/LEB128、LineReader、保留未写尾部的 TransferSession、File::read_at/FileRegion、glob、临时资源及有界文件复制。可选 cx.async 提供协作取消、Deadline、有界通道与阻塞作业 Executor；cx.app 提供显式 argv 同步进程、环境变量和参数解析。四个本地源码包及 16 个示例通过头文件、模块和独立 CMake 目标组织，见[第二批功能说明](CX/docs/core/next-implementation.md)。xmake 当前目录采集器源码另推进 01.19。所有内容为未编译、未运行、未校验的源码增量，不新增平台兼容、性能或发行成功结论，不改变公开 SDK 与旧版注册表材料。18.1–18.9 大项仍未完成。

后续组合 API 源码增量　增加 `fs::write_atomic_from`，通过调用者 scratch 分块传输后原子提交；`app::run_capture` 提供有上限的 stdout/stderr 二进制捕获；可选 `cx.config` 把模型文本读取与原子保存连接起来，保留多处模型错误；`async::JobGroup` 管理有界作业、取消与收尾。开发工作区包含 20 个示例，模型与配置依赖按需分开。所有新增能力仍为未编译、未运行、未校验源码；完整协程 I/O、网络/HTTP、持久化和各行完整范围继续未完成。

网络与 HTTP 源码增量　可选 `cx.net` 提供数字端点、同步 DNS、TCP/UDP；`cx.http` 提供 URL、头字段、HTTP/1.1 head/body、同步明文客户端、单请求服务、路由与按需模型 JSON 桥。提供三个本地开发包、六个用法示例及独立 CMake 目标，见[网络与 HTTP 工作区](CX/examples/core-network-next/README.md)。HTTPS、协程 I/O、deadline、连接池及完整平台交付继续未完成。本批未编译、未运行、未测试、未校验，18.1–18.9 不因源码写入而勾选。

正则与清单字段源码增量　新增可选 `cxcore-regex` / `cx.regex` 与 Core Regex API，包含 ECMAScript 字节模式编译、整串/搜索/连续匹配、捕获、分割与替换。CX 清单与项目模型接入 `native.sources`、`native.sources-release` 中的显式模式表及 `native.exclude`，配置合并后有界展开为既有源文件列表；字面字符串保持精确路径语义。入口见[正则开发工作区](CX/examples/core-regex-next/README.md)。当前没有硬执行步数/时间保证或取消能力，更广 workspace/测试/诊断字段及完整交付仍待推进；所有内容未经编译、运行和校验，18.10–18.13 保持未完成。

应用组合源码增量　增加 lazy Task、协作事件循环/定时器、query/multipart/middleware、显式文件响应、模型 JSON Lines 及 Executor 组合。原生模式消费者与 `cx patterns` 接到 CLI，workspace/测试/诊断/条件的项目消费继续推进。首轮普通 C++23 定向编译已有部分通过，部分接口衔接错误正在修正；实际运行范围单独记录，不代表 Strict、Linux 或完整 SDK 验收。见[组合说明](CX/docs/core/application-compositions.md)。

- [ ] **18.1** 划分基础库、官方模块、应用包和开发依赖。验证旧接口、头文件、模块、独立消费、离线安装及最小链接闭包。
    - [x] S01 基础库安装：正式 CXCoreBase component、新 Hosted CXC、独立安装前缀 find_package(CXCoreBase) + CX::Core，以及同安装目录公开 cx.core named module 与真实静态归档的独立编译链接运行。实际两种消费者 PMR/clone、数值42与除零、公开脱敏/状态均通过；18A 草稿完成。非新版 CX workspace / 用户发行版 / Regex CPS 安装。

    - [ ] 功能源码：CX Regex 作为 Core 官方扩展加入两个平台的 CPS 自用导出布局，实际独立安装消费。
- [x] **18.2** 统一可恢复错误、正常缺失、部分副作用、错误上下文与诊断编号。验证异常、分配失败和脱敏。
    - [x] 18B：exact transfer 最后已确认写入后取消（pending 0 仍非成功）、正常完成及零字节无端点调用，实际独立 host C++23 测试通过（`tests/core_transfer_progress.cpp`，`docs/drafts/18B.md`），不代表真实网络。

    - [x] 功能源码：Core 错误因果链与流式记录、正则 token 源偏移、文本行选择及替换模板共 6 项模块测试全部通过。

    - [x] 功能源码：新增 CX Core 拥有型 ErrorReport、cause/context、typed fields、partial side-effect 及有界树格式化，正常 Core CMake/native/module 和单位源码。

    - [x] 功能源码：Core 多字段 ErrorAccumulator 及 ErrorContext 拥有路径，源码测试。
- [x] 18A：Ring try_emplace 非可移动类型、满/零拒绝构造；discard_front 无移动析构和环绕复用，真实 host/SDK C++29 119 checks 编译链接运行通过（18A草稿），非 Strict/module。
- [x] 18A：StaticVec try_emplace 原地构造不可移动/复制 T，满/零不调用构造、clear/retry 和异常保证；实际 host 与 SDK C++29 97 checks 编译链接运行通过（18A草稿），非完整 Strict/module。
- [x] 18A：OwnedTextSlice 非拥有 utf8/view 仅 lvalue，拒绝临时对象及 const rvalue 视图，拥有子 slice 保持；实际 GNU C++23 和 SDK C++29 编译链接运行通过（18A草稿），非完整 Strict。
- [ ] **18.3** 定义拥有、借用、分配器、集合与视图失效规则。用 Strict 和普通编译器检查移动与跨挂起误用。
    - [x] S02 独立容器消费：正式 CoreBase 同源静态归档一次构建及独立安装；外部双TU纯头及安装 cx.core importer→header bridge 跨TU真实链接运行，11/11步骤通过，实际容量、FIFO7/11、矩阵24/identity42924/padding、Buffer独立副本42（18A S02草稿；不代替S04完整公开模块）。
    - [x] S02 公开集合：StaticVec/Ring checked integer/Bounded live index、不可移动元素/容量/空/异常及物理借用；GNU23/新Hosted29 及真实 cx.core import 实际 unit/析构/借用 trace 通过（18A草稿）。S30 Strict/Lean 另计。
    - [ ] S02-r2 唯一自有 cx::Result/Unexpected 必要基础修订：真实 Native constexpr/active alternative、move-only、void、同T/E、checked wrong access捕获、throwing transition rollback、独立alloc/lifetime测试已运行；CoreBase 七实际GNU/Native源、GNU十相关用户均通过。新 Native Strict 尚待真正验证，当前不勾。
    - [ ] S02-r2 当前 Native CX 使用者入口：实际源码-only native profile 的两TU build/run、禁止cc1plus真实流程由独立任务执行通过；正式Native Strict入口及纯内置链接当前仍待同一实际gate，不勾阶段。
    - [ ] S02-r2 Native 实际公共 Core 用户工程：唯一自有 cx::Result/Unexpected 打通真实 Native constexpr/assign model和 StaticVec checked push/at，实际内置 cxclinker 运行均0；Native Buffer已真编/链/运行，完整独立容器、资源/异常、真实用户跨TU与Native Strict尚未全部通过，不能以Hosted替代。
    - [ ] S02-r2 具体 StaticVec/Ring/Matrix 新自有Result及Native Strict：旧 std::expected 表示 Hosted 实际 6/6（48 functions/0 unsafe/0 errors，2 CX2004 / CX2005 / CX2008 / deleted）属于历史证据；新实际 Native 内置链接三个公开具体用户、两Result寿命/异常unit及独立GNU/Hosted 16/16已过。新Result齐备源码与草稿，真实当前 Native Strict验收尚未通过，不外推旧结果。
    - [x] S02 公开范围与矩阵：保留范围 checked 不同整数坐标、非单位步长及组合矩阵借用；GNU23/新Hosted29/实际 cx.core import 通过，8100模型/1764有效/4真实写/1alias，另182范围端点；18A草稿。
    - [x] S02 动态集合：Buffer typed try_at/slice/copy_slice 检查 live 范围，保留 const、拒绝临时借用和窄化；GNU C++23 4/4、Hosted C++29 2/2 独立容器流水线（Matrix物理写11/42、Ring wrap、StaticVec拥有两段；清源保留15，错误3）通过，S02草稿。
    - [x] 18A：诊断拥有者 ErrorReport/ErrorCauseChain/ErrorAccumulator 拒绝临时对象的借用，源销毁/清空后拥有链与路径仍有效；真实 GNU C++23 8/8 与新 CXC Hosted C++29 插桩通过（18A草稿；非完整 Strict/跨挂起）。
    - [x] 18A：Buffer 单一 PMR 资源选择/移动传递/显式 clone 与异常，真实 GNU C++23 18/18 Core 和直接 I/O 闭包、新 CXC Hosted C++29 插桩通过：两资源各2次分配、1次真实拒绝、销毁后0活字节（18A草稿；非完整 Strict）。

    - [x] 功能源码：Core OwnedTextSlice 拥有原始字节和子视图寿命，源码测试。
- [ ] **18.4** 提供有界整数、显式算术策略和保留范围的下标访问。对照标准编译器、CXC 与 Lean 模型验证边界。
    - [x] S01 纯标量：checked right shift / bounded remainder + shift / narrow-domain arithmetic and casts，真实 GNU C++23 与新 CXC Hosted C++29 独立模型各通过；S02 容器、S30 Lean/Strict 不在本项。

    - [x] 功能源码：Core BoundedNumberPolicy 转换、算术与 saturating 策略；真实新 CX Numeric registry 4 例通过，覆盖溢出、除零、非法 shift、范围策略及下标切片。
- [ ] **18.5** 区分字节、文本、路径、文件身份和快照。验证流式复制、短写恢复、原子替换与系统快速路径回退。

    - [x] 功能源码：文本换行正规化、记录流与正则原始字节位置投影模块测试通过。

    - [ ] 功能源码：cx.fs 提供拥有文件事务 prepare/commit/cancel 的逐项报告与原生 watch_changes，支持事件版本和明确 rescan，接原生头、模块及测试源码。

    - [x] 功能源码：增量 UTF-8 text chunk 只返回完整拥有 scalar 序列、绝对字节错误和终止边界；实际新 CX core_text 单测覆盖所有分割点、逐字节、非法 scalar/limit 与 sticky errors，11 个 registry 测试通过。

    - [x] 功能源码：Core transfer_with_progress 真实读/写确认计数、取消与 pending bytes，源码测试。（实际同步内存端点，不代表真实网络/文件系统。）
    - [x] 实际新 CX cx-native-core-io-tests 的内存流、短读写故障注入、拥有行流及 transfer session 的 partial I/O/错误恢复 6 例 registry 测试通过。

    - [x] 功能源码：Core 新增增量 CSV 读写、Unicode edit distance、精确 duration 解析/格式化、ByteCursor/ByteWriter 子游标和定长/varint API，接公开模块及单测源码。

    - [x] 功能源码：Core 增量 Base64/hex、UTF-8/UTF-16 BOM 转码与字素簇读取/宽度（组合字符、emoji/ZWJ、区域指示符、CRLF 子集），公开头和模块、错误/边界单测源码。

    - [x] 功能源码：CX Core Unicode 标量迭代/UTF16-32 转换、行/字节/UTF16 列索引、有界 TextBuilder 与 base64/hex 实际数据编码、公开头模块和单元源码。

    - [ ] 功能源码：新增 Linux/Windows 已有文件可写区域 mapping，拥有释放、借用视图、mapping flush 和对应单元源码，纳入 cx.fs 与 CX::CoreFS。

    - [x] 功能源码：Core UTF-8 增量行解码、FS 本地只读文件映射与持有/借用接口已加入对应包、模块及单测源码。（实际 Linux 原生，未声称 Windows 运行。）

    - [ ] 单元测试源码：文件身份/引用、随机 I/O、Region、原子流、树复制、glob、临时目录与异步文件操作用例已写入并登记本地入口；未运行。
- [ ] **18.6** 设计可选运行时、任务组、取消与背压。验证通道、进程、网络和 HTTP 的资源释放及失败语义。

    - [x] 功能源码：cx-app ProcessCommand 支持完整显式子进程环境并保持继承默认，同步 run 与捕获 run_capture 共用 Windows/POSIX 环境编码路径；Windows 自身进程实际采用指定环境、参数、退出码及捕获结果，单元测试通过。

    - [ ] 功能源码：cx-app 实际安装消费者启动自身子进程，独立 stdout/stderr、参数所有权、截止时刻和退出码 23。

    - [ ] 功能源码：cx-net + cx-http CPS 安装消费者实际 127.0.0.1 临时端口 HTTP request/serve_one、I/O timeout 和取消；HTTP 200 返回固定拥有载荷。

    - [ ] 功能源码：cx-async WorkScope 实际原生归档 CPS 安装并在独立 C++23 应用执行两个后台任务、按提交顺序 drain，输出 42。

    - [x] 功能源码：Core 同步 Channel 与协程 AsyncChannel 共用公开 cx/async.hpp，区分 AsyncChannelError 结构和既有 ChannelError；周期任务、WorkScope、AsyncOnce 和 select 真实调用可一起编译。真实 SDK header/module 2/2，value42、frame/timer/waiter 全部归零，18B 草稿；未宣称 CPS/Windows。

    - [x] 功能源码：Core 同步有界 Channel 增加 steady-clock 截止时间、相对等待、取消和移动/关闭端点语义；保留超时未发送的 move-only 值。

    - [x] cx.async WorkScope 实际借用 Executor、拥有取消 token 并收集提交顺序完成/失败，析构 join；真实 SDK 普通头文件与新编 cx.core/cx.async 模块2/2，实际回调重入、自我 join 拒绝、析构取消/完成顺序插桩，18B 草稿。CPS 安装单独。

    - [x] EventLoop periodic Task 真实定时器、callback 后调度、取消及有界执行；原单测追加独立实际定时器插桩，普通头及新编 cx.core/cx.async 实际 CXC SDK 2/2，四次 dispatch、单 pending、取消零 callback/余留，18B 草稿；非 CPS/Windows。

    - [x] 功能源码：Core 多目标 transfer tee 保留逐目标已确认偏移、拥有行文本来源位置及 async channel select 处理等待、取消和所有权（含单元测试源码）。三独立原生范围真实 SDK header/module 共6/6通过，select 实测重入 sender、winner/loser 所有权、late stop、4 waiter 中弃置/活跃取消且最后0 frame/waiter，18B草稿；非外部 IO/跨线程/CPS/Windows 或完整18.6。
    - [x] TransferTee 独立原生范围 scoped：实际 SDK header/fresh module 2/2，第二块部分写入中间 error consumed7、offsets7/6/4→只重试差1字节→未知写入终止 offsets7/7/4，真实调用计数和不可重试、历史 error vectors 脱离借用资源仍拥有。18B草稿；联合 owned line/select 见独立证据，外部 IO/CPS/Windows 单独。
    - [x] OwnedLineStream 来源位置独立 scoped：真实 SDK header/fresh cx.core module 2/2，1/4字节分片UTF8和CRLF空行、line3 start6/relative1/absolute7/confirmed9，源销毁后 owning subslice/错误保持，midline budget4重试零读；18B草稿，联合 select 见独立证据，非外部 IO/CPS/Windows。

    - [x] Core Async 拥有任务集合 when_any、任务 deadline/timeout 与单生产者 AsyncOnce，共享拥有型结果/错误、停止和取消；三独立实际 CXC SDK 普通头+新编 cx.core/cx.async 命名模块共6/6，实际协程帧/定时器/等待者与所有权插桩，18B 草稿；仅 native 本地范围，CPS/Windows另验。
        - [x] AsyncOnce 独立范围：提交异常前保留 producer可重试，实际 shared move-only value 持有、等待者销毁不重入、取消及零残留帧，普通头/新命名模块2/2，原始异常失败及修正记录、18B 草稿。
        - [x] timeout/deadline 独立范围：已启动非法 Task 先于过期 deadline 拒绝，合法 stop 优先；实际 SDK 头/新命名模块2/2，截止及取消的 1 frame/1 timer→0/0、invalid owner 释放，18B 草稿。AsyncOnce 见独立子项。
        - [x] when_any 独立范围：全集 started admission 防止提前执行；实际 CXC SDK 头/新命名模块2/2，真实首完成 winner、loser frame/timer cleanup、取消及 late-invalid 零启动，18B 草稿；timeout/AsyncOnce 见独立子项。

    - [x] Core Async when_all 复用 EventLoop/Task 管理拥有型任务集合，取消、异常及顺序结果；修复已启动成员全集预检，实际 SDK 头文件/新编命名模块2/2，真实 frame/timer 资源回收及零提前启动插桩，18B 草稿；不含 when_any/CPS/Windows。

    - [x] Core Async Event、显式时间 TokenBucket/RetryBackoff，实际 CXC SDK 普通头+fresh cx.core/cx.async 四模式4/4，真实 waiter/取消/rearm和 token/retry states/overflow 插桩；纠正旧极值 fixture、保留真实溢出负例、18B 草稿。非 CPS/Windows/cross-thread。

    - [ ] 单元测试源码：协程/锁/通道/取消、进程管道与异步捕获、网络、HTTP codec/stream/form/route/loopback 等用例已写入；未运行。

    - [ ] 功能源代码：协程 Task/EventLoop、可取消 sleep、有界异步 channel 关闭/析构恢复，以及 semaphore/mutex 已接入公开 Async 入口源码。
- [ ] **18.7** 对接第 16 项模型、反射与显式描述符。验证 JSON、Schema、配置和 HTTP 中的校验结果与多处错误。

    - [ ] 功能源码：cx-api 原生 CPS 依赖闭包消费 cx-model、cx-http、cx-net、cx-async，独立应用注册 typed schema 路由并消费响应及 OpenAPI JSON。

    - [x] 功能源码：HTTP 表单模型按字段 Schema 投影单项数组和缺省可空字段；保留既有模型校验及多处错误。真实 SDK C++29 header bridge 运行1/1，single/absent/null/repeat、三错误路径与 max_errors=2 截断，18B 草稿；非 module/CPS/socket/Windows。
- [ ] **18.8** 将 API 契约、开发工具与可重放示例接入第 13、15 项的符号参考和诊断体系。
- [ ] **18.9** 在 Linux x64 与原生 Windows x64 核对兼容性、依赖、编译开销、体积、运行性能与发布边界。

- [ ] **18.10** 将正则表达式纳入 CX Core 的文本能力，提供可复用的编译模式、整串匹配、搜索、连续匹配、捕获组、分割与替换；以 Text/TextView、Result 和结构化错误承接输入、匹配结果及模式错误位置，提供头文件、模块和按需链接入口。

    - [ ] 功能源码：cx.regex StreamMatches 原生拥有编译模式和 chunk/record 文本；可跨 UTF-8 分片，按完整 LF record 产出绝对源位置、捕获与预算错误，源测试。

    - [ ] 功能源码：NamedRegex 具名分割与支持 $<name>、美元大括号命名捕获替换，复用普通 byte-range 替换、输出预算与零宽推进，补单元源码。

    - [ ] 功能源码：有界 LinearRegex 连续匹配、分割和文字替换的功能源码与单测已纳入 CoreRegex，与原 Regex/RegexSet 路径共用错误接口约定。

    - [ ] 功能源码：RegexSet 支持显式命名的 ECMAScript/linear 子句集合、any/all 与首个范围查询，纳入 CX::CoreRegex。

    - [ ] 功能源代码：Core 正则编译、整串匹配/搜索、捕获、分割/替换、结构化错误及有界结果已提供头文件、模块和按需链接源码。
- [ ] **18.11** 明确正则语法及支持范围，定义大小写、多行、点匹配换行、UTF-8 与字节偏移、捕获组和替换转义；定义空匹配推进、未参与捕获、借用生命周期、输入/模式/结果上限及取消行为。统一 Core 与配置中的语义，超出能力范围返回明确错误，先交付常用功能，不提前做引擎优化。

    - [ ] 功能源码：统一 CompiledPattern 公共接口显式选择 ECMAScript/LinearRegex，匹配与 capture 能力、错误、取消及输入预算共用现有引擎（含单元源码）。

    - [ ] 功能源码：正则替换模板支持编号与命名捕获、美元转义、参与状态及输出界限，接已有 NamedRegex 和 callback。

    - [ ] 功能源码：Core Regex 新增 callback replacement（捕获与拥有输出、UTF-8 空匹配进展）、regex tokenizer、LF/CRLF 增量行匹配与绝对源偏移，公开模块和单测源码。

    - [ ] 功能源码：Core ECMAScript 与 LinearRegex 采用一致 dotall flag，转义和字符类保留，cx.toml 默认及显式引擎消费该 flag 的测试源码。

    - [ ] 功能源码：LinearRegex 已纳入 bounded counted repetition 与 named-capture ECMAScript wrapper；cx.toml 的 engine=linear 可显式选择 dotall/s，配套错误和单元测试源码。

    - [ ] 功能源码：新增有界 linear 正则引擎及 max-steps，连接 Core 编译/搜索/匹配和配置模式的显式 engine 选择，保留 ECMAScript 既有入口。

    - [ ] 功能源码：新增有界 Thompson NFA 字节正则子集，提供显式步数预算和 stop_token、无捕获的分组、常见量词与字符类；完整 ECMAScript 与配置接线继续推进。
- [ ] **18.12** 使 `cx.toml` 中承担选择、排除和过滤的字段支持显式正则表达式：在原有字符串/列表之外扩展带 `regex`、匹配模式和 flags 的结构化模式值，分别接入源文件、workspace 选择/排除、测试和诊断过滤、条件匹配。普通字符串与既有 glob 保持原义，正则不隐式成为模板、变量插值或命令。

    - [ ] 功能源码：CXLINT project source diagnostics 已消费现有 cx.toml selection.diagnostics 正则/模式策略，保留完整诊断及显示决策、实际退出状态和 fixes，补 CLI 单元源码。

    - [ ] 功能源码：cx.toml 的结构化正则模式已接 engine=linear、max-steps 与实际选择路径；对应 schema 和配置解释已更新。

    - [ ] 功能源码：诊断 include/exclude/field/max-results 已接入实际普通/原生构建与缓存显示，保留全部原记录和原退出状态。

    - [ ] 功能源代码：native.sources/exclude、workspace member-patterns、测试选择和 conditional overlays 已接入显式 regex/mode/flags；字符串与原 glob 语义保留。
- [ ] **18.13** 将模式字段接入清单 Schema、解析后的项目模型、配置合并、源文件展开、构建计划、配置解释、CLI/JSON 诊断和 LSP 编辑体验；给出 TOML 键路径、行列及正则内部错误位置。约定项目相对路径、分隔符、匹配作用域和多规则组合，提供 Core 直接调用与 `cx.toml` 配置示例，并记录 Linux/Windows 的适用边界。

    - [ ] 功能源码：cx.toml 中实际正则模式解释、源选择、结构化错误与 LSP 字段补全已经共同接入同一套配置语义。

    - [ ] 功能源码：正常 cx patterns explain --from cx.toml --selector sources|sourcesRelease --path 对真实 native 字段、release 默认与 exclude 进行模式解释，报告匹配的 TOML 字段路径，并有单测源码。

    - [ ] 功能源码：ConfigPatternError 保留 typed field/phase/RegexError，实际 Project 配置调用点通过TOML节点补文件行列；无法取得的正则内部偏移明确为unknown。
    - [ ] 单元测试源码：已写诊断选择与TOML字段来源12组用例和固定fixtures，覆盖规则优先、quoted keys、错误及缓存显示；未运行。

正则设计入口　[Core 正则与清单模式字段](CX/docs/core/regex-roadmap.zh.md)。

核对入口　[API 总览](CX/docs/core.md) · [值与内存](CX/docs/core/values.md) · [文件与流](CX/docs/core/io.md) · [异步与网络](CX/docs/core/async.md) · [应用 API](CX/docs/core/apps.md) · [契约与验收矩阵](CX/docs/core/evidence.md) · [现有安全辅助库](CX/support/cx/safety.hpp)

## 19　CXLSP、CXTSP 与 CXDAP：自有默认协议工具
- [x] 19A：本地源事实模型 CR/CRLF 与全文/范围选择统一，actual host regression 及 SDK 两 TU 通过（19A草稿）；公开 framed CXLSP fixture 待 v13 实测。
- [x] 19A：全文/delta/range semantic token 共用编码逻辑，CR/CRLF、UTF16、重叠 capability 一致；实际 host 回归及 SDK 两 TU 编译通过（19A草稿），非完整 transport runtime。
- [x] 19A：workspace analyzer diagnostic 明确 malformed location 保持 unplaced，不回退不相关坐标，空 URI/source 和 malformed status 保留真实元信息及合法 UTF16 sibling；实际 host projection 与真实 editor_document_coordinates.cpp 链接执行 exit0、SDK C++29 TU 通过（19A草稿）。
- [x] 19A：WorkspaceEdit planner 统一 file://localhost 与 file:/// 文档 identity，别名冲突 overlap 拒绝，独立编辑合并排序；实际 host 两真实 TU+fixture 执行及 SDK C++29 TU 通过，19A草稿，纯 planner 无真实编辑/rename。
- [x] 19A：workspace edit requested/current JSON integer version 先检查 signed representability 再比较，非法错过不窄化匹配，实际 host planner/真实坐标 TU 和 SDK C++29 通过，19A草稿；无真实文件操作。
- [x] 19A：workspace edit planner 保留 changeAnnotations / text+rename annotationId 及 needsConfirmation，未声明/畸形引用拒绝，不执行文件操作；实际 host planner 与 SDK C++29 TU通过，19A草稿，不绕过确认。
- [x] 19A：fallback semantic tokens explicit version/sourceText/text/report/document snapshot 必须 match 当前绑定，不误投射 stale ranges，legacy absent binding保留；实际 C++23 三真实 TU host fixture及 SDK C++29 TU通过，19A草稿。
- [x] 19A：semantic range token projection 尊重 boolean overlappingTokenSupport，未声明/false 输出 deterministic non-overlap，delta 对已输出 items，true 保留 overlap；实际 host coordinates+delta runtime 及 SDK C++29 TU通过，19A草稿。
- [x] 19A：folding import blocks 使用真实 lexer token context，raw string/comment 假 import 不折叠，真实 include/import 与 comment 保留；补 registered fixture main，实际 host 三 TU 执行及 SDK C++29通过，19A草稿。
- [x] 19A：genuine import/include folding 返回 LSP imports kind，comment保留，普通 brace/conditional不误分类，line-only保留 kind；实际 host lexer/coordinate/delta fixture与SDK C++29通过，19A草稿。
- [x] 19A：折叠 client rangeLimit 非负 deterministically truncates/0无范围，畸形 limit忽略、lineFoldingOnly 非 bool 不误 coercion；actual C++23 host 3真实依赖 TU 及 SDK C++29通过，19A草稿。
- [x] 19A：selection opaque string/raw/comment token 作完整 parent，跨物理行不遮蔽、既有 scope/document链保留，真实 lexer+coordinates C++23 host fixture和SDK TU通过，19A草稿。
- [x] 19A：malformed highlight identity/access provider row 不终止请求，有效读写 references 保留，实际 GNU C++23 host test、真实 SDK C++29 TU compile 与 CMake registration（19A草稿）；非新 producer/全 LSP。
- [x] 19A：document highlight kind 仅接受 LSP 1–3，非法值不得建立/污染选择，正负现有 host 测试与实际 SDK C++29 TU 编译通过（19A草稿）；非完整协议验收。
- [x] 19A/12B：真实 SDK C++29 editor_cpp2_reverse_map.cpp 的具体 const Json→optional 歧义独立复现并以显式 in-place 修复；SDK 源编译及 host 正反定位/映射/拥有性实际通过；草稿齐备，整仓自举仍待。
- [x] 19A：实际 CX dogfood C++29 editor_document_links 的 Json→optional 歧义显式 in-place 修复，真实 SDK TU 编译和 document link range/目标拥有、反序/越界/篡改错误测试通过（`tests/editor_document_link_range.cpp`、19A 草稿）；完整自举待继续。
- [x] 19A：增量文档 ranged edit UTF16 rangeLength 匹配（astral+CRLF），后续非法编辑整批回滚保持 text/version/snapshot，合法批次只推进一次；实际 host 测试通过（`tests/editor_workspace_change_length.cpp`、19A 草稿）。
- [x] 19B：DAP variable presentationHint 仅 object emitted，null/string/array/number 无效内容在 direct/paging 正反 host 测试中被省略而保留 child value/type/ref（`tests/editor_dap_local_value_paging.cpp`、19B 草稿）；真实 native adapter/进程仍待验收。
- [x] 19A：call hierarchy 两处 Json→optional<Json> C++29 歧义以显式 in-place 处理并保持源 range 拥有，真实 SDK C++29 源编译及 GNU C++23 正反 host fixture 通过（`tests/editor_call_hierarchy.cpp`、19A 草稿）；完整 CX 自举仍待跑测。
- [x] 19A：语义 token 跨 CR/LF/CRLF 与 astral UTF16 坐标、纯 terminator 空范围，独立 host 实测通过（`tests/editor_semantic_range_tokens.cpp`、19A 草稿），非生产端语义。

- [x] 实际新 CX protocol_ipc_cli.py 的 stdio TSP initialize/getSnapshot/shutdown 及三类不支持传输参数拒绝通过。
- [x] 编辑协议 wire frame：`tests/editor_wire_boundaries.cpp`、[19A 草稿](docs/drafts/19A.md) / [19B 草稿](docs/drafts/19B.md) 就绪后实际 GNU C++23 unit pass（UTF8 JSON/null vs EOF、header casing、budget、duplicate/truncation/CRLF/malformed UTF8），实际 `--stdio-only` TSP 三路径通过；CMake target/Unix IPC/Windows/DAP 仍待验收。
- [x] DAP loaded-source 两个 optional<Json> 返回显式 in-place 拷贝，修复实际 CX 自举 v7 的原生歧义；实现、`tests/cxdap_loaded_sources.cpp`、[19B 草稿](docs/drafts/19B.md) 就绪后实际独立 C++23 host 测试通过（正例/缺失/空内容/JSON null、拷贝隔离及寿命）。完整自举及原生 DAP 会话仍待验收。
- [ ] Unix socket LSP/TSP 会话专项联合测试受环境 EPERM 阻塞，未验证 IPC 会话，非产品失败结论。


执行安排　planned · 三类协议分别交付，复用 CX 项目模型、CXC 语义、Cpp2 源映射与公共诊断，不等待全量上游目录或 MSVC 后端完成。

默认目标　LSP 工具采用自有 **CXLSP**，Type Server Protocol 工具采用专门服务 CPP（C++）与 CPP2（Cpp2）的自有 **CXTSP**，DAP 工具采用自有 **CXDAP**；CXDAP 连接第 22 项 **CXDBG** 调试核心。CXTSP 面向实际 CX/CXC C++/Cpp2 工程，复用 CXC 原生语义与第 33 项 CxAanalyzer 的类型分析、快照及语义数据库。协议会话、工程模型、原生语义和源映射由 CX/CXC 自有源码实现。

当前交付记录　CXLSP、CXTSP 与 CXDAP 的自有默认服务源码均已交付首批入口。CXTSP 的 cxtsp 与 cx tsp 面向 CPP/CPP2，已接原生类型快照、查询、源映射和独立测试源码；协议参考 Microsoft TSP 的 JSON-RPC 会话、版本协商、类型查询、快照及失效语义；语言及类型系统由 CXC 的 C++/Cpp2 原生语义定义，包含独立的版本化 C++ 类型扩展。独立原生 package、CPP/CPP2 工程示例和单元测试源码已登记；CXTSP 与 CXLSP 已接 CxAanalyzer 首批真实语义服务。更完整的原生语言与协议能力继续按 19.4–19.5、19.15 推进。

协议服务源码增量　新增 `cx protocol` 的 stdio 会话、文档版本/位置、LSP dispatcher、provider facts 查询、TSP 快照/类型、调试配置和 Agent 只读请求；`cx dap` 可选择 GDB/LLDB 或显式外部 MSVC adapter。语义事实来自明确 provider，缺失结果不冒称新编译器分析。见[协议源码说明](CX/docs/editor-protocol-implementation.md)。本批没有启动协议服务器、编译器、调试器或客户端做校验，19.1–19.9 完整范围仍未完成。

- [ ] **19.1** 建立共用的工作区与协议会话层，接入项目配置、目标/配置切换、依赖和生成文件、文档版本与 UTF-8/UTF-16 位置转换。LSP/TSP 采用 JSON-RPC；DAP 保留自身 request/response/event 结构。提供有界消息、stdio 协议专用输出、取消、进度、退出与错误报告，按客户端协商能力。

    - [x] 功能源码：GPUI LspDocumentSession 通过真实 JSON-RPC didOpen/didChange/didClose 同步拥有的工作区文档，跟踪 URI、协议版本和工作区版本，失败可重试且旧诊断不能匹配重开文档；GPUI 模块 27/27。

    - [ ] 功能源码：将真实文档 URI、UTF-8/UTF-16 位置转换及 Cpp2 正反源映射抽取为 CXLSP/CXTSP 共用的正常源码单元。

    - [ ] 功能源码：CXLSP/agent CXTSP 共享 cx/loadProjectFacts 与 cx/refreshProjectFacts 原生工程材料接口，保存实际 normal check 编译 argv/target/profile，并由 [analyzer] opt-in 的 CXC 路径刷新。

    - [ ] 功能源码：编辑器正常会话接入 cx/selectProjectContext、真实编译数据库配置切换，以及文件监视、创建、重命名和删除失效；文档与上下文请求单元源码。

    - [ ] 功能源码：CXLSP 正常 workspace diagnostics 支持有界 partial-result/work-done 消息并保留 request 取消状态，支持 UTF-16 semanticTokens/range（含单元源码）。

    - [ ] 功能源码：Core SourceLineIndex/View 统一 UTF-8 byte 与 UTF-16 坐标，支持 CRLF/空行/无效边界和拥有更新；CXLSP native facts 普通位置转换实际采用。

    - [ ] 功能源代码：Content-Length stdio 会话、文档版本与 UTF 位置转换、能力协商、明确 provider facts 入口和外部调试适配器配置已交付源码。
- [ ] **19.2** 推进 LSP 初始化与增量文档同步，提供诊断、悬停、补全、签名、定义/声明/引用、符号、重命名、语义着色、代码操作及格式化等分阶段能力；以自有 CXLSP 承接 CXC 原生语义并明确可选外部 provider 边界，每项能力按实际实现宣告。

    - [x] 功能源码：CXLSP 为明确启用 deferCodeLenses 的客户端提供 codeLens/resolve。解析时查询当前引用并映射目标位置，拒绝过期文档与错误来源。Linux 镜头单元、提示单元和完整会话用例通过。

    - [x] 功能源码：CXLSP 支持 inlayHint/resolve。客户端可延迟获取推导类型和参数名的提示，解析时依据当前文档、快照和语义事实重建结果，拒绝失效版本与不匹配的提示。Linux 提示单元与会话用例通过。

    - [x] 功能源码：CXLSP 通过 CXFMT 实现分号和右花括号触发的当前行格式化，按 UTF-16 位置核对触发字符。Linux 与 Windows 的 stdio 用例通过。

    - [x] 功能源码：CXLSP 在客户端协商后提供 completionItem/resolve，过期快照失效；workspace/willRenameFiles 可更新工作区打开文档中已解析的相对引用，保留 URI 和版本。补全原行为与文件重命名单元测试通过。

    - [ ] 功能源码：CXLSP 支持 completionItem/resolve，从当前编译快照中的声明按需返回文档和详情。单元测试覆盖重载身份、嵌套声明、按客户端能力延迟返回和过期快照。

    - [ ] 功能源码：DocumentSymbol 层级和 import quickfix 接入 CXLSP 正常请求，使用当前工作区及真实原生事实，登记源测试。

    - [ ] 功能源码：CXLSP 普通 completion 优先消费明确当前文本、版本及 snapshot 的 workspaceCompletions 和语义 identity，协商 call snippets/普通文本，并生成 UTF-16 header/module import edits，含正常请求测试源码。
        - [x] Raw CXC pattern facts 适配保留 workspaceCompletions/implementationNavigation 与跨文档 UTF8 byte/UTF16 range；`tests/pattern_cxc_facts.cpp` 真实宿主 C++23 编译链接并运行，通过实际 LSP updateFacts/current completion 与错误文档排除。完整 JIT compiler producer/联合 IDE 仍待验收。

    - [ ] 功能源码：CXLSP 正常请求接入 textDocument/implementation、textDocument/typeDefinition，使用 provider 当前快照、语义关联身份和拥有源位置，单元源码。

    - [ ] 功能源码：文档符号高亮与引用处 prepareRename/rename 统一基于当前源映射和 compiler identity，明确读写类别及重复 occurrence 处理（含单元测试源码）。

    - [ ] 功能源码：CXLSP 正常 selectionRange/foldingRange（客户端 lineFoldingOnly、import/comment/brace）、基于当前类型事实的 hover 与 rename WorkspaceEdit 版本/编辑区间模型；相应单测源码。

    - [ ] 功能源码：新增实际 documentLink/resolve、workspaceSymbol/resolve、inlayHint 与 cx/typeSnapshot；从当前规范化 provider facts 保留 stable identity、source version、显式参数/auto 类型信息、快照错误，并走真实 CXLSP 与 Agent RPC 入口及单测源码。

    - [ ] 功能源码：CXLSP 实际调用/类型层级、语义 token full/delta 会话与失效处理已接普通入口，保留真实 provider facts 及单测源码。

    - [ ] 功能源码：CXLSP 正常协议新增 typed documentHighlight（真实当前符号 identity、UTF-16 与源映射）以及当前文档 lexical foldingRange/selectionRange，独立单元源码。

    - [ ] 功能源码：CXLSP 正常请求路径已接型语义 provider、include graph/documentLink、精确符号身份的重命名、代码 Lens 与 inlay；相应 RPC 测试源码已写入。

    - [ ] 功能源码：CXLSP 本地文档、符号/签名、补全/着色及实际诊断、格式化、lint quickfix 已进入请求入口；能力按实际支持声明。
    - [x] 功能源码与定向测试：CXLSP foldingRanges 用真实 lexer directive token 折叠平衡的 `#if`/`#ifdef`/`#ifndef` 区域，保留嵌套和 `#elif`/`#else`，忽略未配对指令及注释/字符串中的伪指令，并保留 lineFoldingOnly 与范围排序；源码级定向单元通过。
- [ ] **19.3** 将 CXC Strict 原因、类型/约束事实、模块与 `import std`、Cpp2 生成物及源位置映射纳入 LSP。编辑与修复回到用户源文件，处理未保存文档、多个编译上下文、依赖改变和过期结果，保留缺少原生语义时的限制。

    - [ ] 功能源码：CXLSP 诊断与关联位置使用现有的 Cpp2 源位置映射器，等宽行内片段保留 UTF-16 词元范围，映射有歧义时保留限制信息。Linux 会话用例覆盖生成文件中的标识符、关联类型位置和编辑后失效。

    - [ ] 功能源码：CXTSP 与 CXLSP 通过实际本机 stdio 导入真实 CXC C++ 语义事实，原生 int 声明查询与 hover、编辑后的 stale snapshot 失效通过。

    - [x] 功能源码：真实 CXC --emit-editor-facts 现支持标准输出、显式文件与 -o -，接通编辑器编译请求传输；实际原生编译器测试通过。

    - [ ] 功能源码：CXTSP 当前 Cpp2 类型绑定与 CXLSP 正向位置映射共用实际源映射实现，原生语义模块 单元测试源码接入。

    - [ ] 功能源码：编辑器按真实 compilerSource / generatedSource 及显式 CPP2 reverse-map 关联 type graph 和 module dependency；保留精确物理源范围，缺映射时报告不可用。

    - [ ] 功能源码：CXC 原生标准 nodiscard 函数属性在 parser/analyzer FunctionEntity 实际保留，直接已绑定的 nonvoid discarded call 输出真实合同事实，CXLINT 默认原生报告导入稳定 CXLINT_NODISCARD_CONTRACT 与 byte point，新增原生/unit 源码。

    - [ ] 功能源码：既有 CXC 原生 editor-facts 的真实局部对象引用返回 observation 已统一送入 CXLINT 正常导入，保留 byte point 和对象名，相关实际报告源单测。

    - [ ] 功能源码：CXC 拥有型声明属性（storage/constexpr/noexcept）及函数参数和返回类型事实接入 CXLSP hover、signatureHelp，补充报告导入和单元测试源码。

    - [ ] 功能源码：真实 CXC 类型结构输出包含 cv/refQualifier、element/parameter 类型身份、variadic 与受支持 C++ spelling；FunctionEntity 原生声明 noexcept fact 与 inlay 单测源码。

    - [ ] 功能源码：CXC 原生 editor facts walker 从真实 deduced auto 声明及已解析 Binding 生成类型 inlay 观察，CXLSP 从实际文件/byte point 与当前文档生成 autoType 提示。

    - [ ] 功能源码：CXC report-local entity identity 与明确绑定的 declaration observations 接入 CXLSP textDocument/declaration 和 TSP 扩展，准确当前源点且不制造编辑范围。

    - [ ] 功能源码：CXC 已绑定表达式的窄化转换与未使用直接非 void 调用结果，进入真实 CXLSP/CXLINT typed-facts 诊断，并由会话设置过滤、与 TSP 上下文共享。

    - [ ] 功能源码：CXC Typed facts 语义 AST、snapshot-local 类型身份、真实实体、SourcePositions 与 --emit-editor-facts 出口已接源码；CXLSP 将绑定缓冲区的 1-based byte point 转 UTF-16 接入 hover，确有完整范围时再用于范围操作。

    - [ ] 功能源码：Cpp2 原始/生成文档映射已接入 definition/declaration/references/diagnostics，源文档版本变化时撤下过期 provider facts。
- [ ] **19.4** 交付自有 CXTSP 的 C++/Cpp2 Type Server Protocol：版本协商、文档与工程语义快照、computed/declared/expected type 查询、声明与类型引用、类型图、snapshot-bound handle、过期快照错误和失效通知。按 CX/CXC C++ 模块、头文件、生成物及 Cpp2 源映射提供查询上下文。先交付真实单连接，再推进按需只读连接。

    - [x] 功能源码与定向测试：CXTSP 只读发布连接允许并宣告 cx/typeOccurrences，保留当前快照和报告局部类型身份，禁止写入方法；只读连接单元通过。


    - [x] 功能源码：实际自有 cppfront 生成 C++ 与一基物理源图，真实 CXC 原生编译器输出语义事实，CXTSP 从原始 .cpp2 标识符查询 int 与精确生成/原始位置，编辑后快照过期；产品测试通过。

    - [x] 功能源码：CXTSP 显式本地 RPC 发布事实只读连接，独立 Session 和版本句柄存储，按能力限制文档更新和刷新。8 项编辑器定向测试通过，正常 IPC/工具入口源码已编译。

    - [ ] 功能源码：CXTSP 快照句柄 acquire/get/release 使用原生 C++/Cpp2 provider facts，绑定文档内容、版本、快照与查询结果，同版本事实更新、关闭与配置变化触发失效。

    - [ ] 功能源码：CXTSP C++/Cpp2 类型别名链、原始用户位置和类型出现位置查询接入原生协议分发。

    - [ ] 功能源码：独立 CXTSP 与通用 cx protocol 的默认 TSP 路由采用 CPP/CPP2；CXTSP stdio/本机 IPC、root、facts、target/profile/release 及 capabilities 源码。

    - [ ] 功能源码：自有 CXTSP 默认服务提供 CXTSP serverInfo、cpp/cpp2 语言能力、native typeRepresentation、computed/declared/expected type 及 cx/typeSnapshot；C++/Cpp2 真实 CXC facts 与当前快照查询路径。

    - [ ] 功能源码：已实现通用 TSP JSON-RPC 版本及快照会话、响应内类型 identity、文档版本、类型图 owning JSON 和过期 handle 的请求/单元测试源码，供 CXTSP C++/Cpp2 原生语义复用。

    - [ ] 功能源码：cxc.editor-facts.v1 导入实际 computed/declared/expected 类型，经 report-local type id 转换后由 TSP 返回 cx.native-type/1 扩展；缺失类型保留 null。
    - [x] 功能源码与定向测试：CXTSP/CxAanalyzer 类型图为字符串 ID 建立声明与别名节点边，编辑器与分析器类型图单元目标通过。

- [ ] **19.5** CXTSP 面向 C++/Cpp2 提供推导类型、声明类型、上下文期望类型、转换、引用及 cv 修饰、函数/调用签名、模板/重载/约束、所有权、生命周期、模块、头文件及 ABI 来源。使用 CXC 原生语义与 CxAanalyzer，按 TSP 通用接口和版本化 C++ 类型扩展声明能力，由 Cpp2 源映射回到原始用户文件。

    - [x] 功能源码：CXTSP 及 CxAanalyzer 逐层返回 cv 修饰、外层引用类别和被引用类型，保留未知信息。原生类型反向查询加入别名、底层类型、限定类型和指向类型。三个单元目标通过。

    - [x] 功能源码：原生 cpp2LineMaps 引用当前绑定两份源码，结合真实 compiler identifier byte range 与原始行唯一标识符生成精确映射，从 CXTSP 返回 CPP2 原始声明类型；真实无头产品用例通过。

    - [x] 功能源码：C++/Cpp2 CXTSP/CXLSP/Agent 统一的 cx/nativeTypeDecomposition 接口，原生类型层级、数组/向量与 member-pointer owner、报告快照和未知结果，editor 定向 11/11。

    - [ ] 功能源码：CXTSP/CXLSP/Agent 新方法 cx/nativeCallableSignature 解析 CXC 原生函数类型、函数指针/引用/成员指针包装链、return 和 parameters，保留未知与循环状态；编辑器 10/10。

    - [ ] 功能源码：CXTSP/CXLSP 实际 CXC material 的反向类型引用查询 cx/nativeTypeUses 支持 element/owner/parameters、实体与调用/类型事实原始来源，当前快照和只读查询入口，编辑器 9/9。

    - [ ] 功能源码：CXTSP 原生快照查询直接从 CXC provider material 读取 computed/declared/expected type，支持显式 Cpp2 映射查询以及原生类型对象。

    - [ ] 功能源码：原生 CXTSP 类型图查询保留成员所属类 owner 和模板参数包的关系；处理 CXC 原生零空类型引用并复用 CXLSP/Agent 查询。

    - [ ] 功能源码：C++/Cpp2 报告局部类型身份、原生重载集、转换记录、类型别名链和显式生成源映射查询。

    - [ ] 功能源码：CXTSP 增加原生重载集合与转换上下文语义查询，使用当前 CXC provider 快照身份，接入 CXLSP/Agent 正常协议及单元测试源码。

    - [ ] 功能源码：CXC 实际非宏 identifier token 与 retained source image 提供物理半开 byte-range，parser 名称位置贯通声明及 Id/Member；未知或宏/#line 保留原 source point。普通 CXTSP 与 CxAanalyzer 消费当前文档真实范围、内部点查询和显式 CPP2 exact map；CXC/CX 源单元。

    - [ ] 功能源码：CXTSP 正常 native type queries 保留 expectedContext、report-local 类型身份、call/constraint/ownership 与当前 snapshot/document 绑定。

    - [ ] 功能源码：CXC AST editor walker 从真实已绑定声明初始化、选定直接调用参数类型及当前函数返回类型补全 expected type 与 expectedContext；真实 Id/Member 的 declared type 来自语义 Entity，正常编辑报告与源测试。

    - [x] 功能源码：Cpp2 原生类型查询通过精确 sourceMaps 绑定原始及生成文档文本、版本、快照、UTF-16 边界；失效、缺失或冲突的映射报告明确状态。

    - [ ] 功能源码：当前 CXC facts 类型图保留真实 nativeContexts、constraintContext 和声明归属，CXTSP 可复用同一快照，不完整事实保留未知状态。

    - [ ] 功能源码：CXC 正常 editor-facts 观察输出真实 ClassTemplateFacts/FunctionTemplateFacts/ConceptEntity template head、参数位置/深度/模板或非类型/pack、显式 concept predicate 结构与 normalization state，源单元；未建立约束满足性的虚构结论。

    - [ ] 功能源码：CXC 真实 selected direct call 共享原生 type table 输出 return/参数 type ID、实际参数声明名及 varargs/arity；CXLSP CXC report 归并为当前 type CX 扩展，普通 signatureHelp 可直接消费匹配源点的实际选中签名，原生单元源码。

    - [ ] 功能源码：原生 typeSnapshot 查询的拥有型短生命周期句柄、get/release 与 snapshot/version 失效，签名查询支持明确 reportUnit/overloadGroupId 的原生重载记录（含单元源码）。

    - [ ] 功能源码：CXC 原生函数类型参数、cv/ref、元素和明确可用的 C++ 拼写进入类型查询与 IDE 扩展。

    - [ ] 功能源码：CXC 类型/函数边界结构化字段按 editor-facts 增量提供，复杂类型仍使用既有 semantic identity/spelling。

    - [ ] 功能源码：新增 snapshot-bound cx/typeOccurrences，按实际 reportUnit/reportTypeId 与角色查询当前已绑定原生源位置，接 CXLSP/Agent 与测试源码。

    - [ ] 功能源码：新增 cx/typeOccurrences，按实际当前 snapshot + reportUnit + reportTypeId 查询 computed/declared/expected 类型出现位置；只消费绑定缓冲区的真实范围并复用源映射，提供 role/limit 与单元源码。
    - [x] 功能源码与定向测试：CPP/CPP2 类型反向引用沿别名链返回关联声明，采用稳定 ID 优先级并跳过数值零哨兵。原生类型引用单元目标通过。

- [ ] **19.6** 推进 DAP initialize、launch/attach、configurationDone、断点、继续/暂停/单步、线程/栈帧/作用域/变量、求值、异常、模块与输出事件，处理取消、断开和终止。工作目录、argv、环境、构建目标及源映射由 CX 项目模型提供。

    - [ ] 功能源码：Windows x64 的 CXDAP 使用显式 PDB 按函数名安装断点，真实 PE 进程停在函数入口，栈帧提供函数名。替换保留同一断点 ID，清除后正常退出。

    - [ ] 功能源码：CXDAP 的 setFunctionBreakpoints 支持启动前登记、入口绑定、命中 ID、停机时替换及清除。Linux x64 在 PIE 和固定地址 ELF 上通过 stdio 与 IPC 四种组合。

    - [ ] 功能源码：CXDAP 源码日志断点支持 logMessage、转义花括号、局部变量插值及 hitCondition。Linux ELF 通过 stdio 和 Unix IPC 输出真实 DWARF 局部值，同一地址可同时设置日志断点与普通断点。Windows PE/PDB 的指定命中次数文本日志已通过。

    - [x] 功能源码：CXDAP 源断点支持正整数 hitCondition，按断点身份计数并在指定次数停下。Linux x64 真实三次命中用例通过 stdio 和 Unix IPC，只在第二次停下并返回断点 ID，普通源断点和地址断点也通过。

    - [x] 功能源码：自有 Linux CXDAP 已接通当前栈帧局部变量的只读 evaluate，支持 watch 与悬停，拒绝赋值、缺失和歧义名字。真实 PIE 与非 PIE 调试会话和名称查找单元通过。

    - [ ] 功能源码：Linux x86-64 的 CXDAP 可用 DWARF5 源码行安装断点，也能用停止栈帧的运行地址设置指令断点，支持重新命中、单步和清除。实际 PIE 与非 PIE 自有程序均已通过。

    - [ ] 功能源码：CX 自有 Windows DAP 通过真实 PE 导出位置安装拥有型主映像指令断点，重复命中、清除并正常退出；正常 stdio 端到端实际通过。

    - [x] 功能源码：CXDAP 复用 CXDBG 的 Windows 指令粒度 stepIn 能力声明及会话动作，拥有型后端连续两次真实子进程操作测试通过。

    - [ ] 功能源码：CXDAP 正常 Source、breakpointLocations、stackTrace 接显式 DapLoadedSources 前缀路由，source reference 与路径严格绑定，补映射及实际会话单元源码。

    - [ ] 功能源码：CXDAP 正式 breakpointLocations 查询真实 source range（协调 DAP 坐标基准），loadedSources/source 支持 launch 显式内存 sourceFiles/sourceMap，已有材料查询及单测源码。

    - [ ] 功能源码：CXDAP 原生 configurationDone 延迟 launch 响应、pending request cancellation/disconnect、modules/exceptionInfo 及 DapClient deferred 消费/单测源码。

    - [ ] 功能源码：CXDAP 现有真实会话加入显式本机同用户 IPC adapter、framed input/output 与 timed I/O，登记单连接测试源码；默认 stdio 继续使用。

    - [ ] 功能源码：CXDAP 正常会话已接拥有的本地停止线程的实际 stackTrace、有界分页和帧 ID 生命周期，追加会话与本地子进程测试源码。
    - [x] 功能源码与定向测试：CXDAP 函数断点支持正整数 `hitCondition`，拒绝零、负数、非整数、空值和溢出，并按断点身份计数。Linux x64 ELF 的 PIE/固定地址与 stdio/IPC 四种组合，以及 Windows x64 PE/PDB stdio 真实进程用例均通过。用例在指定命中次数返回原断点 ID 和正确函数栈帧，清除断点后继续至正常退出。

- [ ] **19.7** 以自有 CXDAP → CXDBG 作为默认调试路径，接入 PE/PDB、DWARF、Cpp2 源映射与 Core 值显示；GDB、LLDB 和其他 Windows/MSVC adapter 作为显式兼容 provider，分别报告 launch/attach、断点与多进程范围。

    - [ ] 功能源码：CPS 安装后的普通 cx dap 与自有 cxdap 两个入口，均实际启动本机拥有子程序、CXDAP→CXDBG 指令单步、捕获两路输出并正常退出。

    - [ ] 功能源码：CX 自有 debug 配置将显式 sourceMap 转给 CXDAP，原生 symbols 与 stack 使用受支持的本机材料，相关单测源码。

    - [ ] 功能源码：默认 CXDAP→CXDBG 消费显式本地 ELF/DWARF、PE/PDB 调试材料，Windows 可在已知主映像内关联 PE RVA；源码和测试均已登记。
- [ ] **19.8** 让编辑器和无头 Agent 复用相同的符号身份、结构化诊断、类型快照与调试会话；将只读查询、编辑操作和调试进程控制作为清晰的请求能力，保留可定位的失败原因与请求取消。

    - [ ] 功能源码：CPS 安装的 CXTSP/CXLSP 已消费普通 CUDA CXC 的 C++ 语义事实，CXTSP 已通过安装的 cppfront 和 CUDA CXC 提供 CPP2 类型与源位置查询，两条路径含实际 GPU 作用域查找。

    - [ ] 功能源码：CXLSP 结构化诊断发布可由 GPUI 文档诊断界面直接消费，保留显式 URI、协议和本地编辑版本及可导航位置。

    - [ ] 功能源码：CXLSP 与 Agent 共用正常工作区、native constraint 语义和类型快照；源测试覆盖上下文切换。

    - [ ] 功能源码：WorkspaceEdit 对当前 open buffers 的版号和可定位 source 编辑计划，统一 CXLSP 用户侧 rename 入口。

    - [ ] 功能源码：同一 CXLSP/无头 Agent 请求入口提供 snapshot-bound report-local type occurrence 查询、角色过滤和分页上限，声明实际 methods。
- [ ] **19.9** 提供按需安装的协议组件、离线启动说明、客户端配置、能力表与 C++/Cpp2 工作区示例；把正则模式字段补全/错误、MSVC 配置及调试入口接入同一体验。协议、后端、操作系统和语言的交付状态分别记录，基础编译包保持独立可用。

    - [x] 功能源码与定向测试：CXLSP 的 cx.toml 正则字段补全和键定位识别单引号 TOML 字符串内的大括号、井号及反斜线，支持数组中的模式对象；修正既有测试源码的字符串拼写，定向单元通过。


    - [ ] 功能源码：CPS 实际安装 CX、CXLSP、CXTSP、CXDAP、CXDBG；各独立运行，已安装 CX 可从离线 CPS 描述符解析已安装 CXTSP。

    - [ ] 功能源码：CXLSP/CXTSP/Agent 增加实际 MSVC build/check 报告的 nativeToolchainContext 查询，按工程、目标、配置和源文件选取原生编译器参数。

    - [ ] 功能源码：cx.toml 模式对象的 regex、engine、flags、mode 与 max-steps 原生字段补全及位置映射（含单元测试源码）。


- [ ] **19.10** 交付自有 CXLSP 可执行组件与内置入口，连接已实现的协议会话、工程模型、CXC 事实和 Cpp2 源映射；完成 cx lsp 及编辑器配置的默认选择。

    - [ ] 功能源码：独立 cxlsp 与 cx lsp 正常入口已直接接现有 --transport ipc/--endpoint，兼容 clangd 保留 stdio；源码级 CLI 会话用例已登记。

    - [ ] 功能源码：cx lsp 默认直接进入自有 CXLSP，显式 --provider clangd 保留兼容选择；独立 cxlsp main、VS Code/Eglot 配置已提供。
- [ ] **19.11** 交付自有 CXDAP 服务，直接对接 CXDBG 引擎，处理 DAP 自身 request/response/event、取消、断开与终止；完成 cx dap 的默认选择。

    - [ ] 功能源码：自有 CXDAP 默认入口、实际 CXDBG 本地子进程调试会话、独立 stdio framing、进程 stdout/stderr、继续/暂停/终止事件已接 CX 与独立组件。
- [ ] **19.12** 明确自有与显式外部 provider 的配置、错误和安装边界，客户端按实际能力协商；基础编译工具与可选协议组件各自可独立使用。

    - [ ] 功能源码：CXTSP 与 cx tsp 的公开语言、帮助和能力均为 CPP/CPP2；旧通用 cx protocol serve --kind tsp --provider python-facts 作为显式历史兼容入口，CXTSP 默认原生语义。
- [ ] **19.13** 编写 CXLSP/CXDAP 的消息、文档/会话、取消、源映射、CXDBG 调试动作和默认路由单元测试源码，提供离线客户端使用例。

    - [ ] 单元测试源码：8 组 CXLSP 内存会话、固定工作区 fixtures 与真实 stdio 测试入口已交付；CXDAP 独立会话 mock 测试源码已写入。

- [ ] **19.14** 独立交付 **CXTSP** 可执行组件 `cxtsp`、`cx tsp` 默认自有入口和原生可选安装包，复用 CXTSP 共用协议会话，对 C++/Cpp2 工作空间提供能力声明、原生类型快照和查询。

    - [ ] 功能源码：独立 cxtsp 的 native workspace package packages/cxtsp/cx.toml 和 CMake EditorTools 安装入口已接源码；其进程入口为 cxtsp_main.cpp。

    - [ ] 功能源码：独立 cxtsp_main.cpp、CMake CXTSP standalone/CX::TSP、CX 普通 cx tsp serve/capabilities 与 cx protocol serve --kind tsp 默认路由已写入，native CX package 登记自有实现。
- [ ] **19.15** 将 CXTSP 对接 CxAanalyzer 的真实类型/符号/约束语义数据库、CXC 原生 report、增量项目目标和 Cpp2 用户源文件。提供类型引用、上下文期待、重载/模板/约束、C++ module/头文件上下文及错误状态的共享语义请求。

    - [ ] 功能源码：CXTSP 从真实 CX check 工程上下文重新调用 CUDA CXC，取得当前 C++ 声明类型和 GPU 类型结构报告。

    - [x] 功能源码：Linux 原生 CXC 的 C++ 与 Cpp2 语义事实进入 CXTSP/CXLSP，真实前端声明类型和增量失效用例通过。

    - [x] 功能源码：CXTSP 独立只读会话查询同一发布的 C++/Cpp2 语义材料，并隔离各自的类型句柄；editor-cxtsp-readonly 定向测试通过。

    - [ ] 功能源码：CXC 成员类型 owner 与 pack 关系及 CXTSP/CXLSP 原生类型图共享同一真实报表字段。

    - [ ] 功能源码：CXTSP/CXLSP/Agent 共享原生转换与重载、Cpp2 生成与原始位置的准确查询，文档和快照过期状态。

    - [ ] 功能源码：CXTSP 类型图、模块依赖与真实 CPP2 源位置回映射接入共享项目事实查询及正常 source/test lists。

    - [ ] 功能源码：自有 CXTSP 默认使用 CxAanalyzer owning Context（可显式配置），CXLSP 可选择共享服务；真实 CXC byte-range 和类型上下文接入 query、declaration 与已知 CPP2 source-map 路径。

    - [ ] 功能源码：CXLSP/CXTSP 的 cx/analyze、cx/analyzerQuery、cx/analyzerCapabilities 与 native 类型查询复用 CxAanalyzer owning Context；真实 CXC 原始报告和当前工程材料，编辑/依赖/项目切换释放旧快照。
- [ ] **19.16** 编写 CXTSP 独立协议、C++/Cpp2 文档增量同步及类型查询、快照失效、源映射、分析器接入和本机离线客户端单元测试源码与实际工程示例。

    - [ ] 功能源码：CPP/CPP2 正常 stdio/协议、真实 CXC 类型事实、expectedContext、源映射失效、Analyzer integration、独立 cxtsp CLI 与 native 示例的测试源码已登记。

    - [ ] 功能源码：新增 examples/cxtsp-native/cpp 与 cpp2 的独立原生项目清单和真实源文件；CXC CLI 类型上下文测试源码覆盖初始化、调用参数、return 与引用 declared type。

    - [ ] 功能源码：新增 tests/editor_cxtsp.cpp、editor_cxtsp_cli.py，覆盖 C++/Cpp2 默认路由、类型查询、源映射和语言边界，已登记测试源码。

设计入口　[协议能力与实现分层](CX/docs/editor-protocols-roadmap.zh.md)。官方资料：[LSP](https://microsoft.github.io/language-server-protocol/) · [TSP](https://github.com/microsoft/pylance-release/blob/main/docs/tsp/type-server-protocol.md) · [DAP](https://microsoft.github.io/debug-adapter-protocol/)。

## 20　MSVC 后端与 Windows 原生工具链
- [x] 20A：MSVC ABI metadata required-string 身份拒绝 ASCII-whitespace-only 字段、合法 display/toolset 保持，实际 Linux C++23 2 正8负（20A草稿）；非 Windows/ABI/runtime 实机验收。
- [x] 20B：MSVC LINK 参数分类缺失 required value 不吞下一识别 switch，显式空、joined/separate、optional map 与 response argv 重建，实际 Linux C++23 pure classifier/read test 通过（`tests/msvc_link_missing_values.cpp`、20B 草稿）；不代表实际 Windows LINK/PE/PDB。

- [x] 20A：Linux host C++23 原生 MSVC ABI profile 声明模型实际测试通过（空白跨 DLL 契约缺失、非空保留、ARM64 MDd 推断、矛盾 debug/非法 target/跨 DLL 标志拒绝；`tests/msvc_abi_profile_boundary.cpp`，`docs/drafts/20A.md`）。不代表真实 Windows/MSVC 或二进制 ABI 验收。

执行安排　planned · 将 MSVC 作为 CX 可选的原生构建后端，与 CXC 语言/Strict 能力和 Windows ABI 互操作分别推进；不改变现有 CXC 默认工具链或基础包的自包含路径。

MSVC 后端源码增量　新增工具链/SDK 发现、原生编译/链接/归档/资源/清单动作、依赖和模块 IFC 资料、诊断、声明 ABI 与调试配置，以及独立 Windows 子进程环境。`cx msvc` 提供动作计划和显式构建入口；原生 build/check 接入首批显式 legacy 源集，Strict、Cpp2、C++29、统一包图与完整增量执行不静默降级。见[后端源码说明](CX/docs/msvc-backend-implementation.md)。本批没有运行发现、编译或构建，20.1–20.9 完整范围继续未完成。

- [ ] **20.1** 为 `cx.toml` 工具链模型和 CLI 增加明确的 MSVC 后端选择，定位 Visual Studio/Build Tools、MSVC toolset、Windows SDK 及 host/target 架构；支持显式路径与自动发现，准备构建子进程环境并记录所选版本，不要求用户先在交互终端手工执行环境脚本。

    - [ ] 功能源代码：MSVC/Windows SDK 显式路径与发现、架构/版本描述和独立子进程环境已接入 cx msvc 及工具链配置源码。
- [ ] **20.2** 实现 `cl.exe` 编译动作和参数映射，覆盖语言标准、包含路径、宏、警告、优化、调试信息、异常、RTTI、字符编码与响应文件；保留 MSVC 原生参数入口、Unicode/空格/长路径及正确退出状态。对该版本缺少的语言特性直接报告能力差距。

    - [ ] 功能源代码：MSVC 编译动作、UTF-16 响应文件、原生依赖图、运行入口和 compilation database 生成已接入后端命令源码。
- [ ] **20.3** 实现 `link.exe`、`lib.exe` 及按需 `rc.exe`/`mt.exe` 的应用、静态库、DLL、导入库、资源和清单动作，管理 `.obj/.lib/.dll/.exe/.pdb` 产物、导出及安装布局，并把它们接回统一构建图。

    - [ ] 功能源码：MSVC 真实 action plan/build 报告 PDB/DEF/EXP 产物和 declared/produced/reused 状态，提供正常 pdb-report/library-kind 入口和单元测试源码。

    - [ ] 功能源码：MSVC project_input→link/mt 实际 manifest inputs/mode、链接 PDB/DEF/EXP/import lib 声明与实际动作/报告，单测源码。

    - [ ] 功能源码：MSVC native 项目/工作区的 app、static、shared、RC/manifest、导入库、PDB 等实际动作图、编译/链接/归档执行入口已接通；外部材料与更多模块组合继续推进。
- [ ] **20.4** 将 MSVC 头文件/源依赖和模块依赖输出接入增量构建，处理 `/sourceDependencies` 等版本适用的接口、PCH、生成头及多配置隔离；构建输入记录包含所选 toolset、SDK、架构、运行库和编译环境，提供可解释的重建原因。

    - [ ] 功能源码：MSVC P1689/MSVC Data 批量报告与声明源及明确 object 身份绑定，处理多单元、分区、重复/歧义和显式 ABI 头单元；接入 module_actions 与 module-batch-dependencies CLI。

    - [x] 功能源码：MSVC 工程编译上下文、包含文件参数、真实依赖报告合并和增量输入解释等模块 7 项测试全部通过。

    - [ ] 功能源码：MSVC 实际编译报告补充包含路径参数语义、实际编译器 argv 与工具链上下文；链接参数角色与真实工程 action 一同输出，附单元测试源码。

    - [ ] 功能源码：MSVC build/check 正常报告输出依赖合并和显式行动变更传播，保留已捕获依赖。

    - [ ] 功能源码：正常 MSVC plan/build/check 已报告 cx-msvc-config-material-roles/1，按真实相同 plan identity 与 produced/reused 关联 PCH、IFC、对象、PDB、资源和前序 producer 依赖。

    - [ ] 功能源码：MSVC 正常 sourceDependencies 加入实际 IFC、生成器、ABI 身份、重建原因；显式 native/msvc PCH creator 和 /Yc、/Yu、/Fp 进入真实动作图，源单测。

    - [ ] 功能源码：MSVC native test-components 的实际 translation units、runner 与项目/测试报告接线完成。

    - [ ] 功能源码：MSVC /sourceDependencies 后实际 module/header-unit scan 接增量依赖输入。

    - [ ] 功能源码：MSVC 普通 compile/link、compdb 接入显式响应文件输入；资源引用依赖闭包进入真实 action inputs 与元数据，提供两条可用命令和单测源码。

    - [ ] 功能源码：MSVC 实际项目执行链已消费 generators、PCH creator/consumer、增量状态和正向依赖闭包，未知闭包保留完整重建。

    - [ ] 功能源码：真实 MSVC /sourceDependencies、compdb、run-plan 及构建结果报告已进入项目路径；另新增 PCH、增量决策及 module scan helper，待完整项目消费接线。25 个 MSVC CLI 单测源码已写入。
- [ ] **20.5** 支持 MSVC C++ 模块、分区、header units、IFC 与适用的 `import std` 路径，明确扫描、编译顺序和导出关系；隔离不同编译器、工具集、架构及配置产生的模块材料，不跨后端直接复用 BMI/IFC。

    - [ ] 功能源码：MSVC modules.units[].dependencyReport 实际进入 native module action，读取 MSVC /sourceDependencies 或 P1689 report，显式 source/interface/ABI 输入及 IFC 兼容边界；普通 CLI 与整合单测源码。

    - [ ] 功能源码：MSVC headerUnits 与 standardLibrary/moduleStandard 已接真实 /exportHeader、IFC/OBJ、std.ixx 与 std.compat.ixx 依赖、模块前置动作和普通计划/compdb/check；TOML Schema、11 组 CLI fixture 与 C++ 单元源码已登记。

    - [ ] 功能源码：主模块、分区、多个实现和普通 importer 的拓扑 IFC 路径、跨工作区材料及 check 所需 IFC 已接实际计划和执行。
- [ ] **20.6** 在依赖解析、原生包和迁移模型中表达 MSVC ABI、COFF/PE、CRT 及 `/MD`、`/MT`、Debug/Release 区别；处理 `.lib` 静态库/导入库的身份、运行时 DLL 与异常/分配器跨边界约束，区分 MSVC 与 clang-cl/CXC 兼容路径。

    - [x] 功能源码：CXC 的 Windows x64 链接已区分 DLL 具名与序号导入，COFF 短导入记录、PE 查找表及 IAT 使用相同导入身份。真实 NONAME DLL 用例与原具名导入用例通过。

    - [ ] 功能源码：CXC 的 Windows 原生 PE 链接已读取普通 AMD64 COFF 具名导入库，写出导入目录与 IAT。CPU 和 RTX 4050 符号解析产物均由 Windows x64 加载 KERNEL32.dll 并通过实际导入的 ExitProcess 返回预期退出码。

    - [x] 功能源码：MSVC 短导入对象类型/DLL/hint/ordinal 与实际 PE regular/delay import 模块元数据，运行时 staging 由已构建 PE 选择声明的 DLL，MSVC 定向模块 15/15。

    - [x] 功能源码：CXC COFF 短导入对象数据及 ordinal/hint 经实际 cxc-gpu-stage-native coff-archive-info 输出；CXC 设备模块 18/18，普通代码与数据导入元数据可消费。

    - [ ] 功能源码：MSVC 声明型 ABI 与 CPS 组件匹配实际接入 cx msvc abi 输出，处理 CRT、配置、目标架构、链接角色、clang-cl/CXC 显式 ABI。

    - [ ] 功能源码：MSVC native ABI、unit/target/config context 与 host tool、目标 CRT/DLL/import library 的真实材料角色报告，编译诊断 sourceLinks 按源位置。

    - [ ] 功能源码：MSVC 正常 CPS consumer 对显式本机 artifacts 的 DLL/LIB/CRT toolset/SDK/真实源配置 ABI 做选择，运行闭包使用实际 native 图、CPS resolver/runtime_plan，host 工具与目标关系清楚，相关功能单测源码。

    - [ ] 功能源码：CPS 与 MSVC 选择的 installed named module partition/IFC、真实 /reference 和显式 runtimeStage.selection import name 接实际 DLL staging，保留缺失依赖错误及测试源码。

    - [ ] 功能源码：MSVC native.msvc.runtime-stage 显式配置驱动 DLL/runtimeFiles 工作区依赖 closure 与真正 run/debug 启动前 stage，失败路径和源码测试。

    - [ ] 功能源码：MSVC 显式 materials、CRT/架构/IFC 语言身份与运行 DLL 目录已入原生构建链；CPS 的已安装依赖也已接实际 MSVC 入口。
- [ ] **20.7** 将 CXC 内建 Cpp2 的标准 C++ 输出接到 MSVC 编译动作，保留源映射；为 Strict 与 C++29/反射/契约等需求分别报告 CXC 前置检查、MSVC 能力和组合限制。MSVC 选项不等同于 CXC Strict；无法维持语义的组合明确拒绝，不静默降级。

    - [ ] 功能源码：正常 MSVC x64 C++20/23 受支持的 .cpp2 项目实际内建翻译→托管 CXC Strict 前置→cl.exe，strict失败阻止 cl，具备 staged graph 和正反 CLI 单元源码。
- [ ] **20.8** 把 MSVC 编译/链接诊断、依赖位置、PDB 和运行失败接入终端/JSON、LSP 编译上下文及 DAP 调试配置；保留原始错误编号和源行，按目标架构和所选调试器声明可用能力。

    - [x] 功能源码与定向测试：MSVC 工具链诊断解析支持路径:行:列和路径:行形式的编译器输出，保留严重级别、原始文本与关联 note，并识别 Windows 盘符路径；混合格式和源码标记定向单元通过。


    - [x] 功能源码：MSVC 格式诊断支持 Clang-cl 的编号源码上下文和指示范围。Linux 解析单元和 Windows 原生 CX 使用实际 Clang-cl 输出的命令行用例均通过。

    - [x] 功能源码：PE 导入目录结构化错误及显式 MSVC ABI 目标的运行阶段文件装配实际通过单元。

    - [ ] 功能源码：MSVC 真实兼容诊断及原生构建/Cpp2 源映射支持相邻 sourceLine、caretLine 和可明确确定的 ASCII caretStart/Length；保留原编号与 note 关系。

    - [ ] 功能源码：C++/Cpp2 原生工具链语义查询共享 MSVC 输出选定的头文件、工具角色及配置上下文。

    - [x] 功能源码：MSVC 链接参数角色、实际 editorCompileContexts 转译和 Cpp2 源映射适配的模块测试通过。

    - [ ] 功能源码：MSVC build/check 上下文适配器使用真实 editorCompileContexts、编译器身份及 Cpp2 生成源信息。

    - [ ] 功能源码：MSVC normal action 结构化 NativeDiagnosticLinks、真实 source/ABI/unit/target，生成 Cpp2 位置来源依旧按已有映射。

    - [ ] 功能源码：MSVC linker/archive structured context 进入实际报告，普通 cx debug -p MSVC build→runtime stage→CXDBG，owning LaunchOptions 真实 argv/cwd/env，PDB explicit metadata 与源码测试。

    - [ ] 功能源码：MSVC Cpp2 cl/CXC 实际结构化诊断按本次生成材料/source map 归还原文件行，compilation database 保留真实生成源码及 Cpp2 来源，源码与测试登记。
- [ ] **20.9** 提供 Windows x64 首批项目、静态库/DLL、模块和 Cpp2 的开发示例，后续再扩展 ARM64 等目标；记录工具链发现、Build Tools/SDK 外部准备、许可与可再分发边界、离线使用和 CI 配置。实现、编译运行、SDK 分发和公开发布分别推进，普通用户无需为默认 CXC 路径安装 MSVC。

    - [ ] 功能源码：加入原生 MSVC x64 DLL 与导入库工作区、消费应用、CRT 及运行时 DLL 布局示例。

设计入口　[MSVC 后端分层与实施顺序](CX/docs/msvc-backend-roadmap.zh.md)。官方资料：[命令行工具链](https://learn.microsoft.com/en-us/cpp/build/building-on-the-command-line?view=msvc-170) · [编译选项](https://learn.microsoft.com/en-us/cpp/build/reference/compiler-options?view=msvc-170) · [源依赖](https://learn.microsoft.com/en-us/cpp/build/reference/sourcedependencies?view=msvc-170) · [IFC 输出](https://learn.microsoft.com/en-us/cpp/build/reference/ifc-output?view=msvc-170)。


## 21　CXLINT：默认自有静态分析工具
- [x] 21B：nodiscard 正常非空物理范围或显式原生 sourcePoint 合法 scalar boundary 才诊断，EOF/空文档/未标记/续字节拒绝，禁止空修复；真实 importer+consumer 联合 fixture 与 direct host/SDK 测试通过，21B草稿。
- [x] 21B：native ignoredResult malformed row 非 object/布尔字段类型错误单独拒绝，合法普通和原生 point siblings 保留；真实 importer+consumer host regression 4负2正及 SDK C++29 TU 通过，21B草稿。
- [x] 21B：local address escape consumer 拒绝 UTF8 scalar continuation 中 provider point 和 out-of-source，合法点保留；真实 GNU C++23 focused test 和 SDK C++29 changed TU 通过（21B草稿）。非新 facts producer 或越界检测全覆盖。
- [x] 21B：LifetimeFact 保留有效原生 sourcePoint dangling 诊断，普通范围与 removal edit 必须 nonempty/UTF8 boundaries，不猜测 extent；实际 host direct 两套及 importer+consumer 联合1/1、SDK C++29 三 TU通过，21B草稿。
- [x] 21B：真实新 native CXC localShadow 到实际 host CXLINT，嵌套遮蔽精确警告，独立函数/兄弟块无误报，CLI exit0（tests/cxlint_cxc_local_shadow_cli.py、21B草稿）。
- [x] 21B：真实 CXC 自动局部引用返回事实到实际 CXLINT，精确悬空引用错误、4 种负例无误报（tests/cxlint_cxc_dangling_reference_cli.py、21B草稿）；无 UB 执行。
- [x] 21B：真实 CXC selected-callee ignoredResult facts → 真 host CXLINT nodiscard 与普通 result discard 两精确 point finding、原 reason 保留；void/explicit void/initializer/return 负例不报，无 edit/diagnostics，实际 CLI PASS（`tests/cxlint_cxc_discarded_result_cli.py`、21B草稿），未执行函数。
- [x] 21B：当前真实 native CXC narrowing 事实 → 实际恢复版 host CXLINT 三类 float→int/int→char/double→float 点位置和原类型消息准确，char→int/float→double无误报且无 edit/diag（`tests/cxlint_cxc_narrowing_cli.py`、21B草稿），未执行函数或完整 conversion rule 证明。
- [x] 21B：真实 native CXC noexceptThrows facts 接实际 CXLINT CXLINT-NOEXCEPT-THROW，noexcept/noexcept(true) 两个精确5字节 throw finding，普通/noexcept(false)/caught 排除，无 edit/diag（`tests/cxlint_cxc_noexcept_cli.py`、21B 草稿）；仅编译事实，非运行或完整异常逃逸证明。
- [x] 21B：实际新版 CXC 真 SDK <optional> POSIX2008 facts → 真新版 CXLINT 两个准确 byte finding(140,210)、长度5、无诊断/edit、排除 engaged/foreign/unknown lvalue（`tests/cxlint_cxc_optional_sdk_cli.py`、21B 草稿）。不代表一般流敏感分析。
- [x] 21B：normalized fact consumer 拒绝 UTF8 scalar 中间 start/end 与零长度，合法 byte 范围实际测试通过（`tests/cxlint_fact_import.cpp`、21B 草稿）。
- [x] 21A：CXLINT 空控制语句规则按同一物理行判断，普通和同一行注释诊断、LF/CRLF/跨行注释无误报；生产调用编译和独立 C++20 测试通过（`tests/cxlint_control.cpp`，`docs/drafts/21A.md`），不代表 typed facts。

- [x] 21A/B 本地 suppressions 实质 reason：纯空白理由不隐藏 finding，非空有效；实现、`tests/cxlint_rule_scope_filters.cpp`、[21A](docs/drafts/21A.md)/[21B](docs/drafts/21B.md) 草稿齐备后实际独立 C++20 正反及旧 scope suite pass；完整 typed pipeline 仍待验收。

默认目标　自有静态分析工具正式命名为 **CXLINT**。项目入口为 cx lint / cx fix，独立工具入口为 cxlint，并提供可复用 C++ 分析库接口，复用 CXC 类型/控制流/符号事实、公共诊断与 CX 工程模型。当前 clang-tidy 路径的历史完成记录保留，默认迁移按下列条目推进。

- [ ] **21.1** 建立 CXLINT 自有分析器、规则注册/能力模型与默认命令入口，明确按目标/配置选择编译上下文。

    - [ ] 功能源码：cx lint/fix 默认自有 cxlint，规则注册/选择、显式源集与项目配置、--source-only、CXC/所选编译器 check 结构化报告接线已实现。
- [ ] **21.2** 以 typed AST/语义/数据流事实实现首批实际规则，覆盖资源、生命周期、空值/optional、返回值、类型转换及现代 C++ 用法；诊断具备稳定编号和源位置。

    - [x] 功能源码：CXLINT 正常 CLI 从真实 CXC 语义事实产生窄化转换规则，基础词法与局部 const move、布尔比较、算术、控制模块 16/16。

    - [x] 功能源码：CXLINT 引入实际 CxAanalyzer 分析报告，绑定文档身份与版本，保留规则、严重度、路径理由和证据；CXLINT 定向 10/10，独立工具构建。

    - [ ] 功能源码：CXC 从 nodiscard 属性 AST 保留普通 UTF-8 原因，选中函数/主模板语义写入 ignoredResult；CXLINT 真实 fact 导入在警告中显示原因、兼容合法非负整数范围。

    - [x] 功能源码：CXLINT typed/LowIR 区域、返回/局部引用、nodiscard、noexcept、资源逃逸和规则作用域共 8 项单元测试通过。

    - [ ] 功能源码：CXLINT normal import_cxc_lowir_facts 消费真实 localMemoryRanges outside_slot 与 definite store overwrite，编译器实际 instructionLocations 关联字节行列，新增稳定规则和单测源码。

    - [ ] 功能源码：CXC 原生真实局部引用返回观察补 lvalue/rvalue result type、同 report owner entity identity 和已有绑定的原始声明 source point，依旧保留正常 CXLINT 规则和生命周期单元源码。

    - [ ] 功能源码：原生 CXC 显式函数 nodiscard 契约已在 CXLINT 普通报告中选择对应规则；显式 void discard 仍不从独立直接调用观察产生。

    - [ ] 功能源码：CXLINT 正常 typed-facts 导入接入显式 nodiscard/mandatory handling 以及局部存储返回引用或 view 的语义身份与作用域事实，新 rule ID 和实际导入、排除显式丢弃单元源码。

    - [ ] 功能源码：CXC 在函数语义边界输出明确非抛出函数、保守处理 try/未求值表达式的 throw 源位置，CXLINT 和 CXLSP 共享 CXLINT-NOEXCEPT-THROW 事实规则（含单元测试源码）。

    - [ ] 功能源码：CXLINT 导入 LowIR 真实返回局部地址 source/file/byte column facts，发出 cx.lifetime.return-local-address 规则；另提供显式 declared nodiscard/nonreturn call facts 规则与源码测试。

    - [ ] 功能源码：CXC 原生返回语句语义直接识别绑定到自动局部对象的返回引用，排除静态/extern/thread_local、引用别名/捕获等不确定来源；普通 editor facts 与 CXLINT dangling-reference-return 诊断接线。

    - [ ] 功能源码：CXLINT 四种 lifetime typed facts 已接统一导入、规则表与 CXLSP 诊断链路，保留源位置及规则筛选；CXC 原生相关事实扩展继续推进。

    - [ ] 功能源码：实际 CXC LowIR CFG reachability 新增 conservative unreachableSource 事实，过滤同时出现于可达指令的源位置，CXLINT cx.control.unreachable 稳定规则及导入/源单元。

    - [ ] 功能源码：CXLINT 引入实际 LowIR pointer-origin/nullable dereference advisory 事实和源点，同时 CXC 语义 lexical shadow 消费真实作用域与 earlier binding，连通 CXLSP/CXLINT 共享 typed rules。

    - [ ] 功能源码：CXLINT 原生规则 cx.uninitialized-local 消费明确 LowIR localInitialization 已计算 advisory 事实及真实源点，接项目/独立工具/CXLSP 共用 typed 诊断。

    - [ ] 功能源码：CXC 原生 typed facts 新增语义明确的独立表达式直接调用非 void 返回值事实，CXLINT CLI 和 CXLSP 使用既有 cx.ignored-result 规则；无虚构源范围。

    - [ ] 功能源码：CXC 真正的语义 conversion/actual type 分类已经进入 editor facts 的类型事实；own CX lint --typed-facts 可接明确关联文件的真实 CXC byte point 和 normalized typed reports，提供 narrowing、ignored-result 等规则入口及源码测试。

    - [ ] 功能源码：自有词法、数值、控制流、局部类型与样式规则，以及实际 CXC 诊断编号、conversion/constraint/ownership 类型事实的归一化接线；完整 AST/数据流规则继续推进。
    - [x] 功能源码与定向测试：独立 cxlint 命令通过 normalized typed-facts 输入 optional 访问事实，规则过滤与 JSON 诊断保留准确范围，已覆盖未证明和已证明 engaged 两种情况，Linux 定向 CLI 测试通过。

    - [x] 功能源码与单元测试：CXLINT typed-rule 接受明确 optional receiver、直接 `value()` 调用与 all-path engagement 事实；仅对已证明 optional 且未证明 engaged 的访问报 `cx.optional.unchecked-value`，不从拼写猜语义、不自动修改，定向单元通过。
    - [x] 功能与测试源码：CXLINT 消费 CXC 原生 optionalValueAccess 的明确 disengaged-temporary 状态及实际 class type ID、物理 member byte range；未知、非同文件、无有效类型或范围的事实不报告，重复记录只报告一次；真实 CX 构建 CXLINT 及 standalone CLI 正反例通过。
    - [x] 原生 CXLINT fact importer 包：cx-native-cxlint-fact-import-test 的实际 CX 编译、18 TU 链接和 1 原生定向测试通过，compiler report 及 normalized 事实正反例覆盖；进入自身 CI。
    - [x] 联合验收：真实新 CXC 生成 declaration-only optional facts，真实 CXLINT CLI 恰好诊断两个已证明的空临时对象、准确 member byte range 且无猜测修复；engaged/foreign 不误报。
    - [x] 忽略返回值的自动修复只在整个已证实 expression statement token 完整时生成；嵌套参数或其他非空白 token 不可删除或改写，真实新 CX 原生 CXLINT registry 4 例通过（含正反例）。
    - [ ] 实际 SDK 完整 std::optional 头以及由控制流/函数合同驱动的流敏感访问事实待专项联合验收；实际原生 feature probe 已通过，当前真实 SDK 头在 if ! consteval 语法上仍阻塞。
- [ ] **21.3** 提供语义约束下的修复建议、冲突处理、预览和显式应用，保持宏、生成代码、Cpp2 与跨文件位置归属。

    - [ ] 功能源码：CXLINT 修复的实际变更支持显式 --format 连接 CXFMT 标准格式入口、逐文件 EditorConfig 或项目自定义配置，预览包含两阶段合成补丁和相关测试源码。

    - [ ] 功能源码：有界 disjoint text edits、修复 patch 预览、显式 apply、源路径归属与失败恢复接入默认 fix。
- [ ] **21.4** 接入 CXLSP code actions、CXFMT、CLI/JSON、工作区与 CI；severity、过滤、规则配置和退出状态具有统一语义。

    - [x] 功能源码：CXLINT 源码修复执行支持排序、相同编辑合并、边界插入、冲突拒绝及文本保存；配套真实格式化与 typed lint CLI 测试通过。

    - [ ] 功能源码：CXLINT 单独 CLI typed-facts-format analyzer、版本和来源参数，CLI JSON 保留 analyzerEvidence，原生测试源码。

    - [ ] 功能源码：正常 CXLINT project lint/fix 从 [lint] severities/suppressions 消费逐规则、逐源文档和字节范围配置；保留 suppression 原因及 JSON suppressedDiagnostics，范围内被抑制的规则不进入 fix；补单元测试源码。

    - [ ] 功能源码：两个新 typed 规则接入统一 rule table、公开 CX::Lint 和普通 CLI/CXLSP 所用的 typed provider 导入；相应完整范围和无自动修复测试源码。

    - [ ] 功能源码：CXLINT 项目显示选择复用 CX Core 的 cx.toml selection.diagnostics regex 配置，规则 code/source 字段与 CLI JSON/终端统一消费。

    - [ ] 功能源码：CXLINT 与 CXLSP 共用 typed rule、诊断严重级别、编号、消息和规则选择；对当前 unsaved binding 支持即时开关及 push/pull。

    - [ ] 功能源码：CXLSP 本地 diagnostics/codeActions 复用同一 cxlint findings 和真实源位置；CI 的 lint 默认入口已切换。
- [ ] **21.5** 完成 CXLINT 默认实现的安装/离线组件接线，编写规则、错误、修复边界及实际项目调用的单元测试源码。

    - [ ] 单元测试源码：lexer、规则、编辑冲突、编译器事实与 CLI 默认路由/纯源预览及写回用例已写入并登记，未运行。

- [ ] **21.6** 交付独立 CXLINT（cxlint）可执行组件、库接口、版本与能力报告；与 cx lint / cx fix、CXLSP 与 CXFMT 统一默认规则和配置，明确显式兼容 provider 的使用入口。

    - [ ] 功能源码：自有工具统一命名 CXLINT，独立 cxlint/native 包/CMake 组件、CX::Lint 库、版本、能力、规则与 typed-facts 入口及 CLI 测试源码已落地。cx lint/fix 继续默认使用 cxlint，clang-tidy 为兼容后端。

    - [ ] 功能源码与单元测试：ignored-result 规则为独立表达式语句生成完整单条替换，将调用显式转换为 void 并保留原表达式求值。单元测试应用该编辑后核对完整源码。

    - [x] 功能源码与单元测试：CXLINT ignored-result 修复进入 CXLSP quickfix，按文档版本返回完整 documentChanges，将调用改成显式 void 丢弃；editor_lint_fix_action 定向测试通过。

## 22　CXDBG：默认自有调试工具
- [x] 22A：source breakpoint 纯路径 identity 保留 drive root，不将 C:/../src 与相对路径混同，实际 C++20 精确 drive 与 wrong-drive 负例及原回归（22A草稿）；非原生 Windows/调试会话验收。
- [x] 22B：local scalar value 状态只有全部所需字节明确 optimized_out 才报告；混合 unavailable、short capture 与 partial 正反实测通过（`tests/cxdbg_value_rendering_core.cpp`、22B 草稿）；未验收进程/DAP。
- [x] 22A：DWARF address table 第 4096 个 contribution 解析、第 4097 个结构化 resource_limit 与普通不存在区别，实际 C++20 host 回归通过（`tests/cxdbg_dwarf_address_table.cpp`，`docs/drafts/22A.md`）。

- [x] 22A/B bounded DWARF abbrev 同一 table duplicate_code 拒绝且不发布 partial；独立 table 相同 code 合法。对应实现、`tests/cxdbg_dwarf_abbrev.cpp`、[22A](docs/drafts/22A.md)/[22B](docs/drafts/22B.md) 草稿齐备，实际独立 C++20 suite 通过；不宣称进程/stack/Windows/DAP 联合。

默认目标　DBG 能力由自有 CXDBG 承担，调试引擎与 CLI/JSON/可选 GUI 分层；CXDAP 复用同一引擎。

- [ ] **22.1** 建立 CXDBG 会话、目标与状态机，接入 CX 构建目标、argv、工作目录、环境、配置和符号路径，完成默认调试入口。

    - [ ] 功能源码：cx debug 已能将显式选定的本地构建目标、argv、工作目录送入 CXDBG，外部调试器保留显式选择。
- [ ] **22.2** 实现 Linux/Windows 的本机调试后端，支持用户明确选择的程序启动、暂停/继续、退出、终止与资源释放；attach 能力及权限边界独立声明。

    - [ ] 功能源码：Windows 本地子进程调试后端和 Linux 自有子进程 TRACEME 路径已写入，支持进程生命周期、事件及基本运行控制。
- [ ] **22.3** 实现软件/硬件断点和单步的分阶段能力，管理模块装载、地址与源位置、线程/寄存器以及进程生命周期。

    - [x] 功能源码：CXDBG 在自有主映像内按 DWARF 子程序名或链接名定位唯一函数入口，和源码、指令断点共享安装流程。Linux 的函数名断点、栈帧和真实退出用例通过。

    - [x] 功能源码：CXDBG 的 Linux ELF 与 Windows PE 原生断点事件交付实际映像内地址，CXDAP 据此按源断点身份计数。Windows x64 的真实 PE/PDB 三次命中用例与普通源断点用例均已通过。

    - [ ] 功能源码：CXDBG 终端新增 break、breakpoints 与 delete。实际 Linux ELF 程序通过终端设置、列出、再次命中和移除软件断点，最终正常退出。

    - [ ] 功能源码：CXDBG Linux x86-64 在自有主映像内使用软件断点。覆盖 PIE 重定位、原指令恢复、断点自动重装、清除和子进程退出，真正经原生 ptrace 与 CXDAP 调用。

    - [x] 功能源码：CXDBG Windows x64 自有主映像软件指令断点已经实际命中、恢复执行、重新布点与清除；只有会话拥有的本地已停进程可设置。真实原生回归 3/3。

    - [x] 功能源码：Windows x64 自有已启动子进程支持指令级 stepIn，当前拥有停止线程的上下文与继续事件接线；真实子程序连做两次 step 并正常退出，两个原生模块测试通过。

    - [ ] 功能源码：CXDBG 原生 source breakpoint nearest/exact 可用地址计划，从真实 line table 一次遍历选择（尚待引擎地址安装），普通 symbols JSON 与单测源码。
- [ ] **22.4** 接入 DWARF 与 PE/PDB 的实际符号/行表/栈信息，提供栈帧、作用域、变量及受支持的表达式求值；Cpp2 回到用户源位置。

    - [x] 功能源码：CXDBG DWARF 5 读取 DW_FORM_line_strp，区分 .debug_line_str 与 .debug_str，支持 32 位、64 位和间接表单。原生 DIE 单元用例通过。

    - [ ] 功能源码：Linux x86-64 自有 CXDAP 默认支持读取当前栈帧的 DWARF4 标量局部变量。Clang 生成的真实 PIE 与非 PIE 用例可读取两次停点的有符号、无符号、布尔和浮点值，旧句柄失效，并能从 DWARF 编译目录恢复 Clang 的相对源码路径。

    - [ ] 功能源码：Linux 原生 CXDBG/CXDAP 将独立启动进程的 ELF 可执行映射换算为链接时地址；真实固定地址 DWARF 4 和 PIE DWARF 5 程序均返回当前指令和调用方的源码栈帧。

    - [ ] 功能源码：支持 Clang/LLD 真实 PDB TPI 对齐的 LF_MODIFIER，保留 const/volatile 类型记录；真实 CXDBG 符号查询、源码断点和窄范围类型单测已运行。

    - [ ] 功能源码：Windows CXDBG/CXDAP 解析真实 PE/PDB 命名流 /names 和 C13 源码行，支持启动前提交源码断点、运行时绑定和 verified 事件；Clang/LLD 生成的真实程序命中后清除断点并正常退出。

    - [ ] 功能源码：真实 Windows DAP 模块映射与本地 PE 导出 RVA 在 Win64 自有子程序断点测试相接。Linux x64 本机调试会话与连续指令 step 测试实际运行。

    - [ ] 功能源码：CXDBG 显式本地 DWARF DIE 作用域、类型引用、继承链与未解析引用，正常 symbols --die-offset 查询。

    - [ ] 功能源码：DebugMaterials 原生持有 DWARF DIE、PE/PDB symbol index；真实 symbols 命令及 CXDAP 名称、地址、类型/DIE 查询消费二进制材料，补固定 ELF/MSF/TPI/DBI/C13 测试源码。

    - [ ] 功能源码：CXDBG 本地 ELF 实际 .debug_abbrev/.debug_str_offsets/.debug_addr contribution parser 与显式索引查询，PE PDB public/procedure symbol records、TPI pointer/modifier/arglist/procedure 及 CodeView section RVA；正式材料/JSON、源码测试。

    - [ ] 功能源码：CXDBG 显式本机 PE 材料解码命名/ordinal/转发导出记录并纳入正常 symbols JSON；ELF .debug_ranges/.debug_rnglists 可按显式 list offset、base 解码区间，未提供索引地址表时报告缺失；增原生调试符号单测源码。

    - [ ] 功能源码：新增实际本地 DWARF/PE/PDB 行表与符号材料入口；终端 bt、CXDAP stackTrace 消费本会话拥有的已停止子进程 x64 帧，支持有界 frame-pointer 链，带 partial/RVA 范围与单元测试源码。
- [ ] **22.5** 展示 Core/cx-model 值、异常和模块信息，保留不可用/优化后值/部分读取的结构化原因。

    - [ ] 功能源码：CXDAP 自有本地变量快照分页和展示提示，保留数组、聚合、不可用与优化后值的稳定引用。

    - [ ] 功能源码：DAP 可选的显式当前停止会话值提供者接入受支持的本机调试材料；默认能力依引擎真实支持范围宣告，登记会话源测试。

    - [ ] 功能源码：本地显式 DebugMaterials source 记录、已提供的 TaggedLayout/LocalDebugBytes scalar/optional-like 结构化渲染 API 与源码测试。

    - [ ] 功能源码：CXDBG Windows/Linux owned 主映像模块与原生异常 stop 的结构化读取，终端 modules/exception 与 DAP modules/exceptionInfo 共用 Engine，单测和 stdio 生命周期源码。
- [ ] **22.6** 把引擎动作接入 CXDAP，CLI、Agent 与编辑器使用一致的身份、错误和生命周期。

    - [ ] 功能源码：实际安装的 cx dap/cxdap 引用同一自有 Windows x64 调试引擎，真实线程与步进事件、stdout/stderr 边界通过。

    - [ ] 功能源码：CXDBG 会话接入 CXDAP launch/configurationDone/continue/pause/disconnect 入口，用户程序输出通过 DAP event 返回。
- [ ] **22.7** 编写自有测试程序、会话/事件/断点/栈/退出的单元测试源码，提供默认离线安装及调用示例。

    - [ ] 功能源码：新增 CXDBG 自有测试子程序、native session、DAP session/transport/stdio 单元测试源码及 standalone editor tool 构建入口。
- [ ] **22.8** 以自有 GPUI 提供按需图形调试界面，复用 CXDBG 引擎；命令行与协议组件保持独立。

    - [ ] 功能源码：CXDBG 原生 GPUI 工作台新建实际拥有型 Engine 会话，用户显式 Start、pause/resume/terminate、poll 状态/线程/输出，和命令/协议组件独立交付（含 fake Engine 与真实 View 单元源码）。

    - [ ] 功能源码：自有 GPUI clipboard host 绑定 CXDBG 源码、查找、定位和命令框，支持原生复制材料与位置（含单元测试源码）。

    - [ ] 功能源码：CXDBG Workbench 通过自有 GPUI 交付源码 Go to Line（行/列、扩展选择、焦点、AX 与 Ctrl+G），复用 Win32/X11 键盘输入并提供测试源码和使用例。

    - [ ] 功能源码：实际 CXDBG GPUI Workbench 使用 DebugMaterials、TreeTable/DataTable、只读源码、属性及 Dock/Breadcrumb/Toast，正式可选入口与单测源码。

## 23　自有 GPUI 框架

目标　提供 CX/CXC 自身实现的现代 C++ GPUI 框架。视图、状态、布局、事件和渲染组织由项目源码提供；平台窗口和 GPU 驱动接口具有明确适配边界。GPUI 作为按需应用层组件，复用 Core/cx-model。 采用 [GPUI（gpui.rs）](https://gpui.rs/) 的框架架构与开发体验作为参考，原生实现适合 CX 的 C++/Cpp2 API。

- [ ] **23.1** 建立原生包、模块、应用生命周期和窗口平台层，先覆盖当前 Linux x64/Windows x64 路线。

    - [ ] 功能源码：原生 cx-gpui 包与 cx.gpui 模块，Windows own HWND/X11 own Window 平台源、可选 CMake 后端及小型计数应用已交付。
- [ ] **23.2** 实现实体/视图、响应式状态、更新/订阅、拥有/借用与调度契约，对接 Core Task、取消及结构化错误。
    - [x] 23A：FrameScheduler 独立 host C++23 回归实际通过（失败重试、替换截止时间、失效 ticket、取消重试；`tests/gpui_frame_scheduler.cpp`，`docs/drafts/23A.md`）。

    - [ ] 功能源码：GPUI Core Task 的 view/state dispatch、取消、异常、失效、所有者线程、队列丢弃和完成语义通过实际异步单元测试；修复挂起 Task 对已排队生命周期 tracker 的多余持有。

    - [x] 功能源码：GPUI 文档编辑历史、按文档焦点恢复等扩展完成模块测试，17 项全部通过。

    - [ ] 功能源码：文档编辑历史/批次撤销、文档级焦点恢复接入原生 GPUI 公共头、构建与测试源码。

    - [x] 功能源码：GPUI 文档状态、订阅、标签与搜索的模块实测，12 项单元及实际示例通过（Windows 本地 GCC，含文档工作区示例）。

    - [ ] 功能源码：自有 GPUI DocumentWorkspace 原生拥有多文档/标签顺序、版本、dirty、显式关闭/重开和编辑事务，连接已有 TextDocument/State，正常库与源单元。

    - [ ] 功能源码：自有 WindowSession、View<Workbench>、ElementTree、Scene 与 Renderer 连到 cx-tensor-gpui-example 的实际项目入口及交互源码。

    - [ ] 功能源码：拥有实体树、响应式 State/Subscription、Dispatcher、焦点与输入值、显式绑定和帧请求状态已进入 GPUI 公共源码。
- [ ] **23.3** 实现布局树、尺寸/约束、文本与样式、绘制列表/场景及基本组件。

    - [ ] 功能源码：新增真实 Scene 渲染的 TextField、TreeView 和声明式 custom Element 组件，支持选择、焦点、键盘/鼠标、展开和绘制，配套单元与窗口示例源码。

    - [ ] 功能源码：Linux X11 GPUI renderer 提供可选 Xft UTF-8 text 绘制、真实字体/裁剪/色彩与 Pixmap 帧，原生组件 CMake 开关及测试源码已接。

    - [ ] 功能源码：新增虚拟列表、树、split view、UTF-8 文本布局/编辑缓冲、图像模型及实际解码组件，已有 GPUI 示例接自有 Scene。

    - [ ] 功能源码：2D geometry、约束/row-column layout、Scene 绘制列表、文本编辑模型、Label/Button/Checkbox 和 scroll viewport 源码已交付。
- [ ] **23.4** 实现首批 GPU 渲染后端及资源/命令生命周期，覆盖文本、图像、裁剪、合成和帧提交，声明平台/驱动范围。

    - [ ] 功能源码：原生 Windows D2D 正常窗口/Scene/DirectWrite、图像、clip、DPI 与帧提交接实际资源生命周期；target 丢失时有限重建并重放整帧，错误帧释放裁剪与 BeginDraw，含实际 Windows 单测和交互示例源码。

    - [ ] 功能源码：GPUI OwnedImage、ImageStore pin、场景持有 lease、GLX 普通帧删除退休 native texture，D2D/X11/GLX 正常绘制及源码测试。

    - [ ] 功能源码：Linux Xft UTF-8 文本可选 renderer 已接实际字体/色彩/裁剪和 CMake 组件，补功能单测源码。

    - [ ] 功能源码：Linux GPUI 可选 GLX renderer 使用真实本机 window visual/context、RGBA 图像/裁剪/alpha/圆角与明确 ASCII X font 子集，原 Linux X11 默认路径及单元测试源码。

    - [ ] 功能源码：Direct2D/DirectWrite 和 X11 软件渲染路线、图像资源、裁剪与帧提交源码已接目标；GPU 完整平台与渲染验收继续推进。
- [ ] **23.5** 实现输入、焦点、键盘/鼠标、IME、剪贴板、DPI 与可访问性接口，保持平台资源归属。

    - [x] TextField 单词级移动、选择、删除及撤销重做，TextEditor/TextField Ctrl+Y、Ctrl+Shift+Z、Win32/X11 键映射和字素边界复用源码；独立 host C++23 测试实际通过，CX 原生入口已登记。
    - [ ] 已恢复 M1 种子与预览 SDK，实际 `cx test -p cx-native-gpui-word-redo-test` 通过。

    - [x] 功能源码：GPUI X11 实际复制支持 ICCCM INCR 大文本分块发送。隔离 X11 双连接用例覆盖逐块确认、旧文本快照、类型化空块结束、普通文本、事件订阅恢复及请求窗口提前销毁；原分块接收测试同时通过。

    - [ ] 功能源码：X11 读取剪贴板支持 ICCCM INCR 分块传输。实际 X11 私有窗口测试覆盖分块 UTF-8 字节拼接、接收预算和不相关属性事件保留。

    - [x] 功能源码：Linux X11 读取 Xft.dpi 或屏幕物理尺寸，窗口 DPI 与重设尺寸事件携带逻辑尺寸，鼠标坐标与文件对话框随缩放更新；比例单元已通过，三个 X11 平台源文件已原生编译。

    - [ ] 功能源码：原生 Windows Own HWND 的 MSAA accSelect 选择、追加、移除、范围扩展与焦点组合；实际 COM IAccessible 调用通过应用回调刷新稳定选择树。

    - [ ] 功能源码：FileDialogFlow 支持 caller-owned 非阻塞异步 provider，选定结果只在 UI owner dispatcher 应用，stop_token、版本/窗口变化、取消、重复结果和销毁路径有单元源码。

    - [ ] 功能源码：GPUI 可访问性选中子节点支持传递至 Windows MSAA 的 IAccessible::get_accSelection，覆盖单选、多选、无选中与快照更新，有原生窗口单测源码。

    - [ ] 功能源码：GPUI 视口可访问性、窗口几何、文档焦点与搜索导航等 17 项通过。

    - [ ] 功能源码：列表视口可访问性和跨显示器窗口几何状态接入原生 GPUI，附模块单元测试源码。

    - [x] 功能源码：焦点、键盘导航、可访问文本/表格选择、弹窗布局与实时区域的 12 项 GPUI 模块测试通过。

    - [ ] 功能源码：GPUI ElementTree 的普通 focus/Tab/pointer capture 由 FocusScope 处理，稳定控件 ID 驱动 modal scope push/pop 和 View 重建交互状态恢复。

    - [ ] 功能源码：GPUI 实际 TreeKeyboardNavigation、PopupLayout 与 FileDialogFlow 拥有焦点/可见行、viewport 定位、明确用户文件选择及当前上下文版本，正常模块/库与源单元。

    - [ ] 功能源码：工作台实际采用拥有型资源、结构化日志 ring、keymap 和 focus，示例与源测试已登记。

    - [ ] 功能源码：TextField 与 TextEditor 复用宿主 clipboard，Win32/X11 原生窗口接线与可注入剪贴板回调测试源码。

    - [ ] 功能源码：GPUI owning CompositionEvent 进入正常 focused TextField/TextEditor 的 ImeController，X11 XFilterEvent、KeyPress UTF8/无 IC 键文本回退，CXDBG Source Find 与真实 composition 单测源码。

    - [ ] 功能源码：GPUI Windows/X11 真正 wheel axis/方向/逻辑像素事件入口，正常 TextEditor 双轴/DataTable 垂直消费；原生源码测试。

    - [ ] 功能源码：GPUI TextLayout/TextBuffer/TextEditor/TextField 实际使用 Core 字素簇进行宽度、换行、方向键、选择、退格/delete、插入和 IME 提交，含真实 View、剪贴板与字素编辑单测源码。

    - [ ] 功能源码：Linux GPUI X11 XIM preedit 组合回调和原生 commit 路线已接；首批 Windows/X11 输入支持继续增强。

    - [ ] 功能源码：Windows GPUI Window 已接原生 WM_GETOBJECT 可访问性入口和 IME 文字组合/提交事件，自有元素树与输入接口及单元测试源码。

    - [ ] 功能源码：Windows/X11 native window event 转换、X11 explicit clipboard selection 和平台输入动作接线已写入对应后端。

    - [ ] 功能源码：本地键鼠/焦点、文本编辑与 IME composition 值、内部 accessibility tree、平台事件适配及显式 Windows 剪贴板源码。
- [ ] **23.6** 将资源/Shader 及生成文件接到 CX 原生项目图；底层平台维护工具与普通用户运行组件分别装配。

    - [ ] 功能源码：普通 native app 链接后按 [native.resource-stage] 在实际 app 的目标依赖闭包中 stage caller-owned resources，生成 resourceStaging artifactReport；GPUI 原生资源示例默认从 exe 邻接目录加载主题。

    - [ ] 功能源码：CX workspace 原生 GPUI resource-outputs 项、拥有型 CXAP theme、cx-model JSON 调色和同一 Window/Renderer 与 headless 场景示例。

    - [ ] 功能源码：cx.toml 新增 native.resource-outputs，cx plan 正常输出 resource identity、声明材料路径和显式 host tool 生成归属，schema、工程模型、源单元。

    - [ ] 功能源码：Windows native AX 入口与 Linux owning AX snapshot、GUI 焦点及键位映射进入实际工作台，源测试已写。

    - [ ] 功能源码：新增 owning CXAP 资源包、实际图片解码和 ImageStore 安装及 text/shader-source bytes 入口，加入 GPUI 组件和单元源码。
- [ ] **23.7** 提供 cx-model 数据绑定及原生 capnp 的显式应用数据入口，编写布局/状态/输入/资源生命周期的单元测试源码与小型应用。

    - [ ] 功能源码：普通 CapnpSettingsModel/View 真实消费 cx-model 动态读取/patch，SettingsForm 原子候选提交、State 订阅与 reactive table 联动，AssetPack→CPU RGBA→拥有图像→native Renderer 实际应用；公开 CX::GPUIModel、原生三个包、五项单元源码。

    - [ ] 功能源码：GPUI OwnedImageElement、应用示例与资源拥有生命周期单元测试源码。

    - [ ] 功能源码：GPUI owning 数据绑定直接消费 capnp 构建产物报告；几何、布局、场景、状态、输入、图像、实体、文本、组件等单元测试源码已写入。
- [ ] **23.8** 用 GPUI 构建 CXDBG 等自身真实界面，形成可复用工程例，按组件记录实际采用范围。

    - [ ] 功能源码：自有 GPUI 使用同一 CXDBG 本地 Engine，实际 UI 控制与状态输出、窗口循环和拥有会话资源；正常启动与独立测试源码。

    - [ ] 功能源码：CXDBG 原生 GPUI 工作台形成实际工具界面和可复用应用源码。

    - [ ] 功能源码：CXDBG GPUI 真实本地材料查看器采用 CommandPalette 和 Dispatcher/View Action，清筛选、翻页、首行选择、已加载来源筛选、焦点及旧输入单测源码。

    - [ ] 功能源码：GPUI 自身界面已接入 CXDBG 实际显式本地调试材料加载，添加独立可选可访问本地数据的表格、筛选、滚动与选择，以及单元测试源码。

- [ ] **23.9** 以 [GPUI（gpui.rs）](https://gpui.rs/) 为明确设计参考，发展自有 C++/Cpp2 声明式 view/element API。由实体状态与 Render/Context 产生元素树，显式 update/notify 触发后续绘制；提供组件组合、事件监听和资源生命周期，复用 CX Core 的拥有、借用及任务模型。

    - [ ] 功能源码：真实多行 TextEditorState/Element/View 复用 TextBuffer、Scene、输入/选择、键盘/滚动、View 焦点和可访问性，单元和小例源码。

    - [ ] 功能源码：声明式 DataTableState/DataTableElement/DataTableView 将拥有的行列、表头和活动虚拟行接真实 ElementTree/View、排序/选择/滚动 typed actions。

    - [ ] 功能源码：TabViewState/TabViewElement/TabView 复用实际 View/Context 和 Dispatcher，拥有内容并挂接活动 panel，选择动作请求焦点并触发重建。

    - [ ] 功能源码：新增自有 View<T>/Context<T>/Element、弱生命周期 listener、显式 notify、真实 build→layout→Scene，并编写 C++/Cpp2 声明式计数器示例。
- [ ] **23.10** 提供可组合的 flex/布局约束与链式样式 API，覆盖尺寸、间距、对齐、文字、背景、边框、圆角、hover/active/focus、窗口外观及主题；建立实际布局与绘制调用，逐步扩大文本、图片、图形及滚动视图。

    - [ ] 功能源码：虚拟表格实际 viewport 测量回馈、部分首行平移与父级 clip、列宽约束及 Scene/Layout 单元源码。

    - [ ] 功能源码：GPUI Slider 实际 Scene track/fill/thumb、范围/step/value、pointer capture/drag/keyboard 和共享状态，ElementTree/View 重建接线及单测源码。

    - [ ] 功能源码：链式 Style/Element、布局约束、尺寸、flex、绘制及 keyed focus/hover 路线已接真实声明式 View，覆盖首批单轴布局。
- [ ] **23.11** 参考 GPUI 统一 Action / Key Binding 模型，将应用级动作映射到键盘快捷键、菜单、按钮及命令面板，支持按窗口、焦点和上下文派发；连接目录选择、文件对话框、剪贴板与输入法等原生平台服务。

    - [ ] 功能源码：声明式 SplitView/Pane 正常 Element/View、拖拽与捕获、键盘输入、布局、折叠、AX 支持和两栏实际示例及单元源码。

    - [ ] 功能源码：新增实际声明式 CommandPaletteElement：共享状态、真实 TextField 筛选、键盘/鼠标选择、完整 Action payload 和 Dispatcher/View dispatch，焦点/无障碍与示例单测源码。

    - [ ] 功能源码：GPUI 主题、菜单、命令面板、原生文件对话框（Windows / X11）、文件浏览器、tabs 与布局组件已接入原生包及单测源码。

    - [ ] 功能源码：typed actions、context keybinding、capture/bubble 与键盘/局部事件派发已进入 View，新增对应单测源码。
- [ ] **23.12** 参考其平台与可访问性架构，完善角色、标签、状态、焦点及可访问动作，并将其映射至原生系统桥接；GPU 场景、窗口平台、文本和渲染资源以明确接口组织，先把可用路径与单元测试源码做完整。
    - [x] 23B：GPUI accessibility selection 稳定 ID、逆序延展、空替换与缺失 target、过期 anchor、重复 ID 拒绝独立 host 单测实际通过（`tests/gpui_accessibility_selection_changes.cpp`，`docs/drafts/23B.md`）；不代表原生 OS 可访问性集成。

    - [x] 功能源码：真实 GPUI HWND/MSAA COM 选择流程经 CPS 独立安装公共头与归档再次编译运行；正常 Windows 原生包与 CMake 链接声明补齐 uuid 系统库。

    - [x] 功能源码：可访问性稳定 ID 多选/范围选择模型与 GPUI 元素选择行为接入；原生多选枚举、动作与刷新测试，GPUI 模块 30/30。

    - [x] 功能源码：Windows GPUI 自有 MSAA bridge 的 IAccessible::put_accValue，UTF-16 输入转 UTF-8，文本编辑回调、只读和禁用状态；实际自有隐藏 HWND 和 COM 调用，GPUI 定向 28/28。

    - [x] 功能源码：诊断列表按实际 GPUI ElementTree 渲染并生成可访问角色、标签、选中状态、类型化激活动作，辅助技术路由测试通过。

    - [ ] 功能源码：GPUI 的 Windows MSAA 支持实质选中态查询与多选枚举，实际原生窗口测试接入。

    - [ ] 功能源码：GPUI AccessibilityLiveRegionQueue 基于拥有的 accessibility snapshots、显式节点 ID 和 bounded announcements，原生 API 与源测试。

    - [ ] 功能源码：GUI 背景任务、取消、结果过期与拥有型模型更新接入正常工作台，cx-gpui-async 提供可单独消费库与单位源码。

    - [ ] 功能源码：GPUI View 从真实已布局元素树导出 AX snapshot 和动作，Windows 同窗口刷新、生命周期及 owner/busy 边界，CXDBG 原生帧安装可访问树（含单元测试源码）。

    - [ ] 功能源码：DataTable 的 Table/Row/ColumnHeader/Cell 可访问性角色、行 selected、排序、激活动作和 MSAA 映射使用真实裁剪边界。

    - [ ] 功能源码：GPUI TabList/Tab/TabPanel 角色、selected 状态及实际 MSAA 角色/选择映射，Tab activate 复用元素事件路由。

    - [ ] 功能源码：Windows MSAA 原生可访问性桥、拥有型树快照、窗口 WM_GETOBJECT 发布和跨平台不可用原因接口源码已登记。

    - [ ] 功能源码：GPUI 声明元素的可访问树生成、角色/action 派发、Windows MSAA 与本地 IME helper 源码及平台单测接口已登记。
    - [x] 功能源码与定向测试：GPUI `VirtualListModel::page_selection` 按完整可见行数执行 PageUp/PageDown，短视口至少移动一行，边界夹紧并确保选择可见；无项目行或无效视口时保持选择不变。虚拟列表定向单元通过。
    - [x] 功能源码与定向测试：GPUI `DataTableModel::sort_by_columns` 支持有序混合升降多键排序，对相同键保持当前顺序，并在非法列索引时保留行顺序；构造时拒绝重复 row ID。数据表定向单元以 `-Wall -Wextra` 通过。
- [ ] **23.13** 建立 GPUI 风格的 CX 原生组件库与使用示例，包含基本交互控件、文本编辑、列表/树、面板、主题、应用状态和 CXDBG 调试界面。通过 CX/CXC 自身应用实际采用，统一构建、安装与离线接口。

    - [x] 功能源码与定向测试：GPUI TreeView 元素接入子树移动 action，更新视口、重绘和选择变更事件，非法移动继续传播；真实 ElementTree 分发单元通过。


    - [x] 功能源码与定向测试：GPUI 文本编辑器支持 Ctrl/Super 单词跳转、Shift 扩选以及单次可撤销的按词删除，采用现有 grapheme 边界与明确的 ASCII/非 ASCII 分类，覆盖组合字符、标点、选区和只读状态，定向单元通过。


    - [x] 功能源码与定向测试：GPUI TreeModel 支持子树在父节点间移动和同级排序，保留子树及选择状态，拒绝形成环和无效位置，隐藏选择回到可见祖先；修复递归删除持有失效节点指针，树模型单元通过。


    - [x] 功能源码：GPUI 文档工作区实际示例现在连接 LspDocumentSession、文档诊断列表、导航和关闭，完整示例与模块 27/27 测试实际通过。

    - [ ] 功能源码：GPUI 文档工作区可连接 LSP 会话与诊断发布，使用一致文档身份和 UTF-16 诊断投影。正常公开头、组件、安装路径和独立单元测试已接入。

    - [x] 功能源码：GPUI 安装后的公共 <cx/gpui.hpp> 独立消费者使用真实文档诊断发布、版本和 UTF-16 位置映射，以及 DocumentDiagnosticsElement；CPS 实际编译运行通过。

    - [ ] 功能源码：GPUI 接收实际格式 CXLSP publishDiagnostics 参数，UTF-16 源位置映射成真实文档字节范围并一次性替换版本化诊断面板，覆盖代理对和过期材料，GPUI 26/26。

    - [x] 功能源码：DocumentDiagnosticsElement 实际渲染诊断行、键盘上下与 Enter、版本绑定跳转、原生可访问激活；GPUI 定向模块 25/25。

    - [x] 功能源码：GPUI 文档诊断面板拥有版本化诊断，过滤、选择、跳转和文档变化通知；24/24 定向测试通过。

    - [ ] 功能源码：原生 DocumentWorkspace/DocumentTabsState 支持持久文档身份和标签移动、重命名、选择、单次状态通知与编辑保持，正常 GPUI 单测。

    - [ ] 功能源码：CX 原生 tensor GUI/无窗口工作台实际使用数据表、异步任务、可访问动作、cx-model 元数据和 cx-logging。

    - [ ] 功能源码：GPUI DocumentWorkspace 跨多缓冲区原子源码编辑、版本回退与一次性状态发布、每文档撤销恢复。

    - [x] 功能源码：实际 GPUI 文档工作区示例及扩展组件测试共 17 项通过。

    - [ ] 功能源码：文档搜索结果导航、按工作区版本识别结果的真实组件 API 与测试源码接入。

    - [x] 功能源码：原生文档工作区组件示例已执行通过，搜索与结果选择、文档大纲、标签及主题使用真实 GPUI API。

    - [ ] 功能源码：GPUI 文档工作区实际采用跨文档搜索窗口行、符号大纲与可访问表选中投影，已接入库入口。

    - [ ] 功能源码：原生 GPUI workspace 示例实际使用 DocumentWorkspace + DocumentTabsState、Edit transaction、未保存关闭确认、View::push_focus_scope/pop_focus_scope 与正常 Action 路径。

    - [ ] 功能源码：DocumentTabsState 绑定 DocumentWorkspace 的实际 active/dirty/close confirmation，拥有型日志视图消费 RingSink 最新事件和筛选/选择状态，Tensor Workbench normal render 使用其 rows。

    - [ ] 功能源码：真实 Tensor GPUI Workbench 使用 TableFilterSortModel 的拥有源行、数值排序、稳定选择和正常按钮/accessibility action，其他交互控件注册 native 包/模块。

    - [ ] 功能源码：工作台集成 Tensor、日志、显式本机 IPC 通知，支持版本绑定 pending apply 与撤销，源示例和测试源码。

    - [ ] 功能源码：CXDBG GPUI Workbench 和 owned-image 真实原生 Resize/DPI 同时消费逻辑尺寸及 scale，新增可交互 D2D lifecycle 示例，记录设备采用边界。

    - [ ] 功能源码：GPUI MenuBar 与 CommandPalette 实际 CXDBG Workbench typed commands、焦点/Tab/外部关闭、AX，普通 TextEditorFind/源码 Ctrl+F 和键盘导航已落，组件和测试源码。

    - [ ] 功能源码：自有 ToastStack/View 及 Breadcrumb 路径导航组件真实支持拥有状态、键盘/选择、typed actions、AX、回调和独立示例与单测源码。

    - [ ] 功能源码：GPUI RadioGroup 和 Calendar 真实 View/键盘/焦点/AX、选择和日历状态，公开组件与独立示例、单测源码。

    - [ ] 功能源码：GPUI SettingsForm 复用真实 TextField/Checkbox/ComboBox，拥有 applied/draft、Apply/Revert、错误保留、键盘/焦点/可访问性，含独立示例与单测源码。

    - [ ] 功能源码：GPUI Dock/Workbench 由真实 SplitView 和 TabView 构成四个区域，拥有布局状态和恢复入口；NumberField、ProgressBar、ColorPicker、TreeTable 组件与可运行示例、单测源码。

    - [ ] 功能源码：ComboBox/Select 交互控件，拥有选项、过滤、键盘/焦点、禁用项、回调、选择与展开 AX 状态，实际布局、示例和单元源码。

    - [ ] 功能源码：自有多行文本编辑组件含可选显式剪贴板与 IME 适配、撤销/重做及正常 View 焦点失效通知，真实输入与可访问性测试源码。

    - [ ] 功能源码：自有数据表组件复用 DataTableModel/VirtualList 的按行 ID 选择、字符串排序、键盘/wheel、列宽和可见行布局，headless 使用例及单测源码。

    - [ ] 功能源码：声明式 TabView 组件真实布局/Scene、稳定 ID、鼠标/键盘/typed actions 和所有权，headless notebook 示例及单元测试源码。

    - [ ] 功能源码：新增实际 GPUI Slider 示例、已有 AccessibilityRole/typed value action 与原生 CMake/模块包入口。

    - [ ] 功能源码：新增 gpui-declarative 实际应用源码及自有调试视图模型和示例，使用自有 Window/Renderer。

设计参考　[GPUI 官方站](https://gpui.rs/)（声明式 view/element、链式布局样式、直接平台服务、统一动作与可访问性）。CX 采用自身 C++/Cpp2 库与平台后端实现；后续渲染效率工作在功能路线完成后推进。


## 24　CXFMT：默认自有格式化工具
- [x] 24B：standalone format_markdown supported fence error 保留原文/no edits，其他诊断 document offsets、unsupported warning 非致命，实际 host + SDK C++29 TU（24B草稿）。
- [x] 24B：CxFmt diagnostic position_at 识别 LF/CRLF/lone CR，CRLF 内部无 phantom column，Unicode scalar 行列，实际 host mixed end/terminal/multibyte 与 SDK C++29 TU（24B草稿）。
- [x] 24B：ByteRange/UTF16 物理行扩张识别 CR/LF/CRLF、CRLF interior 与边界 clamp；真实 GNU C++23 formatter runtime 正负测试及 SDK C++29 两 TU 通过（24B 草稿），相邻行未受影响。
- [x] 24A/24B/04B：真实 v10 public cx fmt native TOML width0/20、idempotent check 与混合 CR/CRLF/LF byte range 2/2，未选邻行字节保留；24B草稿、workflow metadata本地通过，无 external formatter/远程 CI。
- [x] 24B：map_offset checked distance/replacement arithmetic 不可表示才 overflow_error，正常 bias/边界保留；真实 GNU C++23 direct fixture 与 SDK C++29 TU通过，24B草稿，不分配巨型 source。
- [x] 24B：preprocessor indent postprocess 不在半开 range end插入邻指令空白（EOF例外），selected define与full format/idempotence保留；actual host cxfmt library runtime及 SDK TU通过，24B草稿。
- [x] 24A：EditorConfig recursive directory globstar 零或多层完整目录，拒 partial file prefix，实际临时路径正反例及 SDK C++29 parser TU（24A草稿）。
- [x] 24A：原生 TOML column-limit=0/camelCase alias 关闭列宽限制，保持 20–1000 正数范围并拒绝非法类型/重复 alias；对应 CMake unit、源码和 24A 草稿齐备，真实 GNU C++23 parse_config runtime 及 SDK C++29 TU 通过。
- [x] 24A：EditorConfig max_line_length=off→0 公共格式化宽度关闭保留结构换行，nonzero wrap/非法端点和幂等实际 host + 2 SDK C++29 TU（24A草稿）；非 TOML/旧 CLI。
- [x] 24A：EditorConfig direct API 与 workspace basename 匹配统一，保留 leading slash/relative slash/parent overlay，实际路径对照和 SDK C++29 两 TU 编译（24A草稿）。
- [x] 24A：EditorConfig section glob 保留内部字符类 [ch]，实际临时 workspace c/h、negated/unmatched/malformed 路径测试及 SDK C++29 parser TU 通过（24A草稿）；非 standalone 全 parser。
- [x] 24B：Markdown fence close trailing space/tab 与 unclosed outer 语义、CRLF/行不变，实际 host & SDK C++29 TU（24B草稿）。
- [x] 24A：include sorter 只排序真实 lexer directive，排除 raw/comment/cxfmt-off/continued macro，实际 host、SDK C++29 TU 回归通过（24A草稿）。
- [x] 24A：模块 header-unit import 保留内部 header 路径空格原字节，普通/quoted 与幂等正例实际 host，两个真实 SDK C++29 TU 编译（24A草稿）。
- [x] 24A：include sort 无末尾换行/混合 LF CRLF 保持独立 directives，幂等/partial range，实际 host 与 SDK C++29 TU（24A草稿）。
- [x] 24B：UTF16 offset mapping 不把无效 UTF8 lead>F4 误作 supplementary，保留替换单位/合法 surrogate clamp，实际 host 与 SDK C++29 TU compile exit0（24B草稿）；非 malformed C++ 格式全保证。
- [x] 24B：实际恢复 host CXFMT Markdown 选定 JSON fence 范围、UTF8/CRLF、预览无写入、写入完全相同、局部幂等及全文件仍报告其他 fence（tests/cxfmt_markdown_range_idempotence_cli.py、24B草稿）；不是最新 v5 联合构建。
- [x] 24B：JSON formatter 保留首部 UTF-8 BOM，不添加 BOM，非法位置/BOM-only 原子拒绝；真实 host 回归及 SDK C++29 TU 通过，24B草稿，非新 linked CLI。
- [x] 24B：edit offset 映射无论 query 位置完整校验全序列，合法 adjacent 和 bias、后续 overlap/reversed 拒绝，独立 host 测试通过（`tests/cxfmt_range_edits.cpp`、24B 草稿）。
- [x] 24A：Cpp2 参数模式 planner 保留真实单行范围，尾换行保留，跨行 LF/CRLF 和畸形 delimiter 拒绝且不产生 edits；实际独立 host C++20 编译/测试通过（`tests/cxfmt_cpp2_parameter_modes.cpp`，`docs/drafts/24A.md`）。

- [x] 24B UTF-16 原始 range 逆序在 clamp 前拒绝，实际 `tests/cxfmt_range_edits.cpp` 99/100 边界无编辑/正例及旧 suite，真实 C++20 链接运行 pass，[24A](docs/drafts/24A.md)/[24B](docs/drafts/24B.md) 草稿完成；其他 editor/runtime scope 不外推。

- [x] 真实新 CX 的 variadic positional 文件列表修复及 CXFMT CLI 18 项全部通过（多文件、交错 --edits、range、原文件保留、失败事务、Cpp2/header/module）；独立 EditorConfig CLI 实际通过。


- [x] 真实新 CX cx-native-cxfmt-tests 5 例 registry 测试通过：C++、Cpp2 的实际支持声明格式、原始坐标与 malformed string 保护。Cpp2 夹具保留精确输出、edit replay 与幂等性，未把不支持的 opaque statement 修改当作验收。

默认目标　fmt 使用自有 CXFMT；源码格式化和现有自有 TOML 格式化进入统一工具接口。

- [ ] **24.1** 建立 CXFMT 可执行组件、库接口及 cx fmt 默认入口，提供配置、check/差异输出、显式写回和错误协议。

    - [ ] 功能源码：独立 CXFMT 新增 native workspace app 包和实际源闭包，能力报告包括 Cap’n Proto、EditorConfig 与显式 include-order。

    - [ ] 功能源码：独立 cxfmt 库/CLI 与 cx fmt 默认入口已接通，支持配置、check/diff/edits、明确写回及结构化错误，已有 clang-format 兼容入口。
- [ ] **24.2** 基于自有词法/语法事实处理 C/C++、头文件和模块，覆盖当前 C++23/26/29 及 CXC 扩展的声明能力；保留注释、宏/预处理、字面量和源位置。

    - [ ] 功能源码：CXFMT 的正常格式化入口支持 C/C++ 的 #embed 和 %: 预处理指令缩进。单元测试覆盖 BOM、CRLF、单 CR、范围编辑、分段资源参数和注释保留。

    - [ ] 功能源码：CXFMT C/C++ 模板实参、嵌套尖括号、模板调用和直接列表初始化格式；保留关系/移位运算、递增与条件表达式以及顶层宏续行。

    - [ ] 功能源码：CXFMT 正式 C/C++ 格式化流程调用 requires 表达式分组及预处理条件/安全宏续行布局，合并原始 UTF-8 坐标编辑、保护格式化禁区与 range，新增实际入口和单元源码。

    - [ ] 功能源码：Cap’n Proto 格式化主路径支持注解、嵌套列表及带符号指数的字面量，保留 token 与原始字节坐标。

    - [ ] 功能源码：普通 CXFMT C/C++ 布局追加 initializer 列表与 module/import source-owned gaps，保留实际 token 和注释。

    - [ ] 功能源码：C/C++/模块词法与保守布局实现，保留注释、宏、普通/raw 字面量和原字节跨度；完整语义前端继续推进。
- [ ] **24.3** 接入 CXC 内建 Cpp2 的实际语法与源文件格式化，分别声明支持范围。

    - [ ] 功能源码：自有 Cpp2 格式化识别模块 import、参数传递方式、pre/post 契约及原生 Cpp2 源文件范围。

    - [ ] 功能源码：正常 CXFMT CPP2 layout 增加受支持 pre/post contract 与 binder gap 格式化，保留 condition token、注释、宏及不支持的源形状。

    - [ ] 功能源码：CXFMT 实际 CPP2 布局处理显式参数模式 in/inout/out/move/copy/forward 与混合普通参数、顶层 module/import 及分区，保留注释和受保护行，登记新增单测源码。

    - [ ] 功能源码：CXFMT 普通 Cpp2 声明格式化新增内建 Cppfront 实际 pre/post 函数契约语法，支持简单具名 group/flags、嵌套条件与消息表达式保留、真实完整原始编辑及源单元；未覆盖复杂多行函数头。

    - [ ] 功能源码：Cpp2 原生单独布局入口处理支持的声明/块，保留保护行、macro 和未支持语法，正式语言路径与源码测试。

    - [ ] 功能源码：CXFMT Cpp2-specific 字符间布局接实际声明、参数/函数语法的受限 token roles，并编写 Cpp2 专属格式化单元源码。

    - [ ] 功能源码：Cpp2 词法与布局接口实体接入 CXFMT 默认项目文件选择，完整 Cpp2 parser 格式化继续推进。
- [ ] **24.4** 纳入现有 TOML 格式化与后续 .capnp IDL 格式化，语言前端和公共格式策略分层。

    - [ ] 功能源码：UTF-16 请求的 CXFMT 精确范围编辑经现有主格式化器生成，并接入 CXLSP rangeFormatting（含单元测试源码）。

    - [ ] 功能源码：CXFMT Markdown fences 已接 public Language、普通/独立 fmt 和 LSP，复用支持语言前端，保留周围 Markdown 内容，登记整合单测源码。

    - [ ] 功能源码：CXFMT 新增 JSON 语言前端，进入独立 CLI、普通 fmt、未保存文档 LSP 格式入口，保留数字/字面量词法、键序与错误状态，附单测源码。

    - [ ] 功能源码：现有 TOML 格式化由自有 CXFMT 统一承接；capnp IDL 词法与保留注释的 gap 布局前端已接新语言接口。
- [ ] **24.5** 提供缩进/换行/宽度/include 策略、UTF-8/CRLF、局部范围和编辑位置映射，支持工作区及生成文件选择。

    - [x] 功能源码：CXFMT 范围编辑保留格式化器按完整行扩展的有效范围及有序原始编辑，普通模块 12/12。

    - [ ] 功能源码：CXFMT 新增可配置 preserve/attach/allman 块括号布局，真实 C/C++ 与 Cpp2 block 格式化、宏保护及配置单元源码。

    - [ ] 功能源码：CXFMT normal format 与独立 CLI 消费逐目录 EditorConfig、include-order 显式排序和区间映射，配备文件级配置测试源码。

    - [ ] 功能源码：自有 CXFMT 配置已允许显式 include-order=sort，使用普通局部选区的 include group 计划与原源码替换编辑；默认文本顺序保持原行为。

    - [ ] 功能源码：UTF-8 字节 edit range、offset map、CRLF/配置/缩进与空白策略、generated 文件选择已进入库和 CLI。
- [ ] **24.6** 接入 CXLSP formatting/range formatting、lint 修复后格式化、CLI/JSON 和 CI。

    - [ ] 功能源码：cx fix --format 以原生 CXLINT 实际 edits 的 resulting text 调用 CXFMT；预览和显式应用使用合成后完整文本，并编写单元测试源码。

    - [ ] 功能源码：CXLSP formatting/rangeFormatting 复用 CXFMT 实际 byte edits 转 UTF-16；cx fmt CLI 及 CI 默认命令已切换。
- [ ] **24.7** 编写固定小型语法、宏/注释、字面量、幂等、范围、换行及错误路径的单元测试源码；默认安装和离线调用由自有组件承担。

    - [ ] 单元测试源码：CXFMT 库 cases、14 个 CLI 方法及固定 C++/Cpp2/TOML/macro/raw/CRLF 等 fixtures 已写入；未运行。


## 25　CXC CPU/GPU 异构编译器
- [x] 25A：未加 flag 的整数 Unary Neg shared fact 按真实 LowIR 模数位宽处理，8/16/32/64、canonical signed、高位、未知/非法/flag/float 反例；实际原生 CLI 源/ELF 执行和 expanded CPU unit 全过（CXC `native_cpu_unary_neg_facts_cli.py`、`gpu_lowir_constprop_unit.cpp`、25A 草稿），非 GPU 或整个优化器证明。
- [x] 25A：真实 CXC CPU shared IR 的命名整数直接字面量调用事实（u64 high-bit、ULONG_MAX、signed direct bits）、排除指针/浮点/未知 unary temp，以及实际 ELF host-linked 执行/无效或不可用 GPU 诊断通过（CXC `native_cpu_shared_ir_cli.py`、25A 草稿）；unary temp 事实和真实 GPU 未覆盖。
- [x] 25B：CXC 真实 CPU dispatch classify/CSR solver 实测，非法 Device 枚举拒绝，明确不可用 GPU 保持请求错误/空结果不降级，CPU/auto 实际通过（CXC `gpu_stage_dispatch_cpu_unit.cpp`、25B 草稿），GPU 运行/代码生成未声明。

- [x] 实际 T4 sm_75 Colab device-unit：首次真实设备运行失败（flow 轮数、空图边界），Astra 修正同步 sweep（含最后不变轮）与空图先返回、保留非空零预算拒绝；CPU 控制测试通过，同一恢复源码精确修复候选真实 CUDA 重新编译链接执行 PASS。CXC 已合入经实测的修复，GPU 运行时已立即释放。其他 GPU 功能独立验收。


目标　让 GPU 执行 CXC 编译器自身的计算，继续生成 x86-64、AArch64 等目标 CPU 的机器码。编译执行设备、目标 ISA、ABI 与用户程序的 CUDA 编译能力分别建模。先交付有实际 GPU 执行路径的功能，再扩大语言、后端和平台覆盖。

- [ ] **25.1** 建立 CXC 编译执行设备 cpu/gpu/auto 的配置、能力描述、阶段选择与明确的 CPU 回退策略；GPU 运行时作为按需编译器组件，目标三元组、宿主及编译设备独立。

    - [ ] 功能源码：CXC --compile-device=cpu|gpu|auto 进入原生前端、实际计划描述与能力，独立 cxc-gpu-stage 及可选 CUDA native 目标已接 Makefile；显式 GPU 不支持时报错，auto 允许 CPU 回退。
- [ ] **25.2** 设计 GPU 可消费的有类型中间表示：使用 SoA、稳定节点/符号/类型编号、索引范围和扁平 token/AST/CFG/IR 缓冲区。定义所有权、阶段输入输出、源映射、诊断和复制边界，保持 CPU 与 GPU 使用同一语义模型。

    - [ ] 功能源码：LowIR 真实 FunctionBody 的 CFG CSR、use-def、类型/槽列、literal fold plan 和语义 graph 作用域列已写入 GPU stage 源码，保留稳定函数内编号与不支持语义。

    - [ ] 功能源码：flat owning SoA IR 节点/符号/类型/父子/源位置与 CSR 数据流输入已定义，提供实际源级子集及测试源码。
- [ ] **25.3** 实现 GPU 词法阶段的实际内核及 CPU 调度，包括分块字符分类、token 边界、跨块状态、注释、字面量、UTF-8 和预处理边界；复杂宏展开先走明确的 CPU 前端路径。

    - [ ] 功能源码：普通 CUDA CXC 的编辑器报告公开实际词法辅助阶段的设备与源文件次数。RTX 4050 上对包含本地头文件的 C++23 源程序运行正常前端，覆盖带空格的路径、混合换行、UTF-8、注释和字面量。

    - [ ] 功能源码：RTX 4050 实际运行 CUDA 原始字符串候选和范围阶段，命令报告 device=gpu。

    - [x] 功能源码：raw literal 显式候选真正使用每候选 CUDA kernel、设备缓冲和 GPU/自动回退路径；CPU 识别编码前缀、注释、嵌套 raw 内容、数字分隔符及预处理边界。原生设备模块实际 20/20，CUDA 实机仍待具备设备。

    - [ ] 功能源码：GPU/CPU 普通 ASCII 字符与字符串字面量边界计算，正常 PPLexer 消费安全完整区间；编码前缀、用户后缀及相邻字面量保持原始语义，复杂 raw/escape/trigraph 走原有翻译读取。

    - [ ] 功能源码：CXC 物理数字运行段 CPU/CUDA 实现、NativeLexicalHints 接入普通预处理数字扫描，包含跨块及非 ASCII 字节用例。

    - [x] 功能源码：水平空白物理字节运行区 CPU 模块编译并通过单测，覆盖分块、CRLF、UTF-8 和嵌入 NUL。

    - [ ] 功能源码：水平空白 GPU/CPU 分类进入 CXC 预处理实际快路径，保留正常物理源字符处理。

    - [ ] 功能源码：真实预处理器 normal native lexical hints 使用 CPU/CUDA physical LF/CRLF splice 字节列及粗 lexical run 边界，跨 splice identifier 保留原阶段语义处理。

    - [ ] 功能源码：公开 GPU 阶段提供 raw literal 区间、comment physical boundary、UTF-16 物理行坐标，普通 PPLexer 消费安全注释/标识符 hints。

    - [ ] 功能源码：普通 PPLexer 的 GPU/auto 源缓冲区新增候选 ASCII identifier run 与安全物理注释边界消费；复杂 splice/trigraph、Unicode、raw string 和源诊断保留原生读器，宏粘贴不新增设备路径。真实词法单元源码。

    - [ ] 功能源码：真实 CUDA 跨块词法状态采用每块有限状态 transition kernel、前缀 carry 与第二次颜色 kernel；处理普通注释/字串/字符/续行，raw string/预处理显式 unsupported，普通 stage 及 CPU/CUDA 单测源码。

    - [ ] 功能源码：GPU UTF-8 字节分类/列、逻辑行、标识符 run、预处理数值候选与标点候选新增真实 CUDA 核与 CPU 路径，cxc-gpu-stage 各自公开入口及单测源码。

    - [ ] 功能源码：原生 SourceLexOptions→SourceStack→PPLexer 已实际消费 CUDA/CPU 的字符分类数组；标识符/数字/空白使用该分类，CPU 默认无分配，token paste 保留原生 CPU 路径。
- [ ] **25.4** 推进 GPU 批量语法结构、符号索引、名称查找与类型/约束计算，纳入模板、概念和 constexpr 的实际可并行子集；保留复杂递归模板实例化与有序预处理的 CPU 路径。

    - [ ] 功能源码：普通 CXC CUDA 可通过 C++ 源文件启动实际 GPU 作用域索引和类型结构比较；真实语义查询与明确设备报告已通过。

    - [ ] 功能源码：真实 CXC editor semantic type table 的 report-local computed/declared/expected 类型结构对送入 CPU/CUDA shape-equality 批处理，保留指针/引用/受支持函数类型与 unknown 边界，typeShapeQueries 公开实际 device 和来源。

    - [ ] 功能源码：添加真实 native editor-facts CPU scope 与 auto 回退、nodiscard/function parameter context 的 CLI 单元测试源码。

    - [ ] 功能源码：CXC 正常 --emit-editor-facts 接入实际 semantic graph 的受支持 lexical scope 批量查名；明确 --compile-device=cpu/gpu/auto、GPU 编译组件直接使用已有 CUDA kernel，结果级 scopeState/unsupported flags 与真实 source point，仅观察无复杂 C++ lookup 语义替换。

    - [ ] 功能源码：qualification conversion 的实际 CUDA 批查询接普通 qualified-types CLI，保留 CPU 路径及显式 GPU 不可用结果；补真实 sema scope/type adapter 源码与单元。



    - [ ] 功能源码：新增 flattened qualified type 相等/资格转换计算（方向、多层指针 const 规则、引用类型及 unsupported），正常 qualified-types CPU 阶段与单测源码。

    - [ ] 功能源码：新增有限词法作用域的批量名称查询（含遮挡、歧义、unsupported、CUDA 核），正式 GPU stage 命令。

    - [ ] 功能源码：独立 CPU/CUDA 批量 bracket matching、lowered integer type equality/conversion/representability 阶段已接实际 cxc-gpu-stage 命令。

    - [ ] 功能源码：批量名字查找、整数常量折叠、词法运行段已定义独立 CPU/CUDA 阶段和测试源码。
- [ ] **25.5** 优先实现 Strict 的 GPU 数据流分析：以 CFG、借用/所有权、生命周期、容器失效、初始化和值域事实建立确定的状态传播与汇合，复用 CXC 的规则身份和用户源位置。无法表达或收敛的构造明确转交 CPU 处理，Strict 的拒绝语义保持一致。

    - [ ] 功能源码：RTX 4050 实际运行 Strict 事实传播，覆盖两个编号分区、失效事实传播与解除，以及对应源码偏移诊断；CLI 明确报告 GPU 执行。

    - [ ] 功能源码：CXAnalyzer atomic-candidates 查询直接消费 CXC LowIR 的混合原子访问与 release/acquire 关联事实，保留来源和保守分析语义。

    - [x] 功能源码：LowIR Phi 输入常量、整数转换值域与调用覆盖增强，正常 LowIR 模块 11 项测试全部通过。

    - [ ] 功能源码：将整数零扩展、符号扩展、保守截断范围计算接入正常 LowIR 传播；Phi 输入常量在原始边与操作数语义下记录，附单元测试源码。

    - [x] 功能源码：LowIR 源 CFG、初始化与无局部存储场景、栈地址、分支范围、Phi、复制寿命、跨过程常量/返回别名/异常汇总 8 项测试通过。

    - [ ] 功能源码：LowIR 实际 Phi 边值域、分支下标范围、栈地址存储及 copy 生命周期观察接入 CPU 事实与原生 JSON。

    - [ ] 功能源码：LowIR 真实 header/latch/exit/SSA induction/Compare 及实际常量提取用于仿射循环继续边界分析，处理 signed/unsigned、正负 stride 与无 wrap 终止条件，报告 continuingHeaderVisits 和终值，补单元源码。

    - [ ] 功能源码：实际 LowIR branch/compare 记录到 unsigned edge range，位掩码已知零/一数据流分析、相邻直接局部内存区段 overlap/disjoint advisory facts 及 JSON 报告。

    - [ ] 功能源码：CXC actual signed interval CPU/CUDA 共享转移新增 Mul 的有界区间计算，进入正常 LowIR signedRanges，保留溢出未知，并登记源单元。

    - [ ] 功能源码：原生 CXC CPU/GPU LowIR facts JSON 输出每函数 nativeStrictLifetime 和 nativeExceptionFlow，保留真实 allocation/restore/instruction、源位置、advisory/unsupported 覆盖及声明 handler 可达信息。

    - [ ] 功能源码：实际 LowIR 活跃 alias 观察将指令 live pointer 与真实 slot write/call effects 扁平化，交给 CPU/CUDA candidate pair 匹配，保留原 instruction/slot/source、明确预算和设备失败；单元源码登记。

    - [ ] 功能源码：实际 LowIR signed range 求解每轮的受支持整数 Add/Sub/Select 转移调用真实 CPU/CUDA 批处理，边界下标观察调用批量 signed byte range 分类；正常 compile facts 报告设备批次数、失败、范围与回退，加入两组内核单元源码。

    - [ ] 功能源码：真实 LowIR 有符号区间常量/Select/Phi/加减/符号扩展传播，越界 wrap 等保守 unknown；直接局部 slot 的 Index 记录已知字节区间及 one-past/可能或明确超范围形成事实，含正常 report 和 builder 单测源码。

    - [ ] 功能源码：新增 sparse strict-flow 公共入口按任意原始 fact identity 分区调用既有 CPU/CUDA 固定点求解，输出逐节点 in/out、源偏移与诊断。

    - [ ] 功能源码：直接标量 slot 的初始化与 reaching definitions 采用分区图，超过 64 个事实时仍由普通 LowIR CPU/CUDA 求解并汇总原始 ID；原生报告增加 CFG-aware stack lifetime、可行分支、内存初始化区间和 live-alias advisory 事实。单元源码按实际图登记。

    - [ ] 功能源码：普通原生 CXC 语法分析及编译从优化前的真实 LowIR 生成初始化、指针、CFG 和数据流事实，保留 CXLINT 可消费的源位置与 advisory 语义；新增 CLI 测试源码。

    - [ ] 功能源码：真实 LowIR pointer-origin 局部 alias pairs、atomics/fence order、EH markers 与原始 Inst/Block/source facts、正式 JSON 及单测源码。

    - [ ] 功能源码：LowIR 局部/未知内存 read/write、atomic、call effects/unwind 汇总及正式 facts 输出。

    - [ ] 功能源码：LowIR pointer alignment、StackSave/StackAlloc/StackRestore 后直接访问观察、常量分支目标事实接入 lowir-facts 及单测源码。

    - [ ] 功能源码：原生 LowIR 指针 nullness、局部访问范围、返回局部 slot、调用边界 effects/unwind、异常位置事实进入 lowir-facts JSON；保守 CPU 路径及单测源码。

    - [ ] 功能源码：直接标量槽的 reaching definitions 在真实 Strict 初始化图上传播写入来源与未初始化路径，保留指令/slot ID 及 CPU facts；新增语义单测源码。

    - [ ] 功能源码：GPU LowIR pointerOrigins advisory 实际提取原 Slot/Global/null may-origin 与 Unknown，输出原 TempId 和源点，并连通 CXLINT advisory 空地址诊断。

    - [ ] 功能源码：LowIR pointerOrigins advisory 阶段提取实际 Slot/Global/nullable 的 may-origin，复用 CPU/CUDA flow、携带 Unknown 和原 TempId，接 GPU stage 报告及单元测试源码。

    - [ ] 功能源码：LowIR 实际局部 slot 的 entry seed、load/use、store/kill、alias unsupported 受限事实可调用 StrictNode 的 CPU/GPU 求解，输出 advisory 初始化诊断 source/inst/slot，不替代 Strict 前端。

    - [ ] 功能源码：实际 CUDA CSR 入边状态传播 kernel、确定性 ping-pong 固定点和 CPU 同语义实现已写入，另有 Strict may-invalid 事实传递适配源码，完整 CXC 前端事实提取继续推进。
- [ ] **25.6** 推进 GPU IR 计算与变换：批量基本块、使用/定义链、支配与可达事实、独立函数级变换，以及适合并行的模式匹配与指令选择；先落实语义和确定的阶段边界。

    - [ ] 功能源码：实际 LowIR arithmetic fault 观察使用已收敛 constant propagation 与显式 typed literal；编译报告产生稳定算术证据记录，由 Analyzer 消费。

    - [ ] 功能源码：LowIR directCallConstants、directReturnAliases、unwindCalls 由真实调用图和函数事实计算并输出。

    - [ ] 功能源码：真实 known-branch native rewrite 支持受限 Phi 前驱删除，源单元；LowIR 正常报告新增 direct-local-within-block store overwrite 观察及 unsupported 位点。

    - [ ] 功能源码：实际 GPU 优化路径引入基于 LowIR use-def 的 dead-value 移除及 constprop→可行 CFG→无 phi Branch Jump 重写，更新真实优化统计并补源 fixtures。

    - [ ] 功能源码：普通 native CXC 优化入口在 GPU/auto 设备请求时使用真实独立 LowIR literal-fold rewrite，保持原指令 ID 与源位置、不支持的语义交给现有后端，报告 GPU/CPU、改写、跳过与回退计数；源码级单元测试。

    - [ ] 功能源码：LowIR 原生 unsigned bit interval、CopyObject/ZeroInit 真实区域与对象来源、无用户的纯指令结果加入正式数据流报告和 source tests。

    - [ ] 功能源码：LowIR 正式报告增加程序直接调用图/SCC 与循环纯不变量事实，保持读取分析、拥有 IDs 及未知目标。

    - [ ] 功能源码：原生 natural-loop header/latch 上简单 Phi + literal add/sub induction pattern 事实，实际 LowIR IDs、stride 与源码测试。

    - [ ] 功能源码：按实际 LowIR Temp 依赖与副作用 barrier 输出基本块可调度批次、保留 InstID，正式 stage 及单测源码。

    - [ ] 功能源码：Phi 并行拷贝顺序、循环临时值保存进入正式 LowIR facts 与单测源码。

    - [ ] 功能源码：LowIR CFG 的后支配集合、虚拟出口、立即后支配和控制依赖边已接正式 facts 分析与 JSON 输出，对无法退出区域保留状态；配套单测源码。

    - [ ] 功能源码：LowIR facts 正常命令新增自然循环森林（header/latch/member/exit/嵌套、不可约循环区域）和 CFG PHI 边转移规划，真实原始 Block/Temp identity、CPU 元数据阶段及单元源码。

    - [ ] 功能源码：新增 LowIR SSA 整数常量传播，从真实 Const/Copy、Binary、Phi 使用/定义出发，以 CPU/GPU batch folding 和有界轮次生成原 TempId facts、未知/错误状态。

    - [ ] 功能源码：LowIR 活跃值 per-block live-in/live-out 通过真实 backwards flow CPU/CUDA，Phi 边独立计算，按原始 TempId/BlockId 输出及实际设备状态，单元源码已接。

    - [ ] 功能源码：cxc-gpu-stage lowir-facts 已走真正 LowIR reader，对每定义函数导出 CFG reachability、use-def、literal fold/type columns、支配及局部初始化阶段；记录 device、未支持原因和回退，单元与 CLI 测试源码已登记。

    - [ ] 功能源码：独立 CPU/CUDA CFG reachability 与 SSA use-def 阶段接 actual cxc-gpu-stage，并编写 CPU/GPU 单元及 CLI 源码。

    - [ ] 功能源码：严格事实的 CSR 传播及整数常量折叠阶段已接代码，cxc-gpu-stage flow 能消费显式数据流图。
- [ ] **25.7** 让 GPU 执行目标为 x86-64 的函数/基本块机器码生成子集，逐步覆盖指令选择、寄存器分配、分支、重定位、调用约定和异常/调试信息；再扩展 AArch64 等目标。

    - [ ] 功能源码：CXC 的 AMD64 COFF 链接已处理 ADDR32NB 及普通 C++ 函数的 .pdata 和 .xdata。生成的 PE 异常目录按真实函数地址排序，CPU 和 RTX 4050 解析路径均由 Windows x64 的 RtlLookupFunctionEntry 找到两个函数的展开信息，程序实际返回 73。

    - [ ] 功能源码：CXC 解析真实 C++ 为 LowIR 后，RTX 4050 生成 x86-64 整数叶函数及标量存储机器码；Linux 链接并执行两个消费者通过。

    - [ ] 功能源码：普通 C++29 经已构建 CXC 生成的 x86-64 ELF 对象由本机 Linux x64 GNU 实际链接并运行独立消费者。

    - [x] 功能源码：实际普通 C++ CXC 原生前端降低 signed nowrap 整数块，经正常 cxc-gpu-stage CPU 路径生成 Win64 AMD64 COFF，Windows GNU C++ 消费者实际链接并运行；LowIR 模块 22/22。

    - [x] 功能源码：完整原生 CXC 普通 C++29 编译入口在 CPU 路径实际产出 Linux x86-64 与 AArch64 ELF 目标对象，CLI 单元测试通过，为设备代码生成接入提供目标产物路径。

    - [ ] 功能源码：原生 ELF x86-64 SysV 和 AArch64 单基本块直接调用及转发的指令选择、调用约定、符号及实际 CLI 产物；支持显式 no-unwind 的受限整数/指针参数与返回值。

    - [ ] 功能源码：正常 cxc-gpu-stage elf-lowir CLI 已真正从两个目标 LowIR 文本输出 x86-64 与 AArch64 ELF 文件，显式设备及函数符号选择可用。

    - [x] 功能源码：LowIR 直接输出真实 Linux x86-64/SysV、AArch64/AAPCS64 ELF 叶函数对象，包含整数连续基本块、比较选择；CXC ELF 读取器消费，两个 ISA 的真实产物与代码生成测试通过，LowIR 模块 19/19。

    - [x] 功能源码：实际 LowIR 三条整数指令（add、mul、xor）转 Win64 COFF，普通 C++ 消费者与生成物链接执行，LowIR 定向模块 17/17。

    - [x] 功能源码：Win64 register-only 多指令整数叶函数使用 RCX/RDX/R8/R9 参数与 volatile 寄存器池；生成 COFF 由普通 C++ 程序实际链接运行，device 模块 15/15。

    - [x] 功能源码：真实 LowIR 比较/选择叶函数生成 Win64 COFF，普通 C++ 消费者与编译器生成的两个目标链接运行；CPU/显式设备/auto 文件入口和 CXC stage 主翻译单元，LowIR 定向模块 17/17。

    - [ ] 功能源码：CXC typed Win64 整数条件选择进入 AMD64 COFF 可重定位对象写出，CPU/CUDA 共用设备编码，普通 GNU Windows C++ 调用者实链接并运行通过。

    - [x] 功能源码：实际 LowIR 比较/选择三、四整数参数模式进入 x86-64 SysV 原生 leaf 对象生成，CPU/CUDA 共用编码器含 Win64 ABI 子集，调试源位置随原生对象，源单测通过。

    - [x] 功能源码：AArch64 32/64 位移位及整数余数批次的 CPU 单测均通过。

    - [ ] 功能源码：实际 AArch64 四寄存器 LowIR compare(a,b)?c:d 叶函数 CPU/CUDA 编码及正常 compiler source-location mapping，复用既有 LeafKind 路径。

    - [ ] 功能源码：AArch64 AAPCS64 实际三寄存器条件选择叶函数的 CMP/CSEL/RET 机器码、CPU/CUDA stage 与 LowIR 原生函数入口，绑定 compare/select/return 源指令位置。

    - [ ] 功能源码：x86-64 SysV integer-block 增加 IMUL；AAPCS64 32/64 位三地址整数 Add/Sub/And/Or/Xor/Mul 多指令块实际复用 normal LeafDescriptor、共享 CPU/CUDA encoder，保持原始指令 offset 与返回位置，新增源单元。

    - [ ] 功能源码：原生 CXC x86-64 SysV 多指令 straight-line register-only block 真实 CPU/CUDA 编码，支持 32/64 位最多 32 个 Add/Sub/And/Or/Xor SSA 运算、参数/调用约定、局部寄存器分配、dead value 不生成及源指令偏移；native leaf object 正常消费，实际对象/编码单测源码。

    - [ ] 功能源码：实际 LowIR liveness 与直线 integer instruction effects 输入 x86-64 ABI scratch 寄存器计划，按原始 TempId 输出方案及 CPU 后端边界；源级单元。

    - [ ] 功能源码：普通原生 LowIR 叶函数识别新增复合整数两操作、标量显式指针参数单次 load/store 三类真实指令序列，x86-64/AArch64 CPU 和 CUDA 机器码输出进入既有对象生成器与源位置；目标 ABI 单元源码。

    - [ ] 功能源码：目标编码阶段进一步新增 compare-select 三参数整数选择和一致的 second-on-unordered 浮点 min/max CPU/GPU leaf 子集（含单元源码）。

    - [ ] 功能源码：异构 leaf-encode 正常入口新增整数 multiply-add、wrapping abs、浮点 copysign 与指针偏移，CPU/CUDA 可选本机目标编码及单元源码。

    - [ ] 功能源码：原生 LowIR leaf 正常支持 ByteSwap 与 AArch64 FMA；显式 CPU/CUDA leaf-encode 接 FMA3/FMADD、rotate immediate、float abs、full-width compare、bswap，含机器码输出和源测试。

    - [ ] 功能源码：基于真实 LowIR 指令顺序、use-def、PHI 边及 liveness 的寄存器活跃区间，保留原始 temp ID、寄存器类型、跨块与参数状态，接正式 facts JSON 和真实 LowIR 单测源码。

    - [ ] 功能源码：GPU/CPU 共用机器码编码器增加 F32/F64 到有符号 I32/I64 截断转换、标量 sqrt、32/64 位 clz/ctz 编码；正常原生 LowIR leaf 选取及 CUDA batch 入口接入，独立立即移位编码及目标字节单测源码。

    - [ ] 功能源码：LowIR 普通目标叶函数加入浮点比较、负号、F32/F64 和有符号整数浮点转换、整数除法/余数、立即数比较，以及 compare/select 形式的 min/max，CPU/CUDA 编码、ABI 和对象源位置。

    - [ ] 功能源码：正常 LowIR 原生叶函数设备路径加入直接参数返回、标量 F32/F64 算术、整数与立即数二元运算、条件值选择，连接 CPU/CUDA 批量编码及目标 ABI。

    - [ ] 功能源码：两个直接整数参数的 Shl/Shr/UShr 变量移位进入实际 LowIR GPU/CPU 叶函数，支持 i32/i64 及 x86-64 CL/AArch64 register shifts 目标编码与单元测试源码。

    - [ ] 功能源码：CPU/CUDA 双路径 i32/i64 乘法叶函数实际 LowIR Mul 分类和 x86-64/AArch64 指令编码，复用正常 native object 派发及单元测试源码。

    - [ ] 功能源码：单参数 LowIR SExt/ZExt/Trunc 的 i32/i64 转换纳入正常 CPU/CUDA 原生 x86-64/AArch64 叶函数编码、设备派发和单元测试源码。

    - [ ] 功能源码：GPU 与 CPU 同时接入三基本块条件叶函数、双返回分支的 x86/AArch64 原生输出及相应单元测试源码。

    - [ ] 功能源码：真实三基本块 conditional leaf 支持入口整型参数 branch、两个直接/物化常量 return，正常 x86-64/AArch64 CPU/CUDA 目标码及实际源偏移、双 return 统计和对象单测源码。

    - [ ] 功能源码：正常 CXC native scalar leaf 新增 64 位 neg/bit_not/立即数移位，真实 CPU/CUDA x86-64 与 AArch64 指令、LowIR/对象输出和对应单元源码。

    - [ ] 功能源码：新增 64 位整型双参数比较的 x86-64 REX.W 与 AArch64 64 位 CMP CPU/CUDA 真正编码，LowIR classification 和 native object 接线测试源码。

    - [ ] 功能源码：新增 64 位整型双参数 leaf add/sub/and/or/xor 的 x86-64/AArch64 真正 CPU/CUDA 公共编码及 normal native object 入口，单测源码。

    - [ ] 功能源码：正常 native scalar leaf 增 i64 常量返回的真实 CPU/CUDA x86-64 mov rax 和 AArch64 movz/movk 编码，明确 GPU 选择/回退并登记两架构单测源码。

    - [ ] 功能源码：实际原生 leaf codegen 增加 x86-64/AArch64 两参 32-bit 比较、i64 truth 结果及 CPU/CUDA shared encoder，注册 native object 路径和功能单元源码。

    - [ ] 功能源码：普通 CXC AArch64 object backend 可选 leaf stage 使用实际 CPU/CUDA encoder 的 AAPCS64 支持范围，写入真实对象文本/符号并由原 frameless CFI 逻辑生成 unwind；源单测与正常 driver 设备参数已接。

    - [ ] 功能源码：CXC 原生 x64 leaf adapter 新增 unary neg/bit_not 和受支持的立即数位移，实际 CPU/CUDA 指令编码路径与目标对象入口相接。

    - [ ] 功能源码：正常 CXC x86-64 native object codegen 已接可选 leaf adapter，常量 i32 与具备 ABI 的二参整数操作通过 CPU/GPU encoder 向实际 ELF/Mach-O Image 写入文本并复用原符号与对象写出；default CPU 保留原路径，具备单元测试源码。

    - [ ] 功能源码：首批标量 x86-64 目标指令生成和二进制代码 kernel 边界已写入实际 CUDA 源码及单元测试源码。

    - [ ] 功能源码：实际 GPU kernel 已有 x86-64/AArch64 常量返回及独立小型整数函数指令编码源码；尚未替代完整 CXC 机器码生成器。
- [ ] **25.8** 推进 GPU 批量符号解析、归档成员选择及重定位等链接阶段，并接回 CXC 的 ELF/COFF 产物、目标 ABI 和原生构建图。

    - [ ] 功能源码：CXC 的 AMD64 COFF 链接处理 SELECT_ANY 和 ASSOCIATIVE 分组，保留首个定义及其从属展开记录，并把跨对象引用重定向到保留符号。两个 Clang C++17 翻译单元共享内联函数和变量，正反顺序的 CPU 与 CUDA 产物均在 Windows 返回 73。

    - [ ] 功能源码：CXC 的 AMD64 COFF 短导入库已支持 EXPORTAS、NOPREFIX 和 UNDECORATE，将本地符号映射到真实 DLL 导出。普通直接调用和 __imp_ 调用共用 IAT，三种方式的 CPU 与 RTX 4050 产物均已在 Windows x64 运行并返回 73。

    - [ ] 功能源码：普通 C++ 外部函数调用已能由 CXC 链接到 DLL。AMD64 COFF 具名和序号代码导入生成可执行跳转入口，直接调用与 __imp_ 指针共用导入表槽。真实 Clang 产物经 CPU 和 RTX 4050 符号解析后均在 Windows x64 返回 73。

    - [x] 功能源码：CXC 原生 PE 链接已同时消费具名与序号 AMD64 COFF 导入库。真实 Windows EXE 经序号 27 调用本地测试 DLL，再通过具名 KERNEL32 导入退出。CPU 和 RTX 4050 符号解析两条路径均实际运行并返回 73。

    - [ ] 功能源码：CXC 原生 `coff-link-exe --import-library` 已实际消费具名 AMD64 导入库。生成的 PE 包含导入目录和 IAT，真实 Windows 进程调用 KERNEL32.dll 的 ExitProcess；缺失库时明确报告未解析符号。

    - [ ] 功能源码：原生 COFF 到 PE 已支持 ADDR64 数据指针与 DIR64 基址重定位。CPU 和 RTX 4050 符号解析两条路径生成的程序携带重定位目录，并在 Windows x64 实际读取指针目标、返回预期结果。

    - [ ] 功能源码：普通 AMD64 COFF 静态库实际接通 PE 链接。按输入顺序提取所需成员，反序明确拒绝。CPU 和 RTX 4050 符号解析路径生成的程序都在 Windows x64 正常运行。

    - [ ] 功能源码：CXC 设备工具的 `coff-link-exe` 已能把实际 Clang AMD64 COFF 对象链接为 PE32+。CPU 和 RTX 4050 两条符号解析路径生成的程序均在 Windows x64 直接执行并返回预期退出码；固定映像子集覆盖跨对象 REL32，入口缺失时拒绝产出。

    - [x] 功能源码：RTX 4050 上普通 CXC 的 x86-64 原生 ELF 链接实际使用 GPU 完成 GNU 归档成员查找、符号解析和重定位。关闭遥测的发行式构建可用 `--emit-link-facts` 输出设备工作；真实生成的 ELF 已执行。结构化报告单测通过。

    - [ ] 功能源码：普通 CXC 的 x86-64 原生 ELF 链接器已能消费实际 GNU .a 归档。CPU 实测通过顺序提取传递成员、保留弱未定义符号以及反序拒绝。

    - [x] 功能源码：RTX 4050 执行 AArch64 BL/B 批量重定位，正负边界、排序、越界拒绝和失败时保留原节的用例通过。

    - [ ] 功能源码：ELF x86-64 PLT32/-4 和 AArch64 Call26 的外部直接调用重定位，随原生 stage 产出目标文件。

    - [x] 功能源码：CXC 原生归档读取器支持短导入对象的 machine、DLL、symbol、type、name type、hint/ordinal/export-as 元数据；普通 COFF 归档规划与新导入单元实际 18/18。

    - [x] 功能源码：CPU 原生阶段程序可读取实际 COFF .lib 并从 3 个真实成员提取 2 个满足传递引用的对象；库归档规划单元 17/17，正常 stage CLI 实际通过。

    - [x] 功能源码：CXC 实际 COFF 原生符号解析 JSON 增加每个 object/symbol/section 级候选记录和 binding，保留实际身份，CXC device 定向 15/15。

    - [x] 功能源码：原生 AMD64 COFF 读取 section、符号长名/aux、REL32 等重定位记录，实际目标符号接入跨对象解析，CXC device 定向模块 14/14。

    - [ ] 功能源码：原生 AMD64 COFF 读取器与真实对象跨符号解析桥接，保留 section/symbol 原始身份、长名称、辅助记录、REL32/ADDR32/64 加数及 CPU/自动调度。

    - [ ] 功能源码：CXC native ObjectFile 新增真正 AMD64 COFF writer，支持普通 section、符号、长名、ADDR64/ADDR32/REL32 重定位与 BSS；coff-leaf 设备阶段输出普通 Win64 函数对象。

    - [ ] 功能源码：CXC ELF x86-64 32/32S 和 AArch64 ABS32 数值重定位 CPU/CUDA 共用阶段与实际 native linker 入口。

    - [x] 功能源码：AArch64 字面量重定位及实际 native link adapter 的 CPU 单测通过。

    - [ ] 功能源码：AArch64 LdPrelLo19 与 AdrPrelLo21 进入原生已解析重定位批处理，包含 CPU/CUDA 和本地事务单测源码。

    - [ ] 功能源码：AArch64 条件分支 CONDBR19 和测试分支 TSTBR14 的实际 ELF numeric section relocation 接正常 native linker 设备 dispatch 与源码单测。

    - [ ] 功能源码：AArch64 ELF 已解析且相邻匹配的 ADRP/ADD low12 配对重定位纳入原生链接器 section device dispatch，支持 CPU/CUDA stage 和未配对时既有 CPU 源路径。

    - [ ] 功能源码：GPU stage link-archive-plan 以显式 ordered native object/section/symbol+archive member/group 输入调用真实 native archive resolver，支持 sequence/rescan、weak/common/strong、保留 extraction 原因和对象节来源，实际结果 JSON 与元数据 unit 源码。

    - [ ] 功能源码：新增真实 GPU stage link-object-symbols：显式原生对象、节、归档提取和符号身份记录交给既有 CPU/GPU native resolver，返回选中/冲突的来源索引与 weak/common 结果；补普通符号 CLI 七字段输入及子命令的测试源码。

    - [ ] 功能源码：AArch64 正常 ELF 原生链接段支持 CALL26/JUMP26 GPU 批指令重定位，同一段可含 ABS64/PREL32/PREL64，独立字段用实际符号地址且原子提交；auto 明确 CPU 回退、显式 GPU 错误，真实对象链接单元源码已调整。

    - [ ] 功能源码：本地 direct call ABI wrapper（SysV/Win64/AAPCS64）及 relocation 记录，AArch64 CALL26/JUMP26 普通 relocate-aarch64 stage 实际指令 patch 与单测源码。

    - [ ] 功能源码：真实 native linker 增加 GNU64 /SYM64/ 归档索引与 GPU 批量候选选择，以及 x86-64 PC64、AArch64 PREL64 等实际 CPU/CUDA 重定位阶段及设备报告，单测源码登记。

    - [ ] 功能源码：正常 native linker 的 x86-64/AArch64 ELF 初始 strong/weak/common 符号解析实际接 CPU/GPU stage；AArch64 ABS64/PREL32、x86 PC64/AArch64 PREL64 数值重定位和 GNU32/GNU64 归档符号索引实际消费批量 stage，新增真实对象/linker 单元源码与报告。

    - [ ] 功能源码：正常 CXC native linker ELF placed-section 数值重定位复用 CPU/CUDA batch helper，--compile-device 真实传递，旧 resolver/GOT/ABI 和退回路径保留；--stats 输出实际设备/尝试/完成与原因，真实 ELF input/output 单元源码已接。

    - [ ] 功能源码：独立正常 cxc-gpu-stage link-symbols 真实 CPU/CUDA strong/weak/common resolution，明确候选原始ID、冲突和显式零输出，CLI测试源码。

    - [ ] 功能源码：独立 relocation CPU/CUDA 计算支持 abs64 与 PC-relative32 小端补丁、节位置和补丁应用；普通 CXC object writer 进一步接入仍待推进。
- [ ] **25.9** 设计按需常驻编译服务与显存材料所有权，支持公共头、符号/类型和 IR 的生命周期、取消、依赖失效与内存预算。先保证真实可用的阶段调用与退出行为，再推进材料复用。

    - [ ] 功能源码：RTX 4050 上的 CUDA 常驻会话可直接分类显存中的源字节。单项和批次 API 报告实际 GPU 分配和执行，输入阶段没有主机回传。GPU 单元测试覆盖字节类别、代次替换和材料释放。

    - [ ] 功能源码：CPS 安装的 CUDA stage 在 RTX 4050 上逐行处理同一驻留会话的上传、重复分类、代次替换、读取、逐项释放和关闭。交互测试在每次请求后等待即时响应。

    - [ ] 功能源码：cxc-gpu-stage 已加入 CXC 原生工作区并具独立 CPU 工具声明；实际产物可以作为 CPS 可选工具安装，归档读取与传递选择命令从安装目录实际运行成功。

    - [ ] 功能源码：CXC GPU stage 新增 resident-session-stream 交互式常驻材料会话，stdin 按行增量处理、stdout 每次回复即时刷新，支持真实持有材料、分类/批处理、LowIR facts、代次/预算、取消及 EOF 释放。

    - [ ] 功能源码：ResidentSession 正常脚本 classify-batch 消费显式材料 ID/generation，逐项结构化执行设备、host copy、cancel/closed/stale/missing；真实批处理及源测试。

    - [ ] 功能源码：resident-dependencies 正常阶段新增 derive-byte-classes，把用户显式多 input material/generation 的真实持有字节接入实际 CPU/GPU classification，派生 material 与依赖图/dirty 状态、取消与预算、read 明确结果及实际调用单元源码。

    - [ ] 功能源码：resident-session 正常脚本新增 lowir-facts ID GENERATION，实读持有且匹配代次的本地 LowIR 材料，调用既有 CPU/GPU 报告阶段，拥有结果、取消/过期错误与回复预算；单元源码。

    - [ ] 功能源码：ResidentArtifactStore 真实 CPU/GPU buffer、generation、依赖失效、持有不可变旧版本、预算和正常 resident-artifacts CLI（含单元测试源码）。

    - [ ] 功能源码：新增实际 ResidentSession owning bytes 依赖图、generation 更新/失效、dirty 传播与 material budget，resident-dependencies 普通命令及源码测试。

    - [ ] 功能源码：正常 stage CLI 新增 resident-session 本地材料脚本，执行会话 put/info/read/classify/drop/cancel/close，报告实际设备、材料占用及 host-copy；有具体 CLI 测试源码。

    - [ ] 功能源码：ResidentSession 新增显式材料 ID、generation、预算、保留/读取/失效/取消和关闭接口，复用原生 CPU/CUDA buffer，带 host-copy 事实。

    - [ ] 功能源码：独立 resident buffer 提供 CPU/CUDA 拥有分配、选择设备、范围内上传/下载与释放，已接实际阶段 CLI。
- [ ] **25.10** 将阶段设备选择、编译报告、结构化错误和按目标配置接入 cxc/cx build/check、CXLSP 和 CXLINT，提供明确的 GPU 不可用与 CPU 回退结果。

    - [ ] 功能源码：CX build/check --compile-facts 可选正常 CXC 原生编译路径，逐翻译单元收集真实设备报告及源码，输出 cx-compile-facts/1 并接 CXLINT --compile-facts；CXLSP 复用现有 cx/updateCxcFacts 的文档版本与源绑定。配置、导入及正常 CXC CLI 单元源码已追加。

    - [ ] 功能源码：CXC --emit-compile-facts=FILE 实际接入 -fsyntax-only、-c、-S 入口，报告采用既有 cxc.lowir-facts.v1 格式含设备选择、回退和各阶段状态，直接供 cx lint --typed-facts 消费。

    - [ ] 功能源码：cx 普通 build/check/run/plan 已接 compileDevice 真实配置和 CLI 优先选择，报告 requested/resolved/backend/reason；CXC JSON 追加实际归档、符号和数值重定位观测。

    - [ ] 功能源码：cx 普通 build/check/run/plan 与配置的 compileDevice 真实选择 requested/resolved/backend/reason，CLI 优先、host 工具和 MSVC 外部边界均已接；解释模式显式 CPU 传递、GPU/auto 明确报错，文档及测试源码已写入。

    - [ ] 功能源码：CXC native driver JSON compileDeviceReport 区别 requested、GPU Stage build capability和实际 leaf/relocation telemetry counts；native --compile-device 真实传入已支持后端，缺少观察给出 unreported。
- [ ] **25.11** 编写 GPU 中间表示、跨块词法、Strict 状态传播、目标指令与重定位、显存分配/释放及 CPU 回退的单元测试源码，提供小型 C/C++/Cpp2 使用例。

    - [ ] 单元测试源码：CPU 字符分类、flat IR、状态传播、原生词法入口、CUDA device case 与两目标指令子集测试源码已写入，未编译或运行。
- [ ] **25.12** 在可用功能实现后推进跨平台设备支持、真实工程的端到端采用和性能工作；按阶段与目标声明实际支持范围，逐步把高级分析纳入日常编译。

研究入口　[Pareas GPU 编译器](https://github.com/Snektron/pareas) · [PPoPP 2012 GPU 指针分析论文](https://iss.oden.utexas.edu/Publications/Papers/medez-lojo12.pdf) · [FSE 2026 C/C++ 流敏感 GPU 指针分析](https://conf.researchr.org/details/fse-2026/fse-2026-research-papers/80/GPU-Accelerated-Flow-Sensitive-Pointer-Analysis-for-C-C-Programs)。研究成果为实施方向提供参考，各 CXC 阶段按自身实际实现范围记录进度。


## 26　cx-tensor：张量、计算图与模型运行组件
- [x] 26B：graph request exp/sqrt/log/neg/maximum/minimum/reduce_max/min CLI handler 映射及 extrema keepDims，真实最新 CPU objects+SDK C++29 direct handler 2 正请求10结果/4负、max gradient 通过（26B草稿）；新链接 CLI 待，非旧 v7/GPU。
- [x] 26B：CPU graph request concatenate/stack 显式 axis 及 pad rank arrays/finite paddingValue；`tests/tensor_graph_structural_cli.cpp` 和 26B 草稿齐备，真实 SDK CXC C++29 direct handler 2 正请求、8 输出、3 梯度、7 负例全部通过；新链接 CLI 仍待实际验收。
- [x] 26B：requested gradient wrt shape 在分配前沿用输出 cap，重复/disconnected/标量约束保留，实际 SDK C++29 4 direct handler CPU cases（26B草稿）；非中间全局预算/新 CLI。
- [x] 26B：请求已知 outputs+gradients 累计序列化元素限 4,194,304（重复 ID 计数），单结果 1,048,576 上限不变；源码/对应测试/草稿后实际 SDK C++29 direct handler 5 cases 全通过，边界未实际分配巨型结果，非性能优化/GPU/新 CLI。
- [x] 26B：CPU Graph request slice axis/start/end 半开区间/stride 默认1，真实 SDK C++29 direct handler 2 正请求5输出、梯度与9负例通过，源码及 26B 草稿完成；新链接 CLI/GPU 待验。
- [x] 26B：CPU Graph request tile repetitions 显式 rank array；scalar/zero repetition 与输出总上限保留，实际 SDK C++29 2 正请求5输出/3梯度和8负例，26B草稿；新链接 CLI/GPU 待验证。
- [x] 26B：CPU Graph request repeat_interleave 显式 axis/counts、零/空 count、独立元素预算；真实 SDK C++29 direct handler 6 outputs、3 gradients、10 负例通过，26B草稿；新 linked CLI/GPU 待验。
- [x] 26B：CPU graph request broadcast_to 精确 shape；scalar/zero extents 与 aggregate cap 保留，实际 SDK C++29 direct handler 7 forward、3 gradients、10 负例通过，26B草稿；新 linked CLI/GPU 待验。
- [x] 26B：真实新链接 v9 CX public CLI expanded arithmetic/structural 两测试通过；形状/数值/重复梯度及两 typed negative，26B草稿，非 enabled GGML/GPU；新 v9-stage slice/tile等映射另验。
- [x] 26B：真实新链接 v10 public CPU shape/index CLI 3/3，slice/tile/repeat/broadcast/gather/index 结果/梯度/typed errors，aggregate cap 先于 disabled provider拒绝，workflow metadata 与26B草稿；scatter/slice_assign 新阶段 public CLI 尚待下一 linked。
- [x] 26B：真实 selfbuilt v12 公开 CPU U8/where/六 compare mask 梯度5/5实测 PASS（26B草稿），新 classify/cosine等仍待。
- [x] 26B：真实新链接 v11 public CPU scatter_add/slice_assign update CLI 2/2，weighted/shared/empty/VJP及typed negatives通过，26B草稿；U8/where/compare 下一 linked 另验。
- [x] 26B：CPU JSON index_select/gather 显式 axis/flat bounded signed indices + gather indicesShape，actual SDK C++29 direct handler 六输出、重复梯度和17负例通过；26B草稿，保留旧预算/provider，完整链接 CLI/GPU 不宣称。
- [x] 26B：CPU JSON scatter_add 双输入/显式 axis/signed indices，真实 SDK C++29 weighted loss185、梯度/空更新/共享节点和14负例，既有 indexed regression 同过（26B草稿）；新 linked CLI/GPU 待验证。
- [x] 26B：CPU JSON slice_assign 两 refs/显式 axis/start/end/stride，真实 SDK C++29 weighted loss6935/两个梯度/15负例及既有 slice 回归实际通过（26B草稿）；公开新链接 CLI/GPU 待验。
- [x] 26B：CPU graph JSON explicit dtype u8 exact shape+integers0..255，真实 U8 bytes、default F32不变/非CPU拒绝，where U8 mask & F32 branches；actual SDK C++29 direct weighted350/gradients/17负例及原 F32 empty回归通过，26B草稿，未宣称新 linked CLI/GPU。
- [x] 26B：CPU JSON six compare eq/ne/lt/le/gt/ge F32→U8 named masks，explicit CPU-only GGML拒绝，generated where loss180/正确 branch grad/zero comparison grads/empty；actual SDK compare & prior where两个 direct fixture/六负例通过，26B草稿，新 linked CLI待。
- [x] 26B：CPU JSON isfinite/isnan U8 exact masks，generated NaN/Inf F32输出 null，where/eq compose loss362/seed/zero branches，scalar/empty/6负例；实际 SDK 三 direct classify/compare/where fixture通过，26B草稿，公开 linked CLI/GPU待。
- [x] 26A：CPU GraphOp::pad 显式 before/after/value、rank/extent/overflow、scalar/empty 与 seeded reverse crop，真实 SDK C++29 native compile/link/run（26A草稿）；非 GPU。
- [x] 26A：CPU GraphOp::slice 显式 axis、半开区间、正步长、空切片与 seeded VJP scatter；实际 SDK CXC C++29 三 graph TU + 对应 native fixture 链接运行通过（26A草稿）；新 CLI/GPU 仍另验。
- [x] 26A：CPU GraphOp::tile 多轴 repetitions、空维度/标量及 VJP modulo scatter-add；真实 SDK CXC C++29 四 TU + native fixture 链接运行通过；CX/editor-runtime 加入 repeat.cpp，真实 manifest closure 1/1；26A草稿。新 CLI/GPU 待验。
- [x] 26A：tile VJP grouped double reduction 后一次 F32 转换，避免大数抵消吞小梯度；实际 SDK C++29 精确 seed/zero/scalar/prior 多轴 fixture link/run通过，26A草稿，非速度优化/GPU。
- [x] 26A：CPU GraphOp::repeat_interleave 显式 axis/per-slice counts、零次数与 VJP contiguous seed sums；真实 SDK CXC C++29 三 graph TU + native fixture 链接运行通过，rank/overflow 负例（26A草稿），CLI/GPU 待验。
- [x] 26A：CPU GraphOp::broadcast_to 精确目标形状、标量/空维度、owning output 和 seeded unbroadcast VJP，真实 SDK CXC C++29 三 TU + native fixture 链接运行通过，26A 草稿；新 CLI/GPU 另验。
- [x] 26A：CPU GraphOp::index_select 按 axis 常量 metadata 索引，重复/空索引与 scatter_add VJP、边界负例，真实 SDK C++29 四 TU+fixture link/run、两个 native manifest closure 1/1；26A草稿，新 CLI/GPU 待验。
- [x] 26A：index_select VJP 重复 index 按源位置 grouping double sum，保留 ±1e10 cancellation 残差1/2；真实 SDK C++29 新精度/既有重复与空 fixture 通过，26A草稿，只改反向且非性能/GPU。
- [x] 26A：CPU GraphOp::gather 逐元素 owned 常量 indices+shape/axis、重复 scatter VJP、非轴子集和空索引；实际 SDK C++29 三 graph TU + native fixture link/run通过，atomic bounds 负例及26A草稿。新 CLI/GPU 待验。
- [x] 26A：gather VJP 以完整原始 coordinate 分组 double 累加，独立行/重复 indices 不混淆、保留大数抵消残差1/2；真实 SDK C++29 精度及既有 subset/empty fixture通过，26A草稿；非速度/GPU。
- [x] 26A：CPU GraphOp::scatter_add explicit axis/indices + exact updates shape，重复/共享输入 VJP、空 update、owning base 保留；实际 SDK C++29 三 graph TU+native fixture link/run、atomic errors通过，26A草稿；CLI/GPU 待验。
- [x] 26A：CPU GraphOp::slice_assign base/values、half-open stride update，VJP base 未覆盖位置/values selected seed，空/共享输入、原所有权不改，真实 SDK C++29 三 TU+native fixture link/run 正负通过，26A草稿；CLI/GPU 待验。
- [x] 26A：CPU GraphOp::where U8 mask+F32 broadcast branches，VJP select/zero 避免 NaN 污染，mask nondiff 与共享节点，真实 SDK C++29 四 TU+fixture、两 manifest closure 1/1通过，26A草稿；F32 JSON CLI/GPU未宣称。
- [x] 26A：CPU Graph comparison eq/ne/lt/le/gt/ge F32 broadcast→U8 masks，actual compare primitive，where组合/停止mask gradient、NaN/control/empty；真实 SDK C++29 四 TU+native fixture，两个 native manifest closure 1/1，26A草稿；新 CLI/GPU 待验。
- [x] 26A：CPU Graph isfinite/isnan F32→U8 mask 与 where fallback 对 nonfinite, actual SDK C++29 native exact values/seeded VJP/no mask gradient/typed errors通过，26A草稿；无 linked CLI/GPU。
- [x] 26A：CPU Graph l2_norm 默认 final/显式 axis/keepdims，实算 double forward/analytic VJP zero norm零梯度、empty、NaN、巨大/微小值；实际 SDK C++29 四 TU+fixture 和 native closure1/1通过，26A草稿，无新 CLI/GPU。
- [x] 26A：反向广播 grouped double accumulation 避免 F32 大数抵消丢失小梯度；真实 SDK C++29 broadcast 数值回归及原 tensor_autograd 受影响范围通过，26A草稿；非性能优化/GPU。
- [x] 26B：graph request inferred shape 首 scalar 后不得扩 rank，ragged/mixed rank 精确 tensor-input；实际 SDK C++29 direct handler 8 正12负（26B草稿），非新 CLI/GPU。
- [x] 26A：CPU GraphOp::stack variadic identical F32 shape/inserted axis、scalar/empty 与重复节点梯度累积，实际 SDK C++29 compile/link/run（26A草稿）；非 CLI/GPU。
- [x] 26B：graph request 已有 serialized element cap 在 requested known shape allocation/compute 前检查，未请求大分支行为保留，实际 SDK C++29 direct handler 四用例（26B草稿）；非新 CLI/通用内存预算。
- [x] 26A：CPU GraphOp::concatenate 可变 F32 inputs/axis、metadata overflow/rank/dtype/non-axis 检查，seeded VJP 每次切分+重复累加、empty 输入，实际 SDK C++29 native compile/link/run（26A草稿）；非 CLI/GPU。
- [x] 26B：graph request op/type 历史别名同值/独立有效、冲突或坏 secondary typed reject，实际 SDK C++29 changed handler 11 cases，ReLU 输出 3 路（26B草稿）；非新 CLI。
- [x] 26A：CPU GraphOp::neg forward/reverse explicit negated seed、双 neg 恒等、IEEE zeros/infinities/NaN、finite differences/invalid arity，实际 SDK C++29 native 运行（26A草稿）；非 CLI/GPU。
- [x] 26B：graph request explicit zero-extent shape + [] 输入/常量、zero-inner matmul 2x3 zeros、非法形状/数据拒绝，实际 SDK C++29 changed handler+direct unit 12 cases 运行通过（26B草稿）；非新链接 CLI/启用 GPU。
- [x] 26A：CPU GraphOp::reduce_min axis0/scalar/keep_dims、tie/NaN/invalid axis/empty group 与 max regression 实际 SDK C++29 原生运行（26A草稿）；非 GPU。
- [x] 26B：真实自举 v7 CX tensor graph CLI 3/3，CPU matmul/ReLU/axis sum 的精确形状和重复输出、strict GGML unavailable 不静默 fallback、capabilities 准确；26B草稿。非 v8/new quant/启用 GPU/provider 或 editor final。
- [x] 26A：CPU GraphOp::reduce_max axis/keep_dims/scalar、tie split、NaN group、空输出与 invalid axis/group，实际 SDK C++29 compile/link/run（tests/tensor_graph_reduce_max.cpp、26A草稿）；非 GPU/CLI。
- [x] 26A：CPU GraphOp::minimum 广播 forward/seeded reverse smaller/tie/NaN 与 unbroadcast/same-node，实际 SDK C++29 compile/link/run 及 prior maximum 通过（26A草稿）；非 GPU。
- [x] 26A：CPU GraphOp::maximum 广播 forward/seeded reverse greater/tie half/NaN、unbroadcast 与同节点累加，实际 SDK C++29 链接运行（26A草稿）；非 CLI/GPU。
- [x] 26B：CPU Q4/Q8 非零块 scale 转 half underflow 到零 typed reject，真实零/可表示 subnormal 保留，实际 14 SDK CPU cases（26B草稿）；非 enabled backend/GPU。
- [x] 26A：CPU GraphOp::log forward/seeded reverse g/x 正值、NaN 负定义域、IEEE、finite difference 与 typed atomic reject，实际 SDK C++29 compile/link/run（26A草稿）；非 CLI/GPU。
- [x] 26B：CPU Q4/Q8 decoder nonfinite binary16 scale typed invalid_data，保留 signed zero/finite 和 fallback 传播，实际 SDK C++29 CPU runtime 16 cases（26B草稿）；非 GGML-wide/GPU。
- [x] 26B：quant CPU fallback 空 M/N 返回 owning F32 正确形状零 storage、无需 decoded weight allocation，仍检查 encoded payload/budget/strict provider；实际 SDK C++29 10 Q4/Q8 运行（26B草稿），非 GPU。
- [x] 26A：CPU GraphOp::sqrt forward 与 seeded reverse g/(2*saved forward)，finite difference、IEEE 和 arity 原子拒绝，实际 SDK C++29 compile/link/run（26A草稿）；非 CLI/GPU。
- [x] 26A：GraphOp::exp 实际 F32 CPU forward/seeded reverse g*saved-forward，finite difference、IEEE/empty/arity/dtype 原子拒绝，实际 SDK C++29 compile/link & native activation gradient test（26A草稿）；非 CLI/GPU。
- [x] 26B：GGML quant unknown format/borrowed storage 预检，实际 CPU-only SDK C++29 9 用例，Q4/Q8 fallback/截断与 strict unavailable（26B草稿）；非 enabled provider/GPU。
- [x] 26A：autograd differentiate_seeded 任意 F32 输出精确形状 seed 的 VJP、非连续 seed/broadcast/重复 owning gradient/错误/取消，真实 SDK C++29 编译链接与 tensor_autograd 运行通过（26A草稿）；非 GPU。
- [x] 26B：GGML class graph stop checkpoints typed cancelled 与 invalid/device 区分，实际 CPU-only SDK C++29 9 用例运行通过（26B草稿）；enabled-provider 中途/GPU 尚待。
- [x] 26B：GGML provider-disabled graph explicit binding backing storage 在 fallback/backend selection 前检查 typed bounds，实际 SDK C++29 compile/link & 7 CPU fallback/strict/unavailable/empty output 用例运行通过（26B草稿）；非 GGML-enabled/GPU。
- [x] 26A：Sum 默认标量与显式 axis/keep_dims 区分，保持原标量断言并验证标量21/ones梯度、axis0 {1,3} 值5/7/9和权重梯度、invalid axis 原子性；实际 packaged SDK C++29 tensor_graph_spatial/sum_axis 两原生运行通过（26A草稿）。
- [x] 26A：CPU graph native manifest 18 生产源单元补齐，真实 packaged CXC C++29 逐单元编译、局部原生链接及 tensor_graph_pool/nn 两实际运行通过（26A/04A草稿）；spatial 单独验收，非全 CX link/GPU。
- [x] 26B：GGML graph bridge 现有生产实现纳入 CX/editor-runtime manifest，实际局部 C++29 object 含 v6 精确缺失符号、3/3 manifest fixture（26B草稿）；非 GGML backend/GPU 实际执行。
- [x] 26A：CPU tensor reshape 连续 layout 仍检查 offset+可达字节 extent，正常非零 offset 与 overflow 负例实际 host C++23（tests/tensor_layout.cpp、26A草稿）；非 GPU 验收。
- [x] 26B：GGUF storage declaration 与 owning CPU f32 tensor projection（独立元数据 shape/type/offset/bytes）、源修改后所有权及错误 code/message，实际 host C++23 正反测试通过（`tests/tensor_gguf_tensor_view_info.cpp`、26B 草稿）；合成 descriptor，不代表真实模型训练、CUDA 或 DAPO。

目标　引入面向 C++/Cpp2 应用的原生 cx-tensor。参考或复用 [ggml](https://github.com/ggml-org/ggml) 的张量、计算图、设备后端、量化及 GGUF 思路，建立 CX 自己的公共数据模型、所有权、错误与包接口。必要时直接采用 ggml 的底层实现或后端，明确版本、许可、能力范围与独立构建边界。

- [ ] **26.1** 交付 cx-tensor 原生包、cx.tensor 模块和按需 CMake 入口；定义 dtype、rank/shape/stride、设备和内存布局。实现拥有型 Tensor 和可借用 TensorView、切片、reshape、transpose、连续化及显式拷贝，处理空维度、范围溢出、别名和视图生命周期。
    - [x] 26A CPU I64 storage 原生 scoped：实际 SDK layout/tensor/unit 3TU 编译链接运行1/1，nonzero/zero-stride alias→transpose→pack32→reshape→clone，offset8/8/24/24，2^53+1及INT64_MIN精确保留、31B预算/存储typed拒绝、所有权与dtype拒绝；26A草稿。非完整算术/Graph/package/Windows/GPU。
    - [x] 26A：CPU Tensor 非零偏移切片连续化独立存储、精确字节预算及短 backing span 拒绝独立 host C++23 测试通过（`tests/tensor_storage.cpp`，`docs/drafts/26A.md`）；不代表全部 dtype/设备。
    - [x] 26A：CPU 空 stride slice 保留有效 parent offset，空维度/非零偏移端点、非法 backing offset、零预算 pack→reshape→repack 所有权插桩；真实 SDK C++29 layout/storage 2/2，26A 草稿完成，非安装/GPU。

    - [ ] 功能源码：已加入 cx-tensor 原生工作区包、cx.tensor 模块、CX::Tensor CMake 入口，提供拥有 Tensor、借用 view、shape/stride、切片、转置、重整、pack 与错误模型。
- [ ] **26.2** 提供 CPU 首批真实算子：创建、填充、转换、逐元素运算、broadcast、reduce、矩阵乘法、softmax、归一化和常用激活；逐项声明 dtype、布局及数值行为，复用 Core Result 和有界数值契约。
    - [x] 26A：CPU concatenate/stack 原生8种同 dtype byte-exact owning 结构运算，不隐式 promotion；真实 SDK C++29 tensor_join_unit 1/1，16 byte-exact results、I64 offset8 strided→concat32B→transpose→stack64B、源变更后8个原始 ID 精确保持、预算/mixed dtype/empty；26A 草稿完成，原 Graph F32/CLI/GPU 未扩展。
    - [x] 26A：CPU F32 masked_fill_f32 非零 U8 mask 选 fill、零保留原始位，broadcast owning 输出预算含空结果0B；真实 SDK C++29 tensor_where/tensor_compare 2/2，strided compare→broadcast fill→source/mask mutation 后6值保留、24B输出及4 typed error，26A 草稿完成；非 Graph/CLI/GPU。
    - [x] 26A：CPU F32 minimum/maximum 逐元素与 reduce extrema 保留 IEEE signed-zero ordering（min −0、max +0），NaN 传播与已有 tie 语义不变；真实 SDK C++29 原生 tensor_reduce/tensor_ops 2/2，正反零对、strided reduction sign masks 11/8、下游 reciprocal 有符号无穷、独立 ownership/NaN 插桩，26A 草稿完成；非 Graph/CLI/GPU。
    - [x] 26A：CPU F32/F16/BF16 同 dtype 保留原始位模式的独立 contiguous copy，strided ownership、跨 dtype、预算与 bounds 插桩；SDK C++29 tensor_half 实际通过，26A 草稿完成；非 GPU。
    - [x] 26A：CPU log_softmax backward compensated double sum 保留 maxF32+1−maxF32 残差，真实 strided forward/backward、独立梯度、预算与 source mutation 插桩，SDK C++29 tensor_log_softmax_backward 实际通过；草稿完成，非 Graph/CUDA。
    - [x] 26A：CPU embedding 重复 token 梯度 compensated double 按目标汇总、padding/unseen zero、保留极端残差1/2，实际 SDK C++29 lookup→weighted backward 测试/预算/独立所有权插桩通过；草稿完成，非 Graph/CUDA。
    - [x] 26A：CPU 单头 eager attention 补偿 QK 与 weighted value 残差，实际 SDK C++29 strided KV append→causal attention、硬 mask、35/34 预算和独立 ownership 插桩通过；草稿完成，非 multihead/Graph/CUDA。
    - [x] 26A：CPU GQA multihead 前向及反向重算 QK compensated residual 一致，真实 shared K、seeded backward、dV 与 broadcast mask VJP、结果 ownership 插桩，SDK C++29 multihead/attention backward 2/2；草稿完成，非 Graph/CUDA。
    - [x] 26A：CPU GQA shared dV compensated F64 保留极端残差1，显式双数组预算132/131拒绝、hard mask、overflow/ownership，实际 SDK C++29 precision/backward 2/2；草稿完成，非 Graph/CUDA。
    - [x] 26A：CPU tensordot F64 product/compensated accumulation 保留有限中间溢出残差，真实双轴 strided contraction→下游 contraction 11、精确/短预算、ownership，SDK C++29 实际通过；原失效轴 fixture 修复并保留错误结果，草稿完成，非 Graph/CLI/CUDA。
    - [x] 26A：CPU tensordot backward 双梯度局部 compensated F64 contraction，实际 SDK C++29 原生 VJP/重排多轴、scalar/outer/empty、seeded residual2、12/11预算和独立 ownership 通过；草稿完成，非 Graph/CUDA。
    - [x] 26A：CPU ConvTranspose2d forward checked inverse stride/dilation gather、补偿 F64 bias/products，实际 SDK C++29 原生极端 overlap center1、strided bias center4、20/19预算、owner、groups/stride/dilation/padding，草稿完成；非 backward/Graph/CUDA。
    - [x] 26A：CPU ConvTranspose2d backward 独立 dX/dW/db compensated F64 局部和，实际 SDK C++29 grouped finite-diff、strided weighted VJP、残差2/1、12/11预算/ownership，草稿完成；非 Graph/CUDA。
    - [x] 26A：CPU convolution/average pooling 前向 compensated F64 product/sum，真实 SDK C++29 strided bias4、重叠极端残差1、avg padding/mean 残差、max 不变和 ownership/预算，草稿完成；非 backward/Graph/CUDA。
    - [x] 26A：CPU Conv2d backward dx/dw/db 局部 compensated F64，实际 SDK C++29 extreme dx1/strided VJP dw2/db1、group/dilation/asymmetric pad/error/cancel/ownership，草稿完成；非 Graph/CUDA。
    - [x] 26A：CPU nearest/bilinear resize2d backward per-input compensated F64 忽略零权重，实际 SDK C++29 singleton residual/边界 NaN 隔离、half-pixel strided VJP [1,0]、8/7预算和 ownership；草稿完成，非 Graph/CUDA。
    - [x] 26A：CPU LayerNorm/RMSNorm weighted VJP compensated sums/projection，实际 SDK C++29 注册单元及 strided forward/backward residual2/3、4/3、ownership/axis/cancel，草稿完成；非 Graph/CUDA。
    - [x] 26A：CPU GroupNorm weighted/affine backward compensated F64 局部 dX/按通道 scale,bias，真实 SDK C++29 unit center2/3、三 batch strided VJP scale/bias1、ownership/finite difference/cancel，草稿完成；非 Graph/CUDA。
    - [x] 26A：CPU BatchNorm training/inference weighted VJP channel compensated F64，实际 SDK C++29 training dX1/3/dbias1、inference dscale/dbias1、strided forward/backward/owner/overflow 插桩，草稿完成，非 Graph/CUDA。
    - [x] 26A：CPU adaptive average pooling 前向 compensated F64，重叠 max/avg 反向共享梯度残差，实际 SDK C++29 extreme mean1/3/maxF32、singleton 3-window strided VJP 两梯度1、owner/budget/cancel/NaN，草稿完成；非 Graph/CUDA。
    - [x] 26A：CPU Cholesky near-SPD 内部 F64 factor/compensated subtraction 防止提前 F32 pivot 误拒，实际 SDK C++29 analytic pivot/indefinite/预算与 strided factor→triangular solve→matmul 重构/owner，草稿完成；非 Graph/CUDA。
    - [x] 26A：CPU log-softmax/selected-token weighted VJP tiny tail 用 log1p/max 排除与 F64 exp×seed，实际 SDK C++29 2/2，gap40/120 strided 原生残差与 ownership/mask/NaN/inf，草稿完成；非 DAPO/Graph/CUDA。
    - [x] 26A：CPU label-smoothed CE tiny tail 稳定 log1p/目标梯度差，实际 SDK C++29 零 smoothing gap40 与普通 CE 相等、strided class_axis0 smoothing1e−20、ignore row、正负残差和 ownership，草稿完成；非 Graph/CUDA。
    - [x] 26A：CPU RoPE 宽 long double 平台保留 2^53/2^53+1 离散位置，实际 SDK C++29 strided rotation/inverse VJP、1rad relation/tail/ownership；草稿完成，窄平台 typed overflow 分支源码就绪但本机未测，非 Graph/CUDA 或任意 phase。
    - [x] 26A：CPU LSTM/GRU gate-affine forward/backward recomputation compensated F64 product/bias 单次 F32 narrowing，实际 SDK C++29 recurrent/GRU backward 2/2，strided extreme affine1 与候选权重/偏置梯度和 ownership；草稿完成，非 blanket gradient/Graph/CUDA。
    - [x] 26A：CPU LSTM weighted sigmoid/tanh 饱和 tail F64 slopes/seed weighting，实际 SDK C++29 recurrent unit + strided forward/VJP at logit/cell20、非零旧 cell/output gate 梯度、owning outputs，草稿完成；非 blanket gradient/GRU/Graph/CUDA。
    - [x] 26A：CPU GRU saturation tail forward sigmoid(z)/sigmoid(-z) F64、backward preactivation slope/加权中间量保留 reset-hidden F32 contract，实际 SDK C++29 recurrent/GRU backward 2/2，strided reset20→affine1、z=n20非零导数与 owner，草稿完成；非 Graph/CUDA。
    - [x] 26A：CPU sampling top_p=1 不截断微小尾部，inclusive u=1 选最后正权重，实际 SDK C++29 e^-40/strided -inf 端点及 owner/filter，草稿完成；非 GPU 或公开 CLI。
    - [x] 26A：CPU MomentumSGD coupled decay extreme cancellation 三项 F64 compensated velocity，实际 SDK C++29 residual1/下一输出−.5、strided late error rollback/重试只 commit 一次、ownership，草稿完成；非 group/checkpoint/GPU。

    - [x] 功能源码：新增按轴归一化反向、group norm 参数梯度、batch norm inference/training、转置卷积反向、tensordot、scatter reduce、seeded dropout、NCHW resize，公共模块、构建及各单元源码。（26A Linux：实际 CXC SDK 12 生产单元、普通头及新编译 cx.tensor 模块 2/2、梯度/种子/预算/独立所有权真实插桩，草稿完成；非 Graph/GPU/安装。）

    - [x] 功能源码：CPU Tensor 新增 pool2d、sort/top-k、pad、tile/repeat、where、group/batch normalization、log_softmax、距离度量、线性代数及各自真实单元源码。（SDK C++29 实际 10/10，三角求解残差和真实 matmul、跨步视图/所有权/预算、右侧 reflect pad 独立运算插桩；草稿完成。）

    - [x] 功能源码：新增真实 CPU f32 gather/index、scatter-add、卷积、最大/平均 pooling、广播比较与 where 选择源码及类型/stride 单测。（26A Linux：实际 CXC SDK 普通头及新编译命名模块、原生 5/5；真实 stride/索引/池化/预算/广播/独立输出插桩，修复 where 重载歧义，草稿完成；非 Graph/GPU/安装。）

    - [x] 功能源码：CPU F32 创建、fill、逐元素及广播、reduce、batched matmul、softmax、layer/RMS norm、embedding、F32/F16/BF16 转换均已实现并编写单元测试源码。（SDK C++29 实际 9/9；batched matmul 极端消去及真实 Graph 路径插桩，草稿完成。）
- [ ] **26.3** 建立计算图、算子身份、输入输出、shape/dtype 推导、依赖调度及执行上下文；支持实际执行 eager 与 graph 路径，明确中间张量、arena、复用、原位修改和取消的所有权。

    - [ ] 功能源码：按轴求和和保留维度已接到图形状推导、CPU/CUDA 执行及反向传播；CPU 加权梯度单元和 RTX 4050 上的正常 cx tensor graph 均通过。

    - [ ] 功能源码：RTX 4050 实际执行 cx-tensor CUDA 图，覆盖转置输入、逐元素、矩阵乘法、归约、输出独立与原生示例。

    - [x] 功能源码：真正 masked Huber loss 的有效元素均值+梯度、原有 CPU scatter sum/mean 与反传接相同索引/类型 API。（实际 SDK 6/6，原生及真实 Graph/seeded VJP，极端消去残差与有限均值避免溢出、所有权和预算插桩；草稿完成。）

    - [x] 26B：CPU JSON l2_norm 明确 axis/keepDims、zero norm 和 extreme/empty、拒绝 epsilon/错误输入，实际 SDK handler+arithmetic+classify 三个程序通过，26B草稿，public CLI 等新 selfbuild。
    - [x] 26B：CPU JSON dot 双 F32 broadcast axis/keepDims、双梯度、double cancellation、empty 与9类型负例，实际 SDK dot+cosine 两程序通过（26B草稿），新 public CLI 待。
    - [x] 26B：CPU JSON sort_values axis/descending bool，stable inverse VJP、NaN null、signed zero/empty及8错误；实际 SDK sort+dot 两程序通过，26B草稿，public CLI/GPU待。
    - [x] 26B：CPU JSON top_k_values count/axis/smallest，selected VJP、NaN null、zero/full/empty 和17错误实例；真实 SDK top-k+sort 两程序通过（26B草稿），public CLI/GPU待。
    - [x] 26B：CPU JSON mean_squared_error strict equal nonempty F32 scalar，双方梯度/加权/alias、10错误实例，真实 SDK MSE+top-k 两程序通过（26B草稿），public CLI/GPU待。
    - [x] 26A：CPU Graph mean_squared_error 等 shape 非空 F32、scalar、double loss、双方 seeded VJP、alias zero、nonfinite/overflow 与错误形状；真实 SDK 三 TU+fixture 通过（26A草稿），非公开 CLI/GPU。
    - [x] 26A：CPU Graph top_k_values k/axis/largest-smallest、稳定 tie/±0、NaN last、selected-only scatter seeded VJP、zero/full/empty 与类型错误，真实 SDK 三 TU+fixture 及既有 sort 回归通过（26A草稿），非 CUDA/公开 CLI。
    - [x] 26A：CPU Graph sort_values F32 稳定 tie/±0、NaN last、axis/descending 与 inverse permutation seeded VJP、empty/类型错；真实 SDK 四 TU+fixture/closure1/1通过（26A草稿），非公开 CLI/GPU。
    - [x] 26A：CPU Graph dot 默认/显式 axis/keepdims、broadcast VJP、alias/empty、double accumulation 避免 F32 乘积消去溢出；真实 SDK 三 TU+fixture 运行通过，26A草稿，非公开 CLI/GPU。
    - [x] 26B：CPU JSON cosine_similarity 两 F32 输入，axis/keepDims/zero/empty、两操作数 VJP 与9个类型拒绝实际 SDK 两程序通过（26B草稿），public CLI/GPU 待。
    - [x] 26A：CPU Graph cosine_similarity F32 broadcast axis/keepdims、exact-zero norm、两操作数 VJP 与 same-node accumulation，实际 SDK 五 TU+fixture、closure 1/1通过（26A草稿），非公开 CLI/GPU。
    - [x] 功能源码：张量自有 L2 norm 与其选轴梯度的 owning F32 输出、strided 输入和零范数语义，已进入 Tensor 原生包及单元源码。（SDK 2/2，真实 Graph/seeded VJP、独立跨步输入和种子/拥有输出、零范数和预请求 cancellation；草稿完成，独立安装验收另计。）

    - [x] 功能源码：真实 F32 CPU 激活梯度接普通 Graph autograd，cosine similarity 广播反传、scatter sum/mean 前向与 owning 梯度、GRU cell 反传、label-smoothed cross entropy 与对应单元测试源码。（SDK C++29 10/10，实际 Graph 双操作数 VJP/高幅值消去残差及 owning 梯度，文档草稿完成。）

    - [ ] 功能源码：普通 GraphOp 与 JSON 图命令支持 conv_transpose2d、group_norm、batch_norm、dropout、resize_nearest/bilinear、log_softmax、tensordot，CPU 执行、CUDA 未交付算子边界及图单元源码。

    - [x] 26A：CPU Graph average_adaptive_pool2d 显式 NCHW 输出尺寸、floor/ceil 重叠窗口、double seeded VJP、空 batch、类型/形状/取消；真实 SDK 新 Graph/native 两程序和 closure 1/1 通过（26A 草稿），非 public CLI/GPU。

    - [x] 功能源码：计算图 max/average pool2d、反向传播、普通 JSON 图命令和对应单元测试源码。（26B Linux：此前 native SDK 算子/梯度与新链接 v17 spatial graph public 9/9，padding/shared-input 加权梯度和 first-tie 实测，草稿完成；非 GPU。)

    - [ ] 功能源码：真实 GraphOp conv2d/transpose/reshape/mean 的 shape/dtype、CPU execution、普通 JSON graph CLI 和梯度输出；显式 CUDA unsupported 边界。

    - [x] 功能源码：GraphOp::multihead_attention 与 cx tensor graph JSON 接实际 CPU attention、Q/K/V、可选 mask、因果位置和 stop token，形状及计算图单测源码。（26B Linux：既有实际 native Graph attention/stop/shape 单测及 fresh v17 public4/4，GQA、因果 offset、additive mask、Q/K/V/mask VJP、重复输出及错误插桩通过，文档草稿完成；非 GPU。）

    - [x] 功能源码：Tensor Graph 正常 operation/execute 已新增 sigmoid/silu/gelu/tanh、softmax、layer_norm、rms_norm 的实际 eager kernel 调用和 axis/epsilon 元数据；Graph 单测源码与追加梯度路径已写入。（SDK 5/5 实际 eager/Graph、seeded gradient 和 GELU 负尾部非零数值及拥有输出插桩；草稿完成。）

    - [x] 功能源码：Graph 输入/常量/算子节点、shape 推导、执行、取消、返回拥有张量及独立 eager 路径已实现。（SDK 2/2 实际通过，真实输出 clone 分配点触发 stop 不发布部分结果、重试及独立 owning/eager 运算；草稿完成。）
- [ ] **26.4** 接入可选 ggml 实现/后端：提供 CX Tensor/Graph 与 ggml tensor/context/backend 的显式映射、设备资源生命周期和支持算子表，普通 CX 调用使用统一入口。按需提供自身 CPU kernel 与 ggml 实现之间的选择、能力差异和错误返回。

    - [ ] 功能源码：GGML Q4_0/Q8_0 原生 packed row 直接交可选 ggml quantized matrix kernel，显式 CPU dequantize/matmul fallback 与普通 Tensor API/单测源码。

    - [ ] 功能源码：可选 ggml 原生 graph bridge 执行 F32 scalar/vector/matrix、add/sub/mul/div/relu/sum/matmul 与拥有 backend/CPU fallback，正式 cx tensor graph 后端与单测源码。

    - [ ] 功能源码：以可选 ggml CPU 组件接入真实 ggml tensor/context/graph 矩阵乘法，包括 stride 读取和矩阵布局映射；cx tensor --backend ggml 已接可选构建入口。
- [ ] **26.5** 提供 F32/F16/BF16、整数和首批 Q4/Q8 等明确格式的量化与反量化；定义 block 布局、scale/zero-point、量化 dtype、余量及矩阵运算范围。分阶段采用兼容 ggml 的量化格式，保留其准确的存储语义。

    - [ ] 功能源码：CUDA device-owned RMSNorm last-axis 梯度实际 stream kernel 与主机 C++ API，源码 tests、CUDA 组件接入。

    - [ ] 功能源码：CUDA device-owned F32 activation backward kernel 使用已有 CudaTensor/CudaStream 和设备所有权，主机 C++ 接口与 CUDA C ABI launch 正常编入 TensorCUDA。

    - [ ] 功能源码：ggml 正常图执行入口接入 sigmoid、SiLU、tanh、末轴 softmax/归一化、reshape/transpose 和 mean 归约，增加严格后端路径及回退测试源码。

    - [x] 功能源码：GGML Q4_0/Q8_0 真实 wire row blocks 双向编码、CX 量化权重直接 matmul 已实现并编写单元测试源码。（SDK 4/4，真实 GGUF/直接解码逐元素、坏 scale 拒绝、非零偏移跨步/预算/拥有实际 matmul；草稿完成，非可选 ggml backend。）

    - [x] 功能源码：CX native Q4/Q8 量化/反量化及 F16/BF16 转换，GGUF Q4_0/Q4_1/Q5_0/Q5_1/Q8_0/Q8_1 载入到 F32，已实现各自存储语义。（SDK 4/4，有限 Q8 端点及 Q4/Q8 packed matmul 独立实际解码 eager parity、容量和拥有输出插桩；草稿完成，仅 native CPU。）
- [ ] **26.6** 接入 GGUF 文件模型、元数据、tensor 目录、对齐、分片和有界加载/写出；可通过 ggml 或 CX 实现消费受支持格式。复用 cx-model/capnp 表达 CX 自身的张量、图与应用元数据，公开格式各自保留协议。

    - [x] 功能源码：GGUF 自有 vocabulary 与显式 byte-BPE tokenizer，GgufModelLoader 直接提供词表和 tokenizer，cx tensor gguf-info 正常报告 token 数与特殊 ID（含单元源码）。（26B Linux：既有真实 native SDK vocabulary/BPE 单元与新链接 v17 公开 CLI info 4/4，实际 token ID 包含0/错误路径插桩，草稿完成。）

    - [x] 功能源码：可选 cx-tensor-capnp 原生 F32 数据 payload encode/decode，真实 shape 与 little-endian dense 数据、strided pack、消息/存储/维度预算及单测源码。（SDK 1/1，实际 Reader bitwise F32 incl signed zero/NaN payload、空 extent/标量及精确/短预算、独立 owning；草稿完成，package 安装另计。）

    - [x] 功能源码：原生 owning GGUF 分片集从用户显式文件列表读取 split metadata、完整分片目录和 tensor lookup/load，新增 gguf-shards-info CLI 与功能单元源码。（26B Linux：既有真实 native SDK 分片拥有/查找加载及新链接 v17 公开 CLI shards-info 5/5，反序路径/缺失、截断及稀疏超限等实际错误，草稿完成。）

    - [x] 功能源码：GGUF v3 输入、metadata/tensor 目录、alignment、拥有型 tensor 加载与普通 dtype 写出已实现；cx tensor gguf-info 支持读取本地 GGUF 元数据。（26B Linux：既有实际 native SDK 读写/拥有型加载及新链接 v17 公开 info 4/4，真实描述符/词表/错误路径，草稿完成；非 optional ggml 或 GPU。）
- [ ] **26.7** 建立设备分配器、buffer、复制、stream/event 和运行上下文，实现 CPU 与可选 CUDA/GPU 后端的首批逐元素、归约、矩阵乘法及量化算子；按需扩展 ggml 提供的设备后端及其他平台。显式报告设备选择与 CPU 回退范围。

    - [ ] 功能源码：RTX 4050 上实际运行自有 CUDA buffer、矩阵乘法、激活反向传播和 dropout，四项通过。

    - [ ] 功能源码：CUDA 注意力通过常规 TensorCUDA API 接收主机视图或设备张量，支持批次、加性掩码、因果偏移及拥有设备结果，并加入单元测试源码。

    - [ ] 功能源码：实际 CUDA 原生 scatter-add 和 device AdamW 独立资源状态、成功提交、错误保留旧状态，CMake CUDA 子目标及单元源码。

    - [ ] 功能源码：CUDA 原生 Q4_0/Q8_0 packed rows 矩阵乘和设备 index_select，复用 CudaBuffer/CudaTensor 的真实资源、stream 与拥有结果，配套 CUDA 单元测试源码。

    - [ ] 功能源码：CPU/CUDA 设备字节预算 reservation、拥有 CUDA buffer 与 charge 生命周期及单测源码。

    - [ ] 功能源码：Rank≥2 BatchNorm 的真实 CPU 与 CUDA 推理/训练（channel population statistics、affine）、正常 CUDA Graph、单测源码。

    - [ ] 功能源码：可选 CUDA 组件追加 group norm、log_softmax、resize2d、pool2d、dropout/mask 与反向、embedding gather 及 RoPE 实际 kernel/host wrapper；拥有型 CUDA buffer/to-device/downlink 和公共可选入口；CUDA graph 支持相应六类普通节点；各算子单测源码。

    - [ ] 功能源码：可选 CUDA 组件新增实际 activation、softmax、layer/RMS norm kernels、owning Stream/Event 资源与明确 CUDA graph CPU-host transfer stage，CLI 和单元源码已登记。

    - [ ] 功能源码：新增真实 CudaBuffer/CudaTensor move-only device allocation、显式 host upload/download、资源 release/设备归属和 scope，CX::TensorCUDA 组件及功能测试源码。

    - [ ] 功能源码：可选 CUDA tensor backend 新增实际 F32 rank2 matmul 和 sum/mean/min/max 归约 kernel、owning transfer、CPU/显式 CUDA CLI 入口及功能测试源码。

    - [ ] 功能源码：可选 CX::TensorCUDA 已接真实 F32 CUDA add/mul kernel 和拥有设备缓冲、显式 host/device 复制，错误通过张量 Result 返回。
- [ ] **26.8** 实现首批机器学习和模型推理组合算子：embedding、attention、mask、位置编码、归一化、KV cache 及采样所需张量操作；定义计算图资源和批处理输入输出。

    - [x] 功能源码：训练序列移位/填充、batch/head 可广播注意力 mask 及拥有 GGUF 模型加载器（含单元测试源码）。（26A CPU：实际 SDK 五项单元/真正 loader 与输入/结果所有权及预算插桩 PASS，草稿完成；非 GPU。）

    - [ ] 功能源码：新增 LSTM/GRU cell、自适应平均/最大池化、Pixel shuffle/unshuffle F32 CPU 拥有型算子，公开普通头/模块/包与各自单测源码。

    - [ ] 功能源码：NCHW max/average pooling、conv_transpose2d、group norm、batch norm、排序/抽样相关操作及显式 shape/result 边界；已接公开原生 Tensor 包。

    - [x] 功能源码：新增拥有型 multihead KV cache 与真实 CPU grouped-query attend，Transformer pre-norm Q/K/V 投影、multihead attention、residual 及可选 feed-forward 组合算子，CMake/native 单测源码。（26A CPU：实际 SDK 七项 native/Graph 单元及 KV cache 所有权移动/活跃 view/边界插桩 PASS，CMake/native 源码登记及草稿完成；非 GPU。）

    - [x] 功能源码：新增实际 CPU F32 multi-head/GQA attention，批次、query/KV 头分组、additive/causal mask 与 owning 输出，支持资源预算和测试源码。（26A Linux：实际 CXC SDK C++29 原生单测及真实 2 batch/4 Q/2 KV heads 和 mask/16 analytic outputs、82/81 budget、取消与独立数据插桩通过，草稿完成，非 Graph/GPU。）

    - [x] 功能源码：单头 scaled-dot attention/硬 mask、RoPE、固定拥有 KV cache、采样、激活及 join 算子，DenseEmbeddingModel 已能从显式 GGUF 加载权重完成批量 embedding/dense/RMS/softmax 推理。（26A CPU：实际 SDK 七项 unit，显式 GGUF owner/聚合 F32 budget/F16 扩张、真实批处理输出插桩 PASS，草稿完成；非 GPU。）
- [ ] **26.9** 为训练路线提供可选梯度图、反向传播、梯度累积、优化器与 checkpoint 张量状态；按实际采用范围接入第 08 项 DAPO 及 LFM2.5-350M 路线，明确 ggml 与自有训练组件的分工。

    - [x] 功能源码：Tensor CPU 原生训练与梯度模块 11 项测试全部通过，包括 activation、cosine、L2 norm、scatter、label-smoothed CE、masked Huber/MSE、GRU、clip、GGUF 目录与 LogSoftmax backward。

    - [ ] 功能源码：CPU LogSoftmax backward 接回 Graph autograd，新增 masked MSE、梯度值裁剪及 CUDA stream-owned LogSoftmax/Dropout backward 实现和单测源码。

    - [x] 功能源码：LFM2.5 DAPO 训练可选 cx-tensor 真实选中 logp、mask、策略损失梯度回灌现有 Network CUDA backward，响应批、参数组 AdamW 与原生 owning checkpoint；CPU policy-training 完整示例、CMake CUDA opt-in 和原生 bridge/测试包。 **仅 DAPO 专项按用户明确豁免收口；这不是通用 Tensor API/训练数值测试通过的证据。**

    - [x] 功能源码：原生 cx-tensor DAPO policy objective 采用实际训练程序的 asymmetric clipping、完整 update token 归一化以及 response mask，返回拥有 dlogp、ratio/KL/clip 统计；新增数值语义及掩码单测源码。 **仅 DAPO 专项按用户明确豁免收口；这不是通用 Tensor API/训练数值测试通过的证据。**

    - [x] 功能源码：cx-tensor 掩码序列交叉熵直接消费 TrainingBatch 或显式掩码，返回监督位置数、平均损失和原始三维梯度，加入常规包及测试源码。（26A CPU：直接 U8 strided mask、TrainingBatch metadata、真实 SDK 三项 unit/梯度插桩实际通过；草稿完成。不声明 GPU 或全部 26.9。）

    - [x] 功能源码：MomentumSGD/RMSProp 接单步真实学习率更新和 schedule 组合，SwiGLU/GEGLU gated feed-forward 使用原生 Tensor 实际计算（含单元测试源码）。（26A CPU：真实 CXC SDK 三项单元、梯度/有效步数/回滚插桩测试实际通过，草稿完成；不声明 GPU 或全 26.9。）

    - [x] 功能源码：AdamW 单步学习率覆盖及 ScheduledAdamW 依据成功更新步数推进学习率（含失败状态不推进的单元测试源码）。（26A CPU：真实原生 SDK 三项单元/状态插桩 PASS，草稿完成，非 GPU 或整 26.9。）

    - [x] 功能源码：训练真实梯度累积及 Graph differentiate 入口、cross-entropy upstream gradient、optimizer completed-step schedule、GGUF training state named groups、GQA 和单测源码。（26A CPU：实际 SDK 六项原生与 Graph 梯度单元/插桩 PASS，含 seeded 极小概率梯度、真实调度、GGUF 参数组、GQA；草稿完成，非 GPU 或全章。）

    - [x] 功能源码：新增 BCE-with-logits、MAE、Huber 损失与梯度，batch norm、resize、tensordot、embedding 反向算子；正常计算图的 batch norm（含平均值/方差梯度）、resize nearest/bilinear 及 tensordot 已接反向传播，登记源级算例。（26A CPU：实际 SDK 十项梯度单元/真实 Graph VJP 插桩 PASS，batch norm 五输入梯度及参数溢出拒绝；草稿完成。原有错误数学期望已纠正，日志保存；非 GPU。）

    - [x] 功能源码：计算图 transposed convolution、group normalization、seeded dropout、log-softmax 反向传播实际输入、参数梯度和累加。（26A CPU：实际 SDK 六项单元和 Graph/native 梯度/积累插桩 PASS，转置卷积 bias 精度修复，草稿完成；非 GPU。）

    - [x] 功能源码：新增 seeded uniform/normal/dropout、Momentum/RMSProp 优化器和 log-softmax/NLL 训练操作，状态自主拥有并接单元源码。（26A CPU：SDK 四项真实单元/随机状态调用插桩实际通过，Graph forward 与 native backward；独立 Catch2 forward fixture 缺头文件未运行，未声明其通过。草稿完成；非 GPU。）

    - [x] 功能源码：实际 conv2d 反向输入、权重、可选 bias 梯度，transpose 逆置换、reshape 还原和 mean 梯度接 differentiate；普通 cx tensor graph --from 支持 gradients 请求，单元源码。（26B Linux：先前 native SDK 梯度与 actual v17 public spatial graph 9/9，组合所有梯度、重复拥有序列化、空和非法输入，草稿完成；非 GPU。)

    - [x] 功能源码：CPU Graph 多头注意力（因果或显式 mask）及 Q/K/V/mask 和 LayerNorm/RMSNorm 反向传播，梯度单元测试源码。（实际 CPU SDK 四项 unit/gradient instrumentation PASS，结合实际原生 GQA 测试；26A 草稿完成，非 GPU 或全 26.9。）

    - [x] 功能源码：真实 CPU Graph reverse-mode 增 layer_norm/rms_norm 与 multihead attention Q/K/V/mask 梯度，使用现有 accumulate、shape/axis、停止和单测源码。（实际 CPU SDK 四项 unit/gradient instrumentation PASS，结合实际原生 GQA 测试；26A 草稿完成，非 GPU 或全 26.9。）

    - [x] 功能源码：实际 CPU multihead_attention_backward 支持 Q/K/V 与可选 broadcast mask 梯度、grouped KV heads、因果/掩码排除、有限数据及预算/取消，训练单元源码。（实际 CPU SDK 3/3：shared dV 有效精度、mask/预算/取消/finite、Graph 反向及梯度插桩，草稿完成；非 GPU 或全 26.9。）

    - [x] 功能源码：SGD/AdamW、交叉熵/MSE 梯度、AdamW state 恢复及 GGUF checkpoint v1 无损逻辑 shape/dtype 载入已打通实际一次训练更新及恢复路径。（26A CPU：实际 SDK 六项训练、checkpoint/restore、梯度及真实状态回滚插桩 PASS，草稿完成；非 GPU。）

    - [x] 功能源码：原生计算图已支持 scalar loss 的反向传播、广播梯度、matmul 梯度以及梯度累积，编写了单次训练更新和 GGUF 示例源码。（实际 CPU SDK 5/5，真实 Graph 三微批、梯度精度/回滚/更新和 GGUF 示例，26A 草稿完成；非 GPU 或全章。）
- [ ] **26.10** 将 tensor 包纳入 CX/CXC 原生组件、离线安装、CUDA 配置与结构化报告；在实际应用中连接 GPUI 数据展示、cx-model 模型元数据、CX 构建图与适用的 GPU 编译器共享设备资源接口。

    - [x] 功能源码：CPU 张量前向与反向 API 支持 ReLU，计算图复用同一梯度实现。GPUI 工作台可切换到 ReLU，显示实际数据、结果列和模型元数据。Linux 前向、反向、图梯度及两项工作台用例通过。

    - [ ] 功能源码：Linux 原生 CX 的 CUDA 可选后端已接真实 RTX 4050，正常 cx tensor graph 使用 CUDA 执行矩阵乘法、激活和按轴归约。

    - [ ] 功能源码：实际由 CPS 安装的 Tensor、Model、Core、App 等组件在独立消费者执行 F32 矩阵乘法，同时通过共享设备预算协调器调用真实 CXC 分类阶段，解析真实 cx-model 报告并释放设备预算。

    - [ ] 功能源码：cx-tensor-cuda 原生可选包及真实 CUDA 张量示例、CUDA/CPU 结果用例源码；普通 C++ 示例对象已编译，GPU 运行待设备。

    - [ ] 功能源码：实际编译 96 个便携 Tensor CPU 实现源和 cx-tensor-model 桥接归档，通过 CPS 安装、独立消费者执行 F32 矩阵乘法并实际输出模型张量 JSON（shape [2,2]、strides [8,4]）。

    - [ ] 功能源码：Tensor IPC 服务可按本地应用选择真实归约算子，Cap’n Proto owning F32 标量/按轴输出与原有限额、取消和关联 ID 保持。

    - [ ] 功能源码：CX Tensor GPUI 工作台实际可选择 Sigmoid/SiLU/GELU/Tanh，后台计算捕获运算、显示真实结果与 cx-model JSON 元数据，提供 headless 和 native 测试包。

    - [x] 功能源码：Tensor 原生 GGUF 描述与编码字节数联同 CPU 梯度模块 12 项单元测试通过。

    - [x] 功能源码：真实 GGUF 加载器提供拥有的张量声明查询和编码存储字节数，复用已存在标量/量化布局计算，附原生模型加载单元源码。（26A Linux：实际 CXC SDK 原生 descriptor 单测与本地 Q4_0 18 字节编码/128 字节解码、边界和独立声明数据插桩通过；草稿完成，非完整模型或 GPU。）

    - [x] 功能源码：原生 CPP2/C++ 互操作训练示例通过 CX workspace 实际调用 F32 tensor、sigmoid logits、label-smoothed loss 和 activation backward。

    - [x] 功能源码：cx.tensor CompileDeviceBudgetCoordinator 消费 CX/CXC 公共 CompileDeviceSelection 值类型，以原生 DeviceBudget lease 协调 tensor/compile stage 显式资源请求、取消和回退，普通库及测试源码。（26A Linux：实际 CXC SDK 单元及 CPU 实际分配、资源共享/取消/回退/释放插桩通过；文档草稿完成，非物理 GPU 或实际编译阶段运行。）

    - [ ] 功能源码：自有 GPUI Tensor 示例实接 CPU matrix/sigmoid 后台计算、取消、拥有型 DataTable 与 Tensor 元数据，配套 cx-tensor-model 源码。

    - [ ] 功能源码：可选 cx-tensor-ipc / CX::TensorIPC 接现有本地 MessageStream、Cap’n Proto F32 payload 与真实 activation/softmax 计算，相关 ID、输入与输出上限和源单元。

    - [x] 功能源码：图执行 JSON 请求实际构造 Graph nodes，正常 CPU 或有 CUDA device 的真实 graph path，新增 CLI 单元源码。（26B Linux：实际 native Graph 单测与 fresh v17 CPU public spatial9/9、attention4/4、extended7/7，真实请求/梯度/错误/拥有数据插桩及草稿完成；按原项 CPU 路径验收，不宣称 GPU。）

    - [ ] 功能源码：cx-tensor 纳入 workspace 和原生构建清单，CMake CPU/可选 ggml/CUDA 入口和 cx tensor capabilities/matmul/add/mul/gguf-info CLI 已接实际实现。
- [ ] **26.11** 编写张量形状、stride/view 所有权、broadcast、算子、图执行、量化格式、GGUF、设备资源和错误行为的单元测试源码及 C++/Cpp2 示例；按实际实现记录可用 dtype、算子和后端，完整功能之后再推进性能工作。

    - [ ] 功能源码：Tensor matmul/softmax 的 Cpp2 原生包示例。

    - [x] 功能源码：原生 cx-tensor-cpp2-example 调用真实 owning Tensor、matmul 和 softmax，提供 Cpp2 工程入口。（26A Linux：真实注册 Cpp2 源使用 SDK cppfront 转译及 CXC C++29 编译运行，输出 0.268941/0.731059，独立单元和拥有数据插桩 2/2；草稿完成，完整 CX workspace 调度另验。）

    - [ ] 功能源码：已编写 13 组 CPU layout/storage/ops/reduce/matmul/half/NN/quantize/GGUF/graph/autograd 测试源码、可选 ggml/CUDA 测试和 CLI 测试源码。

参考　[ggml](https://github.com/ggml-org/ggml) · [GGUF 格式](https://github.com/ggml-org/ggml/blob/master/docs/gguf.md)。


## 27　CXC 解释执行与 REPL
- [x] 27A：LowIR copyobj 源/目标顺序修复后，真实 CXC interpreter 原始 SDK 多 TU packet 返回 i32 42 并输出 packet sum = 42，源对象保持和真正未初始化拒绝实际通过（CXC `interpreter_copy_object_cli.py`、27A 草稿）；此前 packet 错误已修复，不代表全部运行时。
- [x] 27B：恢复后的当前 CXC 与真实兼容 REPL companion 脚本选项归属、JSONL、空实参/特殊文件名、结构化错误/后续 cell 恢复实际测试通过（CXC `repl_input_boundary_cli.py`、27B 草稿）；实际 native interpreter 答案、多 TU 和 driver REPL 三例通过，SDK packet 仍有未初始化读错误。

目标　为 CXC/CX 引入明确的解释语言模式，直接执行受支持的有类型语法树或 IR/字节码，并提供持久的交互式 REPL。复用 CXC 语言、类型、Strict、Cpp2 源映射和自有运行库，按语言构造及宿主能力分阶段交付。

- [ ] **27.1** 建立 CXC 的 interpret/compile 执行模式及能力声明，纳入 cx run/eval、CXC CLI 与项目配置。解释模式拥有独立执行入口、结构化错误和显式的支持范围。

    - [ ] 功能源码：cx run --mode interpret 及项目 [execution] 配置实际进入 CXC 原生 LowIR 解释器，支持 entry/cwd/resource budget 和 CLI 显式覆盖。

    - [ ] 功能源码：CXC --interpret / --mode=interpret 已接原生前端 LowIR 输出和真实解释器；CX eval / repl 的解释模式分支直接启动 cxc-repl，并接入独立组件入口。
- [ ] **27.2** 在 CXC 实际有类型语义或 IR 上实现首批解释器：数值/布尔/文本、变量、赋值、表达式、控制流、块作用域、函数调用和返回值；落实数值规则、对象表示、求值顺序、错误位置和执行资源预算。

    - [ ] 功能源码：恢复拥有型 string/std::string/auto 文本绑定、文本拼接及 byte index，同现有标量表达式 AST 的惰性短路、函数执行预算组合。

    - [ ] 功能源码：实际 C/C++ typed scalar entry arguments 传到 Engine.run(entry,args)，普通 C 缺省C23 native lowering，整数/布尔/有限浮点按实际类型和预算返回。

    - [ ] 功能源码：实际有类型 LowIR 的整数/浮点/布尔、表达式、局部内存、phi、分支、switch、直接调用、返回、执行预算与结构化错误已实现。
- [ ] **27.3** 推进拥有与借用、构造/析构、RAII、异常、容器、引用、模板及 constexpr 的可解释子集。解释执行复用编译器语义与 Strict 规则，按构造明确诊断和限制。

    - [x] 功能源码：CXC REPL 支持显式类型的标量空花括号、单元素直接与复制列表初始化、别名、只读绑定及局部整型 constexpr。窄化失败时保留原会话，普通赋值沿用已有转换。常量、局部数组及引用用例通过。

    - [ ] 功能源码：CXC REPL 可执行普通单字节字符字面量、十六进制与八进制转义以及字符算术。实际 --eval 和 stdin 脚本测试覆盖引用转义、字符变量与函数、错误诊断。

    - [ ] 功能源码：REPL 函数内 const 左值引用绑定标量临时值、函数返回值和必要转换，作用域内延长寿命并保持已有同类左值别名；解释器 14/14。

    - [x] 功能源码：解释器函数支持尾部常量标量默认参数，声明时解析和类型转换，调用时补齐缺省值，函数签名显示默认值；拒绝缺失必需参数、非尾部默认值及不支持的名称引用。解释模块普通单元测试实际 13/13。

    - [x] 功能源码：REPL 函数真实作用域拥有的固定标量数组，常量 extent、braced 初始化与逐元素生存期、复合赋值和前缀/后缀更新、递归隔离、shadow、只读、错误与有限初始化预算，REPL 模块 12/12。

    - [ ] 功能源码：持久 REPL 支持明确标量类型的固定拥有数组、空/部分花括号初始化、未初始化与边界错误、const、复合更新、惰性下标及函数只读全局数组访问。

    - [ ] 功能源码：CXC REPL 函数体支持 const/auto 标量、局部和参数左值引用、嵌套遮蔽后的共享拥有值、循环/条件作用域、未初始化读错误及只读限制。

    - [ ] 功能源码：CXC REPL 已支持持久标量左值引用及 const/auto 引用，多个引用共享拥有变量，类型、只读约束、错误回滚、函数读取与 reset 生命周期由真实会话处理。

    - [ ] 功能源码：解释器 REPL 支持 const/constexpr 标量及 auto 绑定、常量限制、带文本的 static_assert、错误回滚与持续会话状态。

    - [ ] 功能源码：REPL 源语言 switch/case/default 执行，支持编译期标签、fallthrough、嵌套 break/continue 和 return、标签冲突诊断及会话预算。

    - [ ] 功能源码：CXC 实际解释器内存值、无符号 64 位排序与查找、浮点边界及原生字符串运行结果处理。

    - [ ] 功能源码：解释器数学分类、签名差值和符号零、调用者自有内存的字符串视图操作，以及 REPL 参数/历史/类型显示已进入原生源集和集成测试源码。

    - [ ] 功能源码：解释器真实 4/8 字节 guard acquire/release/abort、函数局部静态初始化失败重试、单执行线程 atexit LIFO、退出期对象与流寿命；对应 SDK normal static-session 与源单测。

    - [ ] 功能源码：解释执行 typed indirect call 使用实际 LowIR signature ABI 和本地已解析函数符号，复用 call/EH/budget；基本原生 new/delete 按 HeapAllocations 管理并保留自有 replacement body。

    - [ ] 功能源码：自有 interpreter 支持 public 非虚单/多继承上的无歧义 catch 类型匹配、Base& 调整视图与完整异常对象析构及 rethrow。

    - [ ] 功能源码：普通 C++ LowIR 解释 Engine 接动态 handler stack、自有 __cxa 异常对象/catch/rethrow/resume、RAII cleanup 和部分构造逆序析构，包含精确 typed RTTI、catch-all、异常逃出 noexcept、未捕获结构化结果；CXC SDK 与 CX run --mode interpret 的实际源位置和正常入口、单元/项目测试源码已登记。

    - [x] 功能源码：解释器实际 C heap realloc 复用 Memory 拥有型对象，保留已初始化字节和完整符号指针单元，失败保留原对象、成功释放旧地址，实际外部调用用例源码。

    - [ ] 功能源码：解释器真实 owned Memory malloc/calloc/free 入口，堆对象归属、预算返回 null、零初始化、游离地址拒绝和 run/fini 后清理；功能与实际 LowIR 单元源码。

    - [ ] 功能源码：实际解释器 Frame 已接 opaque StackMark/StackStorage、LowIR stack 分配/恢复和受支持对象复制、指针比较；Engine 受控数学及符号内存字符串函数接线，配套单测源码。

    - [ ] 功能源码：解释器已复用 LowIR 原生全局数据布局，创建拥有全局对象与符号指针、调用有类型 startup/finalizer 表，解释器内存限制与对象资源释放进入执行路径。
    - [x] 功能源码与单元测试：REPL 在函数体和嵌套块中编译时检查 static_assert，覆盖常量表达式、消息格式、失败断言、运行时参数拒绝，以及失败函数声明不替换既有函数。repl_constant_bindings_unit 定向测试通过。

    - [x] 功能源码与单元测试：REPL 函数体后续 static_assert 可读取此前声明的 constexpr 局部整型；嵌套块按词法作用域遮蔽，运行时局部变量被拒绝。repl_constant_bindings_unit 定向测试通过。

- [ ] **27.4** 接入普通 C/C++、内建 Cpp2、命名模块及 import std；保留用户源位置、类型/约束事实和已声明的 CXC 版本/提案能力，分别推进 C++23/26/29 的解释范围。

    - [x] 功能源码与定向测试：CXC REPL 支持普通窄字符 C++ 原始字符串，词法、相邻字面量解码和跨行脚本分段贯通；Linux 自有 REPL 重新构建，单元与实际 --eval/--script 用例通过。


    - [ ] 功能源码：真实 CXC 自有 Cpp2 翻译器编译生成物与物理源映射，由原生 CXC 语义事实及解释器消费；新 SDK 标量支持 profile 的 int in 参数保留 const 值语义，实际 square(7) 返回 49。

    - [x] 功能源码：完整 native CXC 驱动实际从普通 C++29 与 C23 源码降低为 LowIR，并通过同目录自有解释组件执行；C++ 局部数组/引用及 C argv 实际源程序测试通过。

    - [ ] 功能源码：C++ 形式的标量函数默认参数子集已接入 REPL 真实声明和调用，复用原有表达式语义以及函数调用预算。

    - [ ] 功能源码：SDK 另接 inverse hyperbolic、explicit copy、ranges enumerate/chunk_by/stride、expected monadic、UTF8 scalar conversion、lexical filesystem、ilogb 真实头/模块与 runner。

    - [ ] 功能源码：SDK 接入自有双曲函数、log10、roundeven、C/C++ 字符串复制、文件树复制和删除、ranges zip/slide fallback 和 mdspan strided slice，含标准头/模块入口及单元测试源码。

    - [ ] 功能源码：真实 CXC parser 消费模块语法并产生 typed unsupported issue（精确模块种类和用户源位置）；CX 正常入口可把模块接口 TU 传入 native 前端，登记源测试。

    - [ ] 功能源码：普通 .c standalone/单源项目已通过真实 CXC C frontend 与 LowIR interpreter，消费 native C 标准及前端配置，新增 C/C++ 与项目 fixtures/单元源码。

    - [ ] 功能源码：cx run --mode interpret 的普通 .cpp2 输入已接内建 Cppfront 翻译、原有 Strict 路径及 native interpreter，追加 CLI 与执行入口测试源码。
- [ ] **27.5** 交付真正持续会话的 cx repl / cxc repl：多行输入、表达式求值、变量/函数/类型声明、会话状态、对象生命周期、取消、中断、历史与 reset。受支持的代码在会话解释环境中执行，编译式交互入口按显式模式保留。

    - [ ] 功能源码：REPL 持有真实函数原始声明与局部类型，新增 :describe、:history-search JSON/text 正常命令和单元测试源码。

    - [ ] 功能源码：REPL 正式 :bookmark/:bookmarks/:restore 拥有会话历史回放计划与 JSON 输出，原生命令及单测源码。

    - [ ] 功能源码：会话恢复文本、成功/失败历史、reset，并接 using 标量类型别名、alias chain、函数入参与局部声明；持久循环状态继续可用。

    - [ ] 功能源码：持续 REPL 标量 identifier 支持复合赋值和语句级 ++/--、for step，真实类型转换与出错状态保留，Session 单元源码。

    - [ ] 功能源码：实际 REPL 函数体进一步支持 scoped for(init;condition;step) 与 do-while 循环、continue 更新和 break/return 控制传播，循环预算及 Session 用例源码。

    - [ ] 功能源码：持续 REPL 函数体新增真实 while/break/continue、嵌套 lexical scope 及现有 statement budget 约束，配套实际 Session 控制流单元源码。

    - [ ] 功能源码：持久 REPL scalar 函数新增多语句 block、词法局部、赋值、if/else、return 和共享执行预算，新增测试源码与解释组件入口。

    - [ ] 功能源码：持久 REPL 增加脚本分段、多语句、拥有文本值声明与操作的源码入口，以及会话单测源码。

    - [ ] 功能源码：持久 REPL Session 已实现标量类型与 auto 声明、重新赋值、表达式、标量函数、递归预算、会话 reset 和变量/函数查询状态。
- [ ] **27.6** 提供脚本文件、片段、stdin、参数和结果输出；接入 CX Core、自有标准库和受声明的宿主 I/O/运行时服务，明确资源预算和可恢复错误。外部库/FFI 按能力与目标 ABI 分阶段支持。

    - [x] 功能源码与定向测试：CXC REPL 脚本分段器将跨行原始字符串作为完整输入处理，保留其中分号、引号、注释符、源位置及逐字节分块输入；分段器四项单元通过。


    - [x] 功能源码与定向测试：CXC REPL 文本结果显示在十六进制转义后遇到十六进制字符时输出相邻字符串字面量，避免重新解析时吞并字符；覆盖控制字节、普通字符和全部字节往返，定向单元通过。


    - [ ] 功能源码：REPL 脚本区分函数体和含调用表达式的花括号初始化，真实 stdin 用例覆盖多条声明、局部常量和窄化错误。

    - [x] 功能源码：Windows 原生 UCRT 构建的 cxc-repl 通过二进制与分组数字、普通字符、转义和 stdin 脚本测试。

    - [x] 功能源码：CXC REPL 支持二进制字面量与 C++ 数字分隔符，在 --eval、stdin 脚本和分段读取中保留正确的数值与源区间。实际运行通过三个单元用例和命令行测试。

    - [ ] 功能源码：正常 cxc --interpret --json 与已安装 sibling cxc-interpreter；C owned argv 与整数返回、cxc repl --script 默认参数求值实际贯通。

    - [x] 功能源码：REPL 文件脚本 -- 参数，拥有的 argv/只读 argc、空参数和空格，text 字节索引及数组 .size，脚本 reset 保留参数，REPL 模块 11/11。

    - [ ] 功能源码：REPL 正常 :vars、:binding、补全和 capability 接入拥有数组；CLI 与会话源增加实际单元用例。

    - [ ] 功能源码：原生独立 REPL switch 单元测试与正常 make 目标。

    - [ ] 功能源码：CXC 解释引擎、REPL 及宿主字符串数学调用的独立原生单元测试入口。

    - [ ] 功能源码：SDK <cx/interpreter_stream.hpp> 的拥有型内存流接口、源文件归属的 JSON 诊断和对应单测源码。

    - [ ] 功能源码：CXC workspace 实际解释项目 cxc-interpreter-packet，使用两份 C TU 与 SDK owning memory stream 处理长度及 payload，并提供 bounded caller stdin 入口。

    - [ ] 功能源码：CXC 正常解释执行扩展 erf/erfc/gamma、nextafter/fdim、宽字符 C locale、宽字符串 bounded copy/search 与 wcstof/wcstod endptr（含单元测试源码）。

    - [ ] 功能源码：解释器与 REPL 实际接入双曲/对数、宽数值调用及 SDK 类型签名（含单元测试源码）。

    - [ ] 功能源码：解释器正式 Engine 增加 rounding/trig、case-insensitive string、wmem 系列、strtoimax/strtoumax 的符号内存/目标值调用及源码测试。

    - [ ] 功能源码：解释器增加符号内存宽字符 wcslen/wcscmp/wcschr/wcscpy 以及显式 cx_write_bytes/cx_write_string 宿主输出，定宽代码单元、边界、输入输出资源预算及普通调用接线；配单测源码。

    - [ ] 功能源码：CXC 解释器正常 typed LowIR 外部函数已增加二元浮点数学、浮点分类、指数拆分/缩放、符号内存 UTF-8 解码/编码/NUL 查询、定宽整数数组排序/二分搜索与对应单测源码。

    - [ ] 功能源码：正常 LowIR 外部调用新增 strtof/strtod/atof、memchr/memrchr/memmem/memccpy、strtok_r/strsep、strdup/strndup、strcoll/strxfrm、abs/labs/llabs、有界 sscanf 与显式 cx_read_line，符号内存和 ABI 宽度接线及对应单元源码。

    - [ ] 功能源码：解释器普通外部调用支持符号内存字符串搜索、拼接、ASCII ctype、目标 ABI 整数解析及有界 printf/snprintf，登记各单元测试源码。

    - [ ] 功能源码：标准 main(int,char**) 解释入口在真实 interpreter Memory 中建立可写 NUL 字符串和目标宽度 argv 指针数组，以末尾空指针及原预算管理，成功/失败/重复调用释放；CX --argv/--argv0与CXC component调用链和功能单元源码。

    - [ ] 功能源码：支持 cxc-interpreter 显式本地输入、REPL stdin/脚本、putchar/puts/getchar 受控宿主回调与解释器内部 memcpy/memmove/memset/memcmp/strlen；JSON 输出单独承载程序输出。
- [ ] **27.7** 统一终端与机器接口，提供 REPL 输入/输出、值显示、变量及作用域查询、结构化诊断、源位置和会话取消；按需接入 CXLSP、TSP、CXDBG/CXDAP 与 GPUI。

    - [ ] 功能源码：持续 REPL 增加 :complete [text] 和 JSON completion 事件，使用当前变量/文本/函数/类型及关键字快照产生带替换字节范围的候选；登记单测源码。

    - [ ] 功能源码：正常 REPL Console 的人类/JSONL 文本结果、:vars、:types、:history、reset 和脚本 stdin，新增真实 Console 单元测试源码。

    - [ ] 功能源码：持久 Session 具备有界历史、:history 前缀查询、变量/函数状态、JSONL 和 structured error，实际 CLI 能消费这些会话行为。
- [ ] **27.8** 编写表达式与控制流、类型转换、函数、作用域、异常与析构、Strict 拒绝语义、持续会话和取消的单元测试源码，提供 C++/Cpp2 交互示例与离线使用说明。

    - [ ] 功能源码：已编写解释器及 REPL 18 个 C++ 单元源码入口、LowIR/C++/REPL fixtures、CX/CXC CLI 测试源码、解释项目配置示例及文档。
- [ ] **27.9** 将解释模式及 REPL 原生组件纳入 CX/CXC 自身开发使用、安装和目标配置，按实际能力记录解释与编译模式的语义覆盖。功能完成后再扩展复杂运行时互操作及可选执行后端。

    - [ ] 功能源码：Linux CPS 实际安装 cxc、cxc-interpreter 和 cxc-repl，安装目录中正常解释入口可找到同目录运行组件，解释与 REPL 已分别实际运行。

    - [ ] 功能源码：Linux 原生 CXC、cxc-interpreter、cxc-repl 已链接，正常 C/C++ 解释入口和脚本 REPL 实际通过。

    - [ ] 功能源码：实际原生 CXC、解释器和 REPL 经 CPS 一起安装，安装后的普通 cxc --interpret 与 cxc repl 路径实际执行 C++29、C23 与脚本。

    - [x] 功能源码：实际 CXC 原生产品及自有解释器、REPL 组件完整本地构建与联合执行；普通 CLI 模块编译测试 14/14。

    - [ ] 功能源码：更新后的 cxc-repl 通过 CPS 真实安装，默认参数实际脚本输出 22 和 6，安装运行成功。

    - [ ] 功能源码：CXC SDK cxc-repl 原生 manifest 及 CPS 可执行工具实际安装，安装后的解释程序运行数组及 argv 脚本。

    - [ ] 功能源码：自有 cxc-repl SDK 清单补齐全部现有 REPL 命令/补全/历史源及数组运行时；真实原生可执行组件经 CPS 安装并执行自身脚本与 JSONL 值查询。

    - [x] 功能源码：cxc interpreter/REPL 的原生 workspace 工具通过实际 CPS 描述符纳入按配置可重定位离线工具交付。

    - [ ] 功能源码：新增原生解释器与 REPL 集成单元目标，直接消费 LowIR 文本解析、执行引擎和会话源码。

    - [ ] 功能源码：解释执行真实 C 回调表、C++ 虚调用、回调异常和 basic new/delete、两 C TU 及自有 freestanding std::function 的 native workspace/单测源码。

    - [ ] 功能源码：真实两个 C++ 翻译单元的自有 SDK interpreter 示例和使用显式 cppfront 的 CPP2/C++ 互操作 workspace、异常对象与构造失败清理源码场景。

    - [ ] 功能源码：新增 cx-native-interpreter-example 普通 workspace 两 TU CPP 解释项目的源码及清单。

    - [ ] 功能源码：解释器结构化 module phase 原因、后续 TU 失败、源位置信息及 SDK 项目消费的 native/CLI/CX 单元测试源码已写入。

    - [ ] 功能源码：CXC dev/interpreter.mk、native cxc-interpreter 和 cxc-repl 组件，以及 SDK workspace 原生应用清单已写入。

## 28　CX 原生 Common Package Specification（CPS）
- [x] 28A：CPS owning graph tree fallback package:component@config 身份区分 Debug/Release，unqualified 不猜测、重复 exact 拒绝、显式 ID 原样，实际 host 四组测试（28A草稿）。
- [x] 28B：CPS install plan/manifest 路径坐标规范化和无效路径拒绝，实际 Linux C++23 2 正、40 无效路径与规范化重复拒绝（28B草稿和 focused test）；仅纯规划，未执行文件安装。
- [x] 28B/04B：真实 v9 native C++29 producer archive artifactReport 实际安装临时 prefix+公开头，私有不复制，迁移 prefix & producer 后 offline usage 解析并真实 locked consumer link/run 输出42；workflow metadata/28B/04B草稿通过，非外部安装/发布。
- [x] 28B/04B：真实 v9 C++29 Front/Back archive CPS link_requires 安装迁移后严格 link order libfront.a→libback.a，Front include 暴露/Back 不泄漏，真实 locked consumer __has_include 控制并运行42；workflow metadata与草稿通过，非完整 ABI 或外部安装。
- [x] 28A/04B：真实 v9 本地 CPS Versioned 1.2/1.5 prefix precedence，reorder stale lock 拒绝后显式 lock、exact1.5 bypass、缺版本拒绝；实际 C++29 输出12/15/15及未选 component header 不可见，workflow metadata/草稿通过，无外部安装。
- [x] 28A/04B：真实 v9 local CPS 对同版本有效异构 ARM descriptor 跳过、AMD64/LINUX 选中实际输出42；畸形 kernel/缺 vendor 仍明确拒绝，锁恢复 usable，workflow metadata/草稿通过；无 ARM 实机或外部安装。
- [x] 28B/04B：真实 v10 本地 CPS exact config 消费 Debug13/Release29、header/define guard 及 alternate include 隔离；locked config切换 typed retained-selection拒绝/不可用 config 无 fallback，既有 lock usable；actual CLI/metadata/草稿通过，非外部安装。
- [x] 28A/01B：CPS catalog selected configuration component attrs 与 registry 同源，Debug replace/inherit、Release clear/replace，原 variant.cps 不改，真实 SDK C++29 七 production TU/fixture 两 config+invalid controls通过，28A草稿；metadata-only非 artifact consumption。
- [x] 28A：真实新链接 v11 CPS catalog selected configuration CLI 1/1，Debug/Release outer dependencies 与实际 usage registry mapping 一致，28A草稿；旧 v10 negative保留，不宣称完整 CPS。
- [x] 28A/01B：local CPS usage registry/catalog identity name/version 必须精确 descriptor，compatible spelling 非 identity，partial missing 保持，actual SDK C++29 projector/parser/fixture 七负例及既有 valid controls通过，28A草稿；非授权或消费。
- [x] 28A：local catalog usage selected config/language/explicit CPS target 复用 conditional_usage evaluator，metadata-only不变；实际 SDK C++29 projector/test 四正非匹配/两负，cps_command TU真实编译，28A草稿；完整 linked CLI / transitive graph另验。
- [x] 28A：CPS local descriptor origin explicit provenance/variant identity 与真实 descriptor spelling精确一致，同名同版本跨 prefix拒绝、partial absent保留，不开额外路径；实际 SDK C++29 projector/test1正6负及 prior fixture通过，28A草稿，非消费授权。
- [x] 28A：package-only CPS 默认组件全部具备配置才选择，合法顺序、缺项跳过与畸形诊断、已选不切换；实际 SDK 2正3负通过，28A草稿，非全局求解。
- [x] 28A：已选 CPS package 版本/组件约束冲突诊断精确 requester/version/range，overlap 同版本、disjoint/缺组件/畸形表达式真实 SDK 1正3负通过，28A草稿，非全局回溯。
- [x] 28A：首次候选选择明确 component/config，缺项跳过、保留首个类型错误、畸形/歧义不隐藏、已选包不切换；实际 SDK C++29 4正4负通过，28A草稿，非全局求解/新 linked CLI。
- [x] 28A：CPS package default_components/configurations 拒绝重复/空/错型名称，valid unique order/raw 与 absent/null/empty 保留；actual SDK C++29 parser+focused fixture 2正8负通过，28A草稿；新 linked CLI 未验。
- [x] 28A：supported component inline CPS configuration map/name/type shape validation，未知 raw 扩展保留，direct type override拒绝；实际 SDK C++29 新 fixture 正负及原 cps_requirement_schema 2/2执行通过，补 CMake 注册（未宣称 CMake执行），28A草稿。
- [x] 28A：CPS plain nonexact compat lower>declared上限或 malformed lower typed invalid-compat-version，正常 exact/unconstrained/custom unaffected；真实 SDK C++29 5负6控制通过，28A草稿。
- [x] 28A：CPS resolver configuration-qualified active cycle path package:component@config，排除无环 prefix，同 component 不同 config 无回边保持 acyclic；real SDK C++29 resolver closure 两正两循环诊断通过，28A草稿，非新 linked CLI/安装。
- [x] 28A：CPS 平台 descriptor 形状先完整验证，普通不匹配不遮蔽后续非法字段，实际 GNU C++23 3 正5负（28A草稿、cps platform shape fixture）；非实际跨平台验收。
- [x] 28A：CPS package requires 解析校验非空名/null或object、可选 version string/null、components 非空字符串 array/null，保留扩展并拒绝未选中的畸形声明；实际 host parser 正反测试通过（`tests/cps_requirement_schema.cpp`、28A 草稿），非完整 CPS conformance。
- [x] 28B：CPS 安装 manifest 路径按普通目录/文件及相对坐标处理，合法读、非法坐标、缺失/非普通文件及 fixture 内链接拒绝 10 项实际 host C++23 断言通过（`tests/cps_installed_manifest_path.cpp`，`docs/drafts/28B.md`）；非原子预检，不代表 Windows/CLI 联合验收。

- [x] 28B CPS public file 缺失错误输出声明根目录内确切相对叶路径（含缺 ancestor），并保持 escape/symlink 拒绝与不泄露其他路径；实现、`tests/cps_native_file_delivery.cpp`、[28B 草稿](docs/drafts/28B.md) 齐备后实际两个单元 C++23 host PASS。最新真实 host `tests/cps_header_install_cli.py` 3/3 同样通过，包括具体相对缺叶路径和无绝对根、实际离线 relocated consumer；[28B 草稿](docs/drafts/28B.md) 已记验收。

- [x] 真实新 CX 本地 CPS dependency Git/CPS 分派修复；实际 CPS CLI 四例通过，覆盖组件选择/配置、声明库缺失拒绝、头文件用户 C++ build/check/run 及锁定配置冲突。


目标　让 CX 原生读取、解析、消费和导出 [Common Package Specification](https://cps-org.github.io/cps/) 所定义的 `.cps` 软件包接口。将 CX/CXC 自身及用户项目的可消费产物接入统一的开放包描述，扩大与 CMake、Conan 和其他 CPS 消费工具的互操作。CPS 包接口与 cx.toml 源码构建模型、CX 依赖锁及 cx-index 来源模型分别承担各自的职责。

- [ ] **28.1** 实现原生 CPS JSON 读取与写出、版本能力模型和结构化诊断，覆盖包名称、version/compat_version/version_schema、平台、默认组件、interface/archive/dylib/module/executable 等组件类型及扩展字段。

    - [ ] 功能源码：已建立自有 CPS Package/Component/Usage/Resolution，原生 JSON parser 与 package export 使用标准包字段、组件类型和实际结构化错误。
- [ ] **28.2** 实现规范的包搜索、显式 CPS 路径、安装前缀推导、`@prefix@` 可重定位路径、基础文件和附录、按配置文件的合并及组件选择；支持 Linux 与 Windows 的适用目录布局。

    - [ ] 功能源码：原生 CPS prefix/cps_path 推导、路径展开、显式目录搜索、附录与配置文件合并和组件配置选择已接 load_package。
- [ ] **28.3** 实现 CPS 依赖和组件解析，覆盖包版本约束、兼容版本、配置选择、跨包组件、传递依赖、link-only 需求、链接顺序、依赖循环与明确的缺失原因。接入第 01 项统一解析及离线选择。

    - [ ] 功能源码：正常 CPS graph 命令输出解析后的组件与跨包依赖图。

    - [ ] 功能源码：组件/包版本与平台选择、requires/compile_requires/link_requires/dyld_requires 传播、缺失/循环与依赖拓扑链接顺序已实现。
- [ ] **28.4** 将 CPS 包消费纳入 `cx.toml` 的依赖与工具链配置、已安装包搜索路径、CX 锁及构建图。让 `cx build/check/run` 使用已解析的组件包含目录、宏、编译/链接选项、库及工具产物，声明本地材料和目标配置的身份。

    - [ ] 功能源码：cx cps installed-component 与 offline-usage 已进入正常 CLI 选择，实际安装材料与编译/运行 usage 可在显式本地前缀消费，源测试已登记。

    - [ ] 功能源码：CPS 消费经真实 resolver 提供配置化、多组件、Windows import library 和运行时产物的 usage，完整声明来源映射。

    - [ ] 功能源码：CPS runtime-stage/stage 显式目的地的本地运行时材料复制与 replace、路径规划和单测源码。

    - [ ] 功能源码：cx.toml 显式 cps dependency 已进入普通 Plan、installedCps 节点、锁记录及原生 build/check/run 的包含、宏、链接和 runtime 材料消费。
- [ ] **28.5** 完成 CXC、GNU、MSVC 等原生后端的 CPS 接口映射，保留目标架构、C/C++ ABI、运行库、Debug/Release、static/shared、PDB/导入库及 C++ 模块材料的适用条件，逐步扩展 CPS 表达的编译器/链接器特性和文件集。
    - [x] `tests/cps_header_install_cli.py` 与 [28B 草稿](docs/drafts/28B.md) 就绪后真实 Linux CX/CXC 3/3 通过：两个 header-only CPS package 明确安装 public files、private 不复制；迁移实际 prefix，离线 usage 与 relocated include dirs，真正用户程序 area()==42；省略显式依赖 descriptor、缺失 public source 均拒绝，不产生错误 prefix。ABI/BMI/Windows 仍待验收。
    - [x] 现有 CPS conditional usage 实际 Linux host SDK：对应源码、`tests/cps_conditional_cli.py` 与 [28A 草稿](docs/drafts/28A.md) 就绪后实际 4/4；Debug/Release 选 11/22 并真实编译运行，未匹配 Windows 缺依赖跳过、匹配 Linux 缺组件和非法条件拒绝。Windows 未测；父项未完成。

    - [ ] 功能源码：正常 MSVC produced/reused named/partition IFC 交付资料进入统一 CPS 组件消费格式，保留实际编译配置和可用模块材料。


    - [ ] 功能源码：CPS runtime-plan 根据解析材料规划运行时 DLL/共享库产物布局；CMake consumer 输出真实可消费的 CMake 材料。

    - [ ] 功能源码：正常 MSVC 项目消费 CPS 已安装 IFC 显式 named module 与传递 imports 闭包，按真实匹配 ABI/配置、依赖优先 /reference、实际 action inputs/compdb，跨工作区传播与单元/CLI 源码。

    - [ ] 功能源码：原生 CXC/GNU 与 MSVC 构建入口已接 CPS usage 与 backend argv，包含实际 Windows DLL/import library、ABI/配置字段；模块材料继续推进。
- [ ] **28.6** 从 CX 原生项目公共组件及真实构建产物报告导出 CPS，生成可重定位安装布局、接口库、静态库、动态库与工具描述、版本和依赖元数据、按配置文件及附录；接入 CX 安装、打包与离线分发。

    - [x] 功能源码：CPS 0.15 配置附录字符串身份、.cps 文件名与组合附录合并、本机材料根路径、公开头闭包进入正常 loader/install；Core/Logging 以真实 GNU C++23 便携模块产物经 API 安装并解析 Debug 依赖，独立安装目录头文件/归档编译运行通过。

    - [ ] 功能源码：原生工作区 CPS 描述符从实际 cx.toml 解析，保留 Debug/Release 位置与公共组件依赖；纯 TOML 解析同正常 ManifestProblem 诊断接口可独立链接。

    - [x] 功能源码：CPS 原生公共头、资源交付/已安装查询、工具运行闭包及组件依赖用法 6 项模块测试通过。

    - [ ] 功能源码：CPS 项目导出将公共头文件、资源组件与配置交付元数据写入安装报告；组件树使用已选配置的真实 usage 事实。

    - [ ] 功能源码：CPS 资源绑定消费正常 CX resourceStaging stage/copies，原生安装清单资源与目标/配置身份。

    - [ ] 功能源码：CPS hostTools 从真实 completed artifact report 的显式 host node/config/target 进入安装 layout 和普通 resolver Usage.tools，区分 host runtime 与目标 DLL。

    - [ ] 功能源码：原生 install-package/export-workspace 已消费 publicHeaders/publicFiles、interface-only 安装、实际配置报告 bundle 和外部已安装 runtime 关系，普通 CPS 导出入口与单元源码。

    - [ ] 功能源码：实际 MSVC successful build artifactReport 输出独立 DLL、importLibrary 与指定 program PDB，CPS export-workspace --artifacts --destination 产生 nativeLayout，install-package 分别复制 location、link_location、debugDestination 与选择配置 runtime closure，保留安装归属及源单测。

    - [ ] 功能源码：cx cps install-package 正常命令消费明确映射与真实 native artifacts，复制产物及写 split CPS descriptor/appendix 安装清单；CPS 条件 usage 在普通 resolver 依赖选择前实际生效，单元源码。

    - [ ] 功能源码：CX 项目公共组件、实际材料和配置映射产生可消费主 CPS，安装 descriptor 与 build artifact JSON 正常接线；支持 CMake IMPORTED 多配置和 relocation usage（含实际消费单元测试源码）。

    - [ ] 功能源码：CPS .pc import 从配置变量和公开 Requires 生成真实 descriptor，显式静态组件/private libs，link-usage/install-manifest/export 本地材料，以普通 CLI 装配；源码测试。

    - [ ] 功能源码：真实安装映射驱动 API、Logging、Test 及扩展的 CPS 导出，传递 native.link、模块源路径与显式模块 ABI 描述。

    - [ ] 功能源码：新增 cx cps export-workspace 批量处理显式安装映射与实际 native manifests，复用 public_components 和 export_package 写出可重定位 descriptor。

    - [ ] 功能源码：cx cps export-project/--installation 从普通 CX 公共组件与显式安装映射导出 CPS；export-split 输出独立基础及配置附录。

    - [ ] 功能源码：CPS 原生 export_package 与 artifact_export 已接实际 cx-build-artifacts/1 和调用方显式安装映射，输出标准 CPS JSON。
- [ ] **28.7** 交付 `cx cps inspect/resolve/import/export` 与机器可读的能力、解析和错误报告，CX 注册表及 cx-index 记录 CPS 材料接口、包身份、源与消费范围。提供对应的编辑器配置和项目文档。

    - [ ] 功能源码：cx cps component-tree 在真实 resolve 图生成拥有型树；cx cps pkg-config 从实际 resolved Usage 生成 .pc 内容并接普通 CLI；新增单测源码。

    - [ ] 功能源码：正常 cx cps runtime-plan/graph/cmake 命令、结构化报告、文本/JSON 文件输出、CLI 集成及单元源码。

    - [ ] 功能源码：cx cps catalog 已接本地描述符转目录记录；新增 CPS 目录、工程公共组件及配置拆分单元源码。

    - [ ] 功能源码：cx cps capabilities/inspect/resolve/import/export 实际命令入口、registry_package 转换及机器报告已写入，CX 原生/CMake 构建清单已纳入。
- [ ] **28.8** 编写 CPS JSON/版本、组件图、前缀重定位、配置合并、依赖闭包、Windows/Linux 产物映射和错误处理的单元测试源码，提供 CX ↔ CMake/Conan CPS 包的生产与消费示例。

    - [ ] 功能源码：CPS native public file sets、MSVC IFC、多配置、外部 installed runtime 与 offline usage 已接正常消费者、CMake/native 和单位测试源码；host-tool 导出 API 与源测试已登记。

    - [ ] 功能源码：已编写各 CPS 包读取/前缀/配置/版本/平台/组件/usage/resolve/export/lock/material 等单元源码、普通项目消费 fixture 和示例。
- [ ] **28.9** 将 CX/CXC 自身、自有 Core/Model/Tensor/GPUI 等原生组件纳入 CPS 导出与消费实践，按组件记录实际支持范围；CPS 成为 CX 对外提供二进制包接口的重要互操作入口。

    - [ ] 功能源码：CPS 安装的 CXC CUDA 链接组件通过三类 DLL 导出名映射和普通 C++ 展开表用例。安装后生成的 CPU 和 GPU 程序均在 Windows 实际调用 RtlLookupFunctionEntry 并返回 73。

    - [ ] 功能源码：CPS 已安装支持普通 C++ DLL 调用的 CXC 链接组件。安装入口通过三项导入 CLI 用例，CPU 和 GPU 路径生成的直接调用程序均在 Windows x64 执行成功。

    - [ ] 功能源码：已用 CPS 安装新版 cxc-gpu-stage-cuda，从安装入口重新生成具名与序号 DLL 导入产物。CPU 和 GPU 生成的序号导入 EXE 均在 Windows 实际加载测试 DLL、返回 73。

    - [ ] 功能源码：本地 CPS 前缀已安装可链接 AMD64 COFF 静态库和具名导入库的 CUDA 阶段工具。安装后的普通命令通过 CPU 与 GPU 两条符号解析路径。

    - [ ] 功能源码：通过 CPS 安装启用链接报告的 cxc-cuda；安装后的同一工具实际完成 RTX 4050 归档链接和 CPU 归档顺序测试。

    - [ ] 功能源码：CPS 本地安装实际替换 18 份工具和 SDK 材料。安装后使用显式 GCC 执行普通 cx check，独立 cxc-cuda 提供分析语义，CXTSP、CXDBG、CXDAP IPC、REPL 和 CUDA 常驻阶段均从安装位置运行。

    - [ ] 功能源码：Linux 上实际通过 `cx cps install-package --replace` 替换仍在运行的本地 CPS 程序。旧进程从原材料继续执行，再次启动已安装路径时使用新材料。

    - [ ] 功能源码：已在 CPS 本地前缀升级 CUDA CXC。安装后的编译器通过真实词法、类型查询，以及 x86-64 编译链接执行用例。

    - [ ] 功能源码：本地 CPS 前缀可单独安装带 `sm_89` 的 `cxc-cuda`、`cxc-gpu-stage-cuda` 与协议工具。安装后的 CXC CUDA 编译器通过原生 x86-64 编译链接、C++ 编辑器和 CPP2 类型查询用例。

    - [ ] 功能源码：真实 CUDA 编译阶段也已通过 Linux CPS 安装，安装位置的阶段工具生成 ELF 后可以链接并运行。

    - [ ] 功能源码：Linux x86-64 通过原生 CPS 交付 11 个真实组件，覆盖 CX 编辑调试工具、CXC、Cpp2、解释器与 REPL；安装后的 Cpp2 编译、解释与编辑工具通过。

    - [ ] 功能源码：CX 及 CXC 均已用实际二进制进行 CPS 自用交付。CXC 编译器、翻译器与公开支持头、解释器、REPL、stage 作为独立工具安装；已安装产品实际运行 ELF、Win64 COFF、C++/C23 解释与 Cpp2 源语义示例。Windows x64 GNU 交付通过，Linux 描述和安装源已接。

    - [ ] 功能源码：CX 主程序、四个协议/调试工具全部通过 CPS 真实独立安装，协议会话及安装后普通 cx cps offline-usage 可运行。

    - [ ] 功能源码：GPUI 安装后的独立 Windows 原生 MSAA 客户端实际运行选择、追加、移除和焦点操作。

    - [ ] 功能源码：CPS 安装后的独立 Tensor 与 CXC 编译阶段联合预算示例实际运行，模型 JSON 与目标设备都来自真实 CLI。

    - [x] 功能源码：包含真实 endpoint、受管 worker 的 cx-api-worker-control 独立 CPS 安装及两进程 HTTP 就绪/协作停机消费者实际运行通过。

    - [x] 功能源码：独立 CPS 安装后实际编译、运行 TLS HTTP/2 和 API HTTPS 包消费者，HTTP TLS 与 API TLS 依赖布局包含 OpenSSL。

    - [ ] 功能源码：GPUI 原生 LSP 文档会话与 cx-api 独立进程工作器两个更新后的真实静态包经 CPS 安装并独立运行成功。

    - [x] 功能源码：已编译 CxAanalyzer 公共静态库经 CPS 独立安装后使用 CXC 实际 LowIR 报告查询跨单元效果并运行成功。

    - [ ] 功能源码：cx-app 安装归档支持显式子进程环境；真实 CPS 独立消费者从安装头和静态库编译，自己启动指定环境的本地子进程并退出成功。

    - [ ] 功能源码：CXC CPU 阶段命令的 Windows CPS 工具导出、安装、解析与真实 .lib 消费执行成功；对应 Linux 工程配置源码就绪。

    - [x] 功能源码：CPS 新 GPUI 独立安装消费者使用公共 umbrella 入口和真实 LSP 诊断视图，编译及运行通过。

    - [ ] 功能源码：实际 cx-app 归档安装后由子进程应用消费，保留空参数和含空格参数、捕获 stdout/stderr 与退出码；cx-logging-async 安装消费者三条记录 FIFO 交付，accepted=delivered=3。

    - [ ] 功能源码：CXFMT、CXLINT、CxAanalyzer 三个实际本机工具独立 CPS 安装；安装后 CXFMT 格式化真实源片段，CXLINT 暴露 27 条规则，CxAanalyzer capabilities 正常响应。

    - [ ] 功能源码：cx-net、cx-http、cx-api、cx-app、cx-ipc 原生归档与 CPS 依赖/公有头导出；实际 Windows IPC、HTTP loopback 和 cx-api/OpenAPI 独立安装消费者运行。

    - [x] 功能源码：cx-test、cx-async 原生归档及 CPS 解析，安装公有头和静态归档，独立消费者实际编译运行（cx-test 两次通过及两次跳过、cx-async WorkScope 输出 42）。

    - [x] 功能源码：GPUI 实际 Windows native layout 完整归档安装并独立编译运行公共 gpui.hpp、文档页签与诊断消费者。

    - [ ] 功能源码：cx-tensor、cx-tensor-model、cx-model 和 Core 实际 CPS 安装后独立矩阵与模型消费者运行成功；实际 cxc-repl 可执行组件通过原生 CXC CPS 布局安装解析并执行固定数组脚本。

    - [ ] 功能源码：实际 cx-model 静态归档、Core 依赖和公共头经 CPS 安装，独立目录消费者使用真实 Cap’n Proto 结构编码解码（144 字节消息）。

    - [ ] 功能源码：Core Regex、Core 与 Logging 三个真实组件的 CPS 自用清单与配置附录可安装，独立消费者使用已安装公共头、静态库完成实际匹配和结构化日志。

    - [ ] 功能源码：实际 Core 和 Logging 独立静态库按 CPS 自有组件安装、解析依赖并以安装目录为唯一 CX include/link 路径编译和运行原生消费者；Linux/Windows 自用清单的 Core 公共头补齐，Model 可选桥接归属明确。

    - [ ] 功能源码：CXC 自身 cxc/cxc-interpreter/cxc-repl 的 Linux x64、Windows x64 GNU 可执行 CPS 组件描述符，基于真实 SDK native manifests 与 Debug/Release 产物位置；内部静态依赖保持私有。

    - [ ] 功能源码：Linux/Windows 自身工作区 CPS 映射扩展至 10 个实际原生 package，包含 cx-logging、cx-test、cx-async、cx-tensor-model、cx-gpui-logging 与既有组件；消费者使用真实 Tensor、GPUI、Model、日志及有界通道。

    - [ ] 功能源码：CX 原生 CPS 资源组件示例，运行时加载项目声明的主题资源并通过 Core UTF-8/GPUI AssetPack 使用。

    - [ ] 功能源码：CPS installed-resource、tool-runtime-closure 与 component-selection 正常 CLI 路径实现。

    - [ ] 功能源码：独立 CPS self-use 5 个 CX 原生包的 Windows GNU/Linux 显式 public layout、installed consumer 工作区及真实 native/MSVC 示例；源/单测已落地。

    - [ ] 功能源码：CPS 已实现原生组件交付及离线消费源码；支持 normal install-package/export-workspace 与 installed-component/offline-usage，实际发行交付仍按完整路线推进。

    - [ ] 功能源码：真实 native 项目图与 MSVC 产物 joint CPS workspace 导出直接作为 install-package 安装输入，普通 CPS consumer 保留 ABI/CRT/目标身份和可重定位 layout；源单元。

    - [ ] 功能源码：cx-api-logging 扩展纳入真实 CPS 安装映射及公共消费示例，API/Logging/Test 依赖闭包扩至 20 个组件，新增对应原生存档链接测试源码。

    - [ ] 功能源码：API/Logging/Test 及其公共依赖闭包的 Linux CPS 安装映射、普通消费示例和 CPS 解析/解析依赖/原生参数单元测试源码。

    - [ ] 功能源码：Core/Model/Tensor/GPUI 实际公开组件已提供 Linux/Windows-GNU 安装映射、Workspace CPS 批量导出与真实头 API 消费例及单元测试源码。

参考　[CPS 规范](https://cps-org.github.io/cps/) · [组件规范](https://cps-org.github.io/cps/components.html) · [配置合并](https://cps-org.github.io/cps/configurations.html) · [CMake 4.3 CPS 支持](https://cmake.org/cmake/help/v4.3/release/4.3.html) · [Conan CPS 集成](https://docs.conan.io/2/integrations/cps.html)。

## 29　CX IPC：原生进程间通信（Interprocess Communication）
- [x] 29A：RequestState.cancel_pending 批量取消待处理请求按发出 ID 顺序，已完 reply/预算保留、late/repeat/closed 语义，实际 host（tests/ipc_request_state.cpp、29A草稿）；非 transport I/O。
- [x] 29B：in-memory notification payload 二进制拥有型独立副本，原始/首订阅者修改不影响后订阅者，非法帧不消耗队列和发布序号，实际 host C++23（tests/ipc_frame_subscription.cpp、29B草稿）；非跨进程/网络验收。
- [x] 29B：RequestState 请求无效 format 在分配 ID/slot 前拒绝，回复非法 format 返回追加的 typed invalid_format、不消耗 pending 或预算，后续合法不同格式 error 仍接受；实际 host C++23 测试通过（`tests/ipc_request_format.cpp`、29B 草稿），非 socket/Windows/typed RPC 验收。

- [x] 实际新 CX cx-native-ipc-frame-tests：原生 wire roundtrip、fragment/coalescing、truncation/reset、sticky malformed、limits 与 request completion/cancel/limits 共 8 个 registry 用例通过；以 move-only Buffer/Frame 的明确 clone/bytes 合同测试。

- [x] IPC FrameDecoder 每次 push 上限只计完整产出的帧，允许下一帧已收到 header 及部分 payload 后在下一 push 完成；两帧均完整且超上限仍拒绝。实际原生定向测试通过。
- [x] 29A：CXIP 27 字节帧全部 28 种切分、输入缓冲修改/清空后独立所有权及空 payload 限制实际 host C++23 测试通过（`tests/ipc_frame_limits.cpp`，`docs/drafts/29A.md`）。

目标　为 CX Core 提供自有按需原生 IPC 组件 `cx-ipc` / `cx.ipc`，使普通 C/C++/Cpp2 应用、CX/CXC 的常驻服务、GPUI、CXLSP/CXDAP/CXDBG 和模型服务可以在显式创建或获准连接的本地端点之间交换消息与数据。复用 Core 的拥有、借用、Result、任务、取消及流式 I/O 契约。

- [ ] **29.1** 定义跨平台本地端点、Connection/Listener、匿名管道及错误接口，提供头文件、模块、原生包、CMake 按需链接和能力报告，明确各传输的阻塞、半关闭、拥有与借用语义。

    - [ ] 功能源码：恢复并合入完整 Linux/Windows Connection/Listener、Peer、same_user、deadline 接口和实际半关闭能力声明。

    - [ ] 功能源码：Core IPC umbrella/module、native cx-ipc/cx-ipc-async 与 cx ipc capabilities 公布命名管道、Unix socket、同步与消息能力。

    - [ ] 功能源码：新增 cx ipc capabilities 的本机传输、共享映射、同步、JSON/capnp 及协议能力结构化报告入口。

    - [ ] 功能源码：cx-ipc 原生静态包、cx.ipc 模块、CX::IPC/CX::IPCModel CMake 入口、Endpoint/Connection/Listener/Error、共享内存与帧公共头已写入。
- [ ] **29.2** 实现 Linux x64 Unix domain socket 与 Windows x64 named pipe 的本地监听、连接、接收、读写、断开和清理；先交付可靠字节流，处理消息拆分、多个连接、端点占用及部分 I/O，按平台声明可用特性。

    - [ ] 功能源码：实际 AF_UNIX shutdown(SHUT_WR) 保留读方向，Windows named pipe 返回明确 unsupported；完整平台有界读/写/接受与 owning 生命周期保留，真实本地半关闭单元源码。

    - [ ] 功能源码：Linux local Unix socket 新增实际 shutdown_write 半关闭，另一方向继续读、双平台 capability 与源单测登记。

    - [ ] 功能源码：Linux AF_UNIX 与 Windows named pipe 的监听、连接、归属、字节流短读短写、EOF 与 RAII 资源释放源码及双平台测试源码已接原生包。
- [ ] **29.3** 实现有界消息帧和增量解码、请求/响应身份、顺序、取消及错误；提供 JSON/Cap’n Proto 自有模型适配，与公开 LSP、TSP、DAP 等协议的原有消息封装相容。

    - [x] 功能源码与定向测试：IPC RequestBatch 共享多路连接时保留批次外请求的完成通知，按到达顺序返回其 ID，响应仍由调用方从原连接取出；真实本地 socket 乱序单元通过。


    - [ ] 功能源码：自有 capnp 模型绑定的 IPC event codec 可直接供 SharedEventStream 使用，传入消息预算且拥有解码值（含单元测试源码）。

    - [ ] 功能源码：IPC RequestMultiplexer 实际复用 Connection/MessageStream/RequestState，支持并发在途请求、乱序回复、通知、取消与资源释放；Windows/Linux 本地连接单测源码。

    - [ ] 功能源码：原生 RequestClient 的持久本地消息关联、取消/out-of-order reply/通知与 FrameService 的实际顺序 handler/错误分派，拥有消息和截止边界；单元源码。
    - [x] 29B：RequestState 聚合响应预算、拒绝后 pending/retained 保持、take 释放预算后 retry、已完成取消拒绝及 late response/close 所有权实际 host C++23 测试通过（`tests/ipc_request_state.cpp`，`docs/drafts/29B.md`）；真实传输/RPC 未覆盖。

    - [ ] 功能源码：Cap’n Proto 本机应用层新增多 method registry 与真实 CXIP framing 里显式 interface/method envelope，逐请求 identity/deadline 和源码测试。

    - [ ] 功能源码：CXIP v1 增量有界 FrameDecoder、MessageStream、RequestState 请求身份与取消，以及 JSON/Cap’n Proto typed model 适配源码与单元源码已落地。
- [ ] **29.4** 提供具名共享内存、明确大小与只读/读写映射、创建/打开/关闭及所有者清理，复用 Core Buffer/View；处理空区间、跨进程资源生命周期、权限和失败释放。

    - [ ] 功能源码：Linux 实测通过自有具名共享内存的创建、只读／读写打开、数据交换与资源清理。

    - [ ] 功能源码：SharedMailbox 组合真实具名 SharedRecord 和自动重置事件，提供最新共享记录通知合并、拥有快照、generation、超时与停止；公开模块和 Linux/Windows 本地单测源码。

    - [ ] 功能源码：Linux shm_open/mmap 与 Windows 具名 CreateFileMapping/MapViewOfFile 的 owning SharedMemory、显式长度及访问模式源码与双平台单元源码已写入。
- [ ] **29.5** 提供适用平台的跨进程同步原语（事件/信号量/互斥）、超时、取消与有界生产者/消费者队列；明确共享数据布局、发布和持有规则，必要时以平台同步原语承担线程/进程安全。

    - [ ] 功能源码：Linux 实测通过命名事件和互斥量；互斥覆盖当前线程通过另一句柄争用、取消与独立进程持锁退出恢复。

    - [ ] 功能源码：拥有型本地具名事件等待集合可组合多个 IPC 通知源、超时与取消，导出正常 IPC 包并编写单元测试源码。

    - [ ] 功能源码：新 NamedLatch 与 SharedRecord 复用同用户 named mutex/event/shared memory，跨进程倒计数与版本化 latest-value owning snapshot，实际资源和单元源码。

    - [ ] 功能源码：多槽 MessageQueue 真正 owning 共享映射、两角色 lease、native semaphore permits 和有界 FIFO，支持 deadline/stop、空消息、资源清理及测试源码。

    - [ ] 功能源码：新增具名 NamedMutex，Linux robust process-shared pthread mutex 与 Windows named mutex 实现、取消/超时、所有线程和 owner-exit 状态及测试源码。

    - [ ] 功能源码：Linux 进程间 pthread cond 共享命名事件和 Windows 具名事件，manual/automatic reset 与取消，另复用 Core App 匿名 pipe，并登记各平台测试源码。

    - [ ] 功能源码：追加实际跨进程本地文件 advisory lock 源码和专门测试源码。

    - [ ] 功能源码：具名 Linux/Windows semaphore、timeout/cancellation 与共享内存单槽 Mailbox 的实际生产消费、资源生命周期及单元测试源码已接。
- [ ] **29.6** 接入 Core Task、异步本地传输、消息背压、分阶段连接超时和有序退出；确保连接、监听、映射及等待在失败和取消路径释放。

    - [ ] 功能源码：自有执行器上的拥有型本地服务生命周期、停止、等待与槽位 lease（含单元测试源码）。

    - [ ] 功能源码：本地 IPC RequestBatch 复用多路复用客户端，支持整体 deadline、在途请求取消、拥有型乱序结果和有界通知/回调，登记 Linux/Windows 本地单测源码。

    - [ ] 功能源码：新增 owning AsyncMessageStream 和本机有界 LocalService，按真实 Core Executor 接收/发送及受控连接任务、期限和有序退出，原生包模块与测试源码。

    - [ ] 功能源码：Core Executor AsyncListener 提供一次异步 accept、排队 deadline/stop、owning Connection 与有序取消/关闭，cx.ipc.async 原生模块和功能测试源码已登记。

    - [ ] 功能源码：Linux poll/非阻塞 I/O 与 Windows overlapped I/O 的超时和取消入口、MessageStream deadline 及可选 cx-ipc-async Executor exchange 已接真实包和测试源码。
- [ ] **29.7** 明确本地端点的访问控制及身份边界，默认仅允许本机并遵循当前用户或显式声明的授权范围；提供平台支持的对端身份、大小/连接数/请求预算和可恢复诊断。

    - [ ] 功能源码：基于原生 CapnpServiceRegistry 的显式本地命名服务/方法路由和原有 dispatcher，公开组件与源码测试。

    - [ ] 功能源码：本地 notification FrameSubscriptions / request pipeline context，持有消息与背压/关闭、正式 IPC public API及单测源码。

    - [ ] 功能源码：Capnp local service 版本化方法 envelope 在实际 session 解包再 dispatch，multiplexer 对多个请求 correlation、取消与独立取回，组件/模块/单测源码。

    - [ ] 功能源码：本地 endpoint 只接受显式 Unix socket path/Windows logical pipe 名；平台实现有当前用户边界、per-peer 元数据、连接以及有界帧输入处理。
- [ ] **29.8** 编写 Linux/Windows 本地 IPC 流、帧、共享内存、同步、EOF/断开、错误、取消及资源归属单元测试源码，提供使用独立进程的 C++/Cpp2 客户端与服务端示例。

    - [ ] 功能源码：SharedMailbox 上的带类型/version、JSON 或 capnp codec 的 typed SharedEventStream，拥有 payload/回调、generation 与源码测试。

    - [ ] 功能源码：追加 IPC timed I/O、file lock、async exchange、CXLSP/TSP local pipe/socket CLI、独立 C++/Cpp2、Tensor/GPUI IPC 使用例源码。

    - [ ] 功能源码：原生 IPC 各平台 byte stream、共享映射、信号量、消息、请求状态、模型及 mailbox 测试源码和 examples/ipc 独立客户端/服务端示例已登记。
- [ ] **29.9** 在实际 CX/CXC 项目采用 IPC，用于本地编译会话、CXLSP/CXDAP、GPUI 数据通知、cx-model/Cap’n Proto 服务或 tensor 计算服务的适用路径；按协议和平台记录可用能力并随离线包交付。

    - [ ] 功能源码：用 CPS 安装新版 CXDAP 后，通过 Linux Unix IPC 驱动真实 ELF 程序，命中次数断点仅在指定次数报告停机，且输出和退出状态正常。

    - [ ] 功能源码：CPS 安装后的 Linux CXDAP 已实际读取 DWARF 局部变量并支持 watch，配合原有 PIE IPC 调试路径。

    - [x] 功能源码：Linux 原生 CXDAP 通过本地 Unix socket 完成自有 ELF 进程的断点、单步、输出与退出端到端测试。

    - [ ] 功能源码：Linux 原生 `cx lsp`、`cx tsp` 和独立 CXLSP 使用 Unix domain socket 完成实际会话；正常 stdio 与协议错误路径一并通过。

    - [ ] 功能源码：cx-ipc 原生公共归档 CPS 安装并实际同进程同用户 Windows named pipe 请求/回复，依赖 Core 和 App 同步安装。

    - [x] 功能源码：同用户本地 IPC 请求开始/结束结构化日志及真实 Windows named pipe echo，新增可选 cx-ipc-logging 原生包，IPC 日志模块测试 1/1。

    - [ ] 功能源码：原生 Tensor Cap’n Proto IPC 的本地固定 Reduction 运算接入 CPU reduce，支持标量、按轴和 keep_dims；实际同用户 named-pipe/Unix-socket 客户端及服务端模块测试源。

    - [ ] 功能源码：真实同用户本地 IPC 连接上的 Cap’n Proto Promise Pipeline、原生 Greeter 示例、显式连接的双端消息泵与关闭。

    - [x] 功能源码：本地 IPC 帧显式拥有与复制、请求状态和上下文、多请求管线及批处理 5 项模块测试通过。

    - [ ] 功能源码：本地 caller-owned LocalRequestContext 纳入 cx-ipc 正常模块及测试源码。

    - [ ] 功能源码：普通 native Greeting 示例使用拥有型本地 StandardLocalSession 工厂返回的明确 capability，再以 submit_to 调用本地服务及显式 release。

    - [ ] 功能源码：本地标准 RPC 服务的显式 ExportingCapability 结果 API 及单元源码，支持有界真实 capability 结果和显式 release/Finish。

    - [ ] 功能源码：自有 IPC 的显式连接标准 RPC 单消息 pump API、客户端/服务端接收分发及源码测试；本地 Greeting 示例使用拥有型 StandardLocalSession。

    - [ ] 功能源码：新增显式本机 Connection 的 cx-ipc-capnp-standard，由拥有 standard message stream 传送双方标准 wire 消息、时间预算和帧状态，并登记源测试。

    - [ ] 功能源码：GUI 可显式接收本机 IPC 通知并保持当前文档版号、待应用状态及一次撤销，拥有型工作台示例及源测试。

    - [ ] 功能源码：实际本地 IPC Capnp service 示例采用 owning capability registry、ServiceSession、CapnpClient 并消费两个实际 List(Text) 响应；CX IPC/CXModel 模块和 native workspace 包已接，含真实本地单元源码。

    - [ ] 功能源码：本地 Capnp 应用服务采用 owning CapabilityTable、显式命名注册、真实 MessageStream/ServiceLifecycleContext 串行工作线程及停止/期限；单元源码。

    - [ ] 功能源码：实际本地 TensorService 固定应用选择算子、接 CXIP 消息和拥有型 Tensor payload，真实 serve/call/dispatch 及关联错误结果源码。

    - [ ] 功能源码：自有 Cap’n Proto 固定应用 service method 通过显式本机 CXIP stream 调用原生 LocalDispatcher，增加 cx-ipc-capnp-service、client/server 实例及功能单元源码。

    - [ ] 功能源码：CXDAP 自有 protocol serve/cx dap/独立 cxdap 已接显式本机同用户 IPC，与原 DAP Content-Length 会话复用，原有兼容 provider 保留 stdio。

    - [ ] 功能源码：cx ipc capabilities 公开实际 Linux/Windows 组件、消息与自有协议传输入口；IPC 示例覆盖 C++/Cpp2、Tensor 及 GPUI。

    - [ ] 功能源码：自有 CXLSP/TSP 的 cx protocol serve --transport ipc --endpoint 已接 CurrentUser 本地 Listener、owning Connection/streambuf 和原协议 Content-Length/JSON-RPC 会话；编写实际 IPC session 与 CLI 测试源码，Tensor/GPUI 自用请求/显示例已写入。

## 30　cx-logging：原生日志模块
- [x] 30A：RingCursor.follow(sink) 跳过既有历史、保留后续顺序及准确 post-boundary loss，替换/空/重置/拥有型事件实际 host（tests/logging_ring_follow.cpp、30A草稿），非外部服务。
- [x] 30A：FieldQuery::start_index 原始输入索引有界延续，稀疏分页/extent/max-size/zero-limit 与原过滤默认兼容实际 host（tests/logging_field_query.cpp、30A草稿）；非并发变更验收。
- [x] 30B：ReconfigurableSink 旧 sink flush 失败保留 sink/threshold、typed Error、继续旧事件；成功重试释放旧所有者及新阈值过滤，实际 host C++23（tests/reconfigurable_sink.cpp、30B草稿）。
- [x] 30B：取消异步 sink 丢弃已接受事件后所有覆盖丢弃序号的 flush 如实返回 cancelled，实际 worker barrier test 与无丢弃对照通过（`tests/logging_async_cancel_barrier.cpp`、30B 草稿）。
- [x] 30A：FanoutSink 子 sink 返回 Error/抛出 std 或非 std 异常不得阻止后续健康 sink write/flush，错误按顺序聚合，实际独立 host C++23 回归通过（`tests/logging_fanout_sink.cpp`，`docs/drafts/30A.md`）。

- [x] 30A StreamSink 启用 ostream exception 时实际 write/flush IO error 以 ErrorCode::io 返回；`tests/logging_stream_exception.cpp`、实现、[30A 草稿](docs/drafts/30A.md) 齐备后实际 C++23 host PASS。
- [x] 30B AsyncSink flush barrier 按序报告/消费已观察 delivery failures，downstream flush 失败不吞 prior error，close 返未消费错误；`tests/logging_async_sink.cpp`、实现、[30B 草稿](docs/drafts/30B.md) 齐备后实际 C++23 host PASS（FIFO、overflow、failed write/flush/close、多错误）。不外推 cancel/concurrent close。
- [x] Luna 30B AsyncSink owning delayed Event header consumer scoped：实际云 SDK CXC GCC C++23+normal phase09 Logging Async/Logging/Core archive 编译、运行均0；同步阻塞子 sink 第一回调，复用并最终清空调用者，独立 Python 解析真实两条 JSONL 保留原 sequence11/12、category/message、source/typed fields，实际 admission1/2、accepted2/delivered2/failed0/dropped0；源码、单元/插桩、[草稿](docs/drafts/luna/30B-async-owning-event-witness.md)。非 public named module/install、network/cancel/concurrent close。

执行安排　源码推进 · 自有日志组件与 Core、Model、Async 按需组合，正常 CX 工程配置和自有工具调用已进入源码。

- [ ] **30.1** 交付原生 cx-logging 包、`cx.logging` 模块、公共头和 CMake 按需链接入口；独立消费、最小依赖、单元测试及 C++/Cpp2 示例一起推进。
    - [x] Luna 30A 原生 throwing sink recovery scoped：实际 SDK C++29 header+normal phase09 logging archives运行，独立 Python解析2物理JSONL；写异常后健康sibling交付、level skip恢复seq3、flush异常后siblings/retry真实计数；草稿完成。不重计旧filter或宣称新 module/CPS/Windows。
    - [x] Luna 30A FilteredSink JSONL header consumer scoped：真实 SDK CXC GCC C++23+正常 phase09 Core/Regex/Logging/Filter archive 实际编译及运行 0，独立 Python解析 native JSONL quoted message/category、level/category 两负例未输出，真实 emitted1/filtered2/attempts1/flushes1；源码、测试及草稿 [30A native record witness](docs/drafts/luna/30A-native-record-witness.md)。不外推 named module/CPS/installed/async，ThinkBook 另有真实 archive link failure。

    - [ ] 功能源码：可选 cx-app-logging 与 cx.app.logging 模块连接真实 Core 应用输出捕获和 Logger，支持每路 UTF-8 line/framing、显式截断/过滤与源单测。

    - [ ] 功能源码：原生 cx-logging-cpp2-example 接 Cpp2 主入口、Logger 与 JSON Lines Sink。

    - [ ] 功能源码：已建立 cx-logging、cx-logging-filter、cx-logging-async native 包、独立 CMake targets、cx.logging 及可选模块和示例源码。
- [ ] **30.2** 定义日志事件、Trace/Debug/Info/Warn/Error/Fatal 级别、时间戳、顺序号、logger/category、源位置、消息及有类型结构化字段；明确拥有、借用、错误和过滤语义。

    - [ ] 功能源码：拥有 Event/Field/Source、六级日志、时间戳/序列、结构化值、显式 Limits/Result 同步 Logger 已落源码。
- [ ] **30.3** 提供真实同步 Logger 与可组合 Sink，支持终端、人类可读文本、JSON Lines、内存收集和显式本地文件输出；处理并发写入、部分写入、flush、打开失败、资源释放和多 sink 的结果。

    - [x] 功能源码：结构化字段检索、上下文合并、来源位置投影、操作时间线与 ring cursor 的日志模块 6 项测试全部通过。

    - [x] 功能源码：cx-logging 结构化 Core Error/context 事件及按字段脱敏、运行时 owning sink 替换与 ScopedOperation 的 context snapshot 能力（含单元源码）。
    - [x] 实际新 CX cx-native-logging-tests 的结构化事件投递、context snapshot owning/overlay/scope、字段脱敏正反例与 sink failure 共 6 个 registry 测试通过；其余合同继续专项验收。


    - [x] 功能源码：日志新增拥有型 FanoutSink 和显式 elapsed-time 轮转实现，按子 sink 报告写入/flush，轮转仅管理自身归档；公开模块、包及单测源码。（30A Linux：实际 v17 编译修复后的 native 模块 consumer 2/2 与物理 JSONL 独立插桩，fanout 返回/抛出错误、后续 sink、时间边界/归档所有权，草稿完成。）

    - [x] 功能源码：新增环形保留 Sink、字段和消息脱敏 Sink、拥有型 JSON Lines 事件读取。（30A Linux：实际 v17 原生模块 1/1 与真实物理 JSONL 独立插桩，通过环形2/overwrite1、脱敏、拥有 reader3、实际限制及严格空行拒绝；草稿完成，非外部导出。）

    - [ ] 功能源码：已实现同步多 Sink、StreamSink、MemorySink、FileSink、实际 text/JSONL 格式与错误/flush 单元源码。
- [ ] **30.4** 支持分类级别与模式过滤、结构化上下文和 scoped fields。将日志级别、类别和输出设置纳入 cx.toml 的明确配置模型，复用 CX Core 文本及正则模式语义。


    - [x] 功能源码：ScopedOperation 拥有上下文、开始/结束、耗时和取消状态，纳入 cx.logging 公共模块及单元源码。

    - [x] 功能源码：新增 CategoryLevelSink 有序 CoreRegex full_match 分类级别规则，cx.toml [[logging.categories]] 的 pattern/level 实际作用于 Logger/Sink，单元源码。（原生模块及真实 stderr 配置正反例通过，file 物理输出待 v18。）

    - [ ] 功能源码：CX 正常配置模型提供 [logging] level/output/file/format/category-regex 与 rotation 参数，真实创建 Logger 和 CoreRegex 过滤。

    - [x] 功能源码：新增实际 ContextLogger 持有字段与分类、FilteredSink 级别/显式 CoreRegex 分类过滤和统计，测试源码已写。
- [ ] **30.5** 提供可选有界异步日志组件，明确队列、背压/丢弃策略、取消、flush、drain、shutdown 和被丢弃事件计数。复用现有 Core Async 所有权与线程模型。

    - [x] 功能源码：CombinedRotationSink 以自有 FileSink 作物理写入，大小/时间触发、实例拥有 archive、close/reopen、保留数量与源测试。

    - [ ] 功能源码：CX 工程 [logging.async] 配置接自有 AsyncSink，capacity 与 reject/drop-newest/block 队列模式、正常命令 flush/drain，CMake/native 依赖及配置单测源码。

    - [ ] 功能源码：AsyncSink 真实有界 FIFO、拒绝/丢弃/阻塞、accepted/dropped/delivered、flush 与 drain/cancel 线程归属，配套单测源码。
- [ ] **30.6** 实现明确配置的本地文件日志、按大小/时间的轮换及保留策略，维护文件归属、日志顺序和错误恢复；按平台记录支持范围。

    - [x] 功能源码：FileSink 按 monotonic age 和大小轮换，配置 rotate-seconds 与 retained，时钟可注入，已编写时间轮换单测源码。（30A Linux：实际 v17 elapsed 模块 2/2 与严格实际物理 JSONL，修复双换行；原生 size rotation/append/flush 既有 FileSink 单测重编1/1通过，草稿完成。）

    - [ ] 功能源码：FileSink 已有用户显式本地 append、按大小 rotation、指定保留世代和资源错误/flush 测试源码。
- [ ] **30.7** 在 CX、CXC、CXLSP、CXLINT、CXDAP、CXDBG、GPUI、IPC 等自身组件按实际需求采用 cx-logging，统一可选结构化日志、级别和上下文。JSON/协议 stdio 通道保持协议预期的消息格式。

    - [ ] 功能源码：cx-logging-async 原生归档 CPS 发布，独立消费者结构化字段、有界 FIFO 及 drain，3 条实际记录成功交付。

    - [x] 功能源码：cx-ipc-logging 复用 cx-logging，记录请求身份、结果、耗时和 delivery 统计，取消/异常/实际本地 IPC 用例通过。

    - [ ] 功能源码：CXDBG standalone 与 cx debug symbols 的显式本地材料根目录均使用同一 cx-logging workspace 配置；JSON stdout 保持符号结果，新增 CLI fixture 日志源测试。

    - [x] 功能源码：真实 cx-logging 结构化字段查询与 cx-test 原生报告项目示例，用正常注册表与 JUnit runner。（30A/31B Linux：真实 CX v16 原生 3/3、结构化 JSON 插桩及同一真实 runner 的 JUnit pass/fail/skip/captured output 验收，cx.test.logging module import 实测通过；草稿完成，非安装。）

    - [x] 功能源码：cx-logging 真实模块六项单元测试通过，公共字段、级别及上下文接口可用于自身组件。

    - [ ] 功能源码：CX workspace 原生 cx-native-app-logging-example 以 cx-app-logging 和 cx-logging 公共 API 消费调用者拥有的输出流并呈现 RingSink 结构化事件。

    - [ ] 功能源码：CX 正常 child::run/spawn_child 路径在显式 ToolLogScope 中记录真实 executable 名称、退出码、耗时、捕获状态和输出字节数到 cx-logging；日志单元源码。

    - [ ] 功能源码：GPUI 工作台实际通过 cx-gpui-logging 消费结构化 Logger ring，并以拥有型日志事件更新视图。

    - [ ] 功能源码：CX 自有协议和调试入口沿用项目 logger，CXLSP/TSP、CXDAP 请求与 CXDBG 会话状态提供结构化事件，协议 stdio 不混入日志；拥有线程的嵌套日志作用域及单元测试源码。

    - [x] 功能源码：日志 ContextSnapshot explicit propagation 和原生 logger context 绑定，普通公共接口与源码测试。

    - [x] 功能源码：拥有 ContextSnapshot 与显式 ScopedContextSnapshot，支持真实 logger 绑定/跨任务字段继承，公开 API 和单测源码。

    - [ ] 功能源码：原生 cx-api-logging 可选组件将真实 App handler 与 CX Logger 接通，结构化 method/status/handler_us/streaming/path、级别和 sink 失败隔离，API 示例采用。

    - [ ] 功能源码：CXLINT lint/fix、CXFMT、CXDBG 符号工具、protocol 与 IPC 已接显式工程日志调用，独立目录保留正常工具入口。

    - [ ] 功能源码：CX 正常 build/check/run 与 MSVC 操作入口按 [logging] 记录 start/finish/error、target 及 exitCode，显式 stderr 或本地文件。

    - [ ] 功能源码：cx-api 自有示例实际通过 cx-logging StreamSink 记录启动/停止与连接计数，日志输出 stderr。
- [ ] **30.8** 编写日志格式、字段、过滤、多 sink、并发、文件、异步生命周期及失败单元测试源码，提供实际应用、CLI/配置和离线安装示例。

    - [ ] 功能源码：同步、格式、内存/文件 Sink、时间/大小轮换、上下文、正则及异步队列的对应单元源码已加入 CMake，实际配置用例源码。

## 31　cx-test：原生测试模块
- [x] 31B：component plan runner 保留 junit-suites/captureOutput/argv 边界、embedded NUL 提前拒绝，真实 run_main 及新自举 v7 native C++29 member 1 pass；28 命令 plan metadata 通过（31B/04B草稿）；非 MSVC/远程。
- [x] 31A：Parameterized owned const range 支持 move-only ParameterCase 不重复构造、plain row copy、null ownership failure，真实 host scope/重复/释放测试（31A草稿）。
- [x] 31B：grouped JUnit/TAP canonical cancellation 单 synthetic 点、独立错误与未置 flag 区分，真实 Runner 和报告实际 host（tests/cx_test_grouped_cancellation_points.cpp、31B草稿）。
- [x] 31A：ParallelRunner 非支持 live listener 预检拒绝、notify_results caller-thread replay 保留实际 repetitions/failure，serial live unchanged，实际 host（tests/cx_test_parallel_listener_contract.cpp、31A草稿）。
- [x] 31A：ParallelRunner caller filter snapshot 防注册使指针失效，真实 2 workers/16 后续注册/初始和后续运行/duplicate 拒绝，实际 host（31A草稿），非并发无同步变更支持。
- [x] 31A：TemporaryFixture setup throw/skip/nonfatal 时已获得资源保留至 teardown，初始失败不进 hook，第二文件失败保留首文件，实际本地 filesystem 9 scenarios（tests/cx_test_temporary.cpp、31A草稿）。
- [x] 31A：serial Runner setup nonfatal failure 阻止 body、teardown 一次并保留 setup/cleanup 两失败，实际 host（tests/cx_test_setup_failure_gate.cpp、31A草稿）。
- [x] 31A：named-case canonical 完整长度编码解析，普通 name: 不误判；错误/overflow 长度拒绝，含 marker 的真实 label 保留，实际 host（tests/cx_test_named_label_encoding.cpp、31A草稿）。
- [x] 31A：property trial cancellation generator/predicate 中间与最后成功 checkpoint，真实失败 counterexample 保留、取消不 shrink，实际 Runner 四组用例通过（tests/cx_test_property_cancellation.cpp、31A草稿）。
- [x] 31B：legacy JUnit/human cancellation 明确 error point、canonical 文本不双计、独立错误分开，不虚构未执行 case；真实 Runner 及报告宿主测试（tests/cx_test_cancelled_summary.cpp、31B草稿）；非外部 CI parser。
- [x] 31B：workspace test report 完整性、process exit 和 report.ok 一致才成功，空/缺失/部分/矛盾 error2、真实失败1，实际 host JSON 回归（tests/native_workspace_test_reports.cpp、31B草稿）；非真实 package CI 执行。
- [x] 31B：TAP skip reason 1024 字节完整 UTF-8 scalar 截断，正好容纳、跨界、多余尾部、非法字节/转义四实际 host formatter 用例通过（tests/cx_test_tap_skip_utf8.cpp、31B草稿），非外部 TAP parser/完整 runner 验收。
- [x] 31A：普通 parameterized fixture 与 scoped/named 共用生命周期清理，实际 Runner 6 路 setup/body/teardown/destroy 正负例通过，主异常和清理异常分别保留（tests/cx_test_parameterized_fixture_lifecycle.cpp、31A草稿）。
- [x] 31A：typed table row 名称拒绝 ASCII 控制字符及坏 UTF-8，Unicode/标点有效且拥有数据独立保留，真实 Registry/Runner 两有效行执行、四无效行准确拒绝（tests/cx_test_table_names.cpp、31A草稿）。
- [x] 31B：两个本地测试分片同 ID 输出拥有型聚合，二进制 NUL、截断、错误退出与原始变更隔离；实际 host C++23 6/6（tests/cx_test_merge.cpp、31B草稿）；未声称分布式执行。
- [x] 31B：serial repeated test 输出二进制所有权、fail/skip 各截断不串扰、后续精确限量不改变旧结果、恢复 stream buffer 实际 host C++23 regression PASS（`tests/cx_test_repeated_output.cpp`、31B 草稿），非 OS fd/并行验收。
- [x] 31A：serial registry 快照在 repeat 运行中注册不加入当前轮，下一轮可见，重复注册在执行前拒绝，独立实际 test 通过（`tests/cx_test_unit.cpp`、31A 草稿）。
- [x] 31B：named-case glob 优先识别星号通配符（含名称字面 *、空、?、多 *、类 regex literal 等 13 正反例），匹配器实际 host C++23 测试通过，使用它的生产源码实际编译通过（`tests/cx_test_named_case_glob.cpp`，`docs/drafts/31B.md`）；完整 registry 跑测仍待。

- [x] 31B 原生串行测试 stream capture 还原 caller 既有 stdout/stderr/clog error bits；实现、`tests/cx_test_stream_capture.cpp`、[31A](docs/drafts/31A.md)/[31B](docs/drafts/31B.md) 草稿先齐，真实 C++23 host PASS，包含 bounded bytes、分流、嵌套、异常及 caller 状态。并行/子进程捕获仍分开。

执行安排　源码推进 · 自有测试框架、报告及可选适配器已接正常 GNU/CXC、MSVC 原生项目测试路径，继续推广普通 C++/Cpp2 项目使用。

- [ ] **31.1** 交付原生 cx-test 包、`cx.test` 模块、公共头、独立按需链接入口和测试运行器。基础 Core 与普通应用可独立消费。

    - [ ] 功能源码：新增 cx-test-process 可选包、cx.test.process 模块和 CX::TestProcess 链接入口。

    - [ ] 功能源码：cx-test 核心和可选 Filter/Parallel native 包、CMake Targets、cx.test 模块及独立运行器源码已登记。
- [ ] **31.2** 实现测试套件、用例注册、稳定测试身份、标签、源位置、CHECK/REQUIRE、相等/比较/异常及结构化 assertion failure，明确 fatal 与 nonfatal 语义。

    - [x] 功能源码：真实注册 Registry、suite/name/id、SourceLocation、CHECK/REQUIRE、skip、异常与断言事件、统计和 exit code 已实现并写单元源码。（31A Linux：实际 v15 原生 unit/五次真实 standalone 选择/断言/注册错误/退出码插桩 PASS，草稿完成；非全部31.2。）
    - [x] 功能源码与定向测试：`cx::test::near_relative` 提供 finite arithmetic 上的绝对加相对容差匹配及拥有型失败说明；覆盖大尺度值、容差边界、负值、NaN 和 infinity。既有 matcher 负例改为直接检查结果，避免把预期失败二次登记为测试失败；matcher 定向单元通过。
- [ ] **31.3** 提供 fixture/setup/teardown、参数化用例、共享和独立上下文、临时资源、可选 skip；覆盖构造、测试体及清理失败的实际结果。

    - [x] 功能源码：cx-test 分组 JUnit、命名筛选及 fixture 部分初始化和清理异常等 3 项模块测试全部通过。

    - [x] 功能源码：cx-test 正常 serial Runner 在每一项实际测试前后发出生命周期事件、按 invocation 消费失败，组合 fixture 逆序资源清理及带名称参数化注册（含单元测试源码）。（31A Linux：实际 v15 unit1/1 和8 invocation/6真实失败事件/16逆序资源销毁与具名参数插桩 PASS，草稿完成，非全部31.3。）

    - [x] 功能源码：CXTest structured error assertion 与 scoped parameterized fixture setup/teardown，公开 API及单测源码。（31A Linux：真实 Core try_add error/value 与原生 v15 unit1/1、实际参数化 fixture 子进程4例/源/错误上下文/清理插桩 PASS；草稿完成，非全部31.3。）

    - [x] 功能源码：cx-test 新增具名参数用例的逐项登记及结构化登记问题；TAP13 报告器含失败/跳过/取消及有界诊断，正常 test runner --format tap 接口及单测源码。（31A Linux：真实 v15 unit/standalone TAP13 正常及取消进程、实际 4 登记问题、诊断8/遗漏2与精确截断/失败/跳过插桩 PASS；草稿完成。）

    - [x] 功能源码：可重复 seed 的属性测试生成、失败样例收缩和 Context 断言结果，提供公共头、模块和单元源码。（公共头、模块及单元源码齐备；SDK C++29 原生 1/1，实际两个独立 child 与 Runner repeat 验证 seed 2026、收缩轨迹、Context 源位置及退出码；草稿完成。模块 import 实测另计。）

    - [x] 功能源码：cx-test-model 公开 JSON 数据驱动参数化用例、拥有行值、行注册错误与单元源码。（31A Linux：实际 CX v16 C++29 公共模块 import、五个真实工作区成员、103 编译单元、独立 JSON 插桩及原生消费者 1/1 通过；草稿完成，非整个 31.3。）

    - [x] 功能源码：新增 cx-test-fs TemporaryFixture 实际基于 CoreFS 创建每用例属主目录与文件、setup/teardown 失败及 cleanup 断言，单测源码。（31A Linux：实际 CX v16 公共模块 import、原生 1/1 与独立插桩验证 3 个真实目录/文件及正常和异常清理；草稿完成，非整项 31.3。）

    - [x] 功能源码：真实 fresh fixture setup/body/teardown、失败/skip 状态、参数化注册及生命周期单测源码。（31A Linux：真实 v15 SDK 单元1/1、16次真实 invocation 与14独立 fixture 清理、移入参数值和失败/跳过来源/精确 tag 插桩 PASS，草稿完成；非全部31.3。）
- [ ] **31.4** 实现测试筛选、名称/标签匹配、显式正则、列表、确定性顺序、seed、repeat、fail-fast 和有界并行执行。提供任务取消与资源预算。

    - [x] 功能源码：cx-test normal named case registration 支持每个 caller-owned case 的性质生成器、按注册顺序由既有 PropertyRandom派生种子、缩减与失败详情，纳入模块和单元源码。（SDK C++29 原生 1/1，实际两独立 standalone child 验证 move-only 两 case 不同 seed、重复收缩与单 ID 严格过滤/退出码；模块源码、草稿齐备，实际 import 另计。）

    - [ ] 功能源码：普通 GNU/CXC/MSVC cx test 的 --seed、--max-invocations 及 watch 转发覆盖显式 native runner 配置，项目与 CLI 测试源码。

    - [x] 功能源码：Runner/ParallelRunner 增可重现 seed、max_invocations、stop_token 与协作停止，独立 runner CLI 新增相应选择参数，单测源码已登记。（31A Linux：同一原生模块消费者 2/2、实际 seed replay/预算/stop/join 事件与独立 JSON 插桩，先前原生独立 CLI 选项实测通过，草稿完成；非 GNU/MSVC watch。)

    - [x] 功能源码：Runner 显式筛选、重复与 fail-fast、可选正则 Filter 与 bounded parallel runner 的实际任务/报告源码。（31A Linux：实际 CX v16 Filter/ParallelRunner 模块导入、2/2 与独立真实报告，筛选/重复/12 callbacks/协作停止/fail-fast 插桩通过；草稿完成。）
- [ ] **31.5** 输出人类可读报告、JSON、JUnit 兼容材料及逐测试状态/耗时/失败位置；支持有界 stdout/stderr 捕获和合适的退出码，并与 CX Logging 按需共享上下文。

    - [x] 多 shard 测试报告的 repeat 从零累计，保留有序测试范围、独立 seed 与 JSON shard 元数据；实际 M1 种子 `cx test -p cx-native-test-merge-test` 编译 9 翻译单元，5 个测试通过。

    - [x] 功能源码：JSON Lines 测试报告格式接入正式 runner --format jsonl 和 format_report，按 test/event/summary 输出，源码测试；新增通用 matchers。（31B Linux：v15 原生实际 unit1/1、两真实子进程逐行 JSONL/JSON 事件和 matcher 值所有权/断言 fatal source 插桩 PASS，草稿完成，非远端 CI。）

    - [x] 功能源码：测试分片 RunResult 有序聚合、失败和取消信息保留及普通报告格式。（31B Linux：真实四分片 unit/独立子进程仪器测试通过，原始身份和顺序、失败/取消/登记错误、JSON/human/TAP/双 JUnit 真实输出，草稿完成；非远端分布式。）

    - [x] 功能源码：串行 Runner 每用例实际有界捕获 C++ cout/cerr/clog，JSON 默认启用并输出精确 bytes/截断，human/JUnit 对应输出及真实单位源码。（31B Linux：实际原生 unit1/1、独立五字节/默认65536 cap、raw JSON 与 human/双 JUnit marker、真实子进程插桩 PASS；草稿完成，不声明并行/OS fd 或远端 CI。）

    - [x] 功能源码：cx-test-logging 可选 adapter 从真实 RunResult 写入稳定测试身份、状态、耗时和失败事件，配套单元源码。（31B Linux：实际原生 unit1/1、四种真实 run 的 StreamSink/MemorySink 日志身份/状态/耗时/失败及取消/注册失败严重级别插桩 PASS；草稿完成，非 OTLP/远端 CI。）

    - [x] 功能源码：Runner 记录每用例及运行总 elapsed_ns，JSON/human/JUnit 序列化；parallel runner 同步聚合真实运行计时。（31B Linux 原生：串行和真实两 worker 同步聚合，四种同一 RunResult 报告精确纳秒，单元+插桩实际通过，草稿完成；非性能基线。）

    - [x] 功能源码：实际 human、JSON、JUnit XML report 序列化稳定身份、逐结果和断言事件，独立 CLI runner 与单测源码。（31B Linux：真实原生1/1与四子进程、稳定 ID/断言fatal/源位置/退出行为 actual instrumentation PASS，草稿完成。）
- [ ] **31.6** 将 `cx test` 的正常工程/工作区入口接到自有测试运行器，消费 cx.toml 的测试目标、选择、参数、环境、超时和平台设置；复用实际构建和运行图。

    - [ ] 功能源码：MSVC 正常 cx test 单选 native runner 复用真实 build 产物、独立 stdout/stderr 捕获和 cx-test 结构化观测；native.test-runner 追加 seed/max-invocations 配置及项目单元/CLI 源码。

    - [ ] 功能源码：正常 GNU/CXC native test 配置 [native.test-runner] kind=cx-test，复用实际构建和运行图、runner JSON、稳定 case ID、filter/tag/repeat 与 unitRunners 报告；真实 workspace 项目及 CLI 源码已登记。
- [ ] **31.7** 提供原生单元、集成、参数化与受控子进程测试支持，处理取消、退出、部分失败和清理。以实际适用范围支持独立测试进程及并行任务。

    - [x] 功能源码：cx.test.parallel 模块提供 Core Async Task 的超时/取消/回调预算和断言集成。（模块接口及测试源码齐备，SDK10TU 原生1/1 与两个独立 child，真实 deadline、预算、协作 stop、driver frame 清理及 Context 源位置；文档草稿完成，独立 import 验收另计。）

    - [x] 功能源码：可选 Process adapter 复用 CoreApp 的显式子进程、stdout/stderr 上限、deadline/stop token 及 exit/assertion，子进程单元源码已登记。（SDK 11TU 原生1/1，真实四子进程 cwd、精确字节独立截断、deadline 和实际启动后协作 stop、断言及清理；草稿完成，不声称 Windows/进程树。）
- [ ] **31.8** 在 CX/CXC、Core、Model、Tensor、GPUI、IPC、Logging 和自有开发工具中逐步采用 cx-test，提供 C++/Cpp2 使用例、原生测试项目清单及离线安装说明。

    - [x] 自用与定向测试：GPUI 文本编辑器按词导航和删除测试使用自有 cx-test 的 CX_TEST/CX_REQUIRE 与 Runner，纳入既有测试目标并通过 Linux 定向运行。


    - [x] 功能源码：原生 cx-test 补同用户 local mailbox/queue 拥有消息、背压/取消与 Capnp typed roundtrip/dynamic patch 工作流两个实际工程，含 native package 与离线入口说明。（31B Linux：原有两个 v16 实际工作区各 2/2、独立 FIFO/背压/取消与 typed wire/dynamic patch/独立所有权插桩，源、测试及草稿齐备；不代表 OS socket 或组合 19。）

    - [ ] 功能源码：新增 19 个采用实际 CX_TEST/CX runner 的原生独立测试工程，覆盖 Core text/IO/numeric、Regex、FS、Async、Logging、Model、Tensor、GPUI、IPC、HTTP/API、CXLINT、CXFMT 与显式本机 CXC 工具链；均登记工作区，并提供 docs/cx-native-unit-packages.md 离线入口说明。
    - [x] 31B/31.8：原有 GPUI State 五成员真实 v16 C++29 1 compiled/143 cached/link5/5，官方 X11 dev 真实后端依赖；独立真实通知/解除、FIFO、3→1 层级、view invalidate/2 wake、dispatcher drain，草稿完成，非窗口/GPU/installed/组合19。
    - [x] 31B/31.8：原有 GPUI Scene 五成员实际 v16 C++29 144 compiled（真实 Linux X11 backend，官方 task-local dev deps）/4 archives/link9/9，窄化 DataTableSort 单一定义并真实 typed Action/model sort、clips/capacity/image 等插桩；草稿完成，无窗口/GPU/installed/组合19。
    - [x] 31B/31.8：原有 API HTTP 九成员真实 v16 C++29 105 compiled/101 cached/5 archives/link5/5，独立本地 TestClient 200/422/404/405、typed parsing/zero handler on invalid，草稿完成；非网络/服务端部署/组合19。
    - [x] 31B/31.8：原有 Capnp split 八成员 workspace v16 实际缺直接 binding 头文件失败后修正，复测1 compiled/82 cached、5 split archives/link2/2，独立 typed count17/owned-text wire64、动态3→42且原56字节不变，草稿完成，非外部 RPC/组合19。
    - [x] 31B/31.8：恢复环境后的原有 Model workspace 实际 v16 C++29 102 compiled/3 archives/真实 link/test4/4，独立准确 serialization、字符串 ownership、name/city 两 field type errors；草稿完成，先前中断不作证据，非组合19。
    - [x] 31B/31.8：原有 IPC mailbox 五成员 workspace C++29 52 compiled/link2/2，实际本地自有 producer/consumer 二进制及 empty、FIFO、full/empty refusal/cancel 插桩；草稿完成，非 cross-process/外部/Windows/组合19。
    - [x] 31B/31.8：原有 IPC Frame 五成员真实 v16 C++29 52 compiled/link8/8，独立本地 JSON trace 普通 frame roundtrip/coalesced、reset、请求取回和取消/close 计数、重新 admission；草稿完成，非 OS/remote transport/组合19。
    - [x] 31B/31.8：原有 CXC toolchain 八成员实际 v16 C++29 44 compiled/7 archives/link2/2，真实 SDK CXC child version/compile-only object1264 bytes 和 setup/body/teardown 插桩；修复声明依赖及测试 API，草稿完成，非整语言矩阵/安装/组合19。
    - [x] 31B/31.8：原有 CXLINT 三成员 native workspace C++29 29 compiled、实际 link/test4/4，独立真实 report 编辑 offset14/len2、排除0、supplied typed nested diagnostic no edit、standalone 实际 edit 保留空白/tab/semicolon；草稿完成，非 compiler extraction/CLI 或组合19。
    - [x] 31B/31.8：原有 CXFMT native workspace C++29 42 TU、真实 link/test5/5，独立实际 JSON 重造 C++/Cpp2 原坐标 edits、真实不完整字符诊断；草稿完成，非 standalone/IDE 或组合19。
    - [x] 31B/31.8：原有 Regex 四成员 workspace C++29 37 compiled、真实 link/test9/9、独立 captures/linear limits、split/replacement/template、exact预算及 typed errors 插桩；草稿完成，不代表吞吐、安装或组合19。
    - [x] 31B/31.8：原有 FS 六成员 workspace C++29，实际首次暴露 Tree ctor/ADL 生产问题并修复，重跑16 compiled/21 cached、真实 link/test3/3、文件9字节复制及 typed missing-source 插桩，草稿完成；非安装或组合19。
    - [x] 31B/31.8：原有同步 Logging 原生 workspace C++29 41 编译动作、实际 link/test 6/6、独立报告过滤/背压/失败/拥有字段/作用域及 redaction 插桩，草稿完成；不代表外部 export、异步或组合19。
    - [x] 31B/31.8：原有异步 Logging 六成员 workspace C++29 45 TU，修正旧 fixture API 后实际 link/test 3/3、独立真实 FIFO、failure barrier、关闭拒绝、admitted/delivered/failed、owned retained 插桩，草稿完成；不代表外部 export 或组合19。
    - [x] 31B/31.8：原有 GPUI accessibility workspace 原生 C++29 实际 6/6，独立 JSON 插桩 rollback/focus/hit/route/submit/key、错误拒绝通过；修正过期 fixture API，31B 草稿完成；不代表窗口、GPU 或组合 19 项。

    - [x] 功能源码：cx-model-capnp-workflow-tests 原生测试项目、综合 descriptor→动态 wire→typed RPC/fanout 单元和模块测试源码，以及原生 Schema/RPC 组件源集已接。（31B Linux：实际 CX v16 63 编译单元、2/2 原生单元与公开 module import，独立 wire/dispatch/continuation/cancel/cleanup 插桩通过；草稿完成，非外部网络。）

    - [ ] 功能源码：MSVC native.kind=test 显式组件源集合由实际 normal build plan 和公共 cx-test runner 消费，列表/报告携带真实组件映射（含测试源码）。

    - [x] 功能源码：cx-api-test-example 作为真实原生 kind=test 工程采用 cx-test，注册 typed JSON、模型错误和实际 OpenAPI 文档用例。（31B Linux：实际 CX v16 原生 test runner 3/3 与独立 HTTP 状态/handler 调用/生命周期插桩通过，草稿完成。）

    - [ ] 功能源码：原生 cx-test-cpp2-example 通过 Cpp2 main 使用真实 Registry、Runner 与 JSON report。

    - [x] 功能源码：workspace cx-test-example 使用 cx-test 注册表和真实 RunnerMain，示例、配置说明、项目/CLI 用例源码。（鲜 v16 原三 workspace 包实际 21TU 编译链接、四公开 CLI 探针，repeat2 真实生命周期、failure筛选与精确 skip 均通过；草稿完成。）

    - [x] 功能源码：旧 cx/test.hpp scenario 与新 cx-test 独立兼容测试源码，Core example、功能单元及原生模块源已登记。（SDK C++29 10TU 原生1/1、五真实 child 输出/回调/退出隔离，已有 Core example/模块源码登记，文档草稿完成；独立 example 或 import 实测另计。）

## 32　cx-api：原生类型化 API 框架与服务运行时
- [x] 32A：BackgroundTasks.cancel_unattached 显式释放未绑定回调不执行，封闭 attach/add，attached 仍由 response 拥有，实际 host（tests/api_background_cancel_unattached.cpp、32A草稿）；非真实服务。
- [x] 32A：language negotiation 多级完整 prefix 最长特异性质量、大小写、exact 与 partial subtag 边界，实际 host（tests/api_language_prefix_specificity.cpp、32A草稿）；非真实服务。
- [x] 32B：decoded repeated query UTF-8、plus/%2B 拥有型、全无效参数精确错误与 decoded byte offset，实际 host C++23（tests/api_typed_repeated_query.cpp、32B草稿），非外部服务。
- [x] 32B：OpenAPI from_document 错误大小写操作 key/重复拒绝、query lookup 保持大小写不敏感及 metadata，实际 host fixture 测试通过（`tests/api_openapi_operation_method_keys.cpp`、32B 草稿），非网络。
- [x] 32A：request-ID generator 失败明确500而非400、无泄露且不进入 handler，客户端非法仍400，合法 incoming/生成值正常，实际 host 测试通过（`tests/api_request_id_generator_failure.cpp`、32A 草稿）。

- [x] 32B OpenAPI schema local projection：`$ref` 同级约束/annotation 明确因投影器无法保留而拒绝，不声称 OpenAPI 3.1 文档无效；pure ref 和 explicit allOf 保持。实现、`tests/api_openapi_schema_refs.cpp`、[32B 草稿](docs/drafts/32B.md) 齐备，实际 C++23 两单元正反/escaped pointer/旧 suite pass；未宣称全部 validator/服务或 CLI。

- [x] HTTP ChunkEncoder::finish 的默认显式 Headers 构造、终止块和重复 finish 拒绝；新增真实 C++23 GCC14 -Werror 回归测试实际运行通过。
- [ ] 原生 cx.http 模块导出中 media.hpp 先于依赖它的 form_data.hpp，真实新 CX 自身模块构建待通过。


执行安排　源码推进 · 以 FastAPI、Uvicorn 和 OpenAPI 为功能及工程参考。已勾选的子项须有实际测试通过证据；更多 HTTP 协议和部署能力继续推进。

- [ ] **32.1** 交付独立 cx-api 原生包、`cx.api` 模块、公共头和 CMake 按需链接；建立应用、路由、HTTP 方法、应用生命周期和拥有型请求/响应模型。

    - [ ] 功能源码：App 正常 lifespan registry 接入 owning 拓扑资源 providers、启动回滚及反向清理，typed response model 声明与普通 handler，源码测试。

    - [ ] 功能源码：可选 cx-api-files / cx.api.files / CX::APIFiles 接原生 CoreFS，独立包、应用及测试源码。

    - [ ] 功能源码：workspace 增加真实 C++/Cpp2 API 项目示例及公共 package/module/CMake 入口。

    - [ ] 功能源码：已建立 cx-api、cx.api、CX::API、App/RouteSpec/RequestContext，实际复用 CX HTTP router、请求与响应，并编写功能单元源码。
- [ ] **32.2** 实现类型化路由声明、路径参数、query/header/cookie、JSON body、可选字段和受支持的 CXC 反射/显式模型描述符映射。复用 CX Core Result 与 cx-model，提供清晰的字段错误和 HTTP 状态。

    - [x] 功能源码与定向测试：CX HTTP 缓存决策识别请求 max-age/min-fresh，按实际响应年龄与剩余新鲜时间决定复用或重新请求，并按响应时间、Age 和驻留时间计算当前年龄；覆盖重复字段、边界和失败路径，定向单元通过。


    - [ ] 功能源码：HTTP/2 正常 connection 跟踪本地 SETTINGS pending/ACK，正式 wire queue；server 响应 Content-Length 对 buffered/stream、HEAD/无 body 和最后 DATA/trailers 实际执行长度限定，单测源码。

    - [ ] 功能源码：HTTP/2 DATA 接收信用由实际 server 接纳请求 body 后 consume，延迟 WINDOW_UPDATE 模式、padding credit/流释放和源码测试。

    - [ ] 功能源码：增量 body reader 支持 content-length/chunked bytes 和持久连接未消费 tail，API/组件单测源码。

    - [ ] 功能源码：HTTP/2 正式 serve_connection 路径增加流式生产器分帧、连接/stream credit、producer/bytes budget、尾字段 HEADERS 和 SETTINGS 原子应用；表单/multipart writer 与单测源码。

    - [ ] 功能源码：HTTP/2 正常连接已接收 PRIORITY 和 HEADERS 中优先级，尾字段字段语义检查与 HPACK HEADERS/CONTINUATION 构造/解码，实际请求 Request.trailers 传到 handler；含本地单测源码。

    - [ ] 功能源码：正常 App 分页适配器和有界 limit/offset、内容协商媒体选择和 Vary、静态目录按显式 root 挂载并消费真实 Range/HEAD 文件响应。

    - [ ] 功能源码：RouteGroup 通过真实 App::add 支持前缀、嵌套、operationId、标签与共享参数，typed/form/parameters/multipart 直接采用，async/negotiated 经 qualify；单元源码。

    - [ ] 功能源码：同一路由可通过 add_negotiated 声明多个具体响应媒体，真实 Accept 选择、400/406 Problem Details 和 Vary: Accept，共用实际响应 schema。

    - [ ] 功能源码：add_form<In,Out> 接 application/x-www-form-urlencoded 的真实 CoreHTTP/cx-model 表单模型与 JSON 响应、Problem Details 和 OpenAPI，单测源码。

    - [ ] 功能源码：add_multipart/MultipartInput 真实解析 text/file 表单、拥有上传字节与 metadata、required/repeated/max_count、文本 scalar/cx-model、400/413/415/422 和同一 OpenAPI multipart schema，已登记单测/应用源码。

    - [ ] 功能源码：Parameter<T> 描述驱动真实路径/查询/header/cookie 类型绑定、optional 与 OpenAPI scalar schema，add_parameters 接 App handler 与字段错误单测源码。

    - [ ] 功能源码：已实现实际 typed JSON model handler 与 schema、parameter parsing、Problem Details 字段错误及单测源码。
- [ ] **32.3** 接入真实 handler、依赖注入、应用和请求作用域资源、middleware、错误处理、请求/响应拦截及可选认证扩展接口；统一同步与协作异步 handler 的所有权、取消和失败释放。

    - [ ] 功能源码：应用路由注册原生 JSON/Prometheus 统计端点及正常 middleware 的导出接口（含单元测试源码）。

    - [ ] 功能源码：OpenApiInfo named operation/media examples 接正式 openapi_document，实际资源模型与 generated schema 声明，源码测试。

    - [ ] 功能源码：OpenAPI 本地 schema 引用索引、流式测试客户端、真实 app middleware 请求指标、单测源码。

    - [ ] 功能源码：OpenAPI 路由元数据生成拥有型 C++ 客户端头，路径和 query 参数编码、请求头及 JSON body 消费，Runner --openapi-client 入口及单元源码。

    - [ ] 功能源码：由实际 HTTP Request/RequestContext 传递服务 stop token；TestClient cancel_with 与正常 async handler 统一 503 取消、唤醒 loop 和释放协程，Core SleepAwaiter 拥有型取消 gate 及单元源码。

    - [ ] 功能源码：BackgroundTasks 提供有限、拥有并按顺序执行的响应完成任务，App 请求上下文保留到共享 one-shot completion 释放，单任务失败不影响其余任务。

    - [ ] 功能源码：原生 CORS middleware 可配置允许来源、方法、请求头、暴露头、credentials 和拒绝模式，经 App::use 处理普通跨源 HTTP 响应与真实 OPTIONS 预检，附单元源码。

    - [ ] 功能源码：App lifespan 注册应用级资源 startup hook，正常 runner 及部分启动、服务和 callback 失败按逆序执行拥有型 cleanup，附单元测试源码。

    - [ ] 功能源码：拥有型 HttpError 接普通/typed JSON/typed parameter/async handler 和 middleware，显式 Problem Details 响应与通用内部错误，单元源码。

    - [ ] 功能源码：add_async 通过 Core EventLoop + Task 驱动协作式异步 handler、期限和回调预算；authorize 实际 route-local 策略/401/403，单测源码。

    - [ ] 功能源码：流式 handler 实际保留 owning RequestContext 及 scoped dependency 至 producer 随响应释放，生命周期单测源码。

    - [ ] 功能源码：已接既有 HTTP Pipeline middleware、显式 singleton/scoped DependencyRegistry 及每请求 owning DependencyScope 的真实 handler 集成，单测源码。
- [ ] **32.4** 提供实际 OpenAPI 3.1 文档生成，从已注册路由与模型描述输出 paths、operationId、parameters、requestBody、responses、schema、components、tags 和受支持的安全方案声明。提供本地 JSON 文档和可选交互式接口说明页面。
    - [x] 本机 Luna OpenAPI typed problem 文档契约 scoped：独立 Python 3/3 实际通过，集成复跑通过；不代表真实 HTTP 或 SDK handler。

    - [ ] 功能源码：原生 typed form API 接入单双值数组、optional 和嵌套字段模型语义。

    - [ ] 功能源码：可组合的关闭回调与 cooperative stop、OpenAPI 共享组件及递归引用装配（含单元测试源码）。

    - [ ] 功能源码：cx-api 普通 App 路由/中间件支持 request ID、应用定义的有界限流、ETag 条件读取/写入、按需 gzip 压缩，以及单元测试源码。

    - [ ] 功能源码：ResponseSpec.headers 的 OpenAPI Header Object、大小写不敏感的重复名称错误、可阅读文档和实际文件 Range/响应协商 header 声明与单元源码。

    - [ ] 功能源码：DocsPageOptions 可配置本地文档和 OpenAPI 路径，include_in_schema 控制公开 operation，文档路由自身隐藏，普通 OpenAPI 导出保留一致公开内容；单元测试源码。

    - [ ] 功能源码：多个响应媒体在 OpenAPI 同一 status 的 content 映射中公开；文档展示所有 representation，schemas/securitySchemes 分别进入规范 components 子对象。

    - [ ] 功能源码：本地 HTML docs 增 opt-in 同源 Try request 表单、路径/query/header/JSON 输入、显式发送和有界响应展示；typed JSON 路由增加实际 Problem Details 响应文档。

    - [ ] 功能源码：OpenApiInfo 支持 HTTP bearer/basic、apiKey 的 components.securitySchemes、全局及 operation-specific security requirements；与已有 schema 共存单测源码。

    - [ ] 功能源码：GET /docs 原生 HTML 路由说明页及 /openapi.json 本地链接，API 示例、页面转义和路由单元源码。

    - [ ] 功能源码：实际 OpenAPI 3.1 JSON 生成从已注册 metadata 写出 paths/parameters/requestBody/responses/components schema 引用，可提供 /openapi.json 路由，功能测试源码。
- [ ] **32.5** 实现自有 HTTP 服务运行时，复用 cx-net/cx-http/cx-async 的本机监听、连接、HTTP/1.1 请求处理、keep-alive、并发请求预算、超时、背压、graceful shutdown、实际启动与错误报告。按需推进 TLS、HTTP/2、WebSocket 和 streaming 响应。

    - [x] 功能源码：WebSocket 支持按服务器优先级协商子协议，会话可读取实际选定协议；主动关闭可等待对端关闭帧。真实 TCP API 路由与选择规则单元 2/2，覆盖重复请求字段、大小写、显式优先和双方关闭。

    - [ ] 功能源码：真实 TLS 本机服务支持 HTTP/2 ALPN h2、加密请求和协作 GOAWAY；HTTP/1.1 与 HTTP/2 的编译及本机运行测试。

    - [x] 功能源码：自有 cx-api TLS 服务复用工作线程与连接服务调度，三个独立 HTTPS 连接、正常退出与请求计数实际运行；API/HTTP 定向 19/19。

    - [x] 功能源码：HTTP 服务端统一连接传输抽象与可选 OpenSSL HTTPS，TLS 1.2+、ALPN 选择及真实 HTTP/1.1 本地传输；API/HTTP 定向 18/18。

    - [x] 功能源码：cx-api 的实际 HTTP/2 先验知识、WebSocket 收发与关闭、SSE 事件流本地网络测试均通过。

    - [ ] 功能源码：类型化重复 query/header 参数与多媒体类型模型响应协商组件及单元测试源码接入。

    - [ ] 功能源码：HTTP client 复用现有实际请求编码/响应读取，增加 read/write timeout、stop 与显式数字 loopback 本地调试入口（单元源码）。

    - [ ] 功能源码：HTTP/2 inbound trailer 与 graceful GOAWAY drain 接真实连接状态机，保留已接收 stream 至完成及末尾控制帧（含单元测试源码）。

    - [ ] 功能源码：HTTP Content-Disposition 助手、RFC 4647 语言查找、CookieJar 与缓存时效/再请求决策；API 增加显式 Bearer resolver 与 scopes、拥有型有界幂等请求 middleware；补公共包、模块与对应单测源码。

    - [ ] 功能源码：C++ 本机 TCP HTTP/2 App 路由与 HPACK 请求/响应、帧流、body 和 END_STREAM 测试源码；支持显式 cleartext prior-knowledge；TLS ALPN 和 HTTP/2 streaming 继续推进。

    - [ ] 功能源码：实际 CoreHTTP serve_connection / cx-api Runner 新增显式 h2c prior-knowledge 服务路径，client preface、SETTINGS、HPACK、HEADERS/CONTINUATION/DATA、stream 关联、窗口背压和缓冲型 App handler 响应。

    - [ ] 功能源码：HPACK 连接解码与可选编码接 RFC 7541 静态 Huffman 字节表，普通 HTTP/2 header 字面值路径、限制和单元源码；HTTP/2 请求伪头转换、连接状态/SETTINGS/stream window、响应分帧消费实际协议组件。

    - [ ] 功能源码：新增实际本机 TCP WebSocket 升级、文本和 close 回程单元源码与原生 echo 服务示例。

    - [ ] 功能源码：HTTP/1.1 连接正常 101 升级、WebSocket 服务器拥有型会话、分片文本/二进制、ping/pong 与 close、App 路由上下文生命周期及显式限额/取消。

    - [ ] 功能源码：cx-http 公开 WebSocket 握手/分帧、HTTP/2 帧和 preface、HPACK 非 Huffman 编解码及对应单元源码。

    - [ ] 功能源码：正常 API serve 的服务取消 token 进入已接受连接的 Request，停止后续 keep-alive 请求，真实本地连接测试源码。

    - [x] HTTP/2（先验知识 h2c）、WebSocket 收发与关闭、SSE 事件流已接入实际 API 服务运行路径，三个本地 loopback 单元实际通过。
- [ ] 尚待源码推进：更完整的 WebSocket 运行边界。

    - [ ] 功能源码：CoreHTTP server 仅在实际响应头、完整 body/stream/trailers 发送后触发共享 response completion，失败或取消释放捕获，真实 loopback 单元源码。

    - [ ] 功能源码：RunnerOptions 的请求解码字节、HTTP head/字段数、响应编码字节和 listener backlog 实际进入 CoreHTTP/Net 服务路径，参数/限额测试源码。

    - [ ] 功能源码：cx-api-files 的 add_file_route 注册明确选择的 FileRef，复用有界 CoreHTTP 文件/Range 处理，提供 200/206/416、Content-Range、If-Range 全量回退、OpenAPI 和真实 App/TestClient 单元源码。

    - [ ] 功能源码：实际 File/Path/FileRef 有界逐块 streaming_file_response，拥有文件句柄、已选媒体类型、文件下载元数据、准确 EOF 与错误释放；应用与单元源码。

    - [ ] 功能源码：原生 Server-Sent Events helper 复用已有 serialize_event 和 ResponseStream，实际 HTTP chunked 逐事件、EOF 与有界错误；TestClient、loopback、原生应用源码。

    - [ ] 功能源码：run_interruptible 将 SIGINT/SIGTERM 转为服务 stop token，真实启动、接受停止及连接 drain；生命周期 callback 错误处理和本地测试源码。

    - [ ] 功能源码：HTTP/1.1 keep-alive 支持有限连续请求和 Connection close，真实 chunked ResponseStream producer、trailers、EOF、错误与资源释放；逐块发送及同连接后继请求测试源码。

    - [ ] 功能源码：有界 native HTTP/1.1 server 源码复用现有 Request/Body/Response codec、own accepted stream、TCP accept_until 和 native read/write timeouts；默认一次请求/连接，真实 local server 单测源码。
    - [x] 定向测试源码与运行：CX HTTP WebSocket close 单元覆盖空 close、标准/应用状态码、1 字节无效 payload、保留/越界状态码、无效 UTF-8 reason 及 malformed close 后的 decoder failure；测试通过。
- [ ] **32.6** 提供显式 `cx api serve` 或工程服务启动入口，支持 cx.toml 服务配置、host/port、worker/connection 预算、环境及启动/关闭钩子，与普通 CX 构建运行图衔接。开发热重载、生产多 worker 和代理边界分阶段推进。

    - [ ] 功能源码：受管 HTTP worker 的 SSE 响应按解码片段实时转发。真实 TCP 用例在客户端收到首条事件前保持 worker 响应未结束，随后正常转发下一条并关闭；有限字节预算在逐段取走数据时仍有效。

    - [ ] 功能源码：本地 HTTP/1 worker 端点池按就绪 ID 轮转、移除、前门监听及真实端到端 HTTP 转发；清理连接级头并保留重复响应头；native.api 可选 proxy-port 与两实际 worker 进程路由测试。

    - [ ] 功能源码：受管实际子进程启动路径保留工作目录、完整环境、独立绑定、控制事件、退出结果及协作停止，原生 worker launcher 模块测试。

    - [ ] 功能源码：协作 worker 发布真实 IPv4/IPv6 绑定端点至同用户共享内存；两个子进程端口独立，父进程通过实际 HTTP 请求各自端点，随后协作停止。

    - [ ] 功能源码：同用户 IPC 启动就绪及协作停机；两个独立服务子进程通过事件发布就绪与完成关闭。

    - [x] 功能源码：自有 cx-api worker 同用户 IPC 就绪和协作停止事件、实际两独立子进程 startup/shutdown、正常退出及保留硬终止预算；两个新生命周期单元实际通过。

    - [x] 功能源码：cx-api 独立 WorkerPlan 启动真实 owned 子进程，保持完整显式环境、worker index、结构化运行参数、输出上限和退出状态，支持组取消与 native 启动错误。两进程单元与 API 模块实际 16/16。

    - [ ] 功能源码：cx-api 实际路由的 typed negotiated JSON 响应、OpenAPI operation 查询和显式 schema 引用、重复 query/header、游标分页、SSE 重播与 typed body 错误。

    - [ ] 功能源码：SSE 本地有界恢复缓冲与 OpenAPI operationId/path-method 查询实际接入 cx-api。

    - [x] 功能源码：cx api serve/openapi/client 已接真实原生项目构建运行、runner 配置、参数优先级、独立 owning 子环境和 app 生命周期；Windows/MSVC 和 GNU/CXC 入口、native 单元源码及配置文档已落地。当前交付本地单进程服务，请求并发使用 workers。

    - [ ] 功能源码：独立 worker invocation 计划含 RunnerRequest、argv/env、bind 策略和 shutdown budget，供正式服务启动扩展；多进程运行另行推进。

    - [ ] 功能源码：Runner --protocol http1|h2c 与工程 native.api.protocol 配置进入普通 server connection。

    - [x] 独立进程 worker 的显式参数、环境、组取消和退出回报已实际运行，API 模块 16/16。
- [ ] 尚待源码推进：生产级代理部署、跨机器接入与 TLS/WebSocket 转发边界。

    - [ ] 功能源码：cx.toml [native.api]、普通 run/MSVC、显式 cx api serve/openapi 支持传输层的 max-request-bytes/max-response-bytes/max-head-bytes/max-header-fields/listen-backlog 配置及覆盖。

    - [ ] 功能源码：显式 cx api serve/openapi 命令复用正常 CXC/GNU/MSVC native app 运行图、[native.api] 必需声明和直接运行选项覆盖，新增普通 CLI 与配置测试源码。

    - [ ] 功能源码：正常服务 runner 接入应用级 lifespan，worker drain 和 shutdown callback 后释放资源；OpenAPI-only 直接输出文档。

    - [ ] 功能源码：普通 CX dev run 与 run --watch 通过现有监控/真实产物启动图复用当前 [native.api] 配置与 CLI 覆盖，每轮重新加载工程配置，dev once 用例源码。

    - [ ] 功能源码：[native.api] 支持 host/port/workers/max-connections/io-timeout/keep-alive-requests，GNU/CXC 和现有 MSVC run 路径真实生成 argv，native.arguments 及 CLI 尾参数覆盖配置，项目与 CLI 用例源码。

    - [ ] 功能源码：runner 新增 --keep-alive-requests；workspace cx-api-example 接普通 native app 运行图，真实 --openapi/export 与本地服务运行入口。

    - [ ] 功能源码：实际 cx-api runner 本地 numeric host/port、workers、连接限额、I/O timeout、启动/停止 callbacks 及 --openapi 输出源码。
- [ ] **32.7** 接入日志、可定位诊断、测试客户端、依赖替换和 API 单元/集成测试源码。提供原生 REST 应用、OpenAPI 输出、C++/Cpp2 模型与生命周期示例，并按需在 CX 自己的应用或本地服务中采用。

    - [x] 功能源码：cx-api WebSocket 会话按协议错误、非法 UTF-8、消息超限和处理器失败分别发送 1002、1007、1009 和 1011 关闭帧。Linux 与 Windows 的错误关闭、回环及子协议选择用例通过。

    - [x] 功能源码：cx-api 的 HTTP/2 流在对端初始窗口为零时延后启动 SSE 生产者，同时可响应 PING。实际 TCP 用例在收到 WINDOW_UPDATE 后按序发送两个事件并正常结束；已声明零长度的空流也通过无 DATA 额度结束的单元。

    - [x] 功能源码：Linux 与 Windows 的 worker SSE 代理均通过真实环回用例，覆盖首事件即时到达、后续事件、普通 HTTP 转发、直接 SSE、WebSocket 和子协议协商，每个平台六项。

    - [ ] 功能源码：API TestClient 完整收集响应后使用同一个 BackgroundTasks completion，任务报告、失败、复制/取消及依赖寿命单元测试源码。

    - [ ] 功能源码：可选 cx-api-logging/cx.api.logging/CX::APILogging 访问日志 middleware 与正常 App/TestClient、原生服务范例接线及内存 sink 单元源码。

    - [ ] 功能源码：TestClient 实际覆盖 CORS 默认策略、同源/跨域、Vary、credentials、预检与响应流保留，并提供 C++ 使用例。

    - [x] 功能源码：真实 API + TestClient + cx-test 联合原生工程示例，普通 cx test -p cx-api-test-example 通过自有 runner 执行声明式用例。（32B Linux：实际 v16 选取原生包，3/3 声明式用例与独立真实运行插桩通过，草稿完成；仅进程内 App，非远端或安装。）

    - [ ] 功能源码：TestClient 直接调用实际 App::dispatch，构造 query/header/body，显式有界收集 streaming 和 trailer；测试客户端、日志/协议 API 示例及 Cpp2 文档输出源码。

    - [ ] 功能源码：补充 OpenAPI 本地文档页、HTTP streaming 与请求依赖生命周期测试源码，API 原生示例及 docs/api/cx-api.md。

    - [ ] 功能源码：cx-api typed JSON Echo 示例连实际路由、OpenAPI、服务 runner 与 cx-logging，已登记 CMake target 及单元测试源码。

## 33　CxAanalyzer：自有静态分析与类型语义引擎
- [x] 33B：MemoryRegionQuery 保留真实 CXC memoryInitialization/copyLifetimeEffects typed arrays 与 coverage，slot filter 仅显式 nested ranges；实际 unmodified cxc-copy-range producer facts + host C++23 query exact/unknown/absent/zero/malformed通过（33B草稿）；不推断 alias 或安全。
- [x] 33B：actual native CXC syntax-only producer →真实自举 v11 public cx analyzer query memoryRegions 三函数，copyLifetimeEffects/memoryInitialization原始 rows+coverage exact，provesNoAlias=false；33B草稿/实际 CLI fixture通过，无 packaged旧 CXC/全安全声明。
- [x] 33B：lifetime_timeline 对真实 producer 已知阶段 temporary 显式 numeric selector 与 direct array coverage reported/absent/count，未知/错型不 spoof，旧 temp 及排序不变；实际 native returnPointerOrigins/empty producer facts + host fixture通过，33B草稿，非 full lifetime proof。
- [x] 33B：lifetime stackAddressStores exact valueTemp/slot、raw destination/addressTemp 区分，reported count与absent/unknown保留；实际 native syntax-only global/unknown stores facts + host timeline通过，33B草稿，非 escape/dangling proof。
- [x] 33B：localMemoryRanges producer unknown sentinel 不可当有效 slot/temp selector，合法 ID0/原始 raw arrays/unknown transfer 保留；真实 CXC v1 facts 和 host projection 旧失败/新通过，33B草稿，不推断 safety。
- [x] 33B：MemoryRegionQuery explicit transferSourceOffset/DestinationOffset/Relation 仅精确 numeric in memoryTransferOverlap，unknown不等于0，coverage/raw保留，实际新 CXC producer facts + host fixture通过（33B草稿），不推断 alias/safety。
- [x] 33B：pointerOriginValues 仅实际 completed/computed pointerOrigins.rows，保留 per-value unknown/origins/order，独立现有 dereferences；实际最新 CXC unmodified facts + host C++23 temp/empty/invalid selectors通过，33B草稿，不推断 slot/alias/safety。
- [x] 33B：真实当前 CXC syntax-only 原始 pointerNullness/lifetimeTimeline 到真实 selfbuilt v12 public analyzer 两组实测 PASS；精确 IDs 与 raw coverage，33B草稿，非 source-level proof。
- [x] 33B：实际 CXC LowIR value types metadata，temp/slot namespace 同编号精确区分，原始 CPU stage/definition/width/alignment 保留；真实报告+host C++23 通过（33B草稿），非源级类型兼容或证明。
- [x] 33B：range query pointerNullness completed computed per-temp rows，精确 native numeric temporary excluding sentinel，state unknown0保留、coverage/budget/branch unchanged；actual CXC producer + C++23 host fixture通过，33B草稿，非 deref safety proof。
- [x] 33B/06A：localInitializationPartitions 仅 actual completed computed partitions/explicit slot membership，unsupported/empty/absent/incomplete 不混，真实 macro CXC producer 0/1/2 & host query fixture通过，33B草稿，不推断 init 或安全。
- [x] 33B：localStoreLivenessDetails 原始 scope/unsupported/status metadata 保留，过滤 rows不抹掉缺口；真实 native cxc-dependent-variable-template-3 producer+host exact coverage/absent/unknown控制通过，33B草稿，非完整 liveness proof。
- [x] 33B：memoryCopies 原始 CopyObject/ZeroInit typed source/destination Kind+Index、extentKnown/bytes/overlap projection，selector Temp/Slot精确kind/ID，None/symbol/sentinel不误匹配；actual native report & host fixture pass（Slot正例为单元控制），33B草稿，非 copy safety。
- [x] 33B：indexRanges 只在 explicit batch computed/completed 时查询，原始 fixed/unknown/null slot 与 batch coverage 保留，精确 instruction/slot ID，实际 CXC report 七记录及 host fixture正负通过，33B草稿，无 deref/alias 证明。
- [x] 33B：useDef computed/completed projection 独立 reachingDefinitions，exact instruction 与 explicit instruction-kind definition selector，parameter/null/value raw保留无 slot/temp 推断；actual CXC report parameter0/null+六指令定义及 host fixture通过，33B草稿，无 dependency/safety completeness。
- [x] 33B：phiEdgeRanges sourceTemp:null 精确匹配 explicit null 而非缺字段，numeric/无 filter 保留、非法字符串拒绝，实际 host（33B草稿）；非新 native producer。
- [x] 33B：typeContext 显式 owner/alias/underlying/qualification/pointee 关系保留 report-local 引用、位置、未知与限额，实际 host query 测试（33B草稿）；非所有关系真实 producer。
- [x] 33B：callableSignature 区分截断 type graph limited 与完整图 unresolved，保留 resolved siblings/typeId，不推断 native viability；实际 host type_graph→callable_signature（33B草稿）。
- [x] 33B：constraint legacy range 拒绝负/非整数 length 及 offset+length overflow，半开区间、显式零/省略 length 点保留，实际 GNU C++23 host（tests/cxanalyzer_constraint_query.cpp、33B草稿）；非 native 约束求解。
- [x] 33B：callGraph/callPath defined target kind 与 explicit nondefined/unknown 区分，防止虚构可达性/递归；实际 host 3 正9负（tests/cxanalyzer_call_target_kind.cpp、33B草稿）；保留原 unavailable evidence，非新 producer 联合。
- [x] 33B：真实新 CXC template constraint context 到实际 host CxAnalyzer 保留真实 template head/参数，predicateKnown=false/normalization0/satisfiability unavailable 不推断，unknown/stale 拒绝实际 CLI exit0（33B草稿）；非 predicate/solver 支持。
- [x] 33B：真实新 native cxc-p0848 LowIR direct call graph 到实际 host CxAnalyzer 两边路径、原始 instruction ID、限深 unknown 与 disconnected reported-edge not-reachable，CLI exit0（33B草稿），非全程序可达性。
- [x] 33B：真实 CXC 同名局部 int/double 实体到实际 CxAnalyzer 名称歧义、精确 ID、未找到查询通过，保留报告本地类型/实体身份，不杜撰 occurrences（tests/cxanalyzer_cxc_entity_identity_cli.py、33B草稿）。
- [x] 33B：实际新版 CXC 调用事实→恢复 host CxAnalyzer kind=call 查询，真实有序参数 int/double、canonical long int 返回、非变参 arity、原 report-local type ID/material 精确匹配，未知 comment 及 stale 版本拒绝，未推断 compatibility；实际 CLI 测试通过（`tests/cxanalyzer_cxc_call_context_cli.py`、33B草稿）。
- [x] 33B：workspace diagnostic projection 对 CRLF interior/malformed UTF8 保留 unsupported-byte-range 原 diagnostic，不丢弃有效 sibling、不创建无效 group，旧版本拒绝与合法位置实际 host 测试通过（`tests/editor_analyzer_workspace_diagnostics.cpp`、33B 草稿）；非新 CXC producer。
- [x] 33B：computed type query 拒绝 zero one-based 行列与非 byte 明确单位；真实 CXC computed type observation 的 record/ID 精确匹配与反例实际 host 测试通过（`tests/cxanalyzer_type_context_query.cpp`、33B 草稿），未猜未知类型。
- [x] 33B：真实 SDK CXC optional facts → 实际新版 CxAnalyzer 类型来源/ID/spelling/provider/provenance 和 stale version 拒绝实测通过（`tests/cxlint_cxc_optional_sdk_cli.py`、33B 草稿），非 full C++ checker 或 optional flow proof。

- [x] CTU find_ctu_function 明确 in-place optional<Json> 复制，保存命中值、空表/材料/符号不匹配及拷贝隔离；实际 GNU C++23 定向宿主七组 CTU 测试通过。CXC 自身模块编译继续独立验收。


目标　交付 CX 自有 CxAanalyzer，承担 CXLINT 之外的类型检查、语义分析、路径敏感分析、跨过程分析、全工程增量语义查询和高级缺陷检测。借鉴 Clang Static Analyzer 的控制流、抽象/符号状态、跨翻译单元分析与可定位诊断，以及 rust-analyzer 的增量语义数据库、项目模型、类型推断和编辑器查询架构。复用 CXC 已有真实前端与 LowIR 语义，供 CX 工程、语言服务器、调试配套工具、CI 和无头 Agent 共享。

- [ ] **33.1** 建立 CxAanalyzer 原生独立组件、公共 API、`cx analyzer` 工程入口及独立 `cxanalyzer` 可执行组件。提供 typecheck/analyze/query/capabilities 及 JSON/终端诊断出口，按项目目标、配置、语言标准和分析能力选择真实实现。

    - [ ] 功能源码：独立 cx-analyzer 库、CX::Analyzer、native cxanalyzer 应用及 cx analyzer analyze/typecheck/query/capabilities；同一 owning 实现/CLI 和明确材料输入、JSON/源测试。
- [ ] **33.2** 建立基于 CXC 前端的统一语义 IR/类型检查能力，消费真实 AST、作用域、实体/类型 identity、模板/概念/约束、重载、constexpr、契约及模块事实。实现声明类型、推导类型、期望类型、转换、类型不匹配与不完整源文件的结构化诊断；C/C++、Cpp2 和 C++23/26/29 按实际语言子集交付。

    - [x] 功能源码：CXC 原生 typeAttributes 从实语义类型对象记录数组/向量范围、目标、函数 cv/ref、noexcept 和可变大小。CxAanalyzer 类型结构查询 27/27、CXC 类型事实模块 4/4。

    - [x] 功能源码：CxAanalyzer 从 CXC 稳定类型图解析直接和包装的函数签名、参数、返回类型及部分事实；语义查询模块 26/26。

    - [x] 功能源码：CXC editor facts 为现有全部 TypeKind 增加稳定类型名称，包括指针、引用、member-pointer、function、模板、pack 等；编译器类型事实模块 3/3，正常事实发射源编译。

    - [ ] 功能源码：CXC 原生 TypeTable 身份记录包含成员指针所属类与模板参数包成员，正常 editor facts 写出 owner/pack 类型关系。

    - [ ] 功能源码：normal Analyzer constraintContext 查询保留 CXC真实 template/concept constraintContext 与报告内候选/重载记录的 material-local identity 和实际位置，未取得的约束满足状态保留 unknown。

    - [ ] 功能源码：Analyzer normal Context 查询 typeContext 与 entities 消费真实 CXC report-local computed/declared/expected/call types、实体 ID/occurrence 和物理范围。
    - [x] typeContext 原生 helper 物理 byteOffset scoped：真实新 CXC 主文档/包含头 UTF8 前缀、半开范围 begin/inner/last 和 exclusive end/foreign file 真实 10 次查询，实际 packaged SDK 3 TU 单元+插桩2/2，legacy 精确/缺失/无效选择保持，33B 草稿；公开 CX CLI 和 entities 整体仍待验收。

    - [ ] 功能源码：Analyzer 直接优先使用 compiler observation 的实际 physical file 与独占结束的 identifier byte range，保留 UTF-8 字节边界和拥有文档约束；CPP2 presumed point 与生成 C++ 物理范围分属真实源，源码测试覆盖跨文件及未知物理文件。

    - [ ] 功能源码：CxAanalyzer 正常 typeGraph 查询消费 owning CXC 原生 type table 与 report-local typeId，保留 element/parameters 及明确未知类型，真实材料选择与源测试。

    - [ ] 功能源码：CXC actual identifier physical range 及绑定名称位置进入 Analyzer 原生 type/source query；已知完整范围支持内部 byte point，无法确定时保留原 source point。

    - [ ] 功能源码：真实 CXC semantic/compile/diagnostic/overload/LowIR/normalized facts 消费，computed/declared/expected/context、真实 conversion diagnostic 与重载 ambiguous/no-viable-candidate 产生类型诊断。
- [ ] **33.3** 建立项目级语义数据库与查询依赖图，纳入 CX workspace、编译上下文、生成文件、头文件、模块/BMI、宏及 Cpp2 源映射。支持未保存文档、增量更新、查询快照、取消与明确失效；将编译器拥有的真实声明身份和类型事实供后续分析共享。

    - [ ] 功能源码：工程级 projectInvalidation 查询与陈旧输入原因输出，使用已有工程上下文和保守依赖图。

    - [ ] 功能源码：明确 caller-provided document/translation/material dependency graph 的版本变化和 owning reverse affected reason path 查询，保留 cycles/预算/unknown。

    - [ ] 功能源码：按正常 check 的项目材料及显式源文本输入维持语义快照，提供本地 normal project refresh 和失效状态。

    - [ ] 功能源码：CxAanalyzer owning Context 以 document/version/snapshot 和 report/material 保持局部类型身份，明确 material 失效与源绑定并接当前项目事实。
- [ ] **33.4** 推进 CFG、SSA/LowIR 的路径敏感静态分析，建立抽象/符号值域、约束状态、可行分支、状态汇合与路径预算；实现可解释的初始化、整数范围、指针空值、数组/容器边界、alias 与区域/对象模型。

    - [x] 功能源码：实际 CXC LowIR CFG 原始块 ID、可行边、blockSchedule 路径枚举接入 Analyzer 正常锁查询；真实分支与互斥分支、路径预算单元通过。

    - [ ] 功能源码：CxAanalyzer memoryRegions 查询实际 CXC reachingDefinitions 的 load、局部 slot 与描述的候选 store IDs，支持 definition/instruction/slot 联合选择和原始 coverage。

    - [ ] 功能源码：CxAanalyzer 实际 CXC phiIncomingConstants 读取、按函数及入边查询、快照语义和边界。

    - [x] 功能源码：真实 LowIR 事实生产模块 8 项单元与汇总测试通过。

    - [x] 功能源码：Phi 边值域的 CXC 计算和 Analyzer query 单测通过。

    - [ ] 功能源码：实际签名宽度的 signed branch range、显式空指针比较 nullBranchEdges 和真实 CopyObject 局部区段 overlap fact 纳入 LowIR normal report。

    - [ ] 功能源码：normal Analyzer ranges/memoryRegions 从实际 LowIR signed/unsigned ranges、known bits、affine loops、slot overlap/store/alias 数据查询。

    - [ ] 功能源码：LowIR 已知位、条件边精确 unsigned range 和真实局部 slot 范围交叠记录已接普通编译事实报告及单元源码。

    - [ ] 功能源码：真实 LowIR 局部直接 store overwrite standalone facts 进入普通 CXC 报告，保留未覆盖指令和原始内存操作身份。

    - [ ] 功能源码：真实 LowIR 初始化、空值、索引、signed ranges、CFG 可达和结构化原因，以及 nativeStrictLifetime/nativeExceptionFlow 消费；保留 stage、instruction、slot、temporary 及路径能力边界。

    - [ ] 功能源码：CXC 原生 LowIR facts 已输出真实局部 stack epoch 与 CFG 分析观察、声明式 handler 结构路径和实际源材料，提供 CxAanalyzer 可消费的 typed fields。
- [ ] **33.5** 建立跨过程及跨翻译单元分析：真实调用图、函数效应/合约摘要、参数与返回值传播、逃逸/别名、全局状态、递归、虚调用、模板实例化和间接调用。无法确定的目标、外部库及 ABI 边界保留明确的 unknown/unsupported 状态。

    - [x] 功能源码与定向测试：CxAanalyzer 的现有 callGraph 查询支持按目标 symbol 给出有界最短直接调用路径，保留真实调用点事实和报告局部身份；对缺失边或遍历截断返回 unknown，相关单元通过。


    - [ ] 功能源码：CXC 对直接传入全局数据符号的指针来源产生明确原生事实；真实 LowIR 直接参数回传 alias 查询可追溯全局对象。

    - [x] 功能源码：CxAanalyzer 实际 query 消费 CXC 原生阶段生成的 3 份 LowIR 事实、归档选取和 COFF 候选报告，跨 3 个翻译单元构造 2 条调用边并传播全局写入效应；跨项目集成测试实际运行通过。

    - [x] 功能源码：实际 CXC COFF 链接候选与选择身份可经显式 native object/symbol → material/LowIR symbol 映射生成 CTU link edges；Context coffCtuLinks 和 ctuEffects(coffLinks) 正常入口及跨单元 may-effect 传播，分析器定向 25/25。

    - [ ] 功能源码：CxAanalyzer Context 的 callPath 支持同一真实 CXC LowIR 程序的源映射最短静态调用链、显式指令身份、未知边、深度/节点上限和闭环。

    - [ ] 功能源码：CxAanalyzer 直接调用的副作用覆盖信息，包括调用者、被调目标、摘要与不完整边界、读写和异常传播。

    - [x] 功能源码：保守调用效应覆盖、有无完整调用边界、Phi 常量与整数转换事实的 11 项 LowIR 模块测试通过。

    - [ ] 功能源码：跨过程调用效应投影接入实际 LowIR interprocedural 分析报告，保留覆盖完整性、读取、写入和 unwind 状态，附单元测试源码。

    - [x] 功能源码：跨过程调用常量、返回别名及 unwind 调用摘要纳入 LowIR 正常报告，模块测试通过。

    - [x] 功能源码：directCallConstants、directReturnAliases、unwindCalls 的 Analyzer 查询单测通过，CXC 对应七个新 LowIR 功能单测通过。

    - [x] 功能源码：源码实现 returnOrigins、cleanupExits 与跨过程直接返回别名报告字段，前两项 Analyzer 模块单测已通过。

    - [ ] 功能源码：CXC Program 实际 callArgumentOrigins 与函数 returnPointerOrigins 从真实 Call/Return、符号、参数 ordinal、pointer origin 记录跨过程输入及返回来源，未知边界保持 unknown。

    - [ ] 功能源码：CxAanalyzer 新增真实 Program callGraph 查询及显式已解析 linker linkEdges 的 CTU effect closure，保留 material+symbol 身份、未知边界与递归，普通 CLI/共享查询和单位源码。

    - [ ] 功能源码：CXC 实际 Program direct-definition call graph SCC 效应闭包输出 interproceduralEffects，保留真实 LowIR SymbolId、局部统计、may-effects、递归/可达定义及外部/未解析/间接调用覆盖，不累加递归次数。原生 analysis、native SDK 源表和 unit 源码。
- [ ] **33.6** 推进实际静态缺陷分析，覆盖内存与资源寿命、泄漏、悬空引用/迭代器、越界、未初始化、空值/optional、算术与转换、异常与析构、所有权转移、错误处理及不可达控制流。诊断基于真实语义或数据流证据，可追溯相关分支、声明及对象。

    - [ ] 功能源码：CXC LowIR 的真实整数除零、带符号最小值除余 -1、移位计数越界事实接入 CxAanalyzer 原生诊断、精确源码坐标、reason 与 arithmetic 规则组；未知可达性保持 advisory。

    - [ ] 功能源码：实际异常 cleanupExitPaths 的可达退出摘要供 Analyzer exception flow 共享，保留 may-reach 与预算。

    - [ ] 功能源码：实际编译报告 lifetimeTimeline、exceptionFlow 及 diagnosticPaths 拥有型来源和相关解释查询，保留缺失材料边界；各类源单测登记。

    - [ ] 功能源码：Analyzer 直接消费真实 nativeStrictLifetime proven-violation、advisory/unsupported 和原生异常来源；拥有 diagnostics/pathReasons 及单元源码。

    - [ ] 功能源码：nativeStrictLifetime 保留稳定规则编号、proven-violation/advisory/unsupported、allocation/restore/instruction 和 byte source point；独立 native 源测试。
- [ ] **33.7** 建立并发分析子集：借用跨任务、线程所有权、共享对象/内部可变性、锁/原子操作、同步边界与数据竞争风险。与 CX Strict 的真实规则和诊断身份共享事实，明确模型与支持范围。

    - [x] 功能源码：CxAanalyzer 的 lockOrder 查询沿 LowIR 可行路径输出重复获取与缺少已观察获取的释放候选，并保留当前和前次指令位置。单元测试及 CXC 真实事实到 cxanalyzer 的命令用例通过，含互斥分支和路径预算。

    - [x] 功能源码：每条可行 CFG 路径分别传播实际已持有锁，锁顺序候选与循环保留指令证据；真实跨基本块 CLI 联合测试，Analyzer 30/30。

    - [x] 功能源码：显式 acquire/release API 符号与编译器全局参数来源驱动的直线 CFG 锁顺序边及候选循环；定位实际调用指令并记录未知覆盖，真实 CXC LowIR → CxAanalyzer CLI 两锁反向顺序测试通过。

    - [ ] 功能源码：LowIR 原生报告提供同一全局存储对象上普通和原子访问的访问种类、函数、指令来源及访问组合，覆盖读写与不同对象隔离。

    - [x] 功能源码：atomicCandidates 接入实际 LowIR 候选事实，Analyzer 模块单测已通过。

    - [ ] 功能源码：真实原子指令的 address temp、内存顺序与明确唯一 storage origin 形成有界 release/acquire candidate 查询，仅作为 potential pair；保留 unknown origin。

    - [ ] 功能源码：原生 atomics 查询消费 CXC 实际 opcode/order/effect 与传播的 atomic coverage，保留材料与函数符号，源单元，后续竞争分析按真实同步模型推进。
- [ ] **33.8** 统一 CxAanalyzer 检查器注册、稳定 CX 诊断编号、严重级别、路径事件、相关位置和解释；项目可配置规则组、分析预算、系统头/第三方 provider 范围与显式局部抑制。CXLINT 继续负责自身规则集并可消费 CxAanalyzer 的语义结果。

    - [x] 功能源码：CXLINT 消费 CxAanalyzer 实际 Context report 的稳定诊断编号、严重级别、源码版本和 path reason；定向模块 10/10。

    - [ ] 功能源码：CxAanalyzer 支持 [analyzer.diagnostics] 显式 code/source/半开字节区间/reason 局部抑制，保留原始证据与 suppressedDiagnostics，并接入 schema 和原有预算策略。

    - [ ] 功能源码：真实 [analyzer] 项目和 overlay diagnostics policy，normal check CXC semantic fact provider 与显式 lowir 开关、诊断 severity/filter 和实际 fail-on-error。

    - [ ] 功能源码：CxAanalyzer owning diagnostic policy、code alias、severity/group/budget 与 explain reason helper/源单元、正常共享查询；项目配置接线持续。

    - [ ] 功能源码：分析诊断/路径原因提供 analysisContext、报告材料身份、源位置和覆盖状态，统一 native CLI 与 Editor request 源码。
- [ ] **33.9** 将 CxAanalyzer 真实语义查询接入 CXLSP、CXTSP 和无头 Agent，提供共享的 symbol/type/constraint/ownership/call graph snapshots、精确源位置、workspace diagnostics、请求取消及增量更新。编辑器按实际分析能力宣告服务。

    - [ ] 功能源码：共享 Analyzer 请求 Schema 与 Context capability 提供 callPath，原生查询保留报告材料和 snapshot。

    - [ ] 功能源码：共享 Context memoryRegions 请求可直接按实际 definition 指令和使用点查询，正常 analyzer request Schema 已公布。

    - [ ] 功能源码：复用当前原生 C++/Cpp2 事实，以相同的请求处理函数提供重载和类型转换语义查询。

    - [ ] 功能源码：CxAanalyzer typeShapes 查询从单个实际 CXC report 原样消费设备执行记录，可按 report-local 源/目标类型 ID 查询实际结构 equality/different/unknown。

    - [ ] 功能源码：CxAanalyzer 正常查询新增 typeGraph/callGraph/ctuEffects/atomics/ownership/explain，合用原始报告材料、一致 snapshot 和 source tests。

    - [ ] 功能源码：CxAanalyzer 正常 effects 查询直接消费 CXC interproceduralEffects 的 report-local symbol、函数名、调用边、实际 effect 与 coverage，并保留材料身份，CLI/协议共享分析与源单元。

    - [ ] 功能源码：CXLSP/CXTSP 显式共享 analyzer session，cx/analyze、cx/analyzerQuery、cx/analyzerCapabilities 与标准类型查询使用 owning Context，真实 source snapshot/document invalidation。
- [ ] **33.10** 接入已有 CXC CPU/GPU 编译分析架构，逐步把适合并行的符号/type 查询、数据流传播、别名/生命周期和 IR 分阶段计算落入实际分析后端；按设备、规则与目标报告真实执行路径、失败和回退。

    - [ ] 功能源码：项目可以用 [analyzer].compile-device 选择 cpu、gpu 或 auto，并可显式选用 CPS 安装的 cxc-cuda。正常 cx check、项目显式刷新、CXTSP 刷新均已在 RTX 4050 上取得 GPU 类型与作用域事实。报告保留实际执行设备与失败原因。

    - [ ] 功能源码：普通 CXC CUDA 构建在 RTX 4050 上通过真实前端作用域查找和类型形状查询，结构化语义报告明确标记 GPU。

    - [ ] 功能源码：CXC 原生语义报告在现有设备选择下执行真实 typeShapeQueries，供后续 Analyzer/CXTSP 查询共享；不扩展为未实现语义检查。
- [ ] **33.11** 交付与 CX 原生项目模型、`cx.toml` 的 `[analyzer]` 配置、`cx check`、CI、结构化报告和离线工具安装的正常调用路径；CXC/CX 自身项目实际采用。

    - [ ] 功能源码：正常工程测试覆盖 CX 对编译参数的衔接、可选设备配置、语义报告、项目刷新以及 CXTSP 的类型查询。

    - [ ] 功能源码：CxAanalyzer 正常 query 支持 coffCtuLinks 及直接 ctuEffects(coffLinks)，基于明确报告内 native identity，基准快照身份使用当前 Context 的实际 materialId。

    - [ ] 功能源码：CX 原生 analyzer test workspace、正常 check/publisher/explicit project refresh、真实 argv/target/profile/context source inventory 与独立 CLI 接口；CMake/native/CLI 单测源码。

    - [ ] 功能源码：[analyzer] 项目配置接 normal check 与 CXLSP/CXTSP 刷新；CXC 参数来自已有真实编译上下文，保留生成源与原文件归属。
- [ ] **33.12** 编写独立 Type checker、语义数据库/增量查询、CFG/符号状态、跨过程/CTU、缺陷检查器、协议与正常工程入口的单元测试源码和正反源程序示例；分阶段扩展可表达语言构造和平台，功能实现优先。

    - [x] 功能源码：新增四项 direct-call constant、Phi edge、direct-return alias、unwind call 查询后，Analyzer 16 项单元测试全部通过。

    - [x] 功能源码：CxAanalyzer 独立查询模块 12 项源码单测全部编译运行通过，覆盖返回来源、原子候选、异常退出、值域、内存区域、类型上下文、寿命、异常流、语义实体、依赖失效、路径和约束。

    - [ ] 功能源码：cx-native-analyzer-test 原生 CX_TEST + run_main(JSON) workspace 及 project refresh、三 editor helper 和真实物理范围单元/CLI 源码。

    - [ ] 功能源码：cxanalyzer_context.cpp、cxanalyzer_lowir.cpp、cxanalyzer_command.cpp、editor_analyzer.cpp、cxanalyzer_cli.py CMake/native/协议测试源码及文档已登记。

参考资料　[Clang Static Analyzer](https://clang.llvm.org/docs/ClangStaticAnalyzer.html) · [rust-analyzer Architecture](https://rust-analyzer.github.io/book/contributing/architecture.html) · [rust-analyzer Developer Guide](https://rust-analyzer.github.io/book/contributing/guide.html)。


- [x] 04B：实际 selfbuilt v11 native.tests 多 invocation 独立 label/filter/repetition，单一原生程序、exact case 仅目标 invocation、锁保持；既有 CI 测试与04B草稿，新增 scoped 测试实际通过。

- [x] 04B：实际 v11 native registry fail-fast/no-match/module boundary，未执行用例不虚构、空选择真实错误、无导入图拒绝、锁不变化；新增 scoped regression 实际通过，04B草稿。

- [x] 04B：真实 v11 native test 编译/链接失败阻断旧 binary、无虚假用例，修复后准确执行一次、lock 不变，实际 scoped 回归通过及04B草稿。

- [x] 28B/04B：真实 v11 CPS 未物化 resource ownership 查询，组件过滤、排序、缺失组件、错误包与重复路径拒绝实际通过；无实际安装声明，草稿。

- [x] 31A：串行/并行 registry selection 取消阻断后续 callback/body，零选中仍 cancelled exit2，实际 v11 C++29 原生 regression 1 executable 通过，31A草稿。
- [x] 15A：fatal/fatal error/error canonical severity 分组与实例化 attachment 一致，原始诊断保留，错型/无关 warning/note 拒绝；真实 host sidecar projection 测试通过，15A草稿，非实际 compiler producer 声明。
- [x] 01A：真实 selfbuilt v13 显式 manifest add/remove/pkg tree/update/pkg why 与 sibling caller 所有权/回滚，local edit 2/2、update/why 2/2、CLI discovery PASS（01A草稿），无网络。

- [x] 13B：reference generator 和 Node renderer overload anchor grammar 一致，精确 producer composite identity 保留；实际 Python→Node 两个特殊合法 anchor、8个 whitespace/control 拒绝、duplicate control 通过（13B草稿），合成 metadata 不宣称真实 export 或发布。

- [x] 30A：ReconfigurableSink child write/flush/retirement std/非标准异常归一 typed io，失败切换保留原 owner/level，后续健康切换成功；真实 v11 C++29 native 1 executable 与 metadata通过，30A草稿。

- [x] 30A：ReconfigurableSink enabled/write_selected 共用 severity filter，off/超界不转发且过滤成功；真实 v11 C++29 64 level/threshold 组合及直接 off 控制，1 executable pass（30A草稿）。

- [x] 18A：Ring try_emplace/discard_front 支持不可移动元素、FIFO环绕、满/零容量错误、析构和重用；实际 host 与 SDK C++29 119 checks 编译链接运行通过（18A草稿），非完整 Strict/module。

- [x] 13B：doc reference 末尾 signed/unsigned 不是参数名，long 不误匹配 long unsigned，具名参数保持；真实 host C++23 生产 parser+index synthetic rows PASS（13B草稿），非 canonical C++ type equivalence。
- [x] 30B：Async sink concurrent close 序列化 join/首个已发布 drain/cancel 决定，已有 worker self-close拒绝；实际 v11 C++29 latch fixture 四并发 close、精确交付/丢弃通过（30B草稿）。

- [x] 30B：Async sink worker write 与外部 flush 共享独立 callback mutex，queue lock 释放；真实 v11 C++29 gate fixture 三事件准确投递、两 flush、零重叠/丢弃/失败通过（30B草稿），非 reentrant/current destruction/deadline 保证。

- [x] 16A：无序 string-key 字典的 typed JSON encode/decode/schema、确定性有效输出、类型错误位置/对象类型/数量限制；真实 host C++23 和 SDK C++29 定向编译链接跑测通过（tests/model_variant_json.cpp、16A草稿），非完整 reflection/Capnp/module。

- [x] 16A：std::unordered_map<string,T> typed JSON encode/decode/schema，合法输出不受 bucket/插入顺序影响，字段路径/对象类型/长度/max_items；实际 host C++23 与 SDK C++29 编译链接运行通过（16A草稿），非 Capnp/reflection/module 全覆盖。

- [x] 13B：显式 API package/module 不同即保留独立同名/位置/USR；同 scope duplicate 合并、不同 USR 分离；实际 host C++23 production index + synthetic rows PASS（13B草稿），非真实 producer/export。

- [x] 16A：deque typed JSON 序列、顺序和重复/nullable item 保持、Schema 数组和长度、索引错误路径、集合限制；真实 host C++23 与 SDK C++29 定向编译链接运行通过（tests/model_variant_json.cpp、16A草稿），非完整 reflection/Capnp/module。

- [x] 16A：std::deque<T> typed JSON/array schema，nullable/repeated 保顺序、min/maxItems、max_items、错误 index，reserve 仅支持容器调用；实际 host/SDK C++29 编译链接运行通过（16A草稿），非 full reflection/module/Capnp。

- [x] 31B：聚合 cancelled shard 同 canonical message 只一个聚合 cancellation point；各 shard JSON true，非取消同文错误保留独立；实际 v11 C++29 merge 9 compiled/1 executable pass，JUnit/TAP/JSON 控制（31B草稿）。

- [x] 28B：resource staged root 尾分隔符/final dot/文件系统 root 等价规范化，目录 destination 与 root-as-file 拒绝；实际 SDK C++29 3正2负 native model PASS（28B草稿），非实际 copy/Windows。
- [x] 15B：诊断光标只在有效 display mapping 或合法 ASCII fallback，invalid UTF8 interior/未知 backend unit保留原坐标与摘录，不显示误导 caret，无效 end单 caret；实际 host C++23 production+synthetic coordinate fixtures PASS（15B草稿）。
- [x] 03A：C++23 P0849R8 typed auto(x)/auto{x} decay-copy，实际新 native relink修复 const accessor 后通过 scalar/class explicit copy、array/function decay、constexpr/native 与四负例（CXC03A草稿），非 broader constant-folding/macro。

- [x] 32A：本地 response model bare media type ASCII case-insensitive identity，同 status 重复声明更新 schema；保留其他 subtype/status/headers，参数值不折叠；实际 host/SDK C++29 编译链接运行通过（32A草稿），非网络。
- [x] 29B：本地内存 request payload admission 所有权、超限不消费 ID、完成空 reply 占 slot 到 take、zero budget 空消息，真实 v11 C++29 native 1 executable PASS（29B草稿），非网络 transport。

- [x] 32A：declare_empty_response/no_content_response 便利声明，清除同 status body representations、保留响应头/其他 status、重复声明幂等；实际 host C++23 和 SDK C++29 定向编译链接运行通过（tests/api_empty_response_metadata.cpp、32A草稿），仅本地 metadata 非服务运行。

- [x] 32A：declare_empty_response/no_content_response metadata API，204/空 body、清除旧 representations、幂等且 headers/其他 status 保留；实际 host/SDK C++29 编译链接运行通过（32A草稿），不自动改 handler/无网络。

- [x] 29B：有效 Frame encode/decode 分片及 out-of-order reply/error、独立通知、取消、关闭后 ownership；真实 v11 C++29 3 compiled/1 executable PASS 与注册 metadata，29B草稿，纯内存非 endpoint。
- [x] 03A：C++23 P2647R1 block static constexpr 记录的常量值、pointer identity/aggregate/array/const integral 与动态/可变拒绝，实际新 native compiler fixture PASS（CXC03A草稿），非 TLS/lambda/general macro。

- [x] 09A：xmake static lexer Lua \u{hex} 非零合法 scalar 转 UTF8，malformed syntax / NUL surrogate out-of-range typed 拒绝；真实 SDK C++29 8正9负通过（09A草稿），非 full Lua binary string/外部 script/CLI。

- [x] 19A：lazy workspace symbol resolver 显式 row/parent URI 与整数版本绑定，stale/invalid拒绝，legacy absent保留精确 location；真实 host resolver + coordinate/Cpp2 tests通过（19A草稿），candidate issuance及 public transport另验。

- [x] 04A：真实 v11 builder 本机恢复后自举生成 v12，最终23 compiled/897 cached，actual --version cx0.1.0-dev；公开 CLI 验收分开记录，未建立性能基线。

- [x] 23A：GPUI contains(Rect,Point) 非有限任一坐标拒绝，不吸附到零；真实 v11 C++29 geometry fixture 单执行通过（23A草稿），无 GPU/window。
- [x] 26A：CPU graph mean_huber_loss equal nonempty F32 scalar、delta>0、quadratic/linear、双 seeded VJP、alias zero/非有限拒绝；真实 SDK Huber+MSE两个程序、closure通过（26A草稿），非公开 CLI/GPU。

- [x] 03A：C++23 P0330R8 size suffix literal LP64 signed/unsigned、bases/boundaries/digit separators及非法后缀 native PASS（CXC03A草稿），非其他 ABI/macro。

- [x] 09A：CMake static list(SUBLIST) begin/length0/-1/clipped、空元素保留、错误组不写结果；实际 SDK C++29 owning values TU/真实 static parser 10正6负 PASS（09A草稿），非实际 linked migration CLI 或外部脚本。

- [x] 04A：真实 selfbuilt v12 自身任务 cache prune 3GiB 预算，实际 detached 2,613,791,952 bytes，1537 action records 全保留、discardedRecords0、checkedContent=false，磁盘恢复约4.9GiB；04A 草稿，非 hash 校验/性能基线或后续命中证明。

- [x] 03A：C++23 CWG2518/P2593R1 deferred static_assert(false) 未实例化 template/discarded branch、constexpr/native 与实例化/non-template 拒绝实际通过（CXC03A草稿），非宏/其他方言。

- [x] 32A：response_header_model<T>/declare_response_header 已声明 status case-insensitive header 更新 Schema/required/description，保留其他 header/body/status；未声明 status false，不自动设 header；实际 host/SDK C++29 编译链接运行通过（32A草稿），非网络。

- [x] 26B：CPU JSON mean_huber_loss 二 equal nonempty F32 scalar、delta>0/default1，weighted/双方 VJP/alias 与16错误；真实 SDK Huber+MSE 两程序通过（26B草稿），public CLI/GPU待。

- [x] 09A：static CMake math(EXPR OUTPUT_FORMAT DECIMAL/HEXADECIMAL)，负64位补码、小写0x、保留既有 evaluator；实际 SDK 8正6负不改旧输出 PASS（09A草稿），非 current CLI/外部脚本。

- [x] 19A：lexical selection 相邻括号/brace half-open group，光标边界不选择已结束旧块，nested sibling/word/interior合法；真实 host C++23 lexer/coordinate fixture通过（19A草稿），非 public LSP transport。

- [x] 23A：ScrollViewport ensure_visible collapsed child/viewport axis 保留该轴有效 offset、其他仍 reveal，resize clamp 不变；真实 v12 C++29 offline 1 TU/1 executable PASS（23A草稿），无 GPU/display。

- [x] 16A：拥有型 default-constructible std::pair 的 typed JSON 固定两个异构位置、nullable/错误索引、prefixItems Schema、exact size 和集合限制；实际 host C++23 与 SDK C++29 定向编译链接运行通过（tests/model_variant_json.cpp、16A草稿），非完整 tuple/reflection/Capnp/module。

- [x] 16A：std::pair<A,B> 拥有型位置异构 typed JSON，精确2项/nullable/prefixItems Schema/items=false、索引错误和限制；真实 host/SDK C++29 编译链接运行通过（16A草稿），非 tuple/reflection/Capnp/module。

- [x] 09A：static CMake list LENGTH/JOIN 保留 leading/interior/trailing empty slots 与 escaped semicolon，empty/absent zero，in-place 及 arity；实际 SDK 17正4负 PASS（09A草稿），非 current linked CLI/外部脚本。
- [x] 03A：C++23 P2266R3 eligible return implicit move、reference/decltype(auto)/class conversion、constexpr/native 与 lvalue fallback 负例真实新 CXC PASS（CXC03A草稿），非 prior dialect/throw/co_return/macro。

- [x] 23A：SplitView::drag_to 忽略任一轴 NaN/Inf pointer sample，保留 active drag/extent/offset，后续合法水平/垂直移动；真实 v12 C++29 1 TU/1 executable PASS（23A草稿），无 GPU/window。
- [x] 19A：lexical folding import 仅 plausible same-line target，排除普通 contextual identifier assignment/call，保留 header/partition/export/preprocessor include；真实 host C++23 lexer/coords 实测 PASS（19A草稿），非 semantic import/public transport。

- [x] 26A：CPU Graph mean_bce_with_logits equal nonempty F32、targets[0,1]、稳定极值±100、logit/target seeded VJP、alias/类型错；真实 SDK BCE+Huber fixture 通过（26A草稿），非公开 CLI/GPU。

- [x] 23A：VirtualListModel tall row > viewport 的 ensure_visible 稳定 leading-edge，重复调用不跳，普通最小滚动不变；真实 v12 C++29 1 TU/1 executable PASS（23A草稿），无 GPU/window。

- [x] 14B：compatible literal masked equality intersection/inequality union 的条件 BitVec 模型，真实 Lean4.32.2 两定理、12 guard 及定向公理 audit通过（CXC14B草稿），非 native optimizer premises/SSA/poison/flags/machine code或速度证明。

- [x] 26B：CPU JSON mean_bce_with_logits strict equal F32/targets[0,1]、stable extreme、target/logit seeded VJP、12错误；真实 SDK BCE+Huber 两程序通过（26B草稿），待新 linked CLI/GPU。
- [x] 09A：static CMake list GET/FIND 保留 empty slots、负 index/multiple 顺序、missing NOTFOUND/defined-empty typed error、first FIND，实际 SDK 12正7负与此前 fixture通过（09A草稿），非 current CLI/外部脚本。
- [x] 18B：AsyncOnce producer move assignment 旧待结果 typed abandoned、唯一新 ownership、late awaiters共享值/错误；实际 v12 C++29 1 TU/1 executable PASS（18B草稿），非外部。
- [x] 19A：C-family multiline call completion 已存在 CR/LF/CRLF 括号不重复 snippet，保持非C及非snippet client，实际 host C++23 provider/coordinate fixture PASS（19A草稿），非真实 client transport。
- [x] 03A：C++23 P2360R0 alias init-statement if/else/switch/ordinary/range-for scope、shadowing、constexpr/native 与越域/非alias directive 拒绝，真实新 native PASS（CXC03A草稿），非 generic init/attributes/macro。

- [x] 03A：C++23 P2334R1 elifdef/elifndef defined/undefined/empty/id不展开、短路/inactive/malformed，真实 native PASS（CXC03A草稿），非宏变化。
- [x] 18B：Event batch cancel/rearm 两 pending cancellation、重复 cancel 不重复、fresh auto/manual waiters 与计数，真实 v12 C++29 offline 1 TU/1 executable PASS（18B草稿），非外部。

- [x] 19A：completion signature 的 explicit activeSignature 任意数组大小验证，单个 absent/zero合法、多项 absent plain、六 invalid forms plain、明确 second snippet；实际 host C++23 provider fixture PASS（19A草稿），非 compiler overload/公共 transport。

- [x] 09A：static CMake string(COMPARE) 六 case-sensitive lexical modes output 1/0，arity/unknown typed syntax；实际 SDK 15正3负无改旧输出 PASS（09A草稿），非数字/版本比较、current CLI/外部脚本。

- [x] 03A：C++23 P2437R1 #warning literal 非展开/inactive、实际原生runtime继续、-Werror/-w/error 控制 PASS（CXC03A草稿），非宏/旧方言。

- [x] 26A：CPU Graph mean_absolute_error equal nonempty F32 scalar，zero subgradient equality/±1/N、双方 seeded VJP/alias、large/nonfinite/overflow，真实 SDK MAE+BCE 两 fixture PASS（26A草稿），非公开 CLI/GPU。
- [x] 18B：periodic callback 嵌套 timer 3 tick 顺序/完成，stop callback 只完成一次且 cancellation，真实 v12 C++29 1 TU/1 executable PASS（18B草稿），无 wall-clock 性能声明。

- [x] 32A：add_typed 注册成功 JSON response schema 保留其他表示、响应头与描述，大小写同身份更新和新 status，实际 metadata-only host C++23 和 SDK C++29 定向编译链接运行通过（tests/api_typed_response_metadata.cpp、32A草稿），非 handler/网络运行。

- [x] 32A：add_typed handler registration 保留已有 primary/other representations、description、headers，复用 case-insensitive JSON identity；实际 host/SDK C++29 metadata registration 通过（32A草稿），无 handler invocation/network。

- [x] 03A：C++23 P2242R3 relaxed constexpr body，runtime nonliteral ctor/dtor/goto skipped constant path、实际 native双分支与 selected constant非法拒绝 PASS（CXC03A草稿），无宏。

- [x] 18B：when_any move-only winner ownership、losing task资源析构及 pending timer 释放、posted cancel 两 frame、同 loop复用，真实 v12 C++29 native 1 TU/1 executable PASS（18B草稿），无外部。

- [x] 26B：CPU JSON MAE strict equal nonempty F32 scalar、weighted/双方 VJP/alias/large finite 与11错误，真实 SDK MAE+BCE 两程序 PASS（26B草稿），新 public/GPU待。
- [x] 19A：code lens 引用 URI+range 去重，保留首行/顺序，实际 source-map 合并后再去重；真实 host C++23 provider/lexical/mapped fixture PASS（19A草稿），非 compiler complete/公共 transport。
- [x] 03A：C++23 P2448R2 scoped relaxed constexpr declarations nonliteral params/result、runtime constructor/delegation、selected constant invalid/virtual base，真实新 native fixture PASS（CXC03A草稿），非其他声明类别/旧方言/macro。

- [x] 31A：named fixture scoped move-only value 在 source range 销毁后由 registry 持有、精确 filter 重复2次 construct/body/destroy、registry 后 owner释放；真实 v12 C++29 native 1 PASS，旧命名预期纠正而生产不变（31A草稿）。

- [x] 09A：static CMake string(REPEAT) nonnegative count、UTF8/newline exact、0/empty、8MiB cap/work budget及错误无修改；实际匹配 v13 Context closure SDK 7正7负 PASS（09A草稿），非外部脚本/linked CLI。

- [x] 16A：std::list typed JSON 顺序/重复/nullable、长度及 Schema、索引错误、集合限制；通用迭代编码兼容 vector<bool>/array；实际 host C++23 与 SDK C++29 定向编译链接运行通过（tests/model_list_json.cpp、16A草稿），非完整 reflection/Capnp/module。

- [x] 31B：真实 Runner 2 tests×2 repeats 取消只报告实际1 completed/event，selected/repeat/exit2准确、pre-stopped仅 summary；真实 v12 C++29 isolated JSONL-only 6 TU/1 PASS（31B草稿），非整个组合包。
- [x] 16A：std::list<T> 型 JSON array/schema range iteration、顺序/重复/nullable/索引错误/max_items，vector<bool>/fixed array兼容；真实 host/SDK C++29 编译链接运行 PASS（16A草稿），非 reflection/Capnp/module。

- [x] 19A：current symbol occurrences 递归显式 provider children，parent无identity也遍历，same spelling不同 ID分离，stale 保守拒绝；真实 host coords/source map/highlights fixture PASS（19A草稿），非 lexical inference/公共 transport。
- [x] 03A：C++23 P2448R2 explicit defaulted constexpr copy/move assignment，实际 native member effects/返回引用、trivial constexpr 与 selected nonconstexpr 拒绝 PASS（CXC03A草稿），非 constructor/destructor/macro。

- [x] 09A：static CMake string(MAKE_C_IDENTIFIER) ASCII whitelist、leading digit prefix、每非ASCII byte underscore、空 unchanged，实际 SDK 14正2负 PASS（09A草稿），非 keyword/uniqueness/generator/linked CLI。

- [x] 26A：CPU Graph l2_distance 双 F32 broadcast axis/keepdims、double norm VJP/occurrence累积、zero coincident/NaN/alias/scalar/empty/cancellation；真实 SDK distance+dot fixture PASS（26A草稿），非 public CLI/GPU。

- [x] 16A：typed model UTF8 string_unicode 首个不可解码序列 byte offset、nested path、invalid key 容器定位不回显，raw JSON parser 保持 json_invalid offset；真实 host/SDK C++29 PASS（16A草稿）。

- [x] 31B：真实 Runner fixture setup PASS/body+teardown 失败，grouped JUnit 单 invocation failure、两源码转义/分离 stdout stderr；实际 v12 C++29 full existing closure10 TU/1 PASS（31B草稿），非整套。

- [x] 31B：TAP failure YAML 精确8 relevant failure/omitted1、pass事件不占预算、UTF8跨界与malformed/control escape；真实 v12 C++29 2 TU/1 PASS（31B草稿）。
- [x] 09A：static CMake string(HEX) lowercase byte编码非hash，UTF8/whitespace/empty、8MiB输出边界与 budget；真实 SDK 7正3负 PASS（09A草稿），非外部脚本/当前 linked CLI。

- [x] 26B：CPU JSON l2_distance broadcast axis/keepDims、双方 VJP、tiny/huge seed residual、empty/NaN null/9 typed failures；真实 SDK distance+dot 两程序 PASS（26B草稿），public CLI/GPU待。
- [x] 03A：C++23 P2448R2 explicit defaulted constexpr default/copy/move constructor 实际新 native member effects、constexpr control、selected runtime-only/direct/indirect virtual-base 拒绝 PASS（CXC03A草稿），非 destructor/macro。

- [x] 16A：custom model issues.add_at relative typed path，record prefix/restoration、max_errors、encode/decode 与结构错误不调用 validator；真实 host/SDK C++29 PASS（16A草稿），非 path traversal。

- [x] 19A：native type occurrence canonical URI/localhost等价，保持 reportUnit/typeId/role/version/sourceText，distinct/stale拒绝；真实 host C++23 coords/source-map fixture PASS（19A草稿），非 cross-file inference/公共 transport。

- [x] 32A：request_body_model typed metadata helper、默认 JSON/required、custom media/optional、model options Schema、重复替换及保留其他 route metadata；实际 host C++23 和 SDK C++29 定向编译链接运行通过（tests/api_request_body_model.cpp、32A草稿），仅本地 helper 非 handler/网络运行。

- [x] 32A：request_body_model<In> typed metadata 默认 required JSON/custom media/optional/options Schema，重复替换唯一 body且保留其他 metadata；真实 host/SDK C++29 direct helper PASS（32A草稿），不宣称 handler optional/media/network。
- [x] 03A：C++23 P2448R2 explicitly defaulted constexpr destructor，真实 native nested member dtor效果、valid constexpr/local、selected runtime-only及direct/indirect virtual-base 负例PASS（CXC03A草稿），非 implicit/user-provided/macro。

- [x] 23A：variable row tall list reveal leading-edge稳定，reorder按新几何、普通viewport minimal reveal；真实 v12 C++29 offline 1 PASS（23A草稿），无 GPU/window。
- [x] 19A：type hierarchy exact duplicate provider record+mapped canonical location collapse，resolve child/base 唯一；冲突 base/range 仍 ambiguous，真实 host coords/map fixture PASS（19A草稿），非 inferred inheritance/公共 transport。

- [x] 09A：static CMake string(FIND) exact arity/REVERSE optional、unknown/extra拒绝，first/last byte offsets、empty/missing case；真实 SDK 11正5负 PASS（09A草稿），非外部脚本/current linked CLI。

- [x] 26A：CPU Graph L1 distance axis sum abs（非 MAE mean），F32 broadcast/keepdims、double seeded sign/zero VJP双方、alias/NaN/empty/cancellation，真实 SDK L1+L2 fixture PASS（26A草稿），非公开/GPU。

- [x] 03A：C++23 P2448R2 scoped user-provided constexpr destructor native body/member effects、valid constexpr local、selected runtime-only 与 direct/indirect virtual-base 拒绝，真实新 CXC PASS（CXC03A草稿），非 broader literal/macro/old dialect。

- [x] 26B：CPU JSON l1_distance axis sum abs非 MAE、双 broadcast VJP/zero、tiny/large residual、NaN null/empty及9错误；真实 SDK L1+L2 PASS（26B草稿），public CLI/GPU待。

- [x] 19A：call hierarchy 显式去重 fromRanges 按 UTF16 start/end source order 排列，incoming/outgoing身份和限制保持；真实 host C++23 coords/map fixture PASS（19A草稿），非 inferred edge/公共 transport。
- [x] 09A：static CMake string(JOIN) separator 按参数位置，empty/semicolon/UTF8/zero args，8MiB prealloc limit；实际 SDK 11正2负 PASS（09A草稿），非外部脚本/linked CLI。

- [x] 03A：C++23 lambda-local static constexpr eligibility，explicit/inferred、skipped mutable static、native双分支、selected mutable/parameter initializer 负例真实新 compiler PASS（CXC03A草稿），非 TLS/nonliteral/macro。

- [x] 19A：inlay hint EOL deferred tooltip 用下一行起点 half-open upper bound，LF/CRLF/CR 与 interior/final EOF 保持；真实 host C++23 provider/coords PASS（19A草稿），非 type inference/public LSP。

- [x] 09B：CMake Test::labels lowering 到 singleton/multi native tags，未声明不继承/omit，args/timeout与原 evidence 保留；实际 SDK C++29 real IR 控制 PASS（09B草稿），非 new linked CLI/TOML/runner --tag。

- [x] 03A：C++23 P2448/P2242 scoped relaxed constexpr lambda declaration nonliteral param/result、skipped runtime local、native双分支、constexpr valid/selected runtime-only拒绝，真实新 CXC PASS（CXC03A草稿），非 broader eligibility/macro。

- [x] 26A：CPU Graph masked_mean_squared_error exact U8 binary mask/generated compare，included mean、strict/zero empty policy、excluded零 VJP/no mask grad、overflow 及旧 F32/span/bool兼容；真实 SDK Graph+primitive 与 native closure通过（26A草稿），非public/GPU。
- [x] 23A：Tabs pin/unpin group、clamped reorder独立MRU、inactive/active close恢复、capacity reopen monotonic ID及无效操作；真实 v12 C++29 1 TU/1 PASS（23A草稿），无窗口/GPU。

- [x] 16A：std::forward_list typed JSON 顺序/repeated/nullable、Schema长度、错误 index、encode 无 size() 精确 max_items/zero；实际 host C++23 与 SDK C++29 定向编译链接运行通过（tests/model_forward_list_json.cpp、16A草稿），非完整 reflection/Capnp/module。

- [x] 16A：std::forward_list<T> typed JSON/schema，insert_after 保序/nullable/repeated、无size时bounded count/max_items、index/length错误，真实 host/SDK C++29 PASS（16A草稿），非 arbitrary range/reflection/Capnp/module。

- [x] 15B：review-only diagnostic action 即使无 edits 仍显示首个显式 review title及 supplied prerequisites，不合成/应用 edits，JSON原样；真实 host production renderer+已知 rule shape fixture PASS（15B草稿），非 actual emitter/public linked proof。

- [x] 16A：std::byte typed JSON 0..255 octet、vector numeric array、严格整数及显式 coercion、descriptor bounds/schema、错误索引；实际 host C++23 与 SDK C++29 定向编译链接运行通过（tests/model_byte_json.cpp、16A草稿），非完整 reflection/Capnp/module。

- [x] 16A：std::byte typed JSON integer octet 0..255、vector 数字array非base64、strict拒绝负/超限/bool/fractional、显式decimal coercion、numeric schema/range/nested index；真实 host/SDK C++29 PASS（16A草稿），非 reflection/Capnp/module。

- [x] 23A：Grid invalid row/column start/span 在两轴 sizing/output 统一拒绝、有效轨道/index/zero span 保持；真实 v12 C++29 1 TU/1 PASS（23A草稿），无 GPU/window。

- [x] 26B：CPU JSON masked MSE exact binary U8 mask、generated compare、emptyPolicy error/zero、双方 VJP、excluded 非有限/overflow/15错误；真实 SDK masked+unmasked MSE两程序 PASS（26B草稿），公开 CLI/GPU待。

- [x] 23A：flex shrink padding/gaps、asymmetric saturation再分配、zero-weight保持、极小容器保留 minimum，真实 v12 C++29 1 TU/1 PASS（23A草稿），无窗口/GPU。

- [x] 16A：std::u8string typed JSON owning UTF8、嵌入 NUL、scalar length/schema、类型错误/无效字节索引及路径、输入改写后 ownership；实际 host C++23 与 SDK C++29 定向编译链接运行通过（tests/model_u8string_json.cpp、16A草稿），非完整 reflection/Capnp/module。

- [x] 16A：std::u8string typed JSON owning UTF8，scalar length/schema、embedded NUL roundtrip、invalid byte offset/path，真实 host/SDK C++29 PASS（16A草稿），非 UTF16/32/borrowed。

- [x] 19A：native document symbols hierarchical/flat 显式 deprecated=true 且 client 整数 tag1支持才发 tag，保留旧 boolean；false/absent/invalid capability 对照真实 host C++23 PASS（19A草稿），非 public process/inferred。

- [x] 26A：CPU Graph masked_huber_loss equal F32+binary U8、finite positive delta/emptyPolicy、included mean、generated mask、双方 VJP/excluded zero与overflow，旧 F32/span/bool兼容；实际 SDK Graph/prior MSE/native primitive 三程序+closure PASS（26A草稿），非 public/GPU。

- [x] 09B：migration Target::data 同 identifier 已 local link 的 redundant order-only edge 省略，独立工具/顺序保留、import collision 原语义；实际 SDK IR 4组正例与原冲突拒绝 PASS（09B草稿），非 current linked export/执行。

- [x] 32A：OpenApiOperationLookup::operations owning浏览 ID/path/lowercase method、ID顺序、空列表与 duplicate 拒绝、源销毁后独立；真实 host/SDK from_document fixture PASS（32A草稿），非 from_app/network。

- [x] 19A：signature help 明确数组 size_t index 防 JSON type_error，重复 display label 保留后续显式 compiler-selected row，旧 singleton/no-provider/identity一致；真实 host C++23 PASS（19A草稿），非 actual producer/public LSP。
- [x] 26B：CPU JSON masked Huber 3 refs binary U8、delta/emptyPolicy、双方 VJP、generated mask/alias/21错误；真实 SDK masked Huber/MSE 两程序 PASS（26B草稿），public CLI/GPU待。

- [x] 03A：C++23 P2280R4 unknown reference size-only array/ignored scalar/nonvirtual constant member、live runtime与 unknown read/pointer/address拒绝，真实 native fixture PASS（CXC03A草稿），无宏。

- [x] 32A：本地 OpenAPI schema URI fragment 固定前缀 name percent decode→JSON Pointer 反转，space/Unicode/%名称 usage、malformed普通诊断；真实 host/SDK C++29 PASS（32A草稿），无外部 URL/文件/网络。

- [x] 19A：simple signature return spelling 空/非string拒绝，独立有效 declared/computed/void/no-param保留；真实 host C++23 signature/overload fixture PASS（19A草稿），非 actual producer/public transport。
- [x] 03A：C++23 P1102R2 ordinary lambda omitted empty parentheses constexpr/noexcept/trailing/consteval/mutable，实际 native/constexpr/invalid syntax PASS（CXC03A草稿），非 static/generic/attribute/macro。

- [x] 26A：CPU Graph pixel_shuffle/unshuffle NCHW F32 positive scale、exact ordering/inverse/seeded gradients/rank/divisibility/overflow/empty，真实 SDK 与 native closure PASS（26A草稿），非 GPU/public CLI。
- [x] 32A：OpenApiInfo tags 顶层描述与 display order、空/duplicate name 拒绝、operation tags 独立，实际 host/SDK RouteSpec span generator PASS（32A草稿），无 App/network。

- [x] 03A：P2290R3 delimited numeric escapes hex/octal、不吞后续数字、Unicode scalar UTF8/UTF16 code units、constexpr/native与非法 digit/surrogate/range拒绝实际 PASS（CXC03A草稿），无宏。

- [x] 03A：C++23 P2071R2 named Unicode escape，ASCII/Greek/supplementary scalar、UTF8/UTF16 code units、Greek identifier UCN等价、constexpr/native和非法名称拒绝实际 PASS（CXC03A草稿），非 normalization/alias/macro全支持。

- [x] 32A：OpenAPI RouteSpec/ParameterSpec deprecated true emitted/default false omit，path-required/description/hidden 保持；真实 host/SDK 本地 generator PASS（32A草稿），无 handler禁用或网络。

- [x] 26B：CPU JSON pixel_shuffle/unshuffle explicit positive integer scale、NCHW F32 rank/divisibility/arity/control/backend拒绝、非方形ordering及双 VJP、empty；真实 SDK pixel+masked Huber PASS（26B草稿），public CLI/GPU待。

- [x] 03A：C++23 P2513R4 char8_t UTF8 literal char/unsigned char array compatibility、bounds/NUL/zero fill/braced、constexpr/native writable，signed char/short bound/implicit pointer拒绝真实 PASS（CXC03A草稿），无宏。

- [x] 16A：std::u8string-key map/unordered_map typed JSON owning UTF8 key、确定性 output、value path/无效 key offset、map schema/collection bounds/char-key compatibility；实际 host C++23 与 SDK C++29 定向编译链接运行通过（tests/model_u8keys_json.cpp、16A草稿），非完整 reflection/Capnp/module。

- [x] 16A：u8string-key ordered/unordered JSON dictionaries owning UTF8 names、稳定输出/错误路径/invalid key offset、schema/max_items、char-key兼容；真实 host/SDK C++29 PASS（16A草稿），非任意非字符串键/Capnp/reflection。

- [x] 23A：ScrollViewport scroll_to_horizontal/vertical_thumb 从 leading-edge track position 反映射、minimum thumb、轴独立、端点 clamp、invalid/zero travel 保留 offset；实际 host C++23 与 SDK C++29 定向编译链接运行通过（tests/gpui_scroll.cpp、23A草稿），无 GPU/window。

- [x] 26A：CPU Graph scatter_mean axis/base+update F32, owned indices, include_base true/false、repeated destination/empty, nonuniform seeded VJP/cancellation/typed拒绝；真实 SDK Graph+native scatter_add及closure PASS（26A草稿），非新精度/public/GPU。
- [x] 23A：ScrollViewport thumb track leading-edge 反映射 offset，两轴独立/min thumb/clamp，invalid/zero travel保留，实际 host/SDK C++29 thumb roundtrip PASS（23A草稿），无 display/GPU。

- [x] 23A：popup preferred side 可容纳 content+gap 保持，空间不足且 opposite更大才 flip，四侧 exact/one pixel short与 clipping/alignment 控制；真实 v12 C++29 2 TU/1 PASS（23A草稿），无 GPU/window。

- [x] 19A：lineFoldingOnly projected identical start/end/kind 去重，在rangeLimit前保留独立 block，character-aware仍保留不同 spans；实际 host C++23 fixture PASS（19A草稿），非 public transport。

- [x] 04A：真实 v12 builder 自举新 v13 EXIT0，最终586 compiled/339 cached，实际 SDK-loader cx0.1.0-dev；未建立速度基线。
- [x] 01A：真实 v13 canonical sync local-only fixture1/1，missing/stale lock拒绝、选择/未编译、caller与lock不修改；01A草稿。
- [x] 04B：真实 v13 generated-source chain CLI1/1，工具拒绝/产物先后、17/17/23、失败producer阻断且保留 prior executable，04B草稿。
- [x] 24B：真实 v13 cxfmt explicit zero byte point test1/1，受限 PATH 导致 task-local wrapper 两次失败，绝对 bash 与无 dirname 后 actual PASS；24B草稿。
- [x] 28A：真实 v13 CPS catalog config 与 conditional local usage 两公开测试2/2（28A草稿），非全部 CPS。
- [x] 26B：真实 v13 public CPU classify/L2 norm/cosine/dot/sort/top-k/MSE/Huber 各3/3（共24），26B草稿，BCE/MAE等 v14 另验，非GPU。
- [x] 33B：真实当前 CXC 原始 valueDef/LowIR types → selfbuilt v13 public analyzer case1/1，精确namespace/coverage与unknown保留，33B草稿，无 inferred proof。
- [x] 01A：真实 v13 local CXC header-unit 两次构建和运行 15→23，why rebuild 精确 recorded source/action与 precompiled-header/upstreamPrefix、unmatched拒绝1/1（01A草稿），非性能基线。

- [x] 03A：C++23 P2468R2 plain unconstrained 同 owner 匹配 != 抑制 rewritten/reversed == candidate，直接/不匹配/member/namespace/deleted 与反转负例真实 native PASS（CXC03A草稿），非 templates/inherited/hidden-friend/macro 全覆盖。

- [x] 19A：semantic token overlap-capable 客户端 exact projected tuple 去重，clipped raw intervals同段合并，modifier/type不同保留，full/range parity；真实 host C++23 coords/cache fixture PASS（19A草稿），非 public transport。

- [x] 18B：TransferTee destination pointer-list owning，live progress 与 prior error snapshot 独立、selected outputs同字节/unselected不动；真实 v13 C++29 offline 1 TU/1 PASS（18B草稿），非外部。

- [x] 09B：Graph::data unresolved local order-only ID拒绝，不将 import alias 当本地 target；保留 redundant projection、合法工具/旧 linked missing；真实 SDK IR 正反 fixture PASS（09B草稿），非实际新 export/CLI。
- [x] 16A：u16string owning typed JSON scalar transcoding、UTF16 surrogate/UTF8、NUL、scalar length/schema、无配对 surrogate code-unit offset与 nested path；真实 host/SDK C++29 PASS（16A草稿），非 wchar/UTF32/Capnp/reflection。
- [x] 03A：C++23 P2324R2 terminal compound named/stacked label、case/default、native/constexpr及越域/cross-init拒绝，真实新 CXC PASS（CXC03A草稿），非全 goto lifetime/macro。

- [x] 26B：CPU JSON scatter_mean signed bounded indices/axis、includeBase default true/false、双方 VJP/empty及类型错误，真实 SDK scatter_mean+scatter_add两程序 PASS（26B草稿），public CLI/GPU待。

- [x] 18B：WorkScope drain owning results/exception after scope destruction、empty callback不消费index、重复drain/closed/reused executor；真实 v13 C++29 2 TU/1 PASS（18B草稿），无外部。

- [x] 19A：type hierarchy prepare/related display eligibility 统一非空 string name 和既有 kind；缺失/空/malformed ignored、named关系与冲突 dedup不变；真实 host production fixture PASS（19A草稿），非 actual compiler/public transport。

- [x] 16A：std::u32string owning typed JSON UTF8/UTF32 scalar 转换、U+10FFFF/NUL、scalar length/schema、surrogate/out of range code-unit offset/嵌套与 UTF16 scalar helper compatibility；实际 host C++23 与 SDK C++29 定向编译链接运行通过（tests/model_u32string_json.cpp、16A草稿），非完整 reflection/Capnp/module。

- [x] 03A：真实 SDK C++23 std::byteswap 8/16/32/64 integral reversal/signed/roundtrip、constexpr/native及float/enum rejection PASS（CXC03A草稿），无宏。
- [x] 18B：AsyncChannel move-only successful send moves、Full/Closed保留 caller ptr、close幂等 buffered drain，真实 v13 C++29 native 1 TU/1 PASS（18B草稿），非外部。
- [x] 16A：u32string owning typed JSON scalar UTF8↔UTF32、U+10FFFF/NUL、schema/length、surrogate/超范围 code-unit offset 与 UTF16 compatibility，真实 host/SDK C++29 PASS（16A草稿），非 wchar/Capnp/reflection。
- [x] 19A：nested CodeLens explicit children 遍历 identity-less container、同名不同range counts1/2、limit及 eager/deferred parity，真实 host coords/map fixture PASS（19A草稿），非 inferred/public transport。

- [x] 09B：Graph::data 显式 root 唯一/存在、target map key与非空 name一致；合法root顺序/implicit空保留，真实 SDK IR 2正4负新增 PASS（09B草稿），非 current linked CLI/外部脚本。

- [x] 26A：CPU Graph RoPE rank2/3、rotary width-even/position/theta，width0 identity/tail、negative phase transpose VJP、offset overflow/invalid controls；真实 SDK Graph+native rope两程序 PASS（26A草稿），非 public CLI/GPU。

- [x] 26B：CPU JSON RoPE rotaryDimension even/0 identity、positionOffset bounded、finite positive double theta、rank2/3、tail及seeded VJP；真实 SDK RoPE+scatter_mean两个程序 PASS（26B草稿），public/GPU待。

- [x] 09B：generated action environment override explicit string-valued object，omitted retain/empty object replace/empty string合法，array/null/nonstring typed rejection；真实 SDK 4正7负 PASS（09B草稿），未读取进程环境/启动 generator。

- [x] 26A：CPU Graph label_smoothed_cross_entropy owning optional class targets/ignored ID、axis/empty policy/smoothing[0,1]、seeded VJP/ignored zero/extreme logits；真实 SDK Graph与native loss闭包 PASS（26A草稿），非 public/GPU。

- [x] 09B：generated action command argv vs program/arguments 不歧义、nonempty executable、类型/args-only/empty string preserved；真实 SDK 7正10负 PASS（09B草稿），纯静态文字，无命令 execution/环境读取。

- [x] 26B：CPU JSON label_smoothed_cross_entropy targets integer/null、ignoredId/axis/smoothing before rounding/emptyPolicy、weighted VJP、extreme/excluded与33错误，真实 SDK CE+RoPE PASS（26B草稿），public/GPU待。

- [x] 09B：generated action override requested alias ownership preflight，ID/output多 owner 或多个 keys同 owner拒绝，独立 override 与单identity保持；真实 SDK4正6负 PASS（09B草稿），无命令执行/环境访问。

- [x] 16A：std::wstring owning typed JSON Linux 32-bit wchar_t scalar 转换/Schema/长度/NUL/invalid code-unit offset；真实 Linux host C++23 与 SDK C++29 compile/link/runtime 均 PASS wchar_t bytes=4（tests/model_wstring_json.cpp、16A草稿），Windows/16-bit wide runtime 待验收，不外推 reflection/Capnp/module。
- [x] 16A：std::wstring owning typed JSON Linux wchar_t 32-bit，locale-independent UTF8、scalar length/schema、NUL/supplementary 与 invalid code-unit offset；真实 Host C++23 和 SDK C++29 两次 PASS（16A 草稿），Windows 16-bit runtime 未验收。
- [x] 19A：generic/native 重复 inlay hint 保留第一 validated native tooltip/padding，满 limit 不丢 retained metadata、稳定顺序/数量、deferred parity；真实 host production+coords 测试 PASS（19A 草稿），非 standalone/public server。
- [x] 26B：CPU JSON average_adaptive_pool2d explicit size:[h,w]、F32 NCHW weighted VJP、upsampling/empty、25 typed errors；真实 SDK CE+pool 两程序通过（26B 草稿），public CLI/GPU 待。
- [x] 18B：TemporaryDirectory 非空 remove_failed 保留所有权与 child、调用方移除 owned child 后重试成功及幂等；实际 v13 C++29 native 1/1（18B 草稿）。
- [x] 09B：生成动作 override 的 inputs/dependsOn/orderOnly/outputs 显式断言不变，省略保留，空 optional 等同 absent，值、顺序、类型冲突拒绝；真实 SDK 3 正向、9 负向通过（09B 草稿），无执行。

- [x] 16A：std::complex<float/double> typed JSON [real,imaginary] 正常/非有限、精确长度、item numeric Schema、索引错误、collection limit；实际 host C++23 与 SDK C++29 compile/link/runtime PASS（tests/model_complex_json.cpp、16A草稿），非 long double/reflection/Capnp/module。
- [x] 16A：std::complex<float/double> typed JSON 明确 [real, imaginary]、finite range/schema、nested index 与 max_items，真实 Host C++23 和 SDK C++29 两次 PASS（16A 草稿），非 long double/Capnp。
- [x] 18B：FileRegion 关闭或 moved-from 后读取返回 typed closed/read_at，open EOF/空操作不变；真实 v13 C++29 3 TU、1/1 PASS（18B 草稿）。
- [x] 19A：SymbolKind 映射 CompletionItemKind File/Package/Property/Event/Operator，explicit override、稳定顺序与 generic fallback，真实 host 20 mapping 与覆盖 PASS（19A 草稿），非 public transport。
- [x] 26A：CPU Graph max_adaptive_pool2d 显式 NCHW size、overlap VJP、first row-major tie、empty、NaN derivative unsupported；实际 SDK max 和既有 avg Graph 两程序 PASS（26A 草稿），非 public CLI/GPU。
- [x] 09B：生成动作 always/restat explicit bool 与原 IR 精确匹配，省略保留，absent restat=false，类型/冲突 typed reject；真实 SDK 4 正向10负向 PASS（09B 草稿），不改变调度、无执行。
- [x] 18B：with_timeout 实际 pending EventLoop timer 取消释放、停止优先级与循环复用，真实 v13 C++29 1/1 PASS（18B 草稿）。
- [x] 19A：type hover 精确 display label/value 去重、保留首项顺序和 contributor range，Declared/Inferred 与不同源明确区分；真实 host PASS（19A 草稿），非 public transport。
- [x] 26B：CPU JSON max_adaptive_pool2d size:[h,w]、F32 NCHW overlap first tie VJP、empty、NaN forward null/gradient unsupported；真实 SDK max+avg 两程序 PASS（26B 草稿），public CLI/GPU 待。
- [x] 16A：std::bitset<N> typed JSON 固定宽度 MSB-first 字符串、零宽和128bit、invalid byte offset/Schema；真实 Host C++23 和 SDK C++29 PASS（16A 草稿），非 binary wire。
- [x] 09B：生成动作 override origin 精确 file/line/column 断言，省略保留，错误字段、类型及内容 typed reject；实际 SDK 2 正向9负向 PASS（09B 草稿），无源文件访问或执行。
- [x] 18B：MappedWrite default/moved/closed flush typed closed，有效 open 零长 flush 成功；真实 v13 C++29 1/1 PASS（18B 草稿），非 Windows。
- [x] 16A：std::chrono::duration typed JSON count、period rational schema、bounds/nested path、strict/coerce/finite，真实 Host C++23 与 SDK C++29 PASS（16A 草稿），非 time_point/custom rep/Capnp。
- [x] 19A：CallHierarchyItem 显式 deprecated bool 投影 SymbolTag=1，prepare/incoming/outgoing 同一致 item，false/absent/nonboolean 无 tag，实际 host PASS（19A 草稿），非 public transport。
- [x] 26A：CPU Graph embedding F32 rank2 table、token shape owning、重复 token VJP、padding 仅抑制梯度、scalar/empty/typed errors；真实 SDK Graph/native closure 与 manifest closure1/1 PASS（26A 草稿），非 public CLI/GPU。
- [x] 09B：生成动作 override directory/depfile 不允许显式空字串，省略和相对路径保持，实际 SDK 5 正向8负向 PASS（09B 草稿），无读取执行。
- [x] 31A：ScopedFixture 3-resource partial setup failure/throw，逆序 entered teardown、后续 factory/body suppressed 与 typed setup-phase event，真实 v13 C++29 1/1 PASS（31A 草稿）。
- [x] 16A：std::chrono::year_month_day typed JSON Gregorian YYYY-MM-DD 0001..9999、合法闰日、schema/date_range/offset，真实 Host C++23 与 SDK C++29 PASS（16A 草稿）。
- [x] 19A：type hierarchy 零长度明确 identity-bearing point 仅精确坐标可选，原 half-open 范围不变，真实 host PASS（19A 草稿），非 public server。
- [x] 26B：CPU JSON embedding rank2 F32、indices/indicesShape/paddingIdx、重复与 padding gradient、scalar/empty 和 typed malformed controls；真实 SDK embedding+前一 max pool 两程序 PASS（26B 草稿），public CLI/GPU 待。
- [x] 31A：property shrink budget 包括 passing candidate、首个 failing trial 停止、exact seed/trial/attempts/counterexample 与零预算，真实 v13 1/1 PASS（31A 草稿）。
- [x] 15B：human diagnostic fatal/error/fatal error 优先级与颜色一致、稳定顺序、5项上限与 omitted count；实际 host production renderer PASS（15B 草稿），非 provider 生成。
- [x] 16A：std::chrono::sys_days calendar day0/pre-epoch/leap/bounded 0001..9999、extreme day count 拒绝/schema；真实 Host 和 SDK PASS（16A 草稿），非一般 time_point/timestamp。
- [x] 09B：object generator override nested id 必须与 canonical ID 或 selected alias 精确匹配，错误/非 string 拒绝不改变其他 action，SDK 真正6正向7负向 PASS（09B 草稿），无执行。
- [x] 26A：CPU Unary/Graph abs F32 signed-zero→+0、infinity/NaN、VJP sign、zero exact 与 scalar/empty/errors；真实 SDK new abs 与既有 tensor_ops 两程序 PASS（26A 草稿），非 public CLI/GPU。
- [x] 31A：typed error matcher owns code/path、error/Result match、准确诊断与 fatal 终止/源码位置，真实 v13 C++29 1/1 PASS（31A 草稿）。
- [x] 15B：human template instantiation primary label、明确 trace note 前两项/重复 primary 抑制，原 JSON 与普通 role 保持；真实 host PASS（15B 草稿），非 provider 生成。
- [x] 26B：CPU JSON abs F32 one input、signed zero/nonfinite/null/VJP、scalar/empty 与 typed controls；真实 SDK abs+embedding 两程序 PASS（26B 草稿），public CLI/GPU 待。
- [x] 09B：显式 wrapped action schema 仅 cx-generated-plan/1、未知/错类型 typed reject、versionless/直接 map 兼容；真实 SDK 7正向9负向 PASS（09B 草稿），无执行。
- [x] 32A：OpenAPI info license name 必填/identifier optional/未设置省略，保留 RouteSpec，真实 Host C++23 与 SDK C++29 两次 PASS（32A 草稿），仅元数据不判断许可证。
- [x] 19A：连续独立 // lexical 注释折叠、CRLF/UTF16、limit/line-only，排除 trailing/raw-string/spliced，真实 host PASS（19A 草稿），非 public transport。
- [x] 31A：contains range matcher distinct iterator/sentinel、single traversal 与 mismatch count，真实 v13 C++29 1/1 PASS（31A 草稿）。
- [x] 26A：CPU F32 clamp finite ordered scalar bounds、saturation/NaN、closed-interval VJP/constant equal bound，scalar/empty/error/cancel；真实 SDK Graph/native PASS（26A 草稿），非 public CLI/GPU。
- [x] 09B：静态 native-test case name 非空、target 内唯一、timeout unspecified0或1..86400，保留 tags/args/order；真实 SDK4正向5负向 PASS（09B 草稿），未执行测试或外部流程。
- [x] 32A：OpenAPI info contact caller-supplied name/email/url optional fields 与全空省略，保留其他 info/route，真实 Host/SDK 两次 PASS（32A 草稿），不访问或发送。
- [x] 18B：FileRegion early_eof 保留精确进度与 suffix、retry0 不移 cursor，owned append 后继续剩余字节，真实 v13 1/1 PASS（18B 草稿）。
- [x] 19A：匹配 multiline paren/bracket lexical folding、CRLF 嵌套、limit/line-only，排除单行/未匹配/字符串，真实 host PASS（19A 草稿），非 public transport。
- [x] 26B：CPU JSON clamp one F32、finite min/max raw ordering、endpoint VJP、equal bounds、nonfinite/null、18 typed errors；真实 SDK clamp+abs 两程序 PASS（26B 草稿），public CLI/GPU 待。
- [x] 09B：module-interface static target map 要求 named-module、active TU、PUBLIC/PRIVATE，保留普通/空 consumer、source order；真实 SDK4正向5负向 PASS（09B 草稿），未编译 BMI。
- [x] 32A：OpenAPI info.summary/termsOfService nonempty、empty omit、route summary/description独立保留；真实 Host/SDK 两次 PASS（32A 草稿），不核验访问条款 URL。
- [x] 18B：OwnedLineStream retained UTF8 values survive scratch/reader/stream destroy、CRLF/LF/tail offsets/EOF budget；真实 v13 1/1 PASS（18B 草稿）。
- [x] 19A：explicit nested #pragma region/endregion folding、kind=region、CRLF/line-only、与原 conditional 独立，真实 host PASS（19A 草稿），非 compiler pragma 语义。
- [x] 26A：CPU log1p primitive/Graph 保留 tiny ±1e-8、double shifted VJP、domain -1/低于-1、signed-zero/nonfinite/empty；真实 SDK log1p+activation/log 回归两程序 PASS（26A 草稿），非 public CLI/GPU。
- [x] 09B：static native output 1..111 ASCII portable name、首字符及后续合法字符限制、declaring origin diagnostic；真实 SDK7正向16负向 PASS（09B 草稿），未实际 link/file build。
- [x] 32A：OpenAPI externalDocs root/tag/operation 各自 optional、空 description省略/显式空 URL reject；真实 Host/SDK generator PASS（32A 草稿），仅字符串无访问。
- [x] 26B：CPU JSON log1p F32 tiny precision/negative zero、weighted VJP、domain/null、scalar/empty 与6 typed negatives；真实 SDK log1p+clamp 两程序 PASS（26B 草稿），public CLI/GPU 待。
- [x] 18B：select_channels closed-buffered first ready、post-completion stop 不撤回，indexed Closed 与后续 ready 保留/no waits；真实 v13 1/1 PASS（18B 草稿）。
- [x] 09B：native language edition projection 按现有 C++ helper/实际 C unit 的 C edition 限制，C17 默认省略、未用 C 选项保持、typed target diagnostics；真实 SDK 12种+8负向 PASS（09B 草稿），非编译器支持确认。
- [x] 19A：document-symbol completion offer/resolve optional URI/version 与当前 document 匹配，legacy/alias 与跨文件 workspace 独立，真实 host PASS（19A 草稿），非 public transport。
- [x] 26A：CPU expm1 tiny stable、double exp(x)*seed VJP、rounded output -1仍保持梯度、F32 overflow+tiny seed/zero seed、nonfinite/scalar/empty；真实 SDK 两程序 PASS（26A 草稿），非 public/GPU。
- [x] 32A：OpenAPI root/operation server plain URL 有序 metadata、空数组和description省略、空/未支持 template variables 拒绝；真实 Host/SDK PASS（32A 草稿），无绑定或网络访问。
- [x] 15B：CX4006 located failedRequirement human context 显示至多2、保留 supplied note 去重 why、原 JSON 与 generic unchanged；真实 host PASS（15B 草稿），非 native producer。
- [x] 26B：CPU JSON expm1 tiny/signed zero、x=-20 nonzero VJP、overflow with tiny seed/zero seed、nonfinite/scalar/empty/6 typed negative；真实 SDK expm1+log1p pass（26B 草稿），public CLI/GPU 待。
- [x] 09B：per-file native projection .c C/C++ 与 cxxForC、混合 .c 冲突/错误非-.c C class typed reject，真实 SDK4正向5负向 PASS（09B 草稿），非外部编译。
- [x] 31A：named per-caller property move-only、registration-order seeds 与 repeat/filter replay、shrink4→counterexample3，真实 v13 native 1/1 PASS（31A 草稿），非 module/Windows。
- [x] 32A：OpenAPI server variable root/operation 独立、重复 placeholder、default/enum/description、invalid brace/missing/extra/default membership；真实 Host/SDK PASS（32A 草稿），没有 URL 展开、监听或连接。
- [x] 31.4：native workspace named property seeds member 真正注册与 dogfood plan 2 builds+39 tests，实际 v13 C++29 offline 5 TU/1 PASS、metadata2 PASS（31A 草稿），非全 plan/module/Windows。
- [x] 15B：CX4005 human candidate explicit location 与原 detail/unlocated/共享 cap 保持，真实 host PASS（15B 草稿），非 native producer/candidate resolution。
- [x] 26A：Graph scatter_sum native ScatterReduce sum/backward、include_base=false 零未触及梯度、default true、owned indices/axis、重复/alias VJP/empty；真实 SDK new sum+既有 mean/add 三程序 PASS（26A 草稿），非 public/GPU。
- [x] 09B：native source portable relative-path lexical shape／preserve valid nested/generated/space/nonASCII，14 typed rejects 包括 NUL 在 path conversion 前；真实 SDK6正向14负向 PASS（09B 草稿），非文件访问/Windows/containment。
- [x] 19A：f(/arr[/T{ 匹配组 opener 精确 cursor point，不误选前 identifier，unchanged regular/invalid/literal/half-open；真实 host PASS（19A 草稿），非 public transport。
- [x] 31.3：JSON model table native member 正式注册、literal parse wrong type original index/predecode rowlimit/owning decoded/repeat selection，真实 v13 6 TU 1/1、plan metadata2/2（31A 草稿），非 full plan/module/Windows。
- [x] 26B：CPU JSON scatter_sum includeBase default true、strict axis/indices、weighted both VJP/alias/empty/errors；真实 SDK sum/mean/add 三程序 PASS（26B 草稿），public CLI/GPU 待。
- [x] 16B/16.9：Capnp constant extractor tokenizer 注释与 IDL 一致 #,//,/* */，保留声明 line/offset、unterminated typed syntax、UInt16 实际解析；真实 Host/SDK targeted PASS（16B 草稿），broader fixture 后续实测见下，非 wire/RPC。
- [x] 19A/19.2：typed documentHighlight row URI/version current canonical tree path、wrong/stale row or ancestor exclusion、legacy/alias 与独立 sibling 保留，真实 host PASS（19A 草稿），非 public transport/native producer。
- [x] 31.7：Core Async assertion adapter 正式 native member，callback budget/deadline capacity/exception/cancel/frame cleanup；真实 v13 6 TU1/1、metadata2/2（31A 草稿），非全 plan/module。
- [x] 09B：dependency declaration duplicate local/orderOnly typed reject distinct from real repeated link-order operands local/import preserving sequence；真实 SDK3正向4负向 PASS（09B 草稿），非实际 linker。
- [x] 26A：CPU GRU Graph 4/5/6 inputs 四 bias mode、修复 native reset-before-matrix 按坐标 reset、Graph all operands backward；真实 SDK new Graph 160 finite differences+cross-hidden 与 native recurrent/backward 三程序、closure1/1 PASS（26A 草稿），非 public CLI/GPU。
- [x] 16B：Capnp constants broader fixture 明确 unresolved-import reject 后真实 in-memory import graph/link/provenance/layout，再执行原有 UInt16/list/错误控制，Host/SDK 两次 PASS（16B 草稿），非 wire/RPC。
- [x] 19.2：reference CodeLens current declaration URI/version along tree，stale row/ancestor 无 offer/deferred resolve、legacy/alias/sibling 保留，真实 host PASS（19A 草稿），非 public transport。
- [x] 31.3：structured error assertions/scoped fixture 正式 native member 三 suite、skip+teardown throw 保留失败事件，真实 v13 9 TU/1 PASS、metadata2/2（31A 草稿），非全 plan/module。
- [x] 09B：shared local dependency cycle validation combined linked/order-only、closing-edge typed origin/disconnected、repeated link/import 保持；真实 SDK3正向5负向 PASS（09B 草稿），无 external traversal/native scheduler。
- [x] 26B：CPU JSON GRU 4/5/6 operands 与 recurrentBiasOnly 严格 flag，四 bias modes cross-hidden forward+all6 VJP/unused zero/16 typed negatives；真实 SDK GRU+scatter_sum 两程序 PASS（26B 草稿），public/GPU 待。
- [x] 31.3：named cases/named scoped fixture formal member、真实 Runner failure JSON/source、move-only run；实际 v13 11 TU/1 PASS、metadata2/2（31A 草稿），非全 plan/module。
- [x] 09B：native target-kind 五种有效+app test projection 与 typed unsupported，真实 SDK6正向7负向 PASS（09B 草稿），非外部编译。
- [x] 19.2：CodeLens reference destination version current integer pre-dedup/other open doc、explicit closed unknown omit、legacy unversioned keep；真实 host eager/deferred PASS（19A 草稿），非 public transport。
- [x] 16B：Capnp qualified enum constant exact dotted identifier tokenize whitespace/comments、保留 source/location、invalid qualifier/dots reject；真实 Host/SDK PASS（16B 草稿），非 wire/RPC。
- [x] 26A：CPU masked_sequence_cross_entropy Graph F32 [B,T,C]+动态 U8 mask、own sequence labels/ignore/empty、seeded logits VJP 及 excluded exact zero、strided/short backing；真实 SDK Graph+prior native masked seq PASS（26A 草稿），非 public/DAPO/GPU。
- [x] 19.2：call hierarchy declaration optional URI/version current canonical ancestor path before prepare/outgoing/incoming，stale/wrong rows omit、valid sibling/legacy/alias relation保持；真实 host PASS（19A 草稿），非 public transport。
- [x] 31.5：optional cx-test-logging formal native adapter、six Runner cases/stable events、threshold healthy/rejecting sink 5+5 typed、run unchanged；真实 v13 10 TU/1 PASS、metadata2/2（31B 草稿），非 remote/full plan/module。
- [x] 16B：Capnp schema layout enum default qualified spelling token grammar、whitespace/comment、nested list/struct ordinal/name、invalid enum/dots reject；真实 Host/SDK PASS（16B 草稿），非 wire/RPC。
- [x] 09B：lexical source identity normalized repeated separator aliases duplicate reject、accepted path/perFile spelling 保留、same basename/case lexical distinct；真实 SDK3正向4负向 PASS（09B 草稿），非 filesystem/casefold/Windows。
- [x] 26B：CPU JSON masked_sequence_cross_entropy 动态 generated U8 mask、labels/ignore/empty、weighted VJP 与 excluded labels、strict/zero、typed checks，真实 SDK masked sequence+GRU 两程序 PASS（26B 草稿），public/DAPO/GPU 待。
- [x] 19.2：implementation/typeDefinition exact explicit zero-length source point、UTF16 astral、adjacent/ambiguous reject，原 half-open/current binding；真实 host PASS（19A 草稿），非 public transport。
- [x] 31.7：optional Process adapter formal native self-child test、truncated stdout matching prefix仍失败/source exact、limits/cancel/deadline/invalid；真实 v13 4 compiled+3 cached 1 PASS、metadata2/2（31A 草稿），非 remote/full plan/module。
- [x] 16B：Capnp retained default expr word/number→number source gap/comment 保留分隔，错误数字 token typed field position，正常整数/小数/list unchanged；真实 Host/SDK PASS（16B 草稿），非一般 expression/wire/RPC。
- [x] 09B：macro usage merge 维持 A=1→A=2→A=1，当前同名 exact duplicate 才省略，common/perFile/report 与 include/flags 保持；真实 SDK PASS（09B 草稿），非 linked CLI/编译器语义。
- [x] 19.2：implementation/typeDefinition 完全相同 explicit JSON relation 去重、不同 completeness/target/metadata 仍歧义，原 point/version/bounds；真实 host PASS（19A 草稿），非 public transport。
- [x] 31.4：literal+regex filter native member、mixed OR/tag exclusion/repeat exact、invalid exclusion index typed/no selection；真实 v13 7 TU/1 PASS、metadata2/2（31A 草稿），非全 plan/module。
- [x] 16B：Capnp ordinal decimal 08/012 正确、hex reject、16-bit/duplicate 保持且 file/declaration hex ID 不变，Host/SDK PASS（16B 草稿）。
- [x] 26A：CPU Graph NLL F32 rank2 log-probs/own labels/ignore/empty policies，native selected VJP/excluded zero、explicit log_softmax composition、IEEE nonfinite/cancel；真实 SDK Graph PASS（26A 草稿），非 public/GPU。
- [x] 09B：native common/perFile macro definition shape nonempty/no newline/NUL、target vs unit origin typed，合法 bare/empty assignment/redefinition order 保持；真实 SDK2正向8负向 PASS（09B 草稿），非 public/compiler。
- [x] 31.4：seed/repeat/max_invocations/cancel native 正式 member，budget5 preflight零执行/exact6、seed0与 replay/JSON；真实 v13 10 TU/1 PASS、metadata2/2（31A 草稿），非全 plan/module。
- [x] 09B：native common/perFile ordinary/system include relative dirs root '.'、保持顺序/类别，typed target/unit rejects；真实 SDK2正向24负向 PASS（09B 草稿），非 filesystem/Windows/CLI。
- [x] 19.2：include graph lexical LF/CRLF/CR physical lines、exact continuation/raw/comment state，真实 host PASS（19A 草稿），非 actual preprocessor/public documentLink。
- [x] 16B：Capnp generic interface emitter 保留 T,U 参数顺序与 method type args source roundtrip、generic struct/duplicate controls；真实 Host/SDK PASS（16B 草稿），非 specialization/RPC。
- [x] 26B：CPU JSON NLL F32 log-probs rank2 labels/ignored/empty、explicit log_softmax input/intermediate VJP、weighted selected/direct nonfinite/excluded zero；真实 SDK NLL+masked sequence 两程序 PASS（26B 草稿），public/GPU 待。
- [x] 31.4：bounded ParallelRunner 正式 native member实际两个 worker rendezvous、b,a body vs a,b report order、fixture/peak cap/filter/failfast，真实 v13 6 TU/1 PASS、metadata2/2（31A 草稿），非 perf baseline/full-plan。
- [x] 19.2：include/module graph lexical directive context 及 continuation 抑制 macro body import/module 假边，literal include/raw-comment 状态与 ordinary splice 保留；真实 host PASS（19A 草稿），非 preprocessor/public。
- [x] 16B：Capnp Markdown doc/layout file ID、enum declaration ID/ordinal+name/member count 一致性，保留 source location、ordinal order；真实 Host/SDK PASS（16B 草稿），非 broader doc/wire/RPC。
- [x] 26A：CPU LSTM hidden/cell Graph、five mandatory F32/four bias modes、新原生 FICO backward all7 gradients/combined outputs，432 finite differences 加 analytic/cancel/invalid；真实 SDK LSTM+native recurrent 两程序 PASS（26A 草稿），非 public/GPU。
- [x] 09B：native option strings common/perFile compile/link nonempty single-line no NUL、typed target/unit origin，原排序/重复/省略保持；真实 SDK2正向12负向 PASS（09B 草稿），非 full option policy/native build。
- [x] 31A：generic property shrink formal native member、zero trials 不执行、bounded candidate/zero budget/deterministic counterexample，真实 v13 5 TU/1 PASS、metadata2/2（31A 草稿），非全 plan。
- [x] 19.2：lexical literal #include same-physical-line 完整 block comment separators、exact path/coords，incomplete/cross-line/line comment/宏排除；真实 host PASS（19A 草稿），非 actual preprocessor/public transport。
- [x] 26B：CPU JSON LSTM hidden/cell 合并 VJP、四 bias modes/all7 analytic gradients/21 typed errors；真实 SDK LSTM+GRU 两程序 PASS（26B 草稿），public/GPU 待。
- [x] 16B：Capnp Markdown same-file unmatched extra structure/enum layout typed qualified location reject，实际大/小 doc parse/layout cross-pairs、合法配对保留；真实 Host/SDK PASS（16B 草稿），非全 docs/wire/RPC。
- [x] 09B：generated graph/target action ID closure nonempty unique、dependsOn membership/target ID global represented check、shared/order/orderOnly 保持；真实 SDK2正向6负向 PASS（09B 草稿），非 full provenance/plan/external execution。
- [x] 31.5：bounded stream-capture 正式 native member owned binary/independent limits/destruction/recapture/restore，真实 v13 2 TU/1 PASS、metadata2/2（31B 草稿），非全 plan。
- [x] 16B：Capnp Markdown union member 与 layout discriminant presence 双向一致性，实际同 ID/name/ordinal 真实 parse/layout 正负 fixture，Host/SDK PASS（16B 草稿），非完整 wire。
- [x] 09B：global vs target generated representation same ID 执行字段一致，typed attachment location、provenance/origin 独立；真实 SDK2正向11负向 PASS（09B 草稿），无 digest/执行。
- [x] 19.2：include graph first matching path ambiguous stays unresolved/no fallthrough/reverse，canonical URI aliases unique required，valid independent/default later search preserved；真实 host PASS（19A 草稿），非 compiler dep/public transport。
- [x] 26A：Graph affine layer norm scale+bias / RMS norm scale、nonfinal axis rank1、input/scale/bias gradient double reductions、alias/empty/cancel；真实 SDK 30 central diff + 既有 unary norm regression 两程序 PASS（26A 草稿），非 public/GPU。
- [x] 31.2：matcher formal native member expected lvalue vector owning/mutation/lifetime、exact mismatch/extra index、numeric/NaN/distinct sentinel 等现有 suite，真实 v13 6 TU/1 PASS、metadata2/2（31A 草稿），非全 plan。
- [x] 19.2：module graph private/global fragment lexical context 不覆盖显式 named context、relative partition 唯一 context、歧义 unresolved；真实 host PASS（19A 草稿），非 compiler-valid/module preprocessor/public。
- [x] 16B/16.9：Capnp annotation parser 一次 keyword consume/正确位置、emitter interface target，真实 mixed struct/interface annotation ID/type/order/app expr roundtrip/duplicate reject；Host/SDK PASS（16B 草稿），非全部 annotation semantics/RPC。
- [x] 09B：generated exact output ownership duplicate reject、target producer closure for represented input/orderOnly implicit edges，shared/distinct/order保留；真实 SDK2正向4负向 PASS（09B 草稿），非 normalized/filesystem/planner执行。
- [x] 26B：CPU JSON affine layer/RMS norm axis/eps、rank1 scale/bias、weighted/alias VJP/default axis 与 unary compatibility、U8/arity/backend typed errors；真实 SDK affine+LSTM 两程序 PASS（26B 草稿），public/GPU 待。
- [x] 31.5：grouped JUnit formal native member two-repeat skip/pass、escaped skip/independent capture/root counts、原 lifecycle/failure/empty/time；真实 v13 10 TU1/1 metadata2/2（31B 草稿），非全 plan。
- [x] 16B/16.9：Capnp local annotation declared target validity 六目标、forward/nested/declaration duplicate、known wrong target exact $ offset、unresolved/qualified保留；真实 Host/SDK PASS（16B 草稿），非跨 import/value semantics。
- [x] 09B：generated cycle iterative DFS explicit dependsOn + exact inferred input/orderOnly producer，explicit self reject/inferred self output ignore、disconnected/order保持；真实 SDK2正向5负向 PASS（09B 草稿），非 full planner/linked CLI。
- [x] 31.5：TAP native formal member two-repeat skip/fatal exact numbering/source/escaping/body abort，真实 v13 7 TU/1 PASS metadata2/2（31B 草稿），非全 plan。
- [x] 16B：Capnp Markdown local annotation declared name/ID/targets/type、six application expression/location escaped、unannotated tables unchanged，真实 Host/SDK PASS（16B 草稿），非 value eval/import。
- [x] 19.2：willRenameFiles quoted header-unit import/export import C++/Cpp2 relative lexical spans，UTF16/CRLF/version, C/angle/named/module/raw/macro unchanged，真实 host 3 exact planned edits/graph regression PASS（19A 草稿），无实际文件修改/public transport。
- [x] 26A：SwiGLU/GEGLU Graph gated_feed_forward transactional 5 nodes、两 weight orientation/batch/tied parameters、78 finite diff 与 native parity/rollback/cancel；真实 SDK gated+affine 两程序 PASS（26A 草稿），非 public/GPU。
- [x] 09B：generated path lexical relative normalization aliases for ownership/closure/cycle、original spelling/order 保持，root/control/escape typed rejection；真实 SDK 正向与11负向 PASS（09B 草稿），非 filesystem/digest/full planner。
- [x] 19.2：lexical header/module import 完整同 physical line block-comment gaps、statement range/spelling、invalid/incomplete/cross-line exclude；真实 host PASS（19A 草稿），非 actual module semantics/public。
- [x] 16B：Capnp JSON owning interface annotation target 不落 unknown、六目标 ordered source、ID/location/app expr；真实 Host compat JSON 与 SDK native JSON PASS（16B 草稿）。
- [x] 31.5：captured report formal native member bounded raw binary stdout/stderr JSONL、truncation/summary、run_main automatic capture、原 JSON/JUnit/parallel controls，真实 v13 11 TU/1 PASS metadata2/2（31B 草稿），非全 plan。
- [x] 26B：CPU JSON gated_feed_forward 4 refs、SwiGLU(default)/GEGLU、final hidden dim、weighted all4/tied gradients、expanded capacity/intermediate budget/typed controls；真实 SDK gated+affine 两程序 PASS（26B 草稿），public/GPU 待。
- [x] 09B：represented generator directory/optional depfile relative lexical path、cwd .、空 optional depfile absent、原 spelling 保持及 typed action source；真实 SDK4正向12负向 PASS（09B 草稿），非 actual depfile/filesystem/CLI。
- [x] 31.4：named-case glob filter formal native member UTF8 vs byte wildcard、literal punctuation、owned after registry destruction、zero callbacks/order/exclusions；真实 v13 distinct8 TU/1 PASS metadata2/2（31A 草稿），非全 plan。
- [x] 16B：Capnp annotation leading comma actual token location reject、nested list/struct/quoted comma 保留 roundtrip；真实 Host/SDK 既有 suite 与新增正负 PASS（16B 草稿），非完整 expression grammar。
- [x] 19.2：lexical include/module spliced // comment continuation LF/CRLF/CR、抑制伪边、真实后续 import 保留，真实 host PASS（19A 草稿），非 actual preprocessor/public。
- [x] 31.3：ScopedFixture::run explicit result formal native member thrown body 后 reuse、新资源与单 cleanup/first owned exception survives、partial setup 等原 suite，真实 v13 11 TU1/1 metadata2/2（31A 草稿），非 full plan。
- [x] 09B：represented generated outputless action 必须 always=true、restat alone reject，保留实际输出的 always 及准备步骤，真实 SDK3正向3负向 PASS（09B 草稿），非 scheduler/执行。
- [x] 26A：ordinary CPU Graph cross_entropy rank2 finite logits/own class labels/ignored+empty/negative seed/alias accumulation/stable extreme，原 native backward 与 gated regression 真实 SDK 两程序 PASS（26A 草稿），非 public/GPU。
- [x] 16B/16.9：annotation application 原括号内 source text 精确 whitespace/newline/comments、canonical emit/reparse、原 validation/comment-only reject；真实 Host/SDK PASS（16B 草稿），非 value evaluation。
- [x] 31.3：explicit parameterized registration formal native member empty body metadata/source/tag typed error、duplicate before callback exit2、move-only/fixture positives，真实 v13 6 TU/1 PASS metadata2/2（31A 草稿），非全 plan。
- [x] 09B：represented generator env <=128、nonempty names/control-free name/value、empty values/map/spaces preserve、typed redacted diagnostic；真实 SDK3正向8负向 PASS（09B 草稿），无读取/设置 process env 或执行。
- [x] 19.2：selected context -iquote 独立于 general -I/-isystem、quoted parent→quote→general、angle excludes quote、context relative path/profile gate；真实 host PASS（19A 草稿），非 actual compiler/public。
- [x] 26B：ordinary CPU JSON cross_entropy rank2 F32 finite logits/owned labels/ignored/empty policy/weighted aliased gradients, typed controls/overflow/nonfinite and backend rejection; direct native SDK CE and previous NLL both PASS（26B 草稿），public/GPU 待。
- [x] 16B/16.9：Capnp evolution 同名同类声明 explicit ID changed 报 identity incompatible，explicit/implicit presence change unknown，保留双源位置；真实 nested declaration/interface/unchanged cases Host C++23/SDK C++29 跑测及 draft 完成，非 wire compatibility 保证。
- [x] 31.2：short assertion macro opt-in formal native member CHECK once/nonfatal continuation, REQUIRE/SKIP abort, ordinary exact caller expression/lines; real v13 5 TU1/1 metadata2/2（31A 草稿），非 full plan/collision check。
- [x] 19.2：nonempty lint quickfix selection half-open overlap, adjacent exclusions including astral selection, caret/EOF insertion retained; actual host PASS（19A 草稿），pure proposal 非 public。
- [x] 09B：represented generated command ID/program/argv control-free, nonempty executable, exact spacing/punctuation and empty positional argv preserved; SDK C++29 3 positive+13 typed negative PASS（09B 草稿），非 native planner execution。
- [x] 03A：packaged CXC SDK C++23 std::string append_range/assign_range sized char array with embedded NUL, replacement/reference/size/terminator, constexpr/native and incompatible range reject; actual native PASS（CXC 03A 草稿），非 general allocator/overlap。
- [x] 31.5：repeated per-invocation native output member fail-fast captures first failed invocation only, no unstarted synthetic results, capture-disabled next restores streams/owned output; actual v13 5 TU1/1 metadata2/2（31B 草稿），非 full plan。
- [x] 19.2：lint quickfix canonical URI file://localhost alias current integer version binding, stale/float/wrong/null rejection, legacy unchanged; actual Host PASS（19A 草稿），pure proposal 非 public。
- [x] 16B/16.9：Capnp evolution interface method ordinal added/removed, retained ordinal source signature changes including ordered params/results/type args; exact side locations and unchanged reorder/format controls; actual Host/SDK PASS（16B 草稿），compatibility unknown。
- [x] 26A：seeded GradientAccumulator training arbitrary F32 VJP shape seed, equal microbatch mean, owning and transactional shape/count/type/seed/cancel, scalar compatibility and reuse; actual SDK seeded and prior accumulator PASS（26A 草稿），非 CLI/GPU。
- [x] 03A：packaged CXC SDK C++23 explicit string_view contiguous char range ctor, embedded NUL/size/storage identity/mutation, constexpr/native and implicit/int/null rejection; actual SDK PASS（CXC 03A 草稿），非 macro uplift。
- [x] 09B：represented generated plan limits native planner contract action256/list4096/inputs8192/outputs4096, precise boundary action typed errors and explicit occurrence preservation; actual SDK positive boundary +9 negatives PASS（09B 草稿），非 execution/performance。
- [x] 16B/16.9：Capnp evolution ordered generic declaration parameters arity/name/presence/order, both source locations and formatting-only control; actual Host/SDK PASS（16B 草稿），compatibility unknown.
- [x] 19.2：import quickfix explicit validated module/header origin titles, distinct competing candidates and canonical fallback fields, retain dedup/current binding; actual Host PASS（19A 草稿），pure proposal 非 public。
- [x] 31.1/31.8：legacy scenario formal native member entry/CX_RESULT, wrong entry exit2/no callbacks, mismatch exit1/owned actual value, unit registry+JSON coexist; actual v13 5 TU1/1 metadata2/2（31A 草稿），非 CLI/full plan。
- [x] 26A：native single-head Graph scaled-dot attention rank2/3 mixed batched QKV, explicit head mask/causal offset/hard exclusions, native forward parity and 28 central difference VJPs/rollback/cancel; actual SDK new+gated previous PASS（26A 草稿），非 public/GPU。
- [x] 03A：packaged CXC SDK C++23 default queue<int>::push_range genuine containers_ranges, deque storage/nonempty sized array/duplicates/FIFO/back/size/empty and incompatible range rejection; actual native PASS（CXC 03A 草稿），非 general adapter。
- [x] 16B/16.9：Capnp evolution ordered interface extends source names reorder/add/remove/qualified change, both source locations, formatting-only control; actual Host/SDK PASS（16B 草稿），compatibility unknown, 非 inheritance resolution.
- [x] 31.4：standalone named glob helper formal native member multi-star suffix retry/empty star/anchored mismatch/literal backslash/? count; actual v13 1 TU1/1 metadata2/2（31A 草稿），非 full plan/Windows.
- [x] 19.2：import quickfix explicit language gate C header-only/non-C++ none/C++ and Cpp2 both, document provider precedence/legacy absent; actual Host PASS（19A 草稿），pure proposal 非 public.
- [x] 26B：CPU JSON single-head scaled_dot_product_attention mixed ranks/mask/causal offset, Q/K/V/mask gradients/hard exclusions, typed errors & expanded budget; actual SDK new and prior gated direct PASS（26B 草稿），public/GPU 待。
- [x] 09B：generated_action_specification contained lexical output selector aliases, exact action IDs, normalized duplicate and ID/output owner collision typed rejection, original spelling/order retained; actual SDK5+6 PASS（09B 草稿），非 execution/CLI。
- [x] 03A：packaged CXC SDK C++23 flat_set<int> native runtime unsorted insertion, dedup/sorted traversal/contains/erase and immutable key rejection; actual SDK PASS（CXC 03A 草稿），非 C++26 constexpr/full macro/allocator.
- [x] 16B/16.9：Capnp evolution local annotation declarations name matching/add/remove/ID/ordered target/nested type changes, exact source positions/format control; actual Host/SDK PASS（16B 草稿），compatibility unknown.
- [x] 03A：packaged CXC SDK C++23 flat_map<int,int> native runtime try_emplace/ordered iteration/duplicate rejection/mutable mapped value/immutable key compile negative/insert_or_assign/at/contains/erase; actual SDK PASS（CXC 03A 草稿），非 full macro/allocator.
- [x] 16B/16.9：Capnp evolution ordered annotation applications name/optional exact source argument spelling at file/struct/field/enum/enumerant/interface, exact source locations and format control; actual Host/SDK PASS（16B 草稿），compatibility unknown, 非 value evaluation.
- [x] 19.2：explicit document link nonempty clickable range only; point at start/middle/EOF omitted and forged resolve stale; mapped collapse rejected without expansion; actual Host PASS（19A 草稿），非 public/native producer.
- [x] 03A：packaged CXC SDK C++23 flat_multiset<int> native duplicate retention/sorted traversal/count/equal_range/erase and immutable key negative; actual SDK PASS（CXC 03A 草稿），非 broad macro claim。
- [x] 26A：supervised-count WeightedGradientAccumulator scalar+seeded Graph means, native masked-sequence counts 1/3 true four-token mean, double sums/total weight, transactional typed/overflow/cancel and owning output; actual SDK weighted+prior seeded PASS（26A 草稿），非 GPU/public。
- [x] 31.6：native observation JSON normalize discarded parser sentinel only to null, preserve raw/exit/problem and structured malformed values; actual v13 2 TU1/1 metadata2/2（31B 草稿），public Linux timeout regression 尚待新链接。
- [x] 09B：generated command override directory/depfile contained relative path (cwd '.' retained), reject escape/absolute/root-only/control, exact valid spelling and typed errors; actual SDK4+15 PASS（09B 草稿），非 filesystem/execution/CLI。
- [x] 03A：packaged CXC SDK C++23 flat_multimap<int,int> duplicate retention/equivalent-key insertion order/count/equal_range/mutable mapped/immutable key reject/erase; actual native PASS（CXC 03A 草稿），非 full macro.
- [x] 16B/16.9：Capnp evolution numeric file ID changed old/new hex, equivalent spelling ignored, retain independent changes and no invented file token location; actual Host/SDK PASS（16B 草稿），compatibility unknown.
- [x] 31.6：public actual v13 Linux registered project mixed repetitions 3 cases×3 distinct records, outer pass/fail/skip 1/1/1 inner3/1/5, failure dominates/skip then pass/all skipped, capture bytes and fatal event retained; selected real fixture PASS（31B 草稿），非 timeout fix/full plan.
- [x] 19.2：explicit selected target/profile requires matching recorded context, unbound fields do not inherit search directories, source-parent and unselected legacy preserved; actual Host PASS（19A 草稿），非 preprocessor/public.
- [x] 26A：global L2 clip_grad_norm finite F32 tensors shared double norm/scale, owned results, empty/zero bound/strided/type/nonfinite/cancel/extreme; actual Graph→weighted mean→clipped norm→SGD and previous value clip SDK PASS（26A 草稿），非 public/GPU.
- [x] 09B：static generator env override <=128/nonempty name/control-free, omission/clear/replacement/empty values preserved and typed map failure redacted; actual SDK4+10 PASS（09B 草稿），非 process env/execution.
- [x] 03A：packaged CXC SDK C++23 constexpr integer to_chars/from_chars signed decimal/hex/end pointers/roundtrip/buffer limit/error unchanged destination/bool rejection; actual native+constexpr PASS（CXC 03A 草稿），非 floating/locale.
- [x] 16B/16.9：Capnp evolution exact ordered unresolved import alias/path metadata add/remove/reorder/rename, first applicable source import locations, formatting-only control; actual Host/SDK PASS（16B 草稿），non-resolved compatibility unknown.
- [x] 31.6：actual v13 Linux native registered project exact encoded case ID slash/space/%/UTF8 vs literal percent-looking, distinct immutable argv identity, pass/intentional fail and original names preserved; selected real fixture PASS（31B 草稿），非 timeout fix/full plan.
- [x] 19.2：document link canonical URI alias dedup only same exact range+targetKey, retain first original URI/tooltip/resolve identity, distinct target/deferred keys preserved; actual Host PASS（19A 草稿），非 physical equivalence/public.
- [x] 03A：packaged CXC SDK C++23 allocator_traits allocate_at_least default count >= requested/custom no-member fallback/construct/destroy/matched count deallocate/void reject, actual native+constexpr PASS（CXC 03A 草稿），非 general allocator.
- [x] 26A：transactional scheduled AdamWGroup shared LR/independent states/hyperparams, clone owned resume, real Graph weight+bias updates equivalent independent schedule, second failure/count/shape/cancel atomic rollback; actual SDK group+prior single PASS（26A 草稿），非 serialization/public/GPU.
- [x] 09B：static generator program/argv/arguments override control-free, 4096 positional count excluding executable, exact empty values/clear and typed diagnostics; actual SDK6+20 PASS（09B 草稿），native empty argv delivery pending.
- [x] 03A：packaged CXC SDK C++23 basic_const_iterator<int*> const deref/iter_move/random access/arithmetic/base/diff/index/live mutation/reference identity and write rejection; actual native+constexpr PASS（CXC 03A 草稿），非 full ranges.
- [x] 19.2：same callee explicit conflicting non-null overloadGroupId signature unavailable rather than arbitrary order, null cannot erase known identity, existing selection/fallback retained; actual Host PASS（19A 草稿），非 actual semantic resolution/public.
- [x] 16B/16.9：Capnp evolution unambiguous unmatched old/new field ordinal same name reported move and both locations, type/default/union/annotation remain visible, occupied ordinal priority preserved; actual Host/SDK PASS（16B 草稿），非 wire guarantee.
- [x] 31.6：actual v13 Linux duplicate registry before selection exit2, true runner-error/source lines/no callbacks, remove one conflict then same locked target executes intended single case; selected fixture PASS（31B 草稿），非 timeout fix/full plan.
- [x] 26A：named grouped AdamW GGUF checkpoint save/load existing schema with parameters/first-second moments/optional gradient map/step, caller configs/schedule not serialized, reversed member names and actual Graph next-step uninterrupted parity, strict bounds/metadata; actual SDK group+generic PASS（26A 草稿），非 public/GPU.
- [x] 09B：static command override unknown unsupported keys typed rejection, allowed command/assertion fields and documentary provenance retained; actual SDK5+5 PASS（09B 草稿），非 execution/CLI.
- [ ] 03A：packaged SDK C++23 bind_back actual failure genuine feature macro gates on __cpp_explicit_this_parameter; fixture/draft prepared, requires actual deducing-this implementation and native test before check.
- [x] 16B/16.9：Capnp evolution unambiguous same-name unmatched enumerator old/new ordinal move with both positions and annotation change, occupied/unrelated existing ordinal priority; actual Host/SDK PASS（16B 草稿），非 wire guarantee.
- [x] 31.6：actual v13 Linux workspace registered two member targets shared logical case ID separately results pass/skip, prefixed IDs and runner paths, exact workspace case only right runner; selected real fixture PASS（31B 草稿），非 full plan/timeout/Windows.
- [x] 19.2：type-fact hover among explicit contributing ranges prefer contained more-specific span independent input order, distinct types retained and incomparable original precedence; actual Host PASS（19A 草稿），非 compiler/public.
- [x] 19.2：inlay explicit cppSpelling prioritized (including cppSpelling-only), generic fallback and deferred resolve same label; actual Host PASS（19A 草稿），非 inference/public.
- [x] 31.6：actual v13 Linux manifest literal selector group configured name/tag intersection, CLI group replacement and literal regex-looking decoy reject, exact argv; real selected fixture PASS（31B 草稿），非 timeout/full plan.
- [x] 16B/16.9：owning source evolution JSON API symbolic change/compatibility labels, order/names/message/locations or null, owned results and empty report; actual Host/SDK PASS（16B 草稿），非 CLI/wire verdict.
- [x] 09B：wrapped actions override envelope rejects unrecognized top fields, documentary metadata and unwrapped IDs preserved; actual SDK7+4 PASS（09B 草稿），非 execution.
- [x] 04A/19A：standalone CXLSP built with actual v13 CX, archive and actual native link complete, standalone CXLSP 1 and both public semantic parity/workspace symbol binding CLI fixtures exit0 (19A draft plus tests/cxlsp_native_link_order.py). Exact recovered frozen source 170e742, newer staged editor scopes still require fresh public acceptance.
- [x] 26A：TrainingBatch U8 right-padding mask independent real zero token and owning Graph masked loss labels/mask snapshot, native parity and seeded VJP, ignored/pad/empty semantics, byte/metadata/shape/capacity/cancel transactional; actual SDK graph+existing batch PASS（26A 草稿），非 public/GPU.
- [x] 03A：packaged CXC C++23 common_reference reference_wrapper symmetric int&, const propagation/reference identity/live mutation/compile rejection, actual stable native+constexpr PASS（CXC 03A 草稿），非 named receiver candidate.
- [x] 19.2：direct call signature explicit cppSpelling preferred and generic fallback independently for return/params, null/empty/missing type no inference; actual Host PASS（19A 草稿），非 new linked public.
- [x] 31.6：actual v13 Linux manifest target pattern include/exclude list and normal run, exact excluded case typed selection error/no body; selected actual fixture PASS（31B 草稿），非 new timeout/full plan.
- [x] 16B/16.9：evolution_json_sources explicit before/after parse and side-specific error, report source metadata without import resolution; actual Host/SDK PASS（16B 草稿），非 linked CLI.
- [x] 16B/16.9：public cx capnp evolution --from OLD --against NEW [--out REPORT] 实际新链接 v17 CLI 通过，stdout/文件 report 一致、类型变化、缺参/无效源/错误命令选项实际拒绝，测试及草稿完成。
- [x] 03A：packaged CXC C++23 tuple-like tuple from/assign array, copy+conversion, tuple_cat array/pair and wrong extent compile reject; actual stable SDK native+constexpr PASS（CXC 03A 草稿），非 candidate.
- [x] 09B：static native test argument embedded NUL typed rejection at declaration, preserves omitted/empty positional/space/punctuation and config/report order; actual SDK3+3 PASS（09B 草稿），非 subprocess/public.
- [x] 19.2：semantic token range exact integer generation binding, equal floating request stale and float fallback/provider rows omitted, matching integer and omitted legacy preserved; actual Host PASS（19A 草稿），非 public/full-document.
- [x] 26A：TrainingBatch exact I64 owned token snapshot and Graph embedding→batch CE→table gradient→SGD, real token0 supervised and positional padding ignored, repeated/seeded gradients/empty/type/vocab/capacity; actual SDK new+prior graph PASS（26A 草稿），非 GPU/public.
- [x] 31.4/31.6：actual v13 Linux native registered project manifest seed31/CLI seed0 override and two replay calls, actual 4×2 cases each, ordered captures, stable zero-seed order; selected real fixture PASS（31B 草稿），非 full plan/timeout.
- [x] 03A：packaged CXC C++23 vector from_range CTAD/sized array/owned copy/unsized filter/empty take/invalid element reject; actual stable SDK native+constexpr PASS（CXC 03A 草稿），非 pending candidate.
- [x] 16B：owning declaration query retains explicit source interface extends/declared methods with or without index, owns params/results/nested type args/locations, resolved methods remain distinct; actual Host/SDK PASS（16B 草稿），非 RPC/linked CLI.
- [x] 19.2：TOML simple quoted schema field keys double/single pattern completion and exact regex-key location, unrelated/escaped unknown and bare retained; actual Host PASS（19A 草稿），非 full TOML/public.
- [x] 03A：packaged CXC C++23 vector insert_range/assign_range internal insertion/reserve/growth/returned iterator/retained values/replacement, constexpr and bad range rejects; actual stable SDK PASS（CXC 03A 草稿），非 pending candidate.
- [x] 26A：TrainingBatch padded causal GQA Graph rank4 query/KV groups, own exact ragged mask, causal/window/bidirectional/offset, hard padding query/key, shared V seeded gradients/padded zero and rollback; actual SDK new/prior mask PASS（26A 草稿），非 GPU/public.
- [x] 09B：static native test label rejects slash/newline/NUL, preserves exact case/accepted spaces/colon/backslash and legacy empty/duplicate typed diagnostics; actual SDK4+6 PASS（09B 草稿），非 actual selector/Windows/public.
- [x] 31.6：actual v13 Linux fixture construction/setup/body/teardown exception phases with real cleanup/trace/flags, standard/nonstandard error and empty source coordinates vs registration source, logical four fail/one pass; selected fixture PASS（31B 草稿），非 timeout/full plan.
- [x] 19.2：TOML pattern quoted inner keys simple basic/literal exact completion/content range, quote delimiters preserved and escaped/incomplete/value omitted; actual Host PASS（19A 草稿），非 full TOML/public.
- [x] 16B：lookup_declared_method exact source path/id and method name/ordinal without resolved inheritance index, owning nested types/positions and typed unknown/not_interface, indexed lookup preserved; actual Host/SDK PASS（16B 草稿），非 RPC/public.
- [x] 03A：packaged CXC SDK C++23 constexpr bitset<130> multiword boundary63/64/129 shifts/count/complement/padding/all and invalid constant index reject; actual stable native+constexpr PASS（CXC 03A 草稿），非 pending candidate.
- [x] 26A：Graph rank4 multihead_rope reshape native rank3→reshape with independent batch/head positions, width0/tail, VJP, rollback and real Q/K RoPE→GQA 14 central differences; actual SDK new+prior RoPE PASS（26A 草稿），非 public/GPU.
- [ ] 03A：packaged CXC C++23 mdspan extents/layout mapping blocked at header line175: non-template __all_dynamic called with template syntax. Matched valid/invalid constrained specialization controls actual SDK passed; SDK assembly patch16 corrected call; actual isolated header overlay advanced to line505 initializer_list CTAD, full SDK preparation and mapping fixture remain pending, no macro uplift.
- [x] 09B：static migration imports keyed nonempty alias/object descriptor, exact local linked and independent order-only alias collision typed rejection, repeated link positions/metadata preserved; actual SDK2+6 PASS（09B 草稿），非 registry/network/public.
- [x] 31.6：actual v13 Linux registered adapter manifest explicit cwd vs workspace/member/external caller, competing input markers and same binary, actual runner.directory and no caller lock; selected real fixture PASS（31B 草稿），非 timeout/full plan.
- [x] 16B：owning dependency source roles field/interface base/parameter/result and optional method ordinal/member index, distinguish same-name input/output, nested/unresolved retained; actual Host/SDK PASS（16B 草稿），非 RPC/public.
- [x] 19.2：code lens explicit text/sourceText matches current open source and integer version, same-version different text cannot render/resolve stale lens, eager/deferred/legacy omission retained; actual Host PASS（19A 草稿），非 public.
- [x] 03A：constrained partial specialization integer/structural NTTP legitimate dependent function-template predicate native+constexpr, non-template explicit template call rejected in both matched controls, actual stable compiler PASS（CXC 03A 草稿），非 mdspan/CTAD broad.
- [x] 19.2：code lens local lexical actual reference count only nonempty valid in-document exact endpoints, point/reverse/out-of-range omitted; eager/deferred preserved; actual Host PASS（19A 草稿），非 provider/public.
- [x] 16B：owning local annotation declaration query name/explicit ID with ordered targets/nested type/location, duplicate ID ambiguity and missing/qualified unresolved, actual Host/SDK PASS（16B 草稿），非 RPC/public.
- [x] 31.5/31.6：actual v13 Linux public registered runner binary capture65537→65536 raw bytes, NUL/invalid UTF8 replacement stdout/truncation true, stderr valid unaffected and nested/outer projection identical, selected fixture PASS（31B 草稿），非 timeout/full plan.
- [x] 26B：CPU direct JSON multihead_rope rank4 F32 explicit bounded rotaryDim/offset/theta, exact independent head rotation/weighted VJP/tail/identity/empty and typed budget/backend rejects; actual SDK new+prior rope direct PASS（26B 草稿），public/GPU 待.
- [x] 03A：SDK mdspan ordinary consteval predicate structural array/span NTTP positive/negative controls actual stable compiler PASS; authoritative header patch16 advances isolated actual overlay past line175, line505 CTAD remains blocked. Non-full SDK（CXC 03A 草稿）.
- [x] 09B：static import descriptor requires nonempty single-line NUL-free dependency string, exact coordinates/metadata retained, actual SDK2+7 and 3 affected graph regressions PASS（09B 草稿），非 resolution/network/public.
- [x] 31.6：actual v13 Linux real child passing valid JSON with wrapper exit7 is outer runner-error not pass, retains actual status/raw stdout/nested exit0; repair wrapper same actual project PASS（31B 草稿），非 timeout/full plan.
- [x] 16B：owning query_annotation_applications exact literal names and six source kinds, repeat occurrences, optional member ordinal/path/expression/location owned, unknown empty; actual Host/SDK PASS（16B 草稿），非 public/RPC.
- [x] 19.2：selection range lexer-matched nonempty argument/subscript group interior before punctuation, unmatched/empty/literal not inferred, opener adjacency retained; actual Host delimiter+general suites PASS（19A 草稿），非 AST/public.
- [x] 26A：Graph split_attention_heads [B,T,H*D]→[B,H,T,D] and merge inverse, exact order and VJPs, empty/rollback/cancel, QKV projection→GQA→merge actual 20 finite differences; SDK new layout+prior rank4 RoPE PASS（26A 草稿），非 public/GPU.
- [x] 16B：owning query_import_declaration exact alias/own path/location after source destruction, case-sensitive and missing/qualified/path/duplicate ambiguity typed; actual Host/SDK PASS（16B 草稿），no load/public.
- [x] 31.6/31.8：actual v13 Linux workspace two actual native legacy JSON scenario and registered runner, outer1pass/1skip, separate protocol and precise legacy selection original args/result/no unit runner; actual fixture PASS（31B 草稿），非 full plan/timeout.
- [ ] 03A：actual stable compiler initializer_list CTAD homogeneous direct brace deduction blocked while user template constructor control passes; narrow current-instantiation candidate source/test/draft ready, requires actual new CXC build and regression before check.
- [x] 26B：direct CPU JSON split/merge_attention_heads explicit split head count, merge rank4 inverse, exact position/weighted VJPs/empty and typed shape/ref/backend/capacity; actual SDK new+prior multihead RoPE PASS（26B 草稿），public/GPU 待.
- [x] 09B：static native import alias key [a-z][A-Za-z0-9_-]{0,62}, exact identity/order/metadata and previous empty/collision errors; actual SDK4+11 PASS（09B 草稿），非 registry/project/public.
- [x] 19.2：contiguous lexer identifier/:: chain qualified lexical parent selection, literal/noncontiguous excluded, actual Host targeted+general PASS（19A 草稿），非 semantic resolution/public.
- [x] 03A：packaged CXC C++23 reference_constructs/converts_from_temporary public traits prvalue/lvalue/xvalue/conversion/explicit distinction/nonreference and false trait negative, actual stable SDK native+constexpr PASS（CXC 03A 草稿），no dangling runtime.
- [x] 19.2：lexical numeric preprocessing-token intermediate selection decimal/exponent/digit separators, binary operator excluded; actual Host targeted+general PASS（19A 草稿），非 literal semantic validity/public.
- [x] 26A：differentiable RMS pre-norm transformer Graph QKV/GQA/causal/additive-mask/out+residual/optional GELU FFN, native plain+FFN forward parity, 28 finite differences input/weights/mask, transactional rollback/cancel; actual SDK new+prior layout PASS（26A 草稿），非 GPU/public.
- [x] 31.6：mixed native workspace runner option guard exact registered selection before rejecting unrelated legacy, actual v13 failure reproduced; source/test/draft ready, actual v15 selected fixture required. Fresh actual v15 Linux fixture PASS.
- [x] 09B：static optional native import adapter container omitted/empty/populated objects distinct and nonobject typed rejection, exact metadata/link order; actual SDK3+5 PASS（09B 草稿），非 resolver/execution/public.
- [x] 03A：packaged CXC C++23 tuple/pair source lvalue reference identity/mutation and conversion-temporary long reference ctor reject trait+direct, actual stable SDK native+constexpr PASS（CXC 03A 草稿），no invalid runtime.
- [x] 16B/16.9：optional real file ID @ source byte/line/column in AST/schema JSON/evolution both sides, synthetic absent null; actual Host/SDK existing evolution and schema JSON both PASS（16B 草稿），非 linked CLI.
- [x] 19.2：lexical multiline #define physical continuation fold LF/CRLF/CR, single-line/raw literal fake omitted; actual Host targeted/general PASS（19A 草稿），非 expansion/public.
- [x] 03A：packaged CXC C++23 move_only_function cv/ref/noexcept rvalue-only/const lvalue, invocation and nothrow traits, throwing/lvalue mismatch rejected; actual stable native PASS（CXC 03A 草稿），no empty invocation.
- [x] 31.6：actual v13 Linux --affected runtime file valid→invalid→valid no compile-source edits, actual pass→fail→pass with capture and rerun reasons, no stale pass; selected fixture PASS（31B 草稿），非 cache perf/full plan.
- [x] 16B/16.9：linked source graph retains actual root file ID @ location, imported source never substitutes, synthetic root absent retained; actual Host/SDK real 2-node fixture PASS（16B 草稿），非 external/public.
- [x] 19.2：callable completion C-family complete block-comment separators existing actual '(' retained/no duplicate snippet, fake/incomplete/non-C omitted; actual Host PASS（19A 草稿），非 public.
- [x] 26B：direct CPU JSON transformer_block 5/6/7/8 operands QKVO/optional FFN and mask, strict heads/depth/eps/causal/activation, GELU/SiLU/tanh/sigmoid analytic weighted gradients and typed capacity/provider rejects; actual SDK new+prior head direct PASS（26B 草稿），public/GPU 待.
- [x] 09B：shared represented import alias coordinate conflicts across consumers typed rejection, same alias identical coordinate/distinct aliases preserved, exact per-target metadata; actual SDK3+3 PASS（09B 草稿），非 adapter/digest/registry/public.
- [x] 03A：packaged CXC C++23 formattable custom formatter int parse, const custom/range element formats decimal/hex width and unsupported type compile reject; actual stable native PASS（CXC 03A 草稿），非 pending candidate.
- [x] 03A：packaged CXC C++23 range format kind s/?s char arrays, m pairs, n no brackets, invalid int range s/m reject; actual stable native PASS（CXC 03A 草稿），非 pending candidate.
- [x] 31.4/31.6：actual v13 Linux per-invocation runner budgets same executable labels independent seed/repeat/budget, limit rejects before body then exact CLI override only selected and actual two executions; selected fixture PASS（31B 草稿），非 compiler perf/full plan.
- [x] 19.2：canonical import quickfix local request alias maps to current open-document URI edits, integer version gates and float omitted, planner/source exact gate retained; actual Host PASS（19A 草稿），pure proposal 非 public.
- [x] 03A：packaged CXC C++23 combined spanstream mutable backing read/write independent seek/rebind and const-span rejection; actual stable native PASS（CXC 03A 草稿），非 pending candidate.
- [x] 26A：learned RMS gated Transformer Graph QKV/GQA/additive mask/two residuals/SwiGLU+GEGLU, native parity including tied scale, 108 finite differences all inputs/projections/scales/mask, invalid/capacity rollback/cancel; actual SDK gated+prior ordinary PASS（26A 草稿），非 cache/GPU/public.
- [x] 16B：layout invalid file ID and Markdown mismatched ID diagnostics use real source @ location, absent synthetic retains default/guards; actual Host/SDK PASS（16B 草稿），非 public.
- [x] 09B：static auxiliary copy input contained lexical file paths, preserves nested/generated/nonASCII/space/original order and source overlap without adding native compile source; actual SDK2+13 PASS（09B 草稿），非 filesystem/copy/hash/public.
- [x] 03A：packaged CXC C++23 list prepend_range/append_range preserves existing node iterator/address, exact size/order and bad element rejects; actual stable native PASS（CXC 03A 草稿），非 pending candidate.
- [x] 03A：packaged CXC C++23 map insert_range ordered tree from sized pairs, existing duplicate unchanged, node iterator stable, incompatible range rejects; actual stable native PASS（CXC 03A 草稿），非 pending candidate.
- [x] 19.2：lexical import folding same-line complete leading block comments around #include/import/export import, fake/comment/contextual omitted, actual Host targeted+general PASS（19A 草稿），非 dependency/public.
- [x] 16B：Markdown source/layout builtin scalar and nested List type correspondence detects mismatched same field identity and actual source loc; actual Host/SDK PASS（16B 草稿），非 named resolution/full equivalence.
- [x] 09B：static represented original artifact identity absent fallback/multiple exact path order independent from native output, empty/NUL/CR/LF/exact duplicate typed reject; actual SDK3+5 PASS（09B 草稿），非 content/hash/filesystem.
- [x] 26B：direct CPU JSON gated_transformer_block ten/eleven refs incl RMS scales and gate/up/down/optional mask, strict heads/eps/causal/SwiGLU/GEGLU, analytic weighted VJPs incl tied scales, typed capacity/backend; actual SDK new+prior ordinary direct PASS（26B 草稿），public/GPU 待.
- [x] 31.6/07A：native selected test dev link graph scoped effective deps helper, ordinary app/static/unselected/host unchanged, original Plan unchanged; actual v13 formal native1 TU1/1 metadata2/2（31B 草稿），非 actual linked project.
- [x] 31.6/07A：real registered runner links dev static dependency and reobserves changed input; old v13 actual CX4010, model passed, public source/test/draft ready; fresh linked v15 must pass. Fresh actual v15 Linux fixture PASS.
- [x] 19.2：lexical import folding adjacent complete block-comment separator after import (without blank), header/module/export group, contextual call/assignment/empty omitted; actual Host targeted+general PASS（19A 草稿），非 semantic/public.
- [x] 16B：Markdown source/layout explicit default presence correspondence distinguishes implicit vs explicit zero equal bits, both mistaken pairing directions reject with actual field location; actual Host/SDK PASS（16B 草稿），非 semantic equality/public.
- [x] 31.6/07A：actual v13 ordinary static dependency registered project archive source change7→8→7 and affected locked actual pass/fail/pass, shared positive fixture keeps dev case pending; selected fixture PASS（31B 草稿），非 dev fix/perf/full plan.
- [x] 26A：optional rotary Q/K per-head before attention in ordinary/gated Transformer Graph, dimension/offset/theta, V unchanged, native composition parity+60 finite differences/input/weights/scales, width0 and rollback; actual SDK rotary+prior gated PASS（26A 草稿），非 cache/GPU/public.
- [x] 09B：shared profile evaluator validates canonical single or Debug/Release pair before callback and exact returned profile identity, Context generated material fixed/shared vs varied relocation; actual SDK7+7 PASS（09B 草稿），非 actual CMake/Xmake/native/CLI/hashes.
- [x] 19.2：callable completion C-family line comments LF/CRLF/CR and immediate splices preserve real later parenthesis, fake/EOF/non-C omitted, prior block/newline controls; actual Host PASS（19A 草稿），非 semantic/public.
- [x] 16B：generic interface source docs permits catalog alongside concrete layouts and reports ordered type params/method signature, retains generic struct and interface-valued field rejection; actual Host/SDK PASS（16B 草稿），非 wire/RPC implementation/public.
- [x] 31.6：actual v13 Linux nonempty legacy native.arguments rejects registered list/test before compile or body, clear args + re-lock actual registered unit selected correct flag; selected fixture PASS（31B 草稿），非 pending fix/full plan.
- [x] 26B：direct JSON rotary options ordinary/gated Transformer dimension/offset/theta strict dependent presence/even depth, default/zero identical; both analytic attention and 44 finite differences, typed errors; actual SDK rotary+ordinary+gated 3 programs PASS（26B 草稿），public/GPU 待.
- [x] 09B：generated profile relocation collision typed destination error when generic and pre-prefixed path converge even equal contents, preserves ordinary distinct/shared nonrelocated forms; actual SDK3+2 PASS（09B 草稿），非 filesystem/digest/public.
- [x] 19.2：type hierarchy explicit boolean deprecated tag prepare/parent/subtype emitted true, false/nonbool omitted and original identity/ranges retained; actual Host PASS（19A 草稿），非 semantic inference/public.
- [x] 16B：owning ChildDeclaration exact ordered generic parameters and annotation raw argument/location metadata, nested struct/interface/enum and empty controls after document destroyed; actual Host/SDK PASS（16B 草稿），非 public.
- [x] 31.6/31.8：actual v13 Linux explicit adapter opt-in real cx-test executable emits process result without config, manifest-only migration to runner after relock real pass/skip registered results, execution marker; selected fixture PASS（31B 草稿），非 binary identity/full plan.
- [x] 09B：generated profile usage relocation only complete component-prefix actual represented material directories/exact file identities, unrelated system/common/perFile/file-set metadata retained; actual SDK Context shared+both profile projections PASS（09B 草稿），非 actual filesystem relocation/hashes/public.
- [x] 31.6：actual v13 Linux configured runner selector changed manifest locked list/test typed rejection/no marker then explicit relock actual selected second skip, prior execution retained; selected fixture PASS（31B 草稿），非 full plan.
- [x] 19.2：type hierarchy optional row URI canonical and integer version binding in prepare/super/subtype, unrelated/stale/floating omitted and legacy fields absent unchanged; actual Host PASS（19A 草稿），non-inference/public.
- [x] 16B：resolved interface index from other source same-name cannot attach methods to actual struct/enum root/child; lookup typed not_interface, matching real interface kept; actual Host/SDK PASS（16B 草稿），非 public/RPC.
- [x] 31.6：actual v13 Linux target exact prefix preserves configured name/tag/repeat for two passes; exact unit identity clears name/tag but retains repeat two skips, actual execution and list controls; selected fixture PASS（31B 草稿），非 full plan.
- [x] 16B：owning LayoutDocument optional file ID source @ preserved after source AST destruction, exact shifted position and absent synthetic; actual Host/SDK PASS（16B 草稿），非 public/RPC.
- [x] 19.2：actual editor_facts type entry normalize retains validated optional URI/version/deprecated, normalized report→hierarchy tag and stale/mismatched omitted; real Host normalizer+hierarchy PASS（19A 草稿），非 producer/public.
- [x] 09B：generated file tree Context.emit/relocation rejects ancestor/descendant and lexical alias collisions, exact same path/body and siblings preserved, actual CXC SDK direct/tree/split forms and 4 typed negatives PASS（09B 草稿），非 output materialization/native CLI.
- [x] 16B：owning FieldDescription contains owning declaration location/annotations/ordered generic params distinct from field metadata, nested generic by ID/path/destruction/plain controls; actual Host/SDK PASS（16B 草稿），非 public.
- [x] 31.1/31.6：actual v13 Linux preview C++23 lock rejects required C++26, relock C++26 real registry/matcher move-only expected pass/optional skip, actual __cplusplus202611; selected fixture PASS（31B 草稿），非 stable C++23/install/module.
- [x] 19.2：actual type hierarchy normalization retains explicit name selectionRange distinct from full extent; absent falls back, out-of-extent/ambiguous mapping omitted; actual Host PASS（19A 草稿），非 producer/public.
- [x] 16B：owning MethodDescription requested interface source context (location/annotations/generic params/extends), inherited declaring_interface distinct; direct/index after destruction actual Host/SDK PASS（16B 草稿），非 RPC.
- [x] 31.1/31.6：actual v13 Linux stable C++23 public source registry/matcher move-only expected pass and independent skip, actual __cplusplus202302; selected fixture PASS（31B 草稿），非 separate SDK install/module.
- [x] 09B：Context emit/declare action output rejects exact or parent-child overlap either order, distinct siblings and repeated normalized declarations accepted; actual SDK PASS（09B 草稿），非 materialization/native CLI.
- [x] 26A：ordinary/gated ragged TrainingBatch Graph Transformer blocks, padded-input variations preserve supervised output/loss/parameter gradients; native SDK new batch and rotary regressions PASS（26A 草稿），非 public CLI/GPU.
- [x] 16B/16.10：nested descriptor optional union_member owns AST, canonical emit/reparse, layout ordinals/discriminants/Child and single-arm invalid; actual Host/SDK PASS（16B 草稿），非 dynamic codec/generated C++/RPC.
- [x] 19A：real normalized completion explicit labelDetails gated by client boolean, preserve insert text and deferred detail, distinct display metadata dedup and invalid fields; actual Host PASS（19A 草稿），非 public/producer.
- [x] 26B：ordinary/gated Transformer JSON ragged TrainingBatch sequences, metadata/size/provider rejection, mask parity and padded loss/gradient invariance; actual native SDK handler + rotary PASS（26B 草稿），public fixture source-ready only.
- [x] 09B：final multi-profile configured material vs each graph action output/depfile overlap, three accepted and three rejected layouts, actual SDK PASS（09B 草稿），非 physical execution/CLI.
- [x] 31B/31.8：actual v13 Linux mandatory Strict Cpp2 static producer + C++ registered test consumer with real nested CXC driver and cppfront, source42→41→42 pass/fail/pass; selected fixture PASS（31B 草稿），非 same-package Strict runtime/full plan.
- [x] 19A：normalized provider InsertReplaceEdit explicit client opt-in, precise token prefix/full span, legacy edit and snippet/deferred metadata retained; actual Host PASS（19A 草稿），非 public.
- [x] 31.1/31.6/28B：actual v13 Linux real standalone cx-test runner archive CPS installed/relocated, no source consumer, Debug linked and pass/skip capture plus private header absent; actual selected fixture PASS（31B 草稿），非 full SDK/module.
- [x] 09B：mixed file-set provenance bases split only represented members, common ordinary/empty stable, generated relocated; actual SDK 2/2 PASS（09B 草稿），非 public CMake/materialization.
- [x] 26B：native JSON TrainingBatch embedding → sequence CE owned labels/mask → weighted table VJP, real zero/duplicate/ignore/empty and typed negatives; new and prior direct actual SDK PASS（26B 草稿），public fixture pending.
- [x] 16B/16.10：owning nested descriptor Document+Layout binding actual dynamic native wire encode/decode, structure/Void arms round-trip, conflict and invalid single arm reject; actual Host/SDK PASS（16B 草稿），非 generated C++/RPC/public.
- [x] 26B：fresh CX v14 public Tensor JSON abs actual Linux 4/4 PASS (tests/tensor_graph_abs_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON adaptive_average_pool actual Linux 4/4 PASS (tests/tensor_graph_adaptive_average_pool_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON adaptive_max_pool actual Linux 6/6 PASS (tests/tensor_graph_adaptive_max_pool_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON affine_norm actual Linux 2/2 PASS (tests/tensor_graph_affine_norm_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON bce actual Linux 3/3 PASS (tests/tensor_graph_bce_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON clamp actual Linux 4/4 PASS (tests/tensor_graph_clamp_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON cross_entropy actual Linux 2/2 PASS (tests/tensor_graph_cross_entropy_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON embedding actual Linux 3/3 PASS (tests/tensor_graph_embedding_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON expm1 actual Linux 5/5 PASS (tests/tensor_graph_expm1_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON gated_feed_forward actual Linux 2/2 PASS (tests/tensor_graph_gated_feed_forward_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON gru actual Linux 2/2 PASS (tests/tensor_graph_gru_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON huber actual Linux 3/3 PASS (tests/tensor_graph_huber_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON l1_distance actual Linux 3/3 PASS (tests/tensor_graph_l1_distance_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON l2_distance actual Linux 3/3 PASS (tests/tensor_graph_l2_distance_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON label_smoothed_ce actual Linux 3/3 PASS (tests/tensor_graph_label_smoothed_ce_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON log1p actual Linux 4/4 PASS (tests/tensor_graph_log1p_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON lstm actual Linux 2/2 PASS (tests/tensor_graph_lstm_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON mae actual Linux 3/3 PASS (tests/tensor_graph_mae_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON masked_huber actual Linux 3/3 PASS (tests/tensor_graph_masked_huber_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON masked_mse actual Linux 3/3 PASS (tests/tensor_graph_masked_mse_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON masked_sequence_ce actual Linux 3/3 PASS (tests/tensor_graph_masked_sequence_ce_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON nll actual Linux 4/4 PASS (tests/tensor_graph_nll_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON pixel_rearrange actual Linux 3/3 PASS (tests/tensor_graph_pixel_rearrange_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON rope actual Linux 3/3 PASS (tests/tensor_graph_rope_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON scatter_mean actual Linux 3/3 PASS (tests/tensor_graph_scatter_mean_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON scatter_sum actual Linux 4/4 PASS (tests/tensor_graph_scatter_sum_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 26B：fresh CX v14 public Tensor JSON single_head_attention actual Linux 3/3 PASS (tests/tensor_graph_single_head_attention_public_cli.py, corresponding source and 26B draft), CPU only.
- [x] 09B：fresh CX v14 public migration redundant linked/order-only dependency selected viewer builds both prerequisites, links only math archive, runtime 42 actual PASS (09B draft).
- [x] 31.6：fresh CX v14 registered runner timeout actual public selected test passed; exit124/null report and CLI override timeout8 success (31B draft).
- [x] 01A/04A：fresh CX v14 actual PCH why native public selected test 1/1 PASS; actual selfbuild cross-entropy provider link closure final 1 compiled/935 cached (04A draft).
- [x] 09B：fresh CX v14 migration tags public fixture failed at manifest unknown field native.tests[0].tags; preserve actual test and repair parser/manifest integration, rerun fresh v15. Fresh actual v15 Linux fixture PASS.
- [x] 09B：actual embedded manifest schema accepts singleton/native tests[].tags exact nonempty CTest labels and roundtrip, eight typed negatives; actual SDK native overlay fixture PASS (09B draft). Public full migration tags still pending fresh v15.
- [x] 31B/28B：actual fresh v14 Linux preview C++29 runner archive installed via CPS and relocated, stable C++23 consumer uses delivered headers/archive only __cplusplus202302, actual pass/skip and captured output fixture1/1 PASS (31B draft), non full package/ABI.
- [x] 19A real normalized completion explicit deprecated bool, client tag 1 or legacy field capability, false/nonbool unsupported omitted and dedup/resolve/insertion preserved; actual Host PASS (19A draft), non producer/public.
- [x] 16B/16.10 owning nested descriptor binding aggregates deterministic qualified invalid/duplicate fields/ordinals/type errors; actual valid out-of-order layout and six errors Host/SDK PASS (16B draft), non public/RPC.
- [x] 26A：scheduled MomentumSGD/RMSProp group clone velocity/running-square state, shared rate and independent member state, rollback on later shape/nonfinite/cancel, resumed parity and mismatch reject; actual Graph weight/bias SDK new+prior scalar PASS (26A draft), non public/GPU.
- [x] 09B：profile include common/per-file normal/system relocation preserves ancestor for retained configured files, mixed original+new, generated-only move, dedup; actual SDK new + affected usage 2/2 PASS (09B draft), non physical include/public.
- [x] 19A：normalized typed hover contentFormat preference first recognized plain/Markdown and exact type/metadata/range preserved; actual Host helper and real facts normalization PASS (19A draft), dispatcher source-ready only, non standalone/public.
- [x] 31B/31.7：actual v14 isolated C++29 registered downstream logging adapter with actual domain pass/fail, MemorySink capacity failures do not alter result, StreamSink four captured JSONL records including failure/summary; selected fixture1/1 PASS (31B draft), non full package/OS logging.
- [x] 26A：real weighted/equal Graph gradients accumulation→optional global norm clip→scheduled AdamW/Momentum/RMSProp group, owned results/counters/rate, clear only after commit and rollback validation; actual native SDK new+prior group PASS (26A draft), module/public/GPU separate.
- [x] 16B/16.10：owning nested descriptor enums explicit ordinals/default and scalar/List native dynamic wire roundtrip, aggregate collision/unknown enum and invalid descriptors rejected, actual Host/SDK PASS (16B draft), non generated C++/RPC/public.
- [x] 09B：candidate export auxiliary provenance stable union for material copy + precise per-profile metadata, real Graph/evaluator/helper SDK native PASS and actual export callsite compiled; mismatch controls retained (09B draft), non materialized/public.
- [x] 31B/31.7：actual v14 independent C++29 registry async adapter lazy task/EventLoop cooperative sleep, caller-owned balance42→41→42 actual pass/fail/pass, assertion not process error, frames cleaned and teardown; selected fixture1/1 PASS (31B draft), non timeout/named module.
- [x] 26A：named MomentumSGD group GGUF checkpoint resume owning parameters/optional gradients/velocity and shared step, name reordered parity and typed invalid state/name/shape/limit; actual SDK new and AdamW regression PASS (26A draft), non public/GPU.
- [x] 16B/16.10：typed descriptor explicit wire override respects OptionalPolicy, optional arithmetic requires explicit presence, scalar non-arithmetic rejection, Text nullable pointer layout; constexpr member pointer remove top-level cv only, actual Host/SDK PASS (16B draft), non new null codec/public.
- [x] 26A：named RMSProp GGUF group checkpoint resume running square, params/optional gradients/shared step, reject first moment/negative square/name/shape/limit, reordered next step parity; actual SDK new+Momentum regression PASS (26A draft), non public/GPU.
- [x] 31B/31.7：actual v14 isolated C++29 real SDK typed model JSON table decoder, owned rows survive parser/text lifetime, pass/fail by row then repaired exact encoded selection actual PASS, selected fixture1/1 (31B draft), non installed module/full plan.
- [x] 19A：opt-in native type occurrence callContext.returnType and parameters.type with explicit report-local ID/unit/provider/index and observation range, defaults unchanged; actual normalized report Host PASS (19A draft), non producer/public.
- [x] 09B：candidate export action order-only material collector actual five file and five directory identities from independent profiles with configured/output suppression; actual SDK fixture observes mutated production collector state, real export callsite compile-only PASS (09B draft), non public materialization.
- [ ] 04A/04B all 64 activities: complete applicable real unit and instrumentation acceptance under delivery plan update (12:39); existing tested scope remains recorded, no implicit instrumentation pass.
- [x] 31B/31.7：actual v14 isolated C++29 process adapter native unit evidence + instrumented public consumer1/1, actual child cwd/argv exit7/8/7 and parent pass/fail/pass, stdout/stderr assertions and lifecycle child report counters/event equality (31B draft), non remote/new OS.
- [x] 26A：weighted in-flight GGUF checkpoint F64 owning sums/count/weight, named/reordered resume and typed invalid states; actual native unit and instrumentation of real optimizer step_count and accumulator count/weight on cancellation/commit, new+weighted regression SDK2/2 PASS (26A draft), non integrated optimizer save/public/GPU.
- [x] 01A/04B：actual existing unit/integration incrementality plus per-TU production receipt instrumentation via v14 real user C++ project, exact 3/0→0/3→1/2(a.cpp)→2/1(a,b.cpp), output23→25→45, existing CI registration; fresh selected fixture1/1 PASS (01A draft), non speed baseline.
- [x] 16B/16.10：typed owning bound model fields/alias map repeated native encoding, unit+test-local instrumentation actual 2 messages/112 bytes/default1/explicit1 and rejected alias path, actual Host/SDK PASS (16B draft), non generated C++/reflection/RPC/public.
- [x] 31B/16B：actual v14 C++29 source consumer Capnp typed packed nested record, unit and instrumented child report pass/fail/pass score42→101→43, actual byte count and owned decoded value plus validation child.score and event/counter/lifecycle equality, selected fixture1/1 PASS (31B draft), non installed/network.
- [x] 26A：single versioned GGUF AdamW accumulated group F32 params/moments + F64 pending sums, real unit+instrumented step/count/weight/moment rollback cancellation/fault, resumed exact uninterrupted clip/commit parity and malformed rejection; actual SDK new+prior AdamW 2/2 PASS (26A draft), non dataset/RNG/GPU/public.
- [x] 09B：production candidate directory materializer writes actual materialDirectories present/created-generated/created-source receipts, separate native unit+instrumentation owned filesystem fixtures 2/2 PASS, actual export callsite compile-only (09B draft), unchanged fresh actual v18 public receipt PASS (two present/one created-source/one created-generated, no generator execution; prior v17 missing declared output failure preserved).
- [x] 26A：single GGUF Momentum accumulated group params/velocity/F64 pending sums, unit+instrumented real step/counter/velocity unchanged by cancellation/fault, resumed clip/commit exact uninterrupted parity and invalid state reject; actual SDK new+prior 2/2 PASS (26A draft), non iterator/RNG/public/GPU.
- [x] 31B/31.7：actual v14 downstream C++29 CoreFS temp fixture real setup/body/teardown, unit prior lifecycle and instrumented trace/events/counters, 42→41→42 pass/fail/pass, each cleanup preserves caller sentinel; selected fixture1/1 PASS (31B draft), non durability/other OS.
- [x] 19A：native context explicit typeRole computed/declared/expected and real rangeMeaning, separate unit+instrumentation actual emitted four JSONL states bound ok, changed text/version unavailable, changed snapshot stale; actual Host PASS (19A draft), no proof/public/producer.
- [x] 26A：single GGUF accumulated RMSProp params/running square/F64 sums, unit+instrumented actual step/count/weight/mean-square rollback and resumed clip/commit exact parity, invalid state reject; actual SDK new+prior 2/2 PASS (26A draft), non iterator/RNG/GPU/public.
- [x] 16B/16.10：native typed encode/decode model validation vs wire Error variant, optional absent/present and list roundtrip, actual unit+wire instrumentation 2 messages/192 bytes plus validation/wire/decode error path; Host/SDK PASS (16B draft), non automatic reflection/generated/RPC/public.
- [x] 31B/29B：actual v14 locally owned valid IPC application reply correlation, native unit + instrument state pending/retained/bytes/cancel/close and actual reversed responses, user value7→8→7 pass/fail/pass report/event parity; selected fixture1/1 PASS (31B draft), non actual endpoint/socket/untrusted input/full plan.
- [x] 31B/23A：actual v14 headless GPUI State subscription and FrameScheduler new generation/failed ticket retry/settle/unsubscribe/close, unit prior scope and actual instrumentation events/counters pass/fail/pass; selected fixture1/1 PASS (31B draft), non window/GPU.
- [x] 26A：restored named Graph trainer owning params by node/name, native reverse-mode weighted accumulation, unit+instrumented cancellation/owner commit and next gradient/recheckpoint exact resume; actual SDK named Momentum fixture and prior 2/2 PASS (26A draft), non other optimizer/module/public/GPU.
- [x] 19A：native type occurrence sourceRange+current URI UTF16 half-open/point before mapping/count/limit, unit+independent actual instrumentation totals1,0,1,2 and truncation PASS Host (19A draft), non producer/public.
- [x] 09B：conditional equivalent native test execution contract across differing source declaration positions, preserve per-profile origin/first and reject real differences; separate unit+production receipt instrumentation actual SDK2/2 PASS (09B draft), export callsite compile-only, public pending.
- [x] 16B/16.10：typed Buffer owning octet array and Capnp Data native bridge, optional/empty, per-index invalid octet and length/schema metadata; actual unit+instrumentation 2 messages120 bytes and header-only schema Host/SDK PASS (16B draft), non reflection/CLI/RPC.
- [x] 26A：fresh owning named Graph trainer factory AdamW/Momentum/RMSProp no checkpoint precondition, real unit+instrumentation actual gradients and clip reject step/count/weight/owner rollback, successful commit states, native SDK new+prior 2/2 PASS (26A draft), header CPU only.
- [x] 31B/HTTP：actual v14 locally owned Router POST and ResponseDelivery completion/cancel, unit+instrumented exactly-once callback/owned release and actual405 Allow POST under RFC9110, domain pass/fail/pass and parent/child events; selected fixture1/1 PASS (31B draft), no real network/transport.
- [x] 26A：named Graph trainer explicit incoming gradient same shape VJP weighted microbatches, unit+instrumentation wrong seed/shape/override/cancel rollback and actual parameter/velocity commit, SDK new+prior 2/2 PASS (26A draft with official PyTorch VJP references), non PyTorch compatibility/public/GPU.
- [x] 09A/09B：official CMake set_property APPEND label list semantics, empty ignored/order spelling duplicates preserved, replacement/clear and unsupported APPEND_STRING/non-label distinct; real unit+Graph/receipt instrumentation SDK2/2 PASS (09B draft), frontend callsite compile-only, public pending.
- [x] 19A：official LSP3.17 signature labelOffsetSupport native direct/function/overload UTF16 offsets while appending, legacy strings/repeated labels/astral/variadic/active unit + actual independent instrumentation tuples and active0/1/2 Host PASS (19A draft), standalone dispatch source ready only.
- [x] 16B/16.10：official Capnp schema/encoding std::byte→UInt8 and vector List(UInt8), fixed array explicit Data, typed unit+independent native Reader byte list/tag/count instrumentation and valid shorter Data rejection, actual Host/SDK PASS (16B draft), non public/interop/RPC.
- [x] 26A：researched forward-only named trainer eval separate training mode, actual owning Graph outputs and mutation isolation, unit+instrumentation pending gradients/step/count/weight/velocity unchanged by eval/fault/cancel, update changes prediction, SDK new+prior 2/2 PASS (26A draft), non public/GPU.
- [x] 31B/31.4：researched RapidCheck seed/shrink semantics distinct from CX own algorithm, actual v14 downstream property unit+instrument replay 20→5→5→20 pass/fail/fail/pass, exact counterexample6/callback trace and report event replay; selected fixture1/1 PASS (31B draft), non minimum/full installed plan.
- [x] 26A：official upstream accumulation vs optimizer-step and unscaled gradient boundary, native external named mean gradients mixed with internal Graph weighted contributions, unit+instrumentation step/shape/duplicate/nonfinite/cancel rollback and actual owning commit, SDK new+prior2/2 PASS (26A draft), non distributed/auth/public/GPU.
- [x] 31B/31.4：researched CTest bounded parallel vs CX in-process listener distinction, actual v14 ParallelRunner two worker synchronized body b,a and caller replay a,b, unit prior and instrumented worker/count/event/failure lifecycle actual42→41→42; selected fixture1/1 PASS (31B draft), non timing/worker stdout/CTest compatibility.
- [x] 16B/16.10：official Capnp Text UTF8/NUL wire vs app length, u8/u16/u32/wstring native typed Unicode BMP/supplementary, unit+independent wire byte-list/terminator and invalid UTF16 instrumentation Host/SDK Linux wchar32 PASS (16B draft), non Windows/third-party/RPC/public.
- [x] 19A：official LSP activeParameterSupport per-signature precedence, arity-bounded native reported overload parameter and absent for empty, unit+independent actual instrument trace 0/[0,0,absent]/[0,1,absent]/[0,2,absent], Host PASS (19A draft), dispatcher source-ready only.
- [x] 09A/09B：researched CMake directory include precedence scoped default ON prepend, explicit BEFORE/AFTER override, preserve source pieces normal/system groups and foreign dir isolation; actual unit+production Piece instrumentation SDK2/2 PASS (09B draft), public header selection pending.
- [x] 26A：official DDP reduction/replica distinction, local named pending gradient merge F64/true count/weight and matching owner state, real Graph partitions and actual unit+instrumentation fault/self/cancel/stale/overflow rollback and commit; SDK new+prior2/2 PASS (26A draft), non distributed/network/GPU/public.
- [x] 31B/28B：Cargo official development-dependency distinction, actual v14 installed relocated CPS archive dev-only scope, prod lock refusal before child, explicit dev role edge and actual registered pass/skip plus event instrumentation; selected fixture1/1 PASS (31B draft), unrelated local workspace dev fix not claimed.
- [x] 16B/16.10：official Capnp packing spec explicit typed packed codec using native pack/unpack and same options, preserved model/wire failures; actual Host/SDK unit+wire instrumentation packed31 expanded80 exact frame, sample and validation PASS (16B draft), non transport performance/third-party/RPC/public.
- [x] 26A：researched checkpoint parameter-only vs full optimizer state distinction, native inspect owning named snapshots and checkpoint dispatch three actual accumulated optimizer GGUF, unit+instrumented idle/pending/counter/owner isolation/fault/commit and reload exact parity SDK new+prior2/2 PASS (26A draft), non PyTorch format/GPU/public.
- [x] 31B/31.6：official GitLab JUnit parsed subset/artifact independent exit contract, real v14 source suite JSON and same executable JUnit XML failure artifact, actual unit+instrumented unique3 cases pass/fail/skip counts/source/escaped logs/stderr and parent-child events; selected fixture1/1 PASS (31B draft), non remote CI upload.
- [x] 16B/16.10：official Capnp composite lists/structs same-file typed named Child + List(Child) owning binding, root alias scope and missing/duplicate/cross-file reject; unit+actual Reader wire160 bytes/layout2/list2 instrument, Host/SDK PASS (16B draft), non public/RPC.
- [x] 19A：official LSP commitCharactersSupport explicit one UTF16-unit chars with bool true only, empty and dedup and invalid omitted, resolve stable; actual normalized unit+independent instrumentation Host PASS (19A draft), non producer/standalone public.
- [x] 31B/01A：official CMake module ordering/BMI reference, actual v14 C++29 named module static dependency implementation-only then exported constexpr interface changes produce42→41→42, actual unit+instrumented report event/source/lifecycle trace selected fixture1/1 PASS (31B draft), non performance/installed BMI/full test module.
- [x] 26A：official Linux rename/PyTorch save-load contract optional named training file CoreFS atomic replacement, actual unit+instrument file sizes/errors preserve old and bounded decode/state unchanged and restore commit parity, SDK+CoreFS native2/2 PASS (26A draft), non power-loss durability/Windows/GPU/public.
- [x] 09A/09B：official CMake raw config flags position/GCC command macro order, retain repeated last-name definitions across raw common/config/perFile, declarative unaffected; actual native unit and Graph.data production origin/ordered arrays instrumentation SDK2/2 PASS (09B draft), no new -U/SHELL policy/public consumer.
- [x] 26A：official effective-batch accumulation/clip boundary, native named Graph step private stage prior F64 and mixed scalar/seeded microbatches then one commit, unit+instrument real late fault/cancel/clip rollback prior state, retry and following update actual SDK2/2 PASS (26A draft), non AMP/public/GPU.
- [ ] 31B/26B：actual fresh v14 C++29 CPU Tensor downstream registry fixture builds 15 TUs/link, host libm lacks GLIBC_2.43 and child launch fails (runner-error/null report); source/test/draft ready, investigate supported native runtime launch, no public PASS.
- [x] 16B/16.10：official Capnp enum ordinal same-file typed named binding, owning scalar/list labels, nullable scalar explicit presence required, actual unit+Reader wire56 scalar1/list2 and errors Host/SDK PASS (16B draft), non C++ auto enum/RPC/public.
- [x] 19A：official LSP insertTextMode exact integer supported modes1/2, no inferred default or rewritten indentation, actual normalized unit+independent instrumentation five states exact edit bytes Host PASS (19A draft), non client execution/standalone.
- [x] 09A/09B：official CMake source INCLUDE_DIRECTORIES precedence distinct from source raw COMPILE_FLAGS, native per-file normal target includes correctly reorganized only explicit property active, other units/system/flags unchanged; actual native unit and Graph provenance instrumentation SDK2/2 PASS (09B draft), non public lookup/Xcode.
- [x] 31B/CoreFS：official Linux rename atomic individual replacement vs sequential multi-file not durability, actual v14 locally owned two-phase file staging approve42/decline41 preserves42/repair43 and actual bytes/counters/cleanup/events/lifecycle, unit+instrumented selected1/1 PASS (31B draft), non remote/power-loss/whole-plan.
- [x] 26A：official supervised-token weighting not microbatch averaging, real graph-owned masks/labels/ignored tokens heterogeneous shapes, staged named sequence training step unit+instrumentation actual counts1+3, weighted gradient and commit, zero/fault/cancel rollback; SDK new+prior2/2 PASS (26A draft), non HF parity/public/GPU.
- [x] 16B/16.10：official Capnp default-values nullable named struct/Text absence vs engaged zero/empty; explicit nullable wire default reject, normal defaults unchanged, actual unit+Reader wire112 bytes null2 present2 and errors Host/SDK PASS (16B draft), non RPC/public.
- [x] 26A：official token-count NLL/perplexity contract, readonly heterogeneous Graph eval actual own mask counts and weighted mean/finite-overflow optional exp; unit+instrumentation zero/nonfinite/cancel leaves prior training state, real commit loss decreases SDK2/2 PASS (26A draft), non HF parity/public/GPU.
- [x] 19A：official LSP preselectSupport explicit boolean hint projection only true client bool, false retained and numeric/missing omitted, ranking/order/identity/edit unchanged and eager; actual normalized unit+independent instrumentation five states Host PASS (19A draft), no inferred UI winner or public.
- [x] 09A/09B：official CMake file MAKE_DIRECTORY/if IS_DIRECTORY configure-time virtual directory state and collision refusal, profile reset/union and actual receipt/materialization; separate unit+actual instrument virtual source and physical candidate dirs SDK2/2 PASS (09B draft), CMake-file/export callsite compile-only, public pending.
- [x] 31.6：official CTest ENVIRONMENT/Cargo env references, scoped local test-runner environment schema/parser and actual POSIX child unit+instrument overlay literal/inherited/empty/parent unchanged, names-only settings and invalid/missing/unsupported mode rejection; actual v14 SDK direct three-TU fixture1/1 PASS (31B draft), public runner integration pending fresh v16.
- [x] 26A：official epoch/effective update and token-count denominator, actual named heterogeneous sequence epoch receipts and recoverable next uncommitted index, partial fault/short tail and checkpoint resume parity; unit+instrumentation SDK new+prior2/2 PASS (26A draft), non dataset cursor/public/GPU.
- [x] 16B/16.10：official Capnp primitive wire count types, typed chrono duration integral/floating scalar/list and application period contract, nullable scalar requires explicit presence; unit+Reader actual wire64 signed-123 float1.5/list2 and validation errors Host/SDK PASS (16B draft), non RPC/public/third-party.
- [x] 19A：official LSP completion documentation formats, explicit supported plaintext object else lossless string, Markdown explicit only, malformed omitted, eager/lazy identical and edits retained; actual normalized unit+instrumentation five capability states Host PASS (19A draft), non public/CXC producer.

- [x] 16B/16.10：typed calendar date Text（year_month_day/sys_days、列表和 nullable date），真实 native Reader date text/list/null instrumentation，双向 model date_range 拒绝；Host C++23/SDK C++29 unit+instrumentation 实际通过，16B 草稿完成；不声明 timezone/RPC/独立互操作。

- [x] 26A: official Trainer resume and data skipping references, caller-attested sequence identity/length and next uncommitted position persisted in native GGUF training checkpoint; actual SDK unit+instrumentation 2/2 verifies partial window, restore and exact continuation state; draft complete. No RNG/shuffle/GPU/public claim.
- [x] 31.6: official Rust target cfg reference, validated platform selector os/arch/abi, OR within field and AND across resolved target, actual POSIX child unit+instrumentation 1/1 with one launch and one exclusion plus six invalid configs; public fresh integration pending. Draft complete.

- [x] 09A/09B: researched CMake automatic current binary and source include directories and final directory-scoped variable, actual unit and Graph/materializer probe 2/2 with four real directory creation events; native frontend compile-only, public acceptance pending. Draft cites official CMake v3.22 and v3.31 generator source.

- [x] 26A: researched same-file atomic sequence resume with real CoreFS replacement, bound image load and owning state/cursor, actual SDK unit+instrumentation 2/2 for interruption, recovery, old checkpoint preservation and optimizer step mismatch rejection; draft complete. No crash durability, Windows, public or GPU claim.

- [x] 19A: LSP explicit insertTextFormat PlainText precedence over inferred snippets, negotiated explicit snippet fallback and malformed format rejection; actual normalized Host unit+independent instrumentation eight combinations PASS, draft official LSP3.17; public standalone pending.
- [x] 31.6: CTest WORKING_DIRECTORY researched, per-invocation local relative existing ordinary directory, actual POSIX child unit+instrumentation 1/1 three reads and unchanged parent; 13 invalid configs/path/mode rejected; no sandbox claim, public runner pending, draft complete.

- [x] 16B/16.10: typed complex float/double native List(Float32/Float64) ordered real/imag pair, optional and finite/arity validation; actual Host/SDK unit+Reader instrumentation wire136 two components per type, null and failures PASS; official Capnp encoding draft; non public/RPC/third-party.

- [x] 09A/09B static file(CONFIGURE) OUTPUT/CONTENT, literal substitution/cmakedefine/newline, virtual outputs and unsupported negatives; actual unit+Graph/candidate receipt and two profile materialization instrumentation SDK2/2 PASS, docs official CMake command and v3.31 upstream, public consumer pending.

- [x] 16B/16.10+16.12: explicit packed/unpacked owning TypedModelSequence, incremental fragmented multi-frame and finish/drain, model error consumes exactly frame then later succeeds; actual Host/SDK unit+trace four frames/2 errors/2 finishing PASS; official Capnp stream draft; no public/RPC.
- [x] 31.4/31.6: explicit registry name regex ECMAScript, preserves literal search and combines tag/id, bounds/invalid errors; actual native direct unit and four real subprocess instrumentation cases PASS with reports/list/errors, official CTest/Cargo draft; public manifest pending.

- [x] 19A/19.2: exact implementation/typeDefinition source/target integer versions and nonnegative generation, reject equal floating aliases and stale versions; actual Host unit+ten method-handler instrumentation traces, official LSP3.17 draft; no public transport/producer or whole original row completion.

- [x] 16B/16.12: owning MessageSequence terminal EOF and count-budget terminal release, stable result and earlier owning frames, logical retained bytes only; actual Host/SDK lifecycle + wire instrumentation six decoded/four terminal+repeat/zero retained PASS, official stream draft. No public/RPC.

- [x] 31.5/31.6: validated native registered invocation counts planned/completed/notRun/pass/fail/skip and invalid/truncated null, aggregate distinguishes protocol-valid/error runner while preserving logical counters, actual direct native11TU unit and four real subprocess traces9 planned/7 completed/2 not run PASS; official CTest/GitLab draft; fresh public/MSVC pending.

- [x] 16B/16.12: native StreamReader stable terminal EOF/error, no repeat reads of caller-owned stream, release decoder, fresh reader reuse and independent earlier frame; actual Host/SDK unit/lifecycle trace 4 terminal and repeat outcomes, zero logical buffered bytes PASS, official Capnp stream draft; no network/RPC/public.

- [x] 19A/19.2: explicit normalized target selectionRange contained in exact current extent, method-specific negotiated LocationLink if all valid/unambiguous else homogeneous Location[]; actual Host unit+independent 24 method/capability/evidence observations PASS, official LSP3.17 draft; no public producer or whole-row claim.

- [x] 09A/09B: static string(CONFIGURE) bounded ordinary scoped intermediate substitution with @ONLY/ESCAPE_QUOTES and no newline/file effects, actual SDK2/2 unit+two-profile Graph/candidate instrumentation, official CMake v3.31 draft; dispatch compile-only, public consumer pending.

- [x] 31.5: repeated JUnit identity bug fixed for both XML forms, canonical stable ID and zero-based actual repetition avoid duplicate name collapse, no-repeat unchanged; native unit1/1 and actual JSON/JUnit/JUnit-suites three child trace XML names/count/status/output/source events verified; official GitLab draft, no remote CI claim.

- [x] 31.5: both JUnit formats escaped file metadata only known actual registration origin, unknown stays absent even if body assertion known; native unit1/1 and three real child report traces JSON/JUnit/grouped XML verify definition/failure source/captures; official GitLab docs draft, no remote CI.

- [x] 16B/16.12: BoundStreamReader complete wire frames vs accepted/rejected models measured separately, packed/unpacked recovery and invalid writer leaves output unchanged, transport error not counted, earlier model owns; actual Host/SDK unit+trace 6/4/2 and two transport/writer errors PASS, official Capnp stream draft; no public/RPC.

- [x] 31.5 serial Runner actual per-case and total elapsed_ns preserved human new run elapsed, JSON and both JUnit formats exactly same genuine RunResult nanoseconds; native unit1/1 and actual child instrumentation PASS, official timing semantics draft, no timing baseline, parent original parallel aggregation remains unchecked.

- [x] 09A/09B: scoped ordinary static list(TRANSFORM) STRIP/TOLOWER/TOUPPER, APPEND/PREPEND and OUTPUT_VARIABLE preserve original and empty elements; actual SDK2/2 unit+two-profile owned source Graph/candidate trace PASS, official CMake v3.31 docs/source draft; dispatch compile-only, public pending, no selectors/complex escaping.

- [x] 19A/19.1: bounded workspace diagnostic helper determinate begin0 and cancellation checkpoints after begin/partial; actual Host unit+independent progress/provider/cache instrumentation PASS, failure -32800 rollback and success batches2/2/1, official LSP3.17 draft; concurrent stdio cancellation not established.

- [x] 16B/16.10+16.11: same nested descriptor drives actual CPP binding generator and dynamic wire; real separately compiled generated header consumer roundtrips child/list/default/ordinal metadata; Host/SDK generator+consumer actual PASS, official Capnp evolution/encoding draft, CMake target source-ready only, no public/RPC.

- [x] 19A/19.2: normalized explicit nested provider children DocumentSymbol bounded projection, structural/parentId agreements and invalid ancestry omission, mixed flat/nested order, actual Host unit+18 handler traces and existing hierarchy regression PASS, official LSP3.17 draft; no new producer/public/full row.

- [x] 16B/16.10: wire-only query_wire with stable PathError/failing element and actual WireQueryStats, ordinary generated composite wire query selected visited values and typed budget/missing/default semantics; Host/SDK unit+trace 216 bytes/4 visits/3 limited/5 errors PASS, official Capnp struct encoding draft, preserve decode_path; no public/RPC or full combined declaration row.

- [x] 09A/09B: static list(SORT) ordinary explicit STRING/FILE_BASENAME CASE ORDER, preserves empty list positions after actual failing regression repair, undefined no-op and unsupported NATURAL rejected; real SDK2/2 unit+opposite-profile Graph/receipt instrumentation, official CMake v3.31 draft; dispatch compile-only, public pending.

- [x] 19A/19.2: exact import quickfix normalized provider observation document/version/source/context and selected profile binding, invalid/stale/float/mismatch omitted, legacy retained; actual Host unit+8 handler context/edit traces and prior import regression PASS, official CodeAction/WorkspaceEdit draft; no actual application/public/producer or full row.

- [x] 09A/09B: ordinary list(TRANSFORM) AT/FOR selector negative index, inclusive positive-step range, repeated AT ordered, OUTPUT_VARIABLE and untouched positions; actual SDK3/3 with existing all-element regression and two-profile Graph/candidate instrumentation, official CMake source docs; REGEX unsupported, public pending.

- [x] 26A CPU native/Graph conv2d backward, transpose/reshape/mean: zero-initialized dx/dw and widened channel bias reduction, finite residual/overflow and no-bias, actual native SDK2/2 unit+seeded gradient observations, official PyTorch draft. Original combined row remains unchecked awaiting new public tensor_graph_spatial_cli.py fixture.

- [x] 04A: third actual CX v15 selfbuild after native transitive attention-mask provider closure, exit0, final 1 compiled/937 cached, actual executable --version, 11/11 focused public suites PASS; not full roadmap.
- [x] 26B: fresh actual CX v15 CPU Tensor JSON multihead_rope public tests/tensor_graph_multihead_rope_public_cli.py actual 2/2 PASS, corresponding source/test/draft; CPU only.
- [x] 26B: fresh actual CX v15 CPU Tensor JSON attention_head_layout public tests/tensor_graph_attention_head_layout_public_cli.py actual 2/2 PASS, corresponding source/test/draft; CPU only.
- [x] 26B: fresh actual CX v15 CPU Tensor JSON transformer_block public tests/tensor_graph_transformer_block_public_cli.py actual 2/2 PASS, corresponding source/test/draft; CPU only.
- [x] 26B: fresh actual CX v15 CPU Tensor JSON gated_transformer_block public tests/tensor_graph_gated_transformer_block_public_cli.py actual 2/2 PASS, corresponding source/test/draft; CPU only.
- [x] 26B: fresh actual CX v15 CPU Tensor JSON rotary_transformer public tests/tensor_graph_rotary_transformer_public_cli.py actual 2/2 PASS, corresponding source/test/draft; CPU only.
- [x] 26B: fresh actual CX v15 CPU Tensor JSON batched_transformer public tests/tensor_graph_batched_transformer_public_cli.py actual 2/2 PASS, corresponding source/test/draft; CPU only.
- [x] 26B: fresh actual CX v15 CPU Tensor JSON training_batch public tests/tensor_graph_training_batch_public_cli.py actual 2/2 PASS, corresponding source/test/draft; CPU only.
- [x] 16B/16.9: fresh actual CX v15 public Capnp evolution fixture PASS, associated unit and draft; no general wire guarantee.

- [x] 19A/19.2: typed prepareRename/rename reject explicit reported identity with closed/stale/out-of-range/unmapped occurrence rather than incomplete edits, best-effort local highlights unchanged; actual Host unit+independent seven-case handler trace PASS and official LSP Rename draft, no absent reference completeness/producer/public claims.

- [x] 09A/09B ordinary list(TRANSFORM) REGEX selector case-sensitive matching once per matching entry, preserved positions/OUTPUT_VARIABLE, invalid patterns rejected/no CMAKE_MATCH writes; actual SDK4/4 affected+new unit/real two-profile Graph/receipt probe PASS, official CMake docs/source draft; public pending.

- [x] 19A/19.2: normalized provider DocumentLink and deferred resolve exact current source text/version/snapshot binding, integer-only representable values, eager/deferred invalid/stale reject and ordinary lexical independent fallback preserved; actual Host unit+independent trace and prior range regression PASS, official LSP draft; no target/producer/public claim.

- [x] 26A/26.8 scoped F32 CPU owned LSTM/GRU cell, adaptive average/max pooling and Pixel shuffle/unshuffle native operations and Graph; actual matching SDK8/8 with combined output-byte budget and true ownership/in-place source independence probes, official upstream draft. Ordinary header/module/package source registrations exist; original full combined row remains pending fresh module/package consumption.

- [x] 09A/09B static string(GENEX_STRIP) and list transform GENEX_STRIP strip complete nested expressions, preserve incomplete literal, inner empty semicolon fields and selected positions, actual SDK2/2 unit+two-profile real Graph/receipt instrumentation PASS, official CMake docs/v3.31 source draft; no deferred evaluation, public pending.

- [x] 19A/19.2: workspaceSymbol lazy explicit provider identity/source current text/int version/snapshot binding, invalid binding retains generic eager search without identity; stale resolve rejects, actual Host projection/resolver unit+5-state independent trace and prior regression PASS, official LSP draft; generic transport/public/producer pending.

- [x] 26A/26.8 scoped NCHW max/average pool, conv_transpose2d, group/batch norm, sort/sampling with explicit result bounds: actual SDK8/8 native/Graph tests, combined F32/I64 sort/top-k budget and owner independence probes, official PyTorch refs draft; original full public native package consumer row pending fresh install.

- [x] 19A/19.2: native inlayHint deferred tooltip exact sourceText/integer version/provider generation, stale reject and unbound legacy plain label retained, contradictory text omitted; actual Host three programs unit and independent seven-state trace PASS, official LSP3.17 draft; no public/producer claim.

- [x] 09A/09B ordinary list(TRANSFORM REPLACE) bounded CMake regex, nonempty repeated matches and actual capture0–9 with distinct missing captures, selected positions/OUTPUT_VARIABLE; typed malformed escapes/empty match errors, no CMAKE_MATCH mutation. Actual SDK3/3 existing/new unit + real Graph/receipt source instrumentation PASS; official CMake v3.31 docs/source draft; public pending.

- [x] 16B/16.12 native owning MessageSequence packed/unpacked partial final and count-limit, actual Host/SDK unit/Reader whole vs incomplete frames stats and owning frames after destruction, terminal bytes0 PASS official Capnp streaming draft. Public wire module export and package source exist; original combined row pending fresh module consumer.


### v17 CXLSP 实际公开单客户端验收（19A/19.1–19.3 scoped）

- [x] 19A/19.2：fresh v17 CXLSP + actual native CXC `cxlsp_native_signature_ordinal_cli.py`，真实 selected-call ordinal，duplicate/gap/mixed/float 排除、legacy/rebound 正负例；actual RPC PASS，不代表完整 overload。
- [x] 19A/19.2：fresh v17 `cxlsp_cxc_point_inlay_cli.py`，真实 auto int→double、UTF16 point/deferred tooltip/stale/edit rebound；actual CXC+RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_cxc_semantic_partial_cli.py`，真实五个 native identifier、full/range、lexical保留及明确冲突控制；actual CXC+RPC PASS，不代表完整着色。
- [x] 19A/19.2：fresh v17 `cxlsp_cxc_report_local_highlight_cli.py`，真实 report-local Text 范围、第二文档排除、stable control、无 local rename；actual CXC+RPC PASS，不代表全局引用。
- [x] 19A/19.2：fresh v17 `cxlsp_cxc_report_local_declaration_cli.py`，真实 declaration-only 当前绑定、absence/foreign/ambiguity、编辑失效与-rebind；actual CXC+RPC PASS，非 definition/global identity。
- [x] 19A/19.2：fresh v17 `cxlsp_cxc_local_completion_detail_cli.py`，真实 int→double detail-only enrichment，lexical label/edit/data 保留、point/conflict/stale/rebind；actual CXC+RPC PASS。
- [x] 19A/19.2–19.3：fresh v17 `cxlsp_cxc_aggregate_inlays_cli.py`，真实多CXC compile-material、duplicate/conflict omission、independent points/defer/stale/rebind；actual CXC+RPC PASS。
- [x] 19A/19.2–19.3：fresh v17 `cxlsp_cxc_aggregate_semantics_cli.py`，真实多CXC partial color、conflict lexical fallback、independent、full/range/reorder/stale/rebind；actual CXC+RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_signature_label_offsets_cli.py`，真实 direct call 与 legacy/UTF16 label/active parameter/combined capability；actual CXC+RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_navigation_exact_binding_cli.py`，controlled normalized implementation/typeDefinition 整数/source/target/LocationLink capability 和 stale/ambiguity；actual RPC PASS，非新 CXC producer。
- [x] 19A/19.1：fresh v17 `cxlsp_workspace_diagnostic_progress_cli.py`，controlled determinate begin/partial 32+1/end、unchanged cache、pre-request cancel/retry/closed clear；actual RPC PASS，非 concurrent cancel。
- [x] 19A/19.2：fresh v17 `cxlsp_document_symbol_nested_report_cli.py`，controlled nested DocumentSymbol、invalid hierarchy/fallback/edit invalidation；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_import_observation_binding_cli.py`，controlled import action exact context/source/plain+versioned edit 与 fixture 本地真实应用、stale/no duplicate；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_rename_incomplete_occurrence_cli.py`，controlled selected identity 显式 incomplete/closed/stale/unmapped reject、independent valid、source-map control；actual RPC PASS，未实际 rename。
- [x] 19A/19.2：fresh v17 `cxlsp_document_link_source_binding_cli.py`，controlled source/version/snapshot binding/eager/resolve、contradictory/stale/lexical fallback；actual RPC PASS，未打开目标。
- [x] 19A/19.2：fresh v17 `cxlsp_workspace_symbol_source_binding_cli.py`，controlled exact deferred/eager workspace symbol、overload/stale/rebind；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_inlay_source_binding_cli.py`，controlled auto/parameter tooltip exact UTF16 source、missing/stale/closed/legacy；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_code_lens_exact_identity_cli.py`，controlled same-location distinct identity、duplicate/conflict/stale/independent resolution；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_type_hierarchy_related_ambiguity_cli.py`，controlled current related identity、duplicate/ambiguous/conflict、super/subtype 与 stale/recovery；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_call_hierarchy_conflicting_items_cli.py`，controlled caller/callee and exact source ranges、duplicate/conflicting metadata/independent stale；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_semantic_provider_ingestion_cli.py`，controlled current full/range/delta、explicit empty/absent lexical、stale/rebind；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_stable_declaration_ingestion_cli.py`，controlled declaration vs definition、target version/source/UTF16，duplicate/stale/closed/legacy；actual RPC PASS，非新 CXC producer。

22/22 original frozen test scripts actual exit0；此前各 scoped source/unit/test instrumentation 已登记，精确 LSP primary spec 与 public evidence见 `docs/drafts/19A.md`。两批实际 native reports、RPC traces、stdout/stderr archive 保留。未勾整个 19.1–19.5，未验收 dual-client/CXTSP、完整 SDK Cpp2 producer、后续 isolated source。


- [x] 19A/19.2：fresh v17 `cxlsp_completion_capabilities_cli.py`，controlled item identity/精确 edits、insert-replace/labelDetails/deprecated/commitCharacters/insertTextMode/preselect/documentation/snippet/plain/resolve 协商；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_typed_hover_format_cli.py`，controlled typed hover Markdown/plain format 与 exact source range；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_workspace_symbol_binding_cli.py`，controlled per-name workspace symbol deferred range/resolution、unbound/eager independent；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_semantic_parity_cli.py`，local UTF16 semantic full/range equal、unchanged delta empty；actual RPC PASS。
- [x] 19A/19.2：fresh v17 `cxlsp_on_type_formatting_cli.py`，local semicolon/brace active-line UTF16 edits 与 mismatched trigger empty；actual RPC PASS。

另5/5原始 CXLSP-only positional fixture 实际 exit0，v17 单客户端三批合计27/27。未勾整19.2，非额外真实 CXC producer 或 CXTSP。

- [x] 19A/19.3–19.5 scoped fresh actual v17 CXLSP+CXTSP `editor_call_context_occurrences_cli.py`：真实 CXC selected call return/parameter report-local identity、explicit role context、exact range/half-open source filter、foreign/invalid/stale；actual two-client RPC PASS，非新完整 overload/constraint proof。
- [x] 19A/19.3–19.5 scoped fresh actual v17 CXLSP+CXTSP `cxlsp_cxc_aggregate_snapshots_cli.py`：真实两个 native macro contexts 的 declared/computed/expected 角色 exact ambiguity、独立类型、duplicate/reorder/stale/edit rebind；另明确标注 normalized mapped control，actual two-client RPC PASS，非真实 Cpp2 producer。
- [x] 19A/19.3 scoped fresh actual v17 CXLSP+CXTSP `cxlsp_cxc_primary_material_binding_cli.py`：真实 native old/current source 与独立 header、primary conflict 两序/duplicate、stale/rebind/independent selection；first test oracle include filename substring 失败已狭窄修正为 unique anchored declaration token，保留 exact source span/type assertions；同版两客户端真实 rerun PASS。
- [ ] 19A/19.3 complete SDK actual Cpp2 `cxlsp_cxc_aggregate_cpp2_maps_cli.py` 与 `cxlsp_cxc_mapped_type_conflict_cli.py`：frozen v17 CX check 实际成功、cppfront 生成物和 map 存在，但 genuine CXC semantic under mandatory Strict exit2 `the strict C++ subset needs the CXC hosted C++ frontend`，compile material unsupported，两 fixture exit1 before RPC；保留 exact first failure，需对应 native/hosted Strict producer 联合解决，未降级或替代 semantic。

- [x] 26A：真实 CPU CXC classify --device cpu 正常工具 169 对象构建、实际 48 字节分类及 SDK owning F32 2×2 matmul/共享 48+48 预算、cx-model typed 报告、释放/重用、正负 2/2 运行通过；草稿完成，CPS 独立安装待验收。

- [x] 31A：Runner setup 期间触发 cooperative stop 不进入 body，teardown 保证一次，保留显式 skip/失败及 teardown 失败优先级、取消 exit2；真实公共模块 1/1、独立五条运行记录通过，文档草稿完成，不代表抢占或并行验收。

- [x] 31A：Runner fixture construction 阶段 cooperative stop 不进入 setup/body/teardown，已构造 fixture 确实销毁，保留工厂异常/显式 skip/失败，真实公共模块 1/1 和五条实际报告插桩通过；草稿完成，不代表并行或安装验收。

- [x] 31A：普通、组合及参数化 fixture 工厂已记录失败/skip 时不进入 setup，正确销毁失败对象及逆序清理已成功资源；真实公共 SDK 模块 1/1、六项真实报告与正常流程对照通过，文档草稿完成。不代表并行/安装验收。

- [x] 31B：TAP registration diagnostics 原生稳定 id/suite/name、当前及真实前一声明位置，有限 YAML/UTF-8 字段，保留 point/count/exit；实际 SDK 模块1/1、独立三个 PyYAML 解析点及 JSON/JSONL 对照通过，草稿完成。

- [x] 31B：JUnit legacy/grouped 的 registration synthetic 身份与真实当前/前一声明定位，有限 XML/UTF-8 转义，真实 SDK1/1 与独立四项 ElementTree/JSON 对照通过，原 errors/failures/exit 保持；文档草稿完成。

- [x] 31B：人类可读 registration 错误稳定身份、真实当前及前一声明位置、有界单行 Unicode 转义，保留普通执行计数/退出码；原生模块1/1、独立文本解析三个错误点与 JSON 对照通过，文档草稿完成。

- [x] 16.15 范围：实际 v17 旧布局产生普通/packed 1153 字节两份消息，当前 SDK 解码及 GPUI 拥有型状态实际通过（两条旧产物、graph/state 缺失语义、两条通知、释放后拥有两行），文档草稿完成；不代表当前 CLI graph/state 联合。

- [x] 18B：Linux 本地可写文件映射真实原生 header/module 2/2，非对齐区域 65535 长4、move 释放、flush 和关闭后的独立四字节读回及相邻数据不变，公开借用约束、文档草稿完成；Windows 原始跨平台条目仍开放。

- [x] 09B: fresh linked v18 actual public current-directory migration fixtures if_custom_target, directory_tests, variable_property, buildsystem_targets, subdirectories, imported_targets 6/6 PASS; exact Graph/receipt, native source and output, two actual directory TESTS cases; no registry fetch.
- [x] 09B: fresh linked v18 actual single-test if_test/get_test_property/general_test_property public receipts 3/3 initially failed exact key assertion; corrected exact existing alias-only single receipt while retaining alias/label native runner, origins and labels; actual same v18 rerun 3/3 PASS (native observations10/20; preserve initial failures). Final 10/10 scoped public migration acceptance, including original directory trace and earlier six unchanged fixtures; no external generator execution, postfreeze generic DIRECTORY list remains pending.

- [x] 31B：JUnit/JUnit-suites 默认捕获 C++ std::cout/cerr/clog，机器 XML 单独输出且 human 默认与显式行为保持；真实 SDK 1/1、四个 XML 子进程及两个人类模式对照全部通过，草稿完成。非 OS fd/并行或远端 CI 证明。

- [x] 31B：聚合 JSONL 显式 type:shard 记录，真实 SDK 1/1 + 独立四个真实 runner shard JSON/JSONL 对照（重复标签、范围、种子、取消与注册失败、事件和退出码2），普通 JSONL 保持，草稿完成；非远程执行。

- [x] 19A：真实新链接 v18 CXLSP 单客户端2/2；声明 hover qualifier 冲突、aggregate direct signature 真实 RPC（修复 fixture 唯一调用位置，原冲突/空值/重复/陈旧/rebind 与独立断言不变），原失败和修正证据保留，19A 草稿；后冻结 shape/lookup/reverse conversion 及双客户端另测。

- [x] 31B：真实 cx.test.parallel 双 worker fixture factory/setup 边界 cooperative stop，25 TU/4真实 archive/1实际 test 通过；独立同步插桩 CD/CSTD、零 body/后续 admission、teardown failure 保留、exit2、调用线程计划顺序 replay，31B 草稿；非远程执行。

- [x] 19A：真实冻结 v18 CXLSP+CXTSP 联合 native source attributes 六种实际源属性（decl context/array/function/member/vector/fundamental）通过。
- [x] 19A：真实冻结 v18 CXLSP+CXTSP expected context occurrence 公开 RPC 与实际 native report 通过。
- [x] 19A：真实冻结 v18 CXLSP+CXTSP aggregate native graph 公开 RPC 与实际 native report 通过。
- [x] 19A：真实冻结 v18 CXLSP+CXTSP aggregate native decomposition 公开 RPC 与实际 native report 通过。
- [x] 19A：真实冻结 v18 CXLSP+CXTSP native conversion evidence 公开 RPC 与实际 native report 通过。
- [x] 19A：真实冻结 v18 CXLSP+CXTSP native exception context 公开 RPC 与实际 native report 通过。
- [x] 19A：真实冻结 v18 CXLSP+CXTSP nested semantic binding 公开 RPC 与实际 native report 通过。
- [x] 19A：跨报告 fully explicit primitive declared descriptor agreement 窄修复，直接 SDK 原生聚合单元与真实普通 CXC 报告插桩2/2（7状态×3文档×2 selectors=42），原冲突/缺字段/foreign/nonfundamental/陈旧拒绝，无 singular graph ID，19A 草稿。原双客户端公共 fixture 待 v19 真链接。
- [ ] 19A：observed material conflict 原 combined fixture真实失败；独立原 CXTSP exercise 同样失败，混合 stale/valid 后未变 primary declaredType 被误报 typeAmbiguous。原始 RPC、报告和19A草稿保留；新链接产品修复后重跑。以上8组实际7/8，并非全19A。

- [x] 31B：真实 v18 native core/test 21 TU/link1/1，listener start/failure/end exception 四实际 child fixture、exit2 vs ordinary exit1、已完成结果与 cleanup/stream restoration、无 later admission，独立 JSON trace，31B草稿；非 parallel/remote。
