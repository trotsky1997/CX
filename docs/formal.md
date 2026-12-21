# CX Formal · 项目证明与源码核查

[路线图 17](../ROADMAP.md) · [检查报告 Schema](formal/check.schema.json) · [示例报告](formal/check.example.json) · [Linux x64 本机实测记录](formal/linux-x64.json)

`cx formal` 在本地检查用户项目中的 Lean 4 证明。普通 `cx build` 和 `cx test` 不启动 Lean。只要包启用了 `[formal]`，`cx change` 也会检查受保护的规格和证明。

宿主需要 Python 3.11+。本次在 Linux x64 使用 Python 3.12、Lean 4.19.0、Lake 和托管 CXC 做了验证。原生 Windows x64 仍需重放。Linux 还需要 util-linux 的 `prlimit`。检查命令由 CX 启动 [Python 适配器](../support/formal/main.py) 和 [Lean 检查器](../support/formal/Checker.lean)。基础 SDK 无需内置 Lean 或 Python。如果运行环境隔离了宿主程序，需要让该环境能访问上述可选工具。

## 从一个可复查的定理开始

开发者维护一份规格，证明作者或 Agent 提交证明。评审者关心三个独立问题。

1. Lean 接受的定理是否恰好是评审过的命题？
2. 哪个构建实例与这个定理有关？从 C++ 到模型的哪一步经过了核查？
3. 当前结论能否用于某一处代码变换？还需要哪些假设？

从空目录或已存在的 CX 包开始。将 `CX_LEAN_HOME` 指向已解压的 Lean 发行目录，其中包括 `bin/lean` 和 `bin/lake`。也可以传 `--toolchain DIR`。如果 Python 不在 PATH 中，可用 `CX_FORMAL_PYTHON` 指定绝对路径。

```sh
export CX_LEAN_HOME=/opt/lean-4.19.0-linux
cx formal init --dry-run
cx formal init
cx formal restore --offline --locked
cx formal check --locked --offline --json --out baseline.json
cx formal audit --json
cx formal explain add.bound
cx formal coverage --json
cx formal check --baseline baseline.json --fresh
```

`--out` 接受一个尚不存在的 JSON 文件。受保护的全量报告可作为 `--baseline`，请放在候选不可修改的位置。对比时允许修改证明体，拒绝换掉义务、规格、依赖、策略、适配器或已评审的源码绑定。`--id` 产生的子集报告不能充当基线。

`init` 在所选包生成以下文件。已存在的 Lake 工程可显式指定目录，先预览差异，有冲突则停止。项目文件和锁文件入库，`.cx/formal/` 只存可重建的本地产物。

```text
cx.toml
formal/
  lean-toolchain
  lakefile.toml
  lake-manifest.json
  obligations.toml
  Spec.lean
  Proofs.lean
  formal.lock
```

```toml
# cx.toml
[formal]
directory = "formal"
manifest = "obligations.toml"
```

```toml
# formal/obligations.toml
version = 1

[policy]
allowed_axioms = ["propext", "Classical.choice", "Quot.sound"]
timeout_seconds = 120
jobs = 2

[[obligation]]
id = "add.bound"
statement = "Spec.addBound"
theorem = "Proofs.addBound"
minimum = "model"
```

```lean
-- Spec.lean
namespace Spec
def satAdd (a b : Nat) : Nat := min (a + b) 255
def addBound : Prop := ∀ a b : Nat, satAdd a b ≤ 255
end Spec
```

```lean
-- Proofs.lean
import Spec
namespace Proofs
theorem addBound : Spec.addBound := by
  intro a b
  exact Nat.min_le_right _ _
end Proofs
```

这个示例已用 Lean 4.19 重放。它只证明自然数模型的上界。即便把实现改成常数零，上界仍成立。要表达饱和加法的功能正确性，需要另列与数学规格相等的义务，同时验证实际程序的整数提升和截断。评审时应保留这个“错误实现仍满足弱规格”的负例。

要追踪 C++，在同一条义务下增加绑定，并将 `minimum` 改为 `bound`。以下路径相对包根目录。

```toml
[obligation.binding]
target = "math"
source = "src/math.cpp"
symbol = "math::sat_add(unsigned char, unsigned char)"
```

