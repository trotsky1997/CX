# Linux 设计覆盖与复查入口

这份表按 `CX-design.md` 的原顺序核对 15 章和 4 个附录，包含导读在内共 80 个二、三级标题。左侧是该版设计稿的行号。复查以表中链接的源码和可执行测试为准。命令面从实际构建的 `cx --help --json` 枚举。当前实现以 `cx.toml`、`cx.lock`、CXC 与 CX 运行库为准。Cpp2 由 CX 维护的 cppfront 派生版转译，能力边界见 [Cpp2 说明](cpp2-language.zh.md)。

设计稿按 UTF-8、LF 归一化后的 SHA-256 为 `e1b3e7064ab34fe4073bcbf2e8fef8f31e21a7875222ccfe0f6fa6dce87f074c`。设计稿存放在仓库外。表中没有依赖维护者机器的绝对路径。

- **已实现** 指该行限定的核心路径有可调用入口、实现代码和可重复用例。适用范围见同一行。
- **部分** 指已有可用环节，仍缺该节提出的一个或多个可检验条件。
- **缺失** 指没有找到能完成该项任务的入口。列出的邻近功能和测试用于说明边界。
- **愿景** 指参考背景、研究方向、治理问题或尚未形成交付承诺的设计。

实现列直接链接仓库文件。测试列中的 E 编号对应 [tests/e2e.py](../tests/e2e.py) 里 `LinuxTests.test_编号_…`。其他链接指向独立测试脚本。列出用例说明复查位置，不能推断所有目标和软硬件组合都已运行。具体执行结果另列于文末。

## 仍值得优先补的能力

| 对应设计 | 目前能做什么 | 下一个可证伪的验收条件 |
| --- | --- | --- |
| 第 6、11 章 | 按模块检索元数据，预先授权直接依赖替换，离线评审场景和测试，拒绝通道顺序错误或未覆盖的候选 | 进一步比较保持所有权和取消行为的适配器。对同一接口分别在宿主与 WASI 上编译、链接、运行，明确列出仅在其中一端可用的证据。 |
| 第 7、10 章 | 用 CXC 对照普通查找、ADL、候选和最终签名。新增不可行重载与声明行号变化均单独验证 | 逐实例追踪同一位置的多次实例化。需要完整约束求解轨迹时列明短路的位置。 |
| 第 9、13 章 | 导出样本、约定和一次观察，限制重放权限 | 在没有原始私有图片的另一环境重现或明确列出无法取得的条件。设备与应用状态须由调用方提供恢复器。 |
| 第 14 章 | 同一次 CI 的首个结果、完整验证和交接清单统计 | 跨设备真实交接时核查执行方身份、缺失项和人工成本。对照同一平台上相同输入和缓存条件的分位数。 |

上述补齐点另有四组专项入口：[编译上下文](../tests/analysis_context.py) 检查同一源码由多个包带不同宏编译、缓存与差异归因；[实例对照](../tests/resolutions.py) 检查函数模板、静态初始化和参数包展开的配对与未知状态；[场景交接](../tests/scenario_handoff.py) 在独立本地项目回放附件并用门控检测原样本变化；[宿主与 WASI](../tests/dependency_wasi.py) 比较相同头文件接口的可用性、行为和冻结选项。这些测试保留同机、固定后端和选定目标的范围，跨设备执行方身份与任意模板实例的完整语义仍须另外验证。

语义索引另有[输入与位置约定](semantic-inputs.zh.md)：native 索引核对实际编译依赖和查找范围，模块索引明确列出仅工作区观察的范围，缓存读取检查与创建时证据分开报告。[头文件变化](../tests/analysis_headers.py)、[旧缓存升级](../tests/analysis_headers_upgrade.py)、[原生输入](../tests/analysis_native_inputs.py)和 [Cpp2 生成物](../tests/cpp2_index_replay.py)提供可重放反例。Cpp2 复用限定 native static 混合单元，保留其他组合的拒绝或待验结果。

## 导读与第 1 至 5 章

