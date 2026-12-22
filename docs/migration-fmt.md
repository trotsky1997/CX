# fmt 12.2.1 的真实 CMake differential

`tests/migration_upstream.py --case fmt` 比较固定 fmt 源码的 CMake/Ninja reference 与 CX 静态迁移后的原生构建。它只消费本地归档，不运行包管理器，不在用户安装或运行 CX 时增加 CMake、Ninja、Python、fmt 等依赖。

源码为 [fmt 12.2.1](https://github.com/fmtlib/fmt/releases/tag/12.2.1)，对应提交 [208219daff58f2a7438f6931cc2ddc358acf33ef](https://github.com/fmtlib/fmt/commit/208219daff58f2a7438f6931cc2ddc358acf33ef)。使用官方 `fmt-12.2.1.zip`，沿用 `cx-index/index.json` 中 `bcr:fmt@12.2.1` 的 `catalog.source.integrity`：

```text
URL: https://github.com/fmtlib/fmt/releases/download/12.2.1/fmt-12.2.1.zip
integrity: sha256-hwpJrOxbzasjau6oNOvX8LhUin2M6jPJlraHOjfy1Qw=
SHA-256: 870a49acec5bcdab236aeea834ebd7f0b8548a7d8cea33c996b6873a37f2d50c
bytes: 1487547
```

归档原文放在 `upstream/`，不会修改上游 CMake、头文件或库源码。测试仅在外层创建一个 CMake wrapper 和普通格式化客户端。相同客户端分别链接 `fmt::fmt` 与 `fmt::fmt-header-only`，因此同一源文件必须保留两个不同的编译上下文。

| 配置 | FMT_OS | FMT_SAFE_DURATION_CAST | FMT_SYSTEM_HEADERS | 实际编译对 |
| --- | --- | --- | --- | ---: |
| Release | ON | ON | OFF | 4 |
| Debug | OFF | OFF | ON | 3 |

两种配置都显式使用 C++17、关闭 C++ 扩展、共享库、上游 tests/docs/install/fuzz/CUDA/modules。Debug 显式指定 `CMAKE_CXX_FLAGS_DEBUG=-O0 -g`，避免把省略优化参数时的编译器默认值冒充成可直接对照的命令证据。reference 使用 Ninja；静态解释使用 CX 的 CMake 3.31 语言模型。这里没有声称两个 generator 的全部语义相同。

测试核对目标与源、实际 dialect/optimization/definitions、普通与 SYSTEM include、alias、接口宏的传播范围、静态库链接操作数、Debug postfix，以及普通整数、浮点和 range 格式化的输出。`FMT_OS=OFF` 必须去掉 `os.cc` 并保留库私有的 `FMT_OS=0`；header-only 客户端必须有 `FMT_HEADER_ONLY=1`，且不能链接 `libfmt.a` 或继承另一个库的 public definition。

启用上游 `FMT_DOC=ON` 的附加负例必须明确失败。固定源码当前在 `upstream/CMakeLists.txt:519:38` 读取 `$ENV{ProgramFiles}`，CX 返回 `migration-environment` 和真实源位置。测试不执行该环境发现分支或文档命令，也不把它静默忽略。

维护者可先查看所有固定来源，再提供本地归档及 reference 工具：

```sh
python3 -I tests/migration_upstream.py --list

python3 -I tests/migration_upstream.py \
  --case fmt \
  --cx /path/to/verified-core/bin/cx \
  --cxc /path/to/verified-core/bin/cxc \
  --cmake /path/to/maintainer/cmake \
  --ninja /path/to/maintainer/ninja \
  --archives /path/to/local-archives \
  --work /path/to/new-native-scratch \
  --linux-mode host-glibc --keep-work --validate \
  --out /path/to/result.json
```

`--validate` 使用维护者可选的 Python `jsonschema`。`--keep-work` 保留真实 reference/candidate 源码、编译数据库、对象及程序以便复核。fmt 结果包含所有原始命令、stdout/stderr、工具 SHA、两个 build report、逐目标/源的 flags 对照和位置诊断。静态解释、候选编译和客户端运行使用空 incoming tool PATH；Core 启动器可以提供其自身的 GNU 编译工具。reference CMake/Ninja 是明确的维护者边界。

本轮 Linux 实测为 38 项检查、23 个命令、7 个编译对、3 个目标，以及 9 个通过自动化 Schema 的 CX JSON 响应。普通库与 header-only 的 reference/CX 程序均得到：

```text
fmt=120201; int=0042; pi=3.14
join=2,4,8; hex=ff
```

原生 Windows 另做了两种配置的静态解释、候选发出和差异回放，以及同一上游环境读取负例，共 7 个通过 Schema 的调用；没有执行 Windows CMake/Ninja differential、编译、链接或客户端程序。

该用例没有选择 fmt-c，也没有验收上游完整测试、安装布局、docs/modules/CUDA/fuzzing、全部 CMake 语义或完美 ABI。它不能据此完成 roadmap 09.3 的全部项目范围。
