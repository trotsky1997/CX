# CXLSP 当前文档的类型事实与编辑器方法

CXLSP 的正常 stdio 入口已接当前文档上的类型事实导入、关系图、typed rename、
Code Lens 与 inlay hints。服务消费明确提供的观察数据，本轮没有为编辑请求启动
编译器。CXC 原生语义报告提供的实际类型已经接入；未发出的事实保持不可用。

`cx/updateCxcFacts` 接收明确的报告、当前 snapshot 和编译输入缓冲区绑定：

```json
{
  "snapshot": 12,
  "directory": "C:/project",
  "documents": {
    "file:///C:/project/main.cpp": {
      "version": 7,
      "text": "the exact current unsaved buffer"
    }
  },
  "report": {}
}
```

`report` 应替换为真实报告。当前接受 `cxc.editor-facts.v1` 原生语义报告、
`cxc.compile.v1` 的 `diagnostics` 数组、明确解析的
`cxc.diagnostic-facts.v1` / `cxc.overload.v1` 记录或记录数组，以及
现有 `cx-editor-facts/1` normalized provider 对象。`directory` 只用于明确解析
报告内的相对文件名；省略时不猜测编译目录或按同名文件匹配。

绑定必须对应已经打开的文档，并与其当前文本和版本完全相同。导入不会创建、
替换或关闭当前文档集合。报告中的文档也必须属于这批明确绑定；normalized
provider 没有自带文档版本时，导入层使用明确的调用者绑定版本。调用者负责提供
该报告实际对应的编译输入；服务没有把这个关联冒称为重新编译或密码学证明。
成功后返回新的 snapshot、producer、文档数量与实际 limitations。

原生语义报告使用实际 CXC 文件位置与报告内的类型表，例如：

```json
{
  "format": "cxc.editor-facts.v1",
  "unit": "C:/project/main.cpp",
  "columnUnit": "byte",
  "types": [{"id": 3, "spelling": "int", "kind": "integer"}],
  "entities": [],
  "observations": [{
    "file": "C:/project/main.cpp", "line": 1, "column": 5,
    "kind": "declaration", "name": "value",
    "computed": 3, "declared": 3, "expected": null
  }]
}
```

`line` / `column` 为 1-based，列按 UTF-8 byte 计算。服务只在报告文件路径与
明确绑定的当前缓冲区相符时转换到 0-based UTF-16。类型 ID 只在当前报告的
`types` 内解析；同值 ID 在另一次报告中不代表相同类型。缺失或未知 ID 保持
null，并报告 limitation。位于 UTF-8 字符内部或缓冲区之外的位置不被取整。

当前原生报告的点位置以零长度 `range` 保留。普通 hover 在该精确点命中，TSP
请求使用相同的零长度范围；服务不会从 `name` 文本推算 identifier 的结束位置。
`entity` 点本身没有形成重命名所需的精确 token 范围、稳定身份域或引用覆盖。
因此这些点提供类型查询，不生成 rename/ref，也不生成 identifier 末尾的 inlay。

原生 observation 可以显式附带前端已经分类的 conversion：

```json
{
  "file": "C:/project/main.cpp", "line": 2, "column": 42,
  "kind": "expression", "computed": 3, "declared": null, "expected": null,
  "conversion": {"kind": "float-to-int-domain", "destination": 1}
}
```

当前消费 `integer-range-exclusion`、`float-width-reduction`、`float-to-int-domain`
三类真实转换。computed 与 conversion.destination 都必须在本报告类型表中有
实际 spelling。服务不通过字符串判断类型宽度，也不从未知 conversion 推导窄化。
导入使用已有 CXLINT `typed_rule_findings(NarrowingFact)`，得到一致的
`cx.narrowing-conversion` 规则、消息与 warning 严重级别（LSP severity 2），
`source` 为 `CXLINT`。data 保留 CXC origin、conversionKind 和真实报告内类型 ID。

诊断范围是来源确切的 UTF-16 零长度点，不扩成猜测的 token/expression。未知
文件、不可定位字节列或缺失目标类型不生成诊断；其他可用的 computed/declared/
expected 观察继续保留。conversion.destination 不会自动填充 TSP expected，
窄化规则也不提供猜测的修复编辑。

这些诊断走普通 publishDiagnostics 与 textDocument/diagnostic。已有设置
`cxlsp.lint: false`、`{enabled:false}` 或 `{rules:"-cx.narrowing-conversion"}`
同时控制本地 lint 与导入的 typed lint；开启及规则选择复用 CXLINT 的 selection。
只改变 lint 开关时保留当前已绑定报告，立即隐藏或恢复诊断；目标/配置上下文
变化仍使旧报告失效。新的未保存文本只有在显式绑定的 sourceText 和 version
完全对应时才发布导入诊断，后续编辑会清除旧窄化观察。

