// SPDX-License-Identifier: Apache-2.0
// CPU-only audit for full-weight DAPO checkpoints. Each tensor is read in
// isolation so even a comparison of two runs fits on a laptop.
#include "../src/checkpoint.hpp"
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

Object audit(const fs::path &model, const fs::path &checkpoint, const fs::path &other, bool exact) {
    auto arch = check_config(model);
    auto params = layout(arch);
    TensorFile base(model / "model.safetensors", params, true);
    std::vector<ParamShape> all;
    for (const auto &shape : params)
        for (auto prefix : {"", "optimizer.m.", "optimizer.v."})
            all.push_back({prefix + shape.name, shape.shape});
    auto config = checkpoint_settings(checkpoint);
    require(config.at("mode").string() == "full" && config.at("optimizer").as<bool>(),
            "expected a full training checkpoint including Adam state");
    TensorFile saved(checkpoint, all, false);
    require(saved.metadata.at("cx").string() == encode(config), "checkpoint metadata changed");
    std::unique_ptr<TensorFile> compare;
    bool same_metadata = false;
    if (!other.empty()) {
        auto info = checkpoint_settings(other);
        require(info.at("mode").string() == "full" && info.at("optimizer").as<bool>(),
                "expected another full training checkpoint");
        compare = std::make_unique<TensorFile>(other, all, false);
        require(compare->metadata.at("cx").string() == encode(info), "comparison metadata changed");
        same_metadata = encode(info) == encode(config);
    }
    Delta updates;
    Delta diff[3];
    std::uint64_t nonzero[3]{};
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto &s = all[i];
        const auto k = i % 3;
        auto value = saved.read<float>(s);
        if (k == 0) {
            auto original = base.read<std::uint16_t>(s);
            updates.add(s.name, value, [&](std::size_t j) {
                return std::bit_cast<float>(std::uint32_t(original[j]) << 16);
            });
        } else {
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
                  {"weightsVsBase", updates.report()},
                  {"optimizerTensors", params.size() * 2},
                  {"firstMomentNonzero", nonzero[1]},
                  {"secondMomentNonzero", nonzero[2]}};
    if (compare) {
        const bool same =
            same_metadata && !diff[0].different && !diff[1].different && !diff[2].different;
        result["comparison"] = Object{{"weights", diff[0].report()},
                                      {"firstMoment", diff[1].report()},
                                      {"secondMoment", diff[2].report()},
                                      {"metadataEqual", same_metadata},
                                      {"identicalValues", same}};
        if (exact && !same)
            result["ok"] = false;
    }
    return result;
}
} // namespace
} // namespace dapo

int main(int argc, char **argv) {
    using namespace dapo;
    try {
        fs::path model, checkpoint, other;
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
            else
                throw std::runtime_error("unexpected or incomplete argument " + arg);
        }
        require(!model.empty() && !checkpoint.empty() && (!exact || !other.empty()),
                "usage: audit --model DIR --checkpoint FULL [--compare FULL [--exact]] [--json]");
        auto result = audit(model, checkpoint, other, exact);
        std::cout << encode(result) << '\n';
        return result.at("ok").as<bool>() ? 0 : 1;
    } catch (const std::exception &e) {
        std::cout << encode(
                         Object{{"format", "cx.dapo.audit/1"}, {"ok", false}, {"error", e.what()}})
                  << '\n';
        return 2;
    }
}
