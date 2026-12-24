# MSVC 后端路线

状态：planned，对应 20.1–20.9。目标是让 CX 的原生工程模型直接驱动官方 MSVC 工具链，并与 CXC 的语言、Strict、Cpp2 能力及 Windows ABI 互操作组合。

## 后端范围

`cl.exe` 负责 C/C++ 编译，`link.exe`/`lib.exe` 分别承接链接与归档，资源和清单按需使用 `rc.exe`/`mt.exe`。这些动作进入 CX 构建图，保留命令、输入、产物、所选工具集和目标架构。MSVC 是可选后端，CXC 默认自包含路径继续独立交付。工具链配置使用既有 compiler/family 模型扩展，实际键名和 Schema 在实现时确定。

工具链发现接受显式目录，并能定位 Visual Studio 或单独安装的 Build Tools。环境准备限定在构建子进程，记录 toolset、Windows SDK、host/target、include/lib 路径；不修改用户全局环境或假定普通终端已经初始化。微软允许使用[独立 Build Tools 命令行工作流](https://learn.microsoft.com/en-us/cpp/build/building-on-the-command-line?view=msvc-170)，因此 IDE 安装与后端能力分别说明。

## 分阶段能力

1. 普通单目标 C++：工具链发现、编译与链接、响应文件、Windows 路径、产物及结构化诊断。
2. 静态库/DLL 与原生依赖：导出、导入库、资源、运行库选择及安装。
3. 增量与模块：源依赖、PCH、生成头、模块/分区/header units、IFC 与适用的标准库模块。
4. CXC 组合：Cpp2 输出、Strict 前置语义与源映射；接入 LSP 和 DAP。

编译参数按[官方 MSVC 选项](https://learn.microsoft.com/en-us/cpp/build/reference/compiler-options?view=msvc-170)建模，不能逐字套用 GNU 参数。语言标准、优化、异常/RTTI、编码和 Debug/Release 都进入编译上下文；缺少的 C++ 特性直接报出具体工具集的限制。

## 依赖、模块与 ABI

头文件及导入依赖按工具集适用接口接入；微软的 [`/sourceDependencies`](https://learn.microsoft.com/en-us/cpp/build/reference/sourcedependencies?view=msvc-170)提供 JSON 源依赖，具体扫描动作按所选版本建模。模块 IFC 由 MSVC 生成和消费，[`/ifcOutput`](https://learn.microsoft.com/en-us/cpp/build/reference/ifc-output?view=msvc-170)控制输出。不同编译器、架构和配置的模块材料分别存放，不将 CXC/GNU/Clang 的 BMI 当作 IFC 使用。

包身份表达目标架构、MSVC ABI、工具集兼容范围、CRT 与调试配置；`.lib` 静态库和 DLL 导入库区分处理。[`/MD` 与 `/MT`](https://learn.microsoft.com/en-us/cpp/build/reference/md-mt-ld-use-run-time-library?view=msvc-170)对应不同运行库选择，不能把它们混成一个通用“Windows 库”。C++ 异常、STL、分配器和对象跨 DLL 边界的限制单独列明。

## CXC、Cpp2 与 Strict

Cpp2 路线继续是 CXC 内建前端生成标准 C++，再交给选择的原生后端。CXC Strict 语义检查与 MSVC 编译是不同动作，前置检查必须反映同一源语言配置及支持的 ABI 环境。MSVC 开关不能替代 Strict；反射、契约与其他 C++29 请求也不因为选择 MSVC 自动具备。组合不成立时提供定位清楚的错误，用户显式选择受支持的工程配置。

## 用户交付

首批面向 Windows x64，包含 app、static、DLL、模块和 Cpp2 示例。随后按需求扩展 ARM64、更多调试后端和 CI 场景。所需 Build Tools/Windows SDK 是外部准备项；安装器文档记录许可与可再分发边界，不默认把微软专有工具收入 CX 基础包。源码实现、编译运行和发行支持逐阶段记录。

本次只把该能力纳入 roadmap，所有 20.x 条目保持未完成，未执行工具链检测、编译、运行或其他校验。
