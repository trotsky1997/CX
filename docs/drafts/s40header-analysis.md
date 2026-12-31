# H2　同批次头前缀共享与分析结果核验

`tools/s40header_analysis.py` 在 Linux 上运行 [S40header](../milestones/stage-40header-header-scalability.md) 的普通 C++29 CPU 动作。它独立于 CX 的常规 `check` 和增量发布路径，不签发整体构建通过或测试通过证明。

CXC 通过 `--native-header-batch` 在一次驱动调用中复用已经处理的头前缀。CX 仅把相同工作目录、相同完整选项的动作放在同一批。CXC 仍按源目录和首个直接包含的原始字节分组，校验后选择是否建立检查点。每项单独完成后续处理，不满足条件的动作独立执行。共享次数取 CXC 批收据的实测值。

| 路径 | 材料和权限 |
|---|---|
| `analysis` | `-fsyntax-only` 的 `*.analysis.json`，内含新诊断、依赖和降级前的语义观察 |
| `compile` | `-c` 的新 Linux x86-64 ELF 目标文件、依赖和诊断 |
| `--audit-only` | 只读核验旧实物，返回 `verified-archive`、`freshActions=0`、`reusable=false` |

完整执行分析不保证抽样能描述全部语义。工具要求 `cxc.native-analysis.v1.reusable=false`、`cxc.native-analysis-inputs.v1.cacheable=false`。默认模式下旧报告无权省略本次请求的单元。

## 输入与命令

在 CX 根目录运行。使用 [登记工具](../../tools/s40header_workload.py) 的 `actions.json`，或原始 `original.json`。从全部 722+958 条动作提取原有 `id, source, sha, cwd, argv, obj, diag, dep` 八项，保留动作顺序并核对规范 JSON 的 SHA-256 `7429ad27e2750a8b8ad31da977a55fd36732a1bd35f7063c2d3bdbf04bb85b01`。附加说明不生成可执行参数。使用原 Linux 路径和物理文件，不依靠当前工作树替代旧输入。

`--units` 明确选择动作。也可改用 `--non-module-graph n2` 或 `--non-module-graph x1`，分别选 722 和 938 个普通动作。X1 的 25 个跨包同源动作仍分开核算。20 个模块接口使用原有的有序模块路径。工具直接拒绝显式的模块选择。

设 `INVENTORY` 为上述清单，`CXC` 为有批处理能力的已安装 SDK 中物理的 `bin/cxc`，`OUT` 为已有、无符号链接或隐藏路径组件的工作目录。每次执行需新的子目录。在 Bash 中运行下面的命令。

```bash
set -o pipefail
base=(python3 -B tools/s40header_analysis.py --inventory "$INVENTORY" --compiler "$CXC"
      --units x1-0497 x1-0498 x1-0499 n2-0092 n2-0093)
"${base[@]}" --mode analysis --verify-solo x1-0498 --directory "$OUT/cxanalysis-1" | tee "$OUT/cxanalysis-1.log"
"${base[@]}" --mode compile --verify-solo x1-0498 --directory "$OUT/cxanalysis-2" | tee "$OUT/cxanalysis-2.log"
```

每批默认最多 64 项，`--batch-size` 范围为 1–256。默认没有独立重跑。上例用 `--verify-solo` 只抽一项同条件独立核对。分析报告逐字节比较。编译逐字节比较对象及诊断。依赖报告中的对象名须先各自绑定本次输出，再比较除对象名外的字段。`frozenMatches` 单独记录对象和诊断同时符合原始生产值的个数，更换工具或有意编辑输入可能使其下降。

## 旧证据与变更顺序

分别保管两次命令在标准输出提供的 `receiptSha256`。以下 `SHA` 代表分析收据摘要，`COMPILE_SHA` 代表编译收据摘要。自校验旧材料时，不能从待验证的可写文件重新计算预期值。

```bash
prior=(--previous "$OUT/cxanalysis-1/receipt.json" --previous-sha256 "$SHA")
"${base[@]}" --mode analysis --verify-solo x1-0498 "${prior[@]}" --audit-only | tee "$OUT/cxanalysis-audit1.log"
"${base[@]}" --mode compile --verify-solo x1-0498 --audit-only \
    --previous "$OUT/cxanalysis-2/receipt.json" --previous-sha256 "$COMPILE_SHA" | tee "$OUT/cxanalysis-audit2.log"
"${base[@]}" --mode analysis "${prior[@]}" --define CX_HEADER_SCHEDULING_TEST=1 \
    --directory "$OUT/cxanalysis-3" | tee "$OUT/cxanalysis-3.log"
```

