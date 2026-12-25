// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "multihead_attention.hpp"
#include <optional>

namespace cx::tensor {

struct MultiheadAttentionBackwardResult {
    Tensor query;
    Tensor key;
    Tensor value;
    // Present only when requested and an additive mask was supplied.
    std::optional<Tensor> additive_mask;
};

struct MultiheadAttentionBackwardOptions {
    bool causal = false;
    std::optional<TensorView> additive_mask;
    std::size_t causal_offset = 0;
    bool compute_mask_gradient = false;
    std::size_t max_bytes = default_max_bytes;
    std::stop_token stop_token;
};

// CPU F32 backward for multihead_attention. Shapes are Q [B,Hq,Q,D],
// K [B,Hkv,K,D], V [B,Hkv,K,Dv], and upstream [B,Hq,Q,Dv]. Query heads
// are grouped evenly over KV heads. The mask, when present, broadcasts to
// [B,Hq,Q,K]; its gradient has the mask's original shape and sums broadcast
// contributions. Causal and negative-infinity mask exclusions have zero
// gradient. Rows with no allowed keys have zero gradients. Input data and
// upstream gradients must be finite; mask values may additionally be -inf.
// Value-gradient contributions across query heads/rows accumulate in compensated F64
// before returning F32; unrepresentable final dV returns overflow.
// All returned tensors and temporary workspace, including dV accumulation,
// share the max_bytes budget.
// Cancellation or any error discards all partial results.
Result<MultiheadAttentionBackwardResult> multihead_attention_backward(
    TensorView query, TensorView key, TensorView value, TensorView upstream,
    MultiheadAttentionBackwardOptions options = {});

} // namespace cx::tensor
