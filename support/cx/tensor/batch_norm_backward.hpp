// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "batch_norm.hpp"
#include <stop_token>

namespace cx::tensor {

// Channel gradient reductions use compensated F64 before final F32 narrowing.

// All gradients own contiguous F32 storage. Scale and bias gradients have
// shape [C], where C is the size of the selected channel axis.
struct BatchNormBackwardResult {
    Tensor input_gradient;
    Tensor scale_gradient;
    Tensor bias_gradient;
};

// Differentiate batch_norm_training. Statistics are population statistics
// over all axes except channel_axis. Input, output_gradient, and scale must
// have F32 dtype; input and output_gradient must have identical shapes, and
// scale must be a rank-one vector of length C. Borrowed views may be strided.
// Empty inputs return an empty input gradient and zero parameter gradients.
// Invalid values, invalid epsilon, zero normalization denominators, and
// cancellation return errors.
Result<BatchNormBackwardResult> batch_norm_training_backward(
    TensorView input, TensorView output_gradient, TensorView scale,
    float epsilon, std::size_t channel_axis = 1, std::stop_token stop = {});

// Differentiate batch_norm_inference using the supplied population mean and
// variance. Input, output_gradient, scale, mean, and variance must be F32;
// the input and output_gradient shapes must match, and each parameter must be
// a rank-one vector of length C. Borrowed views may be strided.
Result<BatchNormBackwardResult> batch_norm_inference_backward(
    TensorView input, TensorView output_gradient, TensorView scale,
    TensorView mean, TensorView variance, float epsilon,
    std::size_t channel_axis = 1, std::stop_token stop = {});

} // namespace cx::tensor
