# 工作区 native 组件的显式 CPS 安装导出

`cps::export_workspace_installation` 将选定 native manifest 与明确安装映射，接到
已有 `public_components` 和 `export_package`。它返回每个 native package 的实际
CPS document；不创建替身 library、不执行 native build，也不把源码路径当作
已安装产物。

```cpp
#include "cps_workspace_export.hpp"

auto result = cx::cps::export_workspace_installation(workspace_root, installation);
// result->at("files"): relative installed .cps path -> document
```

Path 重载只读取 mapping 中显式选中的本地 manifest，并限制在所选 workspace
内。另一个重载接受已解析的 manifests Json 对象，key 必须是各 manifest 的真实
package.name；它不进行文件访问。两条路径均返回 Result<Json>，错误使用现有
CPS Error 边界。

安装映射格式为：

```json
{
  "format": "cx-cps-workspace-installation/1",
  "configuration": "Release",
  "cpsDirectory": "lib/cps",
  "platform": {"kernel": "linux", "isa": "x86_64"},
  "packages": {
    "cx-core": {
      "manifest": "packages/cx-core/cx.toml",
      "installedPath": "lib/libcx-core.a",
      "includePaths": {"support": "include"}
    },
    "cx-tensor": {
      "manifest": "packages/cx-tensor/cx.toml",
      "installedPath": "lib/libcx-tensor.a",
      "includePaths": {"support": "include"},
      "dependencyMappings": {
        "cx-core": {"visibility": "PUBLIC", "reference": "cx-core:cx-core@@"}
      }
    }
  }
}
```

显式安装路径是相对于安装前缀的普通路径，不能含绝对路径、`..` 或额外的
`@prefix@`。所有 native.common.includes 都需要对应的 includePaths 项。helper
不会探测这些目录或 archive 是否存在；正常 CPS 构建消费仍沿原来的材料边界
处理真实安装文件。

输出格式为 `cx-cps-workspace-export/1`：

- `files`：如 `lib/cps/cx-core/cx-core.cps` 对应具体 document。
- `packages`：真实名称、manifest 来源、descriptor、配置与显式选择范围。
- `limitations`：模块 BMI、没有执行的 source/build overlays 等明确缺项。

每个 package 的 cps_path 是 `@prefix@/lib/cps/<name>`，表示描述符的父目录；不将
文件名写入这个字段。component 名称与 manifest.package.name 相同。CPS version
为现有导出器的 0.15，版本与 license 取自选中的真实 package。一个 batch 对应
一个明确 platform；不同平台分别导出。

每个声明的依赖需要 dependencyMappings 中明确的 PUBLIC 或 INTERFACE 可见性和
reference。映射必须指向本批真实选择的 native component，不能靠同名猜测或生成
一个不存在的包。`@@` 使用当前实际配置。package-level requires 同时记录真实包
和 component 名，供普通 CPS 传递加载与 resolve 消费；缺省最低版本取自被选择
依赖的 package.version，也可显式提供 version。

PRIVATE link closure、外部未选择 package、component 拆分和 per-configuration 的
不同 package version requirement 暂不支持；输入要求这些语义时返回明确错误。
单独 public_components 仍保留原来的 PRIVATE 不导出行为。没有执行依赖里的
脚本、工具或安装命令。

多配置可以在单个 entry 中提供 `configurations` 对象，例如：

```json
{
  "manifest": "packages/cx-core/cx.toml",
  "includePaths": {"support": "include"},
  "configurations": {
    "Release": {"installedPath": "lib/libcx-core.a"},
    "Debug": {
      "installedPath": "debug/lib/libcx-core.a",
      "usage": {"definitions": {"cpp": {"CX_SELF_DEBUG": "1"}}}
    }
  }
}
```

entry 的公共键供所有配置使用；配置同名键明确替换该公共值。设置的 preferred
configuration 在 package.configurations 中排在首位，不由 Json key 的排序决定。
不同配置保留各自 location 与 usage。公共 dependency reference 使用 `@@` 时，
对应依赖必须实际导出该配置。

`usage` 支持追加明确的 compile_flags、compile_features、link_flags、link_features、
link_libraries、link_languages 字符串数组，以及 CPS 标准 definitions 语言 map。
例如 `{"cpp":{"FEATURE":"1"}}`。native.common.defines 也由共享 public_components
转换为标准语言 map，带值和无值宏均可通过实际 component_usage 消费。

GPUI 等 manifest 的 native.target 链接要求必须使用 `nativeTarget` 显式选择。
当前支持选中项的 `link` 字符串数组，按原顺序送入共享 public_components；其他
未支持 target usage 字段返回错误。此选择不执行 OS source overlay，也不推断
该安装 archive 是如何构建的。安装方负责选择与实际产物相符的配置与 producer
ABI；descriptor 不宣称不同 C++ runtime 或编译器 ABI 可以互换。

当 manifest 只为其他 kernel 声明 native.target 时，可显式选择
`nativeTarget = "base"` 来使用本平台的 base 声明。例如 Net 仅有 Windows
socket 链接声明时，Linux 安装可明确选择 base；若当前 kernel 已有 target，
base 会拒绝，防止丢弃其真实链接要求。`native.link` 也按原序导出到
component.link_flags，因而 Async/App 的现有线程参数进入传递消费；Logging/Test
的显式 Linux native.target 线程参数沿同一路径传播。

公开 `.cppm` 源码和 exports 名字作为来源信息保留，不虚构成 installed BMI。
当前路径面向 public header + 明确 archive/shared artifact 的消费；module metadata
或源码构建转换不会被悄悄添加。安装描述不会绕过现有安全、材料或锁消费规则。

安装方可显式提供 `moduleInterfaces`，其键必须为该 manifest 声明的 PUBLIC 或
INTERFACE module source，每个值包含真实 `package.exports` 中的 `name` 和相对
`installedPath`。输出 `x_cx_module_interfaces` 记录可重定位安装源位置、公开性与
`bmi=false`，供描述检查使用；它不自动注册 compiler import path。

可选的 `moduleMetadata` 对象使用相对 `path` 和完整 `identity`，其中必须显式
声明 target、compiler、toolset、crt 和 configuration。导出器将路径变成同一
prefix 下的 `cpp_module_metadata.path`，保留坐标对象，供现有 component_usage /
modules::request / 已连接的后端材料消费者处理。没有读取或创建 metadata/BMI。
身份不完整会返回错误；实际材料仍需由安装方交付，未支持的普通 GNU/CXC 模块
消费仍沿原有错误边界拒绝。`moduleMetadataDeclared` 区别显式声明，
`moduleBmiExported` 仍为 false。

完整自用例子在 `examples/cps-self`，覆盖真实 Core/Model/Tensor/GPUI API、Linux
和 Windows-GNU 安装映射及普通 CPS dependency 项目。测试源码
`tests/cps_workspace_export.cpp` 使用显式 CX workspace root，消费真实四份 native
manifest，并连接 CPS parse/resolve/native_arguments、多配置和重新定位；
`tests/cps_self_headers.cpp` 使用真实 public header API 的错误行为。
本轮没有编译、运行、安装、执行测试、哈希核验、校验、交叉审查或建立基线。

API、Logging、Test 及主要扩展的自用安装描述在 `examples/cps-services`。其映射
闭包选择 19 份实际 package manifest，包含真实公开模块名、库、依赖、Model JSON
compat 根与 Linux 线程要求。`tests/cps_services_export.cpp` 使用显式工作区根
连接这批真实声明和普通 CPS 解析/使用参数路径；没有附带假 archive 或 BMI。
