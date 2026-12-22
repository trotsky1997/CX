# 同一 fmt 工程的 Ninja 图 differential

`tests/migration_fmt_ninja.py` 消费[前一 CMake differential](migration-fmt.md)实际保留的 `--case fmt --keep-work` receipt。它读取同一 fmt 12.2.1 的真实 `build.ninja` 和 `CMakeFiles/rules.ninja`，在新的候选目录静态迁移、构建，并比较三组程序：

1. 原 CMake/Ninja 已构建的 reference 程序。
2. 前一轮 CMake→CX 原生程序。
3. 本轮 Ninja→CX 原生程序。

原上游 182 个文件、外层 wrapper/client、原 Ninja 图、编译数据库和参考程序保持只读。新用例不重新运行原 CMake/Ninja，不改写生成图，也不重建原参考程序。可信 ZIP 与 receipt 中的 source/graph/program 身份分别保留，不能把不同摘要互换。

```sh
python3 -I tests/migration_fmt_ninja.py \
  --cx /path/to/verified-core/bin/cx \
  --cmake-reference /path/to/successful-fmt-cmake-result.json \
  --archives /path/to/local-archives \
  --work /path/to/new-native-scratch \
  --out /path/to/fmt-ninja-result.json \
  --linux-mode host-glibc --trace-exec /path/to/maintainer/strace --validate
```

本轮 Linux 实测 99 项检查、24 个调用、两种配置共 7 个冷编译对；12 个 JSON 响应经过自动化 Schema。每个调用都保留实际 `execve` 记录，候选 parse/build 和普通程序运行的 incoming PATH 仅指向空目录。Core 可提供自己的 GNU 编译工具；没有 CMake、Ninja、Lua 或 xmake 的执行或尝试执行。`strace` 和可选 `jsonschema` 是维护者观测工具，不是用户应用或 CX 的新运行依赖。

Release 保留 `fmt` 静态库、两个客户端及普通 include；Debug 保留 OS API 关闭分支、SYSTEM include 和 `libfmtd.a`。Ninja 根据实际归档名称把 Debug 库规范化为 `fmtd`，CMake target 仍叫 `fmt`；报告用显式 artifact/group mapping 对照它们，不虚称原逻辑名字相同。逐目标/源比较 dialect、优化、宏和 include，比较归档的对象/源顺序与实际链接操作数。三组普通库/header-only 程序的整数、浮点和 range 格式化输出一致。

外部分离的 Ninja 图在 `migrate diff` 时必须再次传入原 `--from-build`。测试真实执行该 diff，图与规则内容均绑定到 source receipt；原文件没有为了迁就 parser 被过滤或改写。

## 产品中的 manifest 刷新约束

这个结果只证明**显式选择的已生成图快照**：`format-client`、`header-client` 及它们的静态库闭包。它没有实现完整 Ninja 的 manifest 自动刷新，也没有授权 migration staging 或 apply。

原 CMake 图包含 `RERUN_CMAKE`：Ninja 在正常使用中可能先通过它刷新 manifest。它的输入还包含 source/build root 以外的维护者 CMake modules。本用例不会放开路径边界去读取这些输入，也不会悄悄执行 CMake。报告为每种配置写出独立 `*.unrepresented-constraints.json`，逐字保留真实 rule/edge、源位置和原图 SHA，并明确记录：

```text
wholeGraphSemanticsVerified: false
generatorFreshnessVerified: false
stagingAuthorizedByFixture: false
```

产品 IR 现在在顶层和对应配置中保存 typed `generatorConstraints`，候选 receipt 也保留同一约束。检测依据是 producer 是否写入实际已加载的 Ninja manifest，不只匹配 `RERUN_CMAKE` 名字；即使这个 producer 不在显式选择的编译/链接闭包里，约束仍保留。每项包括 rule/edge 位置、manifest 摘要、producer 定义摘要、显式/隐式/order-only/validation 输入以及 source/build/outside 边界。

CX 可以在声明的 source/build root 内观察普通 producer 输入并记录内容摘要或 missing/directory/indirect/unobserved 状态。边界外输入不探测、不打开，producer 命令只作为定义摘要的输入，不执行。输入摘要没有证明该 producer 曾产生当前输出；初始 freshness 始终是 `unverified`。已观察输入变化后，`migrate diff` 将对应 freshness 标为 `changed`，不会把未变化解释为已验证。

带这些未表示 producer 的快照仍可静态解释、导出和审阅；`migrate verify`、apply/staging 与 finalize 在运行候选编译器或写入 staging 之前返回 `migration-generator`，JSON 包含源位置、约束和 `canStage: false`。旧 Ninja receipt 缺少新字段时，执行门禁会重新静态解释声明的原图；不能因旧字段缺失而获得批准。旧验证批准在新的 verify 拒绝时撤销。没有忽略此检查的选项。无 manifest producer 的普通 Ninja 图继续使用原有迁移流程。

这里没有实现 producer 执行、producer freshness 证明或 Ninja 自动刷新。用原 producer 重新生成和采集可得到新的审阅快照；要进入迁移批准阶段，仍需受支持且已验证的 producer 合同。早期 sidecar 和上述 99 项 differential 记录保留原范围，不把它们改称新 gate 的整套复测。当前 gate 的小型正反例见 [Ninja manifest producer 示例](../examples/migration/ninja-generator-gate/README.md)；新增功能仅做定向验收。

负例显式选择原 `build.ninja` 刷新 edge 和 `rebuild_cache` utility，要求 CX 失败并给出实际 `$build/build.ninja` 行/列。Release 原图当前分别在 297:1 返回 `migration-edge`、139:1 返回 `migration-command`；Debug 按其实际位置检查。没有把不支持的步骤删除后宣称全图成功。

没有验收 fmt-c、安装、自动配置刷新、上游 tests/docs/modules/CUDA/fuzzing、完整 Ninja/CMake 语义或完美 ABI。此轮没有生成原生 Windows Ninja 图，也未做 Windows Ninja 编译或运行；不能把 Linux 图中的绝对路径改写后冒称 Windows 通过。roadmap 09.3 整项保持未完成。