将 `math` 换成包名或已声明的目标名。把[示例文件](../examples/formal/sat_add.cpp)放到 `src/math.cpp`，将该条 `minimum` 改为 `"bound"`。审阅后执行 `cx formal lock --review-bindings`，提交 `formal/bindings.lock` 与 `formal/formal.lock`。常规 `lock` 不会自动批准源码变更。源码检查默认从 CX 安装目录的 `lib/cxc/bin` 查找托管 CXC，也可指定 `--cxc PATH`。

如需检查功能正确性，在绑定中加入 `spec = "sat_add_u8"`，先执行 `cx formal lock` 和 `cx formal extract --id add.bound --json`。检查 `ir.leanStatement` 中的输入范围、提升、窄化与饱和加法规格。独立写出匹配的 `Spec` 和证明，再将等级改成 `source` 并重新审阅。仅有上界证明会停在 `bound`。[完整用例](../tests/formal_source.py) 同时展示严格匹配与弱命题被拒绝。

## 命令与可观察行为

`cx formal` 等价于 `cx formal check`。与 CX 一样，通过 `--help --json` 发现实际可用命令。未安装可选组件时帮助仍可用。

| 子命令 | 输入与行为 | 路线图 |
| --- | --- | --- |
| `init [--dry-run]` | 采用已安装且版本匹配的工具，生成最小工程，重复执行无变化 | 17.1 |
| `lock` / `restore` | 显式解析并更新锁，或只按锁恢复本地依赖 | 17.1 |
| `check [--id ID] [--fresh]` | 默认检查所选包的全部义务。可重复指定 ID。强制重放时忽略证明缓存并用干净构建目录 | 17.2–3 |
| `audit` | 重查当前输入、声明类型、允许的公理及依赖来源，列出可信组件。只读，证据缺失时失败 | 17.2 |
| `explain ID` / `coverage` | 展示失败位置、失效输入或未覆盖的实体与路径 | 17.3、17.9 |
| `extract --id ID` | 导出有类型的中间表示、路径条件、源码位置和待证命题 | 17.4 |
| `prove` / `search` / `counterexample` | 指定单项 ID 和预算，生成候选证明、引理或可重放输入 | 17.5 |
| `equivalence` / `optimize` | 固定原实现，校验候选后按目标机器实测排序 | 17.7 |

工作区使用 `-p` 或显式 `--workspace`。多包中未选定包时要求消歧。ID 在包内唯一，仅允许 ASCII 字母、数字、点、下划线和短横线。选择不存在的 ID、重复声明、空集合都返回配置错误。仅检查选定 ID 的成功结果不能替代全量门禁。

### 安装与离线使用

- `init` 在没有可用 Lean 时生成 `pending` 锁。安装匹配的工具后运行 `cx formal lock --toolchain DIR`。`lock` 记录安装版本、平台以及 Lean、Lake、共享库与基础模块摘要。安装路径单独保存在本机。检查期间没有隐式下载和 PATH 回退。
- `restore --offline` 按锁核查本地安装和已有源码，汇总缺失或损坏的输入。缺件须从原始来源补齐。恢复不会下载工具链或修改锁。日常检查也只读锁。
- 用声明式 `lakefile.toml` 维护依赖。`[[require]]` 只接受 `name` 和工作区内的相对 `path`。例如在 `formal/lakefile.toml` 增加下面的条目，让两个包复用同一份引理。锁记录来源目录、版本、传递关系和源码摘要。重名不同源、依赖环、模块覆盖及不匹配的 Lean 版本会失败。`lakefile.lean`、远程依赖和任意 Lake 构建脚本不在支持范围内。

```toml
[[require]]
name = "Shared"
path = "../../shared"
```

上述路径适用于 `workspace/app/formal` 和 `workspace/shared` 的布局。工作区根清单需要将 `app` 声明为成员。单包内同级的 `formal` 和 `shared` 应使用 `../shared`。参见[本地依赖测试](../tests/formal_project.py)。

## 判定流程与可信边界

