// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "checkpoint_metadata.hpp"
#include "network.hpp"
#include <charconv>
#include <set>

namespace dapo {
inline constexpr auto help = R"HELP(Train LiquidAI/LFM2.5-350M with CUDA C++, cuBLAS and cuDNN.

  lfm2-dapo inspect  --model DIR [--verify-weights]
  lfm2-dapo verify   --model DIR [--fp32] [--offload]
  lfm2-dapo tokenize --model DIR --prompt TEXT [--plain]
  lfm2-dapo generate --model DIR --prompt TEXT [--sample] [--checkpoint FILE]
  lfm2-dapo evaluate --model DIR --data FILE.jsonl [--checkpoint FILE]
  lfm2-dapo train    --model DIR --data FILE.jsonl --out DIR [--resume FILE]
  lfm2-dapo export   --model DIR --checkpoint FILE --output FILE.safetensors

Generation
  --system TEXT          Optional single system message
  --plain                Use a raw continuation instead of a chat prompt
  --sample               Sample during generation (evaluation is greedy)
  --seed N               Seed for initialization and sampling (42)
  --temperature X        Categorical distribution temperature (1)
  --max-new-tokens N     Maximum response length (32)
  --context N            Maximum total tokens per response (512, limit 2048)
  --offload              Stream layer projections from RAM (also full gradients)
  --fp32                 Use FP32 base projections for reference runs

Training
  --mode lora|full       Train all projection adapters or all parameters
  --host-optimizer       Keep AdamW moments on the host and update in GPU tiles
  --rank N --alpha X     LoRA rank and scaling numerator (4 and 8)
  --steps N              Additional accepted rollout batches (1)
  --groups N             Mixed-accuracy prompt groups per batch (1)
  --group-size N         Independent responses per prompt (4)
  --max-attempts N       Candidate groups per batch before failing (16)
  --epochs N             Policy passes on the frozen rollout data (2)
  --minibatch N          Responses per AdamW update (default all)
  --clip-low X           Lower clipping epsilon (0.20)
  --clip-high X          Upper clipping epsilon (0.28)
  --overlong-buffer N    Linear penalty interval (min(8, maximum / 4))
  --reward integer|exact Signed final integer or exact trimmed string
  --lr X --warmup N      Learning rate (0.0001) and warm-up in updates (0)
  --grad-clip X          Maximum global gradient norm (1)
  --weight-decay X       Decoupled AdamW weight decay (0.01)
  --save-every N         Global batch cadence (1, final is always saved)
  --tensor-training      Use native CX Tensor response loss and dlogp with CUDA backward
  --tensor-checkpoints   Also save native CX parameter/moment checkpoints at save cadence
  --tensor-bytes N       Native Tensor/checkpoint payload allowance (536870912)
  --json                 Write a structured result to stdout
)HELP";

struct Options {
    Setup setup;
    std::string command, prompt, system;
    fs::path model, data, out, checkpoint, resume, output;
    bool json = false, plain = false, sample = false, exact = false, verify = false;
    bool tensor_training = false, tensor_checkpoints = false;
    std::size_t tensor_bytes = 512u * 1024u * 1024u;
    IntegerReward integer_reward = IntegerReward::v2;
    int max_new = 32, steps = 1, groups = 1, group_size = 4, attempts = 16, epochs = 2,
        minibatch = 0;
    int buffer = -1, warmup = 0, save_every = 1;
    float temperature = 1, lr = .0001f, max_norm = 1, decay = .01f;
    double low = .2, high = .28;

    bool save_at(int batch, int last) const { return batch == last || batch % save_every == 0; }

