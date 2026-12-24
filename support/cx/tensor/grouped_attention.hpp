#pragma once

#include "tensor.hpp"
#include <optional>

namespace cx::tensor {

struct GroupedAttentionOptions {
    bool causal = false;
    std::optional<TensorView> additive_mask;
    std::size_t causal_offset = 0;
    std::size_t max_bytes = default_max_bytes;
};

// F32 Q [batch, query_heads, queries, depth], K [batch, kv_heads, keys, depth],
// V [batch, kv_heads, keys, value_depth]. Consecutive query heads share a KV head.
// The mask broadcasts to [batch, query_heads, queries, keys].
// Causal exclusions and negative-infinity mask entries are hard exclusions.
// Empty or fully excluded rows produce zeros. NaN logits propagate, positive
// infinities share probability, and all-negative-infinity logits are uniform.
Result<Tensor> grouped_attention(
    TensorView query, TensorView key, TensorView value,
    GroupedAttentionOptions options = {});

} // namespace cx::tensor
