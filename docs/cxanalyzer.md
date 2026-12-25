# CxAanalyzer 首批自有事实引擎

CxAanalyzer 是独立 owning 分析上下文和查询引擎。公共头为 `cx/analyzer.hpp`、`cx/analyzer/context.hpp`，CMake 组件为 `CX::Analyzer`，原生工作区库包为 `cx-analyzer`。它直接消费真实 CXC 报告，不依赖 CXLINT，不调用编译器，不执行被分析程序。

本阶段提供报告中实际可表达的 CPP/C++、CPP2/Cpp2 类型与诊断子集。`fullCppChecker:false` 始终明确公开：它尚不能独立解析任意 C++ 源码并完成全部语言规则检查。

## 正常命令和材料

```sh
cx inspect analyzer capabilities --json
cx inspect analyzer analyze --root /workspace --documents buffers.json --facts editor.json --json
cx inspect analyzer query --root /workspace --from request.json --json
cxanalyzer typecheck --root /workspace --documents buffers.json --facts compiler-facts.json --json
```

`cxanalyzer` 是独立可执行目标和 native 应用包。CMake 将它安装到 `bin` 的 `EditorTools` 组件，公共库、头和 request schema 属于 `Development`。

`--documents` 包含明确的 snapshot 和 `documents`，每个绑定拥有 `source`、`text`、`version`，可选 `language`。也接受以源身份为键的绑定对象。`--source` 则只读取用户明确指定的文件，离线版本记为 0；不会从编译报告的嵌入路径自动打开源文件。

`--facts` 可重复，接受 JSON 或结构化 JSONL。支持实际 `cxc.editor-facts.v1`、`cx-compile-facts/1`、`cxc.lowir-facts.v1`、`cxc.diagnostic-facts.v1`、`cxc.overload.v1`，以及已经绑定当前缓冲区的 `cx-editor-facts/1`。`--from` 接 owning request，包含 documents、reports（每项直接拥有 report）和可选 query；结构见 `schema/analyzer-request.schema.json`。

Context 复制并拥有文本、类型、语义上下文、诊断和原因。材料身份按导入顺序分配，不使用摘要。相同数字 type ID 只属于其 report/material；多个材料在同一位置有事实时保留多个观察，不将它们按 spelling 合并或自动选择一个。显式 `materialId` 可选择某份报告。

## 类型与来源

```json
{"kind":"type","source":"main.cpp","offset":42,"version":3,"snapshot":7}
```

查询可用精确 byte offset，或 1-based byte `line`、`column`。`call` 和 `constraint` 使用相同位置合同。版本或 snapshot 不符返回 stale；没有绑定或没有事实返回 unknown。源点必须位于当前文本的真实 UTF-8 边界。CXC 没有报告跨度时，只保留零长度来源点。

类型结果保留 computed、declared、expected 和 CXC report type identity；新 CXC expectedContext 的 initializer/call-argument/return-value/conversion 来源原样保留。真实 callContext 参数和返回类型会解析同一报告的 type ID。约束参数/normalization 摘要保留，满足性始终 unknown/unavailable；没有类型的模板声明可查询其 constraint，不伪造 computed type。

computed 与 expected 的 spelling 不同不会自行变成类型错误。`compiler-type-mismatch` 必须来自编译器结构化诊断中的实际 conversion 事实；重载失败必须来自实际 ambiguous/no-viable-candidate 事件。诊断保留输入的有效严重级别、当前位置以及报告中的候选和转换原因。

## LowIR 原因路径

completed computed 阶段可以提供初始化、null/nullable dereference、signed range 和 index range 的结构化观察。初始化/指针/索引诊断保持 advisory，包含实际 slot、temporary、instruction 与阶段来源。`within-or-one-past` 不授予解引用有效性；未知的范围和未完成阶段不产生虚假安全结论。

```json
{"kind":"path","function":"f","toBlock":40,"snapshot":7}
```

path 查询只连接实际 feasibleCfg 中没有被显式 eliminated 的边，使用原始 LowIR block ID；entry 从 dense CFG 表准确映射到原始 ID。结果保留实际 eliminatedEdges、reportedReachable 和每条边的 instruction。它是报告 CFG 的保守路径，不是某个输入上确实可执行的路径证明，`concreteExecutionPath:false`。不完整的图不能证明不存在路径。

nativeStrictLifetime 的 proven-violation 转为独立错误，advisory/unsupported 与计数单列覆盖范围。nativeExceptionFlow 的 declared-handler-may-reach 与 path/issues 仅作为来源事实保留，不断言具体异常路径上的析构行为。

## 跨函数效应

使用 `{"kind":"effects","function":"f","materialId":"material-1"}` 查询 CXC 原生 program-local direct definition SCC closure。每份材料保留 LowIR symbol ID、实际调用位置、局部计数、传播后的 may-effects 和总体及每函数 coverage。递归闭包不重复累加局部统计，外部/间接目标依编译器实际边界报告，局部 symbol 只属于各自 Program。查询也可传 `symbol`。

## CXLSP / CXTSP 共享服务

CXTSP 默认启用共享 Analyzer；CXLSP 可通过 `workspace/didChangeConfiguration` 设置 `settings.cxlsp.analyzer.enabled=true`。导入当前事实后，CPP/CPP2 的标准 computed/declared/expected 查询可读取同一 owning Context；Cpp2 缺少直接观察时仍沿真实 exact source-map 路径查询，不新增推测。

只读扩展为 `cx/analyzerCapabilities`、`cx/analyze`、`cx/analyzerQuery`。后者可以使用 textDocument/version/position 查询当前原生类型、call、constraint；或明确选择 `compilerMaterial:0` 查询刚导入的原始 CXC 报告，例如真实 LowIR path。原始材料只在显式文本/版本/snapshot 绑定仍当前时可用，编辑、项目选择或依赖失效会释放它。

分析响应同时保留 compilerAnalyses，汇合的 diagnostics/pathReasons 带独立 analysisContext，使 reasonId 和 materialId 的所属关系明确。启用分析不运行编译器或程序，也不修改源代码。

命令退出 1 表示报告中有实际错误诊断；输入或参数错误退出 2。typecheck 在没有任何支持事实时也退出 2。退出 0 仅表示当前事实子集已处理，完整 C++ 类型检查能力仍为 false。

本批单元和 CLI 场景都是新增测试源码，微型报告明确为手写数据合同 fixture；没有执行编译器、测试或校验，也没有生成已构建/安装的声明。

`[analyzer]`、正常 `cx check` 材料消费、`cx inspect analyzer --project` 和 CXTSP 显式项目刷新现已接线，详见[本地工程分析路径](analyzer-project.md)。

## 原生查询扩展

当前 owning context 可通过 report-local materialId + typeId 查询 typeGraph，通过 callGraph/atomics 查询当前 Program 的真实调用及原子事实。ownership 和 explain 消费既有类型/诊断与原因材料。ctuEffects 仅在调用者提供显式已解析的 linker linkEdges 后合并各实际 Program 的 effect closure，不使用名称或相同数字 symbol ID 跨材料推断。
