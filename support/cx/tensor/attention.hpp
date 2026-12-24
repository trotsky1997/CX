#pragma once

#include "tensor.hpp"
#include <optional>

namespace cx::tensor {

// Additive mask shapes broadcast against [batch, query_sequence, key_sequence].
// Rank-2 inputs are interpreted as batch=1 and produce rank-2 outputs.
struct AttentionOptions {
    bool causal = false;
    std::optional<TensorView> additive_mask;
    std::size_t causal_offset = 0; // Absolute query position zero, for cached prefixes.
    std::size_t max_bytes = default_max_bytes; // Output and one score-row workspace.
};

// Computes softmax(Q * transpose(K) / sqrt(features) + mask) * V.
// Q, K and V must be F32 rank-2 [sequence, features] or rank-3
// [batch, sequence, features]. Each rank-2 input has batch size one.
// Q/K features and K/V sequence lengths must match; V may have a different
// output feature width. A mask, when present, must be F32 and
// broadcastable to [batch, query_sequence, key_sequence].
// NaN logits produce NaN for that query's output. Positive-infinity logits
// share probability equally; unmasked all-negative-infinity logits are uniform.
// Causal exclusions and -infinity additive-mask values are hard exclusions.
// A query with no allowed keys produces zeros, even if excluded V contains NaN.
// Empty query sequences produce an empty output. Empty key/value sequences
// produce zeros for every query. Non-finite values in V follow IEEE arithmetic.
Result<Tensor> scaled_dot_product_attention(
    TensorView query, TensorView key, TensorView value,
    AttentionOptions options = {});

} // namespace cx::tensor
