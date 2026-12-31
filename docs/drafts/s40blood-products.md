# S40blood　同一候选的产品离线核验

[采集器](../../tests/s40blood_full_products.py) 使用同一对 CX 和 CXC 逐包冷构建并运行 Native 测试。
[核验工具](../../tools/s40blood_products.py) 从独立指定的工作区重新读取包清单，检查每个项目的原始证据。
它不会运行归档中的程序、命令或启动器。每个包必须来自同一轮采集，缺项不能用另一次成功记录补齐。

## 如何运行

准备 Python 3.11 或更新版本、原始采集目录和采集时的 CX 工作区。
`CX_SHA` 与 `N2_SHA` 应由已选定的 CX 和第二代 CXC 二进制独立计算。
只有归档自报的摘要时，无法从摘要本身辨认发布者。输出路径要在采集目录之外，且尚未存在。

```bash
args=("$RUN" --source "$SOURCE" --cx-sha256 "$CX_SHA" --cxc-sha256 "$N2_SHA")
args+=(--require-lowered)
python3 tools/s40blood_products.py "${args[@]}" --output "$REPORT/strict-process.json"
python3 tools/s40blood_products.py "${args[@]}" --validate-cancellation --output "$REPORT/cancellation.json"
python3 tests/s40blood_products_test.py "${args[@]}"
```

以上命令用于提供 `loweredDefinitions` 的新候选，包括 blood7 和 nativeblood12 的组合。
回放 blood3 和 nativeblood9 的旧归档时，移除 `args+=(--require-lowered)` 这一行。
两种选项各自适用于整轮采集。新模式要求每个普通翻译单元的函数记录与计划成对出现，
默认的历史模式遇到任何一端都会拒绝。不根据首个单元、缺失字段或编译器路径推断模式。

第一个命令保留原进程解码规则，遇到返回值未决的 `execve` 会以非零状态退出。
第二个命令允许另行核对有完整取消证据的事件。两种模式均为普通 Native 构建，保留 S40 的原验收规则。
读取进行中的局部结果时，可追加 `--only 项目名 …`，保留原 `settings.json`、`source.json`、
`runner.sh`、两种 ABI 描述、各工作通道及通道中的 ABI 副本和指定项目目录。
局部诊断始终返回非零状态和 `accepted=false`。

## 如何读报告

- `productsPassed` 要求完整项目集合与已完成收据一致，所有产品的构建、测试结果和归档材料核对通过。
- `processEvidenceComplete` 还要求所有测试进程可核验。只有两个条件都满足时，`accepted` 才为真，退出值才为零。
- `incompleteProcesses` 列出有产品结果且缺少完整进程证据的项目。`errors` 标识无法通过核验的材料。
  `totals` 区分项目、已核验的进程证据、测试用例、翻译单元和模块提供方。
- `interruptedExecs` 保留独立核对后的未决事件及行号。每项仍为 `execResult=unresolved`，
  不作为成功启动或独立通过的测试计数。默认模式把原始行和原解码错误留在项目的 `interruption` 中。

当前工作区清单列出 133 个 Native 测试产品。候选的进程适配器测试在主动取消
`--child sleep` 时留下了 `execve(...) = ?` 和随后同一进程的 `SIGKILL`。
默认模式保留失败，不从父进程退出值推断该子进程启动成功。
显式取消核验只在有原始 `traceError` 的项目上调用[独立核验器](../../tools/s40blood_cancellation_trace.py)。
它检查真实父子进程、同一程序和参数、父进程收到的 `CLD_KILLED`、先后次序、另一次已完成启动且被取消的对照，以及父测试自己的正常退出。
其余已启动进程仍须逐项核对。

## 函数观察与冷构建计划

`loweringProfile` 为 `pre-optimization-lowir` 时，逐一打开已通过 SHA-256 校验的
`impactReport`，把其中的 `loweredDefinitions` 与同一单元的 `checkPlan[].loweredChanges`
配对。采用[全图核验器的相同检查](../../tools/s40blood_graph.py)，核对函数名与直接目标的
严格排序、两种函数摘要的格式、间接调用计数和冷构建原因。记录和计划必须保留
`reusable=false`。这一检查独立于前端语义观察预算，语义回退不能免除函数记录核验。
模块提供方和导入方继续核对模块证明，并拒绝夹带普通翻译单元的影响记录。

