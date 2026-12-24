// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "objective.hpp"

namespace dapo {
// Shared owned rollout data. CPU Tensor consumers do not need the CUDA
// Network, tokenizer implementation, command parser or model-file loader.
struct Problem {
    std::vector<int> ids;
    std::string answer;
};
struct Rollout {
    std::vector<int> ids;
    std::vector<float> old;
    Outcome outcome;
    bool stopped = false;
    double entropy = 0;
    int prefix() const { return int(ids.size() - old.size()); }
    std::span<const int> response() const { return std::span(ids).last(old.size()); }
};
} // namespace dapo
