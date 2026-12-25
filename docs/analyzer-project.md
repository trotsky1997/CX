# 本地 CX 工程的 CxAanalyzer / CXTSP 材料路径

`[analyzer]` 现在由正常项目 schema 和 target overlay 接受，并进入 `cx check` 的真实编译与报告路径。默认关闭；开启后默认单独采集 CXC native semantic facts，原编译命令和退出状态保留。

```toml
[analyzer]
enabled = true
on-check = true
semantic = true
compile-device = "cpu"
lowir = false
fail-on-error = false
report = ".cx/analyzer.json"
dependencies = ["schema/messages.schema"]

[analyzer.diagnostics.severity-overrides]
"CxAanalyzer.uninitialized-local" = "error"
```

`semantic` 复用每个实际编译单元的 argv，构造独立 `cxc emit editor-facts [上下文参数] --backend=native --compile-device=<device> SOURCE` 调用。`compile-device` 支持 `cpu`、`gpu`、`auto`，默认 `cpu`。可将 `compiler` 指向 CPS 安装的本地 `cxc-cuda`。同一选项用于命令行和协议的显式刷新。产对象/汇编/预处理动作、对象和依赖输出参数、旧 emit 参数会移除；预处理、标准和目标参数保留。只支持明确的本地 CXC 和单个 C++ 输入，不执行 shell command，不展开 response files，不生成另一个对象文件。不支持的参数、前端语言功能或编译器会留下 unsupported 原因。

可选 `compiler` 是明确的本地 CXC 可执行文件路径，默认使用当前实际选择的 CXC。它不触发安装或工具链获取。`lowir=true` 或原 `--compile-facts` 继续使用既有 native LowIR 路径和其明确的配置边界；它可能拒绝需要 hosted frontend 的配置。`semantic` 默认不强行改变正常编译的 backend。

正常 check 将材料写到 `.cx/compile_facts.json`，包含实际 source/compilerSource、argv、directory、target、profile、package，以及受限的本地输入文本绑定。原始 CPP2 和真实生成 C++ 文件分别保留。工程分析仍逐 translation unit 进行，不合成跨 TU 语义。

`summary.analyzer` 和 `.cx/analyzer.json` 汇合真实分析结果。材料存在时，`units[].semanticExecution` 展示词法、作用域查询和类型结构比较各自的请求设备、实际设备和状态。词法文件数统计非空的处理实例，含进入预处理器的头文件。只有显式 `fail-on-error=true` 才让新增分析的错误阻止成功的 check；原编译器失败始终保持原有状态。diagnostic policy 复用独立 CxAanalyzer policy：已知 advisory 规则可筛选或改严重级别，证据不改变；原始编译器和 proven lifetime 错误不被归入虚构的可关闭分组。

## 读取与显式刷新

```sh
cx inspect analyzer analyze --project --root /workspace --json
cx inspect analyzer query --project -p app --target linux-x64 --query query.json --json
cx inspect analyzer analyze --project --root /workspace --refresh --json
cx inspect analyzer capabilities --project --json
```

默认只读取已有本地材料。`--refresh` 才使用记录中的真实 argv 重新采集语义；不会调用依赖解析、生成器或安装流程。缺少记录、target/profile/package 不匹配、配置或声明依赖已改变时，先返回明确原因，不能把旧命令冒充为当前工程上下文。此工程编排入口属于 `cx inspect analyzer`；独立 `cxanalyzer` 继续支持 owning facts/request 的独立分析入口。

输入绑定覆盖 manifest、声明依赖和实际 CXC 观察中出现的项目内文件；它不是完整编译器输入库存。SDK/项目外文件不自动打开，未知覆盖单列。输入正文用于当前材料失效，不计算或核验任何摘要。

## CXTSP / CXLSP 请求

`cx/projectContext` 会列出正常 CX check 发布的真实 target/profile/source 编译上下文。可以先用 `cx/selectProjectContext` 选择一项，再请求：

```json
{"method":"cx/loadProjectFacts","params":{"snapshot":4,"textDocument":{"uri":"file:///workspace/main.cpp","version":2}}}
```

`cx/loadProjectFacts` 只导入当前保存文本仍匹配的本地材料，不运行编译器。`cx/refreshProjectFacts` 使用相同请求形状，只有选中工程明确开启 `[analyzer].enabled` 和 `semantic` 才可执行 CXC。可选 `translationUnit` 明确选择当前 header 所属的实际 TU。需要先保存参与绑定的缓冲区；未保存文本可以继续使用已有的显式外部报告导入 API。

加载后，computed/declared/expected、call、constraint、ownership 以及 Analyzer 原始材料查询使用真实 CXC 报告。报告局部 type ID 不跨材料合并。`cx/nativeTypeGraph` 返回当前原始报告的有界类型结构；其 typeShapeQueries 仅展示同报告、返回图内身份的 equal/different/unknown 观察，不推导 C++ 类型可转换性。

`cx/moduleDependencyContext` 描述选中上下文里实际 CX 构建图的 modules/headers/sources 材料；缺少 named-module AST 或解析身份时保留限制。`cx/cpp2GeneratedLocations` 只反向查询已明确提供、双缓冲区仍当前的 exact sourceMaps，不在端点之间推测位置。

CPP2 `#line` 的 presumed point 不变成原始 CPP2 精确列。原始 CPP2 改变时必须先通过正常路径生成其 C++；有当前 exact mapping 时保留该映射，否则只保留实际生成材料并明确原始查询不可用。CXC 提供真实物理 identifier byte range 时，按其物理文件和字节范围绑定，范围不扩大为整个表达式。

项目材料、配置、声明依赖、生成输入或已打开 source 改变时，现有 watched-file / document-change 路径会作废 provider facts、Analyzer raw materials、类型与诊断缓存。刷新不把旧材料重新贴上新版本。

本批仅新增实现与单元/CLI测试源码，未编译或运行。
