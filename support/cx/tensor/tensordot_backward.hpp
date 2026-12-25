// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <span>
#include <utility>

namespace cx::tensor {

// Computes gradients with respect to both inputs of tensordot. The output
// gradient must have the shape produced by tensordot(a, b, axes_a, axes_b).
// Returned tensors have the respective input shapes and own contiguous F32
// storage. Inputs and output_gradient may be strided. Each gradient element
// uses F64 products and a compensated sum before one F32 narrowing; each
// result is bounded by max_bytes, with no output-sized accumulation workspace.
Result<std::pair<Tensor, Tensor>> tensordot_backward(
    TensorView a, TensorView b, TensorView output_gradient,
    std::span<const std::size_t> axes_a,
    std::span<const std::size_t> axes_b,
    std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
