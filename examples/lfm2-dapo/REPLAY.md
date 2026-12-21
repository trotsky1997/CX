# Multi-token DAPO restart audit / 多 token 训练与续训核验

Use one binary, GPU, driver, CUDA stack, verified model directory and dataset throughout a comparison. The runs below use the chat template, full categorical policy and a nonzero length penalty. A high generation limit alone gives no evidence of multi-token training. Check `multiTokenResponses`, `maxNonEosLength` and `scoredTokens` in the audit.

比较时固定程序、GPU、驱动、CUDA 库、已校验的模型目录和数据集。这里使用对话模板、全词表采样和长度惩罚。确认有多个内容 token 时请核对实际响应长度、排除 EOS 后的计数和参与反向传播的评分次数。

For a LoRA restart on a different operating system, start with the [offline transfer walkthrough](CROSS-REPLAY.md). It uses the same schedule and records the results of a two-way transfer.

如需在另一操作系统上继续 LoRA 训练，请先看[脱网迁移示例](CROSS-REPLAY.md)。该流程沿用本文的训练设置，并给出双向续训实测结果。

## Build once / 一次构建

Follow the [model and GPU setup](README.md) first. Work from the example directory. Set `LFM` to the executable listed under `outputs` by the build command. Make the CUDA, cuDNN and CXC runtime libraries discoverable to that executable. Capture the program's raw stderr so each trace line is a single JSON object.

先按 [README](README.md) 准备模型和 GPU 环境。在示例目录执行构建，将 `LFM` 设为构建输出 `outputs` 中的程序路径，确保程序能找到 CUDA、cuDNN 和 CXC 的运行库。直接保存训练程序的标准错误流，避免将构建进度混入 JSONL。

```bash
cx test --release --offline --cuda-arch 89 -j1
cx build --release --offline --cuda-arch 89 -j1 --json
"${CXC:-cxc}" -std=c++23 -O3 -ffp-contract=off tools/audit.cpp -o audit
export LFM=/path/to/lfm2-dapo
export MODEL=/path/to/verified/model
"$LFM" verify --model "$MODEL" --fp32 --json
"$LFM" verify --model "$MODEL" --json
```

`verify` compares the log probabilities of the five leading reference IDs for each of four initial prompts. It also checks valid-vocabulary probability mass and cached, teacher-forced and freshly computed scores at 20 prefixes. FP32 requires all 20 reference rankings and all greedy continuations. BF16 can reorder close scores. Its rank agreement is diagnostic.

`verify` 核对 4 个起始提示各 5 个参考 token 的对数概率，并在 20 个前缀上检查有效词表概率总量、缓存解码、教师强制评分和重新前向计算。FP32 要求全部参考排名和贪心预测一致。BF16 下排名接近时可能调换顺序，会单独报告。

## Compare two training schedules / 对比两条训练路径

Run the following Bash block with `mode=lora` for four batches split after batch one. Each batch retains eight responses, makes two passes and uses minibatches of 3, 3 and 2 responses. This produces six updates per batch. The full run uses `mode=full` for three batches, each with four retained responses and one optimizer update. Set `mode` once per invocation and use a fresh directory. Each full checkpoint is about 4.25 GB. Allow 13 GB of disk and ample free host RAM for the three full files and streaming.

用 `mode=lora` 运行 4 批，第一批后重启。每批保留 8 条响应，训练两轮，每轮按 3、3、2 条分组更新，共 6 次更新。改为 `mode=full` 后，全参数训练 3 批，每批保留 4 条响应并更新一次。每次运行选择一个模式和新目录。全参数路径写入 3 个约 4.25 GB 的文件，预留至少 13 GB 磁盘和足够的主机内存。

```bash
set -eu
mode=lora
dir=$(mktemp -d)
echo "$dir"
shared=(--model "$MODEL" --data data/math.jsonl --mode "$mode" --group-size 4
        --max-new-tokens 8 --overlong-buffer 6 --temperature 1.8
        --max-attempts 48 --warmup 2 --seed 42 --json)
if [ "$mode" = full ]
then
    tuning=(--groups 1 --epochs 1 --minibatch 4 --lr 0.0000001
            --weight-decay 0 --save-every 3 --offload)
    steps=3
else
    tuning=(--groups 2 --epochs 2 --minibatch 3 --lr 0.000002 --save-every 2)
    steps=4
fi
train() {
    "$LFM" train "${shared[@]}" "${tuning[@]}" "$@"
}
train --steps "$steps" --out "$dir/continuous" \
    >"$dir/continuous.json" 2>"$dir/continuous.jsonl"
train --steps 1 --out "$dir/restart" \
    >"$dir/prefix.json" 2>"$dir/restart.jsonl"
train --steps "$((steps - 1))" --out "$dir/restart" \
    --resume "$dir/restart/step-00000001.safetensors" \
    >"$dir/suffix.json" 2>>"$dir/restart.jsonl"
last=$(printf 'step-%08d.safetensors' "$steps")
./audit --model "$MODEL" --checkpoint "$dir/continuous/$last" \
    --compare "$dir/restart/$last" --trace "$dir/continuous.jsonl" \
    --compare-trace "$dir/restart.jsonl" --exact --json
for file in "$dir"/continuous/*.safetensors
do
    cmp "$file" "$dir/restart/$(basename "$file")"
done
```

