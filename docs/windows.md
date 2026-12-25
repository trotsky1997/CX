# CX for Windows x64

## Windows x64

在下载目录打开 PowerShell。保留 `cx` 目录的完整结构。目标 ABI 为 MinGW-w64 UCRT，原生运行，无需 Visual Studio 或 WSL。

```powershell
tar.exe -xf cx-windows-x64.tar.xz
$env:Path = "$PWD\cx\bin;$env:Path"
cx new hello
Set-Location hello
cx run --offline
cx build --release --offline --json
```

直接运行单文件可用 `cx run hello.cpp`。使用 `cx new math --lib` 创建库后，在库目录执行 `cx test --offline`。使用 `cx doctor --json` 查看工具链，`cx check --json` 进行编译检查。以下涉及 Clang、CUDA、调试器和语义分析的操作需要相应的附加工具。

## CUDA 实验后端

在原生 Windows 上使用完整的 CX SDK，安装 [NVIDIA 驱动和 CUDA Toolkit](https://docs.nvidia.com/cuda/cuda-installation-guide-microsoft-windows/index.html) 以及匹配的 cuDNN。以下 PowerShell 示例需要换成实际安装路径。CUDA 根目录中应有 `bin/nvcc.exe`、`bin/ptxas.exe`、`bin/fatbinary.exe`、`nvvm/libdevice` 以及包含 CCCL、CRT 和 cuRAND 的 `include`。cuDNN 根目录应直接包含 `include/cudnn.h`。动态库可以在各自的 `bin/x64` 或 `bin` 下。

```powershell
$env:CX_CUDA_SDK = '1'
$env:CUDA_PATH = 'C:\GPU\CUDA'
$env:CUDNN_ROOT = 'C:\GPU\cuDNN'
cx backend cuda info --cuda-arch 89 --cudnn --cublas --json
cx backend cuda probe --cuda-arch 89 --cudnn --cublas --json
```

CX 用 nvcc 查询版本和架构。`clang++.exe` 为 CPU 与 GPU 编译 `.cu`，使用 NVIDIA 汇编和打包工具。两个编译器共用 CXC 的标准库头文件。CXC 编译普通 C++ 文件并调用 SDK 的 MinGW LLD 链接器连接 NVIDIA DLL。探针 JSON 的 `deviceCompiler` 和 `linker` 应分别显示 `clang-mingw` 和 `ld.lld`。抽取的运行库版本和编译器摘要随 `cx.lock` 保存。`CX_CUDA_CLANG` 可指定支持 NVPTX 的 x64 MinGW Clang。`CUDA_HOME` 已设置时优先于 `CUDA_PATH`。

在 RTX 4050 上测试的组合为 Clang 23.1.8、CUDA 13.1 和 cuDNN 9.29.0。此路径没有使用 Visual Studio。`cx run` 会为子进程设置运行库搜索路径。直接启动生成的程序时，需要在进程的 `PATH` 中提供 NVIDIA 动态库。驱动、开发包和模型权重单独安装。

## 自动化

```powershell
$event = cx build --json | ConvertFrom-Json
if ($LASTEXITCODE) { throw $event.error.message }
$event.outputs
$event.linkDetails
cx run --json -- --json
cx --help --json
```

一次性命令在标准输出写入一个 JSON 文档，构建进度在标准错误。`--` 后面的参数传给程序。原始输出保留 CRLF，二进制内容以 Base64 表示。`cx check --watch --json` 和 `cx dev watch --json` 逐行输出事件。用 `cx dev watch --control <PID> pause` 切换暂停，`retry` 立即重试，`stop` 结束监听。LSP、DAP、MCP、交互调试器等使用原生协议。`cx --help --json` 列出各命令的支持情况。

## 包与索引

```powershell
cx add vcpkg:magic-enum@0.10.0 --direct --as enums
cx pkg info bcr:magic_enum@0.9.7 --json
cx pkg info xmake:magic_enum@v0.9.7 --json
cx pkg tree --locked --offline --json
```

原生索引、vcpkg 端口、BCR 模块、Xmake 包、Conan v2 远端、Conan Git 索引和单独的 CX 仓库共享 `cx-package/1` 形状，保留原始版本和来源。`--direct` 选择上游适配器。CX 读取支持的配方子集，自动检查归档摘要和适用补丁。需要额外生成步骤、平台库或上游任意脚本的包须显式适配。可把一个只有 `cx.toml` 和源码的 Git 库作为直接依赖，也可以把它登记在共享索引里。

```powershell
cx add libabc --git https://github.com/acme/libabc.git --ref v1.2.0
cx registry manage add team https://github.com/acme/cx-index.git --ref main
cx add team:libabc@1.2.0
```

上面两条依赖路径任选其一，替换仓库地址和版本。`cx registry manage init` 在本地创建独立索引项目。`cx registry manage link --help` 给出把外部库的提交登记到共享索引的参数。链接和发布只写本地索引，提交与推送由维护者控制。推荐随后执行 `cx registry manage check` 与 `cx registry manage audit --json`。

## 运行时检查与重复构建

- `cx test --asan --ubsan` 自动选用 Clang 及匹配的 compiler-rt。已固定 GCC 的包需要先调整对应的编译器约束。Windows 目标没有可用的 TSan 运行库，`--tsan` 会返回明确错误。运行时检测只覆盖实际执行的路径。
- `cx dev fuzz --asan --seed 1234 --runs 1000` 执行 `fuzz/` 中的 libFuzzer 入口。`cx dev coverage` 使用 GCC 的 gcov，`cx dev profile` 使用 gprof。`cx inspect trace FILE --json` 报告编译阶段、实际耗时、采样得到的进程峰值工作集、整个作业峰值提交字节和总缺页次数。Windows 不拆分主次缺页，两个细分字段为 `null`。
- `cx evidence audit --tests --json` 在独立构建目录重编，再比较单元、产物和测试证据。`--semantic` 增加 Clang 语义比较。`cx evidence audit --repair` 可在发现差异后重建本地状态。`cx pkg why slow --json` 显示关键路径。链接通过 GNU ld 依赖文件或 LLD 实际读取记录跟踪外部库。
- `cx run --timeout 10 --sandbox` 使用 Windows 作业对象与无网络能力的 AppContainer，超时退出码为 124。程序、运行库和显式允许的输入复制进隔离目录。`cx pkg pack --smoke --split-debug --json` 测试打包后的程序和资源。可移植的场景输入通过 `--input` 声明。
- `cx remote` 只发送动作、选择条件和摘要。两端需预置相同源码与锁文件。工作进程以 `cx worker --allow-build --json` 接受单条请求，并按需单独授予 `--allow-tests`、`--allow-tools` 或 `--allow-artifacts`。首次运行会在工作区 `.cx\worker` 建立独立的编译器副本，需预留约 2 GB 和初始化时间。传输程序由 `--via` 指定绝对路径，必须可信。首次运行建议设置较宽的超时。每次最多回传 8 MiB 制品。不得把未经审查的下载文件自动执行。

## 2026-12-22 长路径源码增量

本节记录后续源码验收，尚不在 `0.1.0-preview.20261222.1` 公开包中。修复将 Windows 目录枚举切换到原生宽字符 API，内部使用扩展路径，向项目、缓存与 JSON 返回调用方的逻辑路径。目录树保持既有的不跟随 reparse point 策略；空路径的枚举、链接查询和清理分别保留错误／空结果／无操作约定。

冻结输入 `21b74615d18c85e02921fe0a4ac08141ec1c1f84` 的生产指纹为 `dbf71d6cea4a439ced08aa601dba6ea370ec4ce098ff5c2d6995f89227a5720b`。实际 CX 为 `b80a31a9b25d0f231c5c7081991d6e92bda3742e9a29afe363f603de7c030e0c`。构建记录是首轮 119 个冷编译单元，最终空路径修正后另有 **2 个重编译／117 个缓存**，其中 `inputs.cpp` 重编前后对象相同。没有把最终修正称为又一次 119 单元冷构建。

| 验收 | 结果 |
| --- | --- |
| 原生 Windows 源码恢复、校验与再导出 | 21 次调用／75 项检查通过；四个工程根均恢复成功，最终缓存头路径最长 324 字符 |
| 实际用户冷构建运行 | 前三个工程各 2 个单元／零缓存通过，覆盖最终源码缓存路径 279 字符 |
| 损坏材料与原子保留 | 损坏 bundle、损坏既有缓存拒绝，锁、用户源码与无关状态保留 |
| 固定 API 契约 | 从冻结生产文件提取完整且未改写的文件系统 namespace，2 单元冷构建运行通过；覆盖空路径、共享迭代器状态、深度、禁止递归、复制与清理，文件路径达 285 字符 |
| 实际长目录清理 | 13 个生成文件、最长 277 字符已清理，324 字符的依赖源码、锁和用户文件保持原字节 |
| Linux 相关控制 | 仅源码传递的 15 次调用／57 项检查及三个 C++29 语法单元通过；没有宣称重新构建 Linux 整个 CX |

固定 API 测试只执行修正后的实现，不执行旧版空路径清理。其独立测试 TU 补充标准头文件和相同 Path 别名，不伪造系统 API，也不代替真实 CX 产品的恢复与构建测试。对应入口为 [windows_filesystem.py](../tests/windows_filesystem.py) 与 [windows_long_paths.py](../tests/windows_long_paths.py)；CMake 在原生 Windows、指定内建 Cpp2 CXC 工具链时注册这两项。

上述首轮候选在根路径 225 字符的工程中遇到 GNU ld 写相对 `client.exe.link-deps` 失败，原始错误与产物继续保留。后续 [windows_link_paths.py](../tests/windows_link_paths.py) 对应的源码修复只重编 `link.cpp` 并重新链接，将 GNU 依赖输出参数改为原生扩展绝对路径，保持锁、缓存和 JSON 的逻辑路径。修复后根路径 225 字符、工作目录 248 字符的冷构建、运行、热缓存和输入变更重链接通过；四根源码恢复用例去除原来的 180 字符冷构建上限，覆盖最终缓存路径 324 字符及暂存路径 354 字符。测试包含真实 response-file 链接。旧 SDK、工具清单和系统策略没有修改；02.3 的完整 Windows 兼容范围仍待继续验收。

诊断时 `LongPathsEnabled=1`，CX 可执行文件带 `longPathAware=true`。原问题不能归因于未开启该系统设置。原始成功 `clean --json` 曾被旧 automation Schema 拒绝，功能清理与 Schema 验收分别记录；后续的 [缓存与清理合同](automation.md#缓存维护和清理)已用 Linux 与 Windows 的实际响应复验，未改写旧失败记录。

## 校验

执行 `cx toolchain show verify --json` 核对解压目录。下面几段专供维护者使用，需要独立准备完整的构建目录和开发库。请先阅读[联合自举指南](bootstrap.md)。把 `$Sdk` 指向该构建目录。

在源码根目录，可进一步运行以下分发包测试。删除 `--transfer` 可跳过包含完整工具链的离线传递。完整传递会在临时目录展开两个额外的 SDK 副本。`$TrustedManifest` 需替换为交付渠道提供的清单摘要。

```powershell
& "$Sdk\bin\python.exe" -B -X utf8 tests\windows_sdk.py --sdk $Sdk --tmp $env:TEMP --out windows-tests.json --sha256 $TrustedManifest --transfer
```

先完成[两代联合自举](bootstrap.md)，使用第二代的 `build-pair` 目录。重建分发包时使用 `tools/package_windows.py` 和 `tools/windows-lock.json`。需要支持 Zstandard 的 bsdtar、Python 3.11 或更新版本、curl，以及一个新的打包目录。`--download` 显式从固定地址填充缓存。构建程序、包档案、工作区和交付目录相互独立。Windows 本机用 MSYS2 trust 工具初始化证书。跨主机组装时用 `--certificates` 指向在 Windows 生成的同版本证书目录。组件、来源、版本、许可标识和校验值见 SDK 的 `windows-lock.json`、`share/licenses` 和 `third_party/licenses`。

```powershell
python tools/package_windows.py --cache pkg-cache --download --sdk sdk-stage
.\tools\build_windows.ps1 -Sdk .\sdk-stage -Build .\build-windows
python tools/package_windows.py --reuse --sdk sdk-stage --host build-pair --out dist
```
