# S40header 的双仓输入清单和组件预算

## 交付进入值

[S40](s40header-inputs.md) 固定了编译 N2 和冷构建 X1 的两个原始动作集。[S40blood 的早期试算](s40header-entry.md)使用候选 12。正式进入值取自候选 13。下表各行独立计量，CXC 只算 N1 编译 N2，CX 只算 N2 冷构建 X1。CX 同源跨包编译的 25 个附加动作保留在清单内。

| 图 | 版本 | 编译动作 | 物理头与片段 | 头与动作配对 | 唯一字节 | 逻辑字节 | 重复逻辑字节 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CXC-N2 | S40 | 719 | 885 | 81,107 | 5,779,888 | 477,643,511 | 471,863,623 |
| CXC-N2 | S40blood | 722 | 890 | 83,014 | 5,811,322 | 492,753,619 | 486,942,297 |
| CX-X1 | S40 | 958 | 1,378 | 146,987 | 6,574,895 | 1,152,457,381 | 1,145,882,486 |
| CX-X1 | S40blood | 958 | 1,386 | 148,554 | 6,663,070 | 1,169,579,067 | 1,162,915,997 |

每张图按归档设备号与 inode 去重，保留原始路径拼写。一个头的逻辑字节按文件大小乘以不同消费者动作数计算，重复量扣掉一次文件大小。它衡量传递输入覆盖量。实际展开字节、读取次数、词元、直接边、内存和速度需要另外测量。

**预算未通过。** 对比 S40 的 89 个图内组件，37 个超额。CXC 有 24 项逻辑字节、3 项头数超额，CX 分别有 13 项和 2 项。两图最大的超额均在 `SDK/freestanding-headers`，分别为 7,489,259 和 8,327,026 字节。50 份说明分别关联 37 个超额组件和 13 个新增输入。说明不抵扣超额。

- CXC 增加的 3 个编译动作分别为 `sema/native_borrow_facts`、`sema/native_definition_facts`、`sema/native_observed_declarations`。三者增加 591 个头与动作配对，合计 3,363,626 逻辑字节。另外 719 个共有动作增加 11,746,482 逻辑字节。相对候选 12 退出的 4 个头输入单列在 `previous/headers.csv`。
- 相对 S40，CXC 有 14 个共有动作的主源摘要改变，CX 有 8 个。即使工作量不变，也保留每个动作的两份源摘要。CX 逻辑字节增加 17,121,686。
- 新增 SDK 公共头 `<version>` 属于 `SDK/freestanding-string`。它为检测独占创建能力的调用方提供 `__cpp_lib_ios_noreplace`，数值宏定义无需包含其他头。CXC 的 28 个和 CX 的 525 个动作将它列为输入。扇出不能证明每个消费者都查询了该宏。

## 从归档重建

在本仓根目录使用 Bash 和 Python 3.10 以上版本。令 `ROOT` 指向已发布的 S40blood 目录，`OUT` 指向尚未创建的绝对路径。约需 3 GiB 临时空间。本次的 CX 源和外部头沿用归档 12，工具逐路径核对与 13 编译记录中的长度、摘要相符的原件。脚本不执行编译器。

```bash
set -euo pipefail
ROOT=/absolute/path/to/S40blood
OUT=/absolute/path/to/new-header-run
DATA="$ROOT/头文件基线"
RAW="$ROOT/证据"
mkdir "$OUT"
mkdir "$OUT"/{s40,prior,notes,n13,stage13,source,external}
tar -xzf "$DATA/依赖表.tar.gz" -C "$OUT/s40"
tar -xzf "$DATA/两版对比.tar.gz" -C "$OUT/prior"
tar -xzf "$DATA/组件预算-13.tar.gz" -C "$OUT/notes"
tar -xzf "$RAW/CXC-13.tar.gz" -C "$OUT/n13"
tar -xzf "$RAW/CX-13.tar.gz" -C "$OUT/stage13"
tar -xzf "$RAW/CX-source-12.tar.gz" -C "$OUT/source"
tar -xzf "$RAW/external-12.tar.gz" -C "$OUT/external"

python3 -B tools/s40header_transition.py \
  --baseline "$OUT/s40/report" --prior "$OUT/prior" \
  --prior-sha256 cdb59c60f151e3ec6cdc272844ca071bc3f25b37e5bfbf653f3ce9087de97fa1 \
  --receipt "$OUT/n13/nativeblood13/receipt.json" \
  --receipt-sha256 ab462ce636caada85e35fd64d032ed2048c21edef1225cbb44486ef3e412ea93 \
  --compiler-sha256 caf02fe41a4e42cd0defef3ceeceb2d61ae1ae7d9e7a2504d8affaa833e8baf8 \
  --image-sha256 b304f94b613191c62351fc0a1e543ca0c6ddf7da3c72a11568a848d8fcf71e2b \
  --graph "$ROOT/整图.json" \
  --graph-sha256 b4b17698b7174e84c450675041b8f07f18a071d6f6c0f843a7bfb276ba12944d \
  --stage "$OUT/stage13" --cold "$OUT/stage13/cold13.json" --hot "$OUT/stage13/hot13.json" \
  --source "$OUT/source" --external "$OUT/external/include" --output "$OUT/report"
cmp "$OUT/report/summary.json" "$DATA/进入值-13.json"

rc=0
python3 -B tools/s40header_budget.py \
  --baseline "$OUT/s40/report" --entry "$OUT/report" \
  --entry-sha256 3eb2155a3813b300d9bb39310cc464eb518cf2b00aefa19a87b6269fc49eaa53 \
  --sdk "$OUT/n13/nativeblood13" --cxc-source "$OUT/n13/srcblood13" \
  --cx-source "$OUT/source" --external "$OUT/external/include" \
  --explanations "$OUT/notes/explanations.json" --output "$OUT/reviewed" || rc=$?
test "$rc" -eq 1
cmp "$OUT/reviewed/budget.json" "$OUT/notes/budget.json"
cmp "$OUT/reviewed/overruns.csv" "$DATA/预算超额-13.csv"
S40HEADER_TRANSITION="$OUT" python3 -B tests/s40header_transition_test.py -v
```