## Read the evidence / 解读证据

- `sampledTokens` includes rejected groups. `tokens` counts the retained actions once, including any EOS. `nonEosTokens` excludes EOS. `multiTokenResponses` counts retained sequences with at least two non-EOS tokens. `scoredTokens` must equal retained tokens times epochs.
- `rolloutFingerprint` covers dataset row numbers, sampled token IDs, FP32 behavior log probabilities and rewards, including rejected groups. It is a compact FNV-1a diagnostic. The audit also compares every tuned FP32 element, both moment tensors and the metadata including the RNG state.
- `maxPreUpdateLogpDifference` measures cached sampling versus teacher forcing on the first minibatch before the first update in each batch. Later minibatches use changed weights. `preUpdateClipped` counts clipping there. The DAPO objective retains the original behavior log probabilities.
- `weightsVsBase` measures full weights against the supplied BF16 base promoted to FP32. `adapterBVsZero` measures LoRA B against its zero initialization. A starts randomly. Both A and B participate in the exact comparison. For full training, `vocabularyPadding` measures the tail of the shared embedding separately. Masked rows should have zero moments. AdamW decay can still change weights when enabled.
- `--exact` with both traces requires matching metadata, tensors and every batch field except wall times and checkpoint paths. `firstDifferentBatch` is one-based or zero when equal. Status 1 reports a difference. Status 2 reports invalid input, including an incomplete or inconsistent trace.

`sampledTokens` 包含筛掉的候选组。`tokens` 计入保留响应的 EOS，`nonEosTokens` 扣除 EOS，`multiTokenResponses` 要求至少两个非 EOS token。`scoredTokens` 应为保留动作数乘以训练轮数。指纹还记录被筛掉的候选，便于追踪采样分歧。每批的首个小批次在更新前比较缓存解码与教师强制评分，目标函数始终使用采样时保存的原始对数概率。

`--exact` 同时给出两份日志时会逐批检查除耗时和保存路径外的字段，并比较所有可训练权重、两组 Adam 状态及含随机数状态的元数据。全参数模式还对比 BF16 基座，LoRA 另统计 B 相对零初值的变化，A、B 都参与精确对比。全参数训练还单独检查共享嵌入中的补齐行。对应的 Adam 状态应为零，开启权重衰减时补齐行的权重仍可能改变。`firstDifferentBatch` 从 1 计数，0 表示一致。差异退出码为 1，输入不完整或记录矛盾时为 2。

A failure to collect enough mixed groups stops that batch before its first update. Keep the failure record. Report held-out evaluation independently of retained-group accuracy. Exact restart on one stack establishes reproducibility for that setup. It gives no cross-device or task-quality guarantee.

采样预算不足时，本批会在首次参数更新前终止，请保留失败记录。用独立评估集衡量任务表现。单一环境内的续训一致性无法保证跨设备一致或模型质量提高。

## Read one checkpoint on both hosts / 跨系统只读前向对照

For each mode, use the Linux restart checkpoint from the block above. Keep it unchanged. Save the SHA-256 digest and copy the file to the Windows test directory on a separate path. Verify the same base model and tokenizer on both hosts. This test uses greedy inference and does not update the optimizer.

每种模式都保留 Linux 续训终态的原文件，另外复制一份到 Windows 的测试目录。两端校验相同的基座、分词器和检查点。此项使用贪心解码，只做前向对照。

```bash
ck="$dir/restart/$last"
sha256sum "$ck"
"$LFM" generate --model "$MODEL" --checkpoint "$ck" --plain --prompt '1+1=' --max-new-tokens 8 --json
"$LFM" generate --model "$MODEL" --checkpoint "$ck" --prompt 'Compute 82 - 99. Return only the signed integer.' --max-new-tokens 8 --json
"$LFM" evaluate --model "$MODEL" --checkpoint "$ck" --data data/eval.jsonl --max-new-tokens 8 --json
```

In the Windows example directory, set `$lfm`, `$model`, `$copy` and `$expected` to the native executable, local model directory, checkpoint copy and Linux digest.

在 Windows 示例目录中，依次将上述四个变量设为原生程序、本地模型目录、检查点副本和 Linux 输出的摘要。

```powershell
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $copy).Hash -ne $expected) { throw "checkpoint digest" }
& $lfm generate --model $model --checkpoint $copy --plain --prompt '1+1=' --max-new-tokens 8 --json
& $lfm generate --model $model --checkpoint $copy --prompt 'Compute 82 - 99. Return only the signed integer.' --max-new-tokens 8 --json
& $lfm evaluate --model $model --checkpoint $copy --data data/eval.jsonl --max-new-tokens 8 --json
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $copy).Hash -ne $expected) { throw "checkpoint changed" }
```

Compare `promptTokens`, token IDs, stopping behavior and decoded text. Compare selected log probabilities only on the common action prefix. After a different token the decoders see different histories. Report any drift alongside the held-out counts. Successful forward reuse alone does not establish cross-host optimizer reproducibility.

逐项核对提示长度、生成的 token ID、停止条件和解码文本。若两端出现不同 token，从该位置开始就没有相同的动作序列，只比较一致前缀的所选 token 对数概率。记录数值偏差和评估结果。跨系统前向一致性不能单独证明跨系统续训一致。
