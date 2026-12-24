// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "rollout_types.hpp"
#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace dapo {
struct TensorResponseObjective {
    std::vector<float> gradient;
    double loss = 0, kl_sum = 0, min_ratio = 0, max_ratio = 0;
    std::size_t active_tokens = 0, clipped_tokens = 0;
};
// CPU native Tensor ownership and loss; the caller retains the current CUDA
// forward/backward and optimizer. Construction copies retained rollout data.
class TensorRolloutBatch {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    TensorRolloutBatch(std::span<const Problem>, std::span<const Rollout>,
        std::span<const std::size_t> group_sizes, std::size_t vocabulary_size,
        std::size_t max_bytes);
    ~TensorRolloutBatch();
    TensorRolloutBatch(TensorRolloutBatch&&) noexcept;
    TensorRolloutBatch& operator=(TensorRolloutBatch&&) noexcept;
    TensorRolloutBatch(const TensorRolloutBatch&) = delete;
    TensorResponseObjective objective(std::size_t row, std::span<const float> current,
        double low, double high, std::size_t update_tokens) const;
    std::size_t rows() const noexcept;
    std::size_t time() const noexcept;
};
} // namespace dapo
