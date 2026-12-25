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

低频按资源/职责分组。Group 自身默认打印帮助，而不是执行隐藏副作用。旧路径不再受理，不设兼容层。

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

- 全局只承担目录、清单、输出、日志和帮助。按规范路径界定位置；`-C/--directory` 切换工作目录，`--manifest-path` 只选择清单，不暗中切 root 或程序 cwd。相互冲突明确报错。无项目时 help/version/capabilities 可运行。配置优先级清晰、可通过实际 effective config 查看来源。
- `-p/--package` 只选包；`--workspace` 选工作区；`--exclude` 只在 workspace 选择有意义；`--bin` 指定 executable target，example 与 test filter 分开；默认选择当前包或 workspace default，歧义列出候选而非猜测。保留现有 entry/list/target 名，迁移需对应语义，不能混淆 interpretable symbol 与 executable。
- `--target` 表示目标 platform/ABI；`--profile dev|release|...` 按现有配置逐步接入，`--release` 合法快捷形式。compiler backend/compile-device/runtime/safety 来自工具链/manifest 或显式 advanced flags，互不代替。不能以共享实现为由公开旧别名。
- `--` 后的 token 原样交给目标程序/测试 runner/外部工具，`--json`、`--help`、`--target` 不可被上层偷走。带值的选项也按声明消耗（即使值长得像另一个 option）。
- 依赖：add/remove 修改声明；lock 求解；fetch 填缓存；sync 物化依赖；build/run 默认按当前明确项目策略准备缺少的锁/依赖并编译，不暗中运行生成器或下载来源未经授权的工具。`--locked` 只允许已有兼容锁、不改锁；`--offline` 只使用本地资料、缺缓存明确拒绝，两个可组合。**保留原 ci --frozen 证据字段，绝不改义。** 自动锁/同步策略逐条实现和测试，不将预期语义冒充当前产品。
- 目录与缓存：`clean` 仅该选择的产物，cache 删除必须明确 `cx cache clean`，缓存、离线包与安装 SDK 生命周期分别显示；不要把性能/Strict 承诺建立在关闭正确性或清空缓存上。

## 5. 一套命令规格驱动人和 Agent

Catalog/Command/Field 是规范路径、参数与帮助的共同来源。旧拼写仅用于迁移对照；不得分派。重名裸组只打印组帮助，未知子命令拒绝。CLI 机器发现只有 cx-cli/2，不再提供 cx-cli/1。

## 迁移顺序与验收

1. 移除旧路由与裸组默认动作。空目录内执行规范路径并验证旧路径报错；`--` 后原样透传。
2. 统一项目与工作区选择，独立测试锁、缓存、物化与失败不修改行为。
3. 迁移仓库测试、CI 与用户文档；用新 CX 在 CX 项目中构建和测试，不用历史 seed 代替。
4. 对照[详细命令合同](cli-command-contract.zh.md)逐项验收。先实现、测试源码、文档草稿，再实际跑测；联合结果不完整时不勾父项。
