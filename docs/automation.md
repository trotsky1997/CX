# CX 自动化接口

`cx --help --json` 返回唯一的 `cx-cli/2` 命令目录。读取每条 `commands[].path` 参数数组和 `output.json`、`output.jsonLines`、`output.dedicatedStream`，再用 `cx <路径> --help --json` 查字段。请不要把路径数组拼成一个参数或使用旧根命令。比如 `cx pkg info --help --json`；协议入口如 `cx ide lsp`、`cx ide dap` 不包装交互数据。版本用 `cx --version --json`。

## 分开计量局部反馈和完整验证

`cx ci --feedback --scenario price --offline --sandbox --out ../run-01 --json` 先重放固定断言，执行 CI，再核对一次同一场景。读取 `feedback.local.readyUs` 和 `feedback.validation.finishedUs`。观察受阻时前者缺省，完整验证缺项、过期或发生分歧时后者缺省。完整验证也可能重现失败，务必保留退出码。用 `cx ci --feedback-summary batch.json --json` 汇总交接结果。清单、信任前提和可运行的例子见[反馈与交接](feedback.zh.md)。

## 校验响应

[响应 Schema](../schema/automation.schema.json) 使用 JSON Schema 2020-12，覆盖命令发现、项目、解析与注册表、构建、检查、程序执行、测试、文档和分发等常用输出。部分命令以字段组合区分。未知的扩展字段可留给上层应用使用。监听模式逐行解析，LSP、DAP、MCP 和服务请求另有协议。

[接口测试](../tests/json_contract.py) 在独立临时工程里核对命令目录、每条帮助和正反例。正常测试只需要 Python 标准库。`--validate` 需要额外安装 `jsonschema`。`--samples DIR` 保存本机实际响应，可能含有绝对路径与项目信息，适合本地排障。

```bash
python3 tests/json_contract.py --cx "$(command -v cx)" --tmp /tmp --out contract.json --validate
```

在 PowerShell 下建议先把原始字符流转成对象，并立即保存进程退出码。下面的写法也能读取退出状态为 1 的测试报告。

```powershell
$raw = cx test --json --locked --offline
$code = $LASTEXITCODE
$report = ($raw -join [Environment]::NewLine) | ConvertFrom-Json
if ($null -ne $report.error) {
    $report.diagnostics
} elseif ($null -ne $report.cases) {
    $report | Select-Object passed, failed, skipped
}
exit $code
```

## 缓存维护和清理

`cx clean --json` 和 `cx cache ... --json` 共用 `schema = 1`、`action`、`dryRun`，成功结果没有额外的 `format` 或 `command` 标签。按响应字段区分以下三种结构：

- 项目尚无 `.cx` 时，`clean`、`cache stats`、`verify`、`prune`、`clear` 返回 `actions = objects = bytes = 0` 的短结果。它没有打开对象缓存，也没有 `invalid` 或 `checkedContent`；不要把这些零计数解释为已校验全部内容。
- `.cx` 已存在时，`clean` 返回 `paths` 和 `preserved` 字符串数组；`paths` 是本次清除或预览的生成产品名，重复清理后可为空。`dryRun = true` 保留产品。对象、锁和保留类别的内容不由该结果作完整性担保。
- `stats`、`verify`、`prune`、`clear` 的非短结果返回完整对象计数，并带 `invalid` 和 `checkedContent`。即使所有计数为零，该完整结果仍按完整统计合同解析；不能因缺少校验字段而回退为短结果。

Schema 的 `cacheEmpty`、`cacheClean`、`cacheStats` 三个分支互斥，仍允许未知的扩展字段。维护者可运行 `python3 -I tests/cache_contract.py --cx /absolute/path/to/cx`；它只在新建受控目录中测试清理、空缓存和普通文本 CAS 数据，不调用编译器或网络，且保留 fixture 供检查。

## 添加局部原生注册表版本

