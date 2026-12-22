# CX 与 CXC 开发路线图

**用 CX 开发自己的 C++ 项目。** 用户取一个对应平台的精简发行包，就能创建、构建、测试和运行自己的程序。重建 CX、CXC 及其内建前端所需的维护工具另行提供。

保留原 01–16 项的顺序、任务与勾选，在末尾追加第 17、18 项。第 17 项保留来自 [PR #1](https://github.com/trotsky1997/CX/pull/1) 的 Formal 提案，按用户要求延期；第 18 项纳入用户指定的 [PR #2](https://github.com/trotsky1997/CX/pull/2) Core 提案，独立推进，不以第 17 项实现为前置。第 17、18 项的 18 条任务全部未勾选；Core 的受检算术候选已有独立编译检查，完整集成及各行验收尚未完成。编号在更新中保持不变，方便讨论和脚本引用。每个勾选只覆盖该行写明的能力。测试通过反映具体平台、版本和输入，不能外推为完整标准支持、任意工程兼容或所有程序安全。

**执行方式**　编号用于跟踪，不表示阻塞关系。各路线并行推进，只遵守具体技术前置条件：发布资产需要相应构建验收，自举需要可用种子，安装器可先使用已验证的固定版本资产。Linux 未完成的设计边界不阻塞 Windows、CXC、自举、安装或其他功能。CX Formal 单独延期。

**功能开发的验证预算**　优先实现并集成功能。日常变更按真实依赖闭包增量编译，运行相关的少量正反例；已有对象、测试和固定 SDK 在适用范围内复用。每个小增量不重复全量 CX/CXC 构建、联合双代、大矩阵或全站生成。完整构建与联合自举是相应发行或自举任务的验收，不作为其他路线继续开发的门禁；复用对象的增量候选按实际构成记录。

**Cpp2 前端归属**　按用户最新要求，CX 派生的 cppfront 是 **CXC 源码与工具链的内建前端组件**，与 CXC 放在同一工程和基础 SDK 中，统一构建、校验、分发、安装及升级。用户安装 CX 即获得 Cpp2 能力，无需单独项目、扩展包、安装步骤或工具路径配置。内部仍采用 Cpp2 → 标准 C++ → CXC Strict 检查与原生编译，不新增直接编译 Cpp2 的后端。12.5–12.8 已完成源码、双平台编译器 SDK、完整 CX 包、离线安装生命周期和包含新前端的联合双代验收；公开 HTTPS 安装入口也已通过 05.4、07.6 验收，见[当前集成记录](docs/delivery-2026-12-22.md)。

**自举与最佳实践模范**　CX 和 CXC 项目代码本身必须成为**代表、引领并使用 CX 最佳实践的模范**。自举既包括 CX/CXC 构建自身的工具链闭环，也包括工程、代码、库、Strict、测试、文档和发布的实际采用：新能力在两个项目中获得真实使用反馈，推动 CX 的约定和实现改进，再形成用户可以复用的范例。以源码、日常开发路径及发行流程验收这层要求；两代二进制一致不代表它已经完成。既有偏离、迁移债务和引导边界明确登记，随各路线并行整改，见 04.7–04.12。CX Formal 的延期状态保持不变。

**统一全量上游索引**　对受支持的上游包管理器注册表做全量包元数据索引，规范化引入 **cx-index**，成为统一搜索、版本选择、依赖解析和离线查询的数据基础。按来源分别报告当前目录、可公开取得的历史版本、修订与平台覆盖，保留来源、原始语义和完整性证据；已索引、可构建源码、可消费二进制和仅元数据的能力分别声明。完整目录不可得时明确 partial 或 blocked，不将截断结果报告为全量。见 01.19–01.23；该路线独立推进，不阻塞当前 CXC、内建 Cpp2、自举或安装工作。

**当前工作**　完整宿主补丁 `0.1.0-preview.20261222.1` 已公开，包含首批 runtime Strict 与 Neon 的 safety 查询修复。两平台联合双代、完整包和真实旧版到新版的本地升级/回退已验收；新版真实公网下载、升级、回退、再升级、用户开发和卸载均通过：Linux 20 次调用／165 项检查，原生 Windows 27 次调用／50 项检查。见[公开验收摘要](https://github.com/trotsky1997/CX/releases/download/v0.1.0-preview.20261222.1/CX-public-acceptance.json)。原固定预览的归档与记录保持不变，见[版本记录](docs/preview-20261222-1.md)。当前只有 preview 渠道。

首批 Core 有界值、Result 和 cxrt 实际采用已合入源码，两平台各完成 119 单元、零缓存的完整源码重建及新产物回归。后续 `cxcore` 原生包和 `cx.core` 模块已完成 Windows 初验与独立 Linux 验收，见[实现范围与验收](docs/core/bounded-implementation.md)。包输入改变了比较定义与头文件组织，不能沿用旧 119 单元结果作为新源码重建证据；后续 Core 和新 SDK 继续开发，本批未进入上述补丁发行。首个 vcpkg 真实全当前目录采集器已合入。各未完成路线继续并行，CX Formal 保持延期。

当前并行增量　02 的原生 Windows 目录遍历、长路径离线恢复和清理，以及 GNU 链接依赖文件的原生扩展路径修复均已进入源码；03／12 的所选 `std::expected` 分支和全局模块类型合并修复已公开，CXC Portable 新增捕获长度与剩余长度 guard 的通用下标证明，完整文本头的成员 receiver 与双对象边界继续开发；09 正将 Ninja 生成器约束纳入产品 IR 和 verify/stage/apply 门禁；18 已实现 TextView、拥有型 Text、Buffer 及 Error::format_into，并以独立 `cxcore@0.2.0`／`0.3.0` 材料保留版本。0.3 的模块在两平台实际 Strict C++29 离线用户工程中编译运行通过；13 的 Core 符号离线参考已从随包头文件提供真实签名与出处。缓存／清理及 index-add 的 JSON 合同已用两平台实际响应修复。每条路线独立集成，不等待 01 收尾；这些源码增量尚未替换已有公开 SDK。

**如何跟踪**　代码仓库里的 `ROADMAP.md` 是任务清单。勾选后保留对应的实现、测试或证明入口。发布记录按工具链摘要区分。执行 `python3 tools/roadmap.py` 可生成面向 CI 的 JSON，`--open` 只列未完成项，`--item 6` 只查 Strict。这个脚本供维护者使用。

**分支复用**　已核对 CX 的 28 个分支 / 27 个工作树及 CXC 的 23 个分支 / 19 个工作树。已集成的等价补丁不再重复移植；未集成代码、未提交草稿和新包复验分开跟踪。见 [分支成果与复用](docs/branch-reuse.zh.md)。

## 01　Linux 版 CX、自动化和统一注册表

执行安排　planned · 已完成增量只做收尾，剩余设计缺口不阻塞其他路线。

- [x] **01.1** 在 Linux x86-64 用 `cx.toml` 从单文件、模块和包扩展到工作区，覆盖构建、运行、检查、测试、文档和缓存。
- [x] **01.2** 提供命令发现、机器可读的成功与失败记录、JSON Schema 及退出状态测试。记录版本和覆盖命令，避免调用方解析终端文案。
- [x] **01.3** 统一 CX 索引、vcpkg、BCR、xmake-repo、Conan Center 和 Conan 远端的包身份与来源。保留各家版本、修订、依赖和材料限制。
- [x] **01.4** 接入 Homebrew / Linuxbrew、conda-forge、WinGet、Chocolatey 和 Scoop。分别识别可构建源码、可消费二进制和仅能查询的元数据。拒绝无法可靠还原的安装步骤。
- [x] **01.5** 支持 `cx add ../libabc --ref main` 直接加入单库 Git 项目，支持独立 Git 注册表及 `cx registry link` 共享索引。分别锁定索引和库的提交。
- [x] **01.6** 支持按程序或示例选取构建、选择测试和重跑失败用例，提供 C++ 交互会话、项目求值和片段保存。
- [x] **01.7** 通过 `cx fetch --all-locked --check` 只读核对锁中的多目标、多配置依赖，使用 `--out` 和 `--from` 收集及恢复 `cx-offline/2` 源码包。覆盖缺包、损坏、重复内容和索引移动。用 `cx lock --prune-stale --dry-run` 预览过期声明。
- [ ] **01.8** 逐节核对完整设计中的程序与场景、跨编辑器语义、增量决策、协作评审和性能预算。把缺口落实为具体命令和端到端测试。
- [x] **01.9** 统一 `--json` 布尔值、全局位置、帮助、版本与失败路径，重复指定时最后一个值生效，保留 `--` 之后的子程序参数；在 Linux 新构建上运行参数回归和机器接口验收。
- [x] **01.10** 为统一的 `cx-package/1` 提供独立 Schema，并以全部内置上游的真实适配器响应核对协议；明确源码、二进制材料和仅元数据的不同支持范围。
- [x] **01.11** 检查源码中的显式构建输入和证据链接，生成带逐文件清单的源码归档；在独立检出和归档还原后拒绝缺件、损坏及混入旧文件的交付。
- [x] **01.12** 静态读取共享 CMake configure presets，处理受支持的继承、include 和 Debug/Release 选择；在空工具搜索路径下迁移、刷新和检查来源变化，对私有预设、环境依赖及不可解释步骤明确拒绝。
- [x] **01.13** 读取预先准备的安装清单，与迁移后实测产物及接口对照，核对安装布局与来源；比较入口只读，保留链接、ABI、重定位和安装流程等未覆盖项，参考测试在独立临时目录准备安装树。
- [x] **01.14** 分离同源文件的编译上下文；逐实例比较重载选择并明确标记证据碰撞；独立重放场景附件并拒绝试验期间过期样本；恢复冻结的 Wasm 评审参数，以宿主和 WASI 的同接口正反例核对未运行与失败的区别。
- [x] **01.15** 复用已审查的迁移路径身份与库查找补丁，在 Linux 按全局 `-static` 选择声明的归档，保留默认动态查找和单独静态运行库选项的区别。以真实 GNU 链接 map、候选构建运行及完整迁移/安装回归验收；Windows PE 专项保留到 02.3 复验。
- [x] **01.16** 将语义索引绑定到本次完成构建的输入观察，以 v2 协议拒绝旧索引和污染 facts；native 路径检查实际头文件与查找目录，并将目录身份纳入编译动作。Clang 只读复用本次 CXC 严格检查通过的 native static Cpp2 混合单元，核对原文件、生成物、映射、支持头文件、工具与上下文，失败保留旧索引。模块路径仅建立工作区观察，外部范围未完全核对；Cpp2 模块、PCH、生成器和 LSP replay 明确拒绝，pure 待验。
- [x] **01.17** 依据实际编译目录解释 Clang-Tidy 的相对文件路径，保留修复建议及诊断行列；以真实工具和独立修复结果对照，检查同名文件、工作区、默认 `.cx` 编译目录、预览、源文件变化和允许修改的文件范围。写入和验证前后核对源码，失败只回滚本次仍保持候选内容的写入。
- [x] **01.18** 复用已审查的内部 unified diff 组件，移除 AST 与 Tidy 改写预览对外部 `diff` 的依赖。整个多文件 patch 累计限制 16 MiB，追加前拒绝超限；控制字符标签和 binary summary 分别处理。Git 正反应用、GNU 对照、组件及 sanitizer、无 `diff` 的实际预览与应用均已验收；该预算不代表总进程内存上限。
- [ ] **01.19** 为 vcpkg、BCR、xmake-repo、Conan Center/远端、Homebrew/Linuxbrew、conda-forge、WinGet、Chocolatey、Scoop 和符合约定的 Git 注册表建立全目录采集器。枚举包、公开版本、修订、构建变体及平台，分别记录 current/history/target 的覆盖、计数、边界与失败；不以搜索结果、最新版本子集或分页截断替代全量。
- [ ] **01.20** 将采集记录规范化引入 cx-index，与 CX 原生发布共同提供统一检索与解析视图；扩展清单和 Schema 并兼容既有原生记录及锁。复用 `cx-package/1` 约定，保留上游坐标、版本规则、条件依赖、来源提交/快照及原始材料；跨上游别名与等价关系另行证实，不把同名包或不同 ABI 版本自动合并。
- [ ] **01.21** 实现固定快照的全量建立与增量更新流水线，按上游使用 Git 变更、批量 API、repodata/增量资料或批准的批量导出。提供断点恢复、重试、限流、变更/删除/撤回、校验、原子发布和可重放来源。受限 API 或无法枚举的远端明确报告缺口，不通过无界抓取伪造完整性。
- [ ] **01.22** 为 cx-index 的上游目录提供分片、压缩、版本化发布与客户端本地索引，支持按需获取和完整离线同步；统一搜索、详情、版本及依赖查询提供 JSON 和快照身份。元数据索引与源码/二进制载荷按需获取分离，控制客户端体积、下载量、索引时间与查询资源预算。
- [ ] **01.23** 对每个支持的上游实际导入并与源快照核对包数、版本、修订、条件及平台；验证增量与重建一致、撤回/删除、恢复、损坏拒绝、混合原生记录、旧锁兼容和离线查询。逐记录区分已索引、可构建、可消费或仅元数据，缺少可验证配方与材料时明确拒绝消费；保留覆盖报告及真实发布证据。

首个采集增量　[vcpkg 当前目录采集器](docs/vcpkg-catalog.md)已实现并在固定官方提交 `0cd8f102740ded67d1f23db399054666f3b95c90` 验收：2,947 个当前目录/baseline/记录一致，保留 3,185 份历史文档和 42,619 条引用，6,133 个 metadata blob 与独立 Git archive 逐字节核对。两平台各 11 组测试及采集四文件、producer 两文件的跨平台比较通过。历史歧义不静默选树；所有当前记录为 metadata-only，历史材料与依赖、平台求值和原生客户端未完成，因此 01.19–01.23 保持未勾选。

核对入口　[注册表约定](docs/registries.md) · [自动化协议](docs/automation.md) · [上游实测](tests/live_registries.py) · [整锁移交](tests/locked_sources.py) · [索引快照](tests/native_snapshot.py) · [Linux 全流程](tests/e2e.py) · [逐章对照](docs/design-coverage.zh.md) · [候选依赖试验](tests/dependency_trials.py) · [重载决议](docs/overload-decisions.zh.md) · [资源预算](docs/resource-budgets.zh.md) · [反馈时间](docs/feedback.zh.md) · [包协议 Schema](schema/package.schema.json) · [跨上游合同](tests/registry_contract.py) · [源码交付](docs/source-delivery.md) · [安装清单对照](tests/migration_install.py) · [实项目迁移对照](tests/migration_upstream.py) · [读取预算回归](tests/codec.py)

核对入口　[全量上游索引设计](docs/upstream-index.zh.md)。该设计尚待实现；现有单包查询、原始目录缓存与有限快照读取不等同于 cx-index 已完成统一全量导入。

01.14 复查入口　[编译上下文](tests/analysis_context.py) · [重载实例](tests/resolutions.py) · [独立场景交接](tests/scenario_handoff.py) · [宿主与 WASI 依赖](tests/dependency_wasi.py)。这些用例限定所选工程、目标与固定后端，不代表跨设备或任意程序的完整验证。

01.16 复查入口　[输入与位置约定](docs/semantic-inputs.zh.md) · [头文件变动](tests/analysis_headers.py) · [旧缓存自然升级](tests/analysis_headers_upgrade.py) · [原生输入边界](tests/analysis_native_inputs.py) · [Cpp2 生成物](tests/cpp2_index_replay.py) · [原始 Cpp2 输入](tests/cpp2_cached_inputs.py) · [编译前同名头文件](tests/cpp2_preexisting_shadow.py)。输入观察与只读缓存的时效范围分别报告，尚未提供任意并发写入下的原子快照保证。

01.17 复查入口　[真实 Tidy 与路径边界](tests/lint_paths.py) · [修复协议](docs/automation.md)。真实 LLVM 正例与合成协议负例分别标记，覆盖 Linux 选定工程；原生 Windows 仍待第 02 项复验。

## 02　原生 Windows 版 CX

执行安排　active · 复用现有 UCRT64 与 CXC 前缀，构建并运行当前原生 Windows 版本。

- [x] **02.1** 提供 x64、UCRT 和原生进程执行，支持 Windows 路径、依赖缓存、离线用户项目和 PowerShell 使用。
- [x] **02.2** 使用原生 Windows 可执行文件验证构建、JSON、迁移、Strict 和双代自举的已有用例。
- [ ] **02.3** 在最新发行包上回放 Linux 对应用例，逐条记录平台差异、跳过原因和 Windows 专用功能，修复影响实际项目的差异。
- [x] **02.4** 原生构建当前 CX 源码，修复 Windows HANDLE 路径封装的错误码重载；运行 132 次 JSON、统一注册表与目录、4 项用户核心用例和 8 项 Win32/COFF/sanitizer 用例。默认 Strict 和 unsafe 逃生舱实际编译运行；旧 CXC 的完整 Strict 缺口明确保留。
- [x] **02.5** 生成包含当前 GNU 前端能力及标准库补丁的完整 Windows CXC SDK，修复旧安装树摘要不一致。原生通过 922 项 safety、290 项 hosted、156 项 optional、39 项诊断事实及 CX 101 项 Strict；封存并在中文空格路径解包，以无开发工具 PATH 完成最激进 C++29、Strict 的离线编译运行和负例拒绝。该归档是 CXC SDK，CX 联合分发另行验收。

长路径源码增量　原生宽字符目录枚举和逻辑路径保留已进入源码，四个根的离线恢复、校验和再导出通过。GNU 链接依赖文件已改用原生扩展绝对路径，根路径 225 字符、工作目录 248 字符的冷构建、运行、缓存和变更重链接通过；源码缓存路径覆盖 324 字符，暂存路径覆盖 354 字符。该后续增量只重编 link.cpp 并重新链接，02.3 的完整范围继续未勾选。见 [Windows 验收](docs/windows.md#2026-12-22-长路径源码增量)。

核对入口　[Windows 指南](docs/windows.md) · [原生测试](tests/windows.py) · [包目录](tests/windows_catalog.py)

## 03　CXC、cppgm 与 C++29

执行安排　active · 从真实 CXC 源基线复用独立标准库及运行时能力补丁，进行实际正反编译。

组件约定　CXC 同时拥有标准 C++ 编译能力和内建 Cpp2 转译前端；cppfront 源码、支持头文件、版本及许可随 CXC 管理，纳入 12.5–12.8 的构建与发行验收。

- [x] **03.1** 保留 cppgm 的 GitHub fork 关系，以 CXC 作为默认驱动，区分 cppgm 原生后端和经修改的 GNU 托管前端。
- [x] **03.2** 提供 C++29 实验配置及反射、契约、模式匹配等特性的独立编译样例。保留 C++23 和 C++26 回归。
- [ ] **03.3** 按工作草案与实验提案分别跟踪语言、库、ABI 和负向用例。补齐缺失语义并区分后端支持，不能以接受 `-std=c++29` 代替符合性。
- [x] **03.4** 复用真实源码基线上的 `any_view` 约束与构造修复、`latch/barrier` 运行库实现，实际编译和运行正反例；将 ranges 纳入可检查库存，官方重建标准头和运行库，并封存、解包复验独立 SDK。该增量不代表全 C++29 或新 GNU 前端。

核对入口　[CXC](https://github.com/trotsky1997/CXC) · [上游 cppgm](https://github.com/vishvananda/cppgm) · [编译器样例](https://github.com/trotsky1997/CXC/tree/HEAD/sdk/tests)

## 04　用 CX 和 CXC 自举并发布

执行安排　active · 使用可用种子推进当前源码的 C++29 双代构建，不等待其他路线全部完成。

验收维度　工具链闭环与最佳实践模范分别给出证据。两个项目既是 CX 项目，也是其工程和代码实践的首批生产使用者；可复现构建、工程质量、接口示范及持续使用反馈分别验收。

- [x] **04.1** 将两个程序及其运行库声明为 CX 项目。CX 组织构建，CXC 使用 C++29 实验配置编译适用的 C++ 目标。
- [x] **04.2** 在已有 Linux 和 Windows 快照上执行两代构建，比较程序、锁和产物摘要。单独记录 GNU 引擎、引导种子和外部 C 代码的构建边界。
- [x] **04.3** 本轮编译器事实、诊断、内建 Cpp2 和缓存实现已进入双平台联合双代：每代 119 个 CX、565 个 CXC 单元、零缓存，包含 CXC 工程内建前端的全部对象、产物与 compiler SDK 树一致。最终完整包已发布，并通过真实公开 HTTPS 用户安装与开发。历史不含前端的双代结果另存；不声称整个 GNU 引擎重建，见[交付记录](docs/delivery-2026-12-22.md)。
- [ ] **04.4** 继续消除仍需外部构建系统的引导环节，明确每个后端和目标的可复现范围。
- [x] **04.5** 用当前 CX 源码和固定 CXC，以 C++29、反射、模块、契约 enforce、模式匹配配置执行两代无缓存构建；CX、worker、launcher、cxabi、cxrt 的对象和产物均一致，并用第二代创建、编译运行用户项目。
- [x] **04.6** 在独立冻结源码上用更新的标准库 SDK 执行 Linux 和原生 Windows 的 CX/CXC 联合双代，核对零缓存、全部对象和六组产物、完整编译器 SDK 树及实际生产者链；独立编译运行用户项目并验证 Strict 拒绝。该轮使用内建 Cpp2 引入前的快照，不含新前端，不代表整个 GNU 引擎重建；当前新增能力继续按 04.3 验收。
- [ ] **04.7** 将 CX 与 CXC 的源码组织、工作区、组件边界、模块与公共接口、配置、测试和示例落实为统一且可复用的 CX 工程范式。盘点现有代码偏离并实际整改；日常开发和发布均由原生 CX 项目模型驱动，外部种子及必要第三方构建边界单独记录。
- [ ] **04.8** 两个项目自身采用最激进的可验证 C++29 配置，并实质使用适用的模块、反射、契约、模式匹配及自有库能力。逐项核对代码中的使用、正确性、可维护性、编译与运行代价，将实际问题反馈到 CXC/CX 实现和约定中。
- [ ] **04.9** 将自身代码纳入 CX Strict 的工程实践：落实默认策略、拥有与借用、资源释放、错误处理和并发约定；必要的 unsafe 低层边界局部声明、可审计并有正反例。现存 legacy 或大范围豁免作为整改债务，不以全工程放宽检查替代模范验收。
- [ ] **04.10** 在自身依赖、配置、数据模型和运行时中采用已交付的统一注册表、锁定、离线移交、组件与自有库能力；对保留的第三方组件逐项论证，核对最小链接闭包、ABI、许可及体积。使自身使用路径能验证并改进向用户推荐的依赖与模型实践。
- [ ] **04.11** 将自身格式、检查、测试、语义工具、文档与符号参考、诊断、JSON 自动化、性能测量、打包、安装和升级接入 CX 的实际开发及 CI 流程。检查规则、错误体验及可复现证据覆盖自身源码，发现缺口直接反馈修复，并区分测试维护工具与用户运行依赖。
- [ ] **04.12** 从两个真实项目提炼可执行的最佳实践文档与示例，示范工程结构、现代 C++、Strict/unsafe、互操作、依赖及发布。让文档与实际源码和命令对应，以新检出、离线、Linux/Windows 及最终发行包持续复验；对“已采用、待迁移、引导例外”分别列证据，形成持续引领和修订实践的机制。

自身采用增量　冻结 CX `8117f74b` 的 cxrt/cxabi 局部 Strict 与 safety 查询修复已通过两平台新联合双代：每代 119 + 565 单元、零缓存、每平台 1,368 个实际对象及完整编译器树一致。第二代 C++/Cpp2、Strict 和运行时独立验证通过，见[交付记录](docs/delivery-2026-12-22.md)。仅覆盖首批运行时整改，04.7–04.12 仍全部未完成。后续 Core 候选在独立源码中隔离 CLI 私有错误/进程返回类型，并由 cxrt 实际采用有界转换和乘法；全工程构建验收与新发行另行记录。

核对入口　[自举说明](docs/bootstrap.md) · [双代构建](tools/self_host.py) · [编译器引擎自举](https://github.com/trotsky1997/CXC/blob/HEAD/sdk/bootstrap_full.py)

## 05　公开仓库、Mintlify 文档与项目主页

执行安排　active · 两套文档通过官方 Mintlify 校验；源码、Pages 与预览下载按实际发布结果更新。

- [x] **05.1** 公开 CX、CXC 与各自的中英文项目主页，保留 CXC 的上游关系。
- [x] **05.2** 维护两套 Mintlify 文档源及导航，在 GitHub Pages 提供可访问的上手页。
- [x] **05.3** CX/CXC 的 `v0.1.0-preview.20261222` 已公开，资产服务端摘要逐项核对，发布来源、示例、校验和与已知限制。两套中英文站点均在 GitHub Pages 构建并通过公开响应逐字节对照；Mintlify 源码通过官方本地校验，未宣称已部署 Mintlify 托管站点。Cpp2 文档统一归属 CXC，缺件的历史资产不作为新基础包。
- [x] **05.4** 已在现有 GitHub Pages 项目路径部署实际 `install.sh` / `install.ps1`，preview 与固定版本记录绑定同一完整宿主包及摘要。真实 HTTPS 验收 Linux 12 调用/36 断言、原生 Windows 21 调用/46 断言通过，涵盖下载、两种激活前 smoke、用户开发、幂等升级和卸载。中英文安装/升级说明与平台边界已发布；当前没有 stable 资产，见[交付记录](docs/delivery-2026-12-22.md)。

核对入口　[CX 主页](https://trotsky1997.github.io/CX/zh/) · [CXC 主页](https://trotsky1997.github.io/CXC/zh/) · [CX 手册](manual/) · [CXC 手册](https://github.com/trotsky1997/CXC/tree/HEAD/manual)

## 06　ISO C++ Strict 与 Lean 4

- [x] **06.1** 使用标准 C++ 属性表达 `[[cx::unsafe]]` 边界。把危险原语、初始化、转换、算术、边界和生命周期诊断接入编译及发布构建。
- [x] **06.2** 在有类型的表达式与控制流上跟踪部分移动、借用、容器失效和返回值义务。保留可审计的授权范围、错误编号和反例。
- [x] **06.3** 以 Lean 4 描述选定规则，验证模型性质并用实际 CXC 样例对照。区分模型证明、编译器实现与执行测试。
- [ ] **06.4** 扩大异常、析构、跨模块别名、内部可变性、线程和数据竞争的覆盖。对无法证明的跨边界行为给出可核查的拒绝或运行时检查。
- [ ] **06.5** 检查从源语言到模型的对应关系，缩小可信边界。尚无覆盖整个 ISO C++、外部库与机器码的内存安全证明。
- [x] **06.6** 修复 optional 引用跨调用写入与 opaque 调用后的 presence 失效，实际重编 GNU 前端；同组 156 例由 124 例提升至全部通过，修复 22 条漏拒、9 条误拒和 1 条诊断不符，完整 hosted Strict 922 例通过。现有模型随补丁同步，未将本轮称为新 Lean 证明或完整程序安全证明。

核对入口　[Strict 测试](tests/strict.py) · [Lean 模型](https://github.com/trotsky1997/CXC/tree/HEAD/formal) · [范围循环证明](https://github.com/trotsky1997/CXC/blob/HEAD/formal/Strict/Range.lean) · [Safe C++ 参考](https://safecpp.org/draft.html)

## 07　面向用户项目的自包含工具链

执行安排　active · 实现 Bun 风格安装，先以固定资产完成安装到离线首建的可运行流程。

- [x] **07.1** 按平台交付精简目录包。用户解压后可以离线创建、编译、链接和运行自己的项目，基础路径无需预装 GCC、Clang、Visual Studio、CMake 或 Python。
- [x] **07.2** 将 CX 侧的 `cxrt`、`cxabi` 和 CXC 侧的 `cxcrt`、`cxcabi`、`cxcunwind`、`cxclinker` 分开。标准库及编译器组件使用 `cxlibc`、`cxlibcpp`、`libcxc`。
- [x] **07.3** 将可选目标、GPU 工具、重建源码和维护者工具与基础安装分离。保留实际采用的系统 ABI、第三方库与许可说明。cppfront 属于 CXC 基础编译能力，不属于这些可选组件；其新增整包验收见 12.5–12.8。
- [ ] **07.4** 扩大自研 libc、标准库、异常与栈展开、链接和目标运行时的实现范围，逐目标验证。现有托管路径仍使用第三方组件。
- [ ] **07.5** 验证更多受限 Linux 环境下的启动与隔离。当前 Linux 包用到用户命名空间、挂载命名空间和 `/proc`。
- [x] **07.6** Bun 风格 Linux shell / Windows PowerShell 一条命令安装已公开，免管理员权限提供 CX、内建 Cpp2 的 CXC、宿主标准库、ABI、运行时与链接工具。固定版本、stable/preview 协议、原子激活/升级/回退、卸载、PATH、JSON、离线归档及独立目标包边界已实现；首个公开渠道只有 preview。两平台本地生命周期与实际 HTTPS 安装后，普通 C++/Cpp2 均在无系统开发工具 PATH 下冷构建运行，见[安装参考](install/README.md)。
- [x] **07.7** 实现 Linux 用户目录安装的首个完整流程：固定资产、整树核验、安装、离线 smoke 后原子激活；两个 SDK 的安装升级及无系统 GCC/Clang/CMake/Ninja/Python 路径下的新用户项目实际编译运行。测试明确采用 host-glibc 模式，未自动降低隔离要求。

核对入口　[发行包清单检查](tests/core_inventory.py) · [隔离使用测试](tests/core_sdk.py) · [CXC 组件](https://github.com/trotsky1997/CXC/tree/HEAD/sdk/packages) · [自带运行时](tests/runtime.py)

## 08　CUDA、cuDNN 和 LFM2.5-350M 的 DAPO

- [x] **08.1** 在 Linux 与 Windows 提供 CUDA 项目构建、cuDNN 检查和运行库发现。GPU 驱动、相应开发组件及模型权重单独准备。
- [x] **08.2** 提供 C++ 和 CUDA 实现的 [LFM2.5-350M](https://huggingface.co/LiquidAI/LFM2.5-350M) 训练项目，包含权重读取、采样、奖励、策略更新、全参数训练、LoRA 与恢复。
- [x] **08.3** 用真实模型跑短程检查。分别记录数值对照、更新和恢复一致性，单 token 恢复样例只回答能否续训。
- [x] **08.4** 用四批多 token LoRA 训练核对 Linux 与原生 Windows 的连续执行、同系统续训和互换检查点。保留采样、奖励、更新、默认 CUDA 内存池峰值和中断恢复记录。另在 Linux 对照三次全参数更新。

核对入口　[训练项目](examples/lfm2-dapo/README.md) · [CUDA 适配测试](tests/cuda.py)

## 09　把 xmake Lua、CMake 和 Ninja 编译到 CX

- [x] **09.1** 为三种输入分别实现语法处理、求值与转换，生成统一的 TOML 项目结构，保留可追踪的源信息。
- [x] **09.2** 对已支持的条件、源文件、目标、选项、依赖及生成规则测试迁移后构建。区分静态解释、外部图导入和未支持的动态行为。
- [ ] **09.3** 扩大真实工程差分，比较原始构建图与生成项目的目标、编译参数、链接顺序、生成文件及程序行为。遇到不可表示的命令要指出源位置。

真实工程增量　固定 fmt 12.2.1 的 CMake 迁移在 Linux 完成两个配置、三个目标、七组目标／源文件差分和实际冷构建运行，38 项检查／23 次调用通过；原生 Windows 完成相同源码的七次静态解释与 Schema 检查。生成 Ninja 快照另在 Linux 完成 99 项检查／24 次调用，比较原始 Ninja、CMake 迁移和 Ninja 迁移的参数、归档成员顺序、链接与客户端输出。静态解释不执行上游构建程序；Ninja 清单再生成约束现已进入产品 IR 与候选记录，保留 producer 位置、边界、受限输入摘要和 freshness；verify/stage/apply 在执行或写入前拒绝未经验证的生成流程，旧 receipt 也重新解释并撤销旧批准。普通 Ninja 的迁移、验证、应用和运行已通过，fmt Release/Debug 仅做关键静态门禁回放。这个门禁不执行上游生成器，也不等同于已支持其生成语义。该范围不代表完整 CMake／Ninja 语义、Windows 原始构建或全部生成文件差分，09.3 保持未完成。见 [CMake 实项目验收](docs/migration-fmt.md)与 [Ninja 快照验收](docs/migration-fmt-ninja.md)。

文件集与模块增量　CMake `FILE_SET HEADERS` 已保留 BASE_DIRS、PUBLIC/PRIVATE/INTERFACE 使用范围和声明目录的源文件属性；`CXX_MODULES` 接入实际编译器扫描、模块依赖图、BMI 顺序及显式导出检查。真实迁移工程完成三单元冷/热构建及运行，并拒绝公共模块依赖私有接口。最终应用只链接一次所选 `std`/内建模块 provider 对象，静态归档只含自身对象；app→A、A→B 的实际归档和应用链接顺序也已核对，不要求用户重复声明 B。该增量限本地 hosted C++ static/app，其他原生能力给出明确拒绝；09.3 的更广工程差分保持未完成。见 [HEADERS](docs/migration-header-sets.md) 与 [CXX_MODULES](docs/migration-cxx-modules.md)。

核对入口　[CMake](src/cmake_lower.cpp) · [Ninja](src/ninja_lower.cpp) · [xmake Lua](src/xmake_lower.cpp) · [迁移测试](tests/migration.py) · [上游差分](tests/migration_upstream.py)

## 10　WebAssembly 与 WASI

- [x] **10.1** 将裸 `wasm32-unknown-unknown` 与 WASI 分开建模，提供独立的 Linux 和 Windows 目标包及摘要。
- [x] **10.2** 在 Linux 检查 WASI Preview 1、2、3 的目标识别、构建和适用的执行路径，核对导入导出与运行权限。
- [x] **10.3** 在同一版 Windows 完整 Core 包上重跑各目标的冷缓存、增量与运行权限测试：95 次实际调用、44 次链接观察通过，覆盖四个目标、同大小/时间戳修改、损坏/CAS 恢复、权限授予/撤销与运行限额，前后完整核对宿主及目标库存。组件模型、Preview 边界和宿主限制按实测记录，见[本轮交付](docs/delivery-2026-12-22.md)。

核对入口　[目标实现](src/wasm.cpp) · [示例工程](examples/wasm-aurora/) · [宿主测试](tests/wasm.py) · [冷启动、复用和恢复](tests/wasm_matrix.py)

## 11　依赖必要性与二进制体积

- [x] **11.1** 记录第三方依赖的用途、交付位置和替代约束。隔离维护者工具、可选目标和默认包。
- [x] **11.2** 在默认发行包上核对文件、运行依赖与校验清单，保留精简后的离线编译和执行用例。
- [ ] **11.3** 对保留的第三方组件逐项比较自研替代的收益、兼容性、维护成本及压缩前后体积。替换后重测 ABI、错误路径和干净环境。

核对入口　[依赖用途表](tools/dependency-roles.json) · [审计工具](tools/dependency_audit.py) · [回归测试](tests/dependency_audit.py)

## 12　CX 自主定义 Cpp2 和原生互操作

执行安排　active · 将 CX 派生 cppfront 纳入 CXC 内建前端及基础发行包，并修复当前 Strict SDK 的真实 Cpp2 optional 引用转发边界，不等待第 01 项完成。

- [x] **12.1** 已在 [CX 派生源码](https://github.com/trotsky1997/cppfront/tree/cx-language-v1) 实现以 CX Strict 为基准的语言规则，以及 Cpp2 转译、生成 C++、CXC 检查及原生链接路线，不提供直接编译 Cpp2 的后端。该分支仅作为导入 CXC 的历史代码来源，内建组件归属与分发按 12.5–12.8 单独验收。
- [x] **12.2** 锁定方言、前端及头文件，验证 C++ 与 Cpp2 的双向调用、静态库、移动、输出参数与错误源行。
- [x] **12.3** 在 Lean 4 中为声明、初始化、所有权和调用边界建模，使用编译器与反例核对选定规则。
- [ ] **12.4** 在更多异常路径、跨语言引用、区间和模板场景中寻找误拒及漏拒。对兼容矩阵逐项给证据，保留未覆盖的 ABI 情形。
- [x] **12.5** 将派生 cppfront 的实现、支持头文件、语言规则、来源与许可纳入 CXC 的 `sdk/frontends/cpp2`，由 CXC 工作区内部 `cxc-cpp2` 目标维护。保留上游归属、锁定源码和版本记录，不另设用户可见的独立项目、扩展产品或独立发行流程；两平台实际构建与库存证据见[集成记录](docs/delivery-2026-12-22.md)。
- [x] **12.6** 在 CXC 的构建、自举和 SDK 封存流程中接入内部前端目标，统一记录语言版本、源码、程序、支持文件、双清单及外部真实构建 receipt。CX 只从选定的同版本 CXC 定位，不搜索外置前端；Linux 54、Windows 53 项实际命令及两平台各 101 项 info Schema 检查通过，自举验证器各 20 项正反例通过。新增完整联合双代与最终发行安装仍按 04.3、12.7–12.8 验收。
- [x] **12.7** Linux 与 Windows 基础 CXC/CX 包强制包含该前端及支持文件；完整宿主包在安装、校验、升级、回退、卸载和离线归档中统一处理。实际两平台 `/2` 安装结果要求普通 C++ 与内建 Cpp2 两次激活前 smoke 均成功，旧包缺件或当前组件损坏时拒绝激活。Windows 原始 User PATH 及类型在生命周期结束后精确恢复。公开下载另按 05.4、07.6 跟踪。
- [x] **12.8** 两平台最终 Core 包在无系统开发工具、无外置 cppfront 配置的离线新用户环境中通过 `cx new --cpp2`、check/build/run/test 和标准 C++/Cpp2 原生互操作。两代分别编译 119 个 CX 与 565 个 CXC 单元、零缓存，包含内建前端的全部产物、对象和 SDK 树一致；独立验证 Strict 拒绝、unsafe、异常/ABI 与错误源行。Linux 验收显式使用 host-glibc 模式，未宣称命名空间隔离。

核对入口　[语言规则](docs/cpp2-language.zh.md) · [Lean 4](formal/cppfront/) · [互操作测试](tests/cppfront_interop.py) · [所有权与异常](tests/cppfront_ownership.py) · [上游语法参考](https://github.com/hsutter/cppfront) · [双向模块调用](tests/cppfront_modules.py)

## 13　符号参考和出处

- [x] **13.1** 实现 `cx doc reference`，通过限定名与签名检索本地 API 文档、源码注释和 [cppreference](https://cppreference.com/) 资料。
- [x] **13.2** 提供 JSON、来源与位置、重载候选和离线资料查找。找不到精确匹配时明确报告，保留来源限制。
- [x] **13.3** 本轮两平台最终 Core 包分别通过符号参考 251 项检查、58 次实际调用，覆盖索引更新、重名/重载、离线缓存、过期资料与引用位置；测试显式禁用网络及外部编译器，结束后整包深校验通过。Core 省略的 Clang API 生成不在此项验收范围，见[交付记录](docs/delivery-2026-12-22.md)。

核对入口　[检索实现](src/doc_reference.cpp) · [来源与离线测试](tests/doc_reference.py)

## 14　用 Lean 4 验证编译提速与代码优化

- [x] **14.1** 对公共头文件依赖块复用证明键输入序列等价，检查重复、重排、失效和并发。交错测量高复用与低复用负载。
- [x] **14.2** 验证运行时宽整数除法的选定快速路径，保留有符号边界、反例和宿主差分测试。
- [ ] **14.3** 把形式化结果接回正式构建。按冷启动、热缓存、单文件与公共头变更分别报告耗时和波动，检查结果等价和回退成本。
- [ ] **14.4** 对真实大型工程继续剖析调度、剪枝、预取和优化生成代码的成本。实测提速与理论上界分开记录。

核对入口　[构建证明](docs/build-proof.md) · [测量记录](formal/build/measurements.json) · [运行时证明](https://github.com/trotsky1997/CXC/tree/HEAD/formal/Division) · [冷、热和增量对照](tests/performance_matrix.py)

## 15　人和 Agent 共用的诊断

- [x] **15.1** 对照 GCC、Clang、Rust、JavaScript 工具和 Python，用项目调用、原因、相关源位置和带前提的修复建议组织第一屏。
- [x] **15.2** 从 CXC 接收带类型的诊断事实，区分编译器证据、兼容文本和同名线索。终端和 JSON 使用同一份记录。
- [x] **15.3** 覆盖类型、约束、不可复制所有者、语法、Strict 与 Cpp2 等诊断样例。检查新增诊断不会改变所测目标文件。
- [x] **15.4** 为独立 `cxc --json` 编译提供机器协议，覆盖驱动、前端和链接失败、非 UTF-8 输出及兼容模式。保留进程状态和原始输出。
- [x] **15.5** 诊断实现与编译器 typed facts 已进入本轮双平台联合自举及最终 Core；每平台 34 次实际诊断调用通过，覆盖 JSON Schema、人类终端/verbose、Unicode 列、隐私、链接、copy/conversion/concept 语义归因和内建 Cpp2 源行，前后整包深校验一致。配置查询的独立 safety 已知问题及下一批修复仍明确登记，持续扩大回归范围。

核对入口　[诊断设计](docs/diagnostics.zh.md) · [JSON Schema](schema/diagnostics.schema.json) · [诊断回归](tests/diagnostics.py) · [独立编译驱动](https://github.com/trotsky1997/CXC/blob/HEAD/sdk/tests/compile_json.py)

## 16　C++ 数据模型与校验库

- [x] **16.1** 提供可独立使用的 C++ 库。以普通结构体为模型，支持显式成员描述和 CXC 静态反射，避免重复声明模型或依赖 Python 运行时。
- [x] **16.2** 从 JSON 校验嵌套对象、数组、可空字段、必填项、默认值、别名、额外字段、数值范围和自定义跨字段规则。显式区分严格类型与允许的转换。
- [x] **16.3** 一次返回多个带稳定编号、字段名和数组下标的错误。限制输入大小、递归与错误数量，默认避免回显敏感数据。
- [x] **16.4** 由同一个模型序列化 JSON、生成 JSON Schema，验证往返、边界值和无法静态表达的约束。
- [x] **16.5** 接入 CX 内置索引和离线项目，提供 Linux 和原生 Windows 样例、文档、错误协议与兼容说明。

核对入口　[模型手册](docs/model.zh.md) · [模块源码](cx-index/sources/cx-model/) · [示例](examples/model-team/) · [错误协议](schema/model-errors.schema.json) · [回归测试](tests/model.py) · [reflect-cpp](https://github.com/munich-data-engineering/reflect-cpp) · [Pydantic 模型](https://docs.pydantic.dev/latest/concepts/models/) · [Pydantic 错误](https://docs.pydantic.dev/latest/errors/errors/)

## 17　CX Formal：用户项目的形式化验证

执行安排　deferred · 用户要求暂不开发和接入；不阻塞其他项目。

**调度状态：延期。** 按用户最新要求，CX Formal 暂不开发和接入。17.1–17.9 保留编号和未完成状态，仅作提案存档。第 17 项实现不作为第 01 项、安装分发或第 18 项 Core 当前工作的前置条件；Core 可独立推进，Formal 相关证明和报告接入留待后续单独安排。

让开发者和 Agent 能用同一条命令检查 Lean 4 证明，了解每项结论适用于哪份程序、哪些输入和哪些假设。先交付可离线复查的证明报告，再逐步接入 CXC 的语义提取与优化。

- [ ] **17.1** 提供可选 Lean 4 与 Lake 工具链、项目初始化、锁定和离线恢复。基础 SDK 不引入 Lean 依赖。
- [ ] **17.2** 实现 `cx formal`、`check`、`audit` 与机器报告。验证预期命题、公理闭包、空选择和部分失败。
- [ ] **17.3** 按义务绑定源文件、构建输入与证明依赖。验证增量失效、并发写入和干净重放。
- [ ] **17.4** 从 CXC 提取受限整数子集，核查源语义对应关系。未覆盖构造给出带位置的拒绝原因。
- [ ] **17.5** 为 Agent 提供证明搜索、修复和反例重放接口，隔离候选，冻结规格并限制资源。
- [ ] **17.6** 为 Strict 和用户契约生成证明义务，逐项检查前置条件与适用路径。保留检查或拒绝无证据的操作。
- [ ] **17.7** 校验候选变换，分别记录语义证明和性能实测。验证优化失效、回退及产物一致性。
- [ ] **17.8** 复用本地和锁定的定理包，检查依赖冲突、传递公理与离线来源。
- [ ] **17.9** 将覆盖率、可信边界、诊断和双平台回归接入 CI 与发布证据。

核对入口　[完整设计与验收矩阵](docs/formal.md) · [检查报告草案](docs/formal/check.schema.json) · [混合结果样例](docs/formal/check.example.json) · [现有自动化协议](docs/automation.md)

## 18　CX Core：现代 C++ 基础库与应用 API

让普通 C++ 项目从有界下标和一次文件复制开始，按需接入异步运行时、进程、网络、模型与 HTTP。参考 Boost 的按需组合、libuv 的资源生命周期与 Bun 的常用入口。基础 SDK 不强制引入事件循环、网络、GPU 或 Lean。有界值、Result 已由 cxrt 实际采用；迁移安装的路径组件 UTF-8 检查也已改用 Core，并在 JSON 错误中报告脱敏的字节偏移。

源码包 `cxcore@0.7.0` 与 `cx.core` 已包括 TextView、拥有型 Text/Buffer、原生 Path、同步 exact/transfer、SpanReader/SpanWriter、StaticVec 和 FIFO Ring；直接字符数组保留长度及内部 NUL。新增 `read_bytes/read_text` 有整流大小上限、最多一字节超限探测和跨块 UTF-8 检查。0.4–0.7 的相应用户项目已在 Linux、Windows 完成离线依赖、Strict 六项 C++29 配置编译运行。所有旧材料保持不可变。`cx-model@0.2.0` 增加复用的叶类型校验/序列化/Schema 定制点；`cxcore-model@0.2.0` 以 `cx.core.model` 对接 Text/Path，两平台均已完成五单元冷构建、运行和头文件/模块混合调用。Windows 模块局部静态常量的 COMDAT 链接缺陷通过 CXC 正规补丁解决，真正的全局重复定义仍拒绝。CX 的 JSON 进程流也已采用 Core UTF-8 检查，避免先序列化完整输出来试探编码。Arena 的可变重借用独立跟进，不因此放宽 Strict。最终 SDK、文件身份与快照、原子替换、异步及各行的完整验收仍未完成，18.1–18.9 保持未完成。

文件端点增量　`cxcore-fs@0.1.0` / `cx.fs` 交付只移动的 File、原生路径、显式写入模式、短读写、flush/close、关闭后拒绝与非法 mode 拒绝。真正私有的局部 FFI 包住 C 运行时调用；Windows 使用 UTF-16 开文件，字节内容不经过 locale 转码。`cxcore-model@0.3.0` 与其共用 Core 0.7，两平台实际六单元离线用户工程验证模型→文件→有界文本读取/复制；头文件 Strict 和 Linux 真实 I/O 错误也已验证。没有把 accepted bytes 当作持久化，不宣称自研 libc、文件身份、快照、原子替换或最终 SDK 已完成。

- [ ] **18.1** 划分基础库、官方模块、应用包和开发依赖。验证旧接口、头文件、模块、独立消费、离线安装及最小链接闭包。
- [ ] **18.2** 统一可恢复错误、正常缺失、部分副作用、错误上下文与诊断编号。验证异常、分配失败和脱敏。
- [ ] **18.3** 定义拥有、借用、分配器、集合与视图失效规则。用 Strict 和普通编译器检查移动与跨挂起误用。
- [ ] **18.4** 提供有界整数、显式算术策略和保留范围的下标访问。对照标准编译器、CXC 与 Lean 模型验证边界。
- [ ] **18.5** 区分字节、文本、路径、文件身份和快照。验证流式复制、短写恢复、原子替换与系统快速路径回退。
- [ ] **18.6** 设计可选运行时、任务组、取消与背压。验证通道、进程、网络和 HTTP 的资源释放及失败语义。
- [ ] **18.7** 对接第 16 项模型、反射与显式描述符。验证 JSON、Schema、配置和 HTTP 中的校验结果与多处错误。
- [ ] **18.8** 将 API 契约、开发工具与可重放示例接入第 13、15、17 项的符号参考、诊断和证明报告。
- [ ] **18.9** 在 Linux x64 与原生 Windows x64 核对兼容性、依赖、编译开销、体积、运行性能与发布边界。

核对入口　[API 总览](docs/core.md) · [值与内存](docs/core/values.md) · [文件与流](docs/core/io.md) · [异步与网络](docs/core/async.md) · [应用 API](docs/core/apps.md) · [契约与验收矩阵](docs/core/evidence.md) · [现有安全辅助库](support/cx/safety.hpp)
