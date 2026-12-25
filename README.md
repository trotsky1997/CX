# CX · Linux 与 Windows 上的 C++ 工具链

[0.1.0-m2 源码开发里程碑与交接](docs/milestones/0.1.0-m2-handoff.md) · [发布说明](docs/milestones/0.1.0-m2-release.md)

[Core 首批实现与设计](docs/core.md) · [Formal 提案（延期）](docs/formal.md) · [安装与升级设计](docs/installation-design.zh.md)

[CXLSP 项目上下文、原生语义摘要与 DAP 拥有值接口](docs/editor-project-native-context.md)

[CXTSP：CPP/C++ 与 CPP2/Cpp2 类型协议](docs/cxtsp.md)

[CxAanalyzer：自有类型事实、诊断与 LowIR 原因查询](docs/cxanalyzer.md)

[工程 analyzer 配置、正常 check 与 CXTSP 显式刷新](docs/analyzer-project.md)

[开发路线图](ROADMAP.md) · [诊断设计](docs/diagnostics.zh.md) · [项目主页](https://trotsky1997.github.io/CX/zh/) · [English](https://trotsky1997.github.io/CX/) · [使用指南](https://trotsky1997.github.io/CX/zh/guide/) · [Mintlify 源码](manual/) · [CXC](https://github.com/trotsky1997/CXC)

**从一个 `.cpp` 文件开始。** 第一次写模块、增加依赖或启用测试时，再引入 `cx.toml`。同一个 `cx` 负责解析包、选择编译器、构建、测试、查询语义、生成文档和打包。CX 与 CXC 的发布工作区使用 C++29 预览配置。两套原生宿主共用命令和包格式。本文以 Linux 和 Bash 为例，Windows 用户请先读 [PowerShell 入门、SDK 校验及 Windows 限制](docs/windows.md)。

[从项目开始](#install) · [自包含工具链与运行库](docs/distribution.zh.md) · [Aurora 工作区](#aurora) · [依赖与交付](#packages) · [测试与调试](#quality) · [CI 和冻结评审](#ci) · [资源预算](docs/resource-budgets.zh.md) · [CMake、Ninja 和 Xmake 迁移](#migration) · [性能数据与复现方法](docs/benchmarks.md)

<a id="install"></a>
## 用 CX 开发自己的项目

安装完整的宿主预览包，即可获得 CX、CXC、内建 Cpp2 前端、标准库、链接器、运行时和包管理工具。在没有 GCC、Clang、Visual Studio、CMake、Ninja 或 Python 的机器上也能创建和运行本机项目。使用外部依赖时，首次拉取需要网络或预先准备的离线依赖。

当前公开版本为 [`0.1.0-preview.20261222.1`](https://github.com/trotsky1997/CX/releases/tag/v0.1.0-preview.20261222.1)，显式选择 **preview** 渠道。发行页面提供实际资产、校验和、来源及验证边界；当前没有 stable 发行记录。实验性 C++29 符合性仍为 partial。

## Linux x86-64 与 WSL

安装到可执行的 Linux 文件系统。默认启动器需要内核允许用户命名空间、挂载命名空间并提供 `/proc`。禁用这些能力的主机先阅读下面的 host-glibc 选择。安装器需要 curl、GNU tar/gzip 和常用 GNU 基础工具。

```bash
curl -fsSL https://trotsky1997.github.io/CX/install.sh | sh -s -- --channel preview
```

安装完成后打开新终端，再运行：

```bash
cx new hello
cd hello
cx run --offline
cx build --release --offline --json
```

### 禁止用户命名空间的 Linux 主机

如果内核禁止创建用户命名空间，而主机提供兼容的 glibc 和 `/proc`，请在安装以及运行 CX 之前显式选择以下模式。

```bash
export CX_LINUX_MODE=host-glibc
```

程序会用主机的动态加载器和 glibc，继续使用发行包内的 CXC、目标头文件、库和链接器。已在 glibc 2.43、无主机开发工具、关闭网络和嵌套用户命名空间的环境测试。较早的 glibc 可能缺少所需符号。此模式在主机文件系统中运行，只用于可信项目。若无法建立隔离，`--sandbox` 会报错。执行 `unset CX_LINUX_MODE` 恢复默认模式。

## Windows x64

在 Windows PowerShell 5.1 或更新版本中运行。目标 ABI 为 MinGW-w64 UCRT，原生运行，无需管理员权限、Visual Studio 或 WSL。

```powershell
& ([scriptblock]::Create((Invoke-RestMethod 'https://trotsky1997.github.io/CX/install.ps1' -ErrorAction Stop))) -Channel preview
```

安装完成后打开新终端，再运行：

```powershell
cx new hello
Set-Location hello
cx run --offline
cx build --release --offline --json
```

`cx upgrade --json` 沿用已安装渠道，`cx upgrade --rollback --json` 恢复上一个已验证 SDK。`cx uninstall --json` 撤销激活并保留 SDK；增加 `--purge` 才清理已验证且归安装器所有的载荷，保留项目和无关数据。固定版本、离线归档、便携安装与 JSON 结果见[安装器参考](install/README.md)。

单文件直接运行 `cx run hello.cpp`。`cx doctor --json` 可以检查实际选中的编译器，`cx toolchain pin cxc --sdk` 可以在项目中固定当前工具链。跨平台目标单独安装。调试器、Clang 语义分析、格式化、CUDA 和构建 CX 本身使用的工具按需配置。

## 自动化与构建证据

本补丁修复 Strict 工程中裸 `cx inspect safety --json` 配置查询的类型错误，并纳入 cxrt/cxabi 的局部 Strict 实践。两平台新联合双代、完整包及真实旧版升级/回退已通过；原版固定归档和记录保留。来源、范围和验收见[补丁记录](docs/preview-20261222-1.md)。

- [自动化接口与脚本示例](docs/automation.md) 说明 `--json`、监听事件、诊断来源、测试判定和场景交接。用 `cx --help --json` 发现可用调用。
- [独立工作端](docs/workers.md) 说明远程构建的授权、锁文件和产物校验。
- `cx project plan --json` 列出静态任务、工具与待授权步骤。`cx pkg why slow --json` 查看耗时和已测依赖路径，`cx pkg why rebuild 文件名 --json` 从消费者追到变化的提供者。
- `cx evidence audit --semantic --tests --json` 对比增量与空缓存构建，`cx pkg pack --smoke --json` 在解包后验证应用。

## 编译器选择

CX 默认使用 [CXC](https://github.com/trotsky1997/CXC)。用 `cx doctor --json` 检查实际选择、目标、驱动与前端摘要。在无 CXC 的源码引导环境中，CX 仍可用 GCC 构建自身。要强制使用指定的编译器，加 `--compiler cxc`、`--compiler gcc` 或 `--compiler clang`。显式选择不可用时命令失败。CXC 的宿主驱动嵌入 GNU 驱动并带有独立的 cppgm 前端，完整标准库项目使用前者。

新项目默认选 C++23。下面的命令在一个新目录中运行 C++29 工作配置。

```sh
cx new atlas --cpp 29
cd atlas
cx doctor --json
cx toolchain capabilities --list --json
cx toolchain capabilities --probe P2841R7 --cached --json
cx run --compiler cxc
```

在已有清单的 `[requires]` 中写 `proposals = ["P2841R7", "P2688R7"]`，可以要求构建前验证概念模板参数和模式匹配实验。历史接口和[实验状态](https://github.com/trotsky1997/CXC/blob/main/sdk/PROFILE.md)可能随提案变化。探测程序通过只说明所测用例可用。C++29 的最终范围尚未确定。

## C++ 数据模型

`cx add cx-model --offline` 把 JSON 校验库加入当前工程。导入 `cx.model` 后，可以从 C++ 结构体生成 JSON Schema、校验嵌套输入，并一次收到带字段路径的多条错误。C++23 可用[显式描述](examples/model-account/)，开启反射的 CXC 还可以从[聚合体及其注解](examples/model-team/)读取字段。见[中文手册](docs/model.zh.md)和 [English guide](docs/model.md)。

## Cpp2 与 cppfront

CX 自主维护 [`cx.cpp2/1` 语言规则](docs/cpp2-language.zh.md)。派生 cppfront 已纳入 [CXC 源码树](https://github.com/trotsky1997/CXC) 的 `sdk/frontends/cpp2`，作为 CXC 内建前端同工程构建和封存。它将 Cpp2 转成标准 C++，再由 CXC 至少按 Strict 模式检查和编译。

完整的基础 CX 工具链默认提供该宿主组件，无需额外安装前端或设置前端路径。用 `cx tool cppfront info --json` 核对 `provider: "cxc"`、语言号、CXC 版本、提交和清单摘要。可以直接 `cx run hello.cpp2`，也可以用 `cx new demo --cpp2` 创建工程。`cx check`、`cx build` 和 `cx test` 会处理关联的 `.h2`。升级、回退和离线移交按完整工具链进行。

[中文手册](manual/zh/cppfront.mdx) 和 [English guide](manual/cppfront.mdx) 给出了使用、工程身份锁定及 CXC 内部构建复验方法。另见[模块示例](examples/cppfront/)和[可执行验证](formal/cppfront/README.md)。

## CUDA、cuBLAS 与 cuDNN

Linux x64、WSL 和原生 Windows x64（实验性 Clang MinGW 后端）可以用 `cx backend cuda probe --cuda-arch 89 --cublas --cudnn --json` 编译并执行 GPU 探针。请按设备调整架构。目录版 SDK 通过 `CX_CUDA_SDK=1` 显式接入外部驱动、CUDA Toolkit 和对应的宿主编译器。详见[配置指南](manual/zh/cuda.mdx)与 [LFM2.5-350M 的 C++ DAPO 训练示例](examples/lfm2-dapo/)。模型权重与 NVIDIA 开发包需单独获取。

详细步骤见[Windows 指南](docs/windows.md)和[依赖说明](manual/zh/dependencies.mdx)。[联合自举](docs/bootstrap.md)单列了维护者使用的构建环境。

<a id="aurora"></a>
## 从单文件到多包工程

```cpp
#include <print>

int main() {
    std::println("Hello, CX");
}
```

保存为 `hello.cpp` 即可用 `cx run hello.cpp` 运行。`cx new demo` 创建应用，`cx new pixels --lib` 创建模块库及测试。在已有空目录中用 `cx init`。最小清单只需要一个名字。

```toml
[package]
name = "aurora"
```

[逐级示例](examples/aurora-toml/) 从单文件、应用、模块库、带依赖的使用方一直到平台选择。[完整 Aurora](examples/aurora/) 有五个成员，包含模块、命令行应用、宿主生成器、测试、文档示例和基准。可以把示例复制到独立工作区，再使用下面的命令。SDK 用户将第一行的示例路径改为 `"$CX_HOME/sdk/usr/lib/cx/examples/aurora"`。

```bash
mkdir -p /var/tmp/cx-demo
cp -R "$CX_SRC/examples/aurora" /var/tmp/cx-demo/aurora
cd /var/tmp/cx-demo/aurora
cx project config --check --workspace
cx project config -p image --explain package.cpp
cx project config -p image --explain scenarios.thumbnail.budget.peak-extra-bytes
cx project plan --workspace
cx lock --workspace --dev
cx build -p viewer --allow-tools --locked --offline --timings
cx test --workspace --allow-tools --locked --offline --sandbox
cx run -p viewer --allow-tools --locked --offline --sandbox
```

- `cx.toml` 和同目录的 `cx.*.toml` 是项目配置。分片不能重复定义同一字段。`cx project config --toml` 合并并打印原始声明，`cx project config -p image` 显示解析后的有效值。`cx project config --workspace --check` 只检查清单和所选约束，包解析用 `cx project plan`。
- `cx project schema` 打印[内置 JSON Schema](schema/cx.schema.json)。它描述 TOML 的结构。`cx.lock` 是机器写入的版本化数据，适合随项目提交。`.cx/` 是本地工作目录，保存产物、包、索引、调用记录、命名快照和候选基线，里面可能含源代码或用户样本。
- `--locked` 限制解析结果必须与锁对应，`--offline` 要求依赖在本地可用。`cx project config --check --json` 校验失败时以非零状态退出，`diagnostics` 数组给出原因。TOML 语法和字段错误包含源文件、行、列，重复字段的 `related` 指向先前的声明。`--allow-tools` 明确允许执行项目提供的构建工具。运行未知工程前先读生成器及其输入。`--sandbox` 限制被运行程序的写入和网络权限，文件系统仍可读，不提供敏感文件隔离。

<a id="packages"></a>
## 依赖、离线恢复和发布

CX 内置 `cx-index`、vcpkg、BCR、Xmake、Conan、Homebrew（Linuxbrew）、conda-forge、WinGet、Scoop 和 Chocolatey。它可以从 Git 直接添加单个 CX 库，也可以把整个仓库用作团队注册表。已有审核绑定的包优先使用该绑定，例如 `vcpkg:fmt` 对应 CX 的模块包。加 `--direct` 可指定读取上游配方。没有绑定的包直接进入上游解析。详见[注册表、Git 依赖和源码适配](docs/registries.md)。

```bash
cx add ../libabc --ref v1.2.0
cx add bcr:magic_enum@0.9.7 --as enums --json
cx pkg info vcpkg:nlohmann-json@3.12.0 --json
cx pkg info conan:fmt@11.1.4 --json
cx add conan:spdlog@1.17.0 --as logging --direct --json
cx add bcr:zlib@1.4 --as compression --direct --json
cx registry manage add xrepo https://github.com/xmake-io/xmake-repo.git --ref master
cx pkg search magic_enum --registry xrepo --offline --json
```

这些命令是独立示例。第一条需要已有的 Git 库仓库。`cx add --direct` 可以复用 CX 的 CMake 前端，从已校验的源码提取静态库及接口库的编译要求。上例中 spdlog 自动选择外部 fmt，zlib 用 C 前端编译并生成 `zconf.h`。可在 `upstream` 的 `build` 字段核对目标、实现文件、宏和生成文件摘要。详见[完整消费示例和适配限制](docs/registries.md#从上游源码生成构建配置)。

普通应用可以这样使用原生模块包并导出离线依赖。

```bash
cx new renderer --lib
cd renderer
cx add vcpkg:fmt
cx pkg tree
cx lock --dev
cx test --locked --offline --sandbox
cx pkg fetch --dev --locked --offline --out ../renderer-deps
```

`cx add` 在已有的唯一依赖表中添加声明。没有唯一归属时写入 `cx.toml`。`cx remove` 找到真正声明依赖的文件，并移除对应的来源记录。两条命令都支持 `--dry-run` 预览。如果更新锁失败，CX 会回滚本次写入，保留外部编辑。`cx update` 重新解析版本。`cx registry index check` 检查索引，`cx registry index add` 登记已有源码，`cx registry index bind` 关联已核对的外部目录记录，`cx registry index yank` 撤回旧版本。可用 `CX_INDEX` 选择独立的本地索引，`CX_SOURCE_ROOT` 可以指定独立源码目录。建议使用绝对路径。

**一并搬运编译环境**。在 SDK 中执行 `cx toolchain pin gcc --sdk`，再重新锁定。如果是交叉编译，再执行 `cx toolchain pin gcc --sdk --target linux-arm64`，并在 `lock`、`fetch` 和 `test` 上指定同一目标。

```bash
cx toolchain pin gcc --sdk
cx lock --dev
cx pkg fetch --locked --dev --with-sdk --out ../kit
sha256sum ../kit/bundle.json
cat cx.toolchain.toml
```

接收方需要项目源码、`cx.toml`、配置分片和项目 `cx.lock`，另行提供上一步得到的可信摘要。传输包不包含使用方工程源码。`BUNDLE_SHA` 是 `bundle.json` 的摘要，`SDK_ID` 是分片中 `sdk` 的值。不要混用压缩包、工具链清单和传输包三种摘要。

```bash
cx pkg fetch --from ../kit --install-sdk --sha256 "$BUNDLE_SHA"
cx +"$SDK_ID" test --locked --offline --sandbox
```

**发布库**。在 Aurora 示例根目录，先生成 API 基线，然后在另一个独立工程里导入、编译、链接已打包的模块。要运行自己提供的下游程序，再加 `--consumer /path/to/client.cpp --run-consumer`。CX 会在该文件前面导入所有公开模块。

```bash
cx doc -p image --test --save image-v1
cx pkg pack -p image --api-since image-v1 --dry-run
cx pkg publish -p image --api-since image-v1 --dry-run --json
cx pkg publish -p image --owner demo --project aurora --index-dir ../registry
CX_INDEX="$(realpath ../registry)" cx registry index check
```

本地发布先核对包和下游结果，再将源码按内容摘要放入索引的 `sources/`，最后更新 `index.json`。同名同版本不能更改。正式登记需要显式版本，`--require-license` 拒绝缺少许可证字段的本地包。声明字段和文件清单供审阅，不能证明拥有再分发权。命令不会上传到公共服务。

`cx pkg pack -p viewer --release --allow-tools` 为应用生成 tar 包、运行库需求、资源、许可证文件和组件清单。库包交付模块源码和选定依赖。用户仍需满足应用的动态库需求。API 比较识别已收集的公开声明和类型布局变化，二进制 ABI、所有下游调用与任意行为等价没有全量保证。

<a id="quality"></a>
## 开发、测试和语义工具

下列命令在 Aurora 工作区中运行。`-p` 接受工作区成员别名。

| 目的 | 命令 | 能看到什么 |
|---|---|---|
| 统一排版 | `cx fmt --workspace --check` | C++ 和 TOML 的排版差异。去掉 `--check` 才写入 |
| 检查编译 | `cx check -p image --strict` | 使用真实编译参数。模块依赖会先生成所需的接口 |
| 静态分析 | `cx lint -p image`、`cx fix -p image --preview` | CXLINT 原生诊断和修复建议，`--apply` 失败时回退 |
| 诊断和组合检查 | `cx inspect diagnostics -p image --json`、`cx evidence verify -p image` | 编译诊断、排版、严格检查、静态分析与带检测器的测试 |
| 内存与并发 | `cx test -p image --asan --ubsan`、`cx test -p image --tsan` | 分开检测运行时问题。TSan 需要内核允许相应的地址空间布局 |
| 重放与筛选 | `cx test -p image --filter thumbnail --save before`、`cx test -p image --filter thumbnail --since before` | 输入、断言、退出状态、测量结果和变化 |
| 覆盖率与模糊测试 | `cx dev coverage -p image`、`cx dev fuzz -p image --seed 3 --runs 200` | 行覆盖和可复现的模糊测试参数 |
| 性能 | `cx dev bench -p image --warmup 2 --repeat 10 --save local`、`cx dev profile -p thumb` | 包含进程启动的采样分布和 gprof 分析 |
| 编译过程 | `cx inspect trace packages/image/src/lib.cppm -p image --save local`、`cx inspect preprocess -p image packages/image/src/lib.cppm` | 前端耗时、模板相关事件与预处理输出 |
| 语义查询 | `cx inspect ast -p image --save api`、`cx inspect query symbol shrink2 -p image`、`cx inspect diff --semantic -p image --since api` | Clang 解析的声明、调用、类型布局、转换和跨版本差异 |
| [重载决议](docs/overload-decisions.zh.md) | `cx inspect query resolutions decode --save before`、`cx inspect query resolutions decode --since before --json` | 核对普通查找、ADL、候选拒绝原因和最终选中的函数。需要 CXC 声明 `cxc.overload.v1` 能力 |
| 结构操作 | `cx inspect search 'aurora::shrink2($A, $B)' packages/image` | ast-grep 的结构匹配。加 `-r` 预览改写，`--symbol` 可限制语义目标 |
| 文档 | `cx doc -p image --test --out ../image-docs` | 可离线浏览的 HTML、Markdown、API JSON 和示例测试结果 |

`cx check`、CXLINT、ASan、UBSan、TSan 和项目安全规则各有覆盖范围。CX 不提供 Rust 借用检查器的静态保证。`cx toolchain capabilities --json` 使用实际编译器逐项探测语言和标准库能力。C++26 与 C++29 的实验特性通过 `cpp` 版本和 `[requires]` 中的声明选择。后端不支持时应查看探测证据。`cx inspect query overloads` 展示已索引的同名声明，不能据此推断编译器内部所有被淘汰的候选。

### 保存一次调用

```bash
cx evidence scenario pin red 'aurora::shrink2({255,0,0,255},{0,0,255,0})' \
  -p image --evaluation both --expect '[255,0,0,128]' --sandbox
cx evidence scenario replay red --sandbox
cx evidence scenario compare red
cx evidence scenario export red --out ../red.json
```

该样本把不透明红色与透明蓝色合并。`both` 分别进行常量求值和运行期求值。`scenario derive` 要求说明改变判据的原因。`scenario steps` 可以查看主动用 `cx::trace` 记录的步骤。导出文件包含表达式和判据，导入后应当先审阅再执行。项目的调用记录只证明选定模块和输入的结果。

- `cx dev watch --session camera` 在 [viewport](examples/viewport/) 里演示应用自己保存和恢复状态。`SIGUSR1` 暂停或继续，`SIGUSR2` 重试。新程序失败时保留上一个可运行版本。
- `cx evidence tune sum --warmup 2 --repeat 10 --sandbox` 在 [dispatch](examples/dispatch/) 中比较后端。审阅结果后用 `--approve` 加测量摘要来固定选择。`cx.dispatch.lock` 记录实际批准的决策。
- `cx evidence boundary decode --release --sandbox --out ../decoder` 在 [codec](examples/codec/) 中验证直接调用、动态库和进程通道。输出含 C 头、实现和协议描述。取消在调用前检查，进程通道每次请求启动一个工作进程。
- `cx inspect graph`、`cx inspect explain`、`cx dev debug`、`cx ide lsp`、`cx ide dap` 对应构建图、诊断说明、GDB、clangd 和调试适配。`cx ide serve` 与 `cx ide mcp` 通过标准输入输出提供工程查询，读取已经生成的证据。

<a id="ci"></a>
## CI 与多人评审

在新的 Aurora 副本中执行。可以先选择 `-p image` 缩短反馈时间。要检查所有包，将本组命令统一改为 `--workspace`，执行测试时给经过审查的生成器加 `--allow-tools`。

```bash
cx lock -p image --dev --offline
cx evidence change save base -p image --locked --offline --sandbox --json > ../base.json
BASE=$(python3 -c 'import json; print(json.load(open("../base.json"))["id"])')
cx ci -p image --sandbox --offline --frozen base --frozen-id "$BASE" --out ../ci-base
REPORT=$(sha256sum ../ci-base/report.json | cut -d ' ' -f1)

# 修改实现后
cx evidence change compare base --require-id "$BASE" --out ../review.html
cx ci -p image --sandbox --offline --frozen base --frozen-id "$BASE" \
  --since ../ci-base --report-sha256 "$REPORT" --out ../ci-next
```

`change save` 固定源码、选择条件、输入、测试和配置。`change compare` 在隔离副本里比较当前工作区，也接受多次 `--candidate DIR` 或 `--overlay FILE`。候选改了冻结条件时，CX 把这些编辑列入保护项。`change apply` 只应用符合条件的候选并再次检查，失败时回滚。将可信基线标识保存在候选不能改动的位置。

`ci` 总是使用已锁定的依赖。`--since` 要求先前成功的证据目录，`--report-sha256` 能校验受信的报告摘要。报告记录执行环境、输入和判据摘要、测试与构建结果。`details.json` 包含阶段耗时和诊断位置，`comparison.json` 表示与上个版本的差异。`files.json` 核对输出文件，`--artifacts` 可附带产物。报告仍含包名、文件名和环境资料，共享前需要检查。`--scenario red` 要求回放有断言的命名场景，`--lint` 还需要预先执行一次同选择范围的 `cx lock --compiler clang --dev`。

### WebAssembly 与 WASI

Linux x64 与 Windows x64 共享一套目标约定。给开发机安装一个 [WebAssembly 目标包](manual/zh/wasm.mdx)后，`wasm32-unknown-unknown`、`wasm32-wasi`、`wasm32-wasip2`、`wasm32-wasip3` 可分别构建、锁定、验证和运行。目标包采用 WASI SDK 35 的 Clang 后端，`cpp = 29` 对应其预览模式。当前无法执行 CXC Strict 校验，有此要求的构建会报错。

```bash
cd examples/wasm-aurora
cx build --all-targets --release --json
cx run --target wasm32-wasip3 --release --locked --offline
cx run --target wasm32-unknown-unknown --release --locked --invoke blend -- 16 240 128
```

第一条构建命令返回四个目标的结果。两个运行命令分别输出 `aurora 128` 和 `128`。脚本可用 `cx backend wasm inspect FILE --json` 读取导出表或 WIT 接口。默认不给来宾程序开放宿主目录、环境变量或网络。

### 从 Linux x64 构建 Windows x64 应用

在 Linux CX SDK 旁安装 `cx-linux-x64-to-windows-x64-target.tar.zst`。先对照可信发布清单核对压缩包和 `.toolchain.sha256` 文件，再在下载目录中运行。

```bash
tar --zstd -xf cx-linux-x64-to-windows-x64-target.tar.zst
sha256sum -c cx-linux-x64-to-windows-x64-target.toolchain.sha256
id=$(cut -d ' ' -f1 cx-linux-x64-to-windows-x64-target.toolchain.sha256)
cx toolchain target add x86_64-windows --from "$PWD/windows-x64-gnu" --sha256 "$id" --json
cx toolchain target verify windows-x64-gnu --json
cx doctor --target x86_64-windows --json
```

`windows-x64-gnu`、`x86_64-windows` 和 `x86_64-w64-mingw32` 共用目标包、锁文件记录和缓存。TOML 中每个目标表只选一个拼法。原生 Linux 目标还可写成 `x86_64-linux`，Linux ARM64 可写成 `aarch64-linux`。在工程目录中运行下面的命令。

```bash
cx toolchain pin cxc --target x86_64-windows
cx build --target x86_64-windows --release --locked --offline --json
cx pkg pack --target windows-x64-gnu --release --offline --json
```

生成器在 Linux 上执行。CXC 使用 MinGW-w64 和 UCRT 生成 PE32+。项目选择 `--runtime shared` 时，CX 递归读取导入表，把目标包中需要的 DLL 与应用一起交付。由 `LoadLibrary` 在运行中加载的文件需要项目自行声明和部署。

普通 Linux 主机可以只做编译、链接和打包。WSL 互操作可用时，`cx run --target x86_64-windows` 和 `cx test --target x86_64-windows` 可以直接执行 Windows 程序。也可以设置 `CX_WINDOWS_RUNNER` 为外部执行器的绝对路径，或设为 `none` 禁用执行。使用 Linux 目录 SDK 时，路径必须在 SDK 的私有 `/usr` 之外可见。Windows 进程不受 Linux 沙箱约束。隔离测试、`pack --smoke` 和 Windows 的插桩检查请在原生 Windows SDK 中运行。WSL 互操作也会拒绝 `--timeout`。

### ARM64 目标包

先解开 `cx-linux-arm64-target.tar.zst` 和相应的校验文件。在解压目录中验证目标清单，再执行安装。安装后项目可以分别固定两个平台。

```bash
tar --zstd -xf cx-linux-arm64-target.tar.zst
sha256sum -c cx-linux-arm64-target.toolchain.sha256
ARM_ID=$(cut -d ' ' -f1 cx-linux-arm64-target.toolchain.sha256)
cx toolchain target add linux-arm64 --from "$PWD/linux-arm64" --sha256 "$ARM_ID"
cx toolchain target verify linux-arm64
cx toolchain target list
```

回到 Aurora 副本后，按平台锁定编译器并启动测试。

```bash
cx toolchain pin clang
cx toolchain pin gcc --target linux-arm64
cx lock --workspace --dev --target linux-arm64
cx build --locked --offline --target linux-arm64 -p viewer --allow-tools
cx test --locked --offline --target linux-arm64 -p image --sandbox
```

宿主是 Linux x86-64，交叉工具包提供 GCC 16.2.0、ARM64 用户态库与 QEMU。`cx toolchain target list` 中用于生成计划的其他平台描述没有包含相应的执行环境。模拟器上的耗时与实际 ARM 硬件性能应分开解释。

<a id="migration"></a>
## 从 CMake、Ninja 和 Xmake 迁移

`cx migrate` 可直接解释 `CMakeLists.txt`、`build.ninja` 和 `xmake.lua` 的受支持子集。三个前端共用目标图和 `cx.toml` 生成器，解释时无需运行 CMake、Ninja、Xmake、Lua 或 Python。在 [Aurora 示例目录](examples/cmake-aurora/) 中执行以下命令，分别从两份构建脚本生成独立工作区。

```bash
cx migrate cmake --target thumb --config Release --json
cx migrate ninja --target aurora_image --json
cx migrate cmake --rules migration.toml --out ../from-cmake --json
cx migrate ninja --out ../from-ninja --json
cx migrate diff ../from-cmake --json
cx migrate verify ../from-cmake --allow-build --allow-tests --json
cx migrate verify ../from-ninja --allow-build --json
```

在两个候选目录内执行 `cx run -p thumb --offline`，预期均为 `128`。直接解释结果使用 `cx.migration.ir/1`，提供配置、来源位置、目标依赖、编译参数、测试和链接顺序。CX 不执行任意 shell、自定义生成命令或上游包查找脚本。无法表示的语义会产生诊断。通过 `--rules` 将导入目标或 `-l` 参数映射到明确的注册表依赖，取包和构建各自独立执行。

在 Xmake 工程的源码目录中执行 `cx migrate xmake --out ../from-xmake --json`。已有同一工程的原始编译数据库时，可用 `cx migrate verify ../from-xmake --allow-build --reference-commands ../upstream/compile_commands.json --json` 核对候选。按配置检查 `referenceCommands.status`。编译项不同或证据不足都会返回 1，详情见[自动化协议](docs/automation.md)。

已有 CMake File API 数据时仍可使用 `cx migrate cmake --from-build DIR`。Ninja 文件在独立目录时用 `cx migrate ninja --from-build DIR`。查看[迁移手册](https://trotsky1997.github.io/CX/zh/guide/migration/)了解依赖映射、应用、回滚和配置限制。清理提示 `finalize --check` 只做检查。

## 缓存、证据与可复现实验

```bash
cx cache stats
cx cache verify
cx cache prune --max-bytes 512MiB --dry-run
cx cache export --out ../shared-cache
cx clean --dry-run
```

`cx clean` 清理中间产物，保留锁、包、缓存对象和场景。`cx cache prune` 释放孤立对象，`--max-bytes` 在预算内优先保留新写入的完整任务，按内容摘要去重。额度只针对对象库。`cx cache import --from DIR --sha256 DIGEST` 需要可信的 `cache.json` 摘要，导入后仍检查环境和输入。包含绝对路径的任务跨路径时可能无法复用。`cx build --rebuild` 强制重建。`cx build --json` 中的 `linkDetails` 区分本地命中、恢复产物与重新链接。显式声明 `native.precompile` 的项目按组准备预编译头，没有依赖的源文件可以先编译。`timings.unitsReleasedBeforeAllPch` 统计最后一组头就绪之前已放行的单元数。`timings.pchWithinPipeline` 为真时，头文件准备耗时已经包含在流水线耗时中。撤销共享头编辑时，CX 先核对历史输入，能直接恢复所有对象就不为这些对象重建预编译头。编辑器数据库使用文本头，避免引用过时的二进制。

| 脚本 | 用途 |
|---|---|
| [tests/e2e.py](tests/e2e.py) | CLI、配置、构建、场景、发布、缓存和迁移回归测试 |
| [tests/sdk.py](tests/sdk.py) | 在宿主 `/usr` 不可见且无网络的环境中恢复 SDK 和目标包，`--self-host` 还会从源码编译 CX |
| [tools/release.py](tools/release.py) | 从已验证的工具链选出应用开发文件，生成带库存及校验的工具链或源码归档 |
| [tools/install_asset.py](tools/install_asset.py)、[tools/install_release.py](tools/install_release.py) | 封存完整宿主安装资产，生成固定版本的 gzip tar / ZIP、平台发行记录和摘要 |
| [tests/real/run.py](tests/real/run.py) | 固定版本的 cppgm、OpenLara 与 fmt 工程 |
| [tests/latency.py](tests/latency.py) | 用独立进程重复测量启动、编译、还原和运行延迟 |
| [tools/self_host.py](tools/self_host.py) | 用 CX 和 CXC 重建两代开发工具链 |
| [tools/package_sdk.py](tools/package_sdk.py) · [tools/package_arm64.py](tools/package_arm64.py) | 从已有 Arch 工具链和校验过的 Debian 目标包组装离线环境 |

### 维护者发布流程

应用包只含开发用户程序所需的组件。维护者按[联合自举](docs/bootstrap.md)准备构建树，使用 [tools/application_sdk.py](tools/application_sdk.py) 从已核验的精简底包和第二代输出生成应用包。用 [tests/core_sdk.py](tests/core_sdk.py) 验证解压目录可以独立编译、链接、使用离线索引、运行测试与生成应用发行包。

本版仍是开发版。它使用本地文件目录交换缓存和发布源码，没有托管公共注册服务。构建与样本证据不能替代完整环境中的产品验证。第三方组件及许可证见 [third_party/licenses](third_party/licenses/) 和 SDK 的 `toolchain.json`。
