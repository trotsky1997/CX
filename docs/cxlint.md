# CXLINT

CXLINT 是 CX 自有静态分析工具，原生执行 C、C++ 与 Cpp2 的受支持规则。项目入口为 `cx lint` 与 `cx fix`，独立命令为 `cxlint`，库接口为 `CX::Lint`。

## 命令入口

```sh
cx lint --list-checks
cx lint -p image
cx fix -p image --preview
cxlint --version
cxlint --capabilities
cxlint --list-checks --json
cxlint --checks cx.narrowing-conversion --typed-facts facts.json --typed-facts-format cxc --json src/main.cpp
```

默认后端为 `cxlint`。需要兼容历史项目时，可显式使用 `cx lint --backend clang-tidy`。独立工具接受单个源文件或标准输入，项目入口负责工作区选项和修复应用。

现有诊断与编辑规则、类型化事实规则共用规则注册表。独立工具支持明确提供的 CXC 语义事实或标准化 `cx-lint-typed-facts/1` 输入。CXC 的字节源位置和类型 ID 为事实来源，不能构造未提供的编辑范围。独立工具仅给出建议和结构化报告，修改项目源文件通过 project `cx fix` 入口实现。

项目级 `[selection.diagnostics]` 复用 CX Core 的既有规则字段、glob 与显式 regex。CXLINT 源码诊断以规则 ID 为 `code`，源文件为 `source`，JSON 保留全部记录并附 `displaySelection` 决策；终端按规则显示。过滤用于显示，修复和退出状态继续按实际完整结果计算。

`cx fix --format` 对本次 CXLINT 实际产生替换的文件接续原生 CXFMT，`--format-config` 可指定项目样式；默认读取 workspace `.cxfmt.toml` 或文件级 EditorConfig。预览包含两阶段合成后的完整补丁。

CXLINT 可显式导入 CXC LowIR 阶段的已计算 localInitialization advisory 报告。`cxlint --typed-facts-format lowir --typed-facts report.json source.cpp` 将具有真实本地文件、字节位置及可选 slotName 的可能未初始化读事实映射到 `cx.uninitialized-local`，不添加源位置不存在的修复建议。
