// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstddef>
#include <span>
#include <vector>

namespace cx::tensor {

enum class ClipValueNaNPolicy {
    reject,
    preserve
};

struct GradientClipValueResult {
    std::vector<Tensor> gradients;
    std::size_t clipped_elements = 0;
};

// Return owned F32 tensors in input order, clipping each value to [-bound, bound].
// The bound must be finite and nonnegative. Infinities are clipped to the bound.
// NaNs cause failure by default, or are copied unchanged with the preserve policy.
// Count only elements whose values exceed the bound. Inputs are never modified.
Result<GradientClipValueResult> clip_grad_value(
    std::span<const TensorView> gradients, float bound,
    ClipValueNaNPolicy nan_policy = ClipValueNaNPolicy::reject);

} // namespace cx::tensor
