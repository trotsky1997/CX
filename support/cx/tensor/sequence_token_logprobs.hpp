// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "log_softmax.hpp"
#include <cstdint>
#include <span>

namespace cx::tensor {

// Selected token log probabilities for logits shaped [batch,time,vocab].
// values has shape [batch,time]; gradient has the original logits shape and
// is the derivative of sum(upstream[i] * values[i]) with respect to logits.
// Unsupervised positions have value 0 and an all-zero gradient slice.
struct SequenceTokenLogProbabilities {
    Tensor values;
    Tensor gradient;
};

// Extracts log_softmax(logits)[b,t,labels[b,t]] and its weighted gradient.
// labels and optional mask are row-major [batch,time]. A zero mask entry
// excludes the position; mask entries must be 0 or 1. upstream_weights is
// optional and, when supplied, contains one multiplier per position. Excluded
// positions are ignored, including their labels and upstream weights.
//
// Caller integration: pass CPU F32 [batch,time,vocab] logits, row-major labels,
// and (optionally) the same position mask and per-position upstream weights;
// consume the two owning tensors in the returned result.
Result<SequenceTokenLogProbabilities> sequence_token_log_probabilities(
    TensorView logits,
    std::span<const std::size_t> labels,
    std::span<const std::uint8_t> mask = {},
    std::span<const float> upstream_weights = {});

} // namespace cx::tensor
