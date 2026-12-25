# CX CLI 重新设计：项目、包、工具链是一致的用户工作流

2026-12-25，适用 milestone/0.1.0-m1 的功能迁移与未来稳定公开接口。**这是设计与分期交付合同，不是已经实现的命令说明。** CXC 编译器的低层 CLI 规范在 CXC 仓库单独维护。

## 1. 为什么需要重新设计

实际本地新 host `cx --help` 显示约 84 个顶层子命令；build/run/test 帮助分别约 43/55/55 行选项。顶层混合了用户动作（new、build、run）、组件名字（cuda、capnp、msvc、tsp、tensor）、协议服务、诊断编译细节、发布证据和缓存机制。用户写一个普通 C++ 程序，也必须看到 WASI guest 参数、CUDA 调度选项、证据导出等；info/show 别名同时被推荐。CXC 还出现主输出、编译事实报告、解释器参数和 --json 语义混在一起的问题。

CX 的成功指标不是命令数最少或一切自动执行，而是用户能凭常识猜到唯一的入口，日常帮助不展示实现细节；复杂能力仍可明确发现、机器调用和自动化。安全、Strict、可复现锁及真实产品功能不因 UX 改变而削弱。

## 2. 一手资料结论

| 参考 | 可迁移设计 | 不该直接照搬 |
|---|---|---|
| [Cargo 命令树](https://doc.rust-lang.org/cargo/commands/cargo.html)、[build](https://doc.rust-lang.org/cargo/commands/cargo-build.html)、[run](https://doc.rust-lang.org/cargo/commands/cargo-run.html)、[test](https://doc.rust-lang.org/cargo/commands/cargo-test.html) | 以项目为中心：init/new、add、build/check/run/test、package selector；run 的 `--` 是程序参数边界；build 和 package/发布分离 | C++ 工作区有多个 ABI/SDK/模块接口，不能把 Rust target 三元组、Feature 或 crate 语义原样搬来；构建也不能自动改变用户已锁版本 |
| [uv CLI](https://docs.astral.sh/uv/reference/cli/)、[项目与锁同步](https://docs.astral.sh/uv/concepts/projects/sync/)、[隔离工具](https://docs.astral.sh/uv/concepts/tools/) | 清晰的动作副作用：add/remove 改声明，lock 解依赖并记录，sync 让本地物化状态跟锁一致，run 准备依赖后执行；低频功能按 tool/cache 等资源分组；--project 和 --directory 区分 | uv build 是 Python 分发包生产，CX build 应是编译；uv frozen 是跳过新鲜度检查，Cargo frozen 表示 locked+offline；不能沿用同名不同义。现有 CX ci --frozen 已用于命名证据变化，不能重定义 |
| [Bun runtime](https://bun.sh/docs/runtime)、[init](https://bun.sh/docs/runtime/templating/init)、[install](https://bun.sh/docs/pm/cli/install)、[test](https://bun.sh/docs/test) | 最短新建→执行、文件直接运行统一到显式 run、依赖安装和测试具有自然默认值、尽量少启动进程 | Bun 内置命令与脚本同名时内置优先；CX 不把拼错的子命令自动当脚本、任意 shell 或 PATH 程序运行。不复制 npm install/global 的模糊语义 |
| [Cargo 外部工具协议](https://doc.rust-lang.org/cargo/reference/external-tools.html)、[rustc 参数](https://doc.rust-lang.org/rustc/command-line-arguments.html) | 高层编排与低层编译器分离；项目 metadata、构建事件流和终端诊断分别定义结构 | 不假定 CXC 是 rustc 的等价实现，不把 CXC 目标标志变成包管理选项；不能复用已有协议名称却重定义对象 |

判断：**Cargo 的项目工作流 + uv 的资源与状态分组 + Bun 的短操作路径**。C++ 特有的安装 SDK、target ABI、CPS 和 native modules 保留，放到正确层次而不是让所有细节挤到顶层。

## 3. 公开命令树与职责

首屏呈现高频动作和一页例子，不列出所有协议和内部组件。普通用户使用 CX；CXC 是可独立使用的底层编译器，不参与工作区求解或下载。

```text
cx new <directory>        新建项目；已存在非空目录明确拒绝或用 init
cx init [directory]      初始化现有项目（不静默覆盖）
cx add <dependency>      修改声明，按显式策略解析
cx remove <dependency>   移除声明及相关锁记录
cx update [dependency]   请求重新考虑已锁版本
cx lock                  求解并写入锁文件，不编译
cx sync                  按锁物化本地依赖/SDK（新能力，分阶段实现）
cx build                 编译、链接选中的项目目标
cx check                 仅语义/必要模块检查，不链接可执行产物
cx run [file]            构建并运行选定程序，或明确路径的单文件
cx test                  构建并运行测试；报告测试真实执行结果
cx fmt                   格式化指定/默认项目源码，预览/--check 语义明确
cx lint                  静态分析；不自动应用修改
cx fix                   明确预览修复，只有 --apply 才写
cx doc                   文档生成与语义 reference
cx clean                 当前选择的生成产物，不删除锁或全局缓存
cx ci                    明确的 CI 组合动作和报告
cx doctor                环境缺件及工具链可用性
cx repl                  明确 C++ 有界交互能力
```

低频按资源/职责分组。Group 自身默认打印帮助，而不是执行隐藏副作用。已有常见单词可以保留兼容入口，但不可两套路线都作为推荐。

| Canonical namespace | 任务及旧命令迁移 |
|---|---|
| `cx pkg search/info/tree/why/pack/publish` | search、info/show、tree、why、pack、publish；pak 包指代明确；search/information 读，pack 不等于 build，publish 外部写入明确确认 |
| `cx registry <manage|index|catalog>` | registry、index、catalog 现有完整动作；local collect/import/publish/sync/query 按各自副作用，不能让 metadata-only 冒充可下载/可编译 |
| `cx toolchain <show|list|pin|target|capabilities|sdk>` | toolchain、target、capabilities、pin；SDK/目标选取和用户包管理隔离。新增 install/remove SDK 或工具只有实际能力与权限合同齐全才注册 |
| `cx project <config|schema|plan|metadata|generate|patterns>` | config、schema、plan、metadata、generate、patterns；plan 只读，generate 明确 plan/run，metadata 为工具消费 |
| `cx inspect <graph|ast|preprocess|query|diff|trace|diagnostics|explain|safety>` | graph、编译器 inspect→inspect ast、expand→preprocess、query、diff、trace、diagnostics、explain、safety；源代码结构搜索 ast-grep 固定 `inspect search`，编译 AST 与源重写不是同一入口 |
| `cx dev <watch|debug|profile|bench|fuzz|coverage>` | dev 旧行为→watch，debug/profile/bench/fuzz/coverage；已有 `cx dev` 仍按旧契约，canonical 帮助明确，benchmark/coverage不暗中添加编译 flags |
| `cx ide <lsp|tsp|dap|mcp|protocol>` | lsp/tsp/dap/mcp/serve/protocol；stdio 与明确本地 IPC 选项分别记录协议，不输出人类 banner |
| `cx backend <wasm|cuda|msvc>` | wasm/cuda/msvc 的独立检查、工具链目标实验和编译器路由；不是普通项目默认入口 |
| `cx interop <cps|capnp|ipc>` | CPS 读/解析/导出/安装、Capnp Schema、IPC 能力，彼此语义不混 |
| `cx migrate <cmake|ninja|xmake>` | 项目迁移的 onboarding 入口；按 plan/emit/明确 apply/verify 的实际副作用，不擅自改原工程 |
| `cx tool <run|tensor|cppfront|eval>` | 工具专用入口；现有 tensor/cppfront/eval 必须保留准确行为；`tool run` 如果用户工具隔离尚不支持，P2 完整实现后再开放，不猜 PATH |
| `cx evidence <verify|audit|compare|change|scenario|boundary|tune|call>` | 现有高级证据功能、实验、调用；新帮助标明高级/experimental，普通构建不默认走 baseline/审查流程 |
| `cx remote ...` / `cx worker ...` | 显式远端执行与 worker 服务，默认本地，始终保留相同权限限制、不会由普通 run 隐式启动 |

不设凭字符串猜测的快捷命令。当 `cx run hello.cpp` 使用路径时，只对明确本地 C/C++/Cpp2，发生任务/目标重名必须明确 `--bin` 或后续 `cx task run NAME`（只有真正任务模型和脚本权限实现后才添加）。用户可用 `cx help`、`cx help --all`、`cx <group> --help`、`cx <group> <command> --help`，不需要猜内部组件。

## 4. 参数分层与选择语义

```bash
cx build -p app --target linux-x64 --release
cx run -p app --bin server -- --port 8080 --json
cx test --workspace --filter parser -- --suite quick
cx -C ./examples/small build --locked
cx --manifest-path ./library/cx.toml check
cx pkg info fmt --json
cx ide lsp --stdio
cx backend cuda doctor
```

例子是规格，不承诺尚未支持的参数或 group 已运行。规范如下：

- 全局只承担目录、清单、输出、日志和帮助。保留现有位置兼容；`-C/--directory` 切换工作目录，`--manifest-path` 只选择清单，不暗中切 root 或程序 cwd。相互冲突明确报错。无项目时 help/version/capabilities 可运行。配置优先级清晰、可通过实际 effective config 查看来源。
- `-p/--package` 只选包；`--workspace` 选工作区；`--exclude` 只在 workspace 选择有意义；`--bin` 指定 executable target，example 与 test filter 分开；默认选择当前包或 workspace default，歧义列出候选而非猜测。保留现有 entry/list/target 名，迁移需对应语义，不能混淆 interpretable symbol 与 executable。
- `--target` 表示目标 platform/ABI；`--profile dev|release|...` 按现有配置逐步接入，`--release` 合法快捷形式。compiler backend/compile-device/runtime/safety 来自工具链/manifest 或显式 advanced flags，互不代替。CLI 仅在已有底层行为真正相同才建立兼容别名。
- `--` 后的 token 原样交给目标程序/测试 runner/外部工具，`--json`、`--help`、`--target` 不可被上层偷走。带值的选项也按声明消耗（即使值长得像另一个 option）。
- 依赖：add/remove 修改声明；lock 求解；fetch 填缓存；sync 物化依赖；build/run 默认按当前明确项目策略准备缺少的锁/依赖并编译，不暗中运行生成器或下载来源未经授权的工具。`--locked` 只允许已有兼容锁、不改锁；`--offline` 只使用本地资料、缺缓存明确拒绝，两个可组合。**保留原 ci --frozen 证据字段，绝不改义。** 自动锁/同步策略逐条实现和测试，不将预期语义冒充当前产品。
- 目录与缓存：`clean` 仅该选择的产物，cache 删除必须明确 `cx cache clean`，缓存、离线包与安装 SDK 生命周期分别显示；不要把性能/Strict 承诺建立在关闭正确性或清空缓存上。

## 5. 一套命令规格驱动人和 Agent

已有 src/arguments.hpp 的 Field/Command/Catalog 是真实起点；扩展而不是重写所有 handler。增加 canonical path、legacy aliases、group、scope、output kind、effects、visibility、deprecation/subcommand arity。旧 path 与新 path 都规范化到唯一 typed Invocation/Options，原 handler 只接解析后的字段，不在各命令再次 parsing。父子路径最长匹配仅限声明的子命令；旧 bare group（如 dev/inspect）保留旧行为并提供明确帮助，不用 group 名覆盖旧执行含义。

帮助：首屏日常动词+分组入口，完整帮助列出所有功能并标记实验/弃用，命令层逐步展示高级参数；alias 不在默认列表重复出现。现有 cx-cli/1 机器清单保持兼容，引入显式版本的 cx-cli/2 描述命令路径、参数类型/互斥/默认及输出协议，生成 help/completions/reference/CLI tests 的同一注册源。不能修改旧 JSON 字段意义；新路径在协商兼容后复用 handler 结果。 
输出边界：终端人类文本，日志/progress stderr；`--json` 保留每个现有结果 schema 与 exit code，单结果一个 JSON document，构建事件流另有显式格式，LSP/MCP/DAP/TSP 纯协议 stdio。运行的子进程退出状态按现有契约，raw stdout 不被框架污染；JSON 捕获是明确的 cx-process/1 等模式，不能混杂。出错在无副作用时尽早拒绝，旧退出码和错误结构保持，未来版本单独文档化。不增加无关 validation、hash audit 或性能 baseline。

## 6. 迁移顺序与验收（不影响当前构建）

用户已批准以 [详细命令合同](cli-command-contract.zh.md) 的 84 旧入口映射、作用域、副作用、兼容及 P0–P5 验收作为正式开发规范。

1. P0 同一 Catalog/Invocation 支持 canonical path 与 existing action，保留旧命令、能力、JSON/exit，写帮助/解析/参数值/-- 边界/错误用例。首屏重组和完整帮助。先实现与对应测试源码，实际新 CX 通过才勾选。
2. P0 高频路径 new/init/add/build/check/run/test/fmt/lint/ci 统一选择规则与真实 user fixture；先实际新 CX 自举、真实 CLI/dogfood CI，不以 mock/metadata 通过冒充构建。
3. P1 pkg/toolchain/cache/project/inspect/ide/dev 迁移到明确 group；锁/离线策略与 sync 真实实现及不改锁、不联网、错误回滚测试；逐组旧路径兼容到相同 handler。安全边界、native/hosted/Strict、CPS/Windows GPU 实测不省略。
4. P1 interop/backend/evidence/worker；明确实验能力和用户授权，维持纯协议输出、结构化诊断、stream/capture。实际旧 CLI 使用者和 CI 逐条迁移，不静默改变 lock/runtime/ABI。
5. P2 从注册表生成 help/completion/reference、machine manifest v2、迁移文档、release notes；显式兼容期限，旧命令只在确认兼容和版本政策后停用。旧脚本保持透传、状态与语义；不为了精简删除实际已实现功能。

验收样例：空目录帮助、未知路径无执行、明确路径 run、多人/多工作区 package/bin 歧义拒绝、程序参数 `-- --json --help` 字节保持、古老 legacy 命令同真实结果、CI 锁过期不改写、离线缺缓存拒绝、正常联网锁定可补材料、format/check 不误改源码、纯协议首字节即协议、每条 canonical 路由产生实际测试结果。已就绪源码不是已完成；全量 parent 只有实际联合符合才勾选。
