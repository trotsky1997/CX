// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "transformer_block.hpp"
#include "tensor_gated_feed_forward.hpp"

namespace cx::tensor {

// All views are borrowed CPU F32 storage and must remain valid during the call.
// Both normalization scales have shape [hidden].
struct GatedTransformerWeights {
    TransformerAttentionWeights attention;
    TensorView attention_norm;
    TensorView feed_forward_norm;
    GatedFeedForwardWeights feed_forward;
};

struct GatedTransformerOptions {
    std::size_t query_heads = 1;
    std::size_t kv_heads = 1;
    std::size_t depth = 1;
    float epsilon = 1e-5f;
    bool causal = true;
    std::optional<TensorView> additive_mask;
    GatedFeedForwardOp operation = GatedFeedForwardOp::swiglu;
    std::size_t max_workspace_bytes = default_max_bytes;
    std::size_t max_output_bytes = default_max_bytes;
    std::stop_token stop_token;
};

// Computes y = x + attention(rms_norm(x) * attention_norm), followed by
// y + gated_feed_forward(rms_norm(y) * feed_forward_norm). Attention includes
// the output projection. Input and result have shape [batch, tokens, hidden].
// Attention uses native grouped-query attention and its hard causal exclusions.
// This CPU F32 block does not implement rotary embeddings, projection biases,
// KV caching, or an architecture-specific model format.
// Caller integration: include this header, construct GatedTransformerWeights
// from the four attention projections, two learned scale vectors, and three
// feed-forward projections, then call gated_transformer_block(input, weights,
// options). Link gated_transformer_block.cpp with the existing tensor operators.
Result<Tensor> gated_transformer_block(
    TensorView input, const GatedTransformerWeights& weights,
    const GatedTransformerOptions& options = {});

} // namespace cx::tensor
