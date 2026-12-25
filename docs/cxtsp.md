# CXTSP：CPP/C++ 与 CPP2/Cpp2 类型协议

`cx ide tsp` 默认启动自有 CXTSP。它为 **CPP/C++ 和 CPP2/Cpp2** 提供 Type Server Protocol 请求、拥有的原生类型描述和版本化类型快照。它复用 CXLSP 的当前缓冲区、工作区、项目选择和本地 framed JSON-RPC 传输。

```sh
cx ide tsp --root /workspace --stdio
cx ide tsp capabilities
cx ide protocol serve --kind tsp --root /workspace
cxtsp --root /workspace --stdio
cxtsp --capabilities
```

独立 `cxtsp` 由 CMake 的 `CX_STANDALONE_TSP` 或 `CX_STANDALONE_EDITOR_TOOLS` 选项登记；共享组件为 `CX::TSP`。正常 native `cx` 包包含同一 service 实现。`--target`、`--profile`、`--release` 选择真实配置；本地 IPC 继续使用 `--transport ipc --endpoint <明确端点>`。初始化的 serverInfo 名为 `CXTSP`，公开能力列出 `cpp`、`cpp2` 和实际可用的方法。

支持的标准请求是 `typeServer/getSupportedProtocolVersion`（0.4.1）、`getComputedType`、`getDeclaredType`、`getExpectedType`。例如：

```json
{"method":"typeServer/getComputedType","params":{"snapshot":4,"arg":{"uri":"file:///workspace/main.cpp","range":{"start":{"line":3,"character":8},"end":{"line":3,"character":8}}}}}
```

CPP/CPP2 返回显式的 `cx.native-type/1` 原生扩展：真实 CXC spelling、reportUnit 和仅属于该报告的 reportTypeId。服务不把 C++ 类型包装成 Python class/module。缺少 computed/declared/expected 观察时返回 null。CXTSP 默认使用共享 CxAanalyzer；CXC 实际非宏标识符可携带物理半开 byte-range，当前文档中的内部位置或完整范围都可查询。未知范围保持源点，已知 CPP2 exact source map 可承接对应的生成范围。

原生事实可以通过 `cx/updateCxcFacts` 导入实际 `cxc.editor-facts.v1`、`cx-compile-facts/1` 等已有报告，附带当前文档的明确文本/版本绑定。已规范化、带快照和精确文本的 `cx-editor-facts/1` 可通过 `--facts` 或 `cx/updateFacts` 提供。服务本身不在初始化时执行编译器。旧 overload/diagnostic/LowIR 报告只能表达它们实际包含的子集，不构造缺失的全类型推导。

`cx/typeSnapshot` 同时返回 declaredType、computedType、expectedType 和实际声明材料。`cx/nativeConstraints` 查询真实 call/template/ownership 上下文；模板摘要不等于约束满足性证明。相关字段见[原生上下文协议](editor-project-native-context.md)。当前文本、文档版本、全局 snapshot 均须匹配，编辑会使旧事实失效。

CPP2 的生成 C++ 类型观察仅通过现有显式 `sourceMaps` 映射回原始 `.cpp2`。原始和生成文档都必须已打开并精确匹配 provider 的文本、版本和快照；范围必须落在有效 UTF-16 边界，且 exact segment 能映射该实际观察。结果保留原始 report type 身份和 sourceMapping 材料。没有映射、冲突映射或过期生成文档时，不将生成代码位置冒充为 CPP2 来源。

`cxtsp` 与 `cx ide tsp` 的能力和选项仅面向 CPP/CPP2。通用协议保留既有显式入口 `cx ide protocol serve --kind tsp --provider python-facts --facts <明确旧报告>`；它不属于 CXTSP 的语言能力。CXTSP 拒绝其他语言记录更新以及 Python search-path/import 方法，现有兼容实现没有扩展。

本次新增 native service、独立入口与测试源码；未构建或运行。

正常工程的 check 材料、显式 `cx/loadProjectFacts` / `cx/refreshProjectFacts` 和三项编辑器材料查询见[本地工程分析路径](analyzer-project.md)。编译器调用须由显式项目刷新触发，不属于服务初始化或自动后台动作。
