# 一条命令安装 CX：安装与升级设计

状态：**安装器、完整内建 Cpp2 宿主包与真实公开 HTTPS 安装均已验收，首发 `0.1.0-preview.20261222`。** Linux 12 调用/36 断言、原生 Windows 21 调用/46 断言通过，另有离线双 SDK 生命周期及回退验收。实际接口、平台要求及 JSON `/2` 记录以[安装器参考](../install/README.md)、[安装手册](../manual/zh/setup.mdx)和[交付记录](delivery-2026-12-22.md)为准。本文保留最初设计依据及拟议边界；最初核对基线为 CX `6155da289c5513cda117021640b27c96513bc9e2`。

目标是让用户通过一条命令取得完整、可移动的宿主开发目录，随后即可离线创建、编译、链接、测试和运行普通 C++ 项目。主载荷须同时包含 CX、CXC、宿主头文件与标准库、ABI、CRT、异常/栈展开运行库、链接器及必要的宿主工具。首次构建不得临时寻找或安装系统 GCC、Clang、Visual Studio、CMake、Ninja、Python。目录包可以有多个文件；安装器和启动选择器也不承担“工具链单文件化”的承诺。

## 参考范围

Bun 官方提供 shell / PowerShell 安装入口、用户目录与 PATH 设置、内置升级、canary/stable 切换、指定版本和卸载流程。CX 借鉴这些交互，并让底层操作仍受自身的 SDK 摘要与文件清单约束。[Bun 安装文档](https://bun.com/docs/installation)

Bun 的升级指南还区分自身安装与包管理器托管的安装；CX 同样应记录安装所有者，避免自升级覆盖由另一包管理器管理的目录。[Bun 升级指南](https://bun.com/guides/util/upgrade)

不沿用 Bun 的单可执行文件结构，也不据其系统、CPU 或 libc 要求推断 CX 的兼容下限。

## 已有能力与新增范围

| 功能 | 当前真实接口 / 实现 | 本方案处理 |
| --- | --- | --- |
| 本地完整宿主 SDK 安装 | `cx toolchain install DIR --sha256 SDK_SHA --json` | 复用；`SDK_SHA` 是 `toolchain.json` 的摘要 |
| SDK 枚举与完整核对 | `cx toolchain list --json`、`cx toolchain verify DIR_OR_ID --sha256 SDK_SHA --json` | 复用 |
| 按不可变摘要选版本 | `cx +SDK_SHA COMMAND ...` | 复用；升级默认版本不得改写项目锁定的 SDK |
| 本地目标包 | `cx target add PRESET --from DIR --sha256 TARGET_SHA --json`、`cx target verify PRESET --json` | 复用；保持现有 `add` 命名 |
| 项目 SDK 固定与离线搬运 | `cx pin cxc --sdk`、`cx fetch --with-sdk`、`cx fetch --from DIR --install-sdk --sha256 BUNDLE_SHA --json` | 复用；明确这里的 bundle 摘要与 SDK 清单摘要不同 |
| 预览语言配置 | `cx +preview ...`、项目 `toolchain.channel` | 保留现有语义；它们不是下载或切换发行渠道的命令 |
| 在线安装、发行渠道、默认版本激活、升级回退、卸载 | 已实现并通过本地归档与双 SDK 生命周期 | 首次公开 preview 的真实 HTTPS 路径另行验收；尚无 stable 资产 |

真实 `--help --json` 显示 `toolchain` 的 action 是 `list/install/verify`，`target` 的 action 是 `list/add/verify`。当前不存在 `cx sdk update`、`cx sdk rollback` 或 `cx target install`，草案不把这些名称写成既有功能，也不另造重复的 `sdk` 命令族。

实现入口：[命令分派](../src/main.cpp)、[SDK 核心](../src/sdk.cpp)、[分发约定](distribution.zh.md)、[安装手册](../manual/setup.mdx)、[应用开发包](../tools/application_sdk.py)。现有 `install()` 已实现加锁、验证临时 SDK 目录、再次核对并 rename 入库，可作为核心。

## 用户入口与安装载荷

安装入口使用以下现有 GitHub Pages 项目地址。载荷与校验元数据沿用 CX 仓库的 GitHub Release 资产。首个版本必须显式选择 preview；未通过公开路径验收前，交付报告仍标为待发布。

```sh
# Linux 交互安装；Bash 的 pipefail 保留下载失败状态。
bash -o pipefail -c 'curl -fsSL https://trotsky1997.github.io/CX/install.sh | sh -s -- --channel preview'
```

```powershell
# 在当前 PowerShell 运行，下载失败应中止。
& ([scriptblock]::Create((Invoke-RestMethod 'https://trotsky1997.github.io/CX/install.ps1' -ErrorAction Stop))) -Channel preview
```

Linux 脚本本体保持 POSIX sh 兼容；上面的 Bash 只负责一行管道的失败传播。无 Bash 的系统提供“下载为文件，再用 sh 执行”的等价入口。CI 使用下载后执行的固定脚本文件和显式参数，不依赖交互管道或终端文案。

拟议参数包括固定 `--version VERSION` / `-Version VERSION`、`--channel stable|preview`、`--prefix ABSOLUTE_DIR`、`--no-modify-path` / `-NoModifyPath`、`--json` / `-Json`、`--offline --from LOCAL_BUNDLE`。渠道默认 stable；精确版本和渠道选择须一致，冲突时报错。

默认下载“应用开发包”，完整保留其宿主工具链目录。发布索引可将其角色标为 application；不要在现有 `cx-sdk/1` 清单中随意添加尚不被 `inspect()` 接受的 `profile` 值。维护者全量包、源码、开发构建目录、训练权重不进入默认载荷。

## 最小 bootstrap 环境与格式

| 平台 | 初次下载所需系统能力 | 拟议 bootstrap / 主载荷格式 |
| --- | --- | --- |
| Linux | POSIX sh、curl 或 wget、支持 gzip 和输出到 stdout 的 tar、SHA-256 工具（sha256sum，或已确认兼容的 shasum）、mktemp/mkdir/chmod/mv 等基础工具；示例管道另需 Bash | gzip tar；不要求 zstd、xz、unzip、Python、jq 或开发工具 |
| Windows | 随系统提供的 PowerShell 与 .NET HTTPS、ZIP 和 SHA-256 能力 | ZIP；使用 .NET 解压与 `Get-FileHash`，不要求外部 tar、7-Zip、unzip 或 Visual Studio |

启动前逐项检查这些能力与目标目录写权限，缺少时说明缺少哪项并给手动包方式，不调用系统包管理器补装工具。PowerShell 5.1/.NET 兼容性作为安装器验收目标；不能将当前尚未运行的旧系统验证写成支持事实。不永久修改 ExecutionPolicy。

shell 不用 grep/sed 猜解析复杂 JSON。建议使用受限的、由发布流程从同一 release manifest 生成的 bootstrap 记录：固定 schema、唯一字段、受限平台枚举、SHA-256 十六进制值、无空白的 HTTPS URL、明确的大小上限。用 `read` 与严格字段校验处理，不 `eval` 记录内容；未知、重复、缺失或超限字段都拒绝。

为避免 shell 重写完整的安全解包和 SDK 校验逻辑，bootstrap capsule 只含一个预编译的 CX 原生 bootstrap/helper。Linux 先核对 capsule 摘要，用 tar 将固定成员输出到临时文件而不按归档路径落盘，再核对 helper 文件摘要才执行；Windows 枚举唯一固定 ZIP 成员并限制大小，用系统 SHA 核对后执行。helper 复用 CX 的 JSON、归档、摘要与 SDK 校验模块，读取并核对同一 release manifest，再安全解开完整宿主载荷。helper 与选择器属于已编译的安装器载荷，不在用户机器编译。

这是一项待实现的辅助程序，不把现有动态链接 CX 开发二进制直接假定为可在任意空白系统启动。胶囊本身和主载荷都提供明确大小、摘要和对应平台；默认主载荷仍一次安装完整宿主开发环境。

远端脚本首次执行的信任来自用户选择的 HTTPS 发布来源；从同一来源取得 SHA 并不会凭空形成独立的发布者认证。后续分别核对 release 元数据、下载字节、`toolchain.json`、逐文件清单与来源版本。发布者签名/证据若接入，使用既有成熟库或系统验证功能与明确的可信公钥，不自行实现密码算法，也不把校验和描述成签名。

## 用户目录、PATH 与布局

默认按当前用户安装，不需 sudo、管理员、Visual Studio 开发者终端或全局注册表写权限。拟议默认根目录 Linux 为 `$XDG_DATA_HOME/cx`（仅接受绝对值），否则 `$HOME/.local/share/cx`；Windows 为 `%LOCALAPPDATA%\CX`。允许显式 `CX_INSTALL` / prefix 覆盖，但这是新安装器配置，不是声称当前 CX 已读取此变量。

```text
CX_INSTALL/
  bin/                    稳定的 cx / cxc 选择入口
  toolchains/SDK_SHA/      不可变的完整宿主目录，保留原相对路径
  targets/                独立可选目标包
  state/                  当前/上一版本、安装所有者、渠道与操作收据
  .stage/                 同文件系统中的未完成事务
```

选择器启动真实 SDK 内的 `bin/cx` 或 `bin/cxc`，不能把依赖相对目录的 SDK 入口复制到任意目录后期待它仍可工作。Linux 可使用经核对的选择链接；Windows 使用小型原生选择器和可原子替换的活动记录，避免更新正在运行的 exe。共享配置设置明确的 `CX_SDK_STORE` / `CX_TARGET_STORE`，并兼容现有默认用户目标目录；已有项目目录中的 SDK、已有用户缓存及手工安装的目标不得被静默搬走。

仅将稳定 `bin` 加到用户 PATH。Linux 对已识别的 Bash、Zsh、Fish、POSIX 登录配置写入一次带标记的配置块；未知 shell 输出可复制的设置命令。处理空格、中文、引号和已有条目，禁止用不加转义的拼接执行路径。Windows 更新 User PATH、去重并保留原内容，不用会截断内容的 `setx PATH` 重写，不改 Machine PATH。当前 PowerShell 可同步会话 PATH；子进程安装无法改变父终端时提示重新打开终端。

`--no-modify-path` 使 CI 与便携安装不改任何 shell 配置。卸载只删除仍与收据相符的自有 PATH 块/条目，保留用户后续编辑。

## 宿主识别与平台下限

初期只将已实际交付并验收的 Linux x64、Windows x64 作为一条命令的可选宿主。`linux-arm64` 跨目标包不等于存在 ARM64 原生宿主发行包；Windows on ARM、musl 或其他宿主没有对应包时明确 unsupported，不能猜测一个近似包。后续平台按独立发布资产和验收加入。

检测 OS、内核/OS build、实际 OS 架构、进程位数、CPU 能力和 ABI。Windows 从 32 位 PowerShell 启动时不能把进程位数误当宿主位数；WSL 识别为 Linux。CPU 基线、内核要求、Windows build、libc/加载器条件由该资产的发布元数据声明，并由最小支持环境测试佐证，不能套用 Bun 的数值或将构建宏当作完整兼容证明。

当前证据只足以说明：Windows 清单构建使用 `_WIN32_WINNT/WINVER=0x0A00`，具体最低 build 仍需验证；Linux 默认启动路径需要 `/proc`、可执行文件系统以及可用的用户/挂载命名空间。明确选择的 `host-glibc` 需兼容宿主加载器和 glibc，现文档中的 glibc 2.43 是已测环境，不是已证明最低版本。

安装器在改活动版本前做实际运行探针，区分 unsupported-platform、unsupported-cpu、noexec、namespace-unavailable、host-glibc-incompatible 等原因。命名空间受限时可展示已存在的显式 `CX_LINUX_MODE=host-glibc` 选择；不得自动切到权限边界不同的模式。缺少平台下限证据的资产只标开发/待验，不发布为泛化稳定支持。

## 原子安装、升级与回退

生命周期核心复用现有 `toolchain install` 的清单核对与临时目录 rename。联网下载、活动指针、全局收据和选择器是新增功能，不用 shell 另写一套与 CX 不一致的 SDK 安装器。

1. 检测宿主与已有安装所有者，选择精确 release/SDK 摘要；先输出可审阅的计划。
2. 在安装根内保留加锁的 staging 目录，下载为 `.part` 并核对大小和 archive SHA；中断不改变当前版本。
3. helper 按受限归档规则解包，拒绝越界路径、设备、外部链接、Windows reparse/case 冲突和重复条目；核对 `toolchain.json` 与全部文件、权限和必要组件。
4. 将完整目录安装到 `toolchains/SDK_SHA`。已存在同摘要时完整核对，不覆盖或混合文件。
5. 使用该版本在独立临时目录执行 offline smoke：`cx doctor --json`、新建项目、普通 C++/模块与 `import std` 的编译链接和运行。环境不提供系统开发工具，主载荷包含所有宿主工具。
6. 成功后原子替换活动记录/链接，保留 previous 摘要及操作收据；失败继续使用原版本。验证并发安装、磁盘满、断网、取消和 Windows 正在运行的进程。

拟议用户入口：

```text
cx upgrade --channel stable --json
cx upgrade --channel preview --json
cx upgrade --to VERSION --json
cx upgrade --rollback --json
cx upgrade --rollback --to-sdk SDK_SHA --json
cx upgrade --dry-run --json
cx uninstall --json
```

以上均是新命令设计，当前不可作为使用说明执行。`cx upgrade` 负责取得并激活一整套匹配版本，不只替换 CLI；rollback 复核并选择已有不可变 SDK，不改项目 `cx.lock`。精确项目选择继续使用现有 `cx +SDK_SHA ...`。首次安装默认 stable，后续升级保持用户明确选择的发行渠道；`+preview` 只表示现有语言/配置选择，不触发网络、不等于发行 preview。

安装所有者若是 Homebrew/Scoop/其他包管理器，应返回相应 managed 状态和原管理器的升级入口；不覆盖其前缀，也不暗中执行另一包管理器。卸载先撤下自身入口，再仅删除收据证明属于此安装的文件。默认保留项目、锁文件、用户缓存及独立目标；清理缓存/目标需显式 purge 选项。Windows 文件仍被占用时记录待清理项目，不杀用户构建进程，不把未完成删除报告成完成。

## CXC 内建 Cpp2 前端

cppfront 由 CXC 源码树内维护，是基础 CXC 工具链的必需前端组件，随基础 CX 发行包统一交付。它与 CXC 使用同一构建、来源记录、库存校验、安装、升级和回退流程；用户安装 CX 后即可使用 Cpp2，不另建用户项目、不下载扩展、不追加安装命令，也不配置外部 cppfront 路径。内部先生成标准 C++，随后由 CXC 执行 Strict 检查和编译。

这个新增交付约定尚待实现和验收，跟踪于 roadmap 12.5–12.8。旧的独立扩展和旧 SDK 安装结果仅保留为历史证据，不能证明新基础包已完整。发布和激活前同时核验前端程序、支持头文件、语言号及其摘要；缺失或损坏时拒绝激活完整基础包。离线 smoke 必须同时覆盖普通 C++ 与 `cx new --cpp2` 后的构建运行，并清除外置前端配置。

## JSON、离线与可选组件

所有新增安装/升级/回退/卸载提供机器模式：stdout 一个版本化 JSON 结果，进度写 stderr，明确 `ok/status/exitCode`，沿用 `cx-error/1` 失败表达。拟议 `cx-install/1` / `cx-upgrade/1` / `cx-uninstall/1` 应有独立且可内嵌的 schema，写出 action、host、版本、渠道、SDK/归档摘要、安装所有者、previous/current、PATH 是否更改及未完成清理项；不要求 agent 解析彩色文本。

拟议离线入口：安装脚本 `--offline --from DIR` 或 `cx upgrade --offline --from DIR --json`。联网机的拟议 `--download-only --out DIR` 收集脚本/helper、元数据、完整宿主归档与校验资料；离线端不得查询 latest、解析远端渠道或补下载缺件。离线 SDK 本地注册仍复用现有 `toolchain install DIR --sha256 SDK_SHA --json`，目标仍用 `target add ... --from DIR --sha256 TARGET_SHA --json`。archive SHA、SDK manifest SHA、现有 `fetch` 离线 bundle SHA 分字段保存，不能都叫一个含糊的 SHA。

Wasm/WASI、跨目标、GPU Toolkit/cuDNN、调试器、完整 Clang 语义/格式化工具和维护者源码包独立列为可选组件。默认宿主编译能力不依赖它们；需要时由显式组件选择下载并核对兼容 SDK/目标摘要。GPU 系统驱动和许可分发约束单独列出。可选目标复用现有 `target add/verify` 和目标 store，在线取得目标资产的便利层才是新增；默认升级不擅自修改项目固定目标或自动安装全部组件。

## 实施任务与验收

按 [ROADMAP](../ROADMAP.md) 的 **07.6** 实现安装、升级与卸载，按 **05.4** 发布和验收入口；两项保持未勾选。cppfront 随 CXC 内建的源码、构建、分发和使用验收对应 **12.5–12.8**。roadmap 编号用于跟踪，各路线并行推进，未完成的第 01 项不阻塞其他路线。

07.6 验收门槛：两宿主普通用户空白环境的一行安装；无 GCC/Clang/VS/CMake/Ninja/Python、无外置 cppfront 配置的离线首建；普通源、标准模块及内建 Cpp2 前端；重复安装幂等；固定版本与渠道切换；坏摘要、缺组件、不支持平台、空间不足、下载中断、并发与运行中升级；回退后原项目锁定重放；含空格/中文路径；PATH 幂等与 no-modify-path；离线缺件明确失败；JSON 全路径 schema 与退出状态；卸载保留非自有文件。每项记录原始包/清单/CLI 摘要和实际宿主版本。

05.4 验收门槛：两个明确约定的 Pages 地址已实际部署，脚本和元数据随 release 绑定；页面示例可在干净两宿主运行；版本/渠道链接与校验记录一致；文档明确 bootstrap 系统工具与可选组件；被撤回或暂不可用资产不能继续宣称“复制即用”。
