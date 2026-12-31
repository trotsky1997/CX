# H2　同批次头前缀共享与分析结果核验

`tools/s40header_analysis.py` 在 Linux 上运行 [S40header](../milestones/stage-40header-header-scalability.md) 的普通 C++29 CPU 动作。它独立于 CX 的常规 `check` 和增量发布路径，不签发缓存命中、构建通过或测试通过证明。

CXC 通过 `--native-header-batch` 在一次驱动调用中复用已经处理的头前缀。CX 仅把相同工作目录、相同完整选项的动作放在同一批。CXC 仍按源目录和首个直接包含的原始字节分组，校验后选择是否建立检查点。每项单独完成后续处理，不满足条件的动作独立执行。共享次数取 CXC 批收据的实测值。

| 路径 | 材料和权限 |
|---|---|
| `analysis` | `-fsyntax-only` 的 `*.analysis.json`，内含新诊断、依赖和降级前的语义观察 |
| `compile` | `-c` 的新 Linux x86-64 ELF 目标文件、依赖和诊断 |
| `--audit-only` | 只读核验旧实物，返回 `verified-archive`、`freshActions=0`、`reusable=false` |

完整执行分析不保证抽样能描述全部语义。工具要求 `cxc.native-analysis.v1.reusable=false`、`cxc.native-analysis-inputs.v1.cacheable=false`。旧报告无权省略本次请求的单元。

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

`work` 中的 `checkpoints`、`continuations`、`independent` 和 `prefixDeclarations` 来自 CXC，`freshAnalyses` 或 `freshCompiles` 包含额外明确要求的独立检查。`priorResultsSubstituted` 始终为零。分组墙钟含驱动及子进程。`executionAndValidationNs` 自执行开始计至本次核验结束，不含预检旧证据等前期成本，不用作 H3 端到端指标。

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
