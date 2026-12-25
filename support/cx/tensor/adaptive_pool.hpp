// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <stop_token>

namespace cx::tensor {

// Adaptive pooling operates on NCHW rank-4 CPU tensors. Each output element
// pools the input window [floor(i*input/output), ceil((i+1)*input/output))
// independently along each spatial axis. Windows can overlap, including when
// the requested output is larger than the input. CPU adaptive pooling supports
// f32 tensors. Average pooling uses compensated F64 sums before narrowing.
Result<Shape> adaptive_pool2d_shape(const Shape& input,
                                    std::size_t output_height,
                                    std::size_t output_width);
Result<Tensor> max_adaptive_pool2d(TensorView input,
                                   std::size_t output_height,
                                   std::size_t output_width);
Result<Tensor> average_adaptive_pool2d(TensorView input,
                                       std::size_t output_height,
                                       std::size_t output_width);

// Each upstream value is spread over exactly its forward window;
// overlapping windows accumulate in compensated F64. The accumulator workspace
// is bounded by default_max_bytes. Returns an owning F32 gradient.
Result<Tensor> average_adaptive_pool2d_backward(TensorView input,
    TensorView output_gradient, std::size_t output_height,
    std::size_t output_width, std::stop_token stop = {});

// Max windows select the first row-major maximum; NaN windows
// have no defined derivative and return unsupported.
Result<Tensor> max_adaptive_pool2d_backward(TensorView input,
    TensorView output_gradient, std::size_t output_height,
    std::size_t output_width, std::stop_token stop = {});

} // namespace cx::tensor
