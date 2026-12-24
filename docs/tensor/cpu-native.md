# CX tensor CPU 原生入口

CPU 实现使用同一组公开布局和 expected 错误契约。Layout 只存 dtype、shape、byte strides 和 byte offset，行主序是逻辑坐标顺序；转置与切片无需复制数据。Tensor 持有 Core Buffer，TensorView／MutableTensorView 借用存储。Tensor::view 只允许在 lvalue 调用；已有 view 随存储移动保持有效，但最终拥有者必须存活。

## 创建和访问

Tensor::allocate(dtype, shape, max_bytes)、zeros 和 from_bytes 返回 Result<Tensor>；from_bytes 复制输入，clone 返回独立拥有对象。dtype()/shape() 是原有布局的薄访问入口。pack(view, max_bytes) 以逻辑顺序复制任意合法 strided view。read_f32／write_f32 使用 locate 计算字节地址并 memcpy，不要求外部借用存储按 float 对齐，也不暴露假设对齐的 data<T> 指针。

布局操作使用 free functions：elements、contiguous_layout、required_bytes、locate、reshape、transpose、slice、broadcast_shape。标量 shape 为 {}，元素数为一；空 extent 的元素数为零。布局尺寸、步幅、索引和字节地址溢出返回 ErrorCode::overflow，存储范围错误返回 bounds，维度／轴／dtype 错误各有对应 code。默认拥有张量预算为 512 MiB。

存储 dtype 包含 f32、f64、f16、bf16、i32、i64、i8、u8。当前 CPU 算术接口明确接受 f32；其他 dtype 可用于拥有存储、复制和相应格式转换，不会被静默解释成 f32。CPU 内部标量字节使用宿主表示，GGUF 读写入口负责 little-endian 转换。

## 算子和 NN

- binary(op, lhs, rhs) 支持 add/sub/mul/div/minimum/maximum，按尾部维度广播。
- unary(op, input) 支持 neg/relu/exp/log/sqrt；full 和 scale 提供普通创建和比例变换。
- reduce(input, op, axis, keep_dims) 支持 sum/mean/maximum/minimum。省略 axis 规约全部维度；keep_dims 保留被规约的单一 extent。空 sum 为零；有输出元素的空 mean／extrema 返回错误。
- matmul(a, b, max_bytes) 计算 [...,m,k] × [...,k,n]，广播 batch 维度并消费 strided view。
- softmax、layer_norm、rms_norm、embedding 均返回 Result<Tensor>，不再把业务错误作为异常抛出。归一化 axis 指定一个轴；epsilon 必须有限且非负。embedding 接受二维 f32 table 和 ID 列表。

NaN 在 arithmetic／min／max／ReLU／规约中传播。softmax 使用稳定平移；正无穷位置平分概率，全负无穷切片取均匀分布，含 NaN 的切片输出 NaN。非有限归一化输入遵循 IEEE 运算。

convert_float 支持 f32/f16/bf16 的拥有转换，保留逻辑 shape。binary16 和 bfloat16 的 bit 转换函数使用 round-to-nearest ties-to-even，处理零、subnormal、无穷和 NaN。

## 量化

quantize 和 dequantize 提供 CX 自有 32 值 block 的 Q4/Q8 symmetric 表达。Q4 是相邻值低／高 nibble 的 signed two’s-complement 排布，-8 保留；Q8 是 signed int8。每个 block 拥有 float scale，最后不足 32 值的部分补零。输入必须有限，拥有对象的 payload、scale、padding 不一致时返回 invalid_data。

这份 CX block 表达与 GGML 的二进制 block 分开。GGUF loader 按其独立类型布局读取，不会把 CX 量化字节冒充 GGML 文件。

## 图与反向

Graph::input、constant、operation 追加明确 shape/dtype 的节点，只能引用先前节点。execute 借用 InputBinding，仅执行请求输出的祖先；输入 strided view 会复制为拥有计算值。返回的输出独立拥有存储，重复请求同一节点也返回独立对象。缺失／重复／错误 binding、未知节点和取消 token 返回 expected 错误。

differentiate(graph, inputs, scalar_loss, wrt, stop) 支持 scalar f32 loss，以及 add/sub/mul/div、ReLU、sum、broadcast-batched matmul 的反向。广播维度的梯度会按输入 shape 求和；sum 的上游标量扩展到原输入 shape。共享边累积，断开节点返回零梯度，重复 wrt 返回独立拥有结果。ReLU 在零点使用零导数，NaN 传播。取消在图／反向节点边界响应。

## GGUF

gguf::read 返回拥有目录和 metadata；load_tensor 在调用期间借用文件字节，返回拥有 Tensor。metadata 包含有符号／无符号整数、float/double、bool、UTF-8 string 及带类型和计数的拥有 array payload，支持有预算的 nested arrays。

读取支持 little-endian GGUF v2/v3，tensor rank 1–4，维度由 GGML fastest-first 转为 CPU 行主序。基础 f32/f16/bf16/i8/i32/i64/f64 可直接加载；Q4_0/Q4_1/Q5_0/Q5_1/Q8_0/Q8_1 加载为 f32。其他 tensor 类型保留目录信息并在请求加载时返回 unsupported。big-endian 文件不在本入口支持范围。

write_gguf(architecture, named_views, options) 生成拥有的完整 v3 Buffer，支持上述基础 dtype 的 strided 输入，拒绝 u8、空维度或 rank 0／>4 的张量。metadata 目前提供 architecture、alignment 和调用者 string 条目。tensor 名称、metadata key、UTF-8、计数、范围和输出预算在相应编码／解析入口处理。alignment 可以是正的 8 倍数；默认 32。i32/i64 分别使用 GGML type 26/27。

公开 JSON／文件命令、CMake 和可选 GGML/CUDA 后端由上层接线；本 CPU 层没有对可选后端的依赖。普通图例子是 examples/tensor-next/main.cpp。

## 源码交付

CPU 源为 layout、tensor、ops、reduce、matmul、half、nn、quantize、graph_build、graph_execute、autograd、gguf、gguf_write 共 13 个 cpp；cpu_detail.hpp 和 gguf_detail.hpp 是私有实现帮助头。对应 13 组 tests/tensor_*.cpp 已按同一 API 编写，另有 tensor_test.hpp、tensor_gguf_fixture.hpp。GGUF reader 测试包含手写字节向量和常见 block 数据，不依赖 writer 构造全部输入。

本轮没有配置、编译、运行、测试、安装或进行任何核验。测试源码不是测试通过记录。

格式依据：[GGUF specification](https://github.com/ggml-org/ggml/blob/master/docs/gguf.md)、[GGML block definitions](https://github.com/ggml-org/ggml/blob/master/src/ggml-common.h)、[GGML quantized values](https://github.com/ggml-org/ggml/blob/master/src/ggml-quants.c)。

完整的普通项目数据流另见 examples/tensor-next/training_and_gguf.cpp：一次梯度更新、CX Q8 往返、GGUF 写出／拥有加载和随后 CPU 推理。该示例同样只交付源码。
