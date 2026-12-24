#pragma once

#include "index_ops.hpp"
#include <optional>

namespace cx::tensor {

// Computes the embedding table gradient in logical token order.
// output_gradient has shape indices.shape followed by the embedding width.
// The result has shape [num_embeddings, width] and dtype F32.
// If padding_idx is supplied, occurrences of that index contribute nothing.
// Indices, including padding_idx, must be in [0, num_embeddings).
Result<Tensor> embedding_backward(const Indices& indices,
                                  TensorView output_gradient,
                                  std::size_t num_embeddings,
                                  std::optional<std::int64_t> padding_idx = std::nullopt,
                                  std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
