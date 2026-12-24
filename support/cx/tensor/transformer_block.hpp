// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include "activation.hpp"
#include <optional>
#include <stop_token>

namespace cx::tensor {

// All tensors are borrowed CPU F32 views. The caller retains their storage
// for the duration of the call. The result owns its contiguous storage.
// Input and output are [batch, tokens, hidden]. Weight matrices use [in, out]
// orientation. Q is [hidden, query_heads * depth], K and V are
// [hidden, kv_heads * depth], and output is [query_heads * depth, hidden].
// query_heads must be a positive multiple of kv_heads. All dimensions must
// be positive. No projection biases or learned normalization scales are used.
struct TransformerAttentionWeights {
    TensorView query;
    TensorView key;
    TensorView value;
    TensorView output;
};

// Optional feed-forward sublayer. Up is [hidden, intermediate] and down is
// [intermediate, hidden]. Activation is applied between the two projections.
struct TransformerFeedForward {
    TensorView up;
    TensorView down;
    ActivationOp activation = ActivationOp::gelu;
};

struct TransformerBlockOptions {
    std::size_t query_heads = 1;
    std::size_t kv_heads = 1;
    std::size_t depth = 1;
    float epsilon = 1e-5f;
    bool causal = true;
    // Broadcastable to [batch, query_heads, tokens, tokens].
    std::optional<TensorView> additive_mask;
    std::optional<TransformerFeedForward> feed_forward;
    // Limits cumulative intermediate tensor payloads and the allowance given
    // to attention for its own working storage. Excludes borrowed inputs and
    // the returned output. This is a payload budget, not a process RSS limit.
    std::size_t max_workspace_bytes = default_max_bytes;
    std::size_t max_output_bytes = default_max_bytes;
    std::stop_token stop_token;
};

// Computes y = x + attention(rms_norm(x)) projected through the output weight.
// If feed_forward is present, returns y + down(activation(up(rms_norm(y)))).
// RMS normalization is over the last dimension. Attention uses explicit
// query/KV heads and the supplied causal flag and additive mask. Cancellation
// returns ErrorCode::cancelled without publishing a partial result.
Result<Tensor> transformer_block(TensorView input,
                                 const TransformerAttentionWeights& weights,
                                 const TransformerBlockOptions& options = {});

} // namespace cx::tensor
