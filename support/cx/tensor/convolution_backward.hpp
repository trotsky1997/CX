// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "convolution.hpp"
#include <optional>
#include <stop_token>

namespace cx::tensor {

struct Conv2DGradients {
    Tensor input;
    Tensor weights;
    std::optional<Tensor> bias;
};

// Derivative of the actual NCHW/OIHW cross-correlation. All borrowed operands
// are f32 and may be strided; gradients own independent contiguous storage.
// output_gradient must exactly match conv2d_shape(input, weights, options).
// Products and compensated F64 sums narrow once per gradient element.
// compute_bias requests [O] sums; the forward bias value is not needed.
Result<Conv2DGradients> conv2d_backward(TensorView input, TensorView weights,
    TensorView output_gradient, const Conv2DOptions& options = {},
    bool compute_bias = false, std::stop_token stop = {});

} // namespace cx::tensor
