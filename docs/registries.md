# 注册表、Git 依赖和源码适配

CX 用同一套依赖图处理本地源码、Git 仓库和公共注册表。决定入口的关键是维护者已经提供了什么。

## 自动化使用的统一包记录

所有内置上游和已登记的 Git 注册表都返回 `cx-package/1`。可用独立的
[`schema/package.schema.json`](../schema/package.schema.json) 校验一个包对象，无需联网解析其他
Schema。它和 [`automation.schema.json`](../schema/automation.schema.json) 中的包定义来自同一份
定义；后者仍是可离线使用的完整命令响应 Schema。维护者运行 `python tools/package_schema.py`
检查一致性，修改包定义后用 `--write` 更新独立文件。

| 调用 | 包对象位置 | 内容范围 |
| --- | --- | --- |
| `cx pkg info REGISTRY:NAME --json`、`cx pkg info … --json` | `package` | 选定版本的来源、配方、修订、依赖及不可消费原因 |
| `cx pkg search NAME --registry REGISTRY --json` | `packages[].package` | 搜索摘要；可能没有版本或可用源码。多源查询还需读取 `errors` |
| `cx add REGISTRY:NAME --json` | `upstream` 各值 | 实际选择的来源、适配设置、请求和材料信息 |
| `cx pkg tree --locked --json` | `packages` 各节点的 `registry.upstream`，若存在 | 锁定的上游记录；配合节点、依赖边和 `matchesLock` 判断本次构建 |

`registry` 是项目使用的名字，`provider` 是记录的格式。例如自定义 Git tap `tap:libabc`
保留 `registry = "tap"` 和 `provider = "homebrew"`。`homebrew:`、`linuxbrew:`、`brew:`
统一为 `homebrew`；`conda:` 统一为 `conda-forge`，`chocolatey:` 统一为 `choco`。
`name`、`version`、`locator` 表达所选包，`locator` 由注册表名、包名和可用的版本组成。
独立 Git 库使用 `git:包名` 身份，`provider = "cx"`；索引 Git 提交和库源码 Git 提交分别在
`provenance.commit`、`sourceProvenance.commit` 中保留。存在后者时，二者不能互换。

统一记录保留各上游的真实语义。`revision` 的 JSON 类型依上游而定：Homebrew 可以是整数，
Conda 是包含构建字符串、构建号和子目录的对象。`dependencies` 中的 `role` 区分目标、宿主、
构建、开发/测试、运行时、可选、约束和平台要求；`active`、`condition`、`matchSpec` 等字段
保留原来的条件。记录里出现一条依赖，并不表示它已进入可构建的目标依赖图；应核对 `tree.edges`。

`source = null` 表示当前记录没有提供可用源码或载荷。非空对象也需继续区分普通源码配方与
`payload` 指明的头文件或便携文件：一个可查询的 MSI 包、一个源码归档和一个 Windows EXE
不具有相同的构建或 ABI 含义。`recipeWarning`、`metadataWarning` 和上游专属对象保留限制。
调用方应接受新增字段，并核对 `format`；通过 Schema 只确认记录结构，实际安装仍由 CX 校验
归档、路径、摘要和适配规则。

```sh
python tools/package_schema.py
python tests/registry_contract.py --cx build/bin/cx --tmp build/tests --out registry-contract.json
```

合同测试用断网代理和本地快照实际执行十种内置上游的 `info`、`search`，检查别名、仅元数据的
记录和源码/载荷差异，并对独立 Git 库、Git 注册表执行添加和锁定恢复。测试报告保留实际包记录，
不需要从终端文案重新推断包身份。

