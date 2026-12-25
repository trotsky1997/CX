# CX CLI 用户命令契约（设计稿，尚未实现）

目标是 C++ 的 Cargo/Bun/uv：用户只需掌握项目生命周期，不必学习 CXC 驱动器、平台工具和分析器内部结构。旧功能全部有明确归属，不删除能力。CX 与 CXC 独立发布；CX 管理项目、包、构建和执行，CXC 管理单次编译及编译器内部诊断。

## 研究输入与现状

读取当前 Linux recovery 宿主二进制的 help / JSON catalog 及 `src/main.cpp`、`src/arguments.hpp`、`tests/arguments.py`：现有 84 个命令，build/run/test 帮助分别列出 43/55/55 行选项。Catalog/Command/Field 已统一解析、帮助和机器描述；应在此扩展而不是引入第二套解析器。现有测试约束 JSON 布尔拼写、错误码、参数重复/范围/冲突、协议拒绝包装和双横线边界。

参考：
- [Cargo run](https://doc.rust-lang.org/cargo/commands/cargo-run.html)：项目成员、二进制目标、目标平台互不混淆；双横线之后转交程序；单一默认可执行目标。
- [Bun runtime](https://bun.com/docs/runtime)：极短的运行路径；内置命令与脚本有明确冲突规则。CX 采用短路径，不沿用隐式 PATH 搜索/脚本回退。
- [uv locking and syncing](https://docs.astral.sh/uv/concepts/projects/sync/)：锁定与物化分离；普通运行自动准备项目，受约束运行不可隐式改锁。

## 一级入口（目标）

默认帮助仅呈现以下工作流与分组，不列兼容路径：

- Create: new, init
- Dependencies: add, remove, sync, lock, update, pkg
- Develop: build, check, run, test, fmt, lint, fix, dev
- Deliver: ci, clean
- Tools: toolchain, cache, registry, project, inspect, ide, backend, interop, evidence, tool, migrate, doctor, repl, remote, worker, doc

`cx help`、`cx --help` 展示例程；`cx help --all` 展开全部路径和兼容项；`cx help <path>`、`cx <path> --help` 等价。分组本身无副作用，只展示子命令；保留已有裸分组默认行为时明确显示该行为，不能静默改变语义。全部路径按照功能而非实现文件命名。

## 旧命令至规范路径（84 个根命令全量映射）

此表对旧命令及其剩余参数建立单向映射。现有 positional action 仍保留；后续给 action 独立描述符，不擅自拆除选项、不改变动作默认值。标为同名的路径是规范入口（不是别名）。同名多义的 `inspect`、`toolchain`、`registry`、`dev` 特别处理：已有裸命令的逻辑仍可执行，帮助明确列出默认逻辑并建议显式子命令。

| 旧命令 | 规范路径 | 职责 |
|---|---|---|
| wasm | backend wasm | Wasm 检查/运行/翻译 |
| cppfront | tool cppfront | Cpp2 前端及支持信息 |
| cuda | backend cuda | 设备工具链 |
| clean | clean | 移除项目构建产物（保留锁） |
| cache | cache | 构建缓存操作 |
| new | new | 新建项目 |
| init | init | 初始化当前目录 |
| schema | project schema | manifest schema |
| doctor | doctor | 环境诊断 |
| search | pkg search | 包检索 |
| info | pkg info | 包元数据 |
| show | pkg info | 同义旧入口 |
| registry | registry manage | 仓库管理 |
| index | registry index | metadata 索引 |
| toolchain | toolchain show | 当前编译器/扫描器 |
| target | toolchain target | 平台列表 |
| capabilities | toolchain capabilities | 语言和库能力 |
| pin | toolchain pin | 固定版本 |
| eval | tool eval | 表达式 |
| repl | repl | 交互会话 |
| fmt | fmt | 格式化 |
| publish | pkg publish | 发布 |
| config | project config | 配置 |
| plan | project plan | 无执行计划 |
| tree | pkg tree | 依赖树 |
| why | pkg why | 解释依赖、重编译或耗时 |
| add | add | 声明依赖 |
| remove | remove | 移除声明 |
| lock | lock | 解析并记录工具链 |
| update | update | 更新选定约束内版本 |
| fetch | pkg fetch（旧操作），sync（新物化语义） | sync 是新生命周期，旧 fetch 全量操作暂保留在 pkg fetch（父设计未单列，作为明确例外） |
| pack | pkg pack | 创建分发产物 |
| trace | inspect trace | 单源/模块编译计时 |
| remote | remote | 远端构建请求 |
| worker | worker | 后端 worker 协议 |
| audit | evidence audit | 增量与干净构建比较 |
| build | build | 构建 |
| check | check | 语义检查、不链接应用 |
| lint | lint | 静态检查 |
| fix | fix | 显式修复工作流 |
| safety | inspect safety | 安全策略与证据 |
| diagnostics | inspect diagnostics | 诊断收集 |
| verify | evidence verify | 格式、警告、lint、测试 |
| ci | ci | 锁定的交付流程 |
| test | test | 测试 |
| compare | evidence compare | 用例比较 |
| change | evidence change | 隔离的改动比较 |
| run | run | 构建运行 |
| api | interop api | API 应用、OpenAPI、客户端生成（父设计表未单列，补足实际能力） |
| dev | dev watch | 监听并重跑 |
| debug | dev debug | 应用调试（默认帮助开发进阶项） |
| profile | dev profile | 运行期 profiling |
| boundary | evidence boundary | 编译边界适配器 |
| tune | evidence tune | 后端性能策略 |
| bench | dev bench | 性能测试（默认帮助开发进阶项） |
| fuzz | dev fuzz | fuzz |
| coverage | dev coverage | 测试覆盖率 |
| migrate | migrate | 旧项目迁移 |
| call | evidence call | 调用指定模块表达式 |
| scenario | evidence scenario | 场景 |
| ast | inspect search | 源码结构搜索 |
| metadata | project metadata | 工作区元数据 |
| graph | inspect graph | 模块图 |
| inspect | inspect ast | 编译 AST 事实 |
| expand | inspect preprocess | 预处理 |
| query | inspect query | 编译事实检索 |
| diff | inspect diff | 编译快照差异 |
| lsp | ide lsp | 语言服务 |
| explain | inspect explain | 解释诊断 |
| serve | ide serve | 项目 JSON-RPC |
| mcp | ide mcp | 本地项目查询协议 |
| dap | ide dap | 调试协议 |
| tsp | ide tsp | 类型协议 |
| analyzer | inspect analyzer | 编译器事实 |
| doc | doc | API 文档（默认帮助开发进阶项） |
| catalog | registry catalog | 上游目录 |
| msvc | backend msvc | MSVC 预备信息/构建 |
| tensor | tool tensor | 张量工具 |
| cps | interop cps | 公共包规范 |
| capnp | interop capnp | schema 及代码生成 |
| ipc | interop ipc | IPC 能力 |
| protocol | ide protocol | 组合协议/提供方事实 |
| patterns | project patterns | 配置选择规则 |
| generate | project generate | 项目生成（默认帮助开发进阶项） |

## 语法与选择

`cx [GLOBAL] <path> [OPTIONS] [POSITIONALS] [-- CHILD_ARGS...]`。全局参数（help/version、日志等级、颜色、cwd、机器输出）可在命令路径前后书写；叶节点专用参数不可跨域；解析尊重值边界、重复值和双横线，不以裸字符串搜索替代语法解析。对 `--json` 历史布尔拼写保留；新协议由显式格式选项表达。路径消歧优先规范已知子命令；未识别值按原有 action / positional 规则验证，而非自动运行脚本或 PATH 程序。

- `new app`、`cd app`、`cx run` 默认项目即能完成闭环。
- `cx run hello.cpp -- --verbose` 仅显式文件才为 standalone；后一部分全量原样透传。
- `cx run -p app --bin server -- --port 8080`；`cx run --example demo`（目标能力存在后启用）；多程序且未声明默认时列出候选并报选择错误。
- 包选择 `-p/--package`，`--workspace` 仅能选择多成员的命令；默认当前成员，工作区根使用明确默认成员/列出歧义，不随意运行某个包。
- 架构/ABI 用 `--target`，不是程序名；测试名用 `--filter` / 新的显式测试选择项，不与项目或平台混用。解释入口 `--entry` 仍是独立的高级能力。
- `--profile dev|release|<name>`（新增实现后）；既有 `--release` 是 release 简写。features、jobs、compiler、C++ 模式属于编译选择组；WASI/CUDA 参数归后端组，仅相关路径展示。兼容 launch flags 不删除。
- 建议配置优先级：显式命令行 > CX_ 环境变量 > 项目/工作区设置 > 用户设置 > 内建默认；项目 manifest 约束不能被无意覆盖。配置信息输出附来源；严格模式的启用和实际策略不能悄悄降级。

## 锁与物化

`add/remove` 修改 manifest，成功时同步依赖选择；`lock` 只解析/记录，`update` 显式改变候选版本，`sync` 将锁定输入物化为可构建状态，不等同旧 fetch 的全部子功能。正常 build/run/test 可自动准备，但优先复用现有锁，不因缓存缺失升级依赖；`--locked` 要求锁存在且匹配；`--offline` 只禁止联网，两者可以组合。CI 默认要求已锁定；缺失/不匹配时报错不写锁。既有 `ci --frozen TEXT` 是历史命名证据重放，不可重新解释为锁模式。包查询/帮助不应触发 recipe。发布、生成、修复等修改能力保持显式，不因帮助或错误输入触发。

## 输出、兼容与版本

保留 `cx --help --json` 的 `cx-cli/1`、现有 JSON 各层 schema、错误码和历史 canonical command 字段；新路径以显式新 schema 描述（建议 `cx help --format=json-v2`），包含 path 数组、category、aliases/deprecated、scope、option type/arity/conflicts/requires、output protocol。JSON 模式 stdout 仅约定数据；不将子进程任意文本混入 JSON；用户可选择纯 human/raw 程序输出，机器流需要明确 framing（单结果 JSON vs NDJSON）。协议类 stdout 只承载原协议，不加 banner、进度或 JSON 外壳。human 进度 stderr、结果 stdout，quiet 不隐藏错误，color 自动检测。

不修改兼容命令的数字退出码（现有 104/105/106/107/108/109/114 等）；业务失败与程序返回码也不能被兼容层悄悄改变。新 schema 中明确 domain/error kind/exitCode 及规范路径供 CI 消费。错误建议可包含正确路径；旧别名仅在交互 human 模式一行提示，不污染 JSON/协议/旧测试。移除旧入口需独立发布说明及明确期限，不在本次重构做删除。

## 依赖顺序、验收（未勾选）

| 阶段 | 实现及对应测试，先写全再编译 |
|---|---|
| P0 | path descriptor 与旧名称映射；精简/完整帮助；测试全部路径唯一、无未知映射、group help、aliases 归一、无副作用 |
| P1 | parser/global scopes；legacy 参数测试全通过；未知子命令不回退执行；重复值、option value、--、JSON 布尔、多字节参数 |
| P2 | 项目选择与配置；fixture 含 2 个 workspace 成员、多个 binary、example；歧义不得任意执行、配置来源输出 |
| P3 | lock/sync/update 与 CI；已有锁复用、locked 不可改、offline 缺失失败、CI 不隐式更新 |
| P4 | 协议与新 schema；v1 解析/退出行为不变；标准协议握手；子进程 stdout、NDJSON、错误 framing |
| P5 | 文档/真实 dogfooding；CX 项目使用新命令完成 build/test/CI；迁移工具调用；旧路径仍工作 |

每项完成要求功能实现、相应测试源码、实际跑测通过。以上仅设计，不代表完成。无需 GPU；不做无关验证、基线建立或交叉审查。
