# 注册表、Git 依赖和源码适配

CX 用同一套依赖图处理本地源码、Git 仓库和公共注册表。决定入口的关键是维护者已经提供了什么。

| 已有内容 | 从消费工程执行 | 版本从哪里来 |
|---|---|---|
| 一个独立的 CX 库仓库 | `cx add ../libabc --ref v1.2.0` | 指定提交中的 `cx.toml` |
| 团队注册表仓库 | `cx registry add team ../registry --ref main`，再执行 `cx add team:libabc@1.2.0` | 仓库中 `index.json` 的发布记录 |
| 已有上游配方仓库 | `cx registry add vendor ../xmake-repo`，再执行 `cx add vendor:magic_enum@v0.9.7` | 识别出的上游索引 |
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
cx tree --locked --offline --json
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

- `cx plan --json` 在未取回源码时列出缺项，不会获取 Git 或归档。
- `cx fetch` 获取源码。`cx update math --dry-run --json` 查看跟随分支的结果，`cx update math` 才会移动选择。
- `cx fetch --locked` 可在空缓存中按旧提交恢复。上游需仍保留该提交。`--offline` 禁止联网，允许本地 Git 和已缓存的快照。
- `cx fetch --locked --offline --out ../bundle` 导出选定的源码。新检出用 `cx fetch --from ../bundle`，再运行 `cx build --locked --offline`。依赖包不包含消费方源码和清单，需一起保留 `cx.lock`。
- `cx remove math` 只移除项目声明。已发布记录和 Git 历史保持不变。

## 把一个 Git 仓库作为独立注册表

```sh
cx registry init ./registry --name team
cx registry link ../libabc --ref v0.1.0 --owner acme --index-dir ./registry --dry-run --json
cx registry link ../libabc --ref v0.1.0 --owner acme --index-dir ./registry
cx registry check ./registry --json
cd registry
git add cx-registry.toml index.json .gitignore .gitattributes README.md
git commit -m 'Index libabc'
cd ..
cx registry add team ./registry --ref main
cx info team:libabc --json
cx add team:libabc@0.1.0
```

从 `consumer` 目录执行上例。若之前已经声明 `libabc`，先执行 `cx remove libabc`。`init` 创建索引和描述文件。在既有 Git 工程中可只建子目录。`link` 记录库的地址、提交、路径、模块、版本和源码摘要，注册表无需再复制源码。它要求该库已声明公开模块，库的版本依赖需要先在同一索引里登记。用本地目录执行 `link` 时记录本机绝对路径，供本地验证。共享给团队前请改用各台机器均可访问的 HTTPS 仓库。远端索引引用本地 Git 会被拒绝。

也可在库工程里用 `cx publish --index-dir DIR --owner acme --project libabc` 将不可变的源码快照发布到注册表的 `sources/`。发布前先运行同一命令加 `--dry-run --json`。提交注册表时，要包括这些快照。来自上游归档的快照会剔除 `.gitignore`、`.gitattributes` 和 `.gitmodules`，原始归档摘要和剔除文件清单仍在锁里。检查 Git 暂存区时确认 `sources/` 文件齐全。若仓库使用了自定义的忽略规则，在独立检出中再运行一次 `cx registry check`。`cx registry check DIR` 对索引里的每条发布记录复核源码及导出接口。`cx index yank libabc@0.1.0 --index-dir DIR --owner acme --reason 'wrong ABI'` 撤回版本。撤回后新解析跳过该版本，已有锁可以继续恢复旧提交。`owner` 是索引一致性检查，实际写权限由 Git 托管方控制。

消费工程可运行 `cx registry audit --json`，把 `cx.lock` 中每个目标和选择与当前目录对照。`cx registry audit math --offline --json` 只查看与 `math` 相关的本地记录。退出码 `0` 表示检查通过，`1` 表示有撤回、来源变化或缺失，`2` 表示缺少可查询的元数据。独立 Git 库没有撤回目录，结果只声明缓存是否符合已锁摘要。检查不移动锁。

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
cx info vcpkg:magic-enum@0.9.7#1 --json
cx info bcr:magic_enum@0.9.7 --json
cx info xmake:magic_enum@v0.9.7 --json
cx info conan:magic_enum@0.10.0 --json
cx registry add ports https://github.com/microsoft/vcpkg.git --ref master
cx registry add central https://github.com/bazelbuild/bazel-central-registry.git --ref main
cx registry add xrepo https://github.com/xmake-io/xmake-repo.git --ref master
cx info xrepo:magic_enum@0.9.7 --offline --json
```

选择一种来源安装。避免给同一程序加入同一个库的多份实现。

```sh
cx add bcr:magic_enum@0.9.7 --as enums --json
cx why enums --locked --offline --json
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

