# 64 路文档草稿主责与四项验收

2026-12-25 03:54–03:55 SGT，根据用户要求更新；本地草稿，不授权发布。每个独立活动维护本模块的实现、测试源码与对应文档草稿；三个源码/草稿先就绪，实际依赖具备后才编译跑测。功能实现、对应测试源码、实际跑测通过、草稿完成四项同时满足才勾选。没有真实数据的草稿明示待验证；实际通过后补执行范围及结果。05A 负责组织、双语和生成参考，05B 本地站点集成与 CI，不能替代各模块主责，不公开发布/部署/push。跨仓工作分别维护自己的草稿，避免交叉覆盖。

每个文件填写：模块/API/CLI 任务；适用版本/平台/前置；真实声明/命令/配置来源；最小可执行正例及错误/边界；测试入口、状态与已实际观察的结果；未支持能力/待验证。不要凭空写签名/性能。未有文档的历史验收记录保留其原范围，不将历史执行证据直接冒充四门槛；随模块推进补齐相应草稿或保留待完成，不开展无关检查。

| 活动 | 仓库 | 文档草稿主题 | 草稿文件（相关仓） |
|---|---|---|---|
| 01A | CX | 项目创建、工作区、构建/检查/运行、依赖锁与 CLI 参数副作用；从真实 CLI descriptor 生成参考 | `docs/drafts/01A.md` |
| 01B | CX | 注册表、目录导入、metadata-only 与离线查询指南；来源、变体、消费边界 | `docs/drafts/01B.md` |
| 02A | CX | Windows 工程路径、进程、终端和平台桥接；Windows 真实支持矩阵 | `docs/drafts/02A.md` |
| 02B | CX | Windows 安装、升级、卸载与 SDK 使用教程；仅实际可用版本 | `docs/drafts/02B.md` |
| 03A | CXC | C++ 语言前端、语法/模板/类型、标准版本支持表；正反例与已知限制 | `docs/drafts/03A.md` |
| 03B | CXC | typed AST/LowIR lowering、标准语义与编译阶段手册；真实 IR/诊断示例 | `docs/drafts/03B.md` |
| 04A | CX+CXC | 自举、CX 自身 dogfooding、两仓开发环境与真实构建命令；分仓草稿 | `docs/drafts/04A.md` |
| 04B | CX+CXC | CI、组件装配、preview/stable 使用及发布前验收手册；不部署不发布 | `docs/drafts/04B.md` |
| 05A | CX+CXC | 文档总导航、双语编辑规范、CLI/配置/API参考生成、草稿接收与链接组织 | `docs/drafts/05A.md` |
| 05B | CX+CXC | Docs/Guides/Reference 网站、可执行教程入口、搜索/移动端与文档CI草稿；仅本地预览 | `docs/drafts/05B.md` |
| 06A | CXC | Strict 生命周期/拥有/借用、unsafe 边界和诊断教程；接受/拒绝/unknown 区分 | `docs/drafts/06A.md` |
| 06B | CXC | Lean 证据模型、证明覆盖和实际使用条件；形式证明与执行证据区别 | `docs/drafts/06B.md` |
| 07A | CXC | 原生 LowIR、ABI、对象/链接及运行时互操作；实际平台/机器码示例 | `docs/drafts/07A.md` |
| 07B | CX | SDK 安装布局、目标/toolchain 选择、真实消费及交叉编译指南 | `docs/drafts/07B.md` |
| 08A | CX | CUDA/cuDNN 可用工具链、显式 GPU 选项和 CPU fallback；真实平台条件 | `docs/drafts/08A.md` |
| 08B | CX | LFM2.5 DAPO 训练教程与最小配置草稿；实际 GPU 资源与待验证范围 | `docs/drafts/08B.md` |
| 09A | CX | CMake/xmake/Ninja 输入 IR、读取规则、迁移能力与不支持项 | `docs/drafts/09A.md` |
| 09B | CX | 迁移 plan→转换→验证可执行教程、差异和旧工程不被暗改的契约 | `docs/drafts/09B.md` |
| 10A | CXC | Wasm/WASI 编译阶段、ABI、目标和 linker 低层参考 | `docs/drafts/10A.md` |
| 10B | CX | Wasm SDK、target、run/test 教程；真实 WASI/平台支持 | `docs/drafts/10B.md` |
| 11A | CX+CXC | 必需/可选组件、依赖及公共边界文档；不夸大可移除依赖 | `docs/drafts/11A.md` |
| 11B | CX+CXC | 最小 SDK/二进制组件、交付和体积可解释说明；不虚构性能数字 | `docs/drafts/11B.md` |
| 12A | CXC | Cpp2 语法、类型、约束与正负示例；严格标注实际特性 | `docs/drafts/12A.md` |
| 12B | CXC | Cpp2 lowering、源映射、C++ 互操作/ABI 和诊断参考 | `docs/drafts/12B.md` |
| 13A | CX | 符号索引、声明身份、跨文件查询和位置坐标参考 | `docs/drafts/13A.md` |
| 13B | CX | `cx doc`/reference、真实 api.json 与符号来源、公开/私有边界与查询教程 | `docs/drafts/13B.md` |
| 14A | CXC | Lean IR/规则模型、定理边界及可运行 proof 使用说明 | `docs/drafts/14A.md` |
| 14B | CXC | 优化变换、后端等价性与可验证范围，区分实际证明/工程测试 | `docs/drafts/14B.md` |
| 15A | CX+CXC | 结构化诊断 schema、状态、位置/exit 协议版本及实际字段参考 | `docs/drafts/15A.md` |
| 15B | CX | 诊断建议、源映射、IDE 消费及明确 unknown 的用户指南 | `docs/drafts/15B.md` |
| 16A | CX | Model 描述符、JSON codec/schema、真实导出类型/字段和示例 | `docs/drafts/16A.md` |
| 16B | CX | Cap’n Proto schema/生成器、绑定、RPC 与流 API、端到端教程 | `docs/drafts/16B.md` |
| 18A | CX | Core Result、拥有/借用、文本/集合/数值 API 与最小可编译例子 | `docs/drafts/18A.md` |
| 18B | CX | FS/Async/Net/HTTP/进程资源 API，生命周期、错误与请求教程 | `docs/drafts/18B.md` |
| 19A | CX | LSP/TSP 安装配置、stdio 协议、能力及 IDE 工程导航教程 | `docs/drafts/19A.md` |
| 19B | CX | DAP/IPC/stdio 会话、客户端协议、启动调试与传输边界 | `docs/drafts/19B.md` |
| 20A | CX+CXC | MSVC 工具链发现、ABI/target、编译链接参考；平台条件明确 | `docs/drafts/20A.md` |
| 20B | CX | MSVC 构建、诊断、PDB、模块、Windows 用例教程 | `docs/drafts/20B.md` |
| 21A | CX | CXLINT 词法规则分类、配置、诊断和正负案例 | `docs/drafts/21A.md` |
| 21B | CX | CXLINT typed facts、fix 预览/应用、CI 和 IDE 联合行为 | `docs/drafts/21B.md` |
| 22A | CX | CXDBG 启动、进程/断点、栈与真实目标调试手册 | `docs/drafts/22A.md` |
| 22B | CX | CXDBG 符号、变量、表达式、DAP 交互与受支持边界 | `docs/drafts/22B.md` |
| 23A | CX | GPUI 布局、状态、输入、平台 adapter API 与可执行小例 | `docs/drafts/23A.md` |
| 23B | CX | GPUI 编辑器、绘制、可访问性与应用教程；真实窗口验收范围 | `docs/drafts/23B.md` |
| 24A | CX | CXFMT 样式、保护区、配置、格式化规则与最小示例 | `docs/drafts/24A.md` |
| 24B | CX | CXFMT 结构/range、edit/fix 与 IDE/CI 使用；修改语义与预览 | `docs/drafts/24B.md` |
| 25A | CXC | CPU/GPU 共享编译阶段、IR 与设备选择，CPU fallback 与当前边界 | `docs/drafts/25A.md` |
| 25B | CXC | CUDA 设备调度、GPU 分析/生成/链接、真实设备测试支持表 | `docs/drafts/25B.md` |
| 26A | CX | Tensor CPU dtype/layout/算子/graph/梯度 API 示例与边界 | `docs/drafts/26A.md` |
| 26B | CX | Tensor CUDA 后端、模型/训练教程；真实 CPU/GPU、设备约束和结果 | `docs/drafts/26B.md` |
| 27A | CXC | LowIR interpreter、typed entry、标准调用、多TU 支持与错误场景 | `docs/drafts/27A.md` |
| 27B | CXC+CX | REPL、脚本、程序 argv 透传及 CX CLI/SDK 接法；真实会话 | `docs/drafts/27B.md` |
| 28A | CX | CPS model、组件/配置/依赖选择参考；真实 schema 与错误条件 | `docs/drafts/28A.md` |
| 28B | CX | CPS 安装、ABI/BMI、资源和离线消费的完整最小例子 | `docs/drafts/28B.md` |
| 29A | CX | IPC 共享内存、同步与传输 API；平台和资源生命周期 | `docs/drafts/29A.md` |
| 29B | CX | IPC frame/request、Capnp RPC 与客户端/服务端短教程 | `docs/drafts/29B.md` |
| 30A | CX | Logging 字段、级别、sink/filter/格式化 API 和使用范式 | `docs/drafts/30A.md` |
| 30B | CX | 异步日志、生命周期/轮换、报告/应用整合教程 | `docs/drafts/30B.md` |
| 31A | CX | Test Registry、runner、fixture、断言、参数化 API 与第一份测试 | `docs/drafts/31A.md` |
| 31B | CX | 测试报告/并行/CLI/自家 CI，真实失败退出状态与用法 | `docs/drafts/31B.md` |
| 32A | CX | API 服务 runtime、路由、网络/请求/响应与生命周期教程 | `docs/drafts/32A.md` |
| 32B | CX | API 类型化模型、OpenAPI、客户端生成、实际应用和导出符号参考 | `docs/drafts/32B.md` |
| 33A | CXC | typed facts/CFG producer、公开声明与未知覆盖、精确 schema 与源映射 | `docs/drafts/33A.md` |
| 33B | CX | CxAnalyzer 查询/消费/IDE 集成、事实来源/限制、可解释诊断教程 | `docs/drafts/33B.md` |