真实 diagnostic v1 中的 `facts[].kind == "conversion"`、`actualType` 和
`expectedType`，可以在报告明确的 `start` / `end` byte highlight 范围上提供
actual/expected 类型。转换诊断不能产生 declared 类型。缺失范围、未知列单位、
未绑定来源或无法精确转换的位置不会生成类型范围。消息字符串不参与坐标或
类型恢复。

`cxc.overload.v1` 的候选、选择、声明与转换排名通过
`cx/overloadDecisions` 返回；签名字符串不会被解析成表达式类型或稳定符号 id。
这些 diagnostic/overload 记录自身不提供通用表达式类型、完整声明类型、模板语义
或跨文件推导；原生语义报告只按其实际发出的 observations 提供相应类型。

C++ 的显式类型使用 `cx.native-type/1` 扩展对象：

```json
{
  "kind": "cx.native-type/1",
  "provider": "cxc",
  "spelling": "const char*",
  "origin": "diagnostic-conversion"
}
```

`typeServer/getSnapshot` 返回当前 snapshot。`typeServer/getComputedType`、
`typeServer/getDeclaredType`、`typeServer/getExpectedType` 使用已有 TSP
`snapshot` 和 `arg: {uri, range}` 路径，只返回明确存在的相应对象；缺项是 null。
C++ 返回的是上述声明的扩展，不伪装为 Python class/module 类型。`cx/type`
保留自身 C++ 视图，分别报告 `hasNativeTypes` 与 `hasOfficialTypes`。
`cx/typeAvailability` 返回当前文档三类事实的实际可用标志和 limitations。
转换范围和原生语义点也接入普通 `textDocument/hover`，标明实际类型及观察来源。

`cx/includeGraph` 从当前未保存文档生成 include/import 关系，返回 edges、
unresolved、dependents、snapshot 和各文档版本。解析限定在已打开文档，包含
显式 include paths 与选中既有 compile database 的 include 参数；没有文件
系统搜索或编译器执行。引用 Lens 与关系图使用的源码扫描会跳过注释及字面量，
包括多行 raw strings，并记录可识别的 module / partition 名称。

关系图中的目标是 `open-document-candidate`。`active: null` 和
`compilerDependencies: false` 明确保留预处理条件与宏展开的未知状态。
`textDocument/documentLink` 导航到这些明确的当前文档候选；不会把候选关系
冒称为已经执行过的编译依赖图。

`textDocument/prepareRename` / `textDocument/rename` 需要 provider 明确提供
`identity: {provider, id}`。id 应来自真实 canonical declaration 与明确的
report/TU identity domain；相同名称或签名不能生成该身份。一个 symbol 可提供
selectionRange、definition、declaration 和 references。引用目标必须有明确
版本，或者在当前 provider 文档集合中有对应版本。

重命名只编辑这个显式身份关联的已报告 token，返回携带版本的
TextDocumentEdit。所有目标文档必须打开且版本有效；重叠、文本不匹配、
模糊身份、关键字或不支持的替代标识符会被拒绝。当前替代标识符限定为 ASCII。
没有完整跨工作区重构或未知引用覆盖声明。Cpp2 目标继续走已有精确 source-map
消费路径，编辑的是当前原文件，生成物版本不会移植到原文件编辑。

`textDocument/codeLens` 显示实际绑定的局部引用数量，或 provider 已提供的引用。
源码模型结果标为 local references，不把词法绑定当成编译器稳定身份。
Lens 调用 `cxlsp.showReferences`；VS Code 示例客户端已经将该命令接到实际
reference peek。服务不执行来自任意事实数据的 runnable/test 命令。

`textDocument/inlayHint` 仅使用当前 provider 的显式 computed native 类型，
在实际范围端点显示类型及来源。零长度语义点、书写类型和缺失计算事实不会
生成推导提示。
新报告或上下文变化会给支持刷新能力的客户端发送 Code Lens / inlay refresh
请求，并发布 TSP snapshot 变化。该能力没有额外 compiler inference 声明。

初始化能力与这些实际方法同步，formatter/lint 回调的调用者控制继续保留。
单测源码覆盖实际 LSP 分发、导入绑定、未知范围、TSP 查询、scope identity、
UTF-16、Cpp2 source map、未保存关系图、原始字符串、版本化编辑和刷新请求。
本轮没有编译、运行服务、启动编辑器、执行测试、哈希核验、交叉审查或基线操作。

CXC report-local entity ID 现可携带已绑定声明位置，`textDocument/declaration` 使用这些准确 UTF-16 源点，TSP 扩展保留 report entity identity 和声明位置。仅当同一报告有已绑定的真实 declaration observation 才返回位置；声明身份不会用于编辑范围或跨报告 rename。

`cx/updateCxcFacts` 也接受明确提供的 `cxc.lowir-facts.v1` localInitialization 报告。CXLSP 对当前绑定文件复用 CXLINT 的 LowIR 导入和 `cx.uninitialized-local` 规则，显示实际源点与 advisory provenance。
