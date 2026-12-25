# MSVC 原生后端源码增量

本批实现源码包括工具链/SDK 目录发现、派生子进程环境、cl/link/lib/rc/mt 动作、头文件依赖资料、模块 IFC 动作、文本诊断、声明 ABI 与调试配置。Windows 构建子进程接收独立环境块，不改变全局环境；工具输出写入 stderr，命令返回 JSON。没有在本轮启动任何编译器或开发者环境脚本。

新增 `cx backend msvc discover/plan/build/dependencies/diagnostics/abi/debug-config`。`--from` 指定本地 JSON 描述，`--root` 指定目录。不带 --from 的 plan/build 读取原生 cx.toml。普通 `cx build/check --compiler msvc` 或 toolchain.compiler=msvc 接入首批本地 native 源集；check 在此后端只输出动作计划，不等同于 CXC 语义检查。模块、已解析外部库、资源等可使用显式动作描述。

首批自动项目适配仅接受显式 legacy native C++17/20/所声明的 C++23 preview，无隐式 Strict 降级；Cpp2、C++26/29、普通模块包及包依赖图的统一适配仍待推进。`/std:c++latest` 不是 C++29 支持承诺。新工具链不是默认 CXC 基础包的运行依赖。MSVC 程序、Windows SDK 与专有调试器由用户独立准备。

所有源码未编译、未运行、未测试、未核验。本批没有发现本机实际 toolset、没有编译用户项目、没有生成新的 SDK 或发布结论。长响应文件、增量动作执行、CXC Strict/Cpp2 组合及更广 ABI/平台支持后续推进。
