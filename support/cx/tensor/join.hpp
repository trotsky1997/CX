#pragma once
#include "tensor.hpp"
#include <span>

namespace cx::tensor {

// Concatenate tensors of any matching supported dtype along an existing axis.
// Inputs must have the same rank and matching extents on every other axis.
// Copies original element bytes into an owning tensor; no dtype promotion.
Result<Tensor> concatenate(std::span<const TensorView> inputs, std::size_t axis,
                           std::size_t max_bytes = default_max_bytes);

// Insert an axis and concatenate matching dtype tensors along it. Scalars are supported with
// axis == 0; otherwise axis may range from 0 through the input rank.
Result<Tensor> stack(std::span<const TensorView> inputs, std::size_t axis,
                     std::size_t max_bytes = default_max_bytes);

// Constant-pad each dimension by its corresponding before and after amounts.
Result<Tensor> pad(TensorView input, std::span<const std::size_t> before,
                   std::span<const std::size_t> after, float value,
                   std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
