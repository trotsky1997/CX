#pragma once

#include "tensor.hpp"
#include <optional>
#include <span>

namespace cx::tensor {

struct AttentionMaskOptions {
    bool causal = false;
    std::size_t causal_offset = 0;
    // When causal, the number of visible positions ending at the query,
    // including the query position. Otherwise, the radius is window - 1.
    std::optional<std::size_t> window;
    std::size_t max_bytes = default_max_bytes;
};

// Creates an owning F32 additive mask of shape [batch, 1, queries, keys].
// Lengths describe the valid prefix of each padded batch element.
// Query position q has absolute position causal_offset + q; key positions
// start at zero. Allowed entries are 0, excluded entries are -infinity.
// Padded queries and keys are always excluded.
// Length arrays must have equal sizes and fit their respective dimensions.
// A supplied window must be positive. Invalid arguments throw
// std::invalid_argument; allocation failures are returned through Result.
Result<Tensor> make_attention_mask(
    std::span<const std::size_t> query_lengths,
    std::span<const std::size_t> key_lengths,
    std::size_t queries, std::size_t keys,
    AttentionMaskOptions options = {});

} // namespace cx::tensor
