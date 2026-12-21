// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "rollout.hpp"
#include <array>

namespace dapo {
// CPU reference computed using the pinned model's BF16 weights promoted to
// FP32. Prefixes include a raw continuation and the chat template. Compare
// the greedy token at each reference prefix, even if a BF16 prediction differs.
struct Reference {
    const char *prompt;
    Tokens input, expected;
    std::array<int, 5> top;
    std::array<double, 5> logp;
};
inline Object verify(Network &net, const Tokenizer &tok, bool fp32) {
    const Reference examples[] = {
        {"1+1=",
         {1, 526, 520, 526, 538},
         {527, 521, 730, 527, 520, 526},
         {527, 528, 534, 532, 531},
         {-0.9933037757873535, -1.0852322578430176, -2.4818997383117676, -2.6182961463928223,
          -3.5043416023254395}},
        {"The capital of France is",
         {1, 1098, 5706, 803, 4481, 856},
         {5242, 523, 941, 5271, 3869, 856},
         {5242, 5408, 2538, 779, 797},
         {-0.11406815052032471, -3.4392271041870117, -3.949490547180176, -4.570858955383301,
          -5.386322975158691}},
        {"<|im_start|>user\n1+1=?<|im_end|>\n<|im_start|>assistant\n",
         {1, 6, 6423, 708, 526, 520, 526, 538, 540, 7, 708, 6, 64015, 708},
         {526, 2011, 730, 526, 1051, 730},
         {526, 1098, 3383, 513, 2299},
         {-0.10572570562362671, -2.459479808807373, -6.443465709686279, -6.529538631439209,
          -6.576486110687256}},
        {"<|im_start|>user\nWhat is 2 + 3? Give only the "
         "integer.<|im_end|>\n<|im_start|>assistant\n",
         {1,   6,     6423, 708, 3493,  856, 730, 527, 2011, 730,   528,
          540, 27908, 1550, 779, 21378, 523, 7,   708, 6,    64015, 708},
         {530, 7},
         {530, 48019, 14659, 43167, 527},
         {-0.00024577934527769685, -8.532188415527344, -11.336612701416016, -11.953643798828125,
          -12.030596733093262}},
    };
    int first = 0, matched = 0, total = 0, ranked = 0, compared = 0;
    double max_top = 0, max_mass = 0;
    double max_first = 0, teacher = 0, decoder = 0;
    auto top = [](const auto &lp) {
        return int(std::max_element(lp.begin(), lp.end()) - lp.begin());
    };
    for (auto &ex : examples) {
        auto seq = tok.tokenize(ex.prompt, true);
        require(seq == ex.input,
                "reference prompt tokenization changed for " + std::string(ex.prompt));
        auto lp = net.begin(seq, 1);
        max_first = std::max(max_first, std::abs(double(lp.at(ex.expected.front())) - ex.logp[0]));
        // Compare probabilities for the same five IDs, even when BF16 changes their order.
        Tokens order(lp.size());
        std::iota(order.begin(), order.end(), 0);
        std::partial_sort(order.begin(), order.begin() + ex.top.size(), order.end(),
                          [&](int a, int b) { return lp[a] > lp[b]; });
        for (std::size_t k = 0; k < ex.top.size(); ++k) {
            ranked += order.at(k) == ex.top[k];
            ++compared;
            max_top = std::max(max_top, std::abs(double(lp.at(ex.top[k])) - ex.logp[k]));
        }
        first += top(lp) == ex.expected.front();
        seq.insert(seq.end(), ex.expected.begin(), ex.expected.end());
        auto scores = net.score(seq, int(ex.input.size()), 1, false);
        for (std::size_t i = 0; i < ex.expected.size(); ++i) {
            int action = ex.expected[i];
            if (i)
                lp = net.append(ex.expected[i - 1], 1);
            require(lp.size() == std::size_t(tok.vocabulary()), "masked vocabulary size");
            double mass = 0.;
            for (auto x : lp)
                mass += std::exp(double(x));
            max_mass = std::max(max_mass, std::abs(mass - 1.));
            auto full = net.next(std::span(seq).first(ex.input.size() + i), 1);
            teacher = std::max(teacher, std::abs(double(scores.at(i)) - lp.at(action)));
            decoder = std::max(decoder, std::abs(double(full.at(action)) - lp.at(action)));
            matched += top(lp) == action;
            ++total;
        }
        net.finish();
    }
    // Also exercise special tokens, CJK and supplementary Unicode planes.
    require(tok.tokenize("明天的气温是 -23°C。") ==
                    Tokens{6193, 6865, 1317, 11729, 12275, 2737, 1141, 1968, 9154, 1147} &&
                tok.tokenize("<think>答案：🌿</think>\n") ==
                    Tokens{64400, 21687, 12286, 5448, 13421, 744, 633, 64401, 708},
            "multilingual tokenization changed");
    bool passed = first == 4 && matched >= (fp32 ? total : total - 1) && max_mass < .001 &&
                  (!fp32 || (ranked == compared && max_top < .001)) &&
                  max_first < (fp32 ? .001 : .15) && teacher < (fp32 ? .002 : .15) &&
                  decoder < (fp32 ? .002 : .15);
    return {{"passed", passed},
            {"prompts", 4},
            {"firstMatched", first},
            {"referenceLogps", compared},
            {"matchedRanks", ranked},
            {"maxReferenceLogpError", max_top},
            {"maxMassError", max_mass},
            {"prefixes", total},
            {"matched", matched},
            {"maxFirstLogpError", max_first},
            {"maxTeacherLogpError", teacher},
            {"maxCachedLogpError", decoder}};
}
} // namespace dapo