| 行 | 设计章节 | 状态 | 现有能力与待验证边界 | 实现 | 复查 |
| ---: | --- | --- | --- | --- | --- |
| 11 | 先读这一页 | 部分 | 可以独立调用、比较回放、查看判据和预算。保留任意应用窗口状态仍需应用自身支持。 | [scenario](../src/scenario.cpp)、[review](../src/review.cpp) | E10、E11、E47 |
| 41 | 阅读导航 | 愿景 | 阅读顺序本身不构成验收。复查完整路径可从下方的像素实验和第 14 章反例开始。 | [preview](../src/preview.cpp)、[review](../src/review.cpp) | E47、E48 |
| 57 | 1. 设计起点 | 部分 | `cx run` 同时接受文件和项目。安装、工具来源和实际可运行能力仍应单独核验。 | [commands](../src/commands.cpp)、[sdk](../src/sdk.cpp) | E01、E02 |
| 72 | mcpp 给我们的具体启发 | 已实现 | 按包导出的模块无需手写编译次序。工作区共享依赖，`cx test --workspace` 可覆盖成员。 | [project](../src/project.cpp)、[build](../src/build.cpp) | E03、E06、E21 |
| 84 | 2. 开发旅程 · 从两枚像素到一个可交付的程序 | 部分 | `cx call` 到 `cx pack` 有可执行路径。把一次观察自动推广为测试、文档、基准三份资产仍需作者作决定。 | [scenario](../src/scenario.cpp)、[distribution](../src/distribution.cpp) | E10、E27、E57 |
| 86 | 一次调用就能开始 | 已实现 | `cx scenario pin` 保存带判据的表达式，运行期实际值与期望分开。首次错误值可以成为可重现的基线。 | [scenario](../src/scenario.cpp) | E32、E59、[review_scenarios](../tests/review_scenarios.py) |
| 101 | 让同一个问题贯穿开发与交付 | 部分 | 重放、导入导出、预览、全量复验和冻结评审共用调用约定。发布包不会默认外发私有现场。 | [preview](../src/preview.cpp)、[review_scenarios](../src/review_scenarios.cpp) | E47、E48、[review_scenarios](../tests/review_scenarios.py) |
| 105 | 工程随需求生长 | 已实现 | `cx eval`、`cx repl`、`cx run hello.cpp`、新项目、多入口、工作区和目标选择可逐步使用。自动迁移任意单文件项目结构不在此判定内。 | [interactive](../src/interactive.cpp)、[programs](../src/programs.cpp)、[project](../src/project.cpp) | E02、E06、[interactive](../tests/interactive.py)、[programs](../tests/programs.py) |
| 124 | 3. 程序、场景与变更 | 部分 | 程序身份、场景约定及变更基线有独立摘要。可评审实现文件或预先授权的依赖替换，尚不能把任意部署环境当成另一个候选。 | [scenario](../src/scenario.cpp)、[snapshot](../src/snapshot.cpp)、[review](../src/review.cpp) | E11、E31 |
| 126 | 三个对象怎样协同 | 部分 | `cx change save` 可同时固定原测试与多次调用，`cx change compare` 在私有副本分别重跑。替换一项依赖可同时比较其传递依赖变化。整张图的任意修改仍需另建工程。 | [review](../src/review.cpp)、[review_scenarios](../src/review_scenarios.cpp) | E11、[review_scenarios](../tests/review_scenarios.py) |
| 144 | 代码搬家时，哪些东西应当跟着走 | 部分 | `cx scenario derive` 保留前身标识和变更理由，调用、二进制和绑定证据分开。重命名、拆分函数不会自动迁移历史身份。 | [scenario](../src/scenario.cpp)、[analysis](../src/analysis.cpp) | E12、E47 |
| 154 | 工程的组织与交付 | 已实现 | 库、应用、示例及生成器按工作区成员、导出、公共和私有依赖组织。主机工具与目标库分开求解。 | [plan](../src/plan.cpp)、[programs](../src/programs.cpp) | E05、E21、E55、[programs](../tests/programs.py) |
| 166 | 建议的目录约定 | 已实现 | `cx new --lib`、`cx new --workspace` 和自动发现的源码、测试、示例目录有固定约定，模块身份仍由声明决定。 | [commands](../src/commands.cpp)、[project](../src/project.cpp) | E01、E03、[programs](../tests/programs.py) |
| 181 | 配置按需要出现 | 已实现 | `cx config` 可检查有效配置与来源，支持 TOML 片段、点键及条件配置。未声明的手工步骤不自动纳入依赖图。 | [config](../src/config.cpp)、[manifest](../src/manifest.cpp)、[toml](../src/toml.cpp) | E36、E42、E43、E44 |
| 189 | 清单怎样表达项目意图 | 部分 | `cx.toml`、`cx.lock` 与 `cx plan --json` 分别描述意图、已解选择与计划。能力和安全配置有校验，任意工具的细粒度权限声明仍不完整。 | [manifest](../src/manifest.cpp)、[plan](../src/plan.cpp)、[planning](../src/planning.cpp) | E36、E50、E56 |
| 209 | 4. 环境与依赖如何恢复 | 部分 | `cx fetch --all-locked --check` 盘点各目标，归档可校验并离线恢复。`cx lock --prune-stale --dry-run` 预览显式清理。完整 SDK、设备和私有样本仍按来源分别准备，不承诺产物逐字节相同。 | [locked_sources](../src/locked_sources.cpp)、[plan](../src/plan.cpp)、[sdk](../src/sdk.cpp) | E07、E61、[locked_sources](../tests/locked_sources.py)、[sdk_integrity](../tests/sdk_integrity.py) |
| 232 | 5. 语言能力与工具链发行 | 部分 | 可选 CXC、外部工具链、SDK 与能力探测。一次探测只说明指定组合通过，不等于整个标准或某台设备均已支持。 | [sdk](../src/sdk.cpp)、[features](../src/features.cpp) | E16、E75、E76 |
| 234 | 用户安装一个入口，项目选择一套工具 | 已实现 | `cx toolchain list`、`cx toolchain install`、`cx pin`、`cx target list`、`cx target add` 暴露工具来源、摘要和目标。无 SDK 的机器仍需取得可用分发包。 | [sdk](../src/sdk.cpp)、[sdk_launcher](../src/sdk_launcher.cpp)、[cross](../src/cross.cpp) | E35、[sdk](../tests/sdk.py)、[sdk_stage](../tests/sdk_stage.py) |
| 248 | 分开回答三个问题 | 已实现 | `cx capabilities --list` 可无编译器列目录，按指定提案与修订执行正反探测。清单需求和实际后端结果可分别查看。 | [features](../src/features.cpp)、[config](../src/config.cpp) | E75、E76、E85、E86 |
| 254 | 语言演进与工具链响应 | 部分 | 提案编号、修订、编译选项和验证层级可查询并按输入失效。持续跟踪标准会议进度和自动发布新编译器并非本地 CLI 职责。 | [features](../src/features.cpp)、[environment](../src/environment.cpp) | E76、E77、E85、E87 |
| 270 | 稳定、预览与实验通道 | 部分 | `cx +preview run`、`--experiment` 与显式语言模式能表达试用。通道维护年限、旧版保留和自动回退尚无统一承诺。 | [main](../src/main.cpp)、[features](../src/features.cpp) | E78、E85 |

