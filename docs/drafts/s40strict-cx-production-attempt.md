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

## 开发驱动的定向回放

沿用已采集计划的第一个动作 `support/cx/analyzer/context.cpp`，仅替换开发驱动、对应 SDK 和新建的产物目录，保留原工作目录、语言版本、宏、CPU 目标及 Strict 选项。源 SHA-256 为 `192dffa44264de901007f0dac5d83e14d0a4a06903bdeeb4f0f334d0e7789e56`。

配套 [CXC 的数组存储修订](https://github.com/trotsky1997/CXC/commit/e0898e4542ca65094ae4f44c977054b2a6efc24a) 对应的 Linux x86-64 开发驱动 SHA-256 为 `cf3da887a00b4632edba15a468e14a56f6e1ec932d35a6eb86d5c1ea254e1763`。首个拒绝从 `utility` 第 76 行，经数值类型、序列和数组存储，推进到 `cx/array.hpp` 第 35 行的容器模板参数。编译退出码为 1，诊断为 `CXN0001`，未产出对象。

本次只回放已有计划的一项。其余 957 项未以此驱动重放，尚无 N2 构建的 X1。

## 数组头通过后的首次拒绝

同一份 `context.cpp` 和原始生产参数在 [CXC 的后续快照](https://github.com/trotsky1997/CXC/commit/add45d5e049962a58f6a8d4ac101906a6ade962b) 上再次回放。该快照与 Linux 开发驱动的 3,871 个构建输入逐项匹配，驱动 SHA-256 为 `0f1afa6b1ea524490befc23625cce1d66553f98fa70374e9cfb58a5e2c5531b1`。

数组的比较重载、元组投影和数组转换分批接入。诊断先经过 `cx/array.hpp` 第 140 行和第 176 行，再到 `cx/native_span.hpp` 第 14 行的元素兼容性谓词。后续诊断也指向第 23 行的动态范围常量与第 25 行的类模板。编译返回 1，首个代码为 `CXN0001`，保留了 64 条诊断，没有对象产出。

CXC 上完整的未使用 `<array>` 可以生成对象并链接。该头的用例不会验证 CX 的实际访问、生命周期或模块边界。这里仍只有一个生产动作的定向记录。

## 动态长度与类模板

同一条生产动作再次使用 [CXC `2444488a`](https://github.com/trotsky1997/CXC/commit/2444488a7877c99a3e9063a3833abcf11d0237c2) 回放。3,877 个输入与该提交核对一致。`context.cpp` 的 SHA-256 为 `192dffa44264de901007f0dac5d83e14d0a4a06903bdeeb4f0f334d0e7789e56`，开发驱动为 `a4401cdfeae70b2e7bd32c2082eb6e18257a1d594b9151ee9adb48cc9f8fcb18`。

第 14 行和第 23 行的两条首拒已消失。独立的 CXC 严格测试覆盖了元素限定转换，核对了动态长度在类型系统、LowIR 与 ELF 中的 64 位全一值。此处的 CX 编译在 `cx/native_span.hpp:25:18` 遇到 `CXN0001`，类模板的参数与具体使用仍待证明。共 64 条诊断，返回 1，未生成对象。此记录的覆盖范围仍为 958 项中的首项，未生成 X1。

## 跨过范围声明后的字符策略

在 [CXC `17b36bef`](https://github.com/trotsky1997/CXC/commit/17b36bef53573f203f2716f9c7c1d5eb6437353e) 上，Linux 开发驱动输入匹配 3,886 项，驱动 SHA-256 为 `a49dad61f37d8ba83f39daa48674d9e2737494c2a3b22dc39598937b2b5521e7`。保持同一源码和参数，前述范围类模板不再占据首条诊断。`cx/native_char_traits.hpp:8:1` 的模板声明成为首条拒绝，紧随其后的是第 9 行的显式特化。返回 1，64 条诊断，无对象。

独立的已安装 SDK 实验覆盖 `<span>` 及内部头的 47 个成员、6 个推导指引和两个字节投影。4 组正例在普通和严格模式下均完成链接运行，另有 68 份普通模式可编译的反例遭到拒绝。对象的真实构造、借用、范围访问及模块使用另行验收。

## 单独回放最后一个拒绝动作

开发时可沿用保留的生产计划，单独定位新编译器最先遇到的拒绝。需要原始 `observation.json`、工作区、进程追踪、编译器和 SDK 都在原位。候选编译器是另一份已安装的 Linux x86-64 SDK 中的 `bin/cxc`。回放目录必须在原工作区和两份 SDK 之外，首次运行使用新目录。

```sh
python3 -B tools/s40strict_replay.py --receipt "$RUN/log/observation.json" \
  --cxc "$CANDIDATE/bin/cxc" --directory "$DIAG"
```

工具先通过原有 `observe_cx` 检查计划、进程、构建环境与原始拒绝。只有最后一条生产编译明确被拒并且有经过核验的报告时才重放。原工作目录、源码、编译选项和顺序保持不变，只替换驱动、系统根和单项输出路径。单项通过返回 0，Strict 正常拒绝返回 1，回放资料不符或工具失败返回 2。未进入 Strict 就失败的编译没有可核对的完整报告。

```sh
python3 -B tools/s40strict_replay.py --receipt "$RUN/log/observation.json" \
  --cxc "$CANDIDATE/bin/cxc" --directory "$DIAG" --verify-only
python3 -B tests/s40strict_replay_test.py --directory "$DIAG"
```

读回命令不会启动编译器。它重建命令与摘要，并逐条比对安全报告和编译诊断。第二条命令仅用于已记录的拒绝。保留 `replay.json` 的 `diagnosticOnly=true`，单项成功也不会写入生产计划、链接产品或计入 X1。

以 [CXC `c1ee9859`](https://github.com/trotsky1997/CXC/commit/c1ee985941112d0bc10cd3b769c9c0e8c9cf8df0) 的 Linux 开发驱动为候选，3,887 个构建输入均与提交匹配。驱动 SHA-256 为 `064198edd8e02df1e67405f97cec347c76cfbd5e3f698df4b1d92541fb7d7b7e`。原始首个动作回放返回 1，首条 `CXN0001` 推进到 `cx/native_char_traits.hpp:9:1` 的显式特化。64 条错误均与诊断文件匹配。独立读回通过，篡改命令、摘要、诊断、物理产物等 24 项反例全部拒绝。

## 组合范围头和分配器声明

[CXC `9bcb50c1`](https://github.com/trotsky1997/CXC/commit/9bcb50c15e30dd6186cb64611007c549726e1cdf) 的 3,900 个开发驱动输入与提交一致。Linux 驱动 SHA-256 为 `9f25ab71d8f55091cd27809df9539cc1dbf9e8b7099123619766d0834b1bc10d`。单独回放同一 `tu/cx-analyzer/support/cx/analyzer/context.cpp` 后，`<ranges>` 的端点与借用声明已越过，首条拒绝转至 `algorithm:100:1` 的类声明。返回 1，64 条诊断，无可用对象。独立读回核对了相同的动作摘要 `e9a2f30441aa625e20d60539237326ed7dbb91bd7851c39a54bc67ed90a49071`。其余 957 个动作没有在此回放中执行。

安装版 SDK 的范围声明另有 5 组普通与 Strict 对照、48 个普通可编译拒例。分配器前置声明与定义按两种包含顺序组合验证了 7 组正例和 13 组拒例。实际执行范围操作和所有权转移仍需独立证明。

## 范围算法声明

[CXC `27e861e8`](https://github.com/trotsky1997/CXC/commit/27e861e83a7fec1ce9414f08ee4ed898c9ad0f5f) 的 3,913 个开发驱动输入与提交匹配，Linux 驱动 SHA-256 为 `39db3ef93647136bd6c9e0a28ce3b63a9cb23dae6acaf1d68a31518d7551683b`。在同一动作及同一摘要上，`<algorithm>` 已越过，首条拒绝转至 `cx/functional_core.hpp:10:10` 的模板参数。返回 1，共 64 条诊断，独立读回通过。此回放仍只有一个动作，未生成合格对象。

安装版 `<algorithm>` 的 6 组普通与 Strict 对照和 54 个普通可编译拒例通过。CXC 上一轮以此头为首错的 21 个单元中，11 个转至独占指针，10 个转至字符串，均未获准生成对象。

## 字符串与可调用对象的组合

[CXC `8eb74b14`](https://github.com/trotsky1997/CXC/commit/8eb74b14792d6a95f4d394a8a58f6aab4858bc9b) 的 3,933 个开发驱动输入与提交匹配，Linux 驱动 SHA-256 为 `adea3c046aa9dd04c5085e2371865128e23ae78d2b49fe3430ffd007957f655d`。对同一 `tu/cx-analyzer/support/cx/analyzer/context.cpp` 重放，动作摘要仍为 `e9a2f30441aa625e20d60539237326ed7dbb91bd7851c39a54bc67ed90a49071`。首条拒绝由 `cx/functional_core.hpp:10:10` 移至 `cx/functional_core.hpp:16:1` 的显式特化。退出码为 1，64 条诊断，独立读回通过。没有合格对象或链接产物。

已安装 SDK 的可调用对象基础头在独立环境中通过 7 组正例并拒绝 64 组反例。字符串声明在 9 组组合中通过，37 组反例保持拒绝。生产环境引入额外的模板使用，仍须证明实际的类型与调用关系。本次只执行 958 个动作中的首个，未进入完整 X1 构建。
