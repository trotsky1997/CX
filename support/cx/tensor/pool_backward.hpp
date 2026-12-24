// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "pool.hpp"
#include <stop_token>

namespace cx::tensor {

// Owning contiguous F32 input gradients for the actual Pool2dOptions CPU
// forward operators. Borrowed input and upstream tensors may be strided.
// output_gradient must exactly match pool2d_shape(input.shape(), options).
// Max ties choose the first valid maximum in kernel row-major order. Windows
// containing a NaN return unsupported rather than invent an argmax derivative.
Result<Tensor> max_pool2d_backward(TensorView input, TensorView output_gradient,
    const Pool2dOptions& options = {}, std::stop_token stop = {});

// Every valid input sample receives upstream / divisor; padding never receives
// a gradient. The divisor is kernel_h*kernel_w when count_include_pad is true,
// otherwise the actual number of valid samples, matching average_pool2d.
Result<Tensor> average_pool2d_backward(TensorView input, TensorView output_gradient,
    const Pool2dOptions& options = {}, std::stop_token stop = {});

} // namespace cx::tensor
