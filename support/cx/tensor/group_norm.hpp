// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// CPU F32 normalization of rank-four NCHW tensors. All parameter tensors
// must be rank-one F32 vectors of length C. Results own their storage and
// have the same shape as the input. Borrowed strided views are supported.
//
// Empty tensors are accepted when C is positive. Parameters are still
// validated. Epsilon must be finite and nonnegative. Nonfinite input or
// parameter values and negative supplied variances are rejected. A nonempty
// normalization with zero variance and zero epsilon is rejected. Computation
// uses double intermediates and converts the affine result to F32.
//
// Normalize each sample independently over contiguous channel groups and
// their H and W dimensions. Variance is the population variance. Groups must
// be positive and divide C. Apply scale[c] and bias[c] after normalization.
Result<Tensor> group_norm(TensorView input, std::size_t groups,
                          TensorView scale, TensorView bias, float epsilon);

// Inference only. Normalize using the supplied per-channel mean and
// population variance, then apply scale[c] and bias[c]. No statistics are
// computed from the input and no running statistics are updated.
Result<Tensor> batch_norm(TensorView input, TensorView scale, TensorView bias,
                          TensorView mean, TensorView variance, float epsilon);

} // namespace cx::tensor