1. 在运行候选代码前固定项目、规格及其传递定义、预期声明、选择集合、策略、依赖、工具链和构建输入。规格模块不得导入候选证明。自动化调用可用受保护基线核对策略和预期命题。改变规格需要单独评审。
2. 在临时目录根据锁定的本地模块和导入顺序逐个调用 Lean。只允许 Init、Std 及已收集的本地源码。受信检查器从固定环境中读取实际声明，验证目标为定理，且类型在该环境中与固定命题定义相等。仅接受闭合的命名 Prop，参数通过显式全称量化表示。
3. 对预期命题和证明项求传递依赖闭包。拒绝 `sorryAx`、新增未授权公理、未经批准的原生求值捷径和无法审计的依赖。列出实际使用的公理，包括依赖包引入的公理。禁止通过搜索源文件字符串代替环境检查。
4. 受信检查进程从固定基础环境重放新增声明，禁止载入候选原生插件和直接信任候选生成的 `.olean`。无法重放或枚举依赖时标为 `unsupported`。可信基包括 Lean 内核、固定基础环境、重放器、CX 输入采集与宿主执行环境。首版不声称抵抗恶意宿主。
5. 在发布报告前重新比对输入。变化则丢弃本次结果并报告 `stale`。失败、超时、缺件和未知构造均不得写入成功缓存。

### 各类证据允许得出的结论

| minimum | 还要交付的证据 | 最强可用结论 |
| --- | --- | --- |
| `model` | 固定命题与内核检查通过的证明 | 给定假设下模型满足命题 |
| `bound` | 唯一源码实体与指定翻译单元的编译输入摘要 | 可发现代码漂移，尚未证明语义对应 |
| `source` | CXC 类型核查、有限域对照和对独立生成命题的内核证明 | 只覆盖指定源语言子集与路径 |
| `transform` | 指定变换前后程序、适用条件和保持关系的证明 | 仅对该实例给出等价结论 |

按表中顺序逐级增加义务。报告同时记录要求和实际达到的范围。结果低于要求时失败。各级均不承诺整个编译器、标准库、外部调用或机器码已验证。

## 证明缓存与输入变更

以包、义务 ID、构建实例组成结果主键。每个主键维护两个独立摘要，使用 SHA-256，按带版本的字段名和长度编码，集合排序，保留有语义的参数和包含路径顺序。

- **证明摘要**包含规格、证明、传递导入、工具链、检查器、依赖锁及公理策略。先用整个闭包的内容摘要，后续精细化必须有差分测试。
- **绑定摘要**包括翻译单元、选中的函数定义、头文件内容、预处理结果、宏、包含顺序、目标三元组、配置、编译器和前端摘要，以及现有 `cx.toml` 与 `cx.lock`。这是独立的编译实例。默认 C++23 和 `-O2`，`--profile debug` 使用 `-O0`。可以用 `--define` 重复指定宏。它不代表整个应用的实际链接计划、模块图或其他 ABI 配置。

头文件变化后，手写模型定理可能仍然成立，但旧绑定会失效。`explain ID --json` 显示新旧输入差异。切换构建配置或宏需单独核查。每条义务保存一个已审阅实例，多个配置应使用不同 ID。

只有经过摘要核对的源码副本可复用。每次检查都会在临时目录重新构建证明，`--fresh` 连源码缓存也绕过。成功的 `check` 按义务加锁并原子写入本地记录。`audit` 不修补缺件，独立重放后对比已存证据。缓存中的成功记录没有独立授权能力。

## 接入 CXC、Strict 与 Cpp2

[提取器](../support/formal/extract.py) 接受单个独立的 C++23 翻译单元。第一类是有一到两个 `unsigned char` 参数的纯函数，第二类是带边界分支的局部数组读取。语法限制包括无调用、宏、额外包含目录、注释、循环、别名写入与浮点表达式。未知语法直接拒绝。提取阶段只接受 `-O2` 及匹配的宿主目标。

适配器识别表达式和控制流，用托管 CXC 编译插入类型断言的副本，并核对含位置的 GIMPLE 声明。`cx-formal-ir/1` 保留类型、路径条件、指令位置与待证命题。在 8 位函数上枚举 256 或 65,536 组输入，检查定义域后对照编译结果。默认 `u8` 规格检查范围和算术前提，`sat_add_u8` 额外检查与饱和加法相等。