每个单元最多 12,288 个函数、32,768 条直接关系。紧凑 JSON 函数数组内容最多 6 MiB，
计算分隔逗号，排除两端的方括号。函数名和直接调用目标为 1 至 1,024 字节的可打印 ASCII，
每个函数的间接调用次数最多 1,048,576。完整记录要求冷计划使用 `no-compatible-history`。
保守回退只接受 `observation-budget`、`ambiguous-symbol` 和 `unavailable-lowering`，
且必须是空数组，计划标注当前一侧与同一原因。回退不能用来宣称该单元没有函数或行为变化。

- `totals.impactUnits` 与 `totals.moduleUnits` 区分两条证明路径。
- `loweredUnits` 是具有函数观察的单元数，分为 `loweredCompleteUnits` 和 `loweredFallbackUnits`。
  `products[包名].loweredFallbacks` 保留每一项回退的单元标识和原因。
- `loweredDefinitions`、`directEdges`、`indirectCalls` 和 `loweredArrayBytes`
  按翻译单元的采集记录相加，相同源文件在不同项目中可被重复编译。
  这些统计没有合并同名函数，也不等同于运行时执行次数。

采集期间可在已结束的项目上单独运行函数观察反例。该命令只做局部诊断。

```bash
python3 tests/s40blood_products_test.py "${args[@]}" --lowered-only cx-native-manifest-overlay-test
```

反例包含删除同一单元两侧的函数观察、重算对象报告和归档及标准输出摘要后再提交验证，
以及函数数目、直接目标数和字节预算的精确边界。

## 证据链与适用范围

1. 读取工作区和全部成员清单，核对每个单元实际读取的工作区源文件和头文件字节。
   对照清单、工作通道、完整产品目录和 `collection.json`，拒绝重复、缺失、混合工作目录和未结束的全量采集。
2. 每包要求 `test --package … --offline --json -j 1 --mode ordinary-native --bootstrap-stage S40 --compiler cxc --compile-device cpu --rebuild --impact`。
   将命令和标准流、原始进程跟踪、编译器身份、包依赖顺序、调度计数、编译和链接参数逐项对应。
   场景、状态与工作台三个图形产品使用 X11、libm、libc 的描述，其余使用 libc。
3. 按顺序只读解析 `proofs.tar.gz`，不解包到文件系统。核对每个对象的摘要、大小、依赖、诊断和影响事实，
   或核对普通模块扫描、提供方、导入映射和已记录的 BMI 摘要。模块按实际编译顺序检查，允许清单先列出消费者。
4. 对照 `testPlan` 与实际用例 ID、选择理由、结果、进程、程序摘要和注册执行器的原始重复记录。
   工具链测试自身调用的 CXC 与构建该测试的编译动作分开计数。
5. 核验原始归档摘要并输出各文件指纹，便于再次比对。采集器在项目结束后删除临时工作区。
   这里比对的是采集时读取的对象与映像摘要、链接器回读、实际进程和保留下来的报告。
   归档没有保存每个 ELF 或 BMI 的全部字节，无法重新加载这些文件，也不提供签名认证。

[反例测试](../../tests/s40blood_products_test.py) 使用实际的注册测试、普通测试和进程适配器收据。
它在独立临时目录中改动副本，覆盖错误工具摘要、清单缺失、重复项目、命令错配、缓存伪命中、
选择项漏报、程序身份不符、布尔值冒充状态码、重复记录缺少执行、错误 ABI、归档路径越界及符号链接等情况。

## 历史候选的独立补测

本节使用 `loweringProfile=legacy` 的旧归档和不含 `--require-lowered` 的参数。新候选需要
在原始采集中验证工具链用例的两个子命令，必须直接通过带有 `-ffreestanding -nostdinc`
的自有源编译和版本查询。新模式拒绝单独补测。

首轮 `cx-native-cxc-toolchain-tests` 中，`cxc/version` 通过，`cxc/compile_owned_source` 失败。
该包自己的构建完成了 44 个翻译单元。在包的测试进程中，第二代编译器收到
`-c fixture.cpp -o fixture.obj`，返回 1。原收据和失败进程保留在 `failedProducts`，
采集器没有为失败项目保存完整的产品证明归档。

补测只在无宿主头搜索的环境中添加 `-ffreestanding -nostdinc`。核验要求测试仍在独立临时目录
编译自有源文件，两个原始用例都运行且通过。指定相同 CX、CXC、启动器、标准和图形 ABI 描述，
对比两套源清单，要求唯一改变的文件为 `examples/cx-native-tests/cxc_toolchain.cpp`。
脚本对补测源码反向应用这一处已知参数变更，校验原始清单中该文件的摘要。它还逐项比对用例身份、
嵌套编译与版本查询、补测的全部原始构建证明，以及除耗时外的包解析计划。

