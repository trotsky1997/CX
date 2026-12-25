# CX / CXC：面向真实 C++ 用户工程的编译性能路线

调研日期：2026-12-25。对应 CX roadmap 01.24、03.5、04.11、07、20、25、28。目标不是仅缩短 CX/CXC 自举，而是在相同功能、目标、诊断、优化等级及正确性下，降低普通 C++ 工程从编辑到可运行产物的端到端延迟及大型工程吞吐成本。CX 本身是 dogfooding 样例之一。本报告是功能交付设计，不宣称尚未测得的提速，也不另建基线或执行校验和核对。

## 1. 结论与所有权

总耗时的关键路径由工程/依赖解析、输入发现、调度排队、预处理与前端、IR/后端、对象输出、归档/链接、材料化、运行前准备组成。并发阶段的墙钟时间不能简单相加；分别报告关键路径、累计 CPU、排队/等待，以及进程树内存峰值。

**CX 必须自主控制构建语义**：统一配置、包/模块图、真实依赖、精确失效、动作/产物缓存、调度、工具链与链接选择、观察和报告。**CXC 负责单次编译的成本**：语义正确的快速扫描、解析/类型/模板、可复用前端材料、低耗 LowIR passes、后端与对象输出。对于外部编译器、链接器、远端缓存与执行，优先接入已有接口而非重写全部后端；CX 仍负责产品级的结果合同。模块/BMI 是两者最值得共同投入的接口。

## 2. 成熟系统的一手资料与启示

