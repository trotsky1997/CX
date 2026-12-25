# CX Core 下一批功能源码

本工作区接续文件功能，提供基础 Core、文件、可选并发和应用 API 四个本地源码包。
包版本用于当前开发清单，未写入注册表，也没有发布新的 SDK。

| 包 | 模块 | 普通 CMake 目标 |
| --- | --- | --- |
| cxcore 0.9 开发版 | `cx.core` | `CX::Core` |
| cxcore-fs 0.5 开发版 | `cx.fs` | `CX::CoreFS` |
| cxcore-async 0.1 开发版 | `cx.async` | `CX::CoreAsync` |
| cxcore-app 0.1 开发版 | `cx.app` | `CX::CoreApp` |

每个 `apps/` 子目录都有独立 CX 清单，共用本地 workspace 依赖。可在对应示例
目录使用 `cx build` 或 `cx run -- <参数>`。普通 C++23 消费者也可以通过本目录
的 CMakeLists 使用四个目标，不需要配置 CX 主程序或 LLVM 维护者工具。
这些命令是后续使用入口，本轮未执行。

示例覆盖文件区间、可续传复制、取消、通道、进程、环境、错误上下文、行读取、
glob、文本分割、工作执行器、参数解析、临时文件、二进制读写和整数解析。
具体签名与能力边界见 `docs/`。并发包首先提供同步等待和有界阻塞工作调度；
协程 I/O 运行时和 HTTP 继续单独推进。

按用户要求，本轮只推进实现与接入，未编译、运行、测试、校验哈希、交叉审查、
建立基线或进行性能优化。这里是未验证的源码开发工作区。

后续新增的 `cxcore-config` / `cx.config` 依赖独立的文件和模型桥接包，
为模型配置提供文件读取与原子保存；进程和环境用户不需要这些依赖。
开发工作区同时携带原 `cx-model` 0.2 源码和对 Core 0.9 的本地桥接清单。
普通 CMake 消费的公开头 `support/cx/json.hpp` 源自 CXC SDK 的 JSON 实现，
保留 Apache-2.0 许可；CX 模块消费继续使用工具链的 `cx.json`。

新增示例为 atomic-stream、process-capture、config、job-group，合计 20 个。
新增源码仍未编译、未运行或校验。
