// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "training.hpp"
#include <array>
#include "../tools/audit_trace.hpp"

namespace dapo {
// Exercise initialization in the CUDA host translation unit as well as in
// the C++ tests. Width 16 gives an exactly representable radius of 1/4.
inline void check_initialization(const Network &model) {
    constexpr std::array<std::uint32_t, 8> expected{0x3e02a3beu, 0x3d8e5e40u, 0x3e01192cu,
                                                    0xbe3a3a78u, 0x3e4e7946u, 0xbe4fd647u,
                                                    0x3d18b850u, 0xbd8229bau};
    bool checked = false;
    model.save(
        [&](const ParamShape &s, std::span<const float> x) {
            if (s.name == "model.layers.0.conv.in_proj.lora_A.weight") {
                require(x.size() >= expected.size(), "initial adapter shape");
                for (std::size_t i = 0; i < expected.size(); ++i)
                    require(std::bit_cast<std::uint32_t>(x[i]) == expected[i],
                            "seed 42 produced different initial adapter weights");
                checked = true;
            }
            if (s.name.ends_with(".lora_B.weight"))
                require(std::all_of(x.begin(), x.end(), [](float v) { return v == 0; }),
                        "B must start at zero");
        },
        false);
    require(checked, "missing first adapter");
}

// On the first update B starts at zero, so decay cannot affect B. Use
// the recorded moments to isolate AdamW rounding from backpropagation.
// For step two, zero gradients leave momentum and a nonzero old weight.
inline void check_adam_steps(Network &model, float lr) {
    std::map<std::string, std::vector<float>> state;
    auto save = [&] {
        model.save([&](const ParamShape &s,
                       std::span<const float> x) { state[s.name].assign(x.begin(), x.end()); },
                   true);
    };
    save();
    auto initial = state;
    auto check = [&](int step, float rate) {
        bool nonzero = false, sensitive = false;
        auto c1 = float(1. / (1. - std::pow(.9, step)));
        auto c2 = float(1. / (1. - std::pow(.999, step)));
        for (auto &s : model.fields(false)) {
            if (!s.name.ends_with(".lora_B.weight"))
                continue;
            auto &m = state.at("optimizer.m." + s.name);
            auto &v = state.at("optimizer.v." + s.name);
            auto &b = state.at(s.name);
            for (std::size_t i = 0; i < b.size(); ++i) {
                float old = step == 1 ? 0.f : initial.at(s.name).at(i);
                float denominator = std::sqrt(v.at(i) * c2) + 1.e-8f;
                float next = (m.at(i) * c1) / denominator;
                volatile float delta = -rate * next;
                float expected = old + delta;
                require(b[i] == expected,
                        "AdamW step " + std::to_string(step) + " disagrees with scalar reference");
                nonzero |= delta != 0;
                sensitive |= std::fma(-rate, next, old) != expected;
            }
        }
        require(nonzero && (step == 1 || sensitive), "ineffective AdamW rounding fixture");
    };
    check(1, lr);
    model.zero_grad();
    model.step(lr, 1.f, 0.f, 2);
    save();
    check(2, lr);
    model.restore([&](const ParamShape &s) { return initial.at(s.name); }, true);
}

inline void check_traces(const Options &opt, Object row) {
    Json config =
        Object{{"config", settings({{{1, 4, 5}, "0"}}, opt)}, {"batches", 1}, {"updates", 1}};
    auto original = encode(row) + "\n";
    auto compare = [&](const std::string &text) {
        std::istringstream a(original), b(text);
        return compare_traces(a, b, config, config);
    };
    row["checkpoint"] = "another directory";
    row["trainingSeconds"] = 1.25;
    require(compare(encode(row)).at("identicalBatches").as<bool>(), "trace path or timing");
    row["policyLoss"] = number(row.at("policyLoss")) + 1.e-9;
    require(compare(encode(row)).at("firstDifferentBatch").integer() == 1, "trace loss drift");
    row["scoredTokens"] = 7;
    for (auto invalid : {std::string{}, original + original, encode(row)}) {
        bool rejected = false;
        try {
            compare(invalid);
        } catch (const std::runtime_error &) {
            rejected = true;
        }
        require(rejected, "accepted incomplete, extra or contradictory trace");
    }
}

// Use the production scorer, token reduction, gradient accumulation and AdamW.
// Recover the gradient from the first moment of a fresh optimizer. This keeps
// numerical checks independent of internal CUDA gradient storage and residency.
inline void check_batch_gradient(Network &model) {
    auto opt = test_settings();
    opt.groups = 1;
    opt.group_size = opt.minibatch = 2;
    opt.epochs = 1;
    opt.temperature = 1.3f;
    opt.max_norm = .001f;
    TrainingState state(42);
    Batch batch;
    batch.candidates = 1;
    std::vector<Outcome> reward{{true, 1}, {false, -1.5}};
    require(normalize(reward), "mixed fixture rejected");
    auto add = [&](Tokens ids, std::vector<double> ratios) {
        auto logp = model.score(ids, 3, opt.temperature, false);
        require(logp.size() == ratios.size(), "expected one ratio per response token");
        for (std::size_t j = 0; j < ratios.size(); ++j)
            logp[j] -= float(std::log(ratios[j]));
        Rollout r{ids, logp, reward.at(batch.items.size()), ids.back() == Tokenizer::eos};
        batch.observe(0, r);
        batch.retain(std::move(r));
    };
    // Keep fixed rollout log probabilities safely away from both clipping kinks.
    // One token clips on each side. Opposite-sign outliers must keep a gradient.
    add({1, 4, 5, 6, 3, 4, 8}, {.5, 1., 1.65, .9});
    add({1, 4, 5, 3, 7}, {.45, 1.35});
    auto loss = [&] {
        double sum = 0;
        for (auto &r : batch.items) {
            auto p = model.score(r.ids, r.prefix(), opt.temperature, false);
            for (std::size_t i = 0; i < p.size(); ++i) {
                auto ratio = std::exp(double(p[i]) - r.old[i]);
                auto a = r.outcome.advantage;
                // Explicit sign cases give a separate scalar reference for the loss.
                sum -= a * (a > 0 ? std::min(ratio, 1 + opt.high) : std::max(ratio, 1 - opt.low));
            }
        }
        return sum / 6.;
    };
    std::map<std::string, std::vector<float>> base, first, second;
    model.save(
        [&](const ParamShape &s, std::span<const float> x) {
            if (s.name.starts_with("optimizer."))
                base[s.name].resize(x.size());
            else
                base[s.name].assign(x.begin(), x.end());
        },
        true);
    auto load = [&] { model.restore([&](const ParamShape &s) { return base.at(s.name); }, true); };
    load();
    double reference = loss();
    auto record = optimize(model, batch, opt, state);
    check_traces(opt, record);
    require(std::abs(number(record.at("policyLoss")) - reference) < 1e-9 &&
                std::abs(number(record.at("clipFraction")) - 2. / 6) < 1e-9 &&
                record.at("scoredTokens").integer() == 6 &&
                record.at("preUpdateClipped").integer() == 2 && state.updates == 1,
            "clipped two-response DAPO loss");
    double scale = opt.max_norm / number(record.at("peakGradNorm"));
    require(scale > 0 && scale < 1, "expected global gradient clipping");
    model.save(
        [&](const ParamShape &s, std::span<const float> x) {
            if (s.name.starts_with("optimizer.m."))
                first[s.name].assign(x.begin(), x.end());
            if (s.name.starts_with("optimizer.v."))
                second[s.name].assign(x.begin(), x.end());
        },
        true);
    auto fields = model.fields(false);
    require(first.size() == fields.size() && second.size() == fields.size(),
            "missing optimizer moments");
    double peak_error = 0, norm_squared = 0;
    for (auto &s : fields) {
        auto &m = first.at("optimizer.m." + s.name);
        auto &v = second.at("optimizer.v." + s.name);
        if (s.name == "model.embed_tokens.weight") {
            auto arch = Architecture::tiny();
            auto start = std::size_t(arch.valid) * arch.width;
            require(start < m.size() &&
                        std::any_of(
                            m.begin(), m.begin() + start, [](float x) { return x != 0; }),
                    "expected a trained embedding with a masked vocabulary tail");
            for (std::size_t j = start; j < m.size(); ++j)
                require(m[j] == 0 && v.at(j) == 0, "masked token received a gradient");
        }
        for (std::size_t j = 0; j < m.size(); ++j) {
            double square = 100. * m[j] * m[j];
            norm_squared += square;
            require(std::abs(v.at(j) - .001 * square) < 1.e-22 + 1.e-9 * square,
                    "inconsistent Adam moments " + s.name);
        }
        auto index = std::max_element(m.begin(), m.end(),
                                      [](float x, float y) { return std::abs(x) < std::abs(y); }) -
                     m.begin();
        // With zero initial moments, m1 = 0.1 * clipped_gradient.
        double actual = m[index] / (.1 * scale);
        auto &parameter = base.at(s.name).at(index);
        float initial = parameter;
        constexpr float eps = .003f;
        parameter = initial + eps;
        load();
        auto plus = loss();
        parameter = initial - eps;
        load();
        auto minus = loss();
        parameter = initial;
        auto numerical = (plus - minus) / (2 * eps);
        double diff = std::abs(actual - numerical);
        double relative = diff / std::max(.01, std::abs(actual) + std::abs(numerical));
        peak_error = std::max(peak_error, diff);
        require(std::isfinite(relative) && (relative <= .035 || diff <= .0006),
                "batched finite difference failure " + s.name + " actual " +
                    std::to_string(actual) + " numerical " + std::to_string(numerical));
    }
    require(std::abs(std::sqrt(norm_squared) - opt.max_norm) < 1.e-6 * opt.max_norm,
            "incorrect global norm after clipping");
    load();
    std::cout << fields.size() << " clipped batch derivative checks, max abs error " << peak_error
              << std::endl;
}
} // namespace dapo
