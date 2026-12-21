# CX 与 CXC 开发路线图

本仓库从第 17 项开始跟踪，沿用总路线图编号。01–16 的实现与验收记录由原清单维护。勾选仅表示对应条目已通过注明的测试。其余按各项列明的条件验收。

## 17　CX Formal：用户项目的形式化验证

让开发者和 Agent 能用同一条命令检查 Lean 4 证明，了解每项结论适用于哪份程序、哪些输入和哪些假设。下面的完成项限 Linux x64、Lean 4.19 和托管 CXC 的受限输入。

- [x] **17.1** 提供可选 Lean 4 与 Lake 工具链、项目初始化、锁定和离线恢复。基础 SDK 不引入 Lean 依赖。
- [x] **17.2** 实现 `cx formal`、`check`、`audit` 与机器报告。验证预期命题、公理闭包、空选择和部分失败。
- [x] **17.3** 按义务绑定源文件、构建输入与证明依赖。验证增量失效、并发写入和干净重放。
- [x] **17.4** 从 CXC 提取受限整数子集，核查源语义对应关系。未覆盖构造给出带位置的拒绝原因。
- [x] **17.5** 为 Agent 提供证明搜索、修复和反例重放接口，隔离候选，冻结规格并限制资源。
- [x] **17.6** 为 Strict 和用户契约生成证明义务，逐项检查前置条件与适用路径。保留检查或拒绝无证据的操作。
- [x] **17.7** 校验候选变换，分别记录语义证明和性能实测。验证优化失效、回退及产物一致性。
- [x] **17.8** 复用本地和锁定的定理包，检查依赖冲突、传递公理与离线来源。
- [ ] **17.9** 将覆盖率、可信边界、诊断和双平台回归接入 CI 与发布证据。

核对入口　[完整设计与验收矩阵](docs/formal.md) · [检查报告 Schema](docs/formal/check.schema.json) · [混合结果样例](docs/formal/check.example.json) · [现有自动化协议](docs/automation.md)

**复查入口**　[CLI 与并发](tests/formal.py) · [工具链与定理包](tests/formal_project.py) · [内核](tests/formal_kernel.py) · [CXC 提取](tests/formal_extract.py) · [源语义](tests/formal_source.py) · [证明与反例](tests/formal_search.py) · [候选评审](tests/formal_review.py) · [变换](tests/formal_transform.py) · [变换命令](tests/formal_pair.py)

**17.9 进度**　[Linux x64 实测记录](docs/formal/linux-x64.json) · [本地回归工具](tools/formal_regression.py)检查实际 CLI、覆盖率和机器协议。双平台验收要求两份同源的原生记录。原生 Windows x64 尚未重放。本次 Linux 宿主不能创建隔离网络命名空间，已验证不可信候选被拒绝，隔离成功路径待复测。没有自动触发的 CI 工作流。
