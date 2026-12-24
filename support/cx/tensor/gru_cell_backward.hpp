// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "recurrent.hpp"

namespace cx::tensor {

struct GruCellBackwardResult {
    Tensor input;          // [batch, input_size]
    Tensor previous_hidden;// [batch, hidden]
    Tensor input_weights;  // [3 * hidden, input_size]
    Tensor recurrent_weights;// [3 * hidden, hidden]
    std::optional<Tensor> input_bias;
    std::optional<Tensor> recurrent_bias;
};

// CPU F32 backward for gru_cell. Upstream has shape [batch, hidden].
// Gate rows use ZRN order. The candidate recurrent projection uses
// reset_hidden[k] = reset[k] * previous_hidden[k].
// Bias gradients are returned for each supplied bias, with batch sums.
// Returned tensors own contiguous storage. max_bytes applies per tensor.
Result<GruCellBackwardResult> gru_cell_backward(
    TensorView input, TensorView previous_hidden, const GruWeights& weights,
    TensorView upstream, std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
