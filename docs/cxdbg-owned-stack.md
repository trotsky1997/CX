# CXDBG 已启动程序的首批原生栈帧

Windows x64 和 Linux x64 后端现在实现 Engine 的 `supports_stack()` 与
`stack_trace(thread, max_frames)`，供终端和 CXDAP 使用。线程必须由当前引擎
报告，程序必须由本会话启动并已经停下。接口不接受 PID 或待读取的内存地址。
idle、running、exited、其他线程身份或不支持的架构都会返回明确不可用原因。

终端使用：

```text
cxdbg> bt
cxdbg> bt 16
```

`bt` / `backtrace` 默认最多 64 帧，显式范围为 1–256。输出写入 debugger console，
与程序 stdout 分开。CX 自有 `cx dev debug` 和 standalone `cxdbg` 复用同一终端实现。

第一帧使用实际停止线程的 PC、SP、BP。Windows 调用已有 owned thread handle
上的 GetThreadContext，Linux 调用当前 owned trace thread 的 PTRACE_GETREGS。
只支持原生 x64 子程序 ABI，不把 WOW64 / i386 上下文解释为 x64。

后续展开限定为 frame-pointer chain。实现私下只读取当前 SP 所在已观察 stack
window 内的固定 frame link；该窗口还受 1 MiB 上限限制。每个 link 必须对齐、
向栈基址方向推进，保存的返回地址必须位于实际可执行映射中。最多捕获 256 帧。
这没有公开通用 readMemory，也没有写入进程内存。

结果始终保留 `partial: true` 和结束原因。零 BP、没有 frame pointer、不可读
link、越界、不推进的链、不可用的映射、以及达到帧数上限，均停止展开。没有
使用 Windows unwind metadata、DWARF CFI 或补造被优化掉的帧，因此不宣称完整
调用栈。第一帧的 PC 是 current-instruction；保存的 caller PC 标为 return-address，
不会减去一个猜测的指令长度来假造 call-site。

CXDAP 的普通 `stackTrace` 现在实际调用上述 Engine 方法：

```json
{
  "seq": 12,
  "type": "request",
  "command": "stackTrace",
  "arguments": {"threadId": 7, "startFrame": 0, "levels": 16}
}
```

threadId 必须取自同会话的 threads/stopped。页范围不能超过 256 帧；levels 为 0
或省略时使用这一有界捕获范围。帧 ID 在当前停止期间保持稳定，continue、step
和下一次 stopped 会使旧帧身份失效。partial 结果不虚报 totalFrames；body.cxdbg
包含实际 method、reason、framesCaptured 和 stopEpoch。

每个 DAP frame 保留 instructionPointerReference 与 cxdbg.pc/sp/bp 的十六进制
原始值。尚无函数名时使用 PC / return-address 名称，不生成函数符号或变量。
scopes、variables 和 evaluate 继续明确不可用。

源码解释只在地址关联有实际依据时发生。Windows 从当前会话的
CREATE_PROCESS_DEBUG_EVENT 取得主映像 base，再通过实际 frame PC 的 MEM_IMAGE
allocation 归属确认主映像，才生成 PE RVA。该 RVA 只查询本会话已经加载的明确
本地调试材料；多个不同位置命中时保留歧义，不任选一条。

无法证明映像关联的帧保留 raw PC、line 0、没有 source，并在 cxdbg.sourceUnavailable
说明原因。Linux 当前没有确定 load bias 的实现，所有帧都保持这个明确边界，不把
运行地址直接当成 ELF link-time address。运行库或其他模块的地址也不套用主程序
的符号材料。

能解释的 source 只包含 name 和 adapterData.recordedPath。服务不打开材料中的
源路径，仍不提供 source content。帧上的行位置只说明该已记录地址的行表映射，
不代表已经实现源码断点、源码单步、变量位置恢复或 Cpp2 重映射。

测试源码在 `tests/cxdap_stack_trace.cpp` 和 `tests/cxdbg_terminal_stack.cpp`，覆盖
真实协议/终端分流、页范围、当前停止 ID、raw 地址、受证明的 RVA、未知基址、
partial 和变量不可用。`tests/cxdbg_stack_native.cpp` 是未来原生接口测试，必须显式
指定专属 `tests/cxdbg_stack_child.cpp` 产物；该子程序在自己的嵌套函数里产生一次
调试 trap，不访问其他程序。本轮只写源码，没有构建、运行子程序、执行测试、
哈希核验、校验、交叉审查或建立基线。
