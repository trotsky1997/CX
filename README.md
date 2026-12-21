# CX · Linux 与 Windows 上的 C++ 工具链

[项目主页](https://trotsky1997.github.io/CX/zh/) · [English](https://trotsky1997.github.io/CX/) · [使用指南](https://trotsky1997.github.io/CX/zh/guide/) · [Mintlify 源码](manual/) · [CXC](https://github.com/trotsky1997/CXC)

**从一个 `.cpp` 文件开始。** 第一次写模块、增加依赖或启用测试时，再引入 `cx.toml`。同一个 `cx` 负责解析包、选择编译器、构建、测试、查询语义、生成文档和打包。CX 与 CXC 的发布工作区使用 C++29 预览配置。两套原生宿主共用命令和包格式。本文以 Linux 和 Bash 为例，Windows 用户请先读 [PowerShell 入门、SDK 校验及 Windows 限制](docs/windows.md)。

[安装和自举](#install) · [Aurora 工作区](#aurora) · [依赖与交付](#packages) · [测试与调试](#quality) · [CI 和冻结评审](#ci) · [CMake 和 Ninja 迁移](#migration) · [性能数据与复现方法](docs/benchmarks.md)

<a id="install"></a>
## 自动化与构建证据

- [自动化接口与脚本示例](docs/automation.md) 说明 `--json`、监听事件、诊断来源、测试判定和场景交接。用 `cx --help --json` 发现可用调用。
- [独立工作端](docs/workers.md) 说明远程构建的授权、锁文件和产物校验。
- `cx plan --json` 列出静态任务、工具与待授权步骤。`cx why slow --json` 查看耗时和已测依赖路径，`cx why rebuild 文件名 --json` 从消费者追到变化的提供者。
- `cx audit --semantic --tests --json` 对比增量与空缓存构建，`cx pack --smoke --json` 在解包后验证应用。

## 编译器选择

CX 默认使用 [CXC](https://github.com/trotsky1997/CXC)。用 `cx doctor --json` 检查实际选择、目标、驱动与前端摘要。在无 CXC 的源码引导环境中，CX 仍可用 GCC 构建自身。要强制使用指定的编译器，加 `--compiler cxc`、`--compiler gcc` 或 `--compiler clang`。显式选择不可用时命令失败。CXC 的宿主驱动嵌入 GNU 驱动并带有独立的 cppgm 前端，完整标准库项目使用前者。

新项目默认选 C++23。下面的命令在一个新目录中运行 C++29 工作配置。

```sh
cx new atlas --cpp 29
cd atlas
cx doctor --json
cx capabilities --list --json
cx capabilities --probe P2841R7 --cached --json
cx run --compiler cxc
```

在已有清单的 `[requires]` 中写 `proposals = ["P2841R7", "P2688R7"]`，可以要求构建前验证概念模板参数和模式匹配实验。历史接口和[实验状态](https://github.com/trotsky1997/CXC/blob/main/sdk/PROFILE.md)可能随提案变化。探测程序通过只说明所测用例可用。C++29 的最终范围尚未确定。

## CUDA、cuBLAS 与 cuDNN

Linux x64、WSL 和原生 Windows x64（实验性 Clang MinGW 后端）可以用 `cx cuda probe --cuda-arch 89 --cublas --cudnn --json` 编译并执行 GPU 探针。请按设备调整架构。目录版 SDK 通过 `CX_CUDA_SDK=1` 显式接入外部驱动、CUDA Toolkit 和对应的宿主编译器。详见[配置指南](manual/zh/cuda.mdx)与 [LFM2.5-350M 的 C++ DAPO 训练示例](examples/lfm2-dapo/)。模型权重与 NVIDIA 开发包需单独获取。

## Windows x64

在 SDK 压缩包所在目录使用 PowerShell。默认 ABI 为 MinGW-w64 UCRT64。SDK 可以在没有 WSL、Visual Studio 和系统级开发工具的环境使用。

```powershell
. .\use-cx.ps1
cx doctor --json
cx new hello
Set-Location hello
cx run
```

## Linux 第一次运行

选择一种安装方式。命令以 Bash 和 Linux x86-64 为例。在 WSL 中建议把 SDK 和工作区解压到 Linux 文件系统。原始目录里的 `bin/cx` 是依赖宿主动态库的 Linux ELF。离线 SDK 里的 `bin/cx` 自带启动器和用户态工具。

### 方式一　解开离线 SDK

在包含下载文件的目录中执行。`sha256sum -c SHA256SUMS` 会检查清单中的全部交付文件。只下载了某个压缩包时，先从清单中筛出该文件再检查。校验值应从可信交付渠道保存。

```bash
grep '  cx-linux-x64-sdk.tar.zst$' SHA256SUMS | sha256sum -c -
mkdir -p /var/tmp/cx-demo
tar --zstd -xf cx-linux-x64-sdk.tar.zst -C /var/tmp/cx-demo
export CX_HOME=/var/tmp/cx-demo/cx-sdk
export PATH="$CX_HOME/bin:$PATH"
export CX_SDK_STORE=/var/tmp/cx-demo/toolchains
export CX_TARGET_STORE=/var/tmp/cx-demo/targets
cd /var/tmp/cx-demo
cx --version
cx doctor
cx new hello
cd hello
cx run
```

SDK 包含 CXC 及配套的 GNU 17 开发快照、GCC 16.1.1、Clang 22.1.6、标准库、链接器、扫描器、Clang 工具、ast-grep、GDB 和项目配套文件。它用静态启动器和 bubblewrap 在子进程中挂载自己的 `/usr`。要求 Linux 内核允许用户和挂载命名空间、`/proc` 可用，安装目录可执行，工程位于 `/usr` 以外。它不会替换宿主的 `/usr`。受限容器中可以使用下面的系统工具链方式。SDK 中的示例在 `$CX_HOME/sdk/usr/lib/cx/examples`。

[发行包依赖说明](manual/zh/dependencies.mdx)列出了 Core 与完整版的分工。运行 [dependency_audit.py](tools/dependency_audit.py) 可以对照两个版本的清单，比较程序、动态库和各类工具的体积，并为 CLI 设置大小上限。

### 方式二　从源码或宿主二进制运行

`cx-linux-x64.tar.gz` 解开为 `cx/`，含宿主程序、源码、内置索引、示例和测试。预编译程序使用 Arch Linux 的 GCC、LLVM 和运行库。宿主库版本不匹配时从源码编译，或使用上面的 SDK。保留 `bin/` 与 `support/`、`schema/`、`cx-index/` 等目录的相对位置。

```bash
tar -xzf cx-linux-x64.tar.gz
cd cx
export CX_SRC="$PWD"
export PATH="$CX_SRC/bin:$PATH"
cx doctor
cx run examples/hello.cpp
cx run examples/import-std.cpp --compiler clang
```

从宿主创建初始 CX 需要 CMake 3.24 或更新版本、Ninja、GCC 16、Clang/LLVM 22 开发文件（含 `llvm-config`、`libclang-cpp`、`libLLVM`）、OpenSSL、SQLite、libarchive 和 libyaml 的开发文件。联网查询使用 curl，Git 源需要 Git。源码包含 toml++ 和 nlohmann/json。使用 GNU/Linux 的 tar、binutils、Python 3.11+。完整测试还用到 bubblewrap、clang-scan-deps、clang-format、clang-tidy、clangd、GDB 和 ast-grep。构建和测试需要足够的并行内存，`-j 4` 是一个保守起点。

```bash
# CXC_HOME 指向按 CXC 仓库 sdk/BUILD.md 构建或解包的完整 Linux CXC 前缀
export CXC_HOME=/var/tmp/cxc-17/linux/stage/opt/cxc
./bootstrap.sh -j 4 --cxc "$CXC_HOME" --build-dir "$CX_SRC/build/bootstrap" \
  --test --prefix "$CX_SRC/build/install"
export PATH="$CX_SRC/build/install/bin:$PATH"
python3 tools/self_host.py --cx "$CX_SRC/build/install/bin/cx" \
  --cxc "$CXC_HOME/bin/cxc" --cxc-source "$CX_SRC/../CXC" -j 4 --out "$CX_SRC/build/self-host" --test
```

`bootstrap.sh` 默认只用已有的工具。通过 `--wheelhouse DIR` 可以从本地校验过的 wheel 加载 CMake 和 Ninja，`--fetch-tools` 才会为这两个工具联网。`tools/self_host.py` 使用两个仓库的工作区清单。第一代 CX 和 CXC 负责第二代的全部编译。校验覆盖命令行、分析进程、启动器、两种编译器驱动和独立运行库，要求全部重新编译，并逐个比较目标文件和最终产物。输出目录应是新路径。初始引导可省略 `--cxc`，完整 C++29 测试和默认自举需要 CXC。详见[两代构建的输入、命令与校验](docs/bootstrap.md)。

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
cx config --check --workspace
cx config -p image --explain package.cpp
cx config -p image --explain scenarios.thumbnail.budget.peak-extra-bytes
cx plan --workspace
cx lock --workspace --dev
cx build -p viewer --allow-tools --locked --offline --timings
cx test --workspace --allow-tools --locked --offline --sandbox
cx run -p viewer --allow-tools --locked --offline --sandbox
```

- `cx.toml` 和同目录的 `cx.*.toml` 是项目配置。分片不能重复定义同一字段。`cx config --toml` 合并并打印原始声明，`cx config -p image` 显示解析后的有效值。`cx config --workspace --check` 只检查清单和所选约束，包解析用 `cx plan`。
- `cx schema` 打印[内置 JSON Schema](schema/cx.schema.json)。它描述 TOML 的结构。`cx.lock` 是机器写入的版本化数据，适合随项目提交。`.cx/` 是本地工作目录，保存产物、包、索引、调用记录、命名快照和候选基线，里面可能含源代码或用户样本。
- `--locked` 限制解析结果必须与锁对应，`--offline` 要求依赖在本地可用。`cx config --check --json` 校验失败时以非零状态退出，`diagnostics` 数组给出原因。TOML 语法和字段错误包含源文件、行、列，重复字段的 `related` 指向先前的声明。`--allow-tools` 明确允许执行项目提供的构建工具。运行未知工程前先读生成器及其输入。`--sandbox` 限制被运行程序的写入和网络权限，文件系统仍可读，不提供敏感文件隔离。

<a id="packages"></a>
## 依赖、离线恢复和发布

CX 内置 `cx-index`、vcpkg、BCR、Xmake 和 Conan。它可以从 Git 直接添加单个 CX 库，也可以把整个仓库用作团队注册表。已有审核绑定的包优先使用该绑定，例如 `vcpkg:fmt` 对应 CX 的模块包。加 `--direct` 可指定读取上游配方。没有绑定的包直接进入上游解析。详见[注册表、Git 依赖和源码适配](docs/registries.md)。

```bash
cx add ../libabc --ref v1.2.0
cx add bcr:magic_enum@0.9.7 --as enums --json
cx info vcpkg:nlohmann-json@3.12.0 --json
cx info conan:fmt@11.1.4 --json
cx add conan:spdlog@1.17.0 --as logging --direct --json
cx add bcr:zlib@1.4 --as compression --direct --json
cx registry add xrepo https://github.com/xmake-io/xmake-repo.git --ref master
cx search magic_enum --registry xrepo --offline --json
```

这些命令是独立示例。第一条需要已有的 Git 库仓库。`cx add --direct` 可以复用 CX 的 CMake 前端，从已校验的源码提取静态库及接口库的编译要求。上例中 spdlog 自动选择外部 fmt，zlib 用 C 前端编译并生成 `zconf.h`。可在 `upstream` 的 `build` 字段核对目标、实现文件、宏和生成文件摘要。详见[完整消费示例和适配限制](docs/registries.md#从上游源码生成构建配置)。

普通应用可以这样使用原生模块包并导出离线依赖。

```bash
cx new renderer --lib
cd renderer
cx add vcpkg:fmt
cx tree
cx lock --dev
cx test --locked --offline --sandbox
cx fetch --dev --locked --offline --out ../renderer-deps
```

`cx add` 在已有的唯一依赖表中添加声明。没有唯一归属时写入 `cx.toml`。`cx remove` 找到真正声明依赖的文件，并移除对应的来源记录。两条命令都支持 `--dry-run` 预览。如果更新锁失败，CX 会回滚本次写入，保留外部编辑。`cx update` 重新解析版本。`cx index check` 检查索引，`cx index add` 登记已有源码，`cx index bind` 关联已核对的外部目录记录，`cx index yank` 撤回旧版本。可用 `CX_INDEX` 选择独立的本地索引，`CX_SOURCE_ROOT` 可以指定独立源码目录。建议使用绝对路径。

**一并搬运编译环境**。在 SDK 中执行 `cx pin gcc --sdk`，再重新锁定。如果是交叉编译，再执行 `cx pin gcc --sdk --target linux-arm64`，并在 `lock`、`fetch` 和 `test` 上指定同一目标。

```bash
cx pin gcc --sdk
cx lock --dev
cx fetch --locked --dev --with-sdk --out ../kit
sha256sum ../kit/bundle.json
cat cx.toolchain.toml
```

接收方需要项目源码、`cx.toml`、配置分片和项目 `cx.lock`，另行提供上一步得到的可信摘要。传输包不包含使用方工程源码。`BUNDLE_SHA` 是 `bundle.json` 的摘要，`SDK_ID` 是分片中 `sdk` 的值。不要混用压缩包、工具链清单和传输包三种摘要。

```bash
cx fetch --from ../kit --install-sdk --sha256 "$BUNDLE_SHA"
cx +"$SDK_ID" test --locked --offline --sandbox
```

**发布库**。在 Aurora 示例根目录，先生成 API 基线，然后在另一个独立工程里导入、编译、链接已打包的模块。要运行自己提供的下游程序，再加 `--consumer /path/to/client.cpp --run-consumer`。CX 会在该文件前面导入所有公开模块。

```bash
cx doc -p image --test --save image-v1
cx pack -p image --api-since image-v1 --dry-run
cx publish -p image --api-since image-v1 --dry-run --json
cx publish -p image --owner demo --project aurora --index-dir ../registry
CX_INDEX="$(realpath ../registry)" cx index check
```

本地发布先核对包和下游结果，再将源码按内容摘要放入索引的 `sources/`，最后更新 `index.json`。同名同版本不能更改。正式登记需要显式版本，`--require-license` 拒绝缺少许可证字段的本地包。声明字段和文件清单供审阅，不能证明拥有再分发权。命令不会上传到公共服务。

`cx pack -p viewer --release --allow-tools` 为应用生成 tar 包、运行库需求、资源、许可证文件和组件清单。库包交付模块源码和选定依赖。用户仍需满足应用的动态库需求。API 比较识别已收集的公开声明和类型布局变化，二进制 ABI、所有下游调用与任意行为等价没有全量保证。

<a id="quality"></a>
## 开发、测试和语义工具

下列命令在 Aurora 工作区中运行。`-p` 接受工作区成员别名。

| 目的 | 命令 | 能看到什么 |
|---|---|---|
| 统一排版 | `cx fmt --workspace --check` | C++ 和 TOML 的排版差异。去掉 `--check` 才写入 |
| 检查编译 | `cx check -p image --strict` | 使用真实编译参数。模块依赖会先生成所需的接口 |
| 静态分析 | `cx lint -p image`、`cx fix -p image --preview` | clang-tidy 诊断和可审阅补丁，`--apply` 失败时回退 |
| 诊断和组合检查 | `cx diagnostics -p image --json`、`cx verify -p image` | 编译诊断、排版、严格检查、静态分析与带检测器的测试 |
| 内存与并发 | `cx test -p image --asan --ubsan`、`cx test -p image --tsan` | 分开检测运行时问题。TSan 需要内核允许相应的地址空间布局 |
| 重放与筛选 | `cx test -p image --filter thumbnail --save before`、`cx test -p image --filter thumbnail --since before` | 输入、断言、退出状态、测量结果和变化 |
| 覆盖率与模糊测试 | `cx coverage -p image`、`cx fuzz -p image --seed 3 --runs 200` | 行覆盖和可复现的模糊测试参数 |
| 性能 | `cx bench -p image --warmup 2 --repeat 10 --save local`、`cx profile -p thumb` | 包含进程启动的采样分布和 gprof 分析 |
| 编译过程 | `cx trace packages/image/src/lib.cppm -p image --save local`、`cx expand -p image packages/image/src/lib.cppm` | 前端耗时、模板相关事件与预处理输出 |
| 语义查询 | `cx inspect -p image --save api`、`cx query symbol shrink2 -p image`、`cx diff --semantic -p image --since api` | Clang 解析的声明、调用、类型布局、转换和跨版本差异 |
| 结构操作 | `cx ast 'aurora::shrink2($A, $B)' packages/image` | ast-grep 的结构匹配。加 `-r` 预览改写，`--symbol` 可限制语义目标 |
| 文档 | `cx doc -p image --test --out ../image-docs` | 可离线浏览的 HTML、Markdown、API JSON 和示例测试结果 |

`cx check`、clang-tidy、ASan、UBSan、TSan 和项目安全规则各有覆盖范围。CX 不提供 Rust 借用检查器的静态保证。`cx capabilities --json` 使用实际编译器逐项探测语言和标准库能力。C++26 与 C++29 的实验特性通过 `cpp` 版本和 `[requires]` 中的声明选择。后端不支持时应查看探测证据。`cx query overloads` 展示已索引的同名声明，不能据此推断编译器内部所有被淘汰的候选。

### 保存一次调用

```bash
cx scenario pin red 'aurora::shrink2({255,0,0,255},{0,0,255,0})' \
  -p image --evaluation both --expect '[255,0,0,128]' --sandbox
cx scenario replay red --sandbox
cx scenario compare red
cx scenario export red --out ../red.json
```

该样本把不透明红色与透明蓝色合并。`both` 分别进行常量求值和运行期求值。`scenario derive` 要求说明改变判据的原因。`scenario steps` 可以查看主动用 `cx::trace` 记录的步骤。导出文件包含表达式和判据，导入后应当先审阅再执行。项目的调用记录只证明选定模块和输入的结果。

- `cx dev --session camera` 在 [viewport](examples/viewport/) 里演示应用自己保存和恢复状态。`SIGUSR1` 暂停或继续，`SIGUSR2` 重试。新程序失败时保留上一个可运行版本。
- `cx tune sum --warmup 2 --repeat 10 --sandbox` 在 [dispatch](examples/dispatch/) 中比较后端。审阅结果后用 `--approve` 加测量摘要来固定选择。`cx.dispatch.lock` 记录实际批准的决策。
- `cx boundary decode --release --sandbox --out ../decoder` 在 [codec](examples/codec/) 中验证直接调用、动态库和进程通道。输出含 C 头、实现和协议描述。取消在调用前检查，进程通道每次请求启动一个工作进程。
- `cx graph`、`cx explain`、`cx debug`、`cx lsp`、`cx dap` 对应构建图、诊断说明、GDB、clangd 和调试适配。`cx serve` 与 `cx mcp` 通过标准输入输出提供工程查询，读取已经生成的证据。

<a id="ci"></a>
## CI 与多人评审

在新的 Aurora 副本中执行。可以先选择 `-p image` 缩短反馈时间。要检查所有包，将本组命令统一改为 `--workspace`，执行测试时给经过审查的生成器加 `--allow-tools`。

```bash
cx lock -p image --dev --offline
cx change save base -p image --locked --offline --sandbox --json > ../base.json
BASE=$(python3 -c 'import json; print(json.load(open("../base.json"))["id"])')
cx ci -p image --sandbox --offline --frozen base --frozen-id "$BASE" --out ../ci-base
REPORT=$(sha256sum ../ci-base/report.json | cut -d ' ' -f1)

# 修改实现后
cx change compare base --require-id "$BASE" --out ../review.html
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

第一条构建命令返回四个目标的结果。两个运行命令分别输出 `aurora 128` 和 `128`。脚本可用 `cx wasm inspect FILE --json` 读取导出表或 WIT 接口。默认不给来宾程序开放宿主目录、环境变量或网络。

### 从 Linux x64 构建 Windows x64 应用

在 Linux CX SDK 旁安装 `cx-linux-x64-to-windows-x64-target.tar.zst`。先对照可信发布清单核对压缩包和 `.toolchain.sha256` 文件，再在下载目录中运行。

```bash
tar --zstd -xf cx-linux-x64-to-windows-x64-target.tar.zst
sha256sum -c cx-linux-x64-to-windows-x64-target.toolchain.sha256
id=$(cut -d ' ' -f1 cx-linux-x64-to-windows-x64-target.toolchain.sha256)
cx target add x86_64-windows --from "$PWD/windows-x64-gnu" --sha256 "$id" --json
cx target verify windows-x64-gnu --json
cx doctor --target x86_64-windows --json
```

`windows-x64-gnu`、`x86_64-windows` 和 `x86_64-w64-mingw32` 共用目标包、锁文件记录和缓存。TOML 中每个目标表只选一个拼法。原生 Linux 目标还可写成 `x86_64-linux`，Linux ARM64 可写成 `aarch64-linux`。在工程目录中运行下面的命令。

```bash
cx pin cxc --target x86_64-windows
cx build --target x86_64-windows --release --locked --offline --json
cx pack --target windows-x64-gnu --release --offline --json
```

生成器在 Linux 上执行。CXC 使用 MinGW-w64 和 UCRT 生成 PE32+。项目选择 `--runtime shared` 时，CX 递归读取导入表，把目标包中需要的 DLL 与应用一起交付。由 `LoadLibrary` 在运行中加载的文件需要项目自行声明和部署。

普通 Linux 主机可以只做编译、链接和打包。WSL 互操作可用时，`cx run --target x86_64-windows` 和 `cx test --target x86_64-windows` 可以直接执行 Windows 程序。也可以设置 `CX_WINDOWS_RUNNER` 为外部执行器的绝对路径，或设为 `none` 禁用执行。使用 Linux 目录 SDK 时，路径必须在 SDK 的私有 `/usr` 之外可见。Windows 进程不受 Linux 沙箱约束。隔离测试、`pack --smoke` 和 Windows 的插桩检查请在原生 Windows SDK 中运行。WSL 互操作也会拒绝 `--timeout`。

### ARM64 目标包

先解开 `cx-linux-arm64-target.tar.zst` 和相应的校验文件。在解压目录中验证目标清单，再执行安装。安装后项目可以分别固定两个平台。

```bash
tar --zstd -xf cx-linux-arm64-target.tar.zst
sha256sum -c cx-linux-arm64-target.toolchain.sha256
ARM_ID=$(cut -d ' ' -f1 cx-linux-arm64-target.toolchain.sha256)
cx target add linux-arm64 --from "$PWD/linux-arm64" --sha256 "$ARM_ID"
cx target verify linux-arm64
cx target list
```

回到 Aurora 副本后，按平台锁定编译器并启动测试。

```bash
cx pin clang
cx pin gcc --target linux-arm64
cx lock --workspace --dev --target linux-arm64
cx build --locked --offline --target linux-arm64 -p viewer --allow-tools
cx test --locked --offline --target linux-arm64 -p image --sandbox
```

宿主是 Linux x86-64，交叉工具包提供 GCC 16.2.0、ARM64 用户态库与 QEMU。`cx target list` 中用于生成计划的其他平台描述没有包含相应的执行环境。模拟器上的耗时与实际 ARM 硬件性能应分开解释。

<a id="migration"></a>
## 从 CMake 和 Ninja 迁移

`cx migrate` 可以直接解释 `CMakeLists.txt` 和 `build.ninja`。两个前端共用目标图和 `cx.toml` 生成器，解释阶段无需运行 CMake、Ninja 或 Python。在 [Aurora 示例目录](examples/cmake-aurora/) 中执行以下命令，分别从两份构建脚本生成独立工作区。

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
| [tools/release.py](tools/release.py) | 将已构建的源码目录、可选的 SDK 与目标包封装到新目录，输出 SHA-256 清单 |
| [tests/real/run.py](tests/real/run.py) | 固定版本的 cppgm、OpenLara 与 fmt 工程 |
| [tests/latency.py](tests/latency.py) | 用独立进程重复测量启动、编译、还原和运行延迟 |
| [tools/self_host.py](tools/self_host.py) | 用 CX 和 CXC 重建两代开发工具链 |
| [tools/package_sdk.py](tools/package_sdk.py) · [tools/package_arm64.py](tools/package_arm64.py) | 从已有 Arch 工具链和校验过的 Debian 目标包组装离线环境 |

### 复现断网自举

把源码包和 SDK 解压到同一 Linux 目录。外层测试脚本需要 Python 3.11+ 和 `bwrap`。进入包含 `cx/`、`cx-sdk/`、校验文件和可选 `linux-arm64/` 的目录，选择命令。初始启动器是从已解压 SDK 运行的，运行测试前应先检查压缩包及其来源。

```bash
sdk_id=$(cut -d ' ' -f1 cx-linux-x64-sdk.toolchain.sha256)
python3 cx/tests/sdk.py cx-sdk --sha256 "$sdk_id" --self-host -j 4 --report native.json
arm_id=$(cut -d ' ' -f1 cx-linux-arm64-target.toolchain.sha256)
python3 cx/tests/sdk.py cx-sdk --sha256 "$sdk_id" --target linux-arm64 \
  --target-sha256 "$arm_id" --report cross.json
```

两组测试都会创建一次性工作区，清空环境、隐藏系统工具、断开网络，并从锁恢复一个依赖 fmt 的工程。文件名要使用新路径。第一组另行编译三个宿主程序，输出摘要在 `native.json` 的 `selfHost` 中，可与 `tools/self_host.py` 输出的 `stage2` 比较。第二组用 QEMU 运行 ARM64 测试。这里只传递选中的工程和工具链文件。

本版仍是开发版。它使用本地文件目录交换缓存和发布源码，没有托管公共注册服务。构建与样本证据不能替代完整环境中的产品验证。第三方组件及许可证见 [third_party/licenses](third_party/licenses/) 和 SDK 的 `toolchain.json`。