## 第 6 至 8 章

| 行 | 设计章节 | 状态 | 现有能力与待验证边界 | 实现 | 复查 |
| ---: | --- | --- | --- | --- | --- |
| 282 | 6. 包生态与版本解析 | 部分 | 搜索、元数据、依赖解析、锁定、取回和发布有共同入口。上游脚本格式的可消费范围取决于静态适配器和可验证的制品。 | [package_registry](../src/package_registry.cpp)、[registry](../src/registry.cpp)、[plan](../src/plan.cpp) | E08、E63、E64 |
| 284 | 同一个包模型，多个来源 | 已实现 | 支持 CX 索引、私有 Git 注册表、单独 Git 库与 `cx registry link`。xmake、vcpkg、BCR、Conan、Homebrew/Linuxbrew、conda-forge、WinGet、Chocolatey、Scoop 可走同一组命令。未覆盖的配方须明确报错。 | [registry_git](../src/registry_git.cpp)、[package_registry](../src/package_registry.cpp)、[homebrew](../src/homebrew.cpp)、[conda](../src/conda.cpp)、[windows_catalog](../src/windows_catalog.cpp) | E61、E62、E63、E79、[homebrew](../tests/homebrew.py)、[conda_forge](../tests/conda_forge.py)、[windows_catalog](../tests/windows_catalog.py) |
| 299 | 从需要的行为找到实现 | 部分 | `cx search --provides --for-dependency` 基于模块声明筛选，保留来源不全提示。`cx change save --dependency` 锁定独立方案，`cx change compare --all-dependencies` 离线对照固定调用和测试。需同一判据分别导入或包含两端依赖。尚不能从样本推导适配器、指针所有权和取消语义，未核实进程中具体函数的执行路径。 | [catalog](../src/catalog.cpp)、[review_dependencies](../src/review_dependencies.cpp)、[review](../src/review.cpp) | E08、E30、E64、[dependency_trials](../tests/dependency_trials.py) |
| 321 | 版本与二进制兼容性 | 部分 | 锁优先、依赖路径、目标、版本冲突及主机构建工具有专门处理。`cx tree` 和 `cx why` 不能证明任意第三方二进制的 ABI 兼容。 | [plan](../src/plan.cpp)、[dependencies](../src/dependencies.cpp)、[module_cache](../src/module_cache.cpp) | E09、E55、E84、[module_cache](../tests/module_cache.py) |
| 329 | 库作者与使用者的双向流程 | 部分 | `cx pack --consumer`、`cx publish --dry-run`、下游试用、不可变源及撤回审计已有覆盖。尚无跨团队征集与汇总全部获准下游结果的服务。 | [distribution](../src/distribution.cpp)、[index](../src/index.cpp)、[registry](../src/registry.cpp) | E27、E34、E66、E67 |
| 340 | 7. 统一项目服务与语义查询 | 部分 | `cx metadata`、`cx graph`、`cx diagnostics`、`cx query --cached`、`cx serve` 和 `cx mcp` 共享本地证据。每次请求验证本地输入，外部 SDK 和运行环境不随只读查询复验。 | [service](../src/service.cpp)、[evidence_scope](../src/evidence_scope.cpp)、[analysis](../src/analysis.cpp) | E12、E48、[evidence_scope](../tests/evidence_scope.py) |
| 355 | 一个从未被引用过的函数也会改变结果 | 部分 | `cx query resolutions decode --since before` 列出 CXC 实际比较的候选、转换等级、拒绝原因、胜出者及普通查找与 ADL 的差异。已回放仅变更头文件或模块定义的场景。试探性调用、专用运算符、未实例化表达式和完整模板替换过程仍有缺口。 | [重载决议](overload-decisions.zh.md)、[resolutions](../src/resolutions.cpp)、[clang_worker](../src/clang_worker.cpp) | E12、E26、E48、E54、[双版本对照](../tests/resolutions.py) |
| 369 | 查询决定需要做多少工作 | 部分 | 直接导入、包级影响和已有索引可不启动编译器查询。缺索引时明确要求构建或 `cx inspect`。尚无常驻编译器维护逐个语义查询失效图。 | [analysis](../src/analysis.cpp)、[service](../src/service.cpp)、[evidence_scope](../src/evidence_scope.cpp) | E12、[evidence_scope](../tests/evidence_scope.py) |
| 381 | 8. 按需构建与增量验证 | 部分 | 构建计划、模块和原生头文件流水线、动作缓存、独立审计都有入口。按 C++ 声明级语义精确复用还缺完整依赖证据。 | [planning](../src/planning.cpp)、[build](../src/build.cpp)、[native](../src/native.cpp)、[inputs](../src/inputs.cpp) | E03、E04、E53 |
| 383 | 先声明转换关系 | 部分 | 生成步骤声明主机工具、输入与输出，运行需 `--allow-tools`。任意外部脚本的权限和全部环境读取无法自动推导。 | [plan](../src/plan.cpp)、[planning](../src/planning.cpp)、[build](../src/build.cpp) | E05、E55、E56 |
| 389 | 一次构建怎样完成 | 已实现 | `cx plan` 展示任务、权限和阻塞项。就绪模块能并行，链接与启动以前一步成功为前提。远程缓存与派工只覆盖获准任务。 | [planning](../src/planning.cpp)、[build](../src/build.cpp)、[link](../src/link.cpp)、[remote](../src/remote.cpp) | E03、E37、E52、E58 |
| 397 | 什么可以复用 | 部分 | 缓存核对源码、头文件查找、模块、链接输入、工具和日历变化。已知查找受影响时保守重算，未知系统状态无法据此证明等价。 | [inputs](../src/inputs.cpp)、[module_cache](../src/module_cache.cpp)、[link](../src/link.cpp) | E04、E29、E37、E38、E45、[input_reuse](../tests/input_reuse.py)、[lookup](../tests/lookup.py) |
| 413 | 验证一次复用是否正确 | 已实现 | `cx audit --semantic --tests` 将增量结果与独立干净构建对照，覆盖污染、过载和约束变化。其保证仅限该次选择和比较项。 | [audit](../src/audit.cpp)、[analysis](../src/analysis.cpp) | E53、E54、[dependency_audit](../tests/dependency_audit.py) |
| 419 | 让工具解释一次变化 | 已实现 | `cx why rebuild`、`cx why slow`、`cx diff --since last-green`、`cx doctor` 提供任务、历史和环境线索。最近成功基线由 `cx verify` 记录。 | [explain](../src/explain.cpp)、[developer](../src/developer.cpp)、[environment](../src/environment.cpp) | E19、E24、E52 |

