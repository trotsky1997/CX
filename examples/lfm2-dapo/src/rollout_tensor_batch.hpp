// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "rollout_types.hpp"
#include <cx/tensor/training_batch.hpp>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace dapo {

// One group corresponds to one Problem. Groups and rollouts are in the
// same order as the supplied problems and group sizes. A problem may appear
// more than once in problems when collection sampled it repeatedly.
struct RolloutTensorBatch {
    cx::tensor::TrainingBatch training;
    // Row-major [batch,time], indexed by input position. A one denotes a
    // response target at ids[time + 1]. Padding and prompt targets are zero.
    std::vector<std::uint8_t> response_mask;
    // Same indexing as response_mask. Values outside the mask are zero.
    std::vector<float> old_logp;
    std::vector<double> advantages;
    // Exclusive row offsets, including the initial zero and final batch size.
    std::vector<std::size_t> group_offsets;
};

// Owns all returned data. Each group needs at least one rollout. Prompts must
// be nonempty and must match the beginning of every corresponding rollout.
// Empty responses are supported and contribute no supervised positions.
// The vocabulary and pad ID must describe the caller's tokenizer. Invalid
// inputs throw std::invalid_argument; size and allocation failures propagate.
// This adapter performs no model operations or training.
// Caller integration: pass retained Batch::items, the corresponding Problems
// in collection order, and the number of retained rollouts per group. Use
// response_mask with training.labels for response-only loss, and use
// group_offsets to recover group boundaries. TrainingBatch::lengths retain
// the full causal sequence lengths for attention, including prompt positions.
RolloutTensorBatch make_rollout_tensor_batch(
    std::span<const Problem> problems, std::span<const Rollout> rollouts,
    std::span<const std::size_t> group_sizes, cx::tensor::TrainingBatchOptions options);

} // namespace dapo
