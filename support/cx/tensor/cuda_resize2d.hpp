// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "resize2d.hpp"

namespace cx::tensor {

// Resizes a dense NCHW F32 tensor on CUDA and returns an owning CPU tensor.
// Input views are packed on the CPU when their strides are not dense. The
// operation transfers the input to the device and the result back to the CPU.
Result<Tensor> cuda_resize2d(TensorView input, const Resize2dOptions& options,
                             Resize2dMethod method);
Result<Tensor> cuda_resize2d_nearest(TensorView input, const Resize2dOptions& options);
Result<Tensor> cuda_resize2d_bilinear(TensorView input, const Resize2dOptions& options);

} // namespace cx::tensor