- 旧收据必须成功且摘要相同，动作选择、顺序、模式相符。核验程序从清单与原设置重建命令和输出名，再验批收据、日志、各输出原始摘要和独立对照。旧材料损坏就拒绝本次请求。可以显式去掉旧材料执行全新工作。
- `--audit-only` 还要求配置、工具及 SDK 完全一致。驱动身份和安装树每个文件的路径、设备、inode、长度和摘要都绑定在收据中。按活文件重验输入和未命中候选，拒绝时间敏感结果。归档搬家后不能用新文件的设备号和 inode 冒充原身份。外部保管的收据摘要是校验起点，本机报告不提供对恶意生产者的认证。
- 常规执行按历史依赖预检，将发生变化的动作排在其余动作前面。原因包括驱动、SDK、显式宏、源或头内容、替换 inode、删除文件、新同名遮蔽以及时间宏。只有加 `--allow-source-edits` 才允许主源偏离清单。路径越界、链接、非普通输入和不稳定读取不产生成功收据。
- `reasons` 给出执行前的判定，`differences` 对照新旧实际结果中的依赖、诊断、对象、语义和声明。普通标量函数的定义观察在两代都完整时才分开比较接口与实现。超出能力时标记 `definition-scope-unknown`。相同观察或无变更原因均不会减少实际分析或编译次数。
- 每个动作核对完整的路径拼写、主源、文件身份、资源、探测结果、字节数及探测次数。用只读描述符核对常规文件的身份和内容，按路径分别跟踪硬链接别名。发布前重新读取产物与日志，独立重读输入、重查每条缺失路径，复核 SDK。仅最后发布 `receipt.json`。拒绝后保留中间材料和错误，不当作成功收据使用。

`work` 中的 `checkpoints`、`continuations`、`independent` 和 `prefixDeclarations` 来自 CXC，`freshAnalyses` 或 `freshCompiles` 包含额外明确要求的独立检查。`priorResultsSubstituted` 在上述默认路径中为零。分组墙钟含驱动及子进程。`executionAndValidationNs` 自执行开始计至本次核验结束，不含预检旧证据等前期成本，不用作 H3 端到端指标。

## 开发回归

Linux x86-64 实测驱动 SHA-256 为 `a2cdd4ac30854e5b34fb805fae0544f16e92456f1797b39bfd2a08af0e10ba97`。上例选择两个原始 CXC 前端动作和三个实际 CX CPS 动作。每轮核对了 220 种输入路径和 1,755 个缺失路径。每轮均有两个检查点，前缀含 698 个声明，五项都从检查点继续执行。

| 轮次 | 实际动作 | 结果 |
|---|---:|---|
| 分析 | 5 + 独立对照 1 | 对照逐字节一致，旧材料只读审计通过 |
| 编译 | 5 + 独立对照 1 | 5 个对象及其诊断与登记原值一致，旧材料只读审计通过 |
| 增加宏，再分析 | 5 | 五项均因 `arguments` 优先调度，全部重新分析。定义观察不足，五项均为 `definition-scope-unknown` |

三个 `receipt.json` 按表中顺序的 SHA-256 如下。

```text
574adc49899fd6f097b0b4398081b1f9bcd0105a09ddbae33101d47f10d45d46
5396217d522d7cd8b8fdfe8fb07691948361c2cc18f7474d0bb73dcc3aad5ea2
9abc750a27239b30811bdd22a121f71512784672c001be604333be9da8432b25
```

```sh
python3 -B tests/s40header_analysis_test.py
S40HEADER_ACTIONS="$INVENTORY" S40HEADER_PHASES="$PHASES" S40HEADER_BATCH="$BATCH" \
    python3 -B tests/s40header_analysis_test.py -v
```

