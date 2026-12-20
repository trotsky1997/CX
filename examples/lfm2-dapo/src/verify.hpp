// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "rollout.hpp"

namespace dapo {
// CPU reference computed using the pinned model's BF16 weights promoted to
// FP32. Prefixes include a raw continuation and the chat template. Compare
// the greedy token at each reference prefix, even if a BF16 prediction differs.
struct Reference {
    const char *prompt;
    Tokens input, expected;
    double logp;
};
inline Object verify(Network &net, const Tokenizer &tok, bool fp32) {
    const Reference examples[] = {
        {"1+1=", {1, 526, 520, 526, 538}, {527, 521, 730, 527, 520, 526}, -0.9933037757873535},
        {"The capital of France is",
         {1, 1098, 5706, 803, 4481, 856},
         {5242, 523, 941, 5271, 3869, 856},
         -0.11406815052032471},
        {"<|im_start|>user\n1+1=?<|im_end|>\n<|im_start|>assistant\n",
         {1, 6, 6423, 708, 526, 520, 526, 538, 540, 7, 708, 6, 64015, 708},
         {526, 2011, 730, 526, 1051, 730},
         -0.10572570562362671},
        {"<|im_start|>user\nWhat is 2 + 3? Give only the "
         "integer.<|im_end|>\n<|im_start|>assistant\n",
         {1,   6,     6423, 708, 3493,  856, 730, 527, 2011, 730,   528,
          540, 27908, 1550, 779, 21378, 523, 7,   708, 6,    64015, 708},
         {530, 7},
         -0.00024577934527769685},
    };
    int first = 0, matched = 0, total = 0;
    double max_first = 0, teacher = 0, decoder = 0;
    auto top = [](const auto &lp) {
        return int(std::max_element(lp.begin(), lp.end()) - lp.begin());
    };
    for (auto &ex : examples) {
        auto seq = tok.tokenize(ex.prompt, true);
        require(seq == ex.input,
                "reference prompt tokenization changed for " + std::string(ex.prompt));
        auto lp = net.begin(seq, 1);
        max_first = std::max(max_first, std::abs(double(lp.at(ex.expected.front())) - ex.logp));
        first += top(lp) == ex.expected.front();
        seq.insert(seq.end(), ex.expected.begin(), ex.expected.end());
        auto scores = net.score(seq, int(ex.input.size()), 1, false);
        for (std::size_t i = 0; i < ex.expected.size(); ++i) {
            int action = ex.expected[i];
            if (i)
                lp = net.append(ex.expected[i - 1], 1);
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
    bool passed = first == 4 && matched >= (fp32 ? total : total - 1) &&
                  max_first < (fp32 ? .001 : .15) && teacher < (fp32 ? .002 : .15) &&
                  decoder < (fp32 ? .002 : .15);
    return {{"passed", passed},
            {"prompts", 4},
            {"firstMatched", first},
            {"prefixes", total},
            {"matched", matched},
            {"maxFirstLogpError", max_first},
            {"maxTeacherLogpError", teacher},
            {"maxCachedLogpError", decoder}};
}
} // namespace dapo