## 第 9 至 11 章

| 行 | 设计章节 | 状态 | 现有能力与待验证边界 | 实现 | 复查 |
| ---: | --- | --- | --- | --- | --- |
| 433 | 9. 开发循环与交互执行 | 部分 | 命令行、监视会话、局部调用和内存编辑可形成开发循环。外部设备、线程调度和程序全部状态不随源码自动恢复。 | [interactive](../src/interactive.cpp)、[preview](../src/preview.cpp)、[developer](../src/developer.cpp) | E23、E48、E51、[interactive](../tests/interactive.py) |
| 435 | 固定一次调用，继续改代码 | 已实现 | `cx scenario pin`、`cx scenario replay`、`cx scenario preview`、`cx scenario verify` 区分已记录、当前尝试和完整验证，判据变更可显式派生。 | [scenario](../src/scenario.cpp)、[preview](../src/preview.cpp) | E32、E47、E48 |
| 445 | 局部求值与不完整程序 | 已实现 | 独立求值跳过无关且未完成的模块。共享被选模块损坏时停止给出成功结果。带类型占位符的任意不完整代码仍属研究。 | [build](../src/build.cpp)、[preview](../src/preview.cpp) | E48 |
| 451 | 重放需要哪些条件 | 部分 | `cx scenario export` 与 `cx scenario import` 可选择附件、证据和摘要。缺少或改动输入不能继续得出通过，视口、设备与外部服务状态仍需自行恢复。 | [preview](../src/preview.cpp)、[scenario](../src/scenario.cpp) | E47、[review_scenarios](../tests/review_scenarios.py) |
| 462 | 从交互会话到完整执行 | 部分 | `cx eval`、`cx repl --with`、`--import`、`--project`、脚本和保存覆盖交互探索。引擎有各自环境限制，不保证任意 C++ 对象跨重定义保持有效。 | [interactive](../src/interactive.cpp)、[interactive_source](../src/interactive_source.cpp) | [interactive](../tests/interactive.py) |
| 468 | 选择反馈范围 | 已实现 | `cx check --watch`、`cx run --watch`、`cx dev --scenario` 和 `cx test --affected` 可调整反馈范围。未知的测试依赖扩大重跑范围。 | [developer](../src/developer.cpp)、[runner](../src/runner.cpp)、[programs](../src/programs.cpp) | E23、E51、E60、[test_selection](../tests/test_selection.py) |
| 482 | 10. 编译期调试、成本与质量保证 | 部分 | 显式步骤、编译跟踪、测试和资源预算已接入。通用常量求值调试器、完整分配和阻塞分析仍缺。 | [scenario](../src/scenario.cpp)、[trace](../src/trace.cpp)、[runner](../src/runner.cpp) | E10、E19、E20 |
| 484 | 让编译期计算也能单步检查 | 部分 | `cx scenario steps` 比较用户主动记录的编译期和运行期步骤。`cx trace` 查看编译开销。两者都无法还原任意反射元程序首处分歧。 | [scenario](../src/scenario.cpp)、[trace](../src/trace.cpp)、[analysis](../src/analysis.cpp) | E19、E20 |
| 501 | 让资源成本成为接口要求 | 部分 | 显式 PMR、复制量、潜在阻塞调用和测试程序体积共用场景预算。CI 与冻结评审拒绝缺证或超限。未插桩路径和下游编译成本仍需单独分析。 | [runner](../src/runner.cpp)、[review](../src/review.cpp)、[资源预算](resource-budgets.zh.md) | E10、E33、[双平台场景](../tests/resources.py) |
| 516 | 如何比较图像处理的内存成本 | 部分 | 原测试和候选按跟踪窗口比较 `peakIncreaseBytes`。缺少观测时不给出达标结论。`cx bench` 有分位数，并行评审不据一次时长判断性能。 | [runner](../src/runner.cpp)、[review](../src/review.cpp) | E10、E33、[review_scenarios](../tests/review_scenarios.py) |
| 522 | 同一套工程约定覆盖开发、测试和分析 | 部分 | 格式、静态检查、修复、模块筛选、基准、剖析、模糊测试、覆盖率、调试、文档与 `cx doc reference` 都有入口。具体能力依赖平台和外部工具。 | [lint](../src/lint.cpp)、[runner](../src/runner.cpp)、[doc](../src/doc.cpp)、[doc_reference](../src/doc_reference.cpp) | E14、E15、E27、E41、[doc_reference](../tests/doc_reference.py)、[test_selection](../tests/test_selection.py) |
| 536 | 安全策略与诊断 | 部分 | `cx safety`、`cx explain`、严格子集、插桩、诊断位置与受审例外可以组合。有限静态分析和一次动态执行无法证明全部内存安全。 | [strict](../src/strict.cpp)、[safety](../src/safety.cpp)、[diagnostic](../src/diagnostic.cpp) | E15、E42、[diagnostics](../tests/diagnostics.py)、[strict](../tests/strict.py) |
| 546 | 11. 编辑器、智能助手与并行评审 | 部分 | JSON-RPC 与 MCP 默认只读。显式授权的场景预览核对摘要和编辑版本。LSP、DAP 依赖外部工具，编辑器选择任意调用并恢复交互状态还需客户端。 | [service](../src/service.cpp)、[analysis](../src/analysis.cpp)、[preview](../src/preview.cpp) | E12、E48、[evidence_scope](../tests/evidence_scope.py) |
| 560 | 先比较证据，再决定是否应用变更 | 已实现 | `cx change save --scenario` 保存由调用与测试共同组成的基线。并行比较保持判据，拒绝改测试、样本或未授权的配置，`cx change apply` 再核实工作区并复验。 | [review](../src/review.cpp)、[review_scenarios](../src/review_scenarios.cpp)、[snapshot](../src/snapshot.cpp) | E11、E31、[review_scenarios](../tests/review_scenarios.py) |
| 566 | 一次没有胜者的评审 | 部分 | 多个候选都可被拒。测试相对峰值、缺失观测、固定调用和依赖覆盖各自报告。尚无强制轮换设备、隔离时段和汇总所有异构目标的统一评审。 | [review](../src/review.cpp)、[runner](../src/runner.cpp)、[tune](../src/tune.cpp) | E11、E25、E33、[review_scenarios](../tests/review_scenarios.py) |

