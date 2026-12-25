// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor.hpp"
#include "where.hpp"

namespace cx::tensor {

enum class CompareOp { eq, ne, lt, le, gt, ge };

// Elementwise f32 comparison with NumPy-style right-aligned broadcasting.
// The result is a u8 tensor containing only 0 or 1.
Result<Tensor> compare(CompareOp op, TensorView lhs, TensorView rhs);

// Classify each f32 input element, returning a u8 tensor containing 0 or 1.
Result<Tensor> isfinite(TensorView input);
Result<Tensor> isnan(TensorView input);

} // namespace cx::tensor
