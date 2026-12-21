# Move a LoRA training run between Linux and Windows / 跨系统继续 LoRA 训练

Use the same checkout, dataset, GPU and pinned model on both sides. Run the commands from `examples/lfm2-dapo`. The Linux path below also works in WSL. Both sides run native C++ and CUDA programs. Work on a local filesystem with hard links for each output directory. Transfer only a **training checkpoint and its first log record**. An export lacks AdamW moments and the sampler state.

两端使用同一版源码、数据集、GPU 和模型快照，在 `examples/lfm2-dapo` 目录执行。Linux 侧可以使用 WSL。两边各自运行原生 C++ 和 CUDA 程序。输出目录使用支持硬链接的本地文件系统。传递**训练检查点和首批日志**。导出的推理权重缺少 AdamW 状态和采样器状态，无法续训。

## Use local weights offline / 脱网使用本地权重

The [download instructions](README.md#obtain-and-verify-the-model) pin [LiquidAI/LFM2.5-350M at 9921cd4](https://huggingface.co/LiquidAI/LFM2.5-350M/tree/9921cd4d82c0e3986887aa4b376f9446729ef8a3). Review the license at that revision. If preparing an offline host, stage the CX SDK, CUDA, cuDNN, a suitable host compiler and all five files from [model.sha256](model.sha256) in advance. Point `--model` at the directory containing `model.safetensors` and the tokenizer files. Its absolute path can differ across hosts. The revision recorded in a checkpoint does not hash your local files. Run the digest check on **each host**. CX's `--offline` applies to the build. The trainer reads local files directly.

模型来源是 [LiquidAI/LFM2.5-350M 固定版本](https://huggingface.co/LiquidAI/LFM2.5-350M/tree/9921cd4d82c0e3986887aa4b376f9446729ef8a3)。先阅读该版本许可。脱网环境中，提前按 [下载说明](README.md#obtain-and-verify-the-model) 准备 [清单](model.sha256) 中的五个文件，以及 CX SDK、CUDA、cuDNN 和兼容的宿主编译器。`--model` 填写存放 `model.safetensors` 和分词器文件的目录。两端绝对路径可以不同。检查点记录的版本号不能替代本地文件摘要校验。两端都要核对摘要。CX 构建启用 `--offline`，训练器直接读取本地文件。

### Linux / WSL

Adjust paths and GPU architecture. This example uses `jq` to extract the executable path. Keep the variables from this shell for the Linux steps below. Follow [REPLAY.md](REPLAY.md) with `mode=lora` immediately after this block, including the local restart comparison.

按实际安装位置和 GPU 架构修改变量。这里用 `jq` 提取程序路径。保留当前终端的变量。运行下列命令后，在同一终端按 [REPLAY.md](REPLAY.md) 中的 `mode=lora` 完成两条训练路径和本地核验。

```bash
set -eu
export CUDA_HOME=/opt/cuda CUDNN_ROOT=/opt/cudnn CX_CUDA_SDK=1
export CX_CXC=/opt/cx/lib/cxc/bin/cxc
export PATH="/opt/cx/bin:$CUDA_HOME/bin:$PATH"
export LD_LIBRARY_PATH="$(dirname "$CX_CXC")/../lib64:$CUDA_HOME/lib64:$CUDNN_ROOT/lib:$CUDNN_ROOT/lib64:${LD_LIBRARY_PATH:-}"
MODEL=$(realpath /models/LFM2.5-350M)
manifest="$PWD/model.sha256"
(cd "$MODEL" && sha256sum --check "$manifest")
cx test --release --offline --cuda-arch 89 -j1
build=$(cx build --release --offline --cuda-arch 89 -j1 --json)
LFM=$(printf '%s\n' "$build" | jq -er '.outputs["lfm2-dapo"]')
"$CX_CXC" -std=c++23 -O3 -ffp-contract=off tools/audit.cpp -o audit
"$LFM" inspect --model "$MODEL" --verify-weights --json
"$LFM" verify --model "$MODEL" --fp32 --json
```

After completing the Linux comparison, export the first log line and print all three checkpoint digests. Preserve the original files. The first line is the entire one-batch prefix.

Linux 端对比完成后提取第一批日志，并输出三个检查点的摘要。保留原文件。第一行就是完整的首批记录。

```bash
head -n 1 "$dir/restart.jsonl" >"$dir/prefix.jsonl"
sha256sum "$dir/restart/step-00000001.safetensors" "$dir/prefix.jsonl"
sha256sum "$dir"/continuous/*.safetensors
```

### Windows x64 / PowerShell

Edit the installation paths for your CX SDK and native Clang CUDA toolchain. Keep this shell open. The temporary directory below is local to this run. Use a supported GPU architecture on both hosts.

修改 CX SDK 和原生 Clang CUDA 工具链安装位置。保留此终端。以下命令会为本轮运行创建独立临时目录。两端均需使用 GPU 支持的架构。

```powershell
$ErrorActionPreference = 'Stop'
$sdk = 'C:\CX'
$env:CX_CUDA_SDK = '1'
$env:CUDA_PATH = 'C:\GPU\CUDA'
$env:CUDNN_ROOT = 'C:\GPU\cuDNN'
$env:CX_CUDA_CLANG = 'C:\msys64\ucrt64\bin\clang++.exe'
$env:CX_CXC = "$sdk\lib\cxc\bin\cxc.exe"
$cuda = $env:CUDA_PATH
$dnn = $env:CUDNN_ROOT
$env:Path = "$sdk\bin;$(Split-Path $env:CX_CUDA_CLANG);$sdk\lib\cxc\bin;$cuda\bin\x64;$cuda\bin;$dnn\bin\x64;$dnn\bin;$env:Path"
$model = (Resolve-Path -LiteralPath 'D:\models\LFM2.5-350M').Path
foreach ($line in Get-Content -LiteralPath model.sha256) {
    $hash, $name = $line -split '\s+', 2
    $item = Join-Path $model $name
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $item).Hash -ne $hash) { throw $name }
}
cx test --release --offline --cuda-arch 89 -j1
if ($LASTEXITCODE) { throw 'cx test failed' }
$build = cx build --release --offline --cuda-arch 89 -j1 --json | Out-String
if ($LASTEXITCODE) { throw 'cx build failed' }
$lfm = ($build | ConvertFrom-Json).outputs.'lfm2-dapo'
$dir = Join-Path $env:TEMP ('lfm2-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $dir
$dir
$audit = "$dir\audit.exe"
& $env:CX_CXC -std=c++23 -O3 -ffp-contract=off tools/audit.cpp -o $audit
if ($LASTEXITCODE) { throw 'auditor build failed' }
& $lfm inspect --model $model --verify-weights --json
if ($LASTEXITCODE) { throw 'model rejected' }
& $lfm verify --model $model --fp32 --json
if ($LASTEXITCODE) { throw 'reference check failed' }
```

Run a continuous four-batch reference and a local 1 + 3 restart. Launch the executable directly to keep the JSONL trace separate from build output. Redirect both native streams with PowerShell's process API, including on Windows PowerShell 5.1.

先跑四批连续训练，再在首批后重启并追加三批。直接启动程序，用 PowerShell 的进程接口分别捕获原始 JSON 和 JSONL，避免混入构建进度。

```powershell
function Invoke-LfmTraining {
    param([string]$Log, [string]$Target, [int]$Steps, [string]$From = '')
    $arguments = @('train','--model',$model,'--data','data/math.jsonl','--mode','lora',
        '--groups','2','--group-size','4','--epochs','2','--minibatch','3',
        '--max-new-tokens','8','--overlong-buffer','6','--temperature','1.8',
        '--max-attempts','48','--lr','0.000002','--warmup','2','--seed','42',
        '--save-every','2','--json','--out',"$dir\$Target",'--steps',"$Steps")
    if ($From) { $arguments += @('--resume',$From) }
    $quoted = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
    $options = @{
        FilePath = $lfm
        ArgumentList = $quoted
        WorkingDirectory = (Get-Location).Path
        RedirectStandardOutput = "$dir\$Log.json"
        RedirectStandardError = "$dir\$Log.jsonl"
        WindowStyle = 'Hidden'
        Wait = $true
        PassThru = $true
    }
    $run = Start-Process @options
    if ($run.ExitCode) {
        Get-Content -LiteralPath "$dir\$Log.json"
        throw "training failed at $Log"
    }
}
function Compare-LfmRestart {
    param([string]$Target,[string]$Prefix,[string]$Suffix)
    $combined = [IO.File]::ReadAllText($Prefix) + [IO.File]::ReadAllText($Suffix)
    [IO.File]::WriteAllText("$dir\$Target-complete.jsonl",$combined,[Text.UTF8Encoding]::new($false))
    $last = 'step-00000004.safetensors'
    & $audit --model $model --checkpoint "$dir\continuous\$last" --compare "$dir\$Target\$last" `
        --trace "$dir\continuous.jsonl" --compare-trace "$dir\$Target-complete.jsonl" --exact --json
    if ($LASTEXITCODE) { throw "audit failed at $Target" }
    foreach ($n in '00000002','00000004') {
        $file = "step-$n.safetensors"
        $expected = (Get-FileHash -Algorithm SHA256 -LiteralPath "$dir\continuous\$file").Hash
        $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath "$dir\$Target\$file").Hash
        if ($actual -ne $expected) { throw "checkpoint differs at $n" }
        "$n $actual"
    }
}
Invoke-LfmTraining continuous continuous 4
Invoke-LfmTraining prefix restart 1
$first = "$dir\restart\step-00000001.safetensors"
Invoke-LfmTraining suffix restart 3 $first
Compare-LfmRestart restart "$dir\prefix.jsonl" "$dir\suffix.jsonl"
Get-FileHash -Algorithm SHA256 -LiteralPath $first,"$dir\prefix.jsonl" | Format-List
```

## Switch hosts / 双向交换检查点

For each direction, copy the source run's `restart/step-00000001.safetensors` and `prefix.jsonl` into a fresh transfer directory on the destination. Copy as binary files and use the two digests printed on the source. Do not edit newlines. The examples compare the imported prefix to a fresh local one before continuing. In each direction, compare the resulting batch 2 and 4 digests with those on the source too.

每个方向都把来源端的 `restart/step-00000001.safetensors` 和 `prefix.jsonl` 按二进制复制到目标端的新目录，填入来源端打印的两个摘要。不要改写换行。续训前，先将导入的首批检查点与本地独立训练的首批检查点对比。完成后，两端再互相核对第 2 批和第 4 批摘要。

### Linux → Windows

```powershell
$source = 'D:\transfer\linux'
$copy = "$source\step-00000001.safetensors"
$record = "$source\prefix.jsonl"
$expected = '<Linux SHA256 of the checkpoint>'
$traceHash = '<Linux SHA256 of prefix.jsonl>'
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $copy).Hash -ne $expected) { throw 'checkpoint' }
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $record).Hash -ne $traceHash) { throw 'trace' }
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $first).Hash -ne $expected) { throw 'prefix differs' }
Invoke-LfmTraining from-linux from-linux 3 $copy
Compare-LfmRestart from-linux $record "$dir\from-linux.jsonl"
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $copy).Hash -ne $expected) { throw 'input changed' }
```

### Windows → Linux

```bash
source_dir=/mnt/d/transfer/windows
copy="$source_dir/step-00000001.safetensors"
record="$source_dir/prefix.jsonl"
expected='<Windows SHA256 of the checkpoint>'
trace_hash='<Windows SHA256 of prefix.jsonl>'
printf '%s  %s\n' "$expected" "$copy" "$trace_hash" "$record" | sha256sum --check -
cmp "$dir/restart/step-00000001.safetensors" "$copy"
train --steps 3 --out "$dir/from-windows" --resume "$copy" \
    >"$dir/from-windows.json" 2>"$dir/from-windows.jsonl"
