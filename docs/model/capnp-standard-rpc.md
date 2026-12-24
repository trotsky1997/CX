# CX Model Capnp 标准双方 RPC
自有 `cx-model-capnp-standard-rpc` 提供 `cx.model.capnp.standard.rpc` 模块、CMake `CX::ModelCapnpStandardRPC` 目标及普通 C++ 头 `<cx/model/capnp_rpc_standard_client.hpp>` 与 `<cx/model/capnp_rpc_standard_dispatch.hpp>`。协议消息参考 Cap'n Proto 的 rpc.capnp，并沿用自有 owning wire reader/builder、数据模型绑定和 CapabilityTable。

当前服务端面向一个由应用拥有的串行双方连接，处理 Bootstrap、Call、Return、Finish、Release 和错误返回。应用显式提供 bootstrap capability 和发送回调。支持数据型方法参数/结果以及 outstanding bootstrap 根答复目标；能力引用的生命周期跟随 Finish、Release 和连接关闭。消息编码、流式帧和 IPC 传输均使用拥有缓冲区。Windows/Linux 的 `cx-ipc-capnp-standard` 适配器接受已由应用显式建立的本机连接。

源码示例 `cx run -p cx-ipc-capnp-standard-example` 将两方通过各自的拥有消息队列连接，实际交换 Bootstrap、typed Greeting、Finish、Release，演示从用户模型绑定到标准消息和服务派发的完整源码路径。源测试包含消息、目标、payload、流式解析、问答及本机传输。

后续协议覆盖项包括可嵌套 capability 参数/结果、完整 promise resolution/transform 及异步双向调用。当前记录为源码交付状态，待后续执行互操作和平台测试。
