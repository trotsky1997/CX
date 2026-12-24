// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "multihead_kv_cache.hpp"
#include "matmul.hpp"
#include "rope.hpp"
#include <optional>
#include <stop_token>

namespace cx::tensor {

// Projected inputs use F32 shapes Q=[batch, query_heads, tokens, depth],
// K=[batch, kv_heads, tokens, depth], V=[batch, kv_heads, tokens, value_depth].
// The output weight is [query_heads * value_depth, hidden], and residual is
// [batch, tokens, hidden]. All matrices are borrowed for the duration of the
// call. The returned tensor owns its storage.
struct CachedDecoderStepWeights {
    TensorView output;
};

struct CachedDecoderStepOptions {
    std::size_t query_heads = 1;
    std::size_t depth = 1;
    bool rotary = false;
    std::size_t rotary_dimension = 0;
    double rotary_theta = 10000.0;
    bool causal = true;
    std::size_t max_workspace_bytes = default_max_bytes;
    std::size_t max_output_bytes = default_max_bytes;
    std::stop_token stop_token;
};

// Attends projected queries against the active cache plus projected keys and
// values, then applies output projection and adds residual. The cache is
// published only after every operation succeeds. Callers should include this
// header and invoke cached_decoder_step(residual, query, key, value, cache,
// weights, options). CX::Tensor and the cx-tensor native package provide it.
Result<Tensor> cached_decoder_step(
    TensorView residual, TensorView query, TensorView key, TensorView value,
    MultiheadKvCache& cache, const CachedDecoderStepWeights& weights,
    const CachedDecoderStepOptions& options = {});

} // namespace cx::tensor