第一条检查路径、身份、内容变更、同名遮蔽、变更顺序、拒绝策略及计数。第二条可选传入真实清单、H2 阶段测量目录和上述 Linux 证据目录。后者应含 `cxanalysis-1` 至 `cxanalysis-3`、对应 `.log` 和两个 `cxanalysis-audit{1,2}.log`。离线测试检查 27 对有无阶段计时的分析原件、对应的独立编译依赖及诊断，并读取三次批运行的实物。归档回放不能代替在原 Linux 路径上的实时审计。本组未测全部 1,660 个普通动作的运行时间，也未覆盖模块、链接、Strict 或测试授权。

## 跨次核验编译对象

`--mode compile --reuse-objects` 只接受普通 CPU 编译。若生产编译明确给出完整且可缓存的 `cxc.native-tu-dependencies.v1`，它可以保留原始对象、诊断和依赖文件，省去后续相同的编译。缺少 `--reuse-objects` 时，前文默认路径保持原行为。分析 v1 始终没有复用权限。

```bash
compile=("${base[@]}" --mode compile --reuse-objects)
"${compile[@]}" --directory "$OUT/first"
# 在独立记录中保存上次 stdout 的 receiptSha256 作为 FIRST_SHA
"${compile[@]}" --directory "$OUT/next" \
    --previous "$OUT/first/receipt.json" --previous-sha256 "$FIRST_SHA"
```

可用 `--workspace x1=/绝对路径` 或 `--workspace n2=/绝对路径` 将相应工作树明确映射到隔离副本。仅移动原工作目录、主源以及原树中的包含目录。保留外部路径和包含顺序。输出目录应为 SDK 和全部输入根之外的新目录。要编辑主源，须同时指定 `--allow-source-edits`。切换工作树导致该图重新编译。

核验和发布按以下步骤完成。

1. 检查独立保管的收据摘要、生产清单、环境、驱动及 SDK，并从实参重建每项生产命令。目标、语言、ABI、宏顺序、包含顺序和工作目录由同一清单及选项绑定。参数、驱动或 SDK 不同则重新编译。
2. 验证 CXC 批次回执、进程输出、原始目标文件、诊断和依赖。逐条复核原始路径、文件身份和内容，负查询必须仍为空。生成文件及资源按同一规则处理。拒绝时间相关、禁止缓存和带模块输入的旧结果。损坏单项材料导致单项失效，批次依据损坏导致该批失效，索引不可信时冷建。显式只读审计遇错即拒绝。
3. 重算选定的失效动作。收尾时重读所有选用材料与当前输入、缺失路径、SDK，再将 `receipt.pending` 原子改名。未发布的目录不能授权命中。若使用 `--verify-solo`，独立运行始终实际执行。
4. `cx.s40header-object-build.v1` 的 `artifacts` 给出每项原对象、依赖、诊断的真实绝对路径和摘要。`retained` 直接指向最初的生产批次，`batches` 仅含本次新生产的批次。保留有引用的文件和独立收据摘要。不改写对象名，不拷贝依赖到新地址，不递归扫描历次目录。新收据本身也标记 `reusable=false`，下一次还要检查每份实物。工具依赖本机受信任的生产者及独立保管的摘要，调用方在使用对象期间应保持文件稳定。

### 五个实际单元的连续编辑

下列可选测试要求原 Linux 安装和前文的 `cxanalysis-2`。另一个环境的实际原始摘要用 `S40HEADER_PROOF_SHA256` 明确给出。工作目录须不存在。

```bash
S40HEADER_ACTIONS="$INVENTORY" S40HEADER_CXC="$CXC" S40HEADER_BATCH="$OUT" \
    S40HEADER_SCRATCH="$OUT/reuse" \
    python3 -B tests/s40header_analysis_test.py Production.test_compile_reuse -v

S40HEADER_ACTIONS="$INVENTORY" S40HEADER_REUSE="$OUT/reuse" \
    python3 -B tests/s40header_analysis_test.py Production.test_compile_reuse_archive -v
```

Linux 首次实跑逐字节复制了 13 个 CX 输入到隔离工作树。两项 CXC 动作仅读取原输入。变更命中实际 CPS 名称长度检查，将上限由 4096 改为 4095、4094、4093。最后一次通过新增同名候选覆盖原值。