## 第 12 至 15 章

| 行 | 设计章节 | 状态 | 现有能力与待验证边界 | 实现 | 复查 |
| ---: | --- | --- | --- | --- | --- |
| 589 | 12. 跨平台构建与交付 | 部分 | 构建机与目标、编译与运行、应用与库发布分开。可列出目标不等于目标设备完成验证。 | [cross](../src/cross.cpp)、[sdk](../src/sdk.cpp)、[distribution](../src/distribution.cpp) | E50、E55、E57、[sdk](../tests/sdk.py) |
| 591 | 分开决定版本、优化与运行边界 | 部分 | `cx boundary` 可比较声明了所有权、通道格式的组件边界，`cx tune` 可固定获准策略。任意插件热替换和 ABI 共存仍需项目专门设计。 | [boundary](../src/boundary.cpp)、[tune](../src/tune.cpp) | E25、E30 |
| 603 | 平台是项目模型的一部分 | 部分 | `cx build --all-targets`、Windows GNU、WASI、CUDA 与外部 SDK 有对应路径。没有为所有 macOS、移动、裸机和 GPU 设备提供实机覆盖。 | [cross](../src/cross.cpp)、[windows](../src/windows.cpp)、[wasm](../src/wasm.cpp)、[cuda](../src/cuda.cpp) | E50、E55、E56、[windows](../tests/windows.py)、[wasm](../tests/wasm.py)、[cuda](../tests/cuda.py) |
| 616 | 用相同的场景比较不同后端 | 部分 | `cx tune --approve` 记录审核选择，`cx boundary --since` 比较实现。不同后端缺少同一授权设备池的通用实测与回退验证。 | [tune](../src/tune.cpp)、[boundary](../src/boundary.cpp)、[cuda](../src/cuda.cpp) | E25、E30、[cuda](../tests/cuda.py) |
| 625 | 应用与库分别交付 | 已实现 | `cx pack --smoke` 在独立目录试启应用。库可用 `--consumer` 和 `--run-consumer` 构建及运行新的下游。验证范围限于选定目标、样例和工具链。 | [distribution](../src/distribution.cpp)、[index](../src/index.cpp) | E27、E34、E57、E67 |
| 636 | 13. 团队协作与长期维护 | 部分 | 迁移、样本交接、冻结评审、锁定 CI 和离线包均有实现。团队密钥治理、长期存档策略和广泛设备复验仍依赖部署。 | [migrate](../src/migrate.cpp)、[preview](../src/preview.cpp)、[ci](../src/ci.cpp)、[locked_sources](../src/locked_sources.cpp) | E17、E24、E31、E47、[locked_sources](../tests/locked_sources.py) |
| 640 | 已有 CMake 项目如何迁入 | 部分 | `cx migrate cmake`、Ninja 和 Xmake 有受限翻译，`verify`、`diff`、`apply`、`refresh`、`rollback`、`finalize --check` 分阶段运行。`--preset` 读取受限共享配置并跟踪继承来源，`verify --reference-commands` 只读对照显式 GNU 编译设置，歧义项阻止应用。`install-check` 核对两个已暂存目录与可选清单的路径、字节及执行位。任意脚本、ABI、重定位和安装流程等价性未覆盖。 | [migrate](../src/migrate.cpp)、[migration_ir](../src/migration_ir.cpp)、[transition](../src/transition.cpp)、[migration_reference](../src/migration_reference.cpp)、[presets](../src/cmake_presets.cpp)、[install](../src/migration_install.cpp) | E17、E22、[migration](../tests/migration.py)、[migration_upstream](../tests/migration_upstream.py)、[reference](../tests/migration_reference.py)、[install](../tests/migration_install.py) |
| 648 | 交接一次可重复的发现 | 部分 | 可导出获准样本与观测，用冻结判据和 `cx ci --frozen-id` 核对候选。个人调用记录与变更基线分开，可汇总显式交接的复现率，尚无自动脱敏和执行方身份验证。 | [preview](../src/preview.cpp)、[review_scenarios](../src/review_scenarios.cpp)、[ci](../src/ci.cpp) | E31、E47、[review_scenarios](../tests/review_scenarios.py) |
| 656 | 本地、CI 与离线环境 | 部分 | `cx fetch`、`cx ci --since`、`cx remote` 支持离线材料、报告与远程任务。身份认证和传输保密依靠部署环境，不能仅靠摘要保证。 | [locked_sources](../src/locked_sources.cpp)、[ci](../src/ci.cpp)、[remote](../src/remote.cpp) | E24、E58、[locked_sources](../tests/locked_sources.py) |
| 667 | 信任边界 | 已实现 | 只读查询不执行项目程序。构建工具、远程派工、写入和发布各有显式入口。沙箱按操作系统和执行方式测试，编译不可信源仍需另行隔离。 | [service](../src/service.cpp)、[remote](../src/remote.cpp)、[runner](../src/runner.cpp)、[windows](../src/windows.cpp) | E12、E55、E58、E64、E82、[evidence_scope](../tests/evidence_scope.py) |
| 673 | 升级、兼容与回退 | 部分 | `cx update`、锁定、作用域工具链、迁移回退和审计已有实现。长期版本留存、兼容性承诺和组织级自动回退政策尚待确定。 | [dependencies](../src/dependencies.cpp)、[plan](../src/plan.cpp)、[sdk](../src/sdk.cpp)、[transition](../src/transition.cpp) | E09、E17、E35、E61、E66 |
| 681 | 14. 体验与性能验收 | 部分 | 将功能正确性、追溯范围、反馈耗时和误判分开检查。下列关联提供可复测场景，未运行的硬件和性能组合保持未知。 | [audit](../src/audit.cpp)、[runner](../src/runner.cpp)、[review](../src/review.cpp) | E10、E48、E53、E54、[review_scenarios](../tests/review_scenarios.py) |
| 685 | 以同一份变更验收整条路径 | 部分 | 像素、无关模块失败、重载、峰值限制、并行评审和边界分别有反例。未覆盖通用反射求值回溯及所有目标使用同一获准样本的整链路。 | [preview](../src/preview.cpp)、[review](../src/review.cpp)、[audit](../src/audit.cpp) | E10、E11、E30、E33、E47、E48、E54、[review_scenarios](../tests/review_scenarios.py) |
| 698 | 工程基础的验收 | 部分 | 仓库有从零建项目、锁定离线恢复、分支切换、生成模块、受影响测试和交付的独立用例。只有瘦客户端时仍需准备编译后端和相应 SDK。 | [build](../src/build.cpp)、[locked_sources](../src/locked_sources.cpp)、[sdk](../src/sdk.cpp)、[distribution](../src/distribution.cpp) | E02、E05、E29、E52、E55、E57、E60、[locked_sources](../tests/locked_sources.py) |
| 715 | 两个时间点与三项质量指标 | 部分 | `cx ci --feedback --scenario price` 在同一轮中核对两次观察和完整阶段。`cx ci --feedback-summary batch.json` 按全部交接失败汇总。执行方身份和人工恢复次数由外部记录，不能自动证明独立性。 | [feedback](../src/feedback.cpp)、[ci](../src/ci.cpp)、[范围](feedback.zh.md) | [双检出](../tests/feedback.py)、[Lean 对照](../tests/feedback_formal.py) |
| 723 | 用于解释耗时的内部性能预算 | 部分 | 启动、无变化构建、语义查询、调用及编译复用有分项测量。下方保留目标和计时边界，未测的 p95、内存、远程组合与设备不能用单次样本填补。 | [inputs](../src/inputs.cpp)、[native](../src/native.cpp)、[runner](../src/runner.cpp) | [latency](../tests/latency.py)、[call_latency](../tests/call_latency.py)、[input_reuse](../tests/input_reuse.py) |
| 742 | 15. 仍需评审的设计取舍 | 愿景 | 治理、成本分配、SDK 留存、ABI 共存和研究后端属于待决策问题。已交付的机制只按前文明确范围记录。 | [sdk](../src/sdk.cpp)、[remote](../src/remote.cpp)、[review](../src/review.cpp) | E25、E35、E58 |
| 761 | 实现依赖与承诺边界 | 愿景 | 工程层可以复验已声明输入。逐查询失效、任意常量求值追踪、对象状态延续需要编译器或运行时另行提供证据。 | [analysis](../src/analysis.cpp)、[scenario](../src/scenario.cpp)、[interactive](../src/interactive.cpp) | E20、[interactive](../tests/interactive.py) |

