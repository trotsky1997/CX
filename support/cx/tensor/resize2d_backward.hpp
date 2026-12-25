// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "resize2d.hpp"
#include <stop_token>

namespace cx::tensor {

// NCHW CPU F32 gradients. The input supplies the source shape and layout.
// output_gradient must match resize2d_shape(input.shape(), options).
// Both views may be strided, including zero strides. The returned gradient
// is owning and contiguous, with the same logical shape as input.
// Per-source gradient sums use compensated F64 before one F32 narrowing.
Result<Tensor> resize2d_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, Resize2dMethod method,
    std::size_t max_bytes = default_max_bytes, std::stop_token stop = {});

Result<Tensor> resize2d_nearest_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, std::size_t max_bytes = default_max_bytes,
    std::stop_token stop = {});
Result<Tensor> resize2d_bilinear_backward(TensorView input, TensorView output_gradient,
    const Resize2dOptions& options, std::size_t max_bytes = default_max_bytes,
    std::stop_token stop = {});

} // namespace cx::tensor
