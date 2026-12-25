# 固定场景从第一次反馈到完整验证

一次改动可以先回答某个函数有没有算对，再回答选定范围里的构建、检查和测试是否完整。`cx ci --feedback` 把两次结果放到同一份 `report.json` 里。早期结果给编辑器或终端使用。自动化以进程退出码和最终报告为准。

## 测量一次编辑

下面假定项目有导出 `add(int)` 的 `cost` 模块和一项测试。固定场景需要可用的沙箱。运行完整 CI 还需要当前版本 `cx fmt` 的格式化工具。

```bash
cx fmt
cx lock --dev --offline
cx evidence scenario pin price 'add(7)' --expect 9 --import cost --evaluation both --sandbox --offline --json
cx ci --feedback --scenario price --offline --sandbox --out ../price-ci --json
```

先用 `return x + 1`，固定场景会报告 8，与 9 不符。两条命令都会返回失败。把实现改成 `return x + 2` 后用新目录再次执行最后一行，例如 `--out ../price-fixed`。两次验证的 `contractId` 相同，源码变更会改变 `workspaceSha256`。具体例子见[完整测试](../tests/feedback.py)。

- 在 CI 入口启动单调时钟。`feedback.local.readyUs` 是读到第一份可核对的观察并检查输入后的微秒数。断言失败也有用。求值受阻时只有 `reasonUs` 和原因。标准错误提前通知调用方，标准输出仍是一份 JSON。
- `feedback.validation.elapsedUs` 包含局部重放、规划、格式检查、编译检查、构建、测试、约定的成本检查和同一场景的再次重放。指定 `--lint` 或冻结评审时，相应阶段也计入。一个任务测量一个配置、一个目标和一个固定场景，不能用主机运行替代另一个目标。
- 只有 `complete` 为真才报告 `finishedUs`。`failed` 可以表示完整验证重现了断言失败。`blocked`、`diverged`、`stale` 都不得作为缩短完整验证时间的样本。`required` 和 `missing` 帮助定位未执行的阶段，外层 `stages` 保存各阶段结果。
- 调用在编辑之后开始计时。程序启动、编辑器排队和输出渲染时间不在这一时钟内。引用的场景需要断言或编译期与运行期双求值。反馈模式要求 CI 包选择覆盖场景，目标和发布配置与固定场景一致。它对两次局部调用要求沙箱。`--sandbox` 还请求隔离普通测试。
- 首尾以及读到结果时重新检查工作区内容、调用约定、引用包和固定输入。过期结果不授予成功。两次观察值或程序标识不一致时另记 `disagreements`。若有人能在两次检查之间改动又恢复全部输入，这组检查无法单独证明中途从未读过别的内容。正式比较应在隔离、不可并发改写的检出目录中进行。

## 交接一次失败

在产生失败的项目中显式选择那次观察。独立检出目录中的接收人核对摘要再导入。运行场景会执行项目代码，务必确认项目与证据来源。证据包可包含表达式和观察值，分享前先检查内容。`feedback` 部分只记录摘要、阶段和计数。

```bash
cx evidence scenario export price --evidence --at 1 --out ../price.json --json
# 到另一个相同目标的检出目录
cx evidence scenario import ../price.json --sha256 "$PACKET_SHA256" --json
cx ci --offline --sandbox --feedback --scenario price --out ../review/receiver --json
```

将交接清单存为 `../review/batch.json`。用证据包里的 `id` 替换占位符，用接收方 `report.json` 原始字节的 SHA-256 填写 `sha256`。两者不同。示例的第二项表示尚未收回报告的设备任务。

```json
{
  "format": "cx.feedback-batch/1",
  "failures": [
    {
      "kind": "state",
      "id": "<first-packet-id>",
      "origin": "worker-a",
      "runner": "worker-b",
      "report": "receiver/report.json",
      "sha256": "<receiver-report-sha256>",
      "recoveryActions": 0,
      "wrongConclusions": 0
    },
    {
      "kind": "device",
      "id": "<second-packet-id>",
      "origin": "worker-a"
    }
  ]
}
```

```bash
cx ci --feedback-summary ../review/batch.json --json
```

输出 `cx.feedback-summary/1`，包含 `total` 和按纯计算、可恢复状态、设备依赖分组的 `byKind.pure`、`byKind.state`、`byKind.device`。最多 4096 个不同交接标识。报告路径相对清单目录，拒绝越界路径。调用方应保留完整交接清单，避免只上报成功的样本。

| 指标 | 口径 |
| --- | --- |
| `independentRate` | 已复现的失败数除以全部交接失败数。缺报告、同一执行方或修复后通过都不计入分子。空分组返回 `null`。 |
| `manualRecoveryActions` | 额外重启、打开文件、调视口和恢复参数等实际观察到的操作数。 |
| `wrongConclusions` | 人工或外部复核确认的错误结论，包括过期展示、错误复用、漏跑却报告通过。 |
| `preventedStale` 与 `disagreements` | CX 主动发现的过期或不一致次数，和已经发生的错误结论分开。 |

两项外部观测一起填写或都省略。任一交接缺这组计数时，对应汇总为 `null`。不会把未知当零。复现要求接收方两次观察都重现原失败，而且使用一致的程序标识。接收方标识由调用方声明。内容摘要只能绑定文件，不能独立证明谁执行了任务或两方确实在两台机器上。

## 维护者如何复查

```bash
python3 tests/feedback.py --cx /path/to/cx --validate
python3 tests/feedback_formal.py --cx /path/to/cx --lean /path/to/lean
```

第一项使用两个同机检出目录，复测输入变更、失败、修复、报告丢失和证据矛盾。`--validate` 使用 Python 的 jsonschema 检查[机器响应格式](../schema/automation.schema.json)。第二项用 Lean 4 检查[九个定理](../formal/build/Feedback.lean)，只允许既定的 Lean 基础公理，再将 64 种验证状态与 8 种复现条件逐项对照[生产判定代码](../src/feedback_policy.hpp)。也可以给维护者的 CMake 配置传 `-DCX_LEAN=/path/to/lean`。

证明覆盖布尔条件下的判定、时间顺序和分母规则。它依赖计时、输入采集和结果来源正确。一次定理检查不能给出某台机器的实际性能。
