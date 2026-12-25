#pragma once

#include "tensor.hpp"
#include <optional>
#include <stop_token>

namespace cx::tensor {

struct MultiheadAttentionOptions {
    bool causal = false;
    std::optional<TensorView> additive_mask;
    std::size_t causal_offset = 0;
    // Bounds owning output plus one reused score/visibility workspace row.
    std::size_t max_bytes = default_max_bytes;
    std::stop_token stop_token;
};

// F32 Q [batch, query_heads, queries, depth], K [batch, kv_heads, keys, depth],
// V [batch, kv_heads, keys, value_depth]. Query heads must be a positive
// multiple of KV heads. Consecutive query heads share one KV head.
// The owning output has shape [batch, query_heads, queries, value_depth].
// An additive mask broadcasts to [batch, query_heads, queries, keys].
// Causal and negative-infinity mask exclusions are hard exclusions.
// Empty or fully excluded key rows produce zeros. NaN logits propagate;
// positive infinities share probability, and all-negative-infinity logits
// are uniform. Cancellation discards the output and returns a typed error.
Result<Tensor> multihead_attention(
    TensorView query, TensorView key, TensorView value,
    MultiheadAttentionOptions options = {});

} // namespace cx::tensor
