# S40blood B3　真实子进程的场景记录与历史回读

[测试主程序](../../tests/s40blood_record_call.cpp) 调用生产的 `compact_call` 和
`record_call`。[采集脚本](../../tests/s40blood_record_call_cli.py) 使用同一批已经编译好的
CX 对象与归档，只替换命令入口 `src/main.cpp`，保留实际的编译器发现、时钟、磁盘、命令执行、
退出状态、合同和序列化实现。测试会读取全部直接链接输入并核对其大小、SHA-256 和顺序。
原工作区、正式 CX、CXC、SDK 和 ABI 库都作为输入使用。

## 命令边界

普通 Native 的命令选择仍受 `src/commands.cpp` 中 `compiler_for` 限制。
测试先用正式 CX 运行 `evidence call --compiler cxc`，要求返回原有的编译器范围拒绝，
不产生场景目录。测试主程序直接进入记录函数，不向生产命令增加能力。

1. 用生产的紧凑序列化器生成表达式 `sample_answer()` 的源文件，导入 `recordsample`。
2. 用正式 CX 的离线 `build --mode ordinary-native --bootstrap-stage S40` 路径与 N2
   编译器编译模块和生成的调用程序。两个单元均实际编译并链接。测试键使用实际的有序对象摘要，
   构建摘要中补入记录函数需要的源标签、源摘要和序列化器类别。
3. 运行同一份调用程序三次。成功时函数计算 `6 * 7`。失败时通过测试模块读取的环境变量使该进程退出 17。
   最后在调用前暂存原历史目录，用普通文件占用其原路径。此时子进程仍正常返回，但父进程的磁盘发布遇到非目录。
   采集脚本在 `finally` 中恢复历史目录。
4. 原始 CX 执行 `evidence scenario history recorded-call --json`。必须返回前两次原始观察，
   顺序与时间一致，记录内容逐项核对。

## 运行与复核

在 Linux 的 CX 仓库根目录使用 Python 3.11 或更新版本。需要已经完成的普通 Native 冷构建输出
`COLD`、同一工作区 `WS`（含原 `.cx/native-dag` 和唯一的
`.cx/native-incremental/*.json`）、其 CX 可执行文件 `CX`、独立 SDK 驱动 `CXC`、
仅选择 libc 的测试 ABI 描述 `ABI` 和支持 `--seccomp-bpf` 的 `strace`。
`OUTPUT` 指向已有父目录下尚未创建的新目录，须在生产工作区之外。

```bash
args=(--cx "$CX" --cxc "$CXC" --build "$COLD" --workspace "$WS"
      --abi "$ABI" --output "$OUTPUT")
python3 -B tests/s40blood_record_call_cli.py "${args[@]}"
python3 -B tests/s40blood_record_call_cli.py "${args[@]}" --verify
```

Linux ARM64 虚机若已启用 x86-64 转译并预装 `linux/amd64` 的 `ubuntu:26.04` 镜像，
可在采集命令附加 `--runner tests/s40blood_record_call_runner.sh`。该[启动器](../../tests/s40blood_record_call_runner.sh)
使用已安装的 `nerdctl` 和来宾的 ARM64 `strace`，关闭网络，将已选输入只读挂载，
只将新测试目录作为可写工作区。要求 ABI 的首个头目录为所选外部依赖根的 `include`，
相应库位于同一依赖根下。

`--verify` 读取原始绝对路径的材料，不启动命令。核对生产入口替换、调用程序摘要、三次调用轨迹、
实际成功和失败状态、主机计时区间、合同摘要、两份历史原文及正式 CLI 查询结果。原始构建和
测试目录仍须保持可用。文件摘要用于一致性比对，不能独立认证采集者。

## 本轮结果

Linux x86-64 的 blood7 与 nativeblood12 N2 对照使用原来的 640 个对象和 17 个静态库，
另编译一个独立入口。保留的 `src/scenario.cpp` 生产对象 SHA-256 为
`b4f2f0703d5a57a4b59f801dd25b287307328ce781108769fdae0b7543c78d84`。
三个子进程都执行同一份实际生成并构建的程序，SHA-256 为
`7a5390de912b3ab0acd3716e44e2842dba3b74e7eb69265f0466eca6bc0d88c0`。

| 测试 | 子进程退出值 | 测试入口退出值 | 观察与发布 |
|---|---:|---:|---|
| 值与期望一致 | 0 | 0 | `passed`，实际值 42，耗时 12.427708 ms |
| 实际调用失败 | 17 | 1 | `failed`，无返回值，耗时 12.368125 ms |
| 写入路径被普通文件占用 | 0 | 73 | 捕获生产错误 `write`，标准输出为空，历史无新增 |

73 是测试入口对捕获异常的标记。前两条记录时间戳分别为 1798723120054 和
1798723120362 毫秒，来自真实时钟。耗时只验证观测链路，不作为性能结论。
历史查询通过，`--verify` 与首次采集摘要一致。本测试没有让生产 CLI 接受 Native
`evidence call`，也没有宣称完成整个应用的语义绑定。

## 候选 13 的子进程和错误流

这次将测试入口与 640 个生产对象和 17 个静态库一起内链。正式 CX、编译器、原始构建和收据的摘要均与本轮整图一致。场景对象与上轮相同。真实程序的 SHA-256 为 `7a5390de912b3ab0acd3716e44e2842dba3b74e7eb69265f0466eca6bc0d88c0`，三次退出值依次为 0、17、0。首个结果为 42，第二次保存了进程失败。第三次父进程因写入失败返回 73，标准输出为空。正式查询仍只读取两次记录。

采集时容器管理器在 JSON 诊断后另写一行 `forward signal child exited` 与 `ttrpc: closed`。旧解析器将完整标准错误流解释成一份 JSON，在复核阶段报多余数据。现在保留并核验整条流的原始摘要。第一行必须是仅有 `code=write` 与非空消息的诊断。仅使用启动器时允许其后紧跟这一种带时间戳的单行提示，并在摘要中单独记录。遗漏诊断、重复字段、额外 JSON 和其他尾随文本都被拒绝。

完整采集结束后若缺少摘要，可在原命令加 `--summarize` 离线核验并独占创建，不会覆盖已有摘要。本次使用这一路径恢复，未重跑子进程。已有摘要用 `--verify`。诊断语法的正反测试可单独运行 `python3 -B tests/s40blood_record_call_test.py`。
