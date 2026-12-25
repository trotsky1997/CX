// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstddef>
#include <span>
#include <stop_token>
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

struct GradientClipNormResult {
    std::vector<Tensor> gradients;
    double total_norm = 0.0; // L2 norm before clipping, across every operand.
    double scale = 1.0;
};

// Global L2 gradient clipping, with one scale for all tensors. Nonfinite
// gradients/bound are rejected; zero bound is valid and no inputs mutate.
// Returned tensors own their storage; zero/empty gradient sets have norm 0.
Result<GradientClipNormResult> clip_grad_norm(std::span<const TensorView> gradients,
    double max_norm, std::stop_token stop = {});

} // namespace cx::tensor
