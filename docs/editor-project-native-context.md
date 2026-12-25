# 项目上下文、原生语义摘要与拥有值快照

`cx ide lsp` 和独立 `cxlsp` 的内置服务支持下述正常请求。类型查询扩展也可用于同一 Session 的 TSP 入口；它们采用 `cx/` 方法名，不扩写标准 Type Server Protocol 的类型种类。

## 选择实际编译上下文

`cx/projectContext` 中的 `contexts` 来自现有本地编译数据库。只有明确包含 `target`、`configuration`（兼容 `profile`）、源文件以及 `arguments` 或 `command` 的行才成为可选项目上下文。服务不执行数据库中的命令。

```json
{"method":"cx/selectProjectContext","params":{"target":"app","configuration":"debug","source":"file:///workspace/main.cpp","snapshot":7}}
```

返回当前快照和拥有的 `compileContext`。省略 `source` 时必须只有一个匹配项；不存在、不支持或有歧义的选择会清除旧选择。`selected:false` 显式清除。过期快照会拒绝请求。目标或配置改变会作废旧语义事实和语义 token 缓存；原有 `cx/selectContext` 接口保留。

`workspace/didChangeWatchedFiles` 消费 provider 的显式 `dependencyGraph`、已解析 imports、源映射，以及编译数据库中明确提供的 `dependencies`、`generatedInputs`、`inputs`。项目配置或生成输入改变时保守清除工作区派生事实，并发出新的 snapshot 通知。依赖闭包仅用于解释已知边；服务不宣称它包含全部编译器依赖。

`workspace/didCreateFiles`、`workspace/didRenameFiles`、`workspace/didDeleteFiles` 也更新 Session。重命名迁移已打开缓冲区，保留未保存文本和版本；删除标记缓冲区，仍保留文本。这些通知不创建、重命名或删除磁盘文件。

## 层级符号与导入修复

明确 provider 符号可包含 `id`、`parentId`、`range`、`selectionRange`。当前文本、版本和 snapshot 都匹配时，`textDocument/documentSymbol` 根据客户端层级能力返回 DocumentSymbol 树或平面 SymbolInformation。重复身份、循环、无效 UTF-16 边界和越出父范围的符号不能建立虚假层级。旧点符号继续使用原有平面路径。

当前文档事实中的 `unresolvedSymbols:[{range,origin}]` 可生成普通 `textDocument/codeAction` quickfix。`origin` 与语义 completion 共用显式 header/module 合同；只对实际返回的范围和可表达的源文件前言生成 import/include 编辑。支持时返回带文档版本的 `documentChanges`，并与 CXFMT/CXLINT 已有回调的动作合并。没有 unresolved identity 或显式 origin 时不猜测库和模块。

## CXC 原生上下文查询

```json
{"method":"cx/nativeConstraints","params":{"textDocument":{"uri":"file:///workspace/main.cpp","version":3},"position":{"line":4,"character":10},"snapshot":9}}
```

也可在当前文档内用 `reportUnit` 和字符串 `typeId` 查询指定报告的类型身份。查询只读取已经绑定到当前文本、文档版本、工作区 snapshot 的 provider 事实，不接受请求附带的 `nativeFacts` 覆盖。

返回的 `contexts` 保留真实 `callContext`、`constraintContext` 和可用 `ownershipContext`。CXC 模板摘要包含参数位置、深度、种类、pack、实际 normalizationState 等；`satisfiability` 明确为 `unavailable`。没有 computed/declared/expected 类型的模板声明仍可保留真实零长度声明点，此时 `typeId:null`。悬垂引用观察的 owner 实体、引用种类、报告局部引用类型和 1-based byte ownerLocation 仅作为报告材料保留，不扩大来源范围。

`cx/nativeModuleFacts` 默认返回 `unavailable` 和 `cxcEmitterAvailable:false`，因为 CXC 尚无命名模块 AST 报告。调用方可明确提供 `report`，使用既有 `cxc.editor-modules.v1` source API，或在正常 `cx/updateFacts` 的 `nativeModuleReport` 中绑定它；报告必须属于相同本地 workspaceRoot，且报告中的每个文档精确匹配当前文本、版本和 snapshot。结果标为显式 observation report，不声称由当前 CXC 自动产生。只有报告中的真实 UTF-8 byte 范围可以转换为 LSP 引用。

## DAP 拥有值提供方

`DapSession` 的可选第三参数 `OwnedValueProvider` 接收 `OwnedValueFrame`：实际当前子进程身份、受控线程、stop epoch、由 stackTrace 分配的帧身份，以及 Engine 返回的原生帧。提供方返回拥有的 `OwnedValueSnapshot`，或不可用原因。该接口不提供任意地址读写，也不接收客户端指定 PID。

`scopes` 只在本会话实际启动且已停止的程序中，针对已返回的帧调用一次提供方；`variables` 读取已经拥有的值树，支持 named/indexed 和分页。嵌套对象、数组、Result、不可用和 optimized 值保持真实状态。resume、线程退出、下一次停止和 terminate 会释放值并使旧引用失效，引用不会跨停止复用。

默认平台 Engine 没有 locals 提供方，初始化能力 `cxdbg.stackVariables` 仍为 false；`scopes` 明确报不可用。注入的提供方只授予已有值快照展示能力，不授予表达式求值、变量改写或进程内存访问。

本轮仅新增源码和测试源码，未构建或执行这些用例。
