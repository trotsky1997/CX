# cx-model 原生 Cap’n Proto 开发包

这是当前开发工作区的 0.3 源码入口。wire 编解码由 CX 自己实现，不依赖 capnp 可执行文件、第三方 Cap’n Proto 库或 RPC runtime。基础 JSON 模型仍单独可用。

| 用途 | 头文件 | 命名模块 | CMake target | native 包 |
| --- | --- | --- | --- | --- |
| 字段规则、JSON 模型 | cx/model.hpp | cx.model | CX::ModelNative | cx-model |
| 标准 wire 与消息流 | cx/model/capnp.hpp | cx.model.capnp | CX::ModelCapnp | cx-model-capnp |
| 标准流适配 | cx/model/capnp_stream.hpp | cx.model.capnp.stream | CX::ModelCapnpStream | cx-model-capnp-stream |
| owning 模型绑定 | cx/model/capnp_model.hpp | cx.model.capnp.binding | CX::ModelCapnpBinding | cx-model-capnp-binding |

独立项目入口是 examples/model-capnp-next/CMakeLists.txt；现有项目可 include(cmake/CXModelCapnp.cmake)，或安装后按需 find_package(CXModelCapnp CONFIG COMPONENTS Bindings)，也可选择 Model、Wire、Streams、Artifacts。目标的最低消费标准是 C++23，原生 CX 包使用当前 CXC C++29 preview。CX_MODEL_CAPNP_BUILD_TESTS、CX_MODEL_CAPNP_BUILD_EXAMPLES、CX_MODEL_CAPNP_BUILD_MODULES 均默认关闭；显式开启时加入相应源码。模块构建需要 CMake 3.28 及具备模块能力的编译器。源码模块也会安装到 share/cx-model/modules。

## 直接读取和构建 wire

Reader::parse(bytes, limits) 接受一条完整标准未压缩消息；后续有额外字节时返回 trailing_data。Reader::parse_one 读取第一条并用 consumed_bytes 标识下一条位置。输入必须保持存活，直至 Reader 及所有 StructReader、ListReader、PointerReader 均结束使用。Reader 不复制对象内容，内部只持有分段视图和共享预算。兄弟视图共享遍历预算；同一个 Reader 家族如跨线程使用，需要调用者同步。

root().as_struct() 取得结构体；scalar<T>(bit_offset, schema_default) 从数据区读取，存储位与默认值作 XOR。较旧结构体缺少的数据字段返回默认值，缺少的 pointer(i) 是 null。PointerReader::text(default) 返回去掉尾零字节的借用 UTF-8 视图；data(default) 返回完整字节视图。Text 允许内部零字节并要求尾零和有效 UTF-8。Data 没有文本约束。

Builder 持有分段 arena，root().init_struct(StructLayout{data_words, pointer_count}) 创建结构体。set_scalar 使用与 Reader 相同的位偏移和默认值。pointer(i) 可 init_struct、init_list、init_struct_list、set_text、set_data、clear。ListBuilder 支持普通标量、bool 位列表、指针列表和 inline-composite 结构体列表。

Builder 句柄使用 segment/word 位置，arena 扩容后仍可使用。句柄不延长 Builder 生命周期；Builder 被销毁后操作返回 expired_builder。set(object) 可以建立同 arena 别名或循环，跨 Builder 引用返回 foreign_builder。覆盖指针和 clear 改变可达关系，当前 arena 保留先前分配，直到 Builder 释放。finish 返回独立拥有、按标准 framing 序列化的 Core Buffer；调用者可继续修改 Builder，先前 Buffer 保持独立。

Reader 接受相对指针、single-far 和 double-far landing pad。Builder 根据分段位置写相对或 far 指针，inline-composite 元素的跨段别名可使用 double-far。空结构体使用非 null 的标准表示。布局按 little endian 字节读写，不依赖输入地址的机器对齐或机器字节序。能力指针返回 unsupported_capability；本组件没有连接、能力表或 RPC 操作。

## 字段绑定与错误

examples/model-capnp-next/person.hpp 展示一个可直接消费的拥有模型：

~~~cpp
static constexpr auto cx_capnp() {
    namespace cp = cx::model::capnp;
    return cp::wire_schema({1, 1},
        cp::scalar_field(0, 0, cx::model::field<&Person::id>("id")),
        cp::pointer_field(1, 0, cx::model::field<&Person::name>("name").length(1, 80)));
}
~~~

这里 ordinal 是 schema 身份，bit_offset 与 pointer_index 是明确的 wire 布局。二者独立，不会从 ordinal、C++ sizeof、成员地址或字段声明顺序猜测布局。布局重叠、重复 ordinal、未对齐标量和越界 slot 都会返回模型字段错误。T::cx_capnp() 和 ADL cx_capnp_schema(type_identity<T>{}) 都可提供绑定。schema.model_fields() 可复用为 cx_fields()，共享原有 JSON 字段规则和记录级 validator。

