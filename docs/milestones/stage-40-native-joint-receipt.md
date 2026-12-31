# S40 · CX 与 CXC 普通 Native 联合验收

2026-12-31，候选 6w，Linux x86-64，CPU，C++29。五份输入经两仓脚本和实际文件联合核对，`cx.s40-native-joint.v1` 返回 `accepted`。完整自举覆盖编译器和 CX 的必需生产图。产品回归范围在下文单列。M09 的全图 Strict 证明归 [S40strict](stage-40strict-native-self-bootstrap.md)。

| 关口 | 本次实测 |
| --- | --- |
| G0 · M01 | CXC 从 Make 查询 717 个实现单元，加两个入口。CX 计划包含 18 包、958 个编译动作、933 条不同的源路径。保留多包对同源的不同上下文。 |
| G1 · M02–07 | 选定 SDK 有 16 个组件、285 个头文件、13 个归档和 51 个归档成员。每代实际安装、选取、链接和运行。另有 9 个 CLI 的 11 组测试覆盖共享所有权、线程同步、future、异常、分配、map、unordered、清单及异常 TLS。 |
| G2 · M08、M10 | 用真实源集、工具版本、目标、逐项编译参数、依赖、诊断、输出和内链输入对齐两代。CXC 的 19 个工作区目标、两种运行库来源、86 个标准库覆盖头另作清单校验。 |
| G3 · M11 | 维护候选 C0 逐项生成 N1。719 次成功，0 次未尝试，内链成功。新驱动安装至独立 SDK，直接运行并完成 Cpp2 正反例。 |
| G4 · M12 | N1 再从源生成 N2。两代各核对 1,604 个输入身份，719 个对象共 128,036,408 字节。两代各自的 719 个对象、300 个 SDK 文件和驱动逐字节一致。 |
| G5 · M13–15 | 调度种子驱动 N2 冷构建 CX。根包 641 项，其余 17 包 317 项。20 个真实模块、27 条导入边、17 个归档、1 次内部链接、128 个动态导入。X1 执行自己的项目构建和测试，16 步通过。 |
| G6 · M16 | 实物、版本、原始进程记录和增量结果联合检查通过。再以改动过的副本验证拒绝路径。源码发布和里程碑对应两仓独立记录。 |

## 清单为什么增长

CXC 逐个比较各版本 Make 展开的 `CXC_NATIVE_SOURCE_IDS`，另加 `dev/cxc.cpp` 和 `dev/cppgm.cpp` 两个入口。下表用 `dev/src/` 下的源码标识，扩展名均为 `.cpp`。列出的变化均为新增。已有 Strict 规则本身属于编译器源码，普通 Native 自举也要编译这些实现。