```bash
extra=(--supplement "$TOOLCHAIN_RUN" --supplement-source "$UPDATED_SOURCE")
python3 tools/s40blood_products.py "${args[@]}" "${extra[@]}" --validate-cancellation \
  --output "$REPORT/separate-coverage.json"
python3 tests/s40blood_products_test.py "${args[@]}" "${extra[@]}"
```

`supplement.verified` 表示定向补测通过。仅当原始全清单中的其他产品全部核验通过、进程证据完备、
唯一原始失败与补测精确对应时，`separateCoverage.complete` 才为真。
即使满足这一条件，原批次的 `accepted` 和 `separateCoverage.singleRunAccepted` 仍为假，
命令仍退出 1。计数要分列原批次结果和后续补测。原始单轮全部通过需要对修正后的同一候选重新采集完整清单。

## 候选 12 的全量结果与文件核对

新一轮由同一份 CX `b304f94b613191c62351fc0a1e543ca0c6ddf7da3c72a11568a848d8fcf71e2b` 和 CXC `070b27b641bc8945980ecb81e41854ef0c07f10eb1c225b6c0210ed563e49243` 执行。使用四个独立工作目录，每个包内部限制为单路，耗时 1,242.856 秒。133/133 个项目与 239 个用例通过。工具链项目的两个用例直接通过。进程适配器有一次被中断的启动，显式取消核验确认了父子身份和终止信号，保留未决返回值。

4,607 个编译单元包括 394 个模块单元和 4,213 个带有完整 LowIR 观察的普通单元。后者没有预算回退。按单元累计为 1,514,345 个定义、3,006,044 条直接关系和 17,174 次间接调用。与 CX 自身的生产图分开计量。

从独立的安装目录和系统输入副本回放时，在第一节给出的 `args` 基础上运行以下命令。两个目录的内容需分别来自本次安装与本次 ABI 选择。

```bash
python3 -B tools/s40blood_products.py "${args[@]}" --validate-cancellation \
  --sdk "$SDK" --external-inputs "$EXTERNAL" --output "$REPORT/full.json"
python3 -B tests/s40blood_sdk_inputs_test.py --run "$RUN" --source "$SOURCE" --sdk "$SDK"
python3 -B tests/s40blood_external_inputs_test.py --run "$RUN" --source "$SOURCE" --external-inputs "$EXTERNAL"
```

`--sdk` 将采集时的 sysroot 相对路径映射至本机安装，复核驱动、SDK 清单成员以及每个实际读取的输入长度和内容。另加 `--external-inputs` 时，标准和图形头根分别对应 `include/` 和 `gui/`，直接链接的三个提供者分别对应 `abi/c`、`abi/X11`、`abi/m`。不加载这些库。完整重放核对了 1,708 个工作区输入、267 个已安装 SDK 输入和 9 个图形系统头。路径间接指向其他文件、内容更换及清单缺项的反例均被拒绝。只核对读到的 SDK 文件时无法证明安装全集一致，另用两代自举的 306 文件清单比对安装全集。

## 候选 13 的全量结果

[主文件位置样本](s40blood-primary-sample.md)的命令启用 `--require-primary`。仅当实际遍历截断时才有样本。按单元、项目和全集核对 `frontendTruncated` 与 `primarySamples`，每个已记录调用点在有目标和无目标的分类中正好出现一次。小型程序可完整观察，无需样本。模块走模块专用通道。

| 观察项 | 结果 |
| --- | --- |
| 同一套工具和单轮采集 | 133/133 个项目，239 个用例，4,607 个单元，四个隔离工作目录。每个包内部限单路。 |
| 模块 | 394 个模块相关单元，其中 353 个提供方。 |
| LowIR | 4,213 个普通单元记录完整，1,514,345 项定义，3,006,044 条直接关系，17,174 次间接调用。 |
| 不可复用的位置样本 | 4,205 份，42,605 个函数位置，317,623 个调用位置。其中 89,066 个调用有局部目标编号。 |
| 物理输入 | 1,708 个工作区输入、267 个 SDK 输入、9 个图形系统头，另核对三个直接库提供者。 |

采集耗时 1,281.299 秒。进程轨迹无未决启动。调用与定义按编译动作计数，跨测试项目的相同实现会重复出现。测试结果只属于本轮实际执行的项目和场景。原始报告 SHA-256 为 `cb86d20a19d42fe3a4b3a1e3af40b10a3ae271fc3e3eb6b96caa78bee29d00a5`。