| 已有内容 | 从消费工程执行 | 版本从哪里来 |
|---|---|---|
| 一个独立的 CX 库仓库 | `cx add ../libabc --ref v1.2.0` | 指定提交中的 `cx.toml` |
| 团队注册表仓库 | `cx registry manage add team ../registry --ref main`，再执行 `cx add team:libabc@1.2.0` | 仓库中 `index.json` 的发布记录 |
| 已有上游配方仓库 | `cx registry manage add vendor ../xmake-repo`，再执行 `cx add vendor:magic_enum@v0.9.7` | 识别出的上游索引 |
| 公共注册表里的库 | `cx add bcr:magic_enum@0.9.7 --as enums` | 上游的版本、撤回和完整性记录 |
| 已审核的模块绑定 | `cx add vcpkg:fmt` | 本地 `cx-index`，保留上游坐标 |

## 从一个库开始

这个示例只在当前目录创建本地库和消费工程。提交前需要本机已配置 Git 作者身份。

```sh
cx new libabc --lib
cd libabc
git init -b main
git add cx.toml src
git commit -m 'Export libabc'
git tag v0.1.0
cd ..
cx new consumer
cd consumer
cx add ../libabc --ref v0.1.0 --dry-run --json
cx add ../libabc --ref v0.1.0
cx pkg tree --locked --offline --json
cx build --locked --offline
```

也可以执行 `cx add libabc --git https://example.org/acme/libabc.git --ref main --as math`。命令会先核对清单中的包名。`--path packages/libabc` 从多包仓库选择子目录。直接给 URL 时，CX 读取声明的名字，不依赖远端仓库的文件名。支持 HTTPS、绝对或相对本地路径和 `file:///`。HTTP、SSH 和带凭据的 URL 不在当前传输范围内。

```toml
[package]
name = "consumer"

[dependencies]
math = { git = "../libabc", ref = "main", package = "libabc" }
enums = "bcr:magic_enum@0.9.7"
json = "vcpkg:nlohmann-json@3.12.0#2"
```

`math` 是依赖名，模块中的 `export module` 决定 C++ 的 `import` 名。`ref` 可省略，默认读 HEAD。也支持标签、分支和完整提交号。可以用 `version = "1.2.0"` 对 Git 库声明的包版本再做一次约束。独立库需要 `cx.toml`、`src/` 和可编译的库源码。自动接入的 CX 库不能包含应用入口、原生自定义构建目标或构建期程序。库依赖可以再引用其他已登记的源。面对未知仓库，应先查看配置和准备采用的代码。

- `cx project plan --json` 在未取回源码时列出缺项，不会获取 Git 或归档。
- `cx pkg fetch` 获取源码。`cx update math --dry-run --json` 查看跟随分支的结果，`cx update math` 才会移动选择。
- `cx pkg fetch --locked` 可在空缓存中按旧提交恢复。上游需仍保留该提交。`--offline` 禁止联网，允许本地 Git 和已缓存的快照。
- `cx pkg fetch --check --all-locked --json` 一次检查所有目标、工作区成员、开发依赖和功能选择。`cx pkg fetch --all-locked --out ../kit` 导出整份锁对应的源码，目标端用 `cx pkg fetch --all-locked --from ../kit --sha256 DIGEST` 核对并恢复。缺少目标 SDK 时也可执行。详见[完整流程](../manual/zh/registries.mdx)。
- `cx pkg fetch --locked --offline --out ../bundle` 导出选定的源码。新检出用 `cx pkg fetch --from ../bundle`，再运行 `cx build --locked --offline`。依赖包不包含消费方源码和清单，需一起保留 `cx.lock`。
- `cx remove math` 只移除项目声明。已发布记录和 Git 历史保持不变。

## 从离线目录选择 CX 原生包

```sh
cx add libabc@^1.4.0 --index-dir ./mirror --offline --json
cx run --locked --offline
```

`./mirror` 可以直接包含 `index.json` 和 `sources/`，也可以在 `./mirror/cx-index/` 下保存这两项。未写前缀的原生包和同一索引里的传递依赖都使用指定快照。显式指定的目录优先于 `CX_INDEX`、`CX_SOURCE_ROOT` 和安装目录。若指定的快照没有请求的版本，CX 会报告缺失，不会自动改用已安装的同名包。已经按摘要校验过的工程缓存仍可复用。