`cx registry index add --json` 成功返回 `format = "cx-index-edit/1"`、`schema = 1`、`path`、`added`、`changed`、`dryRun`、`indexId`。`added` 是本次新增的 `NAME@VERSION` 集合；重复相同材料时为空，且 `changed = false`。新版本的 dry-run 可以同时有 `dryRun = true` 和 `changed = true`：它报告拟议变更，`indexId` 也是拟议逻辑索引的摘要，不能据此推断索引已写入。

`--project` 指定源 checkout 标识，独立于包名；同一个包的新版本可以使用另一个有效 checkout 标识。workspace 的 `-p` 选择成员，写入该成员相对于 checkout 根的 `source.path`。已登记版本的材料、owner 或源路由不匹配时，命令返回参数或不可变性错误，不能原地覆盖旧版本。索引中的 `metadataTarget` 保留元数据生成时采用的目标；默认本机目标不同，逻辑索引摘要也可以因此不同。

维护者可运行 `python3 -I tests/index_edit_contract.py --cx /absolute/path/to/cx`，在新建局部注册表内验证首次添加、版本追加、成员选择、dry-run、幂等及不可变性拒绝。测试不编译包源码、不请求网络，并保留合成材料及完整调用记录。

## 在脚本中使用

在一次性命令中将标准输出当作一份完整的 UTF-8 JSON 文档解析。不要合并标准错误，不要依赖缩进、字段次序或进度文字。`--json` 可以写在命令名前或命令之后。`--` 以后的参数只交给子程序。

`--json` 等同于 `--json=true`；也接受 `1`、`on`、`yes`。`--json=false`、`0`、`off`、`no` 选择终端输出。重复指定时最后一个有效值生效，成功、帮助、版本和失败路径使用同一规则。无效值（如 `--json=maybe`）返回退出码 `104` 和 `cx-error/1` 参数错误，便于调用方直接解析；`--` 后面的同名参数不会改变 CX 的输出模式。

```bash
cx --help --json | jq -r '.commands[] | select(.json) | .name'
cx --json check --locked --offline > check.json 2> check.log
cx test --json --locked --offline > test.json
cx run --json -- --json 'argument with spaces'
cx --json=true check --locked --offline > check.json
```

始终检查进程退出码。配置错误、编译失败、测试失败、进程非零返回和规则不符合都会有非零退出码。命令有原生结果格式时仍会返回该格式，例如测试失败时保留 `cases`，矩阵部分失败时保留 `targets`，退出码也会反映失败。通用错误有 `format = "cx-error/1"`、`ok = false`、`command`、`status`、`exitCode`、`error.code`、`error.message` 和 `diagnostics`。编译器提供位置的诊断有 `source`、`line` 和 `column`。遇到未知版本时保存原始结果并停止自动修改。

```bash
set -eu
results=$(mktemp -d)
code=0
cx check --json > "$results/check.json" 2> "$results/build.log" || code=$?
jq -r '.diagnostics[]? | [.source // "", .line // 0, .severity, .code, .message] | @tsv' \
  "$results/check.json"
if [ "$code" -ne 0 ]; then exit "$code"; fi
cx test --json > "$results/test.json"
jq -e '.failed == 0 and .passed > 0' "$results/test.json"
```

## 常见结果