    Options(int argc, char **argv) {
        require(argc >= 2, "expected a command");
        command = argv[1];
        bool train = command == "train", gen = command == "generate", eval = command == "evaluate",
             tok = command == "tokenize", exporting = command == "export",
             info = command == "inspect";
        bool parity = command == "verify";
        require(train || gen || eval || tok || exporting || info || parity,
                "unknown command " + command);
        std::set<std::string> supplied;
        for (int i = 2; i < argc; ++i) {
            std::string k(argv[i]);
            require(supplied.insert(k).second, "duplicate argument " + k);
            auto arg = [&] {
                require(++i < argc, "missing value for " + k);
                return std::string(argv[i]);
            };
            auto numeric = [&](auto &value, double min, double max) {
                auto v = arg();
                auto res = std::from_chars(v.data(), v.data() + v.size(), value);
                require(res.ec == std::errc{} && res.ptr == v.data() + v.size() &&
                            std::isfinite(double(value)) && double(value) >= min &&
                            double(value) <= max,
                        "invalid value for " + k);
            };
            if (k == "--model")
                model = arg();
            else if (k == "--json")
                json = true;
            else if (info && k == "--verify-weights")
                verify = true;
            else if ((tok || gen) && k == "--prompt")
                prompt = arg();
            else if ((train || eval) && k == "--data")
                data = arg();
            else if ((gen || eval || exporting) && k == "--checkpoint")
                checkpoint = arg();
            else if (exporting && k == "--output")
                output = arg();
            else if (!info && !exporting && !parity && k == "--system")
                system = arg();
            else if (!info && !exporting && !parity && k == "--plain")
                plain = true;
            else if (gen && k == "--sample")
                sample = true;
            else if ((train || gen) && k == "--seed")
                numeric(setup.seed, 0, 9.0e15);
            else if ((train || gen || eval || exporting || parity) && k == "--offload")
                setup.offload = true;
            else if ((train || gen || eval || parity) && k == "--fp32")
                setup.fp32 = true;
            else if ((train || gen || eval) && k == "--temperature")
                numeric(temperature, .01, 10);
            else if ((train || gen || eval) && k == "--max-new-tokens")
                numeric(max_new, 1, 2047);
            else if ((train || gen || eval) && k == "--context")
                numeric(setup.max_context, 2, 2048);
            else if ((train || eval) && k == "--reward") {
                auto name = arg();
                require(name == "exact" || name == "integer", "expected exact or integer");
                exact = name == "exact";
            } else if (train && k == "--mode") {
                auto mode = arg();
                require(mode == "lora" || mode == "full", "unknown tuning mode");
                setup.mode = mode == "full" ? Tune::full : Tune::lora;
            } else if (train && k == "--host-optimizer")
                setup.host_optimizer = true;
            else if (train && k == "--out")
                out = arg();
            else if (train && k == "--resume")
                resume = arg();
            else if (train && k == "--rank")
                numeric(setup.rank, 1, 128);
            else if (train && k == "--alpha")
                numeric(setup.alpha, .01, 1024);
            else if (train && k == "--steps")
                numeric(steps, 1, 1000000);
            else if (train && k == "--groups")
                numeric(groups, 1, 4096);
            else if (train && k == "--group-size")
                numeric(group_size, 2, 256);
            else if (train && k == "--max-attempts")
                numeric(attempts, 1, 1000000);
            else if (train && k == "--epochs")
                numeric(epochs, 1, 100);
            else if (train && k == "--minibatch")
                numeric(minibatch, 1, 1048576);
            else if (train && k == "--overlong-buffer")
                numeric(buffer, 0, 2047);
            else if (train && k == "--clip-low")
                numeric(low, .00001, .99);
            else if (train && k == "--clip-high")
                numeric(high, .00001, 2);
            else if (train && k == "--grad-clip")
                numeric(max_norm, 1.e-6, 1000000);
            else if (train && k == "--lr")
                numeric(lr, 1.e-12, 1);
            else if (train && k == "--warmup")
                numeric(warmup, 0, 10000000);
            else if (train && k == "--weight-decay")
                numeric(decay, 0, 1);
            else if (train && k == "--save-every")
                numeric(save_every, 1, 1000000);
            else if (train && (k == "--tensor-training" || k == "--tensor-checkpoints")) {
#if defined(CX_LFM2_NATIVE_TENSOR)
                if (k == "--tensor-training") tensor_training = true;
                else tensor_checkpoints = true;
#else
                throw std::runtime_error("this build does not enable native Tensor interop; select the CX_LFM2_NATIVE_TENSOR build");
#endif
            } else if (train && k == "--tensor-bytes")
                numeric(tensor_bytes, 1, 9.0e15);
            else
                throw std::runtime_error("unsupported argument for " + command + " " + k);
        }
        require(!model.empty(), "--model DIR is required");
        if (tok || gen)
            require(!prompt.empty(), "--prompt TEXT is required");
        if (train || eval)
            require(!data.empty(), "--data FILE is required");
        if (train)
            require(!out.empty(), "--out DIR is required");
        require(!supplied.contains("--tensor-bytes") || tensor_training || tensor_checkpoints,
                "--tensor-bytes requires --tensor-training or --tensor-checkpoints");
        if (exporting)
            require(!checkpoint.empty() && !output.empty(), "--checkpoint and --output required");
        require(!plain || system.empty(), "--plain and --system are mutually exclusive");
        if (buffer < 0)
            buffer = std::min(8, max_new / 4);
        if (minibatch == 0)
            minibatch = groups * group_size;
        require(attempts >= groups && minibatch <= groups * group_size && high >= low &&
                    max_new < setup.max_context && buffer <= max_new,
                "inconsistent generation or DAPO limits");
        setup.training = train;
        if (!train)
            setup.mode = Tune::none;
        auto load = resume.empty() ? checkpoint : resume;
        if (!load.empty()) {
            auto saved = checkpoint_settings(load);
            if (!resume.empty() && !exact && saved.at("optimizer").as<bool>()) {
                auto training = parse(saved.at("config").string(), "saved training settings");
                if (!training.as<Object>().contains("integerReward"))
                    integer_reward = IntegerReward::v1;
            }
            auto mode = saved.at("mode").string();
            auto rank = saved.at("rank").integer();
            auto alpha = number(saved.at("alpha"));
            require((mode == "lora" || mode == "full") && rank >= 1 && rank <= 128 && alpha > 0 &&
                        alpha <= 1024,
                    "invalid saved architecture");
            if (!supplied.contains("--mode"))
                setup.mode = mode == "lora" ? Tune::lora : Tune::full;
            if (!supplied.contains("--alpha"))
                setup.alpha = float(alpha);
            if (!supplied.contains("--rank"))
                setup.rank = int(rank);
            if (!supplied.contains("--fp32"))
                setup.fp32 = saved.at("fp32").as<bool>();
        }
        if (setup.mode == Tune::full) {
            require(!supplied.contains("--rank") && !supplied.contains("--alpha"),
                    "LoRA settings in full mode");
            if (train && setup.offload)
                setup.host_optimizer = true;
            setup.fp32 = true;
        }
    }
};
} // namespace dapo
