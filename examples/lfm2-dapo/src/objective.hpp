// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dapo {
inline void require(bool ok, const std::string &why) {
    if (!ok)
        throw std::runtime_error(why);
}

inline std::string trim(std::string_view s) {
    auto i = s.find_first_not_of(" \t\r\n");
    if (i == s.npos)
        return {};
    return std::string(s.substr(i, s.find_last_not_of(" \t\r\n") - i + 1));
}

// Never search for the target in the reasoning. Score only a final, unambiguous answer.
inline std::optional<std::string> integer(std::string_view text) {
    auto s = trim(text);
    if (!s.empty() && s.back() == '.')
        s.pop_back();
    bool minus = s.starts_with('-');
    auto n = std::size_t(minus || s.starts_with('+'));
    if (n == s.size() || s.size() - n > 128 || s.find_first_not_of("0123456789", n) != s.npos)
        return {};
    n = s.find_first_not_of('0', n);
    return n == s.npos ? "0" : (minus ? "-" : "") + s.substr(n);
}

// Preserve the original scorer for resumptions from unversioned checkpoints.
enum class IntegerReward { v1, v2 };

inline std::string final_answer(std::string_view response,
                                IntegerReward version = IntegerReward::v2) {
    auto p = response.rfind("</think>");
    if (p != response.npos)
        response.remove_prefix(p + 8);
    if (response.find("<think>") != response.npos)
        return {};
    auto text = trim(response);
    if (text.empty())
        return {};
    p = text.rfind('\n');
    std::string_view line(text);
    if (p != text.npos)
        line.remove_prefix(p + 1);
    if (version == IntegerReward::v2)
        line.remove_prefix(line.find_first_not_of(" \t\r"));
    auto scope = version == IntegerReward::v2 ? line : std::string_view(text);
    auto left = scope.rfind("\\boxed{");
    if (left != scope.npos) {
        // Two answers on the final line are ambiguous even if the last one matches.
        if (version == IntegerReward::v2 && left != scope.find("\\boxed{"))
            return {};
        auto close = scope.find('}', left + 7);
        if (close == scope.npos)
            return {};
        auto tail = trim(scope.substr(close + 1));
        if (!tail.empty() && tail != "." && tail != "$" && tail != "\\]" && tail != "\\)" &&
            tail != "$." && tail != "\\).")
            return {};
        return trim(scope.substr(left + 7, close - left - 7));
    }
    for (std::string_view prefix :
         {"####", "Answer:", "Final answer:", "Final Answer:", "答案：", "答案:"})
        if (line.starts_with(prefix)) {
            line.remove_prefix(prefix.size());
            break;
        }
    return trim(line);
}

inline bool correct(std::string_view output, std::string_view target, bool exact,
                    IntegerReward version = IntegerReward::v2) {
    if (exact)
        return trim(output) == trim(target);
    auto gold = integer(target);
    require(gold.has_value(), "the integer reward requires a signed or unsigned integer target");
    return integer(final_answer(output, version)) == gold;
}

inline double length_reward(int n, int limit, int buffer) {
    require(n >= 0 && limit > 0 && buffer >= 0 && buffer <= limit,
            "invalid response length penalty");
    if (!buffer)
        return 0;
    return std::clamp(double(limit - buffer - n) / buffer, -1., 0.);
}

struct Outcome {
    bool success = false;
    double reward = 0., advantage = 0.;
};

inline bool normalize(std::span<Outcome> group) {
    require(group.size() >= 2, "a rollout group needs at least two responses");
    std::size_t correct = 0;
    double sum = 0.;
    for (auto &x : group) {
        require(std::isfinite(x.reward), "invalid reward");
        correct += x.success;
        sum += x.reward;
        x.advantage = 0;
    }
    // DAPO filters on task accuracy, even when the length penalty differs.
    if (correct == 0 || correct == group.size())
        return false;
    double mean = sum / group.size(), m2 = 0.;
    for (auto &x : group)
        m2 += (x.reward - mean) * (x.reward - mean);
    double sd = std::sqrt(m2 / (group.size() - 1));
    if (sd <= 1e-12)
        return false;
    for (auto &x : group)
        x.advantage = (x.reward - mean) / sd;
    return true;
}

struct Term {
    double loss = 0., dlogp = 0., ratio = 0.;
    bool clipped = false;
};

// This is the derivative of the minimized loss with respect to the
// selected log probability. The caller supplies the number of response
// tokens across the complete update, including all microbatches.
inline Term objective(double logp, double old_logp, double advantage, double low, double high,
                      std::size_t tokens) {
    require(tokens && low > 0 && low < 1 && high > 0 && high <= 2 && std::isfinite(logp) &&
                std::isfinite(old_logp) && std::isfinite(advantage),
            "invalid DAPO objective input");
    double ratio = std::exp(logp - old_logp);
    require(std::isfinite(ratio), "policy ratio overflow");
    double direct = advantage * ratio;
    double bounded = advantage * std::clamp(ratio, 1. - low, 1. + high);
    bool clipped = direct > bounded;
    return {-std::min(direct, bounded) / tokens, clipped ? 0. : -direct / tokens, ratio, clipped};
}
} // namespace dapo
