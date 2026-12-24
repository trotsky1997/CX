# Core 原生工作区组件

本轮新增正式工作区配置：cx-core、cx-regex、cx-fs、cx-async、cx-app、cx-net、cx-http。对应公开模块为 cx.core、cx.regex、cx.fs、cx.async、cx.app、cx.net、cx.http。包清单指定实际 module interface 与源单元，依赖通过 workspace 声明。当前项目策略保持 cpp=29 和 CXC preview。

基础 Core 没有网络、JSON 或应用运行时依赖。Regex、FS、Async、App、Net、HTTP 按需选择。CMake 普通 C++ 消费入口沿用 CX::Core、CX::CoreRegex、CX::CoreFS、CX::CoreAsync、CX::CoreApp、CX::CoreNet、CX::CoreHTTP。可选 HTTPS 目标 CX::CoreHTTPTLS 依赖 libcurl，可选压缩目标 CX::CoreHTTPCompression 依赖 zlib。

新的公开头入口已包含文件持久化/目录树、协程取消/通道/同步原语、进程管道、HTTP 表单/分块/范围/事件与问题响应。显式模型、TLS 和压缩头继续保持按需依赖。

测试源码：tests/core_regex.cpp、tests/dispatch_result.cpp；SDK 的 sdk/tests/special/runtime_values.cpp 覆盖自有 libc 的转换值接口。测试源码和入口已登记，本轮未编译、未执行。