| 任务 | 关键字段与解释 |
|---|---|
| `plan` | `cx-plan/1` 给出 `packages`、`edges`、`sources`、`downloads`、`tools`、`inputs`、`permissions`、`tasks`、`unknown` 和 `blockers`。这是只读预览。取到报告后还要判断 `status`。未运行编译器时工具路径存在并不能证明语言特性受支持。 |
| `tree`、`why NAME` | `cx-dependencies/1` 给出版本、角色、约束与锁文件匹配情况。`why` 最多展开 4096 条路径，截断时 `truncated` 为真，边表仍完整。宿主生成器和目标程序可以分别选择同一个包的不同版本。 |
| `build` | `units` 中有命令参数、输入摘要、缓存原因和耗时。`outputs` 给出产物，`linkDetails` 包含链接状态和产物摘要。`--all-targets` 返回 `cx-build-matrix/1`，每一项单独报告结果。 |
| `check` | `cx-check/1` 保留模块接口及类型检查证据，不链接最终应用。`diagnostics` 包含成功编译时的单元警告。`units[].diagnosticSource` 区分 `compiler`、`cache` 和 `unavailable`。旧缓存没有记录时检查 `diagnosticScope.unavailableUnits`，需要完整诊断可加 `--rebuild`。 |
| `lint`、`fix` | Clang-Tidy 结果保留 `checked`、`status`、`diagnostics`、`patch` 与 `applied`。已捕获源文件的 `diagnostics[].path` 和 `fixes[].FilePath` 使用项目相对路径，工作区里的同名文件分别保留。`line`、`column` 为一基位置，`byteOffset` 为原字节位置；YAML replacement 的 `Offset`、`Length` 仍保留十进制字符串。预览不写入；应用只修改捕获的源文件并重新检查构建。无法归属的诊断保留工具路径，不据此授权修改。 |
| `why slow`、`why rebuild` | `cx-why/1` 对比最后两次已记录构建。`causes[id].upstream` 可继续追踪有变化的提供者。`timings.buildUs` 是构建阶段墙钟时间。`criticalPath` 是已测编译、预编译头和链接动作的最长依赖链，不包含扫描、生成器和队列等待。并发动作的 `sumQueueUs` 可以相互重叠。 |
| `search --provides`、`info --for-dependency` 和 `change --dependency` | `review` 保留元数据完整性提示。冻结后读取 `dependencyCandidates` 的前后来源、`changes`、`sourceIds` 与 `closureId`。评审时核实 `candidates[].dependency.coverage.shared` 的共同测试或调用，并检查 `behavior`。`runtimePath` 仍为 `unverified`。只有一项已冻结方案可配合可信的 `--require-id` 应用。详见[依赖替换](../manual/zh/checks.mdx)。 |
| `change save`, `change compare`, `change apply` | `cx-change-baseline/1` 的 `id` 固定原测试和所选调用，用 `--require-id` 校验。`cx-change-review/1` 同时报告 `testsRequired`、`candidates[].testStatus`、各 `scenarios` 的前后观测和绑定变化。`not-selected`、`not-run` 或 `insufficient` 均不能作为已通过的测试结果。详见[场景评审](../manual/zh/checks.mdx)。 |
| `query --cached` | `cx-evidence/1` 与 `cx/v1/query`、`cx_query` 共用查询。检查 `data.roots`、`data.target`、`data.truncated` 和 `freshness.status`。只有 `recorded-inputs-match` 通过 `--require-match`，它只确认已记录的本地输入，其他状态下命令返回 1 且 `data` 为 `null`。记录不可读时直接报错。详见[手册](../manual/zh/automation.mdx)。 |
| `test` | 判定 `passed`、`failed`、`skipped` 和 `cases`。每个执行过的测试带有进程返回值和输出流摘要。普通测试和没有明确场景契约的原生程序可能观察外部文件或动态库，`--affected` 会重新运行它们。跳过的测试沿用旧观察值，检查 `selection` 以区分重新执行和复用。 |
| `run`、`eval` | `cx-process/1` 给出被执行程序的 `exitCode`、`stdout`、`stderr`、用时和目标。按各流的 `stdoutEncoding` 或 `stderrEncoding` 读取 `utf-8` 或 `base64`。每条流捕获上限 16 MiB，超限会报告错误。`run` 还会返回 `build.linkDetails`，每个目标的 `status` 为 `linked`、`cached` 或 `restored`。可用 `outputSha256` 与 `programSha256` 对照实际运行的文件。 |
| `capabilities` | `--list` 只返回探测目录。`--probe P2841R7` 运行所选用例，`--cached` 可以复用同一工具链和输入的证据。项目配置声明的要求也会被核验。 |
| `registry`、`search`、`info` | `registry` 返回 `cx-registry-result/1`。从搜索结果的 `packages[].package` 或单源查询的 `package` 取统一的 `cx-package/1`。多源查询还需检查 `errors`。`provider = conan` 时，`provenance.transport` 区分 `git`、`snapshot` 与 `conan-v2`。详见[上游与 Git](registries.md)。 |
| `lock --prune-stale` | 先加 `--dry-run` 获取 `cx-lock-prune/1` 中的 `candidates`、`retained`、`differences` 和 `planSha256`。再用 `--plan-sha256 DIGEST` 限定本次操作。`applied` 表示是否写入，`previousSha256` 和 `lockSha256` 对应操作前后的锁文件。若所有选择都已过期，`blocked` 以 1 退出，保留原文件。 |
| `fetch --check`、`fetch --all-locked` | `cx-locked-sources/1` 的 `requests` 列出锁定选择，`sources` 包含包名、版本、目标、摘要及 Git 提交。检查 `differences` 和每项 `status`，`blocked` 以 1 退出。`counts.distinct` 按源码树去重。导出成功后保留 `bundleSha256`。这些命令只核对本地源码，`compilerChecked` 固定为假。 |
| `add`、`remove`、`update` | 用 `--dry-run --json` 审阅变化。增删依赖的预览在临时工程中解析，不在原项目创建锁与缓存。把选择依赖和执行项目工具分开授权。 |
| `dev`、带 `--watch` 的命令 | 标准输出为 JSON Lines，每条 `cx-watch/1` 事件占一行。应用实时输出进入标准错误。以 `event`、`revision`、`ok`、`stale` 和 `steps` 跟踪每次执行。失败后可继续观察下一次编辑。 |
| `remote`、`worker` | 采用一次一份请求和响应的标准流协议。查看[工作端配置](workers.md)。 |

