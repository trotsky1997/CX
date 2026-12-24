// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// Adaptive pooling operates on NCHW rank-4 CPU tensors. Each output element
// pools the input window [floor(i*input/output), ceil((i+1)*input/output))
// independently along each spatial axis. Windows can overlap, including when
// the requested output is larger than the input. CPU adaptive pooling supports
// f32 tensors.
Result<Shape> adaptive_pool2d_shape(const Shape& input,
                                    std::size_t output_height,
                                    std::size_t output_width);
Result<Tensor> max_adaptive_pool2d(TensorView input,
                                   std::size_t output_height,
                                   std::size_t output_width);
Result<Tensor> average_adaptive_pool2d(TensorView input,
                                       std::size_t output_height,
                                       std::size_t output_width);

} // namespace cx::tensor
