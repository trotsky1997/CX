// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstddef>
#include <utility>

namespace cx::tensor {

// Computes gradients of cosine_similarity with respect to lhs and rhs.
// output_gradient must have exactly the forward output shape for axis and
// keep_dims. Inputs and output_gradient may be strided. Results own contiguous
// F32 storage and have the original input shapes, with broadcast contributions
// summed into each input. When either norm is <= epsilon, both gradients are
// zero for that vector. NaN inputs propagate to both gradients for the vector.
Result<std::pair<Tensor, Tensor>> cosine_similarity_backward(
    TensorView lhs, TensorView rhs, TensorView output_gradient,
    std::ptrdiff_t axis = -1, bool keep_dims = false, double epsilon = 0.0,
    std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