## 附录 A 至 D

| 行 | 设计章节 | 状态 | 现有能力与待验证边界 | 实现 | 复查 |
| ---: | --- | --- | --- | --- | --- |
| 771 | 附录 A 现有工具与选择依据 | 愿景 | 附录比较既有生态，作为背景材料。没有把所有参照实现列为依赖或待克隆产品。 | [environment](../src/environment.cpp)、[sdk](../src/sdk.cpp) | [sdk](../tests/sdk.py) |
| 775 | A.1 按使用场景选择 | 愿景 | 按使用场景选工具的讨论仅作背景。实际选择用 `cx doctor` 与 `cx toolchain` 复查本机。 | [environment](../src/environment.cpp)、[sdk](../src/sdk.cpp) | E35、[sdk](../tests/sdk.py) |
| 788 | A.2 传统工具各自承担了什么 | 部分 | 构建、分析、文档、调试和包管理已共享项目入口。底层格式化器、调试器、语言服务与工作进程仍有各自的可用性要求。 | [commands](../src/commands.cpp)、[service](../src/service.cpp)、[analysis](../src/analysis.cpp) | E12、E14、E15 |
| 802 | 附录 B 从现有方案到原生设计 | 愿景 | 此处说明借鉴来源，用户能力以命令索引和可执行用例为准。 | [main](../src/main.cpp)、[commands](../src/commands.cpp) | E01、E49 |
| 804 | B.1 Bun、uv 与 Cargo 的不同贡献 | 已实现 | 新建、加包、运行和测试都有原生入口，使用 TOML 清单、锁与共享缓存。 | [dependencies](../src/dependencies.cpp)、[plan](../src/plan.cpp)、[cache](../src/cache.cpp) | E01、E07、E18、E21 |
| 818 | B.2 mcpp 距离理想体验的几个具体问题 | 部分 | 模块顺序、增量缓存、包导出和测试入口已有覆盖。跨后端的模块二进制兼容性及完整调试体验仍有差异。 | [build](../src/build.cpp)、[module_cache](../src/module_cache.cpp)、[runner](../src/runner.cpp) | E03、E52、[module_cache](../tests/module_cache.py) |
| 832 | B.3 讨论过但未作为产品前提的做法 | 愿景 | 未采纳的默认方案没有转成强制约束。导入上游包也不会默认运行任意安装脚本。 | [package_registry](../src/package_registry.cpp)、[recipe](../src/recipe.cpp) | E64、E82、E90 |
| 841 | 附录 C 更远期的语言与工具设想 | 愿景 | 新语言研究和当前按工具链探测的能力分开，不能依据标准年份推定某版编译器已实现。 | [features](../src/features.cpp) | E75、E85、E86 |
| 843 | C.1 三个最值得持续关注的方向 | 愿景 | 生成式反射、通用模式匹配、全面生命周期分析未作统一保证。现有检查限于具体提案和安全规则。 | [features](../src/features.cpp)、[strict](../src/strict.cpp) | E85、[strict](../tests/strict.py) |
| 851 | C.2 保留为研究问题的想法 | 愿景 | 变体错误传播、结构化并发观察、交互中任意类型重定义及模块卸载均需独立研究和可验证的后端约束。 | [interactive](../src/interactive.cpp)、[features](../src/features.cpp) | [interactive](../tests/interactive.py)、E85 |
| 864 | C.3 为什么要做能力探测 | 已实现 | `cx capabilities --probe` 支持精确修订、头文件和反例校验。相同输入可查缓存。反例因其他原因报错不算预期拒绝。 | [features](../src/features.cpp) | E75、E76、E77、E85、E86、E87 |
| 870 | 附录 D 命令索引 | 部分 | 下方用实际帮助逐条核对入口。语法沿用当前 CLI，编辑器选中任意表达式并自动保存全部上下文仍需额外集成。 | [main](../src/main.cpp)、[arguments](../src/arguments.cpp)、[service](../src/service.cpp) | E49、[json_contract](../tests/json_contract.py)、[arguments](../tests/arguments.py) |