最后一段只针对已知超额的历史输入检验退出码 1。日常回归应直接返回预算工具的退出码。0 表示数值均在限额内且已提交所有需要的说明，1 表示超额或缺少必要说明，2 表示资料、字段、摘要或命令不合格。输出目录必须新建并位于输入目录之外。若另有 S40 原始联合归档，可为清单命令加 `--raw` 重新关联联合收据。即使省略该项，S40 清单摘要、联合收据摘要和各表摘要仍固定。

## 更新候选与核查增减

后续候选的 `--prior` 使用候选 13 的 `report` 目录，默认摘要就是上面 `--entry-sha256` 的值。另行选择先前版本时须提供独立留存的 `--prior-sha256`。更新本次自举收据、编译器、冷/热 CX 图和可执行文件的可信摘要及对应目录。在独立记录本次清单摘要后，向预算工具传入该摘要和本次归档。S40 的原始基准由工具固定，前一版仅作变化解释。

1. `report/summary.json` 使用 `cx.s40header-entry.v1`。其中 `entry` 绑定七张输入表，`comparison` 和 `prior.comparison` 分别绑定相对 S40 和前一版的比较表。两代自举动作均须匹配自己的 Make 清单和原件。CX 的冷编译、热复用、计划、缓存记录、源和产物必须一一对齐。缺失档案、别名冲突或库版本不符即拒绝。
2. 两张图各自对动作名取并集。对查找路径的消费者位图按新顺序重新编号，保留已打开和未打开的候选。共有动作改变主源路径即拒绝。新增或退出动作缺席侧的原始量留空，完整成本计入增减。`tus.csv` 和 `membership.csv` 分别给出并集和增删清单，`action-components.csv` 分别列出共有动作差额、退出动作成本、新增动作成本。每一项都与按物理头汇总的组件增减核对。
3. `reviewed/gate.json` 使用 `cx.s40header-component-gate.v1`，关联清单、上版、`action-identities.csv`、需说明的公共路径及 `budget.json`。后者关联 `components.csv`、`changes.csv`、`overruns.csv` 和说明。新增组件从零计，两个限额独立，组件之间不抵扣。原件检查覆盖物理头的所有拼写。
4. 首次不传 `--explanations` 取得 `template.json`。只填写各项 `note`，再向新的输出目录重跑预算。未提交说明的项目即使数值在限额内也会在门禁中标为 `missing-review`。超额时优先标为 `exceeded`。陈旧、不完整或增加豁免字段的说明会在发布报告前被拒绝。

## 公共头责任与边界

每个新增物理头和片段都须给出源码中存在的符号、具体职责、至少一个真实消费者及其使用情景、必要依赖与理由。超额组件还须列出主要贡献文件、符号和实测超额。SDK、`source/include/` 和 `source/support/cx/` 作为保守审查范围收集新增公共拼写。既有文件增加公共别名、恢复前一版已删的公共名称也需要说明。此规则不推断这些路径已经承诺稳定 ABI。

公共范围内的 `dependencies` 必须逐一引用字面包含名并给出理由。无包含项时引用自身符号，明确写出“无需包含”或“无直接包含”的原因。宏形式的未解析包含不能用作无依赖证明。无自身包含的实现片段须关联实际消费者内的外层源码或头文件及包含行号。该检查只绑定源码文字与输入集合，无法判定预处理分支、实际父子边、依赖最小性或自然语言说明的正确性。公共头独立可用性、实际包含图与性能仍须单独验证。
