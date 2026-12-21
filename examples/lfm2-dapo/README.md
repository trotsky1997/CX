# LFM2.5-350M training with DAPO in C++ and CUDA

Train [LiquidAI/LFM2.5-350M](https://huggingface.co/LiquidAI/LFM2.5-350M) from its original BF16 safetensors. The program includes the byte-level tokenizer, hybrid convolution and attention model, reverse-mode differentiation, policy sampler, rewards, optimizer, checkpoints and evaluation. It uses CUDA C++, cuBLAS, cuDNN and the CXC SDK's `cx/json.hpp`. No Python, PyTorch, LibTorch or model conversion is required to build or run the trainer.

The default trains 1,499,136 rank-four LoRA parameters across 92 projection matrices. `--mode full` updates all 354,483,968 parameters, including the shared input and output embedding. The included arithmetic problems exercise the pipeline. Use a separate, sufficiently large training set and held-out problems for any claims about model quality.

## Prepare the toolkit

Run the commands in this directory in Bash on Linux x86-64 or WSL with an NVIDIA GPU, compute capability 8.0 or later and CUDA memory pools. Follow the [CX CUDA guide](https://trotsky1997.github.io/CX/guide/cuda/) to install the driver, CUDA Toolkit, compatible nvcc host compiler and cuDNN development libraries. CX and CXC supply the C++ host build and final link. The directory SDK mounts the extra GPU tools when `CX_CUDA_SDK=1` is set.

```bash
export CX_CUDA_SDK=1
export CUDA_HOME=/opt/cuda
export CUDNN_ROOT=/opt/cudnn
arch=89
cx cuda probe --cuda-arch "$arch" --cudnn --cublas --json
cx test --release --offline --cuda-arch "$arch"
cx build --release --offline --cuda-arch "$arch" --json
```

Choose the installed paths and GPU architecture. The test suite constructs a small network and checks gradients using central finite differences, all three memory layouts, causal scoring, branching generation and AdamW. A second numerical check uses the production optimizer with unequal response lengths, both clipping directions, non-unit temperature and a shared token count. It reconstructs one gradient per trainable tensor from a fresh optimizer, compares it to central differences and checks the two moments and clipped norm. The suite also covers rewards, categorical sampling and restart counters. The tests run without downloaded model files. Keep the same architecture option on subsequent commands. In a multi-GPU system, `CUDA_VISIBLE_DEVICES` can select one GPU.

### Windows x64

The experimental Windows backend uses the full CX SDK, MinGW Clang and the CUDA tools described in the [GPU guide](https://trotsky1997.github.io/CX/guide/cuda/). Run these PowerShell commands in this directory after adjusting the paths and GPU architecture.

```powershell
$env:CX_CUDA_SDK = '1'
$env:CUDA_PATH = 'C:\GPU\CUDA'
$env:CUDNN_ROOT = 'C:\GPU\cuDNN'
cx cuda info --cuda-arch 89 --cudnn --cublas --json
cx cuda probe --cuda-arch 89 --cudnn --cublas --json
cx test --release --offline --cuda-arch 89
cx build --release --offline --cuda-arch 89 --json
```

Run the same training commands below using `cx run --release --offline --cuda-arch 89 --` in place of the Bash `lfm` helper. Put each command on one line in PowerShell.

## Obtain and verify the model

Read the [LFM Open License](https://huggingface.co/LiquidAI/LFM2.5-350M/blob/main/LICENSE) before obtaining the model. The weights and NVIDIA libraries are external to the example. The commands pin one revision and verify the downloaded bytes against [model.sha256](model.sha256). Use a new directory for a new revision.

```bash
rev=9921cd4d82c0e3986887aa4b376f9446729ef8a3
mkdir model
for file in LICENSE config.json tokenizer_config.json tokenizer.json model.safetensors; do
  curl --fail --show-error --location --retry 3 \
    "https://huggingface.co/LiquidAI/LFM2.5-350M/resolve/$rev/$file" \
    --output "model/$file" || exit 1
done
(cd model && sha256sum --check ../model.sha256) || exit 1

lfm() {
  cx run --release --offline --cuda-arch "$arch" -- "$@"
}
lfm inspect --model model --verify-weights --json
lfm verify --model model --fp32 --json
lfm tokenize --model model --prompt '1+1=?' --json
lfm generate --model model --prompt 'What is 2 + 3? Give only the integer.' --max-new-tokens 8
```

`inspect` validates the architecture, all 148 tensor shapes, types, offsets and file extent. `--verify-weights` reads every value and rejects nonfinite weights. Use the SHA-256 check above for file identity. The loader accepts the pinned layout only. The built-in chat template handles one optional system turn and one user turn. `--plain` uses a raw continuation with a beginning-of-sequence token.

`verify` compares four prompts, including chat, against 20 reference prefixes from a CPU Transformers FP32 run on the pinned weights. It checks prompt IDs, first-token log probability, next-token prediction, cached decoding and teacher forcing. FP32 requires 20 matches. Mixed precision permits one different continuation and reports the count. On the tested RTX 4050 Laptop GPU the counts were 20/20 and 19/20 respectively. Numerical differences depend on hardware and libraries.

## Reproduce a short update and resume it

The first run samples a single digit for each raw arithmetic prefix. The second loads the checkpoint, restores the RNG and applies one more batch. Each accepted batch below has two optimizer updates. The default precision uses BF16 matrix inputs for the base projections with FP32 accumulation and FP32 adapter weights.

```bash
smoke=(--model model --data data/smoke.jsonl --plain --max-new-tokens 1
       --group-size 4 --epochs 2 --max-attempts 5 --seed 42 --lr 0.0001 --offload)
lfm train "${smoke[@]}" --steps 1 --out checkpoints/demo --json
lfm train "${smoke[@]}" --steps 1 --out checkpoints/demo \
  --resume checkpoints/demo/step-00000001.safetensors --json
lfm export --model model --offload \
  --checkpoint checkpoints/demo/step-00000002.safetensors \
  --output checkpoints/adapter.safetensors --json
lfm evaluate --model model --data data/eval.jsonl --offload \
  --checkpoint checkpoints/adapter.safetensors --max-new-tokens 12 --json
```

A checkpoint contains tuned weights, Adam first and second moments, step counters, RNG and training configuration. It is published atomically in a filesystem supporting hard links. Each saved step needs a unique path. Restart with the same tokenized dataset, reward, optimization and rollout settings. `--steps` counts additional accepted batches. `--save-every` uses the global batch number across restarts. Each command also saves its final batch. A run resumed after batch one with interval two saves batch two even if it will continue further. The export contains the tuned weights and metadata needed for this program's `generate` and `evaluate` commands. LoRA exports still need the original base model. There is no optimizer state in an export. The format is specific to this trainer.

## Train on problems with multi-token answers

```bash
lfm train --model model --data data/math.jsonl --out checkpoints/math \
  --steps 2 --groups 1 --group-size 4 --epochs 2 --minibatch 4 \
  --temperature 1.25 --max-new-tokens 8 --overlong-buffer 3 \
  --clip-low 0.20 --clip-high 0.28 --max-attempts 32 \
  --lr 0.000002 --warmup 2 --seed 42 --json
```

Supply one JSON object per line. `prompt` must be a nonempty string. `answer` is an integer or a string. Here is a single training row.

```json
{"prompt":"Solve 4x - 8 = 28. Give only the integer x.","answer":9}
```

The integer reward reads a signed decimal answer from the final line, a final `\boxed{…}` or a supported answer label. It ignores completed thinking spans. New runs use `integer/2`, which accepts indented labels, ignores earlier boxed guesses and rejects multiple boxes on the final line. Resuming an older unversioned integer run preserves `integer/1` for the rest of that run. The training result records the scorer. `--reward exact` compares the whole trimmed response with the trimmed reference. Select a reward that fits your dataset. In particular, do not treat the integer parser as a general math verifier.

The sampler follows [DAPO](https://arxiv.org/html/2503.14476v1). It samples the entire valid vocabulary of 64,402 tokens at the specified temperature, retaining the sampled action log probabilities. Sibling responses share a prompt's attention keys and values and restart from the same short convolution state. The optimizer uses the following rules.

- Retain a prompt group only when it has both successes and failures. Collect `--groups` such groups per batch. Exceeding `--max-attempts` aborts the batch before any update. If every response gets the same score, inspect the prompt template and reward or adjust the dataset and sampling temperature.
- Add a length penalty to +1 for success or −1 for failure. It falls linearly from zero to −1 across the last `--overlong-buffer` tokens. Zero disables the penalty. The maximum is a hard generation cap. The end token counts in the response length.
- Subtract the group mean reward, then divide by the sample standard deviation. Keep the advantages and old log probabilities fixed during all policy epochs.
- Minimize the negative clipped surrogate with asymmetric lower and upper bounds. Divide by the number of response tokens in the entire update. Prompt tokens carry no direct loss. Backpropagate through the whole network and clip the global gradient norm before AdamW.

[Replay multi-token batches and audit restarts](REPLAY.md) describes an end-to-end comparison for both LoRA and full-parameter training. To resume a LoRA run across operating systems, follow the [Linux and Windows walkthrough / 跨系统继续训练](CROSS-REPLAY.md). It covers offline setup, both transfer directions, measured digests and the limits of replay with older checkpoints.

Each batch writes a JSON record to stderr. `--json` emits a single result or error on stdout. Inspect `candidateGroups`, `skippedGroups`, `sampledTokens` and `tokens` to measure filtering. Accuracy is conditional on retained groups. Measure generalization separately with `evaluate`. `approxKl` is a diagnostic against the rollout policy. The loss has no reference-model KL penalty.

## Fit the model in memory

Use `train --json` to read `cudaPool.peakUsedBytes` and `cudaPool.peakReservedBytes`. These are high-water marks for live allocations and reserved storage in the CUDA default memory pool over this process. They exclude the driver context, other pools and allocations made outside that pool. See [CUDA memory pool attributes](https://docs.nvidia.com/cuda/cuda-runtime-api/cuda_runtime_api/group__CUDART__MEMORY__POOLS.html). The [cross-host replay](CROSS-REPLAY.md) gives a measured example and its limits.

| Setting | Effect |
| --- | --- |
| Default LoRA | Frozen base projections, rank-four FP32 adapters, FP32 activations |
| `--fp32` | Expand base weights to FP32 for closer comparison to the reference |
| `--host-optimizer` | Store Adam moments in RAM and process them on the GPU in bounded tiles |
| `--offload` | Transfer each dense base projection from RAM when needed. For full training, also stream dense gradients and optimizer state |
| `--mode full` | Use FP32 training for the entire network. Budget about 5.67 GB for parameters, gradients and moments before activations, CUDA libraries and temporary storage |

The following command checks full training on a small amount of data. Reserve at least 4.3 GB of disk per full checkpoint. Streaming reduces GPU memory usage and increases RAM use and transfer time.

```bash
lfm train --model model --mode full --offload --data data/smoke.jsonl \
  --plain --max-new-tokens 1 --group-size 4 --max-attempts 5 \
  --epochs 1 --steps 1 --lr 0.0000001 --weight-decay 0 \
  --out checkpoints/full --seed 42 --json
```

### Check every weight and both Adam moments after a restart

Continue the full run above once, then run two uninterrupted steps in a new directory. Allow another 13 GB for three checkpoints. The C++ auditor runs on the CPU and holds one tensor from each file at a time. Set `CXC` to the compiler inside your CX distribution if it is outside `PATH`.

```bash
full=(--model model --mode full --offload --data data/smoke.jsonl --plain
      --max-new-tokens 1 --group-size 4 --max-attempts 5 --epochs 1
      --lr 0.0000001 --weight-decay 0 --seed 42)
lfm train "${full[@]}" --steps 1 --out checkpoints/full \
  --resume checkpoints/full/step-00000001.safetensors --json
lfm train "${full[@]}" --steps 2 --out checkpoints/continuous --json
"${CXC:-cxc}" -std=c++23 -O3 -ffp-contract=off tools/audit.cpp -o checkpoints/audit
checkpoints/audit --model model --checkpoint checkpoints/full/step-00000002.safetensors \
  --compare checkpoints/continuous/step-00000002.safetensors --exact --json
```

`--exact` requires matching metadata and identical bit patterns for every FP32 element. A mismatch exits with status 1. An unreadable or invalid input exits with status 2. Omit `--compare` and `--exact` to measure the change relative to the BF16 base alone. The `differentElements` field counts elements whose bit patterns differ. The same tool also compares LoRA checkpoints and can check two complete JSONL batch traces. See [multi-token replay](REPLAY.md) for commands and metric definitions.

The embedding, normalization and convolution gradients have one writer per weight. Fixed reduction trees accumulate the norms used for clipping and reporting. Test reproducibility with the same binary, inputs, seed, GPU and library versions. Different CUDA stacks, precision settings and devices can still change the result. This two-step check measures restart behavior. Use a separate evaluation set to measure task quality.

The implementation is single-device. The default total context budget is 512 tokens, with a limit of 2,048. Attention training uses quadratic score storage. Reduce context or response length if memory is tight. No distributed training, PEFT conversion, tool use or general-purpose chat template interpreter is included. The generated Unicode character classes come from [Unicode 16.0](https://www.unicode.org/Public/16.0.0/ucd/) under [its license](UNICODE-LICENSE.txt).