encode_model(value, CodecOptions) 返回 cx::model::result<cx::Buffer>，decode_model<T>(bytes, CodecOptions) 返回 result<T>。支持 bool、定宽整数、float/double、16-bit wire enum、string、Core Buffer Data、vector、array、嵌套绑定模型，以及指针类型 optional。序列包含标量、结构体或指针元素。枚举的 wire 表示为 UInt16；未知值只要能被 C++ underlying type 表示即可保留，值域约束由模型规则或 validator 提供。

标量默认值必须在 scalar_field 中明确给出，决定 wire XOR。缺少的非 optional 指针保留 T{} 中成员的构造默认值；optional 的 null 表示 disengaged。nullable 标量需要明确的 presence 字段或 union 布局。仅有 JSON 自定义 leaf codec 不会自动获得二进制布局；需要明确绑定为支持的 wire 类型。

结构体与 list 解码会建立拥有模型；字符串、序列与 Core Buffer 不借用消息存储。字段规则按原有 model::options 汇总多条问题，max_errors 限制问题数量。低层错误含稳定 code、segment、word、frame byte offset。模型 issue 保留字段／下标 loc、offset 和可选 wire{segment,word}，JSON 错误格式仍是 cx.model.errors/1，并仅在存在时附加 wire。

## 预算与流

Limits 独立限制消息字节、单段字数、段数、深度、遍历字数和 list 元素数。每次解引用计入目标 extent；零大小对象仍消耗预算，零大小列表按元素数计费，重复引用同一对象也计费。framing、相对偏移、far landing pad、composite extent 和 Text 尾零在对应访问入口处理，错误不会复制原始输入内容。model CodecOptions 将 wire 字节／深度上限与 model::options 取较小值；模型集合在分配前另受 max_items 限制，Text/Data 保持独立 wire list 字节元素上限。容器分配失败沿用 Core Buffer 和标准容器的异常行为。

pack/unpack 接收字节视图并返回拥有 Buffer，实现标准 tag、zero-run 和 raw-run；打包形式与未打包形式通过调用入口明确区分。Builder::finish_packed 和 CodecOptions::packed 提供普通项目接线。

FrameDecoder(packed, limits) 接收任意块大小的 feed；next 返回 optional<Buffer>，每次给出一条完整未压缩消息。空 optional 表示需要后续输入或已排空。finish_input 标记 EOF；不完整 packed 单元立即报错，最后一条不完整 frame 由 next 报 truncated，让此前完整消息仍可被取出。调用者持有返回的 Buffer 后再创建 Reader。流队列有明确字节上限，调用者需要在持续 feed 期间排空完整消息。

可选 StreamReader(istream, packed, limits) 保留 decoder 状态，next 返回同样的拥有消息；标准流由调用者持有。它在读取完整消息后立即返回，EOF 和实际 I/O 失败分别处理。write_message(ostream, unpacked, packed, limits) 写入一条明确 framing 的消息，短写和标准流异常返回 io_error，不隐式 flush。packed run 可能跨消息，因此读取消息序列时须保留同一个 StreamReader。

## 本轮源码交付范围

包含 wire/builder/stream/model/artifacts 五组本地单元测试源码，以及 C++、Cpp2 拥有模型示例。测试包含独立书写的标准 framing/far/composite/packed 向量、默认值、UTF-8、较旧 schema、预算、截断、跨段别名、循环、Builder 生命周期、字段路径、模型约束与 owning Data。

本轮仅写入源码和构建配置，没有运行编译、测试、安装或互操作程序。IDL AST／代码生成由单独组件继续接入，完整泛型、annotation、union 布局及 canonical encoding 不在本 wire 批次完成声明内。

实际构建报告与 GPUI owning 状态采用入口见 [build-artifacts-capnp.md](build-artifacts-capnp.md)。按组件安装时仅加载请求组件及其依赖，标准流、JSON 报告适配器和 GPUI 示例均可独立选择。

格式依据：[Cap’n Proto Encoding](https://capnproto.org/encoding.html)、[Cap’n Proto Language](https://capnproto.org/language.html)。实现使用标准格式，后续互操作执行记录应单独登记，不能将测试源码等同于运行结果。

### 本地泛型专门化

使用 `cx capnp specialize --from model.capnp --generic Box --as TextBox --type Text --out concrete.capnp` 生成派生模式。多参数按声明顺序重复传入 `--type`。输出将选定的顶层泛型结构体替换为具体结构体，原始输入文件可继续使用。随后可对具体模式执行 `layout` 和 `generate-bound`。

生成式 interface 本地服务接口现在同时提供 make_router() 和 add_方法，以一个 ServiceRouter 组合多个已声明 method ordinal；原有单方法 bind 入口仍可独立使用。