`cx add` 成功后，清单保留版本约束，锁文件记录选中的具体版本和源码摘要。第二条命令只用锁和本地缓存，不需要保留快照的原始路径。将项目交给其他机器时要同时提供可恢复的依赖，单独复制 `cx.lock` 不会复制源码。

## 把一个 Git 仓库作为独立注册表

```sh
cx registry manage init ./registry --name team
cx registry manage link ../libabc --ref v0.1.0 --owner acme --index-dir ./registry --dry-run --json
cx registry manage link ../libabc --ref v0.1.0 --owner acme --index-dir ./registry
cx registry manage check ./registry --json
cd registry
git add cx-registry.toml index.json .gitignore .gitattributes README.md
git commit -m 'Index libabc'
cd ..
cx registry manage add team ./registry --ref main
cx pkg info team:libabc --json
cx add team:libabc@0.1.0
```

从 `consumer` 目录执行上例。若之前已经声明 `libabc`，先执行 `cx remove libabc`。`init` 创建索引和描述文件。在既有 Git 工程中可只建子目录。`link` 记录库的地址、提交、路径、模块、版本和源码摘要，注册表无需再复制源码。它要求该库已声明公开模块，库的版本依赖需要先在同一索引里登记。用本地目录执行 `link` 时记录本机绝对路径，供本地验证。共享给团队前请改用各台机器均可访问的 HTTPS 仓库。远端索引引用本地 Git 会被拒绝。

也可在库工程里用 `cx pkg publish --index-dir DIR --owner acme --project libabc` 将不可变的源码快照发布到注册表的 `sources/`。发布前先运行同一命令加 `--dry-run --json`。提交注册表时，要包括这些快照。来自上游归档的快照会剔除 `.gitignore`、`.gitattributes` 和 `.gitmodules`，原始归档摘要和剔除文件清单仍在锁里。检查 Git 暂存区时确认 `sources/` 文件齐全。若仓库使用了自定义的忽略规则，在独立检出中再运行一次 `cx registry manage check`。`cx registry manage check DIR` 对索引里的每条发布记录复核源码及导出接口。`cx registry index yank libabc@0.1.0 --index-dir DIR --owner acme --reason 'wrong ABI'` 撤回版本。撤回后新解析跳过该版本，已有锁可以继续恢复旧提交。`owner` 是索引一致性检查，实际写权限由 Git 托管方控制。

消费工程可运行 `cx registry manage audit --json`，把 `cx.lock` 中每个目标和选择与当前目录对照。`cx registry manage audit math --offline --json` 只查看与 `math` 相关的本地记录。退出码 `0` 表示检查通过，`1` 表示有撤回、来源变化或缺失，`2` 表示缺少可查询的元数据。独立 Git 库没有撤回目录，结果只声明缓存是否符合已锁摘要。检查不移动锁。

配置信息也可直接写入工作区根或独立工程的清单。

```toml
[registries.team]
git = "https://example.org/acme/registry.git"
ref = "main"
path = "cpp/registry"
format = "cx-index"

[registries.xrepo]
git = "https://github.com/xmake-io/xmake-repo.git"
ref = "master"
```

`format` 默认 `auto`，也接受 `cx`、`cx-index`、`vcpkg`、`bcr`、`xmake`、`conan`。`cx` 表示单库。`registry list` 列出来源，`registry sync team` 更新索引快照，`registry remove team` 移除别名。`sync` 不会改动项目的版本锁。消除不再使用的名字前先移除相应依赖。Git 源的注册表提交和经 `link` 引用的源码提交分别固定，具体见 `upstream.provenance.commit` 和 `upstream.sourceProvenance.commit`。

## 复用上游注册表

