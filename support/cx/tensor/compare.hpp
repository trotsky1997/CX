// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor.hpp"

namespace cx::tensor {

enum class CompareOp { eq, ne, lt, le, gt, ge };

// Elementwise f32 comparison with NumPy-style right-aligned broadcasting.
// The result is a u8 tensor containing only 0 or 1.
Result<Tensor> compare(CompareOp op, TensorView lhs, TensorView rhs);

// Select from f32 branches using a broadcastable u8 mask (zero is false).
Result<Tensor> where(TensorView mask, TensorView when_true, TensorView when_false);

// Classify each f32 input element, returning a u8 tensor containing 0 or 1.
Result<Tensor> isfinite(TensorView input);
Result<Tensor> isnan(TensorView input);

} // namespace cx::tensor
