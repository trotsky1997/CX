# CX 和 CXC 联合自举

[CX](https://github.com/trotsky1997/CX) 和 [CXC](https://github.com/trotsky1997/CXC) 都在仓库根目录声明 `cx.toml`。两个项目的发布构建使用相同的 CXC 预览配置。普通用户项目仍按自己的清单选语言版本。

## 自身代码成为最佳实践模范

CX 与 CXC 的自举同时要求两个项目的代码本身代表、引领并使用 CX 最佳实践。工程结构、组件和接口、现代 C++29、Strict 与局部 unsafe、依赖和锁定、自有库、测试与诊断、文档及发布都需要在自身实际采用，并用生产使用中的问题推动工具和约定改进。用户应能从这两个项目的源码和日常命令中学习可复用的工程做法。

这层要求按 [roadmap 04.7–04.12](../ROADMAP.md) 单独验收，当前尚未完成。两代产物一致的记录只证明相应冻结输入的构建闭环与比较结果。自身实践需另行提供源码整改、实际命令、CI 和用户范例证据，登记已采用能力、待迁移债务及必要的引导边界；各项随对应功能并行推进。CX Formal 仍延期。

| 工作区 | 成员 | 生成内容 |
| --- | --- | --- |
| CX | `cx`、`cxrt`、`cxabi`、`worker`、`launcher` | 命令行、任务调度及其 ABI、可选的 Clang 语义分析进程、平台启动器 |
| CXC | `cxc`、`cxc-native`、`libcxc`、`cxclinker`、`cxlibc`、`cxlibcpp`、`cxcabi`、`cxcrt`、`cxcunwind`、`cxc-cpp2` | 两个驱动、共享引擎、原生链接器、五个运行库及内建 Cpp2 前端 |

每个 C++ 编译单元都启用 `-std=c++29`、`-fmodules`、`-freflection`、`-fcontracts`、`-fcontract-evaluation-semantic=enforce` 和 `-fpattern-matching`。清单要求 P2688R7、P2841R7、P2996R13、P3097R3 对应的探针通过。缺少能力就终止构建。C++29 是工作草案，这些开关与测试只说明当前实现覆盖的范围。

## 在 Linux 上重建

将两个仓库并排放置，从 CX 根目录运行。`CXC_HOME` 指向[完整的 CXC 引导 SDK](https://github.com/trotsky1997/CXC/blob/main/sdk/BUILD.md)。已有可用的 CX 时，直接把它的路径传给 `--cx`，跳过生成种子的步骤。使用新的输出目录。

```bash
export CXC_HOME=/path/to/cxc
./bootstrap.sh --build-dir build/host --prefix build/install --cxc "$CXC_HOME" -j 4
python3 -I tools/self_host.py --cx build/install/bin/cx \
  --cxc "$CXC_HOME/bin/cxc" --cxc-source ../CXC --out build/pair --test -j 4
python3 -I tools/verify_host.py build/pair --platform linux --cxc-source ../CXC
```

## 在 Windows 上重建

使用包含 UCRT64、LLVM 和开发库的 SDK，在 CX 根目录打开 PowerShell。使用原生 Windows Python。

```powershell
$Sdk = (Resolve-Path .\cx-sdk).Path
$Cxc = Join-Path $Sdk 'lib\cxc'
.\tools\build_windows.ps1 -Sdk $Sdk -Cxc $Cxc -Build .\build-host -Jobs 4
& "$Sdk\bin\python.exe" -I .\tools\self_host.py --cx .\build-host\bin\cx.exe `
  --windows-sdk $Sdk --cxc "$Cxc\bin\cxc.exe" --cxc-source ..\CXC `
  --out .\build-pair --test -j 4
& "$Sdk\bin\python.exe" -I .\tools\verify_host.py .\build-pair --platform windows --cxc-source ..\CXC
```

## 核对构建链

1. 初始 CX 和 CXC 分别构建两个工作区。每次都执行 `cx build --workspace --compiler cxc --offline --release --rebuild --json`。CX 直接通过 `#embed` 嵌入清单校验规则。Python 编排工作目录和比较结果。
2. 第一代 CX 与第一代 CXC 接管第二代的全部构建。每代使用全新目录，编译器身份发生变化时会在离线环境重新解析并锁定。省略 `--cxc-source` 可用固定 CXC 单独重建 CX，此时第二代会加 `--locked`，结果仅供开发。
3. `self-host.json` 保存两代构建工具、编译器、源码、目标文件和最终产物的 SHA-256。每个目标的 `cached` 都应为零。`cxc.stage2.cx` 必须等于 `stage1.cx.sha256`，CXC 的第二代生产者必须等于第一代 CXC 的摘要。内建 Cpp2 程序、支持文件、两份清单与其余完整编译器目录一起比较，不排除元数据。全部一致才会把第二代移动到输出目录。
4. `--test` 还会使用第二代工具运行两个仓库的测试。构建记录能检查一致性，种子和外部库的可信性仍需单独评估。

默认联合构建复用 CXC SDK 中的 GNU 前端、GNU 驱动链接输入和目标系统库。原生 cppgm 引擎保留独立入口。要重建 GNU 编译阶段和目标运行库，见 [CXC 的完整 Linux 自举](https://github.com/trotsky1997/CXC/blob/main/sdk/BOOTSTRAP.md)。GNU 与第三方源码沿用各自构建规则。

Cpp2 前端由 CXC 工程内部目标构建，安装到同版 SDK 的私有目录。其 `cpp2.json` 仅保存稳定的源码和构建配方；真实生产者、命令参数和对象摘要保存在 `self-host.json` 的外部构建 receipt 中。维护者验证及打包时会重新读取这些工具、源码、对象与产物，须保留本轮 `.build` 工作目录和输入快照。最终用户执行 Cpp2 不需要这些维护者构建目录，也不需要安装独立转译器。联合模式允许旧种子缺少内建前端，最终 SDK 必须完整；固定 CXC 的 CX-only 模式则要求种子已含该组件。

## 从精简包直接生成应用发行版

维护者在 Linux 上准备与目标平台、系统库和固定组件摘要相符的上一份精简包，使用刚才的第二代构建目录。`BASE_SHA256` 取自经过核验的 `toolchain.json` 摘要。脚本会重新生成用户项目需要的文件清单，校验两代构建证据，替换编译器和应用开发资源，再发布到新目录。

```bash
python3 -I tools/application_sdk.py \
  --base ../previous/cx --sha256 "$BASE_SHA256" \
  --host build/pair --cxc-source ../CXC --out ../application-release
```

使用 `--stage-only` 可仅生成待验证的解压目录。首次建立受信底包或更换依赖时才需要下面的完整维护环境。普通用户直接使用对应平台的应用发行包，见[自包含工具链](distribution.zh.md)。

### 在 Linux 重核 Windows 原始构建证据

原生 Windows 的 Cpp2 receipt 保留 `C:\\...` 或 `C:/...` 路径和实际命令。
在 Linux 打包 PE 时，须为记录涉及的每个盘符显式提供本机目录映射：

```bash
python3 -I tools/verify_host.py ../windows-pair --platform windows \
  --cxc-source ../CXC --windows-drive C=/mnt/c
python3 -I tools/application_sdk.py \
  --base ../previous-windows-core/cx --sha256 "$BASE_SHA256" \
  --host ../windows-pair --cxc-source ../CXC --windows-drive C=/mnt/c \
  --out ../windows-application-release --stage-only
```

可重复 `--windows-drive D=/mnt/d`；目录由维护者明确选定，脚本不会猜测
`/mnt/c`。API `verify_cpp2_receipt`、`verify` 与 `Application` 接受可选
`windows_drives={"C": Path("/mnt/c")}`，`package_windows.py` 也提供相同选项。
默认原生 Windows 核验无需映射；POSIX 绝对路径仍按当前系统读取，包括
Linux 生成 PE 的记录。顶层 SDK、源码及构建目录参数使用当前系统的路径。

映射根须为已存在、绝对且规范的目录。未知盘、UNC、盘符相对路径、路径
逃逸及间接路径会被拒绝。映射仅用于重新定位现场文件，原始 receipt 和
`proof.command` 不改写，调用实参仍逐字相等。生产者、源码、目标文件、
产物、工作目录、命令中的输入/输出身份与源码目录清单均继续核对。
链接时已重命名的 `.pending` 叶可以不存在，但其父目录必须规范，输出
仍须精确对应记录中的最终程序或该程序的 `.pending` 路径。维护者仍须
保留原始工具、源码快照和构建工作目录；映射不代替这些真实证据。

## 重建维护环境

Linux SDK 从已经安装好依赖的构建机收集文件。Windows 使用固定的包清单，跨系统打包时先完整复制对应的第二代输出。以下脚本只接受联合自举结果，禁止混入种子二进制。输出目录应在仓库外。

```bash
python3 -I tools/package_sdk.py ../sdk-stage --host build/pair
python3 -I tools/release.py --host build/pair --sdk ../sdk-stage --out ../cx-release
python3 -I ../CXC/sdk/release.py --cx-source . --host build/pair --out ../cxc-release
python3 -I tools/package_windows.py --sdk ../win-sdk --cache ../cache --download
python3 -I tools/package_windows.py --reuse --sdk ../win-sdk --host ../win-pair --out ../win-release
```

`native.sdk-component = "cxc-host-config"` 和 `"cxc-driver"` 从所选 SDK 的 `lib/cxc-bootstrap/inputs.json` 读取宿主配置和有序链接输入。CX 检查宿主、编译器、前端和逐文件摘要。工作区无法通过这个字段指定外部链接路径。`native.reproducible = true` 为编译单元设置稳定随机种子和路径映射。`native.modules = true` 与旧式预编译头互斥。

### Scoped local dogfood (M2 draft)

Use `python3 tools/develop.py --action dogfood --cx /path/to/new/cx --sdk /path/to/sdk --package cx-native-language-policy-test --offline` in a disposable checkout of this branch. This runs that registered native test with CX; other members are not silently credited. Without `--package` the complete ordered dogfood list runs. `--plan` only prints argv, and an unregistered package fails before CX starts. Use the same complete SDK and normal runtime mode throughout. This is local CI, not a GitHub workflow.

Current CLI self-hosting queries the built tool with `cx project schema`; the current SDK installer's Cpp2 probe is `cx tool cppfront --json`. When bootstrapping a historical SDK, use its pinned installer, not compatibility aliases in the new product.
