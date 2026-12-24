# 原生 Schema 布局与可编码模型生成

原生 AST 现在可以继续计算物理 wire 布局，并生成能直接调用 cx-model Cap’n Proto 编解码的 owning C++ 类型。接口均为纯内存函数，不启动外部 schema 工具，也不写输出文件：

~~~cpp
#include <cx/model/capnp_schema_layout.hpp>
#include <cx/model/capnp_bound_codegen.hpp>

namespace schema = cx::model::capnp::schema;
auto document = schema::parse(source);
auto layout = schema::layout_document(*document);
auto header = schema::generate_bound_cpp(*document, "project::models");
~~~

调用者先处理 expected 错误再使用值。Error 保留 AST 的字段／声明 Location；默认表达式的语义错误定位到所属字段。

## 布局结果

LayoutDocument 包含展开后的结构体和 enum。嵌套类型以点分 schema 名称标识，例如 Outer.Inner。每个字段包含原名、ordinal、解析后的类型、类型化默认值、data bit offset 或 pointer index，以及可选 union discriminant。结构体保存 data_words、pointer_count 和可选 discriminant_bit_offset。

物理位置与 C++ sizeof、成员地址、宿主字节序无关。字段先按 ordinal 升序排列；ordinal 必须从零连续，源文件中的声明顺序可以不同。数据字段按自身位宽对齐，使用可分裂的 1/2/4/8/16/32-bit 空洞；没有合适空洞时扩展一个 64-bit word。之后的字段可填充先前留下的 padding，较低 ordinal 的位置保持。指针字段在独立 pointer section 编号。enum 占 16 bit，Void 不分配内容。

匿名 union 目前支持单层、每个 arm 一个标量、enum、Void 或指针字段。第二个 arm 按 ordinal 被引入时才分配 UInt16 discriminant；各 arm 使用可复用／可扩展的数据位置，或共享指针 slot。扩展不能移动已有字段；邻接空洞不足时为新 arm 分配另一个位置。因此 union 的数据不要求连续，也不强制所有 arm 使用同一 bit offset。

## 默认值

默认表达式经类型解析后保存，不会作为 C++ 文本直接拼接。支持：

- Bool、定宽有符号／无符号整数，包括 Int64 最小值和 UInt64 最大值。
- 有限 Float32/Float64，按 IEEE bits 生成，保留负零。
- enum 名称及带类型前缀的名称。
- UTF-8 Text 和常用 Unicode／字节转义，保留内部零字节。
- Data 的十六进制字节字面量。
- 嵌套 List 字面量和 struct 命名赋值默认值。

缺少的成员使用该 schema 类型自己的默认值。struct 默认值最多选择一个 union arm。数据字段的描述符传入同一默认值，供 wire XOR 使用。Text/Data/list/struct 默认值成为拥有模型的成员初始化值，null pointer 解码会保留它们。

## 生成结果

输出头包含实际的 wire_schema、scalar_field、pointer_field、void_field，以及匿名 union 的 union_case 描述符。Data 使用 Core Buffer，List 使用 vector，Text 使用 string；整数和 enum 使用固定宽度类型。struct 按依赖顺序输出，嵌套 schema 类型展开成稳定的 C++ 名称，关键字和生成接口同名的字段会转义。字段 metadata 仍保留原 schema 名称、ordinal 和 wire slot。

普通模型可直接使用：

~~~cpp
auto bytes = cx::model::capnp::encode_model(project::models::Person{...});
auto owner = cx::model::capnp::decode_model<project::models::Person>(bytes->bytes());
~~~

匿名 union 生成 Which 和 cx_which；只有选择的 arm 会编码、解码并应用字段规则。未知 discriminant 返回 capnp_discriminant，解码错误附带 tag 的 wire 位置。显式绑定 API 同样可手写 union_case<&T::cx_which>(tag_bit, tag_value, field_descriptor)。

能够由现有 JSON 模型直接表达的普通字段会生成 cx_fields()，共享默认值规则。包含 Data、Void、enum 或 union 的模型当前只承诺本原生 wire 入口；它们的 JSON 表达需要相应 leaf／union codec，生成器不会声称已有等价 JSON codec。

源文件 ID 与显式类型 ID 会保留；未显式提供类型 ID 时 metadata 为零，不合成节点身份。

## 当前边界和预算

尚不能正确表达的 imports、泛型、groups、named unions 和递归 owning 类型会明确返回错误。当前 struct 字段采用拥有值成员；递归数据模型需要后续明确的 pointer-owner 表达。非有限浮点默认值也明确拒绝，因为当前共享模型规则要求有限数值。生成器不会输出占位 descriptor 或用 ordinal 猜 slot。

LayoutOptions 限制声明数、总字段数、默认值节点数和嵌套深度；物理 data 和 pointer section 各自最多 65535 words/slots。原始 source 字节与 token 预算由 AST parser 负责。BoundCodegenOptions 另限制输出字节数，并可关闭 metadata 或普通 JSON 字段入口。

新增测试源码为 tests/model-capnp/schema_layout_unit.cpp、bound_codegen_unit.cpp、union_unit.cpp，分别覆盖固定 schema/预期布局、生成代码片段和实际 union/void/list 编解码调用。它们没有被编译或运行；本轮没有执行任何生成器、安装或互操作程序。

格式依据：[Encoding](https://capnproto.org/encoding.html)、[Schema Language](https://capnproto.org/language.html)；字段布局细节参照公开编译器的 [布局定义](https://github.com/capnproto/capnproto/blob/master/c%2B%2B/src/capnp/compiler/node-translator.c%2B%2B)。本实现使用自有数据结构和源码表达。
