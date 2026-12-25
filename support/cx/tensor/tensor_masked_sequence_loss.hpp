// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "loss.hpp"
#include "training_batch.hpp"
#include <vector>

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

// Copy logical rank-2 U8 sequence mask into owning byte values; validates
// exact expected shape, backing storage and binary entries, even for strided views.
Result<std::vector<std::uint8_t>> sequence_mask_values(TensorView mask, const Shape& expected);

// Explicit U8 tensor mask, including noncontiguous valid layouts. Separate
// name keeps the existing empty byte-span calling convention unambiguous.
Result<MaskedSequenceLoss> masked_sequence_cross_entropy_with_mask(TensorView logits,
    std::span<const std::size_t> labels,TensorView mask,CrossEntropyOptions options={});

// TrainingBatch's per-row lengths exclude its right padding, independently
// of the chosen pad token or ignore-label sentinel.
Result<MaskedSequenceLoss> masked_sequence_cross_entropy(TensorView logits,
    const TrainingBatch& batch, CrossEntropyOptions options = {});
} // namespace cx::tensor
