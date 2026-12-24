# cx-logging

使用 `CX::Logging`、workspace 依赖 `cx-logging` 或 `import cx.logging;`。Logger 创建拥有型 Event，并向配置的 Sink 交付。StreamSink 支持文本和 JSON Lines；MemorySink 供本地应用和测试收集；FileSink 按显式路径写入与轮换；Filter 与 Async Sink 可按需引入。

## CX 工程配置

```toml
[logging]
level = "info"
format = "json-lines"
output = "file"
file = "cx-events.log"
max-bytes = 1048576
rotate-seconds = 3600
retained = 4
category-regex = "cx[.].*"
```

默认 level 为 off。选中 stderr 时可省略 file 和轮换字段。文件输出指定工程相对路径。大小或时长任一到期时滚动，保留数量由 retained 指定。轮换时钟以 sink 当前 generation 的 steady-clock 时间为准。

正常 CX 工程构建、检查和运行操作使用上述配置写入命令开始、结束、错误和目标信息。结构化机器协议继续使用正常 stdout，文件日志和 stderr 日志可独立消费。

CXLINT lint/fix、CXFMT、CXDBG 本地符号命令、protocol 工具和 IPC 命令也消费显式工程日志配置；独立工具目录没有 cx.toml 时保持原有输出入口。

分类级别使用有序规则，第一条完整匹配 category 的规则决定该类别最低级别，其余使用 [logging].level。可同时使用全局 category-regex。

```toml
[[logging.categories]]
pattern = "cx[.]protocol"
level = "off"

[[logging.categories]]
pattern = "cx[.].*"
level = "debug"
```

可选 [logging.async] 支持 capacity 和 overflow（reject、drop-newest、block），使用自有 AsyncSink 单 worker 与有界队列，正常 CX 命令结束通过 logger.flush 等待已接收日志。

原生工作区用例 cx-logging-cpp2-example 的 Cpp2 main 构建 Logger，接实际 JSON Lines StreamSink，记录结构化字段并 flush。
