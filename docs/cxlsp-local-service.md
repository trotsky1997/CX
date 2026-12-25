# CXLSP 本地语言服务

`cx ide lsp` 的默认入口是 CX 自有 CXLSP。该入口直接启动语言服务，打开编辑器
会话不先创建构建计划、不先运行编译器，也不先生成 compilation database。
另有专属 `cxlsp` 组件入口。历史 clangd 服务通过 `cx ide lsp --provider clangd`
显式选择，继续使用原有兼容路径。

```console
cx ide lsp --root /path/to/workspace
cx ide lsp --root /path/to/workspace --facts /path/to/editor-facts.json
cxlsp --stdio --root /path/to/workspace --target desktop --profile debug
```

以上命令是后续使用入口；本轮没有启动服务或执行这些命令。

需要显式本地 socket / named pipe 时，可使用
`cx ide protocol serve --kind lsp --transport ipc --endpoint ... --root ...`。
端点命名、当前用户访问规则、单连接生命周期与客户端字节封装见
[IPC 入口说明](protocol-ipc.md)。

## 实际请求路径

stdio 采用现有有界 `Content-Length` JSON-RPC 消息。`serve_session` 把每个帧送到
`lsp_message`；服务 stdout 只输出协议帧，启动与帧错误写 stderr。Windows
组件从 `CommandLineToArgvW` 保留 Unicode 参数，协议流使用 binary 模式。

初始化复用工作区层，接受 `rootUri`、多个 `workspaceFolders` 和
`initializationOptions`。位置协商声明 UTF-16，文档保留 UTF-8 文本；增量修改
经过现有位置转换，跨越半个 surrogate 的修改被拒绝。文档版本必须递增，
查询携带的旧版本返回 `ContentModified`。

`didOpen`、`didChange`、带文本的 `didSave` 实际刷新当前文本的源模型和诊断。
`didClose` 清理本地文档、撤下旧 provider 文档并发送空诊断。没有为关闭后
重新打开的同版本缓冲区自动复用旧编译器事实。

| 能力 | 当前可用范围 |
| --- | --- |
| 文档符号 / 工作区符号 | 当前打开的 C/C++/Cpp2 文档；从源码提取的声明，或当前显式 provider 事实。 |
| 悬停 | 无歧义局部名字对应的书写声明；有当前 provider 悬停时优先消费其结果。 |
| 定义 / 声明 | 词法作用域内明确的局部关联；不为同作用域重载、成员访问和不明确限定名猜测目标。 |
| 补全 | 当前作用域中已出现的声明，按当前位置的前缀给出实际 `TextEdit`；可叠加当前 provider 的补全。 |
| 签名帮助 | 能明确关联的本地函数声明及调用，按顶层参数分隔符选择参数；有当前 provider 签名时优先消费。 |
| 语义 token 协议 | 实际源码 token 和已关联声明的分类，按 UTF-16 输出相对编码；跨行注释/字面量拆成单行片段。该分类不宣称执行了 CXC 类型推导。 |
| 诊断 | 自有词法错误、CXFMT 错误、CX lint 结果和版本有效的显式 provider 诊断；支持版本化 push 与带 resultId 的 pull。 |
| 全文 / 范围格式化 | 默认内置 CXFMT，使用当前未保存文本与客户端缩进选项；范围请求只返回位于精确请求范围内的实际 byte edits。 |
| 代码操作 | CX lint 已提供安全 edit 的规则生成 quickfix，WorkspaceEdit 携带当前文档版本；不生成未经规则提供的修复。 |
| 引用 | 显式 provider 已提供引用时消费其结果；没有本地完整语义引用索引声明。 |
| 重命名 | 显式 provider/id 身份和当前版本充分时返回版本化编辑；不使用同名查找生成引用。 |
| 关系与导航 | `cx/includeGraph` 和 document links 消费当前未保存文档的 include/import 候选；保留预处理活动未知状态。 |
| Code Lens / inlay hints | 引用 Lens 有实际 VS Code 点击命令；类型 hints 只消费明确的当前 provider computed 类型。 |

局部源模型按注释、普通/原始字面量、声明和词法作用域组织当前缓冲区。
模块与 `import std` 会记录为有来源的源码事实；记录 import 不代表已经解析
标准库或完成模块编译。`cx/type` 的本地扩展只报告书写类型，带
`provider: cxlsp-source`、`kind: written-declaration`、`computed: false`。

`cx/updateCxcFacts` 已接真实 CXC diagnostic/overload 报告与明确提供的 normalized
provider，支持绑定当前缓冲区的有限类型查询。`docs/cxlsp-typed-facts.md` 说明
实际字段、C++ TSP 扩展、版本条件和不可用范围；通用 CXC 全类型 emitter 仍是独立工作。

没有完整预处理、模板实例化、重载解析、跨文件类型推导或 CXC Strict 编译
调用。遇到源模型上限会报告截断并把补全标为 incomplete。TOML 使用实际
CXFMT 前端诊断/格式化，不套用 C++ 声明模型。