| 参考 | 核心做法 | CX 吸收的设计 |
| --- | --- | --- |
| [Ninja manual](https://ninja-build.org/manual.html) | 显式/隐式/order-only 依赖、depfile、动态依赖、restat、任务 pool。 | 自有 DAG 只释放已满足前置的动作；不变生成物不传播失效；无全局层级 barrier。 |
| [CMake C++ modules](https://cmake.org/cmake/help/latest/manual/cmake-cxxmodules.7.html)；[Clang modules](https://clang.llvm.org/docs/StandardCPlusPlusModules.html)；[MSVC /scanDependencies](https://learn.microsoft.com/en-us/cpp/build/reference/scandependencies?view=msvc-170) | 编译器扫描模块提供/消费关系，用 P1689 等信息更新编译图；Clang reduced BMI 可随对象编译产生，支持非级联变化的优化方向。 | 兼容实际依赖事实格式；采用后端保证的 BMI 兼容和非级联行为，绝不按文件名猜测语义。 |
| [GCC PCH](https://gcc.gnu.org/onlinedocs/gcc/Precompiled-Headers.html)；[Clang PCH Internals](https://clang.llvm.org/docs/PCHInternals.html)；[CMake PCH](https://cmake.org/cmake/help/latest/command/target_precompile_headers.html) | 公共头解析/语义处理一次，Clang AST 按需读取；PCH 复用须满足宏及编译配置条件。 | 以公共头的实际闭包和兼容配置分组；CXC 负责可序列化前端材料。 |
| [ccache](https://ccache.dev/manual/latest.html)；[sccache](https://github.com/mozilla/sccache) | direct/depend 路径避免不必要的预处理；编译缓存可共享，预处理缓存有搜索路径等边界。 | CX 动作缓存默认；可选 compiler wrapper，不叠加重复判定，不默认开启牺牲准确性的 sloppiness。 |
| [Bazel remote caching](https://bazel.build/remote/caching)；[REAPI](https://github.com/bazelbuild/remote-apis)；[FASTBuild caching](https://www.fastbuild.org/docs/features/caching.html) | 分离动作元数据和产物存储，本地/网络复用；cache miss 也有成本。 | 先本地正确，后可选接入远端动作缓存/执行。远端必须显式授权、限定来源与权限，不自动上传工程或凭据。 |
| [Buck2 daemon](https://buck2.build/docs/concepts/daemon/)；[DICE](https://buck2.build/docs/insights_and_knowledge/modern_dice/)；[architecture](https://buck2.build/docs/concepts/architecture/) | 按项目保存增量计算状态，只重算受影响图节点，值未变可阻断传播。 | 缓存项目解析、配置和依赖图；确有重复启动/全图扫描瓶颈才引入 daemon；离线冷启动不依赖 daemon。 |
| [Bazel persistent workers](https://bazel.build/docs/persistent-workers)；[dynamic execution](https://bazel.build/docs/dynamic-execution)；[MSVC /MP](https://learn.microsoft.com/en-us/cpp/build/reference/mp-build-with-multiple-processes)；[CMake pools](https://cmake.org/cmake/help/latest/prop_gbl/JOB_POOLS.html) | worker 复用进程/部分状态；编译链接资源不同；多层并发会放大线程数。 | CX 统一 CPU/内存/IO 预算；CXC 请求能隔离且实测有效才启用 worker。 |
| [Cargo build cache](https://doc.rust-lang.org/stable/cargo/reference/build-cache.html)；[build scripts](https://doc.rust-lang.org/cargo/reference/build-scripts.html) | 按目标/配置保留中间产物，构建脚本声明变化输入。 | 复用现有 CPS/锁定/离线机制，避免每项目重复编译可安全消费的依赖。 |
| [mold](https://github.com/rui314/mold)；[MSVC incremental link](https://learn.microsoft.com/en-us/cpp/build/reference/incremental-link-incrementally?view=msvc-170)；[Clang ThinLTO](https://clang.llvm.org/docs/ThinLTO.html) | 快速并行 full link、特定增量链接、并行/可缓存 LTO 后端是不同方案；有配置边界。 | 优先快速 full link 和链接结果缓存；仅工具支持时适配真实增量链接；LTO 本身不是编译提速。 |
| [Clang user manual](https://clang.llvm.org/docs/UsersManual.html)；[GCC developer options](https://gcc.gnu.org/onlinedocs/gcc/Developer-Options.html)；[MSVC Build Insights templates](https://learn.microsoft.com/en-us/cpp/build-insights/tutorials/build-insights-template-view?view=msvc-170) | 时间 trace、pass 时间、模板实例化与内存观察。 | 扩展 CX JSON 追踪，CXC 提供阶段时间；按实际热点开启昂贵的详细事件。 |
| [CMake UNITY_BUILD](https://cmake.org/cmake/help/latest/prop_tgt/UNITY_BUILD.html) | 合并源文件可减少重复解析，但与原 TU 语义和模块有边界。 | 不默认启用；显式允许且实测获益时才提供分组和排除。 |

## 3. 具体实施矩阵

| 优先级 / 工作流 | CX/CXC 应实现的能力 | 主要受益场景 | 完成门槛及限制 |
| --- | --- | --- | --- |
| P0 01A/04B | 精确增量正确性：无变化、单 TU、公共头、模块私有/接口、条件 include、缺失→出现头、生成头、工具链/选项变化；解释重新执行原因 | 编辑循环、CI | 正确结果和最小受影响任务集合；三 TU 基础已通过，其余待实现。 |
| P0 01A/28A | 持久工程/依赖图：分离 manifest、包图、动作图；局部求值；生成物实际输出变化才传播；文件事件作为提示、失漏事件时可靠回退 | 大工作区热启动、跨目标 | feature、target、配置、锁定与生成输入变化准确；避免无关目录/全图重算。 |
| P0 01A/03A/20B | 统一真实依赖扫描：depfile、P1689、MSVC JSON、CXC typed facts；目录/搜索顺序/宏改变保守失效；动态补充图边 | 模块冷/热构建、头文件变化 | 不靠正则猜任意宏语义；generated header、shadow、include_next、__has_include、分区循环/冲突实测。 |
| P0 01A/07B | 本地动作/产物缓存：区分动作身份、依赖记录、产品；复用对象、BMI/PCH、归档/链接及撤销；跨 workspace 仅相容时复用 | 热构建、切换分支 | 不错误共享 ABI、宏、语言、Strict、优化、调试配置；失败/不完整动作不成为成功缓存；正常清理预算。 |
| P0 04A/01A | 资源感知关键路径调度：预计耗时、编译/PCH/BMI/链接共享预算、内存压力和流水；防饥饿、并行乘法、固定 barrier | 大型冷构建 | 实际独立动作重叠，-j1 及上限可控；取消/失败不卡死；只按实测瓶颈调整权重。 |
| P0 01A/04B/03B/07A | 阶段/工作量报告：spawn、scan、plan、cache lookup/fetch、queue、compile、link、materialize、report；关键路径、CXC phase、内存 | 所有项目，尤其优化定位 | 重叠时间不能相加，单进程 max RSS 不等于进程树峰值。 |
| P1 01A/03A/07B | PCH 与标准/第三方模块：头闭包、宏、编译参数、工具链、目标分组；同组复用和真实依赖释放 | 大量公共头，多目标 | 无损诊断和语义；扩展已有 PCH pipeline；不同配置不误用。 |
| P1 03A/03B/07A/01A | BMI 与对象分开：后端支持时一次编译出对象+BMI，或分阶段；仅有效公共语义变化重编译消费者 | 模块工程 | 实现体变更只影响对象/链接；导出模板、inline、constexpr、约束、ABI 等变更须失效；未知能力保守。 |
| P1 01A/28B/07B | 共享依赖包/组件：锁定源码、组件条件、ABI、工具链与配置，复用安全已构建库及可重建接口 | 多项目重用依赖、CI | 跨 ABI 拒绝；兼容材料才消费、离线正常工作。 |
| P1 01A/03A | I/O/启动：缓存编译器发现、局部目录及依赖扫描、读取/映射、受控批输入，避免重复大型临时文本输出 | 大量短 TU、热命中 | 跨请求探测变化；统计进程、读字节、阶段时间；不用不安全持久状态。 |
| P1 03A/03B CXC | 前端：快速 token、解析、canonical type、名称查找；避免重复模板/约束/constexpr 工作，按真实语义上下文 cache | 模板密集、巨大 TU | ADL、可见性、宏、实例化上下文、目标、诊断等价；真实热点证明后改。 |
| P1 03B/07A/25A CXC | LowIR/后端：避免重复 lowering、text I/O、分析/pass；减少对象/重定位开销与安全并行 codegen | 巨大 TU、优化构建 | 优化级别、ABI、调试/异常语义、生成代码质量不悄悄降低。 |
| P1 07A/20B/01A | 快速链接：无变化不执行，撤销可复用；能力探测后适配 lld/mold/平台 linker，保留回退与 PDB/调试符号 | 编辑-启动、大型二进制 | 链接选项/顺序、资源变化准确；实际可执行，不强制不支持的目标/脚本。 |
| P2 01A/03A/03B | 可选本地 daemon/CXC resident worker：存局部项目图与只读 SDK/AST/索引，按请求隔离，资源预算、退出及非驻留回退 | IDE、watch、重复命令、大量短 TU | 冷启动独立；宏/符号/环境/错误不串扰、修改准确失效；有实际收益才默认启用。 |
| P2 07A/20B | 增量链接/ThinLTO 后端缓存，采用平台已有合法增量状态或并行后端 | 局部修改、release | 兼容性不满足 full link；非增量 release 不变；LTO 不等于提速。 |
| P2 01A/28B | 可选远端缓存/执行：本地动作成熟后适配 REAPI 或已有服务，先缓存再执行；显式权限/预算/超时及本地回退 | 大 CI、多机共享 | 授权 worker 实际 hit/miss、成本和回退；默认本地不依赖网络，不上传用户源码。 |
| P3 01A/03A | Unity/批大小显式 experiment，逐 TU 默认 | 非模块大型冷构建 | 实测收益且 ODR、宏、静态名和增量粒度可接受；模块/特殊 flags 不自动合并。 |
| P3 25A/25B | GPU 仅用于合法且同构的批量阶段，显式数据搬运/CPU fallback | 特定并行阶段 | CPU 功能就绪后真实设备，计传输和准备时间；不假定 GPU 能提升完整 C++ 前端。 |

P0 是产品必备核心，P1 依据实际瓶颈补齐；P2/P3 在前置具备且有实际收益后启用，网络服务及改变用户工程模式的选项不得强制。仍由原有 64 条工作线承担，不新增第65条。

## 4. CX 当前代码与验收顺序

- src/ready.hpp 已按剩余依赖链优先调度；src/build.cpp 使用该调度。src/native.cpp 已有 PCH/编译/链接流水和共用 job 限制；src/inputs.cpp、src/dependency_blocks.hpp、src/module_cache.cpp 已有输入观察及复用。不能据此断言持久图、资源加权、任意模块非级联或远端执行已完整。
- docs/benchmarks.md 含历史性能记录及局限，不是本次新测量。本次实际 M1 原生 [用户工程增量验收](../tests/native_incremental_compile_cli.py) 的 3/0/1/2 编译次数和 23/25/45 可运行输出已通过，并已接入 CI；仅证明普通 header/TU 的选定正确性，不是整体提速或跨平台证明。
- 顺序：原生 PUBLIC/PRIVATE/链接图完整 → 统一真实依赖和动作合同 → 精确失效及局部图复用 → 资源和阶段报告 → 观测到实际瓶颈后逐项优化 → 普通用户工程和 CX 自身 CI 都实测。CXC typed facts、模块材料、LowIR/后端可写独立实现和测试，不等待其它完整路线。
- 覆盖小 CLI、模板密集重头文件库、多 TU 库/应用、标准模块与私有/公共接口修改、生成文件、第三方依赖；选择已有真实工程（如 fmt 的适用原生目标）及 CX 自身。分别注明 Linux/Windows 与 CXC/GCC/Clang/MSVC 真实后端；冷/热、单 TU、公共头、模块私有/接口、配置切换、撤销分开。记录墙钟、CPU、关键路径、任务/命中、scan/compile/link、峰值内存及 I/O。对应本次实际变化的测试和必要时序，不建无关基线、不核验哈希、不交叉审查、不做无关测试与过早优化。
- 禁止通过暗降优化等级、关闭 Strict/警告、跳过所需输入、错误缓存命中、删测试或编译不完整目标换速度。正确产物、实际运行及功能回归是勾选前置。

### M2：模块编译批次和单元追踪是两项不同能力

合并是支持的后端在一次实际调用内编译多个独立 TU，不是文本拼接，不是同时排队。必须保证每个源的参数、编译目录、对象/BMI、失败归属与诊断可追踪；相互依赖的 module interface、implementation/partition 不能随意同批。无此能力时保持单 TU 执行。按编译器实际的 [P1689R5](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2022/p1689r5.html) 和 depfile 建边，区分模块提供者和文本头；[Clang 模块文档](https://clang.llvm.org/docs/StandardCPlusPlusModules.html) 区分一阶段与两阶段，不能把预编译与对象生成混为一谈。实际测试观察每个源、动作原因、编译调用次数、对象及 BMI，修改私有实现及公开接口分别运行消费者。未证实的后端能力绝不默认启用。

GNU opt-in 成对编译只处理冷构建中的两个无 import、参数匹配的具名模块接口，后继 TU 仍依赖每个提供者。到目前为止，后端独立插桩已观察到一次真实 GCC 调用产生两组 .gcm/.o，随后链接/运行消费者成功。新 CX 全项目和 SDK 仍要用 `tests/native_gnu_module_batch_cli.py` 验收，不能以此代替。普通运行默认不改变。
