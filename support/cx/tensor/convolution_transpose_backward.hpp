// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "convolution_transpose.hpp"
#include <optional>
#include <stop_token>

namespace cx::tensor {

struct ConvTranspose2DGradients {
    Tensor input;
    Tensor weights;
    std::optional<Tensor> bias;
};

// Derivatives of conv_transpose2d with respect to its NCHW input, IOHW
// weights and optional [Cout] bias. The bias values are not needed.
// All operands must be f32 CPU views and may have arbitrary valid byte
// strides. output_gradient must have exactly the forward output shape.
// Gradients use compensated F64 products/sums before one F32 narrowing,
// and own independent contiguous storage. max_bytes applies to each
// allocation. compute_bias requests a gradient even if no forward bias was
// supplied. Cancellation is checked before allocation and during computation.
Result<ConvTranspose2DGradients> conv_transpose2d_backward(
    TensorView input, TensorView weights, TensorView output_gradient,
    const ConvTranspose2DOptions& options = {}, bool compute_bias = false,
    std::stop_token stop = {});

} // namespace cx::tensor
