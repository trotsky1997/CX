// SPDX-License-Identifier: Apache-2.0
#include "verify.hpp"
#if defined(CX_LFM2_NATIVE_TENSOR)
#include "tensor_training_checkpoint.hpp"
#endif
#include <chrono>
#include <iomanip>

namespace dapo {
using Clock = std::chrono::steady_clock;

Object run(const Options &opt) {
    auto arch = check_config(opt.model);
    auto shapes = layout(arch);
    Tokenizer tokenizer(opt.model);
    Object record{{"format", "cx.dapo.result/1"},
                  {"command", opt.command},
                  {"model", model_id},
                  {"ok", true}};
    if (opt.command == "tokenize") {
        auto ids = tokenizer.prompt(opt.prompt, opt.system, opt.plain);
        record["tokens"] = numbers(ids);
        record["decoded"] = tokenizer.decode(ids, false);
        return record;
    }
    TensorFile file(opt.model / "model.safetensors", shapes, true);
    if (opt.command == "inspect") {
        std::size_t n = 0;
        for (auto &s : shapes) {
            n += s.count();
            if (opt.verify)
                (void)file.read<std::uint16_t>(s);
        }
        record["parameters"] = n;
        record["tensors"] = shapes.size();
        record["weightsRead"] = opt.verify;
        record["attentionLayers"] = std::count(arch.attention.begin(), arch.attention.end(), true);
        record["convolutionLayers"] =
            std::count(arch.attention.begin(), arch.attention.end(), false);
        record["tokenizerSize"] = tokenizer.vocabulary();
        return record;
    }

    TrainingState state(opt.setup.seed);
    std::vector<Problem> data;
    if (opt.command == "train" || opt.command == "evaluate") {
        data = read_data(tokenizer, opt);
        state.config = settings(data, opt);
    }
    Network net(arch, opt.setup, [&](const ParamShape &s) { return file.read<std::uint16_t>(s); });
    auto gpu = net.inspect();
    record["gpu"] = Object{{"name", gpu.name},
                           {"major", gpu.major},
                           {"minor", gpu.minor},
                           {"freeBytes", gpu.free_bytes},
                           {"memoryBytes", gpu.total_bytes},
                           {"cudnn", gpu.cudnn}};
    record["setup"] = network_settings(opt.setup);
    record["streamedWeights"] = opt.setup.offload;
    record["hostOptimizer"] = opt.setup.host_optimizer;
    record["parameters"] = gpu.parameters;
    record["trainable"] = gpu.trainable;
    record["tensorTraining"] = opt.tensor_training;
    record["tensorCheckpoints"] = opt.tensor_checkpoints;
    if (!opt.resume.empty())
        restore(opt.resume, net, opt.setup, state, true);
    if (!opt.checkpoint.empty())
        restore(opt.checkpoint, net, opt.setup, state, false);

    if (opt.command == "verify") {
        auto report = verify(net, tokenizer, opt.setup.fp32);
        record["ok"] = report.at("passed");
        record["verification"] = std::move(report);
    } else if (opt.command == "export") {
        checkpoint(opt.output, net, opt.setup, state, false);
        record["export"] = opt.output.string();
    } else if (opt.command == "generate") {
        auto prompt = tokenizer.prompt(opt.prompt, opt.system, opt.plain);
        auto y = generate(net, tokenizer, {prompt, {}}, opt, state.random, opt.sample);
        record["promptTokens"] = prompt.size();
        record["tokens"] = numbers(y.response());
        record["text"] = tokenizer.decode(y.response());
        record["stopped"] = y.stopped;
        Array scores;
        for (float x : y.old)
            scores.emplace_back(double(x));
        record["logp"] = std::move(scores);
    } else if (opt.command == "evaluate") {
        record["evaluation"] = evaluate(net, tokenizer, data, opt, state);
    } else {
        fs::create_directories(opt.out);
        auto name = [&](int n) {
            std::ostringstream out;
            out << "step-" << std::setw(8) << std::setfill('0') << n << ".safetensors";
            return opt.out / out.str();
        };
        auto tensor_name = [&](int n) {
            std::ostringstream out;
            out << "step-" << std::setw(8) << std::setfill('0') << n << ".cx.gguf";
            return opt.out / out.str();
        };
        int last = state.batches + opt.steps;
        record["reward"] = opt.exact                                 ? "exact"
                           : opt.integer_reward == IntegerReward::v2 ? "integer/2"
                                                                     : "integer/1";
        for (int n = state.batches + 1; n <= last; ++n)
            if (opt.save_at(n, last)) {
                require(
                    !fs::exists(name(n)) && !fs::is_symlink(name(n)),
                    "checkpoint exists, choose a new run directory or resume from the latest step");
                if (opt.tensor_checkpoints)
                    require(!fs::exists(tensor_name(n)) && !fs::is_symlink(tensor_name(n)),
                            "native Tensor checkpoint already exists");
            }
        for (int i = 1; i <= opt.steps; ++i) {
            auto start = Clock::now();
            auto samples = collect(net, tokenizer, data, opt, state.random);
            auto sampled = Clock::now();
            auto report = optimize(net, samples, opt, state);
            auto end = Clock::now();
            report["samplingSeconds"] = std::chrono::duration<double>(sampled - start).count();
            report["trainingSeconds"] = std::chrono::duration<double>(end - sampled).count();
            if (opt.save_at(state.batches, last)) {
                auto where = name(state.batches);
                checkpoint(where, net, opt.setup, state, true);
                report["checkpoint"] = where.string();
#if defined(CX_LFM2_NATIVE_TENSOR)
                if (opt.tensor_checkpoints) {
                    auto native_where = tensor_name(state.batches);
                    tensor_checkpoint(native_where, net, state, opt.tensor_bytes);
                    report["tensorCheckpoint"] = native_where.string();
                }
#endif
            }
            std::cerr << encode(report) << "\n";
            record["lastBatch"] = std::move(report);
        }
    }
    // Process-local memory measurements do not enter the replay trace or optimizer state.
    auto peak = net.inspect();
    record["cudaPool"] = Object{{"peakUsedBytes", peak.peak_pool_used},
                                {"peakReservedBytes", peak.peak_pool_reserved}};
    return record;
}
} // namespace dapo

int main(int argc, char **argv) {
    using namespace dapo;
    if (argc == 1 || std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "help") {
        std::cout << help;
        return 0;
    }
    bool json = std::any_of(argv + 1, argv + argc,
                            [](const char *s) { return std::string_view(s) == "--json"; });
    try {
        auto start = Clock::now();
        Options opts(argc, argv);
        auto result = run(opts);
        result["elapsedSeconds"] = std::chrono::duration<double>(Clock::now() - start).count();
        if (!opts.json && result.contains("text"))
            std::cout << result.at("text").string() << '\n';
        else
            std::cout << encode(result) << '\n';
        return result.at("ok").as<bool>() ? 0 : 1;
    } catch (const std::exception &e) {
        if (json)
            std::cout << encode(Object{{"format", "cx.dapo.result/1"},
                                       {"ok", false},
                                       {"error", utf8_text(e.what())}})
                      << '\n';
        else
            std::cerr << "lfm2-dapo " << e.what() << '\n';
        return 1;
    }
}
