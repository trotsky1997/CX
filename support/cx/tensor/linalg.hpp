// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"

namespace cx::tensor {

enum class Triangle { lower, upper };

// Compute a Cholesky factor of a square, symmetric positive definite f32 matrix.
// The result is owning and has the same logical shape as input. The unused
// triangle is zeroed. Input may be a strided or transposed view.
// Internal F64 factor workspace is separately bounded by default_max_bytes;
// the owning F32 result is bounded by max_bytes.
Result<Tensor> cholesky(TensorView input,
                        Triangle triangle = Triangle::lower,
                        std::size_t max_bytes = default_max_bytes);

// Solve op(A) X = rhs for a triangular f32 A. rhs may have shape [n] or
// [n, columns]. A and rhs may be strided views; the returned tensor is owning.
// When transpose is true, solve with A transpose.
Result<Tensor> triangular_solve(TensorView a, TensorView rhs,
                                Triangle triangle = Triangle::lower,
                                bool transpose = false,
                                std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