`extract` 单独输出的 IR 不能授予 `source`。达到该等级需要已审核绑定，Lean 内核还要确认项目规格与独立生成的路径命题定义相等，证明也必须通过。受限语法识别器、CXC 前端、IR 翻译和测试宿主都在可信边界内。当前没有覆盖完整 C++ 到机器码翻译的正确性定理。

[下标示例](../examples/formal/index.cpp) 在 `0 <= i && i < 100` 的路径上要求 `2*i+1` 不溢出且小于 200。把长度改为 199 时，Strict 给出 `CX3003`。以下命令使用[测试中的项目配置](../tests/formal_source.py)，重放 `i = 99`，不会执行越界读取。

```sh
cx formal counterexample --id index.access --json
cx formal counterexample --id index.access --replay .cx/formal/counterexamples/index.access.json
```

Cpp2 首先绑定生成的 C++，同时记录方言、转译器、头文件、原始输入和行号映射。只在转译保持关系也被核查后，才可把结论归于 Cpp2 源程序。源码位置映射只用于诊断。

## Agent、反例和优化

- `prove --id ID` 在副本中尝试有限的证明模板，`search` 生成局部引理。两者只返回通过重放的候选，不改工作区。可以用 `--candidate Proofs.lean` 提交完整候选文件。`--timeout` 可收紧预算。策略还支持 `max_attempts`、`max_heartbeats`、`memory_mb` 和 `output_bytes`。没有找到候选时返回 `unknown`。
- 默认检查适用于受信项目。使用 `--untrusted` 时须由调用方提供受信工具链。外部证明候选强制要求 Linux bubblewrap 隔离、私有可写副本、只读依赖和独立网络命名空间。宿主不支持时返回 `blocked`。不可信 C++ 编译和 Windows 上的不可信证明执行尚不开放。`--offline` 只约束依赖解析。

- `counterexample` 保存输入、假设、随机种子、目标和重放命令。先验证前提，再分别运行模型与适用的 C++ 用例。区分模型反例、程序差分和测试器失败。搜索预算耗尽只表示未知。
- 接入 `cx change` 时，`save` 固定命题、规格依赖、工具链、策略和允许编辑范围。`compare` 对每个候选独立执行全量门禁；删义务、放宽假设或篡改锁均拒绝。`apply` 在目标工作区重查，失败回滚。普通测试仍须通过。
- `equivalence` 先约定可观察行为、定义域和副作用。首版只接受同一签名的纯整数函数。求解器回答、随机测试与基准跑分均不能代替证明。浮点误差界需要单独的规格与算法，首版不接受近似等价。
- `optimize` 以候选方式运行，默认不改工作区。达到 `transform` 后才能进入性能筛选。锁定机器、目标和构建参数，交错运行原版与候选，报告原始样本、中位数、波动及验证开销。未达预先声明的收益阈值或输入变化时保留原版。后续若由 CXC 消费证据，还要在变换点匹配前置条件和程序摘要。
- [变换示例](../tests/formal_pair.py) 使用 `minimum = "transform"` 和 `binding.candidate` 固定候选文件。`cx formal equivalence --id scale` 检查双方所有输入上的返回字节及定义域，`cx formal optimize --id scale` 额外采集 8 对交错样本。候选需至少赢得 6 对，且中位耗时降幅超过 `min_speedup_percent`（默认 5），相同二进制始终保留原版。不会自动修改 CXC 或用户源码。路线图 14 的构建缓存与宽整数除法仍需单独的语义适配。

## 自动化协议与 CI

遵循 [CX 自动化接口](automation.md)。`--json` 的 stdout 只有一个 UTF-8 JSON 对象，子进程日志单独捕获，诊断使用包相对路径。未知主版本禁止自动应用修改。其他操作使用 `cx-formal-<action>/1`，例如 `cx-formal-audit/1`。

| 情况 | 退出码 | 响应 |
| --- | --- | --- |
| 非空选择的每个实例均满足策略 | 0 | `cx-formal-check/1`，`ok=true` |
| 至少一项未满足，包括超时或证据不足 | 1 | 同一检查报告，保留其余各项和失败原因 |
| 配置错误、缺工具、启动失败、无法枚举义务 | 1 | 现有 `cx-error/1`，保留 `error.code` 和诊断 |