```bash
cx check --watch --json | jq --unbuffered -c \
  'select(.event == "iteration") | {revision, ok, stale, steps}'
```

## 语义索引的输入和位置

语义索引通过 `inputValidation` 报告创建时的输入检查协议与范围；Cpp2 索引另带 `sourceVerification`，区分 CXC 接受构建与 Clang 读取 AST。缓存读取仍以 `freshness` 为准。升级后的旧索引需要刷新，旧语义差异基线需要重新捕获。字段含义、行映射精度和适用组合见[语义索引输入](semantic-inputs.zh.md)。

## 检查调用点选中的重载

先确认 `cxc --version --json` 中的 `overloadReport` 为 `cxc.overload.v1`。假设项目调用了 `decode`，下面的命令能记录改动前后的查找结果和决议。

```sh
cx inspect query resolutions decode --save before --json > before.json
# 在此处修改依赖或头文件，再执行下一条查询。
cx inspect query resolutions decode --since before --json > after.json
jq '.changes[] | select(.site.kind == "resolution") |
    {site, selection}' after.json
```

查询成功返回 0。即使发现变化，退出码也相同。先区分 `lookup` 和 `resolution`，后者才有 `selection`。比较 `selection.before` 与 `selection.after` 时，`changed-signatures` 表示选中的签名组合发生变化，`same-signatures` 仍可能对应不同实现。遇到 `unpaired` 或 `unknown` 应保留记录供复核。一个源位置可能对应多个模板实例。复用最近一次记录时加上 `--cached --require-match`。

[复现一次选中签名的变化](overload-decisions.zh.md)

## 核对迁移工程的原始命令

在原工程中用同一配置的编译数据库复查候选目录。CX 解析数据库里的命令，不执行其中的脚本。只对已信任的候选工程启用 `--allow-build`。

```sh
cx migrate verify ../ported --allow-build \
  --reference-commands ../upstream/compile_commands.json --json
```

