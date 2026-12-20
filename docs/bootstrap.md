# CX 和 CXC 联合自举

[CX](https://github.com/trotsky1997/CX) 和 [CXC](https://github.com/trotsky1997/CXC) 都在仓库根目录声明 `cx.toml`。两个项目的发布构建使用相同的 CXC 预览配置。普通用户项目仍按自己的清单选语言版本。

| 工作区 | 成员 | 生成内容 |
| --- | --- | --- |
| CX | `cx`、`worker`、`launcher` | 命令行、Clang 语义分析进程、平台启动器 |
| CXC | `engine`、`cxc`、`cxc-native`、`runtime`、`cxabi`、`cxrt` | 共享引擎、宿主和原生驱动、内存与字符串函数、ABI、启动代码和编译器辅助函数 |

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
3. `self-host.json` 保存两代构建工具、编译器、源码、目标文件和最终产物的 SHA-256。每个目标的 `cached` 都应为零。`cxc.stage2.cx` 必须等于 `stage1.cx.sha256`，CXC 的第二代生产者必须等于第一代 CXC 的摘要。全部一致才会把第二代移动到输出目录。
4. `--test` 还会使用第二代工具运行两个仓库的测试。构建记录能检查一致性，种子和外部库的可信性仍需单独评估。

默认联合构建复用 CXC SDK 中的 GNU 前端、GNU 驱动链接输入和目标系统库。原生 cppgm 引擎保留独立入口。要重建 GNU 编译阶段和目标运行库，见 [CXC 的完整 Linux 自举](https://github.com/trotsky1997/CXC/blob/main/sdk/BOOTSTRAP.md)。GNU 与第三方源码沿用各自构建规则。

## 打包第二代

Linux SDK 从已经安装好依赖的构建机收集文件。Windows 使用固定的包清单，跨系统打包时先完整复制对应的第二代输出。以下脚本只接受联合自举结果，禁止混入种子二进制。输出目录应在仓库外。

```bash
python3 -I tools/package_sdk.py ../sdk-stage --host build/pair
python3 -I tools/release.py --host build/pair --sdk ../sdk-stage --out ../cx-release
python3 -I ../CXC/sdk/release.py --cx-source . --host build/pair --out ../cxc-release
python3 -I tools/package_windows.py --sdk ../win-sdk --cache ../cache --download
python3 -I tools/package_windows.py --reuse --sdk ../win-sdk --host ../win-pair --out ../win-release
```

`native.sdk-component = "cxc-host-config"` 和 `"cxc-driver"` 从所选 SDK 的 `lib/cxc-bootstrap/inputs.json` 读取宿主配置和有序链接输入。CX 检查宿主、编译器、前端和逐文件摘要。工作区无法通过这个字段指定外部链接路径。`native.reproducible = true` 为编译单元设置稳定随机种子和路径映射。`native.modules = true` 与旧式预编译头互斥。
