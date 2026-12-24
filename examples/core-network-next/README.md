# CX Core 网络与 HTTP 开发源码

三个本地源码包提供 Core 值类型、可选 cx.net 和 cx.http。网络部分包括数字 IPv4/IPv6 端点、同步 DNS、只移动的 TCP/UDP 资源；HTTP 包括 URL、拥有型头字段、HTTP/1.1 head/body、有界同步客户端、单请求服务和路由。模型 JSON 桥位于 `cx/http/model.hpp`，需要调用方另外准备 cx-model 与 Core/model 依赖，基础 HTTP 不自动导入它。

六个 apps 是用法源码：resolve、echo、http-values、http-codec、http-request、http-serve-one。提供 CX workspace 和普通 C++23 CMake 目标；命令是后续使用入口，本轮没有执行。网络例子需要显式运行才会解析、连接或监听。

当前客户端只支持明文 HTTP，HTTPS 在连接前返回 unsupported_tls，不做协议降级。同步操作可能阻塞，尚无 deadline/协程/连接池/HTTP2/TLS 实现。Windows 使用 Winsock 并按需链接 ws2_32；UDP 截断和原始长度的可获信息按系统接口分别报告。

这是未编译、未运行、未测试、未校验源码，没有新的公开 SDK 或平台成功结论。旧版本与发行材料不被本目录替代。