先处理顶层 `error`，再看各配置的 `profiles.<配置名>.referenceCommands.status`。`match` 表示已比对的源文件和显式选项一致，`different` 表示发现差异，`incomplete` 表示信息不足。后两种状态都会令 `referenceCommandsPassed` 为假，命令退出码为 1。即使匹配，也要分别核对链接、生成文件与运行结果，并在应用前确认 `canStage`。

## 核对暂存安装目录

在原工程目录提供两个独立准备的安装目录，以及可选的原始安装清单。

```sh
cx migrate install-check ../ported --config Release \
  --reference-prefix ../reference-install --candidate-prefix ../candidate-install \
  --reference-manifest ../reference-build/install_manifest.txt --json
```

成功解析后返回 `cx-install-comparison/1`。`status = match` 仅在非空的普通文件集合、内容、执行位和所给清单相符时退出 0；`different` 和 `incomplete` 均退出 1，并保留完整报告。检查 `counts`、`files[].issues` 及 `omitted`，区分缺失、额外、内容变化、两边均缺失和链接等未覆盖项。

若还要求文件对应本次已验证构建，单独检查 `products.record` 和 `products.outputs[].status`；`same-bytes` 才表示与当前计划、配置的已记录产物摘要相符。同名产物有多个时会标记歧义。目录相同本身不会证明文件由本次构建产生。核对过程只读取现有文件，`executed`、`installationVerified` 和 `abiVerified` 保持为假。支持范围和预算见[迁移手册](../manual/zh/migration.mdx)。

## 检查增量构建

```bash
cx evidence audit --locked --offline --semantic --tests --out ../audit-snapshot --json
```

先为相同选择和编译器准备锁。`--semantic` 默认使用 Clang，要求匹配的语义工作进程，可以先执行 `cx pkg fetch --compiler clang --dev`。在仅有应用的项目中可以去掉 `--tests`。需要生成器时，审阅 `plan` 后显式加 `--allow-tools`。

两次构建使用相同的绝对路径、锁、编译参数和只读源码视图。第二次在独立的空缓存上强制编译。准备依赖后隔离网络。对比范围是单元对象和最终产物字节、导入和编译参数、已有单元诊断，可选比较 Clang 主文件声明、调用、引用、布局和测试输出。编译时间、随机值、时间宏或不可复现的输出都可能导致差异。

`equivalent` 表示两次观察一致，`ok` 还要求测试通过且诊断完整。两边测试都失败时不会标记通过。`firstDifference` 指向第一个可确认的差异。发现差异时自动保存两份快照。显式加 `--repair` 后再强制重建本地结果，与独立结果重新比较，原始差异仍然保留。证据可能包含路径、源代码片段、符号和构建选项，对外传输前应先审阅。

## 交接一次调用

`cx evidence call` 和 `scenario` 对简单表达式的标量、RGBA 返回值使用轻量序列化。`serializer` 为 `compact` 或 `general`。涉及跟踪、JSON 或其他复杂类型时会使用通用转换。编译期检查发现需要通用转换时，只替换合成的调用入口，不重复执行用户函数。可用 `tests/call_latency.py --baseline /path/to/old/cx --out /path/to/report.json` 交替比较两版在 Aurora 上的端到端延迟。

```bash
cx evidence scenario pin edge 'aurora::shrink2({255,0,0,255},{0,0,255,0})' \
  -p image --compiler clang --evaluation both --sandbox --expect '[255,0,0,128]' --json
cx evidence scenario export edge --evidence --at 1 --out ../edge.json --json
```

`pin` 的判据不满足时返回非零并记下失败。可用 `--input assets/样本文件` 固定额外的输入摘要，导出时必须再次用 `--attach` 点名才包含该文件。接收方在单独的检出目录执行以下命令，`EXPECTED_SHA` 由可信渠道提供。

