# Core 第二批功能源码

本批以四个本地源码包推进 18.2–18.6 和应用 API，保留旧版注册表材料。
使用 16 个 Luna 实现任务、8 个并行槽位连续补位；主进程接入模块、源码包、
CMake 和示例，并补充有界文件复制入口。源码工作区位于
[examples/core-next](../../examples/core-next/README.md)。

| 范围 | 新接口 | 实现说明 |
| --- | --- | --- |
| 错误上下文 | `ErrorContext`、`with_context` | [有界数值上下文](error-context-implementation.md) |
| 可恢复复制 | `io::TransferSession` | [保留未写尾部的会话](transfer-session-implementation.md) |
| 文本流 | `io::LineReader` | [有界行读取](line-reader-implementation.md) |
| 文本 | `split/find/contains/trim_ascii` | [借用型文本工具](text-algorithms-implementation.md) |
| 二进制 | `BinaryReader`、`BinaryWriter` | [端序整数与 LEB128](binary-implementation.md) |
| 数字文本 | `parse_integer` | [显式整数解析](integer-parse-implementation.md) |
| 文件区间 | `File::read_at`、`FileRegion` | [原位读取和拥有区间](file-region-implementation.md) |
| 文件匹配 | `fs::glob` | [有限通配查询](glob-implementation.md) |
| 临时资源 | `TemporaryFile/TemporaryDirectory` | [显式拥有和非递归清理](temporary-implementation.md) |
| 文件复制 | `fs::copy_file` | [有界捕获与原子提交](file-copy-implementation.md) |
| 取消 | `StopSource/StopToken/Deadline` | [协作式取消](cancellation-implementation.md) |
| 通道 | `make_channel`、`Sender/Receiver` | [有界等待与关闭](channel-implementation.md) |
| 执行器 | `Executor` | [有界阻塞作业](executor-implementation.md) |
| 进程 | `app::run` | [显式 argv 同步进程](process-implementation.md) |
| 环境 | `app::env/set_env/unset_env` | [正常缺失与拥有值](environment-implementation.md) |
| 参数 | `app::parse_arguments` | [显式选项表](arguments-implementation.md) |

Core 0.9、FS 0.5、Async 0.1、App 0.1 是本地开发包版本，分别提供
`cx.core`、`cx.fs`、`cx.async`、`cx.app`。基础 Core 不导入线程调度、进程
或网络后端。CMake 的 `CX::Core`、`CX::CoreFS`、`CX::CoreAsync`、
`CX::CoreApp` 支持普通头文件消费；开发工作区不配置 CX 主程序和 LLVM。

这些源码没有进入公开 SDK。按用户要求，本轮不编译、不运行、不测试、
不核验哈希、不交叉审查、不建立基线，也不附加新的平台或性能结论。
完整协程 I/O 运行时、HTTP、持久化提交和源的时间点一致性继续单独推进。
CX Formal 第 17 项保持延期。

后续组合 API 还提供 [流式原子替换](atomic-stream-implementation.md)、
[进程输出捕获](process-capture-implementation.md)、
[模型配置](config-implementation.md)与[作业组](job-group-implementation.md)。
`cx.config` 单独依赖文件和模型桥接；普通进程、环境或并发使用者不需要
引入该包。当前开发工作区有 20 个示例，新增接口同样未编译或运行。
