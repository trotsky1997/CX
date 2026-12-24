# 后续应用组合 API

源码增加 lazy Task、协作 EventLoop/定时器、HTTP query/multipart/middleware、显式 FileRef 响应、JSON Lines 模型和 Executor 上的进程捕获。API 按需包含，JSON/文件/异步组合没有自动进入基础 HTTP/Core 依赖。原生目录、测试、诊断与配置条件有独立的模式消费者，`cx patterns` 提供直接 JSON 调用；更多项目调用路径继续接入。

当前父进程仅做定向功能编译和少量用法运行；没有哈希核验、交叉审查、基线或性能矩阵。编译/运行范围在当前推进记录单独列明，不把未运行的接口、Linux、Strict/C++29 或最终 SDK 当作通过。
