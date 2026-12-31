# S40strict · CX 生产动作与阻塞回放

`--bootstrap-stage S40strict` 只在 Linux x64 离线 CPU 的 `build --mode compile` 入口生效。它使用 CX 选择的包、C++ 版本、特性、宏、工程头和显式目标 ABI。安装的独立 CXCfronted 必须提供 `native-runtime-scope-v1`。该能力报告中的 `fullStrict` 仍为 `false`。

## 采集

在有真实 CX 工作区和匹配 Native SDK 的机器上执行。下列变量应为物理绝对路径。新建的 `RUN` 目录须在 SDK 外。`SEED_CX` 是调度程序，`CXC` 指向已安装驱动，`ABI` 是 `cx.native-linux-abi.v1` 文件。

```sh
python3 -B tests/s40_native_cx_bootstrap_attempt.py \
  --stage S40strict --cx "$SEED_CX" --cxc "$CXC" --source "$WORKSPACE" \
  --abi-file "$ABI" --jobs 1 --work "$RUN/probe" --receipts "$RUN/log"
```

脚本会记录 `project plan` 和下列实际命令的原始输出、执行状态与进程追踪。可用 `--runner` 指定转发环境、当前目录和命令行的 Linux 启动器。

```sh
CX_CXC="$CXC" CX_NATIVE_ABI_FILE="$ABI" "$SEED_CX" build --package cx \
  --offline --json -j 1 --mode compile --bootstrap-stage S40strict \
  --compiler cxc --compile-device cpu --rebuild --diagnostic-facts
```

每次尝试独占 `.cx/native-strict-bootstrap/<generation>`。驱动在当前包的真实编译目录执行独立 CXC。每个生产编译都带一个 `--strict` 及独立的 `--safety-report`、`--dependency-facts`、`--diagnostic-facts` 和对象路径。P1689 预处理只负责排序。能力探针、预处理和单独的入口探测均不计为生产编译。模块提供者还须提供 Strict 的对象和 BMI 证明。需要跨单元导入摘要而当前驱动不能证明时，调度立即停止。

当前实现只记录从首个动作到首个阻塞的连续执行。目录中的 `attempt.json` 保留完整计划、实际调用、输入身份和未执行数，机器输出的 `safety.nativeStrictBootstrap` 绑定其路径、设备、inode、大小和摘要。拒绝只保留现场，不写普通缓存，不发布新产品。语义拒绝通常有安全报告和诊断，不能要求它产生成功依赖或对象。更早的参数拒绝可能仅有 stderr。即使所有单元单独通过，现有共享 Linux ABI 和跨单元程序义务仍未获证，故不会调用普通链接器替代。采集脚本此时返回 1。

## 在原物理路径复核

```sh
python3 -B tests/s40strict_native_bootstrap_test.py --cx-receipt "$RUN/log/observation.json"
```

此命令检查原始进程、SDK 和生产者摘要、ABI、计划、模块扫描、动作和实物，另对命令、进程计数与不实发布声明做内存反测。通过只说明阻塞过程可复验。路径、设备或 inode 变化需要重新采集。可另加 `--cxc-receipt` 复核真实 Strict 代际回执，或 `--rejected` 读取原 C++29 拒绝目录的 `safety.jsonl` 与 `diagnostics.json`。后者只验证两个报告的一致性。脚本无参数时仅验证本地边界。

不具备 Linux 生产环境也可编译以下参数合同测试。可选的第一个参数是实际 C++29 拒绝的 `safety.jsonl`。

```sh
c++ -std=c++23 -Isrc -Isupport -Ithird_party/include \
  tests/s40strict_native_options.cpp src/path_conversion.cpp -o "$RUN/options"
"$RUN/options"
```

G5 仍须由通过 G3/G4 的 N2 完成全图、模块、最终链接和 X1 自用回归。旧普通 S40、维护用种子、单文件测试和上述拒绝回放均不能代替这些步骤。
