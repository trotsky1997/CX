# 观察预算用尽时的主文件样本

[整图工具](../../tools/s40blood_graph.py)和[产品工具](../../tools/s40blood_products.py)共用 `primary_sample`，从已存档的普通 Native `--impact-facts` 报告读取 `cxc.native-primary-sample.v1`。原报告的来源、命令、摘要和检查计划仍按各自入口核对。样本只提供解释，始终为 `complete=false`、`reusable=false`。没有任何字段授权复用、跳过检查或改变翻译单元的重建范围。

## 复查

在 CX 仓库根目录运行。选用对应的一代 CX 驱动、N2、SDK 和归档。下列命令只读证据，输出文件应使用新路径。

```sh
python3 -B tools/s40blood_graph.py \
  --cold "$COLD" --hot "$HOT" --receipt "$RECEIPT" --dag "$DAG" \
  --cxc-sha256 "$N2_SHA256" --require-primary --output "$GRAPH_REPORT"
python3 -B tools/s40blood_products.py "$PRODUCT_RUN" \
  --source "$CX_SOURCE" --cx-sha256 "$CX_SHA256" --cxc-sha256 "$N2_SHA256" \
  --sdk "$SDK" --external-inputs "$EXTERNAL" --validate-cancellation \
  --require-lowered --require-primary --output "$PRODUCT_REPORT"
S40BLOOD_PRIMARY="$PRIMARY_CLI_REPORTS" python3 -B tests/s40blood_primary_sample_test.py -v
```

两工具的 Python 入口也接受 `require_primary=True`。启用后在报告根标记 `requirePrimary=true`。产品工具同时要求与检查计划配对的 LowIR 证据，不能混用历史补录。复查候选 12 时保留旧命令，整图不加新开关，产品按原有采集方式保留 `--require-lowered`。默认模式允许旧记录缺少样本，仍核对实际出现的样本。未带样本的旧报告保持原有字段。

## 触发条件与范围

普通单元以同一个已核对源路径的 impact 报告为界。严格模式对每个 `work.truncated=true` 的报告都要求样本。此时 `definitionFacts` 必须不完整，唯一的回退原因和冷检查原因都为 `observation-budget`，定义、重载与调用三张精确事实表必须为空。遍历未截断时禁止样本。标量定义内部的深度限制、声明或 LowIR 预算各自独立，不能用其回退替代前端遍历截断。模块报告、计划、诊断和依赖报告也禁止夹带样本。

* 根数按原声明数组计，最多保留末尾 16,384 个根。跳过数必须等于超出部分。保留的根和访问的直接调用各需占用遍历节点。节点用尽、实体或调用行用尽、跳过根三种原因至少一项成立，可以并存。达到数值上限本身不能证明还发生过一次被拒的插入。
* 工作量上限为 16,384 个遍历节点、256 个函数实体、512 个直接调用。每个实体有连续的从 1 开始的本地编号。函数位置依原实体顺序列出，允许跳过来自头文件的实体。调用点的 `selectedEntity` 可以指向该单元中未在主文件列表展示的实体，也可以为 `null`。不以函数名代替编号，不把不同单元的相同编号连接起来。
* 行、列是编译器按 `#line` 等指令得出的正整数坐标，范围为 `presumed-main-file`。宏和位置重映射可能令多个观察具有相同坐标，不能据此推断物理归属或去重。函数位置数不等于函数定义数，语义调用点数也不能代替完整调用图。

## 统计

在整图的 `units[].counts`、各产品的 `observations` 和两份报告的 `totals` 中按单元累加。样本本身不跨单元拼接。

| 字段 | 计数口径 |
| --- | --- |
| `primarySamples` | 携带样本的普通翻译单元 |
| `primaryRoots` | 保留根中具有主文件推定位置的根 |
| `primaryFunctionSites` | 样本中的函数实体位置 |
| `primaryCallSites` | 样本中有直接调用语义的 Call 表达式位置 |
| `primaryLinkedCalls`、`primaryUnlinkedCalls` | 联结到本地实体的调用数、选择编号为空的调用数，两项相加为调用位置数 |
| `primaryNodeLimits`、`primaryRowLimits` | 节点或行截断的单元数 |
| `primarySkippedUnits`、`primarySkippedRoots` | 跳过根的单元数和实际跳过的根数 |

候选 13 的 N2 专项采集使用编译器摘要 `caf02fe41a4e42cd0defef3ceeceb2d61ae1ae7d9e7a2504d8affaa833e8baf8`。离线测试读取原始报告副本，并在内存中构造对应的计划字段进行单元级核验。该测试不代替完整工程收据、产品调用轨迹或全量验收。

| 样例 | 函数位置 | 调用位置 | 联结 | 未联结 | 截断 |
| --- | ---: | ---: | ---: | ---: | --- |
| crowded | 2 | 3 | 2 | 1 | 实体行 |
| mapped | 2 | 3 | 2 | 1 | 实体行，含推定第 701 行 |
| many_calls | 2 | 512 | 512 | 0 | 调用行 |
| roots | 1 | 0 | 0 | 0 | 节点及跳过 37 个根 |
| included、direct、unsupported | 0 | 0 | 0 | 0 | 遍历完整，无样本 |

未设置 `S40BLOOD_PRIMARY` 时仍可运行合成负测。设置后传入包含以上七份 `.impact.json` 的专项采集目录。负测覆盖丢失样本、越界计数、整数与布尔混淆、错位回退、跨单元编号、重复函数行、模块夹带、检查计划不一致及伪造复用资格。汇总没有硬编码要求的样本总数。