## 命令索引的核对办法

本次 Linux 帮助目录列出 72 个顶层命令，66 个带命令级 `--json`。`repl`、`debug` 处理交互，`lsp`、`serve`、`mcp`、`dap` 使用各自会话协议。`+preview` 是命令前的选择器。下列每一行都可用 `cx 命令名 --help --json` 核对选项与位置参数。

| 功能 | 已核对的顶层命令 |
| --- | --- |
| 项目及语言 | `new init schema config cppfront eval repl doc` |
| 本机与目标 | `doctor toolchain target capabilities pin wasm cuda` |
| 包和注册表 | `search info show registry index add remove lock update fetch publish pack` |
| 计划与任务 | `plan tree why trace remote worker audit build check clean cache run dev migrate` |
| 质量与验证 | `fmt lint fix safety diagnostics verify ci test bench fuzz coverage profile debug` |
| 调用与评审 | `call scenario change compare boundary tune` |
| 分析和服务 | `ast metadata graph inspect expand query diff lsp explain serve mcp dap` |

几个容易误用的入口需要分别核对。

- 单文件使用 `cx run hello.cpp`。交互会话的 `--with` 引入头文件，项目依赖使用 `--dep`。`cx repl --project` 可加载现有项目。
- 查询包或模块影响用 `cx query affected NAME --cached --require-match --json`。按名称查询语义需要先生成 Clang 索引。新查询可以重建索引，旧记录缺少输入证据时不满足强制匹配。
- 已有两次调用的历史可用 `cx scenario compare`。评审多个修改用 `cx change compare`，需要核验可信标识时使用 `--require-id`。`cx compare` 也支持测试结果基线，核对参数后再选择入口。
- 迁移分为受限提取和后续动作。静态读取 CMake、Ninja、Xmake 和实际授权执行构建的范围不同。详见[迁移手册](../manual/zh/migration.mdx)。

