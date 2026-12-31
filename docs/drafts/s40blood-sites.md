# S40blood B1 / B2 · 按源文件查询函数与直接调用位置

[查询工具](../../tools/s40blood_sites.py) 帮助定位普通 Native 影响报告中仍能观察到的绑定与调用。适用于一次经过[全图核验](s40blood-graph.md)的 CX 冷、热构建归档。工具只读证据，不执行归档程序，也不写构建缓存。

**位置供开发者排查。** `#line` 可以改写诊断文件名和行号，多个位置还可能重合。观察不完整，缺少位置无法排除依赖。结果恒为 `scope=presumed-main-file`、`complete=false`、`reusable=false`、`skipChecks=false` 和 `skipTests=false`。它不授权复用、改变检查计划或选择测试。

## 日常查询

从 CX 仓库根目录使用 Python 3.11 或更新版本。准备相同归档的冷构建 JSON、DAG 和先前由 `s40blood_graph.py --require-primary` 产生的图摘要。保留核验当时记录的摘要文件 SHA-256 和原生驱动 SHA-256。

```sh
python3 -B tools/s40blood_sites.py \
  --graph "$GRAPH" --graph-sha256 "$GRAPH_SHA256" \
  --cold "$COLD" --dag "$DAG" --cxc-sha256 "$CXC_SHA256" \
  --source support/cx/analyzer/phi_edge_query.cpp --text
```

- `--source` 为项目根目录下的精确相对路径。同一路径在不同包中的动作分别输出。未知路径、绝对路径和包含 `..` 的选项会报错。
- `--function validate` 可单独使用或与路径组合。它匹配绑定名称和直接调用所选的目标名称。重载及同名函数分别保留。按名称查询没有结果时，`displayedUnits` 为 0。表外目标没有可查的名称。
- 省略 `--source` 会读取全图普通单元的影响报告。省略 `--text` 会向标准输出写入 `cx.s40blood-sites.v1` JSON，包含输入指纹、查询条件、统计和各动作的位置。先完成核验，再输出结果。

快速路径信任调用方独立保存的图摘要指纹。它核对摘要文件本身、驱动、冷构建字节、产物代号、动作顺序和源路径，再仅对所选动作重新读取影响报告。报告名必须属于同一代，大小和 SHA-256 必须匹配。解析的原始字节就是计算摘要所用的字节。工具按该动作的冷构建检查计划复查前端预算、实体、主文件位置、声明和降级观察，并核对图摘要中的计数。未选动作的产物、热构建、收据、对象和链接产物沿用已核验结果。此模式不会发现它们在上次核验之后发生的变化。

若缺少可靠的摘要指纹，请直接提供原始四项输入。工具会调用一次 `s40blood_graph.verify(require_primary=True)`，从内存中的核验结果选择动作。对来源不明的图摘要现算一个指纹不能证明其可信。

```sh
python3 -B tools/s40blood_sites.py \
  --cold "$COLD" --hot "$HOT" --receipt "$RECEIPT" --dag "$DAG" \
  --cxc-sha256 "$CXC_SHA256" --source support/cx/analyzer/phi_edge_query.cpp \
  --function validate
```

## 读位置

每条 `units` 记录保留动作标识、相对路径和源文件摘要。普通单元还保留影响报告摘要。状态为 `partial-sample` 时列出根、行和节点预算，`functions` 记录本次报告保留的主文件绑定。每条 `calls` 只表示该位置有直接调用。工具不从行号猜测调用者，也不把相同编号或同名函数跨动作拼接。

| 观察 | 可以读出的信息 |
| --- | --- |
| `target.functionSite` 有行列 | `selectedEntity` 在同一份报告的函数位置表里有绑定 |
| `target` 有值、`functionSite` 为空 | 能关联本次实体，可能来自头文件。实体的 `defined` 不说明定义所在文件 |
| `target.name` 为空 | 保留了实体编号，名称不可用 |
| `target` 为空 | 本次没有可关联的目标编号。实体缺席仍可能正常编译和链接 |
| `no-budget-sample` 或 `module` | 此普通单元未触发位置采样，或该动作是单独报告的模块。均不推断源码中没有函数或调用 |

## 定向复验

```sh
S40BLOOD_PRIMARY="$N2_PRIMARY_DIRECTORY" python3 -B tests/s40blood_sites_test.py -v
```

环境变量指向 CXC 的 `native_s40blood_primary_cli.py` 生成的目录。省略变量时只执行独立单元测试。候选 13 的 7 份实际影响报告覆盖主文件与头文件调用、逻辑行 701、表外目标、调用数与根数上限、完整样本及非预算回退。小型测试夹具另外覆盖同源多包的编号隔离、重合位置、未知名称、按路径少读文件、错代和错误指纹拒绝。

## 候选 13 的一次单源查询

使用 `--rebuild` 冷建后再热复用的图摘要（`explicitRebuild=true`），图文件 SHA-256 为 `b4b17698b7174e84c450675041b8f07f18a071d6f6c0f843a7bfb276ba12944d`，N2 驱动 SHA-256 为 `caf02fe41a4e42cd0defef3ceeceb2d61ae1ae7d9e7a2504d8affaa833e8baf8`。按上方相对路径查询 `phi_edge_query.cpp`，省略 `--text`。只重新读取一个单元的影响报告，其 SHA-256 为 `ec32c76012b4b560cf69459766a0d8012cb91ea905bf914be87d5eabb7a76d75`。源文件实际字节的 SHA-256 与图中记录的 `d95f01e8fc808daa258fc7866dfd36239786c5ffae8c145969ece4fbb0f94a5d` 相同。

该单元同时耗尽遍历和行数预算，报告保留 6 个主文件函数位置及 60 个直接调用位置。12 个调用能连到本次报告的实体，其余 48 个调用仍保留位置，目标未知。下表按目标汇总。

| 函数名 | 绑定行、列 | 关联调用位置数 |
| --- | --- | ---: |
| `natural` | 12、6 | 2 |
| `field` | 17、6 | 4 |
| `matches` | 21、6 | 4 |
| `validate` | 25、6 | 1 |
| `stage` | 43、7 | 1 |
| `phi_edge_query` | 62、6 | 0 |

源码第 63 行第 5 列的 `validate(request)` 调用选中了本次实体 4。这个绑定在第 25 行第 6 列，可以据此检查函数实现。表中最后一行的 0 仅表示此次样本没有关联到该函数的调用位置。