```bash
cx evidence scenario import ../edge.json --sha256 "$EXPECTED_SHA" --json
cx evidence scenario show edge --json
cx evidence scenario verify edge --reproduce --json
cx evidence scenario verify edge --overlay ../edits.json --allow-tools --full --out ../edge.html --json
```

导入不会执行表达式。先审阅表达式、样本和生成器，再选择执行。`--reproduce` 用于检查旧问题是否重现。普通 `verify` 要求当前行为满足单独保存的期望值。`edits.json` 是从工作区相对路径到完整 UTF-8 源码的对象，`null` 表示在预览副本中移除该文件。可改用 `--overlay -` 从标准输入读取。试验在副本中完成，`--full` 另做完整构建。不要把一次局部求值等同于所有目标和测试都通过。

## 编译上下文与场景移交

`cx inspect ast --workspace --compiler clang --json` 为每个编译组保留独立事实。同一个源码文件可以由多个包以不同宏编译；`contextSchema: 1` 和 `contexts` 映射列出稳定身份、包、组、模块、源码及本次 `unitKey`。符号、调用和引用的 `context` 指向该映射。改变头文件或编译参数会改变动作证据，身份本身仍可用于同一选区的比较。语义差异的原 anchor 前三项保留，追加上下文和调用者 USR；重复的同名表达式仍可能是歧义组。

`query callers` 按上下文分组。`query overloads` 的索引声明提示只取同一编译上下文；其 `candidateSetComplete` 仍为 `false`。只读 CLI 和项目服务保留相同的上下文映射。旧语义索引须用 `cx inspect ast` 刷新，旧差异基线须用 `cx inspect ast --save NAME` 重采，避免把缺失上下文解释为没有变化。复查入口为 [多上下文回归](../tests/analysis_context.py)。

场景的原始观察、预览、导入及导出摘要均有 [automation Schema](../schema/automation.schema.json) 定义。预览会独立核对所有显式固定的样本，包含 `.dat` 等通用源码快照不收集的格式。在副本执行期间原样本被改写、删除、改成目录或从缺失变为存在时，结果标记 `stale: true`、`ok: false`。`--reproduce` 同时失去本次重现确认。附件只补缺失文件，不能覆盖本地内容或类型冲突。独立项目移交及并发门控测试见 [scenario_handoff.py](../tests/scenario_handoff.py)；它使用同一台主机和固定 CXC 后端，不代表跨设备复验。

冻结依赖评审保留 `wasmExports`、`wasmExceptions`、`wasmSimd`、`wasmReactor`，比较阶段恢复原选项。`reference` 和候选分别报告 `target`、`execution`。不能编译、链接或运行的试验保持 `not-run`，可用时只保留有界的 CX `errorCode`，不会将它当成行为通过。宿主与 WASI 同接口的正反例见 [dependency_wasi.py](../tests/dependency_wasi.py)。

索引主文件的内容还必须符合对应编译动作记录的 `sourceSha256`。构建完成后再替换源码时，收集返回 `stale`，不会发布混用两版源码事实的新索引。相同物理文件在多个上下文出现时，摘要也必须一致。[确定性时序回归](../tests/analysis_source_binding.py) 在编译完成后的资源查询处替换文件，核对该拒绝路径。此检查不构成整个工程、外部文件和运行环境的原子快照保证。

## 验证应用交付

```bash
cx pkg pack --smoke --expect-stdout expected.txt --split-debug --static-runtime \
  --out ../delivery --json -- --version
```

运行检查先解开本次构建的 tar 包，核实文件清单，再在隔离目录启动应用。Linux 使用 `/app`，Windows 使用一次性的 AppContainer 目录。项目资源位于 `resources/` 下，默认时限 30 秒。`--expect-stdout` 逐字节比较标准输出，包含换行。`--split-debug` 输出独立 GNU 调试信息。`--static-runtime` 请求静态链接 C++ 运行时与编译器运行库，仍需检查 `runtimeLibraries` 列出的系统组件。失败时已有的归档保持不变。