```sh
cx pkg info vcpkg:magic-enum@0.9.7#1 --json
cx pkg info bcr:magic_enum@0.9.7 --json
cx pkg info xmake:magic_enum@v0.9.7 --json
cx pkg info conan:magic_enum@0.10.0 --json
cx registry manage add ports https://github.com/microsoft/vcpkg.git --ref master
cx registry manage add central https://github.com/bazelbuild/bazel-central-registry.git --ref main
cx registry manage add xrepo https://github.com/xmake-io/xmake-repo.git --ref master
cx pkg info xrepo:magic_enum@0.9.7 --offline --json
```

选择一种来源安装。避免给同一程序加入同一个库的多份实现。

```sh
cx add bcr:magic_enum@0.9.7 --as enums --json
cx pkg why enums --locked --offline --json
```

```cpp
#include <magic_enum/magic_enum.hpp>
#include <cstdio>

enum class Color { crimson, pink, cobalt };
int main() {
    auto name = magic_enum::enum_name(Color::cobalt);
    std::printf("%.*s\n", int(name.size()), name.data());
}
```

在 `src/main.cpp` 保存上述程序后运行 `cx run --locked --offline`，输出应为 `cobalt`。

| 上游 | CX 读取的约定 | 保留的关键信息 |
|---|---|---|
| [vcpkg](https://learn.microsoft.com/en-us/vcpkg/users/registries) | `versions/baseline.json`、版本文件、`ports/*/vcpkg.json`、`portfile.cmake` | 原始版本字段、端口修订、树 ID、平台表达式、功能和宿主依赖。公共历史版本通过 GitHub 对象接口读取，快照还可提供 `git-trees/<tree-id>/` |
| [Bazel Central Registry](https://bazel.build/external/registry) | `modules/<名称>/metadata.json`、版本目录中的 `source.json` 和 `MODULE.bazel` | 撤回、镜像、SRI、路径前缀、覆盖文件、补丁次序和模块依赖 |
| [Xmake](https://github.com/xmake-io/xmake-repo) | 公共目录和 `packages/<首字母>/<名称>/xmake.lua` | 原始标签、字面量 URL、校验值、版本专用补丁和依赖。裸配方仓库无需生成 JSON |
| [ConanCenter](https://center2.conan.io/) | Conan v2 搜索、配方修订与导出文件，或 [ConanCenter Index](https://github.com/conan-io/conan-center-index) 的 `recipes/` 目录 | 版本目录、用户、频道、配方修订号、源码摘要、补丁与依赖角色 |
| CX | `index.json`、可选的 `cx-registry.toml`，或单库 `cx.toml` | 版本、所有者、导出模块、依赖、来源、提交和最终源码摘要 |

### 在不同上游选择外部 fmt

在新项目运行 `cx add vcpkg:spdlog@1.17.0#1 --direct --as log`，该端口的默认功能会引入外部 fmt。[Xmake 配方](https://github.com/xmake-io/xmake-repo/blob/master/packages/s/spdlog/xmake.lua) 默认使用内置 fmt，外部依赖由 `on_load` 钩子按选项加入。CX 不运行这个钩子。如需使用外部库，可在另一个项目的清单中明确声明依赖后，执行 `cx add xmake:spdlog@v1.17.0 --direct --as log`。

```toml
[adapters.log.dependencies]
fmt = "xmake:fmt@12.1.0"
```

两个示例都能用 `cx pkg tree --locked --offline --json` 核对 spdlog 指向同源 fmt 的依赖边。客户端包含 `<spdlog/spdlog.h>`，可直接调用 `spdlog::info("CX {}", 42)`。

### Homebrew 与 Linuxbrew

`cx registry manage sync homebrew --json` 缓存整个 [Formula API](https://formulae.brew.sh/docs/api/) 目录。`cx add linuxbrew:spdlog --direct --as log --json` 自动加入所需的 fmt。`homebrew:`、`linuxbrew:`、`brew:` 统一为 `homebrew` 标识。默认按目标平台选用源码、依赖和补丁。也可以直接登记 Git tap，或显式选择仅导入可重定位 bottle 的头文件。见[中英文手册](../manual/zh/homebrew.mdx)。

Git tap 的字面量声明支持 `depends_on("fmt")`、`url("https://…")` 等括号调用。
声明区出现无法解释的 Ruby 条件或循环时，CX 要求提供 Formula JSON 快照；`if(false)`、
`unless(...)`、`case(...)` 等紧贴括号的写法遵守同一规则，条件内的依赖不会被当成无条件依赖。
`true && depends_on(...)` 等受逻辑表达式控制的已知声明同样会被拒绝。源码、bottle 和补丁中的
URL、校验值必须是完整字面量，不能只取字符串拼接表达式的第一段。尾注释可以保留，引号内的
`#` 仍属于字符串。`install`、`test` 等不执行的方法体仍作为不透明内容处理，也识别
`test do |value|` 这样的块参数。

Git tap 是受限的静态前端。声明区只接受已识别的字面量 DSL；未知调用、宏和 Ruby 元编程
（包括字符串中的 `eval`）会明确返回 `recipe` 错误，并提示提供 Formula JSON 快照。
它不会把未知语句当作无效果的元数据跳过，也不会执行 Ruby 来猜测被隐藏的依赖。
`uses_from_macos` 的 `since:` 和禁用/弃用声明的关键字参数只接受完整的字符串或符号；
`if` 等尾随修饰符和计算值会被拒绝。opaque 块的整个头部必须匹配受支持的 `do` 形式，
`head` 也可以使用字面量 URL 与分支参数。bottle 的 `cellar` 接受完整字符串、`:any` 或
`:any_skip_relocation`。这些规则要求声明缩进在同一个 Formula 类内；未缩进的声明和类外修改
需要转成 Formula JSON，不能默默丢失。

### conda-forge

`cx registry manage sync conda-forge --json` 同步目标平台和 `noarch` 的元数据。通过 `cx add conda-forge:nlohmann_json@3.12.0 --direct --json` 导入经 SHA-256 核验的头文件。CX 读取 `.conda` 和 `.tar.bz2` 归档，也可从 Git 渠道获取索引和归档。构建号和构建字符串可单独指定。详情见 [conda-forge 手册](../manual/zh/conda-forge.mdx)。

### Conan 的两种入口

内置名 `conan` 连接 [Conan 2 的公共远端](https://blog.conan.io/2024/09/30/Conan-Center-will-stop-receiving-updates-for-Conan-1.html)。这里沿用前面的 `Color` 示例。

```sh
cx pkg search magic_enum --registry conan --json
cx pkg info conan:magic_enum/0.10.0 --json
cx add conan:magic_enum@0.10.0 --as enums --json
cx run --locked --offline
cx registry manage audit enums --json
```

也可让 CX 直接读 [Git 配方索引](https://docs.conan.io/2.34/tutorial/conan_repositories/setup_local_recipes_index.html)。CX 从 `recipes/<name>/config.yml` 查出目标版本的 `folder`，再读同目录的 `conanfile.py` 和 `conandata.yml`。下面固定一份 Git 快照。把 `--ref` 换成 `master` 可以跟踪分支。实际提交会写进锁文件。

```sh
cx registry manage add cci https://github.com/conan-io/conan-center-index.git --ref 1eef390d2560b2bca4016b430415d213e0a6567c
cx pkg info cci:magic_enum@0.10.0 --offline --json
```

运行 `cx registry manage sync cci --offline --json`，可在 `indexes.cci.mode` 查看 Git 快照读取方式。`archive` 表示直接从归档读取，`documents` 是内存中保留的文件数量，包含配方、元数据和内含归档。`directory` 表示从解包后的目录读取。两者均保留同样的来源证明，读取方式不进入锁文件。目录方式仍适用于带源码的原生 CX 项目和共享 CX 索引。

用上述提交的 34,600,960 字节 Git 快照测量 `cx pkg info team:magic_enum@0.10.0 --offline --json`（别名为 `team`），先用旧程序校准两次，再按 ABBA 和 BAAB 交错运行新旧程序，各取四次中位数。每次都启动独立进程并比对标准输出的全部字节。Linux 的中位耗时从 4,853 毫秒降至 148 毫秒，Windows 从 54,696 毫秒降至 293 毫秒。这个样本只覆盖本机已缓存的 ConanCenter Index 查询。首次下载、源码编译和其他注册表的速度取决于实际项目和环境。

公开可读的自建 Conan v2 服务可以直接登记。URL 指向仓库根，CX 在其后构建 `/v2/conans/…` 请求。默认名称空间为 `_/_`。团队维护的配方可显式限定范围。

```sh
cx registry manage add acme https://example.org/api/conan/team --format conan-v2 --scope studio/stable
cx registry manage sync acme --json
cx pkg search libabc --registry acme --json
cx pkg info acme:libabc@1.10 --json
```

对应的 TOML 如下。

```toml
[registries.acme]
format = "conan-v2"
url = "https://example.org/api/conan/team"
user = "studio"
channel = "stable"
```

**固定修订号**。版本、Conan 配方修订号和 Git 提交分别记录。可将 `cx pkg info conan:fmt@11.1.4 --json` 返回的 `package.revision` 用在精确请求中。

```toml
[dependencies]
printing = "conan:fmt@11.1.4#75a01097797653d3b343c703cdf93086"
```

- `package.conan.reference` 保留上游坐标。查询相同修订时，`latest` 返回的时间戳不参与配方摘要。远端选中的修订发生变化时，审计给出 `lockedRevision` 和 `currentRevision`，无权改动锁文件。
- CX 识别字面量 `requires` 和 `self.requires(...)`，区分目标、工具和测试依赖。它可以读取 `default_options` 中的布尔值、简单的 `if` / `else` 选项条件、按 `self.version` 查表的版本映射和仅插入简单标量变量的格式字符串。可以在 `[adapters.<别名>.options]` 覆盖布尔选项。遇到无法静态求值的条件、动态引用或跨频道依赖时，需要在 `[adapters.<别名>]` 指定 `dependencies`。CX 不运行 Python 配方，不执行任意 `build()`、`package_info()` 或 Conan profiles，也不复用未经 ABI 核对的二进制包。
- [版本范围](https://docs.conan.io/2/tutorial/versioning/version_ranges.html)可以用 `[>=1.1 <2]`、`[^1.1]`、`[~1.2]`、`[1.2.*]` 和 `||`。例如 `cx pkg info 'conan:fmt@[>=11 <12]' --json`。默认跳过预发布版，可以用 `[>=11 <12, include_prerelease]` 显式包含。解析会选择匹配的最高版本，锁文件保留具体版本和修订号。
- **完整性**。只使用带 SHA-256、SHA-384 或 SHA-512 的 HTTPS 源码归档。远端导出可直接提供 `conandata.yml`，也可封装在 `conan_export.tgz` 内。声明的文本补丁按顺序取自配方文件夹或修订对应的 `conan_sources.tgz`，每个补丁单独记录摘要。配方不满足这些条件时，请检查 `recipeWarning`。远端 URL 不接受内嵌口令。
- **离线复现**。优先使用 `cx pkg fetch --locked --offline --out DIR` 传递已锁源码。也可用 `--index-dir DIR` 提供 Git 索引的目录快照或 Conan v2 镜像。后者保留服务端相对路径，搜索、最新修订和文件列表分别存为 `v2/conans/search.json`、`v2/conans/<name>/<version>/<user>/<channel>/latest.json` 和同级 `revisions/<revision>/files.json`。导出文件放在 `files/` 内。源码归档可放在 `archives/<文件名>` 下，或在添加时用 `--archive FILE` 提供。

#### 用 spdlog 验证传递依赖

在新目录把以下两行保存为 `cx.toml`。CX 按配方解析外部 fmt，再从两个库的 CMake 目标读取公开编译宏和实现文件。

```toml
[package]
name = "telemetry"
```

保存程序为 `src/main.cpp`。

```cpp
#include <spdlog/spdlog.h>

int main() {
    spdlog::set_pattern("%v");
    spdlog::info("CX {}", 42);
}
```

```bash
cx add conan:spdlog@1.17.0 --as lib --direct --json
cx pkg tree --locked --offline --json
cx run --locked --offline
```

这个版本的上游配方根据 `use_std_fmt` 条件和 `fmt_version_mapping` 选择 `fmt 12.1.0`。检查 `tree.edges` 中从 `conan:spdlog` 指向 `conan:fmt` 的边，运行应输出 `CX 42`。项目无需再声明一条到 fmt 的直接依赖。


### 从上游源码生成构建配置

在新目录中创建以下 `cx.toml` 和 `src/main.cpp`。示例用 zlib 的 C 接口，项目代码用 C++。

```toml
[package]
name = "checksum"
```

```cpp
#include <zlib.h>
#include <cstdio>

int main() {
    const Bytef bytes[] = {1, 2, 3};
    std::printf("%08lx\n", crc32(0, bytes, sizeof bytes));
}
```

```bash
cx add bcr:zlib@1.4 --direct --as compression --json
cx pkg tree --offline --locked --json
cx run --offline --locked
```

程序应输出 `55bc801d`。也可以在干净的目录里分别使用 `conan:zlib@1.4`、`vcpkg:zlib@1.4` 和 `xmake:zlib@v1.4`。四个入口都会选择 `zlibstatic`，把 15 个 C 编译单元交给 C 前端，并让 C++ 消费方看到生成的 `zconf.h`。BCR 的覆盖文件在归档顶层，库源码保留在 `zlib-1.4/`。`package_metadata` 等构建期依赖仍出现在上游记录里。

检查 `cx add --json` 中的 `upstream["bcr:zlib"].build`。这里的 `cx-upstream-build/1` 记录和原始 `cx-package/1` 包记录一起进入锁文件。

| 字段 | 用途 |
|---|---|
| `frontend`、`system`、`directory` | 解释方式、目标系统及可选的子目录。目录下的文件名以此为基准。 |
| `target`、`kind`、`origin` | 采用的目标、库类型及声明位置。 |
| `inputs`、`options` | 各配置实际读取的文件摘要与选定的构建开关。未执行的可选编译探测通常取 `OFF`。部分 C 头文件按目标 SDK 的已知集合判断。 |
| `generated` | 写入源码树的配置头和源码的 SHA-256。模板、安装脚本和链接脚本留在解释器中。重新解包时重做生成并比对锁定的结果。 |
| `interface` | 相对于解包目录的头文件目录、编译宏、C 与 C++ 源码和线程选项。`compile` 记录差异化的库内部要求，`privateDependencies` 中的头文件和宏不向消费者传播。 |

CX 复用 `cx migrate cmake` 的解释器。它在项目根或唯一匹配包名和版本的子目录寻找 `CMakeLists.txt`，将上游作为子项目处理。默认关闭测试和共享库，优先匹配包名、同名命名空间别名或唯一的常见静态库名。仅采用 Debug 与 Release 公开接口、私有编译要求和生成源码一致的静态库或接口库。配置阶段只在虚拟构建目录处理文件，禁止运行外部命令。源码依然需要审查。编译或运行下载的代码涉及对上游的信任。

### 选择目标和覆盖输入

项目的库目标名不同或必须启用某项功能时，指定一个目标。以下片段可以加在上面的清单里，再执行 `cx update compression --json`。显式选择的目标无法完整解释时，命令会报错。

```toml
[adapters.compression.cmake]
target = "ZLIB::ZLIBSTATIC"

[adapters.compression.cmake.options]
ZLIB_BUILD_STATIC = true
```

没有显式指定目标且上游超出可解释范围时，CX 可以继续查找 `include/`、`single_include/`、`includes/` 或根目录中的公开头文件。自动化可检测 `build.skippedCMake` 中的错误码和位置。在需要编译库实现的项目里检查 `build.target` 和 `build.interface.sources`。路径越界、输入变化、敏感值和解释预算超限会直接阻止安装。

对自定义布局，可在 `[adapters.<本地依赖名>]` 直接提供文件。此方式与同一依赖的 `cmake` 设置互斥。`.c` 文件默认按 C17 编译，可用 `c-standard` 选择 90、99、11、17、23，用 `gnu-c = true` 开启 GNU 扩展。C 依赖保留在 legacy 安全域中，Strict 项目需要审计调用边界。

```toml
[package]
name = "renderer"

[dependencies]
printing = "bcr:fmt@11.1.4"

[adapters.printing]
includes = ["include"]
sources = ["src/format.cc", "src/os.cc"]
```

将 `#include <fmt/format.h>` 写入源文件，使用 `fmt::format("hello {}", 42)`，再执行 `cx pkg fetch` 和 `cx run --locked --offline`。还可声明 `defines = ["FLAG=1"]`、vcpkg 的 `features = ["..."]` 或显式直接依赖，如 `dependencies = { zlib = "bcr:zlib@1.3.1.bcr.5" }`。后者覆盖推导出的目标依赖。API 合约所需的编译宏、生成文件和平台差异仍需工程作者核对。

### 范围和校验

- CX 静态读取可辨认的源码、版本和依赖声明。CX 自己解释受支持的 CMake 命令，也读取 Lua、Python 和 Starlark 中可识别的声明。它不会启动上游的脚本解释器。动态下载地址、条件脚本和需要专用生成器的包可能需要手工适配。查得到元数据不代表可直接构建。`cx pkg info` 中的 `recipeWarning` 和 `metadataWarning` 会说明部分缺项。
- `cx add --direct` 会跳过预先审核的原生绑定。`--index-dir DIR` 允许本地快照，`--archive FILE` 可替换下载来源，仍会校验上游摘要。完全断网时加 `--offline`。某个镜像返回错误内容时，CX 只尝试同一配方为同一摘要声明的其他镜像。没有通过校验的归档、越界路径、归档链接、特殊文件和无法准确匹配的文本补丁会使安装失败。Git 导出跳过符号链接和子模块。单份输入归档上限 512 MiB，解包上限 2 GiB 和 25 万条记录。
- CX 将源码归档、配方、补丁和最终源码目录的校验值分开记录。摘要验证的是内容一致性。公共目录和所选 Git 维护者仍是信任来源。远端经提交固定后仍需保留相应对象或离线包。
- `cx pkg search --json` 和跨源查询在 `packages[].package` 返回 `cx-package/1`。限定单个源时，`cx pkg info --json` 的路径为 `package`。`cx add --json` 的 `upstream` 按实际的依赖 ID 分组。`registry` 是使用者选择的名字，`provider` 是配方类型，`locator` 保留原生版本，`provenance` 描述传输。搜索摘要可能没有版本、配方或依赖细节，应查阅 `info`。多源返回要检查 `errors`。
- 离线回归包含在 `tests/e2e.py`。要实际联网取回四个上游的仓库并编译相同用例，可运行 `python tests/live_registries.py --cx bin/cx --tmp /var/tmp/cx-live --out upstream.json`。`--refresh` 还检查分支最新提交。`--conan-only` 单独核对 Conan v2 和 Git 索引，并验证固定修订号的 fmt、spdlog 传递依赖和 zlib 压缩往返。测试使用新建的临时消费工程，不修改当前清单。

### Windows 便携包

`cx pkg info winget:jqlang.jq --target windows-x64-gnu --json` 读取版本和架构。Scoop、Chocolatey 使用相同坐标和锁定流程。通过 `cx pkg tree --json` 的 `sourceRoot` 与 `registry.upstream.build.binaryFiles` 找到文件。参阅[支持范围和离线镜像](../manual/zh/windows-packages.mdx)。
