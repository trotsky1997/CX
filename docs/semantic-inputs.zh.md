# 语义索引的输入证据与 Cpp2 位置

`cx inspect ast --compiler clang --json` 和需要 Clang AST 的非缓存语义查询会先完成选定工程的构建，再根据本次构建的输入观察建立索引。`importers`、`affected` 使用依赖图，`resolutions` 使用 CXC 的重载报告。显式输入对象从该次构建传入，包含所记录的源码、头文件与查找范围。索引前后重新核对这些观察，输入变化返回 `stale`，保留此前的索引和命名基线。

## 输入协议和升级

每份新索引带 `inputSchema: 2` 和 `inputValidation`。前者标识当前索引的输入绑定约定，与编译上下文的 `contextSchema: 1` 分开。后者包含：

| 字段 | 含义 |
| --- | --- |
| `format` | 输入检查协议 `cx-semantic-inputs/2`。 |
| `factsProtocol` | facts 缓存协议号 2。 |
| `phase` | `indexing`，表明以下范围对应创建索引时的检查。 |
| `proof` | 本次输入观察的不透明证据标识。 |
| `inputs` | 该观察覆盖的输入数量。 |
| `externalInputsChecked` | 产生该索引时是否核对了外部输入。 |
| `workspaceComplete` | 本次工作区输入观察是否完整；不完整观察不参与 facts 缓存复用或写入。 |
| `scope` | 适用范围及未完整覆盖的条件。 |

native 路径携带实际 Clang 编译依赖，检查工程外头文件和头文件查找目录。模块路径核对本次工作区观察，并在 `scope` 中说明外部范围。创建索引时的核对结果与缓存读取时的时效检查分别报告。

v2 使用独立缓存键。升级后，缺少当前 `inputSchema` 或输入版本标记的旧索引要求用 `cx inspect ast` 刷新，旧语义差异基线要求用 `cx inspect ast --save NAME` 重新捕获。已有 v1 facts 不会成为 v2 的温缓存命中。这覆盖旧版本把头文件 B 的事实存到 A 的动作键下的情况：即便后来恢复 A，也需要重新取证。`proof` 是输入证据 ID，不是形式化定理。

```bash
cx inspect ast --compiler clang --save api --json > api.json
cx inspect query calls decode --cached --require-match --json > calls.json
# 修改源码或头文件后重新建立索引并比较。
cx inspect diff --semantic --since api --compiler clang --json > changes.json
```

## Cpp2 的只读索引

已经配置 CX cppfront 的 native 项目使用同一入口。CXC 先按选定的 Strict/Verified 构建接受生成的 C++，内部不可变对象将该次 action、实际输入与生成结果交给 Clang 索引。Clang 直接读取同一份生成物；缓存 JSON 保存可查询的证据元数据，不能单独授权复用。

`sourceVerification.format` 为 `cx-cpp2-index-replay/1`，`compiler` 记录接受该构建的 CXC，`proof` 是输入证据 ID。顶层 `compiler` 记录实际读取 AST 的 Clang。Clang 的预定义宏、ABI 与语义事实应按该前端解释；需要 CXC 实际重载选择时使用 `cx inspect query resolutions`。

回归覆盖 native static、Cpp2/h2 与普通 C++ 混合单元。module、PCH、native generator 和 LSP replay 返回明确的未支持结果。pure 模式另列为待验。现有 Strict 转译检查继续生效，允许的索引输入由本次成功 CXC 构建产生。

## 原文件与生成位置

Cpp2 行映射只提供行精度时，行对应原文件，列为 1，`locationPrecision` 为 `line`，原文件行不带字节偏移。无法确定原行的 synthetic 内容以生成文件的 source、label、行列显示，`locationPrecision` 为 `generated`。`generatedLocation` 保存实际生成位置、生成文件中的偏移以及逻辑源文件身份。自动修改工具应根据位置精度决定是否可以应用字节编辑。

## 缓存读取的范围

`--cached`、项目 RPC 与 MCP 从同一份已记录索引读取查询结果，保留上述证据字段。`freshness` 另行核对记录的本地工作区输入，包括原始 `.cpp2` 与 `.h2`。`inputValidation` 与 `sourceVerification` 保留产生该索引时的观察范围。需要重新检查编译器、生成物和外部输入时，运行非缓存语义查询或 `inspect`。归档证据和缓存元数据分别保留其产生时的工具与输入身份。

相关回归：[编译上下文](../tests/analysis_context.py)、[源码绑定](../tests/analysis_source_binding.py)、[头文件变化](../tests/analysis_headers.py)、[旧缓存升级](../tests/analysis_headers_upgrade.py)、[原生输入边界](../tests/analysis_native_inputs.py)、[Cpp2 生成物复用](../tests/cpp2_index_replay.py)、[Cpp2 原文件时效](../tests/cpp2_cached_inputs.py)、[生成目录同名头文件](../tests/cpp2_preexisting_shadow.py)。这些观察限定所选构建和输入，尚未提供任意并发写入下的完整原子快照保证。