## 工程与 provider 上下文

工作区根和声明在根内的成员读取实际 `cx.toml` 元数据，包括 package、原生
源、依赖与生成配置。多个编译上下文保留来自现有 `.cx/compile_commands.json`
或 `compile_commands.json` 的原始参数、目标、profile 和生成来源字段。
这些参数用于上下文查询，服务不执行它们。清单声明与已有 compilation
database 不被冒称为新构建或新的依赖解析结果。

初始化或 `workspace/didChangeConfiguration` 可指定：

```json
{
  "cxlsp": {
    "target": "desktop",
    "profile": "debug",
    "lint": {"enabled": true, "rules": "cx.style.*,-cx.style.tabs-indent"}
  }
}
```

`cx/projectContext` 返回工作区与成员元数据；`cx/documentContext` 返回当前文档
版本、全部匹配编译上下文及选中标志；`cx/sourceModel` 返回局部声明、书写
类型、module/import 记录和截断状态。`cx/selectContext` 接受 `target` 和
`profile`，实际切换会话并撤下旧上下文的 provider 事实。

显式 `--facts` 和 `cx/updateFacts` 接受现有 `cx-editor-facts/1`。后者可携带
`context`，必须与当前 `cx/projectContext.selected` 一致。provider 文档必须
携带与打开文档相同的版本；源文本变化，包括相同版本的 `didSave` 文本变化，
会撤下该文档的旧 provider 事实。供给事实仍是明确输入的观察数据，不替代
CXC 原有的编译授权或材料保护。

Cpp2 生成物的诊断经现有 source-map 消费路径映射回原文件；定义、声明、引用
的 Location 也实际接入 `cpp2_editor_location`。映射需要明确、无冲突的
范围，原文件的 provider 版本必须有效。编辑或关闭原文件后撤下相应映射，
不把过期生成坐标移植到新文本。服务没有通过编辑生成文件实现修复。

取消在请求之间协作处理，不抢占同步 handler；没有声明 work-done progress
或后台索引。服务只打开明确选定的本地工作区元数据和客户端给出的缓冲区，
不遍历第三方目标，不访问网络 provider。

## 编辑器源码

`editors/vscode-cxlsp` 包含实际 VS Code language-client 扩展源码，默认命令为
`cx ide lsp --provider cxlsp`，也可通过 `cxlsp.launcher: standalone` 选择独立组件。
它将目标/profile/lint 设置送入初始化与配置通知，并转发清单/编译上下文变化。
显式 clangd 选择只作用于 `cx` launcher。该客户端使用
[Microsoft language-client 9.0.1 的 stdio 接口](https://github.com/microsoft/vscode-languageserver-node/tree/release/client/9.0.1/client)。
本轮未安装依赖、打包或启动该扩展。

Emacs 的 `editors/eglot-cxlsp.el` 提供 Eglot 命令配置；加载后在 C/C++ 缓冲区
调用 `eglot`。其他 LSP 客户端也可把 stdio 命令设置为 `cx ide lsp` 或
`cxlsp --stdio`。协议依据为 [LSP 3.17](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/)。

## 源码测试入口

`tests/cxlsp_session.cpp` 链接普通 CX 实现对象并排除 `main.cpp` 与各独立组件
main，参数为 `tests/fixtures/cxlsp`。固定微型工作区包含一个成员、两个 profile
的 compilation database 条目和声明的生成来源。

八组用例覆盖当前文本查询/声明与局部类型、UTF-16 增量与错误位置、真实工程
上下文切换、原生 provider 生命周期、字面量隔离与重载歧义、Cpp2 诊断/定义
映射及过期撤下、原生格式化/lint 编辑和版本、帧/取消/关闭生命周期。
`tests/cxlsp_stdio.py` 另提供未来对 `cx ide lsp` 默认路由和独立组件的进程级客户端。
这些源码均未编译、未运行；没有执行采集、哈希、审查、基线或额外校验。

在支持 `completionItem.resolveSupport` 的客户端中，CXLSP 可在 `completionItem/resolve` 按需返回 `detail` 和 `documentation`。解析使用初次补全绑定的文档版本、编译快照和符号身份。插入编辑在初次补全中返回。文档改变后，客户端可重新请求补全。 [LSP 3.17 补全协议](https://raw.githubusercontent.com/microsoft/language-server-protocol/gh-pages/_specifications/lsp/3.17/language/completion.md)

`workspace/willRenameFiles` 可为打开的 C、C++ 与 Cpp2 文档规划当前工作区内的引号式本地 include 修改。重命名和移动均由客户端执行。返回的版本化文本编辑在移动前应用。 [LSP 3.17 文件重命名协议](https://raw.githubusercontent.com/microsoft/language-server-protocol/gh-pages/_specifications/lsp/3.17/workspace/willRenameFiles.md)