cat "$record" "$dir/from-windows.jsonl" >"$dir/merged.jsonl"
./audit --model "$MODEL" --checkpoint "$dir/continuous/$last" \
    --compare "$dir/from-windows/$last" --trace "$dir/continuous.jsonl" \
    --compare-trace "$dir/merged.jsonl" --exact --json
for file in "$dir"/continuous/*.safetensors
do
    cmp "$file" "$dir/from-windows/$(basename "$file")"
    sha256sum "$file"
done
cmp "$dir/restart/step-00000001.safetensors" "$copy"
```

## Interpret a match / 判断复验结果

`--steps 3` adds three accepted batches to the saved one. With two epochs over minibatches of 3, 3 and 2, this takes the optimizer from 6 to 24 updates. The audit requires identical training settings, RNG state, all 1,499,136 parameters, both AdamW moments and every per-batch field except time and output path. The separate file comparisons include the serialized header.

`--steps 3` 在已保存的一批上追加三批。每批训练两轮，按 3、3、2 条响应更新，优化器累计更新从 6 次变为 24 次。核验器比较训练配置、随机数状态、全部 1,499,136 个参数、两组 AdamW 状态，以及除耗时和输出路径外的逐批字段。另行比较的文件摘要还覆盖序列化文件头。

An RTX 4050 Laptop GPU with CUDA 13.3 on Linux in WSL and CUDA 13.1 on native Windows, both with cuDNN 9.29, produced identical results on all six paths. There were two continuous runs, two same-host restarts and two cross-host restarts. These digests describe that measurement only.

实测使用一块 RTX 4050 Laptop GPU，WSL 内 Linux 使用 CUDA 13.3，原生 Windows 使用 CUDA 13.1，均使用 cuDNN 9.29。两条连续训练、两条本机重启、两条跨系统重启的结果相同。下表是该次实测摘要，其他设备和版本可能得到不同数值。

| Batch / 批次 | Optimizer updates / 更新次数 | SHA-256 |
| --- | ---: | --- |
| 1 | 6 | `60aefc0ca9f2fd29ee5f369272c48156d3b0bf002f689e8e3d02338fcd88ebac` |
| 2 | 12 | `c6a3d43f9e016f92fc2a3377f7a272ef92cc71802b50385f02292ca69174a2bf` |
| 4 | 24 | `c2f9d64411b40855534dc3e556dd58bdd2c8d38e5492b52ca83f4aad634e2e42` |

A separate run with pool counters reproduced the batch 2 and 4 digests on both hosts. CUDA's default pool peaked at 844,533,440 bytes in use and 872,415,232 reserved. An independent three-update full training run with CPU offload under Linux used a different batch size and reached 609,283,768 and 637,534,208 bytes respectively. These figures describe this pool only. They cannot predict the full device footprint or rank the two methods.

补测的两端 LoRA 都复现了第二批和第四批的摘要。CUDA 默认内存池的在用峰值为 844,533,440 字节，保留峰值为 872,415,232 字节。Linux 全参数训练另跑了三次更新，启用主机卸载，批量设置也不同，分别为 609,283,768 和 637,534,208 字节。统计范围只含这个池，无法据此推断整卡占用或比较两种训练方法的显存需求。

Of 938 sampled tokens, filtering retained 100 actions, including 71 non-EOS tokens. Fourteen responses contained at least two non-EOS tokens. Both epochs together scored 200 actions. The four held-out questions gave **2/4 both before and after training**. These runs check the mechanics of training and transfer. They establish no quality gain. Only LoRA crossed hosts during optimization. The separate [full-parameter comparison](REPLAY.md) covers Linux restart and read-only Windows inference.

共采样 938 个 token，保留 100 个动作，其中 71 个为非 EOS token。14 条响应包含至少两个非 EOS token。两个训练轮次合计评分 200 次。四题独立评估中，**基座和训练后模型都是 2/4**。这些结果用于核验训练和迁移流程，无法据此断言质量提升。跨系统续训仅实测了 LoRA。[全参数对照](REPLAY.md) 只覆盖 Linux 本机续训和 Windows 只读前向。

```bash
"$LFM" evaluate --model "$MODEL" --data data/eval.jsonl --max-new-tokens 8 --json
"$LFM" evaluate --model "$MODEL" --data data/eval.jsonl --max-new-tokens 8 \
    --checkpoint "$dir/from-windows/$last" --json
```

```powershell
& $lfm evaluate --model $model --data data/eval.jsonl --max-new-tokens 8 --json
& $lfm evaluate --model $model --data data/eval.jsonl --max-new-tokens 8 --checkpoint "$dir\from-linux\step-00000004.safetensors" --json
```

## Where drift came from / 如何定位数值分歧

With one optimizer update and zero decay, B starts at zero and the first A gradient is zero. A then records the initialization unchanged. The old builds produced different A values in 606,207 of 606,208 positions for seed 42. The trainer now maps each `mt19937_64` word to a single binary32 value with explicit rounding. After that fix all moments matched but 85,024 B values still differed. Explicit CUDA rounding for the square root and division aligned the first update. Rounding the increment before adding it to the parameter aligned later updates. The miniature gradient test checks both steps against a CPU reference without model downloads.

关闭权重衰减，只做一次更新。由于 B 初值为零，首步 A 的梯度为零，此时 A 直接反映初始值。旧构建在种子 42 下的 606,208 个 A 值中有 606,207 个不同。新版将每个 `mt19937_64` 输出按明确的舍入规则映射为单精度数。修正后两组矩完全一致，仍有 85,024 个 B 值不同。显式规定 CUDA 开方和除法的舍入后首步对齐。先舍入参数增量再相加，后续更新也对齐。小网络梯度测试用 CPU 标量参考值分别检查两步，无需下载模型。

A previous Windows checkpoint still loaded on both updated builds. The next batch matched between those two builds and differed from continuing with the original Windows executable. Keep the original binary and libraries to reproduce an older run. The model revision, dataset and sampler settings alone cannot pin floating-point behavior.

旧版 Windows 检查点可以在两个新版程序上继续训练。实测下一批在两端新版间一致，与旧版 Windows 继续训练的结果存在差异。复现历史轨迹应保留当时的程序和库。仅固定模型版本、数据集和采样设置无法锁定浮点行为。

### Isolate the first update / 单独核对第一次更新

Run the following optional probe after the main comparison. It draws one mixed group, uses a single minibatch and disables decay. On the measured stack, both files had SHA-256 `ef48d91bafa0bcf163727b677223ea5f68b2ff89be2f324385ce499b52b59c57`. This probe isolates an initial update. Always verify the longer run too.

完成主对照后，可以额外运行以下实验。它只收集一组有对有错的响应，用一个小批次更新，关闭权重衰减。上面两套环境得到的文件摘要均为 `ef48d91bafa0bcf163727b677223ea5f68b2ff89be2f324385ce499b52b59c57`。首步对齐后仍需核对后续多次更新。

```bash
"$LFM" train --model "$MODEL" --data data/math.jsonl --groups 1 --group-size 4 \
    --epochs 1 --minibatch 4 --max-new-tokens 8 --overlong-buffer 6 --temperature 1.8 \
    --max-attempts 48 --lr 0.000002 --weight-decay 0 --steps 1 --seed 42 --json --out "$dir/probe"
sha256sum "$dir/probe/step-00000001.safetensors"
```

```powershell
$probe = @('train','--model',$model,'--data','data/math.jsonl','--groups','1','--group-size','4',
    '--epochs','1','--minibatch','4','--max-new-tokens','8','--overlong-buffer','6','--temperature','1.8',
    '--max-attempts','48','--lr','0.000002','--weight-decay','0','--steps','1','--seed','42','--json',
    '--out',"$dir\probe")
& $lfm @probe
if ($LASTEXITCODE) { throw 'probe failed' }
Get-FileHash -Algorithm SHA256 -LiteralPath "$dir\probe\step-00000001.safetensors" | Format-List
```
