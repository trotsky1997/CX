// SPDX-License-Identifier: Apache-2.0
// CPU-only audit for full-weight and LoRA checkpoints. Each tensor is read in
// isolation so even a comparison of two runs fits on a laptop.
#include "audit_trace.hpp"
#include <iostream>

namespace dapo {
namespace {
struct Delta {
    std::uint64_t elements{}, different{}, tensors{}, changed{};
    double max_abs{}, l2{};
    std::string largest;
    template <class F> void add(const std::string &name, const std::vector<float> &a, F value) {
        auto before = different;
        auto peak = max_abs;
        for (std::size_t i = 0; i < a.size(); ++i) {
            const float b = value(i);
            different += std::bit_cast<std::uint32_t>(a[i]) != std::bit_cast<std::uint32_t>(b);
            const double diff = double(a[i]) - double(b);
            peak = std::max(peak, std::abs(diff));
            l2 += diff * diff;
        }
        ++tensors;
        elements += a.size();
        changed += different != before;
        if (peak > max_abs) {
            max_abs = peak;
            largest = name;
        }
    }
    Object report() const {
        return {{"elements", elements}, {"differentElements", different},
                {"tensors", tensors},   {"changedTensors", changed},
                {"maxAbs", max_abs},    {"largest", largest},
                {"l2", std::sqrt(l2)}};
    }
};

std::vector<ParamShape> adapters(const std::vector<ParamShape> &base, const Json &config) {
    auto rank = config.at("rank").integer();
    require(rank > 0 && rank <= 128, "invalid adapter rank");
    std::vector<ParamShape> shapes;
    for (const auto &s : base) {
        if (s.shape.size() != 2 || s.name == "model.embed_tokens.weight")
            continue;
        auto prefix = s.name.substr(0, s.name.size() - std::string_view(".weight").size());
        shapes.push_back({prefix + ".lora_A.weight", {int(rank), s.shape[1]}});
        shapes.push_back({prefix + ".lora_B.weight", {s.shape[0], int(rank)}});
    }
    return shapes;
}

std::string validate(const Json &config) {
    auto mode = config.at("mode").string();
    require((mode == "full" || mode == "lora") && config.at("optimizer").as<bool>(),
            "expected a training checkpoint including Adam state");
    auto batches = config.at("batches").integer(), updates = config.at("updates").integer();
    require(batches > 0 && batches < 1000000000 && updates >= batches && updates <= 1000000000000LL,
            "invalid checkpoint counters");
    TrainingState state(0);
    state.config = config.at("config").string();
    state.batches = int(batches);
    state.updates = std::uint64_t(updates);
    restore_schedule(config, state);
    return mode;
}

Object audit(const fs::path &model, const fs::path &checkpoint, const fs::path &other, bool exact,
             const fs::path &trace, const fs::path &other_trace) {
    auto arch = check_config(model);
    auto params = layout(arch);
    TensorFile base(model / "model.safetensors", params, true);
    auto config = checkpoint_settings(checkpoint);
    auto mode = validate(config);
    if (mode == "lora")
        params = adapters(params, config);
    std::vector<ParamShape> all;
    for (const auto &shape : params)
        for (auto prefix : {"", "optimizer.m.", "optimizer.v."})
            all.push_back({prefix + shape.name, shape.shape});
    TensorFile saved(checkpoint, all, false);
    require(saved.metadata.at("cx").string() == encode(config), "checkpoint metadata changed");
    std::unique_ptr<TensorFile> compare;
    bool same_metadata = false;
    Object traces;
    if (!other.empty()) {
        auto info = checkpoint_settings(other);
        require(validate(info) == mode, "cannot compare full weights to adapters");
        compare = std::make_unique<TensorFile>(other, all, false);
        require(compare->metadata.at("cx").string() == encode(info), "comparison metadata changed");
        same_metadata = encode(info) == encode(config);
        if (!trace.empty()) {
            std::ifstream a(trace), b(other_trace);
            require(bool(a) && bool(b), "cannot open batch traces");
            traces = compare_traces(a, b, config, info);
        }
    }
    Delta updates;
    Delta diff[3];
    std::uint64_t nonzero[3]{}, trainable = 0;
    std::uint64_t masked[3]{};
    auto valid_elements = std::size_t(arch.valid) * arch.width;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto &s = all[i];
        const auto k = i % 3;
        auto value = saved.read<float>(s);
        if (k == 0)
            trainable += value.size();
        if (k == 0 && mode == "full") {
            auto original = base.read<std::uint16_t>(s);
            if (s.name == "model.embed_tokens.weight") {
                for (auto j = valid_elements; j < value.size(); ++j)
                    masked[0] += std::bit_cast<std::uint32_t>(value[j]) !=
                                 (std::uint32_t(original[j]) << 16);
            }
            updates.add(s.name, value, [&](std::size_t j) {
                return std::bit_cast<float>(std::uint32_t(original[j]) << 16);
            });
        } else if (k == 0) {
            // B starts at zero. A is random and the checkpoint does not retain its seed.
            if (s.name.ends_with(".lora_B.weight"))
                updates.add(s.name, value, [](std::size_t) { return 0.f; });
        } else {
            if (s.name.ends_with(".model.embed_tokens.weight"))
                for (auto j = valid_elements; j < value.size(); ++j)
                    masked[k] += value[j] != 0;
            for (float x : value) {
                if (k == 2 && x < 0)
                    throw std::runtime_error("negative second moment in " + s.name);
                nonzero[k] += x != 0;
            }
        }
        if (compare) {
            auto values = compare->read<float>(s);
            if (k == 2 && std::any_of(values.begin(), values.end(), [](float x) { return x < 0; }))
                throw std::runtime_error("negative second moment in comparison " + s.name);
            diff[k].add(s.name, value, [&](std::size_t j) { return values[j]; });
        }
    }
    Object result{{"format", "cx.dapo.audit/1"},
                  {"ok", true},
                  {"baseModel", model_id},
                  {"revision", model_revision},
                  {"batches", config.at("batches")},
                  {"updates", config.at("updates")},
                  {"mode", mode},
                  {"trainable", trainable},
                  {mode == "full" ? "weightsVsBase" : "adapterBVsZero", updates.report()},
                  {"optimizerTensors", params.size() * 2},
                  {"firstMomentNonzero", nonzero[1]},
                  {"secondMomentNonzero", nonzero[2]}};
    if (mode == "full") {
        // Decoupled weight decay can affect padded rows even with zero gradients.
        result["vocabularyPadding"] =
            Object{{"validRows", arch.valid},
                   {"paddedRows", arch.vocab - arch.valid},
                   {"elements", std::size_t(arch.vocab - arch.valid) * arch.width},
                   {"changedWeights", masked[0]},
                   {"firstMomentNonzero", masked[1]},
                   {"secondMomentNonzero", masked[2]}};
    }
    if (compare) {
        const bool same =
            same_metadata && !diff[0].different && !diff[1].different && !diff[2].different;
        result["comparison"] = Object{{"weights", diff[0].report()},
                                      {"firstMoment", diff[1].report()},
                                      {"secondMoment", diff[2].report()},
                                      {"metadataEqual", same_metadata},
                                      {"identicalValues", same}};
        if (exact && (!same || (!traces.empty() && !traces.at("identicalBatches").as<bool>())))
            result["ok"] = false;
        if (!traces.empty())
            result["traces"] = std::move(traces);
    }
    return result;
}
} // namespace
} // namespace dapo

