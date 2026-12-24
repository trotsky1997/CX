# CX 自有组件的 CPS 安装描述与消费

这个例子消费已经安装的 Core、Model、CPU Tensor 与 GPUI 核心 API。`main.cpp`
实际使用 `cx::Text`、Model 的显式 `cx_fields()`、Tensor `full/scale/read_f32` 和
GPUI `intersect/contains`；没有 placeholder 函数或私有 include 路径。

`install-map.linux.json` 和 `install-map.windows-gnu.json` 显式选择工作区的四份
native package manifest，给出各库实际输出名对应的安装位置。它们描述安装，
不执行构建、复制、下载或安装，也不声称这些文件已经存在。

以本例 `sdk` 为安装前缀时，消费项目需要这一布局：

```text
sdk/
  include/cx/core.hpp                  ← support/cx/... public headers
  include/cx/model.hpp
  include/cx/tensor/...
  include/cx/gpui/...
  include/cx-model-compat/cx/json.hpp    ← examples/core-next/compat/cx/json.hpp
  lib/libcx-core.a                     ← selected native installed artifacts
  lib/libcx-model.a
  lib/libcx-tensor.a
  lib/libcx-gpui.a
  lib/cps/cx-core/cx-core.cps
  lib/cps/cx-model/cx-model.cps
  lib/cps/cx-tensor/cx-tensor.cps
  lib/cps/cx-gpui/cx-gpui.cps
```

复制 public headers 时须保留所引用的同目录 `.hpp` / `.inc` 结构。Model 的
`cx/json.hpp` 来自它的真实 compat include root，不能省略或用空文件替代。
archive 必须来自目标平台和所选配置的真实安装；此目录不提供伪造的 `.a`。

批量 helper 接口与映射规则见 [workspace 安装导出说明](../../docs/cps-workspace-installation.md)。
helper 返回 files 对象，key 是相对安装前缀的 `.cps` 路径，value 是可写出的 CPS
document。调用方写出这四个文件后，现有 `cx.toml` 的显式 `cps` dependencies
进入普通 build/check/run 使用路径，包含 `prefixes = ["sdk"]` 的传递依赖搜索。

Linux GPUI 显式选择 manifest 的 `linux-x64` 链接声明；Windows 示例选择
`windows-x64-gnu`。Windows profile 保留该实际 manifest 的 GNU 风格系统库参数，
没有宣称已转换为 MSVC 使用要求。例子只使用 GPUI geometry，不开启原生窗口。

描述符可以随整个 `sdk` 目录移动。`cps_path` 记录 `.cps` 父目录的 `@prefix@`
形式，include 与 artifact 位置也相对于同一 prefix；工作区源码绝对路径不会
进入使用要求。命名模块源码不等于已安装的可移植 BMI，本例用 public headers。

本轮仅写入 helper、测试源码和消费例子，没有真实编译、运行、安装、执行测试、
哈希核验、校验、交叉审查或建立基线。