[Schema](formal/check.schema.json) 校验报告结构和整体状态。[混合样例](formal/check.example.json) 使用虚构摘要，展示一项通过、一项过期。它不是运行记录。调用方还要核对进程退出码、受保护清单对应的实例集合、主键唯一性、摘要和证据等级。不能仅检查 JSON 合法性。

| 单项状态 | 稳定诊断示例 | 处理 |
| --- | --- | --- |
| `passed` | 无 | 达到所要求的范围，记录实际公理 |
| `failed` | `CXF101` | 证明失败或声明类型不符 |
| `blocked` | `CXF102` | 公理、可信边界或最低等级不合策略 |
| `stale` | `CXF103` | 证据与当前输入不符 |
| `unsupported` | `CXF104` | 无法提取、审计或重放 |
| `timeout` | `CXF105` | 资源预算耗尽 |
| `error` | `CXF106` | 单项工具异常，保留其他结果 |

`coverage` 至少给出两组分母。第一组为基线中应检查的全部义务实例，按要求等级和状态分组。第二组为指定目标中枚举出的函数实例，区分已证明对应、只绑定、无规格和不支持。未完成枚举时标记不完整，不输出全覆盖结论。查询子集不改变发布门禁分母。

## 实现分工与验收

[命令分发](../src/main.cpp) · [构建计划](../src/plan.cpp) · [候选评审](../src/review.cpp) · [证据与失效](../support/formal/verify.py) · [本地验收工具](../tools/formal_regression.py)

在源码根目录指定本机工具。回归工具需要 Python 的 `jsonschema`，并使用真实 Lean 与托管 CXC。只跑普通构建无需安装验证依赖。可选的 `-DCX_FORMAL_TESTS=ON` 同时注册 9 组本地 CTest。

```sh
export CX=/absolute/prefix/bin/cx
export CX_LEAN_HOME=/absolute/lean-4.19.0-linux
export CX_CXC=/absolute/prefix/lib/cxc/bin/cxc
python3 tools/formal_regression.py --jobs 3 --out linux.json
```

用同一源码在原生 Windows x64 独立生成 `windows.json` 后，运行 `python3 tools/formal_regression.py --merge linux.json windows.json --out parity.json`。脚本拒绝平台重复、缺失测试、仅运行 `--smoke`、源文件变化和异常报告。记录用于复查本地运行，未签名。任何原始日志在公开前都要检查路径与敏感信息。

| 路线图 | 必须通过的用例 | 必须拦下的反例 |
| --- | --- | --- |
| 17.1 | 干净初始化、重复运行、锁定后离线恢复 | 缺组件、错误版本、损坏依赖、目录越界 |
| 17.2 | 示例定理、混合报告、实际公理枚举 | 空选择、证明另一命题、传递 sorry、自定义公理 |
| 17.3 | 热缓存与干净重放一致，两个进程并行 | 切换宏、ABI、头文件或证明依赖后复用旧证据 |
| 17.4 | 逐输入对照 8 位饱和加法的模型与编译结果 | 错误提升、窄化、越界移位和未支持语法 |
| 17.5 | 固定预算下恢复证明和重放反例 | 候选删除义务、改变规格或突破隔离 |
| 17.6 | 200 个元素的下标证明 | 199 个元素、未知别名写入、前提失效 |
| 17.7 | 等价变换、实测收益和无收益回退 | 更快但错误的候选、错配的证明实例 |
| 17.8 | 两个包离线复用同一锁定引理 | 同名不同源、传递版本冲突或未批准公理 |
| 17.9 | Linux x64 与原生 Windows x64 各自重放并校验 JSON | 跳过平台、部分结果或未知协议冒充全量通过 |

每项交付均保存命令、宿主和目标、工具链摘要、源码版本、原始报告与跳过原因。Windows 额外覆盖含空格和非 ASCII 路径、文件锁和进程树取消。Linux 覆盖只读缓存与受限命名空间。缺失某平台的执行记录时单列未验证。