| 场景 | 新编译 | 保留 | 直接原因 |
|---|---:|---:|---|
| 冷建 | 5 | 0 | `cold` |
| 同一请求 | 0 | 5 | 无 |
| 修改 `src/cps_parse.cpp` | 1 | 4 | `source-content` |
| 修改 `src/cps.hpp` | 3 | 2 | `dependency-content` |
| 补上此前未找到的头 | 1 | 4 | `new-shadow` |
| 单项诊断损坏 | 1 | 4 | `invalid-material` |
| 多代对象再次使用 | 0 | 5 | 无 |
| 干净对照 | 5 | 0 | `cold` |

诊断损坏时只读审计拒绝，修复后的多代集合通过只读审计。全部五项与干净结果的对象和诊断逐字节相同，依赖仅各自绑定的输出路径不同。实际核验末态有 221 个文件路径和 1,755 个未命中路径。归档回放复核各生产收据与七种错误绑定。首次实跑后增加了跨嵌套根的父目录检查、损坏批次的差异隔离和内部编译模式断言。本例验证失效分层。H3 提速测量另行开展。

## 复用上下文完全一致的分析结论

需要支持 `--native-analysis-completion` 的 CXC。只在 `--mode analysis --reuse-analyses` 时请求此开关。CXC 完成普通 Linux CPU C++29 的实际语法和语义检查后，在原始观察外写出 `cxc.native-analysis-completion.v1`。只有 `scope=identical-context-only`、`complete=true`、`eligible=true` 且通过上述整套实物验证的单元才可命中。涉及时间或嵌入资源的报告不获得本项复用权限。

```bash
analyse=("${base[@]}" --mode analysis --reuse-analyses)
"${analyse[@]}" --directory "$OUT/check-first"
# 保存该次 stdout 的 receiptSha256 作为 CHECK_SHA
"${analyse[@]}" --directory "$OUT/check-next" \
    --previous "$OUT/check-first/receipt.json" --previous-sha256 "$CHECK_SHA"
```

`cx.s40header-analysis-build.v1` 的 `artifacts` 逐单元指向原始完整分析文件，绑定其全部字节。外层完成证明和嵌套的诊断、依赖及语义观察必须一起存在。历史 `cxc.native-analysis.v1` 单件没有授权，嵌套时仍要求 `reusable=false` 和 `dependencies.cacheable=false`。已有命中仍须重查内容、别名、生成输入、缺失候选、工具及命令行。实物失效即重新检查，任何检查失败都不签发新收据。

`work.freshAnalyses` 包括单独指定的额外对照，`work.reusedAnalyses` 只计本次通过核验的旧结论。`differences` 只对比实际记录的部分，例如依赖、诊断或声明观察的摘要。模板和声明抽样可能截断。抽样相同无法证明接口不变，抽样不同也无法判定接口已变。判断是否重新分析的依据只来自完整检查证明、实物和上下文。

### 分析对照

```bash
S40HEADER_ACTIONS="$INVENTORY" S40HEADER_CXC="$NEW_CXC" S40HEADER_BATCH="$OUT" \
    S40HEADER_ANALYSIS_SCRATCH="$OUT/checks" \
    python3 -B tests/s40header_analysis_test.py Production.test_analysis_reuse -v

S40HEADER_ACTIONS="$INVENTORY" S40HEADER_CHECKS="$OUT/checks" \
    python3 -B tests/s40header_analysis_test.py Production.test_analysis_reuse_archive -v
```

Linux 实测驱动 SHA-256 为 `b0620a9b7d10c1c0f3b81e724854643dd681844e32b2639cb59913e37089bc26`。使用前表同一组编辑和五个动作，八步的新分析数依次为 5、0、1、3、1、1、0、5。首轮另有一项独立对照，原始字节一致。损坏本次新产出的一个分析文件，审计拒绝，只有该项重算。多代保留的五份完整分析文件与相同末态的干净结果逐字节一致。

另外，加入未声明名称触发真实语义错误，该轮没有成功收据。使用 `__TIME__` 的单元连续两轮均重新分析，第二轮的原因是 `not-eligible`、`volatile-time`。恢复输入后重查此前可信的五个动作，全部通过且没有发起新分析。多代复验和干净对照收据摘要分别为 `0de0f73d2b6680b5dc413e9bce7796a67d4afb659fb3bf1b6c0a19630dd6cd4d` 与 `43a4edff49dcb28895b6da4c08c1d9959a40b13008b232ffe570cf6840c6f243`。
