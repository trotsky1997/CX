# CXLSP/TSP/CXDAP 的显式本地 IPC 入口

`cx ide protocol serve` 支持 `--transport stdio|ipc`。默认值为 `stdio`，原有
Content-Length、UTF-8 JSON-RPC、LSP 文档同步与 TSP snapshot 路径继续使用同一
实现。IPC 将这些字节直接放到本地连接，不在外面增加 CXIP 帧。

Windows 使用显式的 pipe logical name，例如：

```powershell
cx ide protocol serve --kind lsp --transport ipc --endpoint my-project-editor --root C:/project
```

Windows 客户端连接的完整本地名称为
`\\.\pipe\cx-ipc-my-project-editor`。命令行只接受 logical name；其中允许 ASCII
字母、数字、点、横线、下划线，长度不超过 128 bytes。完整 pipe path、远程
机器路径和空名称不能作为 logical name。

Linux 使用显式的绝对 filesystem socket path，例如：

```sh
cx ide protocol serve --kind lsp --transport ipc --endpoint /tmp/my-project-editor.sock --root /home/me/project
```

父目录必须已经存在。操作系统的 socket 路径长度限制仍然适用。服务不会选择
一个隐含端点，也不会为重用名称删除已有 socket、文件或其他进程的端点。
`--kind tsp` 使用相同传输入口和既有的 provider/session 模式。

该入口只接受一个连接，处理这一条会话后退出。Listener 只清理自己创建并仍由
自己拥有的资源；连接和 listener 在错误退出时也由拥有者释放。连接上的 `exit`
与 `shutdown` 规则、EOF 状态和不完整帧错误沿用 stdio 服务规则。

访问规则固定为当前 owner / same user。Linux 监听端点使用现有 IPC 组件的
owner permissions 和 peer credentials；Windows 使用现有本地 named-pipe
ACL / same-user 规则并拒绝远程客户端。此命令没有放宽为跨用户或网络服务的
选项。工作区根目录也必须是本地路径。

客户端发出的请求和 stdio 相同，例如 UTF-8 编码的 JSON body 前使用：

```text
Content-Length: <body 的 UTF-8 byte 数量>\r\n
\r\n
<JSON-RPC body>
```

IPC 和项目消息不写入进程 stdout；连接承载 initialize、文档同步、查询、
诊断、服务端刷新请求及 TSP snapshot 通知。客户端应继续处理通知与请求响应
交错的情况。部分读写和跨多次 read 的帧由 owning stream adapter 与原有 wire
parser 共同处理。Windows IPC 不改变系统 stdin/stdout 的文本模式。

CXDAP 也可以显式选择本地 IPC，使用 `cx ide protocol serve --kind dap --transport ipc --endpoint NAME` 或独立 `cxdap --transport ipc --endpoint NAME`。真实 DAP 事件轮询和 program output 沿用原有拥有会话，局部连接读写由 IPC timed I/O 提供。该路径限定同用户本机连接、显式拥有会话及本地工作区。外部 clangd / GDB / LLDB adapter 使用既有显式兼容入口。
IPC 组件未装入的 CX 构建保留 stdio，并在显式选择 IPC 时报告不可用。

`--endpoint` 与默认 stdio 混用、IPC 没有端点、未知传输、或给非 `serve`
operation 指定连接选项均返回明确错误，不静默降级。

单元测试源码位于 `tests/editor_ipc.cpp`，覆盖拥有 Connection 的实际 socket /
pipe streams、分片 Content-Length、未保存文档、同一会话中的 TSP 查询、正常
shutdown/exit、截断帧与端点清理。`tests/protocol_ipc_cli.py` 是显式使用已构建
CX 的 CLI 测试源码，覆盖 LSP/TSP IPC、stdio 默认与错误选项。本轮没有构建、
启动服务、执行测试、校验哈希、交叉审查或建立基线。

`tests/cxdap_ipc.cpp` 编写一个实际本地连接与无目标启动的 mock DAP 会话，覆盖分片 initialize/disconnect 和响应边界。

CXLSP 自身的两个正常入口也接受同一连接选项。使用 `cx ide lsp --transport ipc --endpoint NAME` 或独立 `cxlsp --transport ipc --endpoint NAME`。