| 清单变化 | 新增实现 |
| --- | --- |
| [709](https://github.com/trotsky1997/CXC/blob/6e5f1295599cb8bbb7f4627c9129bc3bac9a03e5/dev/frontend_source_sets.mk) → 714 | `gpu_compile/native_strict_allocation_lifetime`、`native/link/native_strict_runtime_obligation`、`native/object/native_runtime_obligation_record`、`native/object/native_strict_allocation_machine`、`sema/native_strict_allocation_source` |
| [714](https://github.com/trotsky1997/CXC/blob/db9baeaad398fac731726a2276b6fba2a20a664b/dev/frontend_source_sets.mk) → 716 | `gpu_compile/lowir_facts_json`、`gpu_compile/native_strict_stack_epoch_policy` |
| [716](https://github.com/trotsky1997/CXC/blob/7945f7b62cf4c8025f2b884365b906755e4108cd/dev/frontend_source_sets.mk) → 719 | `driver/source_options`、`native/link/elf_shared`、`support/memory/compiler_heap` |

CX 的 17 个非根包保持 317 个动作。根包从 621 变为 634，再到 641 个动作。逐项对照生产清单可得到下列差异。

- 938 → 951 补齐原生 TOML 和项目加载、诊断所用实现。新增 `src/compiler_messages.cpp`、`src/content_hash.cpp`、`src/diagnostic_safety.cpp`、`src/feature_catalog.cpp`、`src/manifest_locations.cpp`、`src/native_toml_lexer.cpp`、`src/native_toml_parser.cpp`、`src/native_toml_parser_internal.cpp`、`src/native_toml_scalar.cpp`、`src/native_toml_source.cpp`、`src/native_toml_tree.cpp`、`src/native_toml_value.cpp`、`src/text_primitives.cpp`。
- 951 → 958 补齐内链实际需要的 formal 命令实现。新增 `src/formal_arguments.cpp`、`src/formal_command.cpp`、`src/formal_evidence.cpp`、`src/formal_historical_receipt.cpp`、`src/formal_inventory.cpp`、`src/formal_report_json.cpp`、`src/formal_view.cpp`。

## 从源码到可执行文件

C0 仅承担首次编译。CXC 的编译和链接均走 Native，使用 freestanding-runtime 和内部 cxclinker。两代自举共用时 327.904 秒，分别内链 1.942 秒和 4.153 秒。X1 冷构建命令为 422.101 秒，其中内链 18.573 秒，含计划、运行和证据采集的外层耗时 428.119 秒。调度种子和 X1 的内容一致，仍分别验证它们的生产过程。所有时长都包含各自运行环境的开销。

| 实物 | 字节 | SHA-256 |
| --- | ---: | --- |
| C0 | 40,938,888 | `15fe84f8cffd6181cb86c98c44ca3f02e17433a3e6e171397f7cdfcf2e5905f6` |
| N1 和 N2 | 22,344,344 | `33ec6566d636284c8ddc6ab858d923b151f3c3b33e1ba33099f17e0edcbf3b6d` |
| X1 | 49,324,032 | `de9ff10a521ecbbdec992a3134eea5dde93af4f8427957054ab788521328f655` |

N1 和 N2 均为静态链接的 Linux 编译器。CX 的动态依赖为 SQLite 3、libarchive、libyaml、OpenSSL libcrypto 3 和 glibc，由单独的 ABI 清单指定。未将这些系统库算作自举生成的组件。执行环境使用 Linux 虚拟机及隔离的 amd64 用户空间，部分时钟、I/O 和线程观测使用 x86-64 全系统 QEMU。这些数据不代表裸机性能。

## X1 自用和失效范围

每步调用同一代 X1 和已安装 N2。除独立项目测试外，生产构建总计 958 个动作。表中没有计入版本查询，其原始退出状态计入 16 步记录。

| 步骤 | 模块扫描 | 编译 | 新归档 | 链接 | 秒 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 首次热构建 | 0 | 0 | 0 | 0 | 46.856 |
| 错误注入（预期拒绝） | 0 | 1 | 0 | 0 | 27.396 |
| 恢复输入 | 0 | 0 | 0 | 0 | 49.783 |
| 版本变更 | 0 | 1 | 0 | 1 | 69.219 |
| 版本还原 | 0 | 1 | 0 | 1 | 80.008 |
| 私有声明 | 2 | 2 | 0 | 0 | 49.752 |
| 实现变化 | 2 | 2 | 0 | 0 | 49.495 |
| 公开声明 | 2 | 2 | 0 | 0 | 50.684 |
| 模块还原 | 2 | 2 | 0 | 0 | 50.908 |
| 最终热构建 | 0 | 0 | 0 | 0 | 48.993 |
| 实际项目测试 | 0 | 1 | 0 | 1 | 1.551 |

- 源码中注入 `#error`，仅预定编译失败。发布前后比较 2,933 个文件的目录项、身份、长度、权限、内容和增量账本，原产物可执行。恢复到原文后全部复用。
- 修改主入口时实际运行并读到 `cx s40-affected 0.1.0-dev`。还原后文件摘要和版本同时恢复。
- 在 regex 模块上依次加入私有声明、改变函数体、导出接口、恢复源文件。每次只重新扫描和编译该模块以及 logging.filter 导入者，复用其余 956 项。公开改动将导出数从 341/462 提高到 342/463，恢复后回到原值。对象内容无需新的归档和链接。未把复用计为一次完整 X2 生成。
- 本次冷构建 / 首次热构建用时比约 9.01。热构建仍需校验输入和依赖记录。编译器内存池、分块 I/O 等局部收益单独报告，不能据此推出整体开发用时缩短到十分之一。

## 测试和证据的范围

N1、N2 各保留 S39 内建 Cpp2 的 9 条观察。第一个程序的编译和链接成功，执行返回预期值 42，六个不支持的输入均被拒绝。N2 的另外 10 套测试覆盖构造和共享清理、嵌套初始化、模块、容器、赋值顺序、原位构造、浮点字符串、类型反射、函数契约、模式匹配。共 245 个测试动作、57 个编译记录、115 个诊断记录、59 个链接图像。

X1 在 133 个可见测试项目中执行 4 个，覆盖 app 参数合同、用例名通配选择、TAP UTF-8、分析器 phi 边。4 项全部成功。其余 129 项未选。联合验收的 57 个负例分为代际与发布 7 项、SDK 与 Cpp2 28 项、模块 8 项、跨记录 14 项。另有自用 21 项、N2 产品 10 项、X1 产品 32 项拒绝测试。

| 记录 | SHA-256 |
| --- | --- |
| cxc_receipt | `0390b93146faf3f165ff0d6c4434038cd350778557c39fe2af742c6302aa4a24` |
| cx_receipt | `61c4f5ecdb6663f5114b3f87924fbbf61f1ae1c3ca9de463d0a5f1bea57f3d0d` |
| self_use | `5638d8eb4df9c47c86dd22fd5d0f0f2f100896d59d9054ace14ea0f3486369a4` |
| cxc_products | `24c31256170d521d54583ced091d8f842024e036bd4e10b91463f03ef82b679e` |
| cx_products | `06da6d11960a0a195d6750326eace86742c6f6b02441ff1810eaaa8a6995b1dc` |
| joint | `ee87c64c0a2de1d02db9b9eb8759461699df4d0a664d799b604e88be9085d8ae` |

同一轮的原始路径、设备、inode 与文件内容由 Linux 上的联合检查核对。移动副本后可以复查内容和关联，不能重建原 inode。证据摘要定位该轮观测，不作为后续候选的通过条件。涉及系统库、安装路径或执行环境的差异必须另行说明。

## 复核入口

- [CX 真实自用步骤和时间](https://github.com/trotsky1997/CX/blob/stage-0.1.0-m2-s40/docs/drafts/04A-s40-native-cx-action-probes.md) 与 [联合检查命令](https://github.com/trotsky1997/CX/blob/stage-0.1.0-m2-s40/docs/drafts/18A-s40-native-physical-bindings.md)。
- [CXC 两代构建脚本](https://github.com/trotsky1997/CXC/blob/stage-0.1.0-m2-s40/sdk/native_self_bootstrap.py)、[编译器分配器验证](https://github.com/trotsky1997/CXC/blob/stage-0.1.0-m2-s40/docs/drafts/03B-s40-native-compiler-heap.md) 与 [运行库专项](https://github.com/trotsky1997/CXC/blob/stage-0.1.0-m2-s40/docs/drafts/15ZZ-s40-native-selected-archive-replay.md)。
- 全量 Strict 仍拒绝旧 `host.obj` 布局，未放宽判定。宿主课程套件、格式审计及其他历史检查不计入本次通过集合。当前范围没有宣称全部 C++29 提案、所有平台或仓库所有测试均已通过。

两仓发布记录见 [CX S40](https://github.com/trotsky1997/CX/releases/tag/stage-0.1.0-m2-s40) 和 [CXC S40](https://github.com/trotsky1997/CXC/releases/tag/stage-0.1.0-m2-s40)。交付后进入 [S40blood](stage-40blood-incremental-verification.md)，随后是 [S40header](stage-40header-header-scalability.md)、[S40strict](stage-40strict-native-self-bootstrap.md)、S40A、S40B、S40C、S41。