int main(int argc, char **argv) {
    using namespace dapo;
    try {
        fs::path model, checkpoint, other, trace, other_trace;
        bool exact = false;
        for (int i = 1; i < argc; ++i) {
            std::string arg(argv[i]);
            if (arg == "--exact")
                exact = true;
            else if (arg == "--json")
                continue;
            else if (arg == "--model" && i + 1 < argc)
                model = argv[++i];
            else if (arg == "--checkpoint" && i + 1 < argc)
                checkpoint = argv[++i];
            else if (arg == "--compare" && i + 1 < argc)
                other = argv[++i];
            else if (arg == "--trace" && i + 1 < argc)
                trace = argv[++i];
            else if (arg == "--compare-trace" && i + 1 < argc)
                other_trace = argv[++i];
            else
                throw std::runtime_error("unexpected or incomplete argument " + arg);
        }
        require(!model.empty() && !checkpoint.empty() && (!exact || !other.empty()) &&
                    trace.empty() == other_trace.empty() && (trace.empty() || !other.empty()),
                "usage: audit --model DIR --checkpoint FILE [--compare FILE "
                "[--trace LOG --compare-trace LOG] [--exact]] [--json]");
        auto result = audit(model, checkpoint, other, exact, trace, other_trace);
        std::cout << encode(result) << '\n';
        return result.at("ok").as<bool>() ? 0 : 1;
    } catch (const std::exception &e) {
        std::cout << encode(
                         Object{{"format", "cx.dapo.audit/1"}, {"ok", false}, {"error", e.what()}})
                  << '\n';
        return 2;
    }
}
