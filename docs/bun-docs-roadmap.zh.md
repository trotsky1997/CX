# CX / CXC 文档、手册、教程和 API 参考网站：研究与交付规范

2026-12-25；milestone/0.1.0-m1；设计研究与分期实施计划，不是已实现功能或已发布站点清单。两仓分开维护，通过明确互链组成 C++ 工具链体验。

## 一手研究：为什么 Bun 文档好用

| 官方样本 | 观察 | CX / CXC 的落地方式 |
|---|---|---|
| [Bun Docs](https://bun.com/docs) | 全站入口 Docs / Guides / Reference，内部按产品职责呈现；首页解释工具链并提供安装及快速入门 | 用户先完成简单开发循环，再进入包、构建、测试、工具、平台；CXC 保持编译器职责。 |
| [Quickstart](https://bun.com/docs/quickstart) | 以完整小应用组织编号步骤、路径、终端代码和可观察结果，逐渐引入依赖 | CX 第一个可运行 C++ 文件 → 项目 → 依赖/测试/构建，CXC 最小编译→plan→emit；实际输出来自小型本地测试。 |
| [Guides](https://bun.com/guides) 与 [HTTP server guide](https://bun.com/guides/http/simple) | 可按具体目标快速找到短教程，按网络、系统、项目/依赖、测试、生态等主题归类 | 每页解决一件事，列适用环境、必要代码/命令、预期结果、错误条件及相关手册/参考；先完成用户能实际运行的现有功能。 |
| [Package manager install](https://bun.com/docs/pm/cli/install) 与 [Test runner](https://bun.com/docs/test) | 单命令/能力设语义标题，最小示例后逐步展示参数、状态、兼容和 CI | 对应 CX 的 add/remove/lock/update/fetch/sync、build/check/run/test；行为尚未交付或仅 preview 必须显式标注，不复制 Bun 的依赖语义。 |
| [Bun API Reference](https://bun.com/reference) | 从对外 TypeScript 定义生成，按模块分类，支持符号级查找；手册示例链接定义 | CX 从真实公开 C++ 声明与模块出口生成 symbol index；CXC 从 driver descriptor、实际事实 schema、公开 LowIR/运行时接口生成 reference。不要人工维护 N 份不同签名或复制 Bun 文案/品牌资产。 |

研究结论：文档是产品界面的一部分。模仿 Bun 的信息架构、可操作性和从真实类型生成参考，而非照搬配色、术语、代码、性能数字或将 JS API 硬映射到 C++。网站应快速、可读、能搜索、支持移动端、键盘和中英文；维护现有 GitHub Pages URL 与 Mintlify 来源，不新造并行内容系统。

## 现状与单一事实来源

- CX/CXC 已各有 `manual/docs.json`（英语与简体中文）、MDX、`site/build.mjs` 静态 Pages renderer、搜索和主页。保留既有链接、安装/版本入口、内容与兼容性说明。现有 `docs/` 同时包含内部工程记录和可迁移的用户技术说明，未经整理不要全部混入公开手册。
- 真实 CX `doc --help` 已列 `doc reference SYMBOL`、`--api`、`--out`、`--test`、`--private` 等；设计将公开声明/模块输出和实际 `api.json` 作为 API 入口。`cx project schema --json` 与 CLI `cx-cli/1` 已有实际路由测试；显式 v2 仍需功能和回归后接入。不能用帮助文本证明 API 语义，必须由生成结果/真实使用测试验收。
- CXC 独立 driver：传统编译参数、实际通过的 `plan`/`emit`/`interpret` 和编译设备/ABI/语言能力。已验证的 native 子范围、hosted 范围、解释/REPL、Strict 状态必须区分；不把待支持的 SDK 或所有 C++23/26/29 当完成。

## 四条入口及页面分工

| 导航 | 读者任务 | CX 页面族 | CXC 页面族 |
|---|---|---|---|
| Docs / 文档手册 | 理解概念和开发工作流 | 安装与 Quickstart、项目和 workspace、包与锁、编译/运行/测试、fmt/lint/CI、IDE、平台、Strict、迁移 | 安装与 Quickstart、driver、标准/语言模式、预处理/编译/链接、模块、ABI/runtime、Strict、设备、bootstrap |
| Guides / 教程 | 解决一个具体任务 | 单文件、创建项目、添加本地依赖、native test、跨平台/CPS/Capnp、项目迁移、配置、基础 Core/HTTP/IPC/API 示例（仅实际可运行部分） | 编译运行小程序、plan 目标/后端、emit AST/LowIR、解释参数、模块/对象链接、诊断、集成 CX/CMake 等（仅真实支持） |
| API Reference / API 参考 | 精确查找符号、签名、契约 | `cx.core`/`cx.fs`/`cx.async`/`cx.net`/`cx.http`/`cx.ipc`/`cx.api`/`cx.model`/公开模块及实际导出符号、重载；另外 CLI/manifest/lock/报告 schema | driver/选项、公开 module/ABI/runtime 函数签名与 LowIR/compile/link/editor facts schemas；复杂内部类型仅作为明确 developer reference |
| Project / 项目 | 下载、迁移、发布与贡献 | 版本选择、安装、GitHub、真实 changelog、roadmap、CI、许可证 | 独立 SDK/driver/releases、上游关系、构建/贡献和测试边界 |

每篇短指南使用「目标、适用版本/平台、前置条件、最小步骤、预期真实结果、常见失败、下一步」结构。手册说明行为、默认值、配置优先级、区别与边界。符号条目显示模块/命名空间、完全限定名、符号类别、声明/重载签名、参数与返回/错误/生命周期/线程与 Strict 约束、最小完整实例、运行支持范围、源码位置。未生成的签名不得凭空写；内部/private、实验、未支持项目不混入稳定 API 入口。稳定 anchor 可对重载消歧；中英页面 URL 成对、相同事实、语言切换保持当前位置，英文标题可检索。

## 工程实现和真实验收顺序（05A/05B）

1. **P0 05A：信息架构**。保留旧 MDX 路径和链接；按 Docs / Guides / Reference 清晰分区双语目录，首页提供具体任务卡片与当前真实安装/preview 版本。首次上手与教程小项目均写入 CI 可执行 fixture；真实新 CX/CXC 在明确目标环境编译/运行，保存结果。未通过只标待验证，不宣传可用。
2. **P0 05B：静态站体验**。继续使用两仓现有 Mintlify 内容和 Pages renderer；分区导航、当前页、页内 TOC、键盘/移动版、搜索（标题、正文、命令、符号）、代码复制、相对链接、语言切换和安装/发布路径。站点实际本地构建/启动并在实际页面/代表性互动测试通过后勾选；不发布未授权站点。保留现有 URL 与链接。
3. **P1 05A/01A/15A：CLI/配置 reference**。从实际注册表和已支持的 Field/命令路径生成帮助与 reference，旧机器描述保留；JSON Schema 渲染为字段/约束/例子，不让字段说明脱离 schema。CXC driver 及事实协议精确版本与选项作用域；只展示当前已实现的 mode/平台。实际 schema/reference consumer 和新旧真实命令测试通过。
4. **P1 05A/33A/18A/29/32：API Reference 网站**。使用真实 `cx doc` 输出的公开 C++ declaration/export/typed facts，生成 module→namespace→symbol/overload 的 index 和 declaration details。先选已验证 `cx.core`、`cx.http` 或小型 native 模块的真实公开接口建立生成/查询/链接完整切片，随后所有公开包；缺事实显示未知，不用正则猜 C++ 类型、重载或 ABI。CXC 从真实 driver/LowIR/schema 与公开 runtime declarations 生成自己的 reference。symbol index/search/链接冲突、private 排除、重载消歧、版本/平台标签、实际可运行 examples 的回归必须通过。只在 `--private` 明确请求时展示开发者私有符号。
5. **P2 05B/04B：可执行文档 CI**。每个示例具有实际文件/测试映射以及命令、输出/退出状态、版本、平台；CX 自己的 example workspace 由 CX build/run/test（可用时 `cx doc --test`）。CXC 用真实 compiler、link、interpret fixture。Docs source、配置/CLI/API 生成、站点 build 和实际链接/导航/搜索/代码复制/移动交互作为相关功能测试。不可用的 SDK/Windows/GPU 明确 pending，GPU 只在确有文档例子必须用设备时省用。不要用 mock 或生成文本代替实际编译执行。
6. **P2 05A/05B/04B：发布版本文档**。preview/stable 明确真实资产和对应 API，保留旧历史页地址；文档部署须另行授权，先交本地预览和可恢复补丁。按实际发布结果更新，不外推编译速度/兼容数据，不验证哈希或做无关基线/审查。

**完成条件：** 设计调研小项可以记录已完成；每个网站/生成器/教程功能勾选必须有实现、对应测试源码和实际运行通过，整个阶段需要各必要分项和真实联合验收全部通过。两仓各自维护页面和测试，在 CX 中使用 CX dogfooding。用户要求 64 个活动，无需新增活动，05A 负责内容/参考生成，05B 负责站点和可执行教程交付，并与相关产品线按真实接口解锁。
