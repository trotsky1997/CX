// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "loss.hpp"
#include "training_batch.hpp"

namespace cx::tensor {
struct MaskedSequenceLoss {
    float value;
    Tensor gradient;   // Original [batch,time,classes] shape.
    std::size_t supervised_positions;
};

// Mean cross entropy across supervised positions in a batch of token logits.
// Labels and an optional byte mask are row-major [batch,time]. Mask entries
// are 0 (excluded) or 1 (included); ignored_id also excludes a position.
// Empty and nonfinite inputs follow CrossEntropyOptions.
Result<MaskedSequenceLoss> masked_sequence_cross_entropy(TensorView logits,
    std::span<const std::size_t> labels, std::span<const std::uint8_t> mask = {},
    CrossEntropyOptions options = {});

// TrainingBatch's per-row lengths exclude its right padding, independently
// of the chosen pad token or ignore-label sentinel.
Result<MaskedSequenceLoss> masked_sequence_cross_entropy(TensorView logits,
    const TrainingBatch& batch, CrossEntropyOptions options = {});
} // namespace cx::tensor
