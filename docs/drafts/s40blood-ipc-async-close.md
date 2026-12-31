# S40blood B0 异步消息流的关闭与取消

`support/cx/ipc/async_message_stream.cpp` 先前在整次收发期间持有状态锁。
接收端即使每 20 毫秒返回一次超时，`close()` 也要等到完整操作结束才能设置关闭标志。
原来的直接提交后立即关闭可能早于线程开始接收，无法稳定触发问题。

## 所有权和完成顺序

- 每次操作在短时状态锁内申请独占访问。获得访问权后，在一次次轮询之间继续持有解码器和
  连接的使用权。收发和等待数据时释放状态锁。其它已启动的请求等待条件变量时，
  仍检查各自的提交期限、用户取消及执行器停止。
- `close()` 在状态锁内设置关闭并通知等待者。空闲时立即关闭底层连接。
  若存在操作，当前持有者在离开操作作用域时负责关闭。异步任务持有共享状态，
  不会与另一线程同时销毁句柄。`open()` 只读取关闭标志及最后完成时的连接状态。
- 进行中的操作在下一次轮询前检查关闭。已经完成的收发可以返回其真实结果。
  关闭和释放底层连接之间可能存在一个轮询或收尾过程，20 毫秒是轮询片长，
  不保证操作系统在这个时间内调度线程。用户取消返回 `interrupted`，
  未读取完整帧时可继续接收。部分发送导致连接关闭时保留原错误，不再重试该帧。

## 复现

`tests/ipc_async_message_stream.cpp` 保留原往返及立即关闭用例，并使用现有
`Buffer::with_size` 及移动传递载荷。Linux 专项测试先向真实本地流写入一个大帧的前缀，
直到发送队列发生超时，再提交接收。只有接收端已经读取数据，写入端才能继续补入一个字节。
此时帧仍不完整。初始未发生背压或未能继续写入都会使测试失败。

此处分别执行重复关闭及等待者唤醒、用户取消后恢复同一半帧、执行器取消三组动作。
还在接收方占有连接时检查另一接收请求的独立超时和排队发送的取消。
关闭后验证对端看到 EOF 或未读数据导致的连接重置。测试不使用固定睡眠安排线程顺序。

在 Linux 仓库根目录可用以下命令运行，`work` 指向独立工作目录。

```sh
mkdir -p "$work"
g++ -std=c++23 -O0 -pthread -Isupport tests/ipc_async_message_stream.cpp \
  support/cx/ipc/async_message_stream.cpp support/cx/ipc/connection_linux.cpp \
  support/cx/ipc/endpoint.cpp support/cx/ipc/frame.cpp support/cx/ipc/message_deadline.cpp \
  support/cx/ipc/message_stream.cpp -o "$work/async-stream"
timeout 20 "$work/async-stream"
```

已有的 CTest 名称为 `cx.next.ipc-async-message-stream`。Linux x86-64 Native 可用 CXC
C++29 和系统 ABI 分别编译上述测试与异步流单元，再链接 CX 生产 IPC 和依赖归档。

## 定向结果

| 实际工具链 | 修改前 | 修改后 |
|---|---:|---:|
| Linux AArch64 GNU 15 | 5.08 秒，退出 3 | 0.34 秒，退出 0 |
| Linux x86-64 CXC Native | 5.29 秒，退出 3 | 0.50 秒，退出 0 |

修改前后使用同一测试输入。退出 3 对应已经开始接收时关闭失败。
表中是整组程序的一次观测，含启动时间。GNU 15 的 AddressSanitizer 和
UndefinedBehaviorSanitizer 联合检查通过。当地 AArch64 的 ThreadSanitizer 在
仅含 `std::condition_variable::wait_for` 的独立程序也因 SIGILL 退出，未取得竞态检测结论。
本轮没有运行 Windows 命名管道专项。
