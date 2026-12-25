# CXDAP 与 CXDBG 的本地启动路径

`cx ide dap` 默认启动自有 CXDAP，并使用自有 CXDBG 引擎。`cx dev debug` 在原有构建
流程交出所选应用产物后，默认把该程序、argv 和项目目录交给相同的本地引擎。
原构建与材料保护前置路径保持原有归属。

```console
cx ide dap --root /path/to/workspace
cxdap --stdio --root /path/to/workspace
cx dev debug --debugger cxdbg -- application-argument
cxdbg --cwd /path/to/workspace /path/to/workspace/bin/application -- application-argument
```

这些是后续实际使用入口。本轮没有执行其中任何命令，没有启动调试程序。
两个独立组件的参数入口保留 Windows Unicode argv。CXDAP 只解析本地 root
和 stdio 参数；CXDBG 只解析工作目录与用户明确指定的程序/argv。

## 会话与消息

CXDAP 保留 DAP 自身 `request/response/event` envelope，不使用 LSP 的
JSON-RPC id/result/error。输入按块累计，完整帧仍交给已有有界严格 wire parser；
缺少或重复 Content-Length、超限长度和截断 EOF 都不会被当成成功消息。
即使输入暂时不完整或客户端没有新请求，会话线程也继续 poll 引擎事件。

典型顺序为：

1. `initialize` 返回真实的阶段能力和 `initialized` 事件。
2. `launch` 记录明确的本地程序、argv、cwd 和环境覆盖，不立即启动，也不提前回复启动成功。
3. `configurationDone` 实际调用引擎；实际启动后分别回复原 `launch` 和配置请求。
   启动错误会完成这两个请求的失败回复。进程、线程、停止事件使用引擎返回的身份。
4. `continue`、`pause`、受支持的 `stepIn` 操作同一个已启动会话；停止事件来自
   引擎观察，暂停请求本身不会伪造“已经停止”。
5. 实际退出产生 `exited` 和一次 `terminated`；退出后的 `disconnect` 保持幂等。

在等待配置时，`cancel {requestId: <launch seq>}` 可以取消尚未创建进程的启动，
原 launch 收到 `message=cancelled` 的失败回复。此时没有程序退出事件，也不调用
原生 terminate。取消已完成请求是成功的 best-effort no-op，不会把 cancel 解释为
结束当前程序。同步 OS 操作不能被本会话线程抢占；能力表明确记录这个范围。
pending launch 遇到 disconnect 或 terminate 也会先完成其取消回复。

`modules` 及 module new/removed 事件报告这个会话明确启动的主映像；当前不宣称
覆盖所有共享库。Windows image base 来自 CREATE_PROCESS_DEBUG_EVENT，Linux
没有证明装载基址时保留 unknown。显式离线材料状态可以附在模块行中，PDB 内嵌
路径不会被自动打开。分页只针对实际返回的模块。

`exceptionInfo` 仅针对当前停止且由本会话拥有的线程。Windows 报告真实 breakpoint
或第二次机会异常，Linux 报告实际 signal-delivery stop；入口、暂停和指令步停止
没有伪造异常对象。继续、步进和退出会使旧异常信息失效。没有新增异常筛选能力。
终端 CXDBG 的 `modules` 与 `exception` 命令消费相同引擎接口，输出留在调试控制流。

例如 `launch.arguments`：

```json
{
  "program": "bin/application",
  "cwd": ".",
  "args": ["two words", "中文参数"],
  "env": {"APPLICATION_MODE": "debug"},
  "stopOnEntry": true
}
```

程序与 cwd 在启动时必须解析到声明的本地 workspace root 内。环境参数是当前
环境上的字符串覆盖。服务不启动 shell 来解释 argv，也不把未声明的进程变成
当前会话的目标。`attach`、任意进程内存读写和 disassemble 请求明确不可用。

`stopOnEntry` 当前指 Linux 初始 exec 停止或 Windows 初始 debugger breakpoint，
不表示已经找到用户源文件的 `main` 行。`setBreakpoints` 为每个请求位置返回
`verified: false`，不会制造可用断点。

## 输出与输入归属

子程序 stdout、stderr 使用独立管道，分别转成 DAP `output` 的 `stdout` 和
`stderr` category。Windows 只向子程序继承明确列出的三个标准句柄；Linux
在 exec 前替换标准流。子程序 stdin 指向空输入，不能读取 DAP 请求。

程序输出包含 `Content-Length:` 等内容时仍然只是 JSON payload，不成为新的
协议帧。跨读取边界的 UTF-8 序列被保留，非法或截断序列以 replacement 字符
表示后再序列化为 JSON。适配器自身错误写 stderr；协议 stdout 只有帧。
当前没有 PTY、交互式 debuggee 输入或 `runInTerminal` 服务。

## 当前后端范围

