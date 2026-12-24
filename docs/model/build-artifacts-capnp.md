# 构建产物报告的原生 Cap’n Proto 消费入口

首批实际采用对象是 CX 已有 cx-build-artifacts/1 结构化构建报告。公开 JSON 报告继续使用原格式；二进制格式由独立接口与显式 CLI 子命令选择。编码过程不会读取报告中列出的产物路径，也不依赖产物文件存在。

公共 owning 类型在 cx/model/build_artifacts.hpp：cx::model::build_artifacts::Artifact 和 Report。Report 持有 vector<Artifact>，每个路径、名称与状态均拥有文本存储。src/capnp_artifacts.hpp 的五个接口供 CX 命令入口调用：

| 接口 | 返回 |
| --- | --- |
| parse_artifact_report(json, model::options) | result<BuildArtifactReport> |
| artifact_report_json(report) | nlohmann::json |
| encode_artifact_report(json, CodecOptions) | result<Core Buffer> |
| decode_artifact_report(bytes, CodecOptions) | result<BuildArtifactReport> |
| decode_artifact_report_json(bytes, CodecOptions) | result<nlohmann::json> |

CodecOptions::packed 明确选择 packed；默认使用标准未压缩 framing。原报告的对象／列表／Text／数值被映射到明确 wire slot，路径保持原始文本，不作文件系统操作。缺省 linkStatus 在 JSON 结果中继续省略。模型输入错误沿用 cx.model.errors/1 的字段／下标路径与错误预算；wire 错误另有 segment、word 和字节位置。

标准 schema 源为 schemas/cx-build-artifacts.capnp，显式给出字段编号和 Report 文本／bool 默认值，供后续独立消费项目使用。本轮没有调用 schema 编译器。

## 固定 wire 布局

Report 数据区 1 word，指针区 8 slots。ok 使用 bit 0，默认 true。字段编号与存储位置分别固定：

| ordinal | JSON 字段 | wire |
| --- | --- | --- |
| 0 | format | pointer 0 Text |
| 1 | command | pointer 1 Text |
| 2 | status | pointer 2 Text |
| 3 | ok | data bit 0 Bool，default true |
| 4 | workspace | pointer 3 Text |
| 5 | target | pointer 4 Text |
| 6 | targetTriple | pointer 5 Text |
| 7 | configuration | pointer 6 Text |
| 8 | artifacts | pointer 7 List(Artifact)，inline composite |

Artifact 数据区 1 word，指针区 14 slots：

| ordinal | JSON 字段 | wire |
| --- | --- | --- |
| 0 | node | pointer 0 Text |
| 1 | component | pointer 1 Text |
| 2 | package | pointer 2 Text |
| 3 | version | pointer 3 Text |
| 4 | cpp | data bit 0 UInt32 |
| 5 | kind | pointer 4 Text |
| 6 | path | pointer 5 Text |
| 7 | configuration | pointer 6 Text |
| 8 | role | pointer 7 Text |
| 9 | target | pointer 8 Text |
| 10 | targetTriple | pointer 9 Text |
| 11 | sourceKind | pointer 10 Text |
| 12 | sourceDirectory | pointer 11 Text |
| 13 | workspaceMember | pointer 12 Text |
| 14 | linkStatus | pointer 13 nullable Text |

模型保留 build/produced/ok=true 及 cx-build-artifacts/1 的协议身份；configuration 使用 dev/release，role 使用 host/target，sourceKind 使用 workspace/registry。较新协议若改变这些取值应新增协议版本或显式扩展模型。

## 按需组件

CX_MODEL_CAPNP_BUILD_ARTIFACTS 开启 CX::ModelBuildArtifacts，源为 src/capnp_artifacts.cpp，依赖公共模型绑定与仓库已有 nlohmann JSON 头。只需要 wire 的项目链接 CX::ModelCapnp；不需要 JSON 报告或 iostream。CX_MODEL_CAPNP_ENABLE_STREAMS 单独开启标准流适配器。GPUI 原有组件不被迫依赖 Cap’n Proto。

安装由五个 export 组件组成，find_package(CXModelCapnp CONFIG COMPONENTS ...) 加载请求组件及其依赖：

| find_package 组件 | 安装组件 | 依赖 |
| --- | --- | --- |
| Model | CXModel | 无 |
| Wire | CXModelCapnp | Core 头随此组件安装 |
| Bindings | CXModelCapnpBindings | Model、Wire |
| Streams | CXModelCapnpStreams | Wire |
| Artifacts | CXModelBuildArtifacts | Bindings，附已有 nlohmann 头 |

按组件安装时需把表中依赖安装到同一 prefix；整套安装包含本次构建启用的组件。原生命名模块对应四个独立包 cx-model、cx-model-capnp、cx-model-capnp-binding、cx-model-capnp-stream；CX CLI 的报告适配器是 cx 应用的可选库入口。

## GPUI owning 状态

examples/gpui-artifacts/model.hpp 提供 ArtifactViewModel：receive(bytes) 解码 Report 后更新 gpui::State<Report>，渲染器通过 state().subscribe 订阅，rows() 给出拥有文本的显示行。调用者可在 receive 返回后释放传输 Buffer。解码失败时保留先前 report，并通过 error() 暴露结构化字段错误。

examples/gpui-artifacts/main.cpp 展示编码→状态接收→释放传输数据→消费显示行。该示例只使用 GPUI 的状态层，不要求窗口或图形平台后端；CX_MODEL_CAPNP_BUILD_GPUI_EXAMPLE 显式加入目标。

tests/model-capnp/artifacts_unit.cpp 已写真实报告形状、packed／未压缩、host／target、可选 linkStatus、字段错误、预算、截断及 GPUI 拥有生命周期测试。本轮没有执行配置、编译、测试或安装。