### Conan 的两种入口

内置名 `conan` 连接 [Conan 2 的公共远端](https://blog.conan.io/2024/09/30/Conan-Center-will-stop-receiving-updates-for-Conan-1.html)。这里沿用前面的 `Color` 示例。

```sh
cx search magic_enum --registry conan --json
cx info conan:magic_enum/0.10.0 --json
cx add conan:magic_enum@0.10.0 --as enums --json
cx run --locked --offline
cx registry audit enums --json
```

也可让 CX 直接读 [Git 配方索引](https://docs.conan.io/2.34/tutorial/conan_repositories/setup_local_recipes_index.html)。CX 从 `recipes/<name>/config.yml` 查出目标版本的 `folder`，再读同目录的 `conanfile.py` 和 `conandata.yml`。下面固定一份 Git 快照。把 `--ref` 换成 `master` 可以跟踪分支。实际提交会写进锁文件。

```sh
cx registry add cci https://github.com/conan-io/conan-center-index.git --ref 1eef390d2560b2bca4016b430415d213e0a6567c
cx info cci:magic_enum@0.10.0 --offline --json
```

公开可读的自建 Conan v2 服务可以直接登记。URL 指向仓库根，CX 在其后构建 `/v2/conans/…` 请求。默认名称空间为 `_/_`。团队维护的配方可显式限定范围。

```sh
cx registry add acme https://example.org/api/conan/team --format conan-v2 --scope studio/stable
cx registry sync acme --json
cx search libabc --registry acme --json
cx info acme:libabc@1.10 --json
```

对应的 TOML 如下。

```toml
[registries.acme]
format = "conan-v2"
url = "https://example.org/api/conan/team"
user = "studio"
channel = "stable"
```

**固定修订号**。版本、Conan 配方修订号和 Git 提交分别记录。可将 `cx info conan:fmt@11.1.4 --json` 返回的 `package.revision` 用在精确请求中。

```toml
[dependencies]
printing = "conan:fmt@11.1.4#75a01097797653d3b343c703cdf93086"

[adapters.printing]
includes = ["include"]
sources = ["src/format.cc"]
```

- `package.conan.reference` 保留上游坐标。查询相同修订时，`latest` 返回的时间戳不参与配方摘要。远端选中的修订发生变化时，审计给出 `lockedRevision` 和 `currentRevision`，无权改动锁文件。
- CX 识别字面量 `requires` 和 `self.requires(...)`，区分目标、工具和测试依赖。它可以读取 `default_options` 中的布尔值、简单的 `if` / `else` 选项条件、按 `self.version` 查表的版本映射和仅插入简单标量变量的格式字符串。可以在 `[adapters.<别名>.options]` 覆盖布尔选项。遇到无法静态求值的条件、动态引用或跨频道依赖时，需要在 `[adapters.<别名>]` 指定 `dependencies`。CX 不运行 Python 配方，不执行任意 `build()`、`package_info()` 或 Conan profiles，也不复用未经 ABI 核对的二进制包。
- [版本范围](https://docs.conan.io/2/tutorial/versioning/version_ranges.html)可以用 `[>=1.1 <2]`、`[^1.1]`、`[~1.2]`、`[1.2.*]` 和 `||`。例如 `cx info 'conan:fmt@[>=11 <12]' --json`。默认跳过预发布版，可以用 `[>=11 <12, include_prerelease]` 显式包含。解析会选择匹配的最高版本，锁文件保留具体版本和修订号。
- **完整性**。只使用带 SHA-256、SHA-384 或 SHA-512 的 HTTPS 源码归档。远端导出可直接提供 `conandata.yml`，也可封装在 `conan_export.tgz` 内。声明的文本补丁按顺序取自配方文件夹或修订对应的 `conan_sources.tgz`，每个补丁单独记录摘要。配方不满足这些条件时，请检查 `recipeWarning`。远端 URL 不接受内嵌口令。
- **离线复现**。优先使用 `cx fetch --locked --offline --out DIR` 传递已锁源码。也可用 `--index-dir DIR` 提供 Git 索引的目录快照或 Conan v2 镜像。后者保留服务端相对路径，搜索、最新修订和文件列表分别存为 `v2/conans/search.json`、`v2/conans/<name>/<version>/<user>/<channel>/latest.json` 和同级 `revisions/<revision>/files.json`。导出文件放在 `files/` 内。源码归档可放在 `archives/<文件名>` 下，或在添加时用 `--archive FILE` 提供。

#### 用 spdlog 验证传递依赖

下面的清单只指定构建要求。程序设置 spdlog 使用外部 fmt，CX 负责编译 fmt 的实现文件。

```toml
[package]
name = "telemetry"

[adapters.lib]
defines = ["SPDLOG_FMT_EXTERNAL"]

[adapters.fmt]
sources = ["src/format.cc"]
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
cx tree --locked --offline --json
cx run --locked --offline
```

这个版本的上游配方根据 `use_std_fmt` 条件和 `fmt_version_mapping` 选择 `fmt 12.1.0`。检查 `tree.edges` 中从 `conan:spdlog` 指向 `conan:fmt` 的边，运行应输出 `CX 42`。项目无需再声明一条到 fmt 的直接依赖。


### 带编译单元的传统库

CX 默认寻找 `include/`、`single_include/`、`includes/` 或根目录中的公开头文件。用 `[adapters.<本地依赖名>]` 声明要编译的单元和附加设置。默认不会把上游测试、示例和工具一起编进应用。

```toml
[package]
name = "renderer"

[dependencies]
printing = "bcr:fmt@11.1.4"

[adapters.printing]
includes = ["include"]
sources = ["src/format.cc"]
```

将 `#include <fmt/format.h>` 写入源文件，使用 `fmt::format("hello {}", 42)`，再执行 `cx fetch` 和 `cx run --locked --offline`。还可声明 `defines = ["FLAG=1"]`、vcpkg 的 `features = ["..."]` 或显式直接依赖，如 `dependencies = { zlib = "bcr:zlib@1.3.1.bcr.5" }`。后者覆盖推导出的目标依赖。API 合约所需的编译宏、生成文件和平台差异仍需工程作者核对。

### 范围和校验

- CX 静态读取可辨认的源码、版本和依赖声明。它不执行上游的 CMake、Lua、Python 或 Starlark。动态下载地址、条件脚本和需要专用生成器的包可能需要手工适配。查得到元数据不代表可直接构建。`cx info` 中的 `recipeWarning` 和 `metadataWarning` 会说明部分缺项。
- `cx add --direct` 会跳过预先审核的原生绑定。`--index-dir DIR` 允许本地快照，`--archive FILE` 可替换下载来源，仍会校验上游摘要。完全断网时加 `--offline`。校验不匹配、越界路径、归档链接、特殊文件和无法准确匹配的文本补丁会使安装失败。Git 导出跳过符号链接和子模块。单份输入归档上限 512 MiB，解包上限 2 GiB 和 25 万条记录。
- CX 将源码归档、配方、补丁和最终源码目录的校验值分开记录。摘要验证的是内容一致性。公共目录和所选 Git 维护者仍是信任来源。远端经提交固定后仍需保留相应对象或离线包。
- `cx search --json` 和跨源查询在 `packages[].package` 返回 `cx-package/1`。限定单个源时，`cx info --json` 的路径为 `package`。`cx add --json` 的 `upstream` 按实际的依赖 ID 分组。`registry` 是使用者选择的名字，`provider` 是配方类型，`locator` 保留原生版本，`provenance` 描述传输。搜索摘要可能没有版本、配方或依赖细节，应查阅 `info`。多源返回要检查 `errors`。
- 离线回归包含在 `tests/e2e.py`。要实际联网取回四个上游的仓库并编译相同用例，可运行 `python tests/live_registries.py --cx bin/cx --tmp /var/tmp/cx-live --out upstream.json`。`--refresh` 还检查分支最新提交。`--conan-only` 单独核对 Conan v2 和 Git 索引，并验证固定修订号的 fmt 和 spdlog 传递依赖。测试使用新建的临时消费工程，不修改当前清单。
