// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstddef>
#include <stop_token>

namespace cx::tensor {

// Computes the F32 L2 vector norm along `axis`. Negative axes count from the
// end of the input shape; scalars have no valid axis. Inputs may be strided
// or sliced views. When `keep_dims` is true, the reduced axis is retained with
// extent 1; otherwise it is removed. Squares and sums are accumulated in double
// precision before taking the square root and converting to F32. Empty vectors
// produce norm 0. NaNs in a vector propagate to the result.
Result<Tensor> l2_norm(TensorView input,
                       std::ptrdiff_t axis = -1,
                       bool keep_dims = false);

// Same owning result with cooperative cancellation during slice traversal.
Result<Tensor> l2_norm(TensorView input, std::ptrdiff_t axis, bool keep_dims,
                       std::stop_token stop);

// Computes the analytic input gradient for `l2_norm` along `axis`.
// `output_gradient` must be F32 with shape matching `l2_norm(input, axis, keep_dims)`.
// `epsilon` must be finite and nonnegative; when a vector's norm is <= epsilon
// (and neither the vector nor its output gradient contains NaN), the gradient
// for that vector is zero. The returned F32 tensor owns its storage.
Result<Tensor> l2_norm_backward(TensorView input,
                                TensorView output_gradient,
                                std::ptrdiff_t axis = -1,
                                bool keep_dims = false,
                                double epsilon = 0.0);

Result<Tensor> l2_norm_backward(TensorView input, TensorView output_gradient,
                                std::ptrdiff_t axis, bool keep_dims, double epsilon,
                                std::stop_token stop);

} // namespace cx::tensor
