// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstddef>

namespace cx::tensor {

// CUDA F32 group normalization of rank-four NCHW tensors.
// Scale and bias must be rank-one F32 tensors of length C.
// Groups must be positive and divide C. C must be positive.
// Each sample is normalized independently over each contiguous channel group
// and its H and W dimensions, using population variance and double intermediates.
// Epsilon must be finite and nonnegative. Nonfinite input and affine parameters
// are rejected. A nonempty group with zero variance and zero epsilon is rejected.
// Empty tensors are accepted when C is positive and the parameters are valid.
// Borrowed strided views are supported through packing. Results own their
// host storage and retain the input shape. CUDA work is completed before return.
Result<Tensor> cuda_group_norm(TensorView input, std::size_t groups,
                               TensorView scale, TensorView bias, float epsilon);

} // namespace cx::tensor
