// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "gguf_model_loader.hpp"
#include "transformer_block.hpp"

#include <cstddef>
#include <string>

namespace cx::tensor {

// Explicit names for a bias-free, pre-RMSNorm, gated decoder layer.
// No tensor names are inferred from the architecture string.
struct GgufDecoderLayerNames {
    std::string query;
    std::string key;
    std::string value;
    std::string attention_output;
    std::string attention_norm;
    std::string feed_forward_norm;
    std::string gate;
    std::string up;
    std::string down;
};

struct GgufDecoderLayerOptions {
    std::size_t query_heads = 1;
    std::size_t kv_heads = 1;
    std::size_t depth = 1;
    float epsilon = 1e-5f;
    bool causal = true;
    std::size_t max_workspace_bytes = default_max_bytes;
    std::size_t max_output_bytes = default_max_bytes;
};

// Owns the loaded parameters and the complete declared architecture descriptor.
// Matrices retain their loaded CPU orientation. GGUF dimensions are fastest-first.
// Supported computation is scaled RMSNorm, grouped-query attention, residual,
// scaled RMSNorm, SiLU(gate) * up, down projection, and residual.
// RoPE, biases, KV caching, and architecture-specific variants are unsupported.
class GgufDecoderLayerMap {
    GgufArchitectureDescriptor architecture_;
    GgufModelParameter query_, key_, value_, output_, attention_norm_;
    GgufModelParameter ffn_norm_, gate_, up_, down_;
    GgufDecoderLayerOptions options_;
    std::size_t hidden_;
    std::size_t intermediate_;

    GgufDecoderLayerMap(GgufArchitectureDescriptor architecture,
        GgufModelParameter query, GgufModelParameter key, GgufModelParameter value,
        GgufModelParameter output, GgufModelParameter attention_norm,
        GgufModelParameter ffn_norm, GgufModelParameter gate,
        GgufModelParameter up, GgufModelParameter down,
        GgufDecoderLayerOptions options, std::size_t hidden, std::size_t intermediate);

public:
    GgufDecoderLayerMap(const GgufDecoderLayerMap&) = delete;
    GgufDecoderLayerMap& operator=(const GgufDecoderLayerMap&) = delete;
    GgufDecoderLayerMap(GgufDecoderLayerMap&&) noexcept = default;
    GgufDecoderLayerMap& operator=(GgufDecoderLayerMap&&) noexcept = default;

    static Result<GgufDecoderLayerMap> load(const GgufModelLoader& loader,
        const GgufDecoderLayerNames& names, GgufDecoderLayerOptions options = {});

    const GgufArchitectureDescriptor& architecture() const noexcept { return architecture_; }
    const GgufDecoderLayerOptions& options() const noexcept { return options_; }
    std::size_t hidden_size() const noexcept { return hidden_; }
    std::size_t intermediate_size() const noexcept { return intermediate_; }
    const GgufModelParameter& query() const noexcept { return query_; }
    const GgufModelParameter& key() const noexcept { return key_; }
    const GgufModelParameter& value() const noexcept { return value_; }
    const GgufModelParameter& attention_output() const noexcept { return output_; }
    const GgufModelParameter& attention_norm() const noexcept { return attention_norm_; }
    const GgufModelParameter& feed_forward_norm() const noexcept { return ffn_norm_; }
    const GgufModelParameter& gate() const noexcept { return gate_; }
    const GgufModelParameter& up() const noexcept { return up_; }
    const GgufModelParameter& down() const noexcept { return down_; }

    // Input and output are [batch, tokens, hidden]. The actual computation
    // uses gated_transformer_block. A stop request cancels the operation.
    Result<Tensor> forward(TensorView input, std::stop_token stop = {}) const;
};

} // namespace cx::tensor
