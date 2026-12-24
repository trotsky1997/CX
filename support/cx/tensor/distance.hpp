// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstddef>

namespace cx::tensor {

// F32 operations over a single axis of the broadcast input shape. Dimensions
// align from the right, including the reduction axis. A singleton dimension
// is repeated as needed. The output is an owning F32 tensor with that axis
// removed, or retained with extent 1 when keep_dims is true.
//
// Negative axes count from the end of the broadcast shape. Scalars have no
// valid axis. Inputs may be strided or sliced views. Products, differences,
// and sums are computed in double precision before conversion to F32.
// Empty vectors have dot and distance zero.
Result<Tensor> dot(TensorView lhs, TensorView rhs, std::ptrdiff_t axis = -1,
                   bool keep_dims = false);
Result<Tensor> l1_distance(TensorView lhs, TensorView rhs,
                           std::ptrdiff_t axis = -1, bool keep_dims = false);
Result<Tensor> l2_distance(TensorView lhs, TensorView rhs,
                           std::ptrdiff_t axis = -1, bool keep_dims = false);

// Returns zero when either vector has norm <= epsilon. Epsilon must be
// finite and nonnegative. The default detects exactly zero norms. NaNs in
// either vector propagate to the result, including in zero-norm cases.
Result<Tensor> cosine_similarity(TensorView lhs, TensorView rhs,
                                 std::ptrdiff_t axis = -1,
                                 bool keep_dims = false, double epsilon = 0.0);

} // namespace cx::tensor