| 能力 | Linux | Windows |
| --- | --- | --- |
| 启动/退出/终止 | 当前会话 fork/exec 的明确程序，实际 wait 状态与退出码 | 当前会话 CreateProcessW 的明确程序，实际 debug exit event |
| 暂停/继续 | 自己的主 trace thread | 自己的 DEBUG_ONLY_THIS_PROCESS 会话 |
| 线程 | 当前主 trace thread；没有完整线程索引声明 | 观察到的创建/退出线程，保留自有句柄副本 |
| 初始停止 | exec stop | 初始 debugger breakpoint |
| 指令 step-in | 显式 `granularity: instruction` | 不可用 |
| 源码 step/step-over | 不可用 | 不可用 |
| 栈、变量、DWARF/PDB 查找、求值 | 不可用 | 不可用 |
| attach/任意内存访问 | 不可用 | 不可用 |

`all_threads_controlled()` 决定 DAP stopped/continued 的 allThreads 标记，Linux
不会把主线程跟踪宣称成所有线程控制。`next` 也不会被替换成 SINGLESTEP。
受支持的指令请求必须明确给出已报告的 threadId：

```json
{"seq": 8, "type": "request", "command": "stepIn", "arguments": {"threadId": 1234, "granularity": "instruction"}}
```

这里的 threadId 只是格式示例，实际调用必须取当前会话 `threads` / `stopped`
报告的值。终止、关闭输入或资源释放只作用于当前引擎拥有的启动程序。

## 终端与兼容入口

CXDBG 终端提供 `continue/c`、`pause/p`、`threads/t`、`quit/q`、`help/h`；支持
指令步进的后端另有 `stepi/si`。在支持指令断点的后端，停止时用 `break ADDRESS` 设置断点、`breakpoints` 列出断点、`delete ADDRESS` 移除断点。Linux ELF 使用链接时虚拟地址，Windows PE 使用相对虚拟地址。程序 stdout 保持在 stdout，调试状态和程序
stderr 写 stderr。Ctrl+C 在会话循环中转成暂停请求。关闭控制输入时，不把
一个已经停止且无人控制的子程序留在引擎内。

兼容工具由显式参数选择：

```console
cx dev debug --debugger gdb
cx dev debug --debugger lldb
cx ide dap --backend gdb
cx ide dap --backend lldb
cx ide dap --backend msvc --adapter /explicit/path/to/adapter
```

`cx ide protocol debug-config` 和 `cx/debugConfiguration` 默认返回
`backend: cxdap`，adapter 命令为 `cx ide dap --backend cxdap --root ...`，引擎标为
`cxdbg`。显式 GDB/LLDB/MSVC 配置保留外部能力协商。PDB、模块目录与 Cpp2
映射可作为配置元数据保留；自有后端尚未消费这些符号信息，不把它们放入
原生 launch 参数冒称已经实现查找。

`editors/vscode-cxdap` 提供真实 DebugAdapterDescriptorFactory 扩展源码，
`editors/cxdap-launch.json` 是配套配置示例；program 必须改成用户自己的现有
本地应用。默认 launcher 是 `cx`，可显式切换 standalone `cxdap`。本轮未安装
或启动此扩展。协议结构依据
[Microsoft DAP 定义](https://github.com/microsoft/debug-adapter-protocol/blob/main/debugAdapterProtocol.json)。

## 测试源码

本轮仅编写下列源码，均未编译或运行：

- `tests/cxdap_session.cpp`：真实 session handler 与 fake engine；能力、启动延迟、
  argv/env、实际 thread 身份、指令粒度、退出幂等、拒绝 attach/内存，以及默认
  debug-config 路由。可传 `tests/fixtures/cxdap`，默认也从源码位置找到该目录。
- `tests/cxdap_transport.cpp`：分片/合并消息、字节界限、部分 EOF、输入空闲时
  仍发退出/输出、UTF-8 跨块、程序输出分离，以及终端控制路径。没有真实子程序。
- `tests/cxdbg_child.cpp`：未来原生测试专用程序，输出 argv、两个流和 stdin EOF，
  可显式选 `--hold` 供暂停/终止使用；Windows 目标需链接 Shell32。
- `tests/cxdbg_native.cpp`：唯一参数明确指定上一个已构建测试程序；源码覆盖真实
  启动/初始停止、受支持指令步进、输出与 Unicode argv、暂停、停止时终止和退出。
  尚不支持的平台返回 77，Linux/Windows 的实际失败不会被当成通过。
- `tests/cxdap_stdio.py`：未来进程级客户端；可测试独立组件，`--cx` 则检查
  `cx ide dap` 默认路由。只启动明确给出的 adapter 和测试 child。

没有运行测试、调试会话、编译、哈希、交叉审查、基线或采集。源码已接通的
生命周期能力不能外推为 22.3/22.4 的完整断点、符号、栈或表达式支持。
