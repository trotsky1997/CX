# API、Logging、Test 的实际 CPS 安装消费

这个目录是独立消费项目的源码。`main.cpp` 使用实际公共 API：本地进程内的
`api::App` / `TestClient` 请求 OpenAPI 并经 access_log 记录结构化响应，`Logger` 经 `FilteredSink`、`AsyncSink`
送入 `MemorySink`，由 `test::Filter` 选择并由 `ParallelRunner` 执行注册测试，
最后通过 `log_run_result` 记录真实测试结果。它不需要启动 HTTP listener，也不
运行测试子进程。

`install-map.linux.json` 显式选择 20 份真实工作区 manifest。闭包包含 Core、
Model、Net、HTTP、Async、Regex、FS、App，以及以下公共组件：

| 组件 | 描述符保留的公开模块名 | 映射中的实际 archive 安装名 |
| --- | --- | --- |
| cx-api | cx.api | lib/libcx-api.a |
| cx-api-files | cx.api.files | lib/libcx-api-files.a |
| cx-api-logging | cx.api.logging | lib/libcx-api-logging.a |
| cx-logging | cx.logging | lib/libcx-logging.a |
| cx-logging-filter | cx.logging.filter | lib/libcx-logging-filter.a |
| cx-logging-async | cx.logging.async | lib/libcx-logging-async.a |
| cx-test | cx.test | lib/libcx-test.a |
| cx-test-filter | cx.test.filter | lib/libcx-test-filter.a |
| cx-test-parallel | cx.test.parallel | lib/libcx-test-parallel.a |
| cx-test-fs | cx.test.fs | lib/libcx-test-fs.a |
| cx-test-logging | cx.test.logging | lib/libcx-test-logging.a |
| cx-test-process | cx.test.process | lib/libcx-test-process.a |

主要扩展均有正常 CPS 传递依赖声明；基础包不自动拉入所有可选扩展。消费项目
`cx.toml` 只选自己实际使用的根组件，其余通过导出的 package/component requires
进入现有 resolve。FS、文件响应和测试子进程扩展的描述也在安装批次中，例子
没有假称已执行这些可选行为。

安装方必须提供与平台、配置和 C++ ABI 相符的真实交付物，例如：

```text
sdk/
  include/cx/api/...                         # support/cx 下的实际公共头
  include/cx/logging/...
  include/cx/test/...
  include/cx-model-compat/cx/json.hpp         # 真实 examples/core-next/compat
  lib/libcx-api.a                            # 真实目标构建的 archive
  lib/libcx-logging.a
  lib/libcx-test.a
  lib/...                                   # 映射闭包中的其余 archive
  share/cx/modules/cx.api.cppm                # 映射选择交付的真实 public source
  share/cx/modules/cx.logging.cppm
  share/cx/modules/cx.test.cppm
  lib/cps/cx-api/cx-api.cps
  lib/cps/cx-logging/cx-logging.cps
  lib/cps/cx-test/cx-test.cps
  lib/cps/...                                # 其余选中组件的描述符
```

从现有普通导出入口写出描述符：

```text
cx cps export-workspace --from <CX工作区根> --installation <本例/install-map.linux.json> --out <实际SDK安装前缀>
```

这条命令只导出描述；它不构建、复制头文件或模块源、不安装 archive，也不
宣称映射中的文件已经存在。先由安装方准备实际 SDK，再把此消费目录放到
生产者工作区之外并令 `sdk` 指向该 SDK，沿普通 `cx build/check/run` 消费。
生产者工作区排除了 examples，本例没有悄悄加入它的成员列表。

Linux profile 明确选择 cx-test/cx-logging 的 Linux 线程链接声明，并保留
cx-async/cx-app 的现有 `native.link = ["-pthread"]`。Net 在 Linux 没有该平台
额外 native.target 时使用显式 `nativeTarget = "base"`。Windows GNU 需要自己
选择真实网络 target 与相符产物；不把 GNU 参数转换为 MSVC 使用要求。

模块描述是 `x_cx_module_interfaces` 中的实际名称与相对安装源位置，`bmi=false`。
这不是可移植的预编译模块，例子以 public headers 消费。若安装方另有真实 ABI
匹配模块材料，可在 entry/configuration 中明确提供 `moduleMetadata.path` 与
target/compiler/toolset/crt/configuration identity，导出到既有
`cpp_module_metadata` 消费边界。该字段不会创建 metadata 文件或 BMI；当前普通
GNU/CXC header 路径仍拒绝自己未接通的 module-material 消费。具体规则见
[工作区导出说明](../../docs/cps-workspace-installation.md)。

`tests/cps_services_export.cpp` 连接真实 manifest → workspace exporter → CPS
parse/resolve/native_arguments，并覆盖闭包、线程参数、重定位、模块源和显式
ABI metadata 合同。此消费例与单位源码没有被编译、运行、安装或执行测试。
