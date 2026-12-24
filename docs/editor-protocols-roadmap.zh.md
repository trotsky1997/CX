# CXLSP、CXTSP 与 CXDAP 路线

状态：持续实现，对应 19.1–19.16。三个协议分别承担编辑语义、类型分析查询和调试控制；共享 CX 项目事实，同时保留各自的消息、状态和版本。

| 能力 | 当前源码入口 | 待推进范围 |
| --- | --- | --- |
| CXLSP | 自有 `cxlsp` 和 `cx lsp` 默认入口；显式 clangd provider | 工作区/文档生命周期、CXC/Cpp2 原生语义、编辑功能与诊断 |
| CXTSP | 自有 `cxtsp`、`cx tsp`、独立原生包、CPP/CPP2 类型快照与 CxAanalyzer 共享查询 | 完整 C++/Cpp2 类型系统、模块/头文件工程语义、更多协议场景与跨连接快照 |
| CXDAP | 自有 `cx dap` 默认入口及 CXDBG；显式兼容 provider | 项目级调试配置、后端适配、源映射及完整会话生命周期 |

## 共用事实与传输

项目目标、构建配置、编译上下文、源文件身份、依赖、Cpp2 映射及公共诊断由 CX 模型提供。保存中的编辑文档以版本区分；后台旧结果不得覆盖更新的文档。协议边界转换位置编码，消息拥有确定的大小与排队上限，stdout 在 stdio 会话中只传协议消息。

LSP 与 TSP 使用 JSON-RPC；DAP 使用其自身的请求、响应和事件消息。共享传输辅助代码不能混淆这两种消息模型。先提供 stdio 和单连接；额外传输、远程会话以及 TSP 多连接按协商的能力逐步接入。

## LSP

从生命周期、同步与诊断开始，继续补全、悬停、签名、导航、引用、重命名、语义着色、代码操作与格式化。CXC 原生能力、clangd 适配和扩展方法分别报告；Cpp2 的诊断与编辑位置映射回原始用户文件。模块、多个编译目标和 Strict 的类型/约束解释与终端/JSON 共用事实。[LSP 官方规范](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/)定义生命周期、同步、语言及工作区功能；拟交付功能应按客户端/服务端能力声明。

## CXTSP

CXTSP 的语言目标固定为 CPP（C++）和 CPP2（Cpp2），参考 [Type Server Protocol](https://github.com/microsoft/pylance-release/blob/main/docs/tsp/type-server-protocol.md) 的 JSON-RPC 类型查询、版本协商、快照、失效通知及句柄语义，并以 CXC 原生前端和 CxAanalyzer 提供的真实类型、声明和语义身份为数据源。协议参考用于通用通信与类型查询契约，C++/Cpp2 类型种类、模板/概念、转换及源文件身份遵循 CXC 自有语义模型。CXTSP 的独立工具为 cxtsp，CX 默认项目入口为 cx tsp。类型 handle 绑定快照，类型 ID 在单次响应的类型图内关联引用，过期请求采用可重试的错误。

已实现的首批原生能力包括独立默认入口、CPP/CPP2 capabilities、CXC 真实 computed/declared/expected 类型与上下文、标识符物理源范围、用户/生成文档 exact sourceMaps，以及 CxAanalyzer 共享 owning Context。19.14、19.16 已登记源码交付及测试源码。

CXTSP 提供 C++/Cpp2 的 computed、declared、expected type、cv/ref、函数调用与参数、模板、概念/约束、重载、ownership 与模块/头文件来源；通过明确的版本化 C++ 类型扩展承接协议通用类型模型之外的原生事实。Cpp2 查询映射回用户源文件。先交付单连接，额外只读连接随后按需推进。

## DAP

按 initialize → launch/attach → 配置 → 调试 → disconnect/terminate 交付会话；补齐断点、线程、栈、变量、表达式、暂停/继续/单步、异常、输出与模块。按 GDB、LLDB、Windows/MSVC 后端分别给出支持范围，并与 PDB/DWARF、Cpp2 映射及 Core 值显示连接。项目构建只是调试启动的准备步骤，运行权限和进程控制仍由具体会话请求表达。[DAP 官方说明](https://microsoft.github.io/debug-adapter-protocol/overview.html)给出开发工具与调试后端之间的 adapter 分层。

## 推进安排

先完成公共工作区、stdio 生命周期和 LSP 文档/诊断；TSP 单连接与 DAP 项目会话独立展开，再补充 CXC 扩展和多个调试后端。MSVC 特定支持在第 20 项接入，不阻塞其他后端。Core 正则与清单模式字段在 18.10–18.13 落地后接入编辑器提示。

各阶段实际源码交付状态在 ROADMAP.md 的 19.1–19.16 和 33.1–33.12 中持续记录。
