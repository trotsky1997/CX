# CX 自有模块的原生单元工程

这些工程使用 CX 原生工作区的 `native.kind="test"` 和 `native.test-runner.kind="cx-test"`，由正常 `cx test` 选择。所有依赖通过本工作区组件解析。已装好 CX/CXC SDK 与目标平台运行库后，可从 CX 根目录运行：

```sh
cx test --offline -p cx-native-core-text-tests
cx test --offline -p cx-native-core-io-tests
cx test --offline -p cx-native-regex-tests
cx test --offline -p cx-native-core-numeric-tests
cx test --offline -p cx-native-logging-tests
cx test --offline -p cx-native-logging-async-tests
cx test --offline -p cx-native-async-tests
cx test --offline -p cx-native-gpui-scene-tests
cx test --offline -p cx-native-gpui-state-tests
cx test --offline -p cx-native-gpui-accessibility-tests
cx test --offline -p cx-native-ipc-frame-tests
cx test --offline -p cx-native-ipc-mailbox-tests
cx test --offline -p cx-native-tensor-cpu-tests
cx test --offline -p cx-native-tensor-train-tests
cx test --offline -p cx-native-model-tests
cx test --offline -p cx-native-capnp-tests
cx test --offline -p cx-native-fs-tests
cx test --offline -p cx-native-api-http-tests
cx test --offline -p cx-native-cxlint-tests
cx test --offline -p cx-native-cxfmt-tests
cx test --offline -p cx-native-cxc-toolchain-tests
cx test --offline -p cx-test-cpp2-example
```

原生 CXC 工具链用例的子进程路径由调用方通过 CX_CXC_TEST_EXECUTABLE 显式提供。组件测试包含本地显式材料和普通 C++/Cpp2 示例，无需外部注册表。保留标准 `--filter`、`--repeat` 等 cx-test 工程选择。离线迁移时将 SDK 和完整 CX 工作区带到目标主机，按本地已有平台支持选择组件。此批已写入源码和工程登记，编译、测试和离线运行证据待后续运行阶段。