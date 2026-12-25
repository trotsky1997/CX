// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "group_norm.hpp"
#include <stop_token>

namespace cx::tensor {

// All gradients own contiguous F32 storage. Parameter gradients have shape [C].
struct GroupNormBackwardResult {
    Tensor input_gradient;
    Tensor scale_gradient;
    Tensor bias_gradient;
};

// Differentiate group_norm(input, groups, scale, bias, epsilon).
// input and output_gradient must have identical NCHW shapes. Scale and bias
// must be F32 vectors of length C. All borrowed views may be strided.
// Statistics use population variance, independently for each sample and group.
// Gradient reductions use compensated F64 before narrowing results to F32.
// Empty inputs produce empty input gradients and zero parameter gradients.
// Nonfinite values, invalid epsilon and zero normalization denominators are
// rejected, consistent with the forward operator. Cancellation returns an error.
Result<GroupNormBackwardResult> group_norm_backward(
    TensorView input, TensorView output_gradient, std::size_t groups,
    TensorView scale, TensorView bias, float epsilon, std::stop_token stop = {});

} // namespace cx::tensor
