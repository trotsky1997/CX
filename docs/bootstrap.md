# 用 CX 和 CXC 重建工具链

CX 的清单、包定义、构建调度和缓存都参与自身构建。CXC 是真正执行 C++ 编译的程序。对两者分别检查可以发现不同的问题。编译器输出稳定不代表包图、命令或链接顺序也稳定。

## 先准备 CXC

下载与宿主匹配的完整 CXC 前缀，或按 [CXC SDK 构建说明](https://github.com/trotsky1997/CXC/blob/main/sdk/BUILD.md) 编译。Linux 示例中的 `CXC_HOME` 指向 `linux/stage/opt/cxc`。Windows 上应使用 `windows/prefix` 的完整内容。

```bash
"$CXC_HOME/bin/cxc" --version --json
"$CXC_HOME/bin/cxc" -print-prog-name=cc1plus
```

检查 `backend` 和完整性记录，目标三元组由 `cxc -dumpmachine` 给出。CXC 在 `share/cxc/sdk.json` 记录当前驱动、原生引擎、GNU C++ 前端、补丁清单与引导输入。CX 打包时会复核它们，另为 SDK 中的每个文件生成记录。跨机器传递时从可信来源核对外层清单摘要。单独持有一份自述清单无法证明发布者身份。

## Linux x86-64

在 CX 源码根目录执行。宿主依赖见 [README](../README.md#install)。

```bash
./bootstrap.sh --build-dir build/host --prefix build/installed --cxc "$CXC_HOME" -j 4
python3 -I tools/self_host.py --cx build/installed/bin/cx \
  --cxc "$CXC_HOME/bin/cxc" --out build/self-host --test -j 4
```

## Windows x64

使用与构建机匹配的 MinGW-w64 UCRT64、LLVM 和依赖库，参见 [Windows 文档](windows.md)。在 PowerShell 中运行。以下示例假定驱动位于已解压的 SDK 中，也可以单独指定前缀。

```powershell
$Sdk = (Resolve-Path .\cx-sdk).Path
$Cxc = Join-Path $Sdk 'lib\cxc'
.\tools\build_windows.ps1 -Sdk $Sdk -Cxc $Cxc -Build .\build-host -Jobs 4
& "$Sdk\bin\python.exe" -I .\tools\self_host.py --cx .\build-host\bin\cx.exe `
  --windows-sdk $Sdk --cxc "$Cxc\bin\cxc.exe" --out .\build-self-host --test -j 4
```

## 复核报告

`tools/self_host.py` 先在新的临时工作区使用初始版本运行 `cx build --release --offline`。CX 根据根清单依次构建 `cx`、`worker`，其中构建工具只为 CX 自己的 schema 生成器授权。第二次构建在同一源码位置隔离第一代缓存，执行第一代的 CX，加 `--locked --rebuild`，检查所有单元都重新编译。两次都使用同一个 CXC。

检查输出的 `self-host.json`。每个 `stage2` 产物的 `producer` 应等于 `stage1.cx.sha256`，两个 `cached` 计数都应为零，`identical` 两项应为真。可执行文件与工作进程分别在 `bin/` 中。运行 `--test` 还会用第二代执行平台集成测试。若未使用 `--test`，运行这份构建需要提供外部 CXC。

脚本使用 Python 隔离工作区、驱动两代和校验结果。真正的 CX 重建由 `cx.toml` 和成员包定义，不调用 CMake 或 Ninja。初始种子、C 库、LLVM、第三方头和外部库仍是输入。CXC 原生前端自举、含托管驱动的两代比较、含 GNU 编译阶段的完整重建分别见 [CXC 自举说明](https://github.com/trotsky1997/CXC/blob/main/sdk/BOOTSTRAP.md)。
