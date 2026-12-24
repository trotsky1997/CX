# cx-tensor 推理组合

MultiheadKvCache 使用固定拥有型 F32 K/V 存储，形状为 [batch, kv_heads, capacity, depth]。append 接受合法的 rank-4 视图并一次发布 active length，keys/values 提供只包含活动 token 的借用视图。attend 调用 CPU multihead_attention，支持 grouped query heads 和显式 causal_offset。

transformer_block 接收 [batch, tokens, hidden] F32 输入，Q/K/V 和 output 矩阵使用 [in, out] 权重布局。先 RMS normalize，再计算实际投影、多头 attention 和输出投影、residual。可选 feed-forward 子层使用 up/down、activation 和第二次 residual。支持因果/加性 mask、workspace/output payload 上限和 stop token。

这两个入口已纳入 CX::Tensor、原生 cx-tensor 源码清单并提供具体单元测试源码。

可选 CX::TensorCapnp 增加 encode_payload/decode_payload 来保存 CPU F32 张量的逻辑 shape 与 little-endian 数据，支持将合法 strided view 物化为 dense row-major 张量并执行明确的消息和存储上限。

CX::TensorIPC 复用 CXIP MessageStream 与原生 Tensor Cap’n Proto payload，服务明确选择 activation 或 softmax axis，调用者提供自己拥有的本地连接、相关 ID、上限及 stop token。真实单请求计算支持返回 owning Tensor 或结构化错误帧。

原生 cx-tensor-ipc-example 使用同一本地显式 endpoint 分别启动 serve 与 call，客户端发送 F32 tensor，服务端固定执行 sigmoid 并返回实际值。

GraphOp::multihead_attention 及 cx tensor graph JSON 的 multihead_attention 节点连接真实 CPU 算子、Q/K/V + 可选 mask、causal/causalOffset 和现有 graph stop token。

CPU reverse-mode graph differentiation 继续接入 layer_norm/rms_norm 与 multihead_attention_backward，实际返回 Q/K/V 和广播 mask 原始形状的梯度，沿现有 accumulate、取消及 owning Tensor 路径。

原生 cx-tensor-cpp2-example 使用 Cpp2 main、拥有型 Tensor、实际 matmul 和 softmax 输出推理值。