## 用同一次修改复验

在支持模块、兼容 Clang 工作进程和沙箱的构建上，从仓库根目录执行。`tmp` 应指向本机可写的测试目录。首条复查脚本可选地传入 `--design FILE`，逐行匹配设计稿标题和摘要。独立测试加 `--validate` 时需要 Python 的 `jsonschema` 模块。

```bash
python3 tests/design_coverage.py --cx ./build/bin/cx --json
python3 tests/evidence_scope.py --cx ./build/bin/cx --tmp tmp --semantic --validate
python3 tests/review_scenarios.py --cx ./build/bin/cx --tmp tmp --semantic --ci --validate
python3 tests/dependency_trials.py --cx ./build/bin/cx --tmp tmp --validate
python3 tests/json_contract.py --cx ./build/bin/cx --tmp tmp --out tmp/contracts.json --validate
```

本轮复查针对上表的补齐点，运行仓库当时的测试和本地构建。计数来自测试脚本的命令调用和捕获响应，包括预期拒绝。Windows 端保存响应后也交给同一份 [JSON Schema](../schema/automation.schema.json) 校验。

| 检查 | Linux 与 Windows 各自运行 | 需要保持的结果 |
| --- | --- | --- |
| 查询与证据 | 56 次命令，45 份结构化响应 | 头文件改动即使同长度且恢复时间戳仍过期。测试、诊断与索引各自关联旧输入。活跃 WAL 只读已提交事务，缺共享索引时拒绝。 |
| 受信任的调用评审 | 25 次命令，19 份结构化响应 | 入参 1 读取私有样本，原结果 34，期望 42。替换松散样本的候选被拒，新增重载的候选得到 42 并报告改选。常量和运行期结果均保留 5。应用后原测试失败时回滚，完整 CI 再核对标识和覆盖数量。 |
| 依赖候选评审 | 40 次命令，36 份结构化响应 | 对同一组通道值，Git 两个版本输出 42、7，只有前者获准。移走 Git 索引、传递源码和本地归档后仍能离线比较。Homebrew 头文件未进入所选测试时不批准替换。试验只针对宿主环境和本地可复现的注册表。 |

第一项比较方法、过期状态、变化清单和错误码。第二项比较原测试状态、候选资格、写保护、绑定、观测和期望。第三项比较检索提示、依赖身份、传递变化、判据覆盖与最终应用结果。复测时可在一端向 `tests/dependency_trials.py` 传 `--responses FILE`，在另一端传 `--against FILE`。平台、工具链、二进制摘要及时间不要求相同。上述试验在两端分别运行，不能充当跨设备独立交接率的分子。Linux 另核对 132 项命令响应与既有 E03、E10、E11、E12、E15、E31、E33、E46、E48、E53、E55 回归。

## 迁移的真实工程对照

[实战脚本](../tests/migration_upstream.py) 的 `--list` 列出版本、归档名和 SHA-256。脚本只读取已准备好的归档。原系统仅在参考树中求值和构建。CX 在工具搜索路径为空时解释输入，在新目录生成 TOML 并核对源树未改动，然后另行离线构建。

| 主机与输入 | 本次通过 | 对照范围 |
| --- | --- | --- |
| Linux，Xmake v3.1.2 的 libsv 和 LZ4 | 29、9 项 | 14、4 个编译单元，8、1 个目标。libsv 的七个任务逐一比较输出与本地库顺序。LZ4 校验源码排除和独立 C 客户端。 |
| Linux，Ninja v1.12.1 自身 | 16 项 | 29 个编译单元和 2 个目标。核对归档查找、生成头文件字节、选定编译参数、版本、命令展开和模拟构建。 |
| Linux 与 Windows UCRT64，Brotli v1.1.0 | 各 32 项 | 各 32 个编译单元和 4 个目标。比较三份 pkg-config、静态库顺序、宿主数学库、三档二进制压缩往返，以及独立客户端使用上游安装与候选工程两套头文件和库后的行为。 |

这些测试使用选定配置和功能子集。Linux、Windows 还各跑了 13 项 Xmake 任务、20 项 Ninja 归档和 27 项 CMake 链接与文件内容用例。Windows 的 Xmake、Ninja 未运行上述 Linux 上游工程。候选工程本身的安装流程、完整 ABI、所有编译器默认值和任意生成脚本的等价性未验证。

## 性能目标与证据的边界

设计稿的热态目标分别为 CLI 启动小于 10 ms，无变化构建和已缓存依赖核对各小于 30 ms，小范围语义检查小于 100 ms，普通增量编译小于 500 ms，完整进程重启到指定就绪信号小于 1 s。它们是目标。首次下载、首次标准库模块构建、链接、现场恢复和完整验证应分开计时。

历史基准见 [Linux 实测](benchmarks.md)，共享头文件的算法与可重放对照见[增量检查](build-proof.md)。同一轮局部与完整结果可按[反馈说明](feedback.zh.md)重放。性能比较还需控制输入、缓存和负载，分别记录样本量、中位数、p95、峰值内存、缓存大小、实际重编数和未完成原因。单独一次通过、形式证明或一个平台的数字均不能代替另一平台的实测。
