// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstddef>
#include <span>

namespace cx::tensor {

// Contract corresponding axes of two F32 CPU tensors. Axes are zero-based,
// unique within each input, and paired in the supplied order. Each pair must
// have equal extents. The result contains the remaining axes of a followed by
// the remaining axes of b, in their original order.
// Empty axis lists produce an outer product. A full contraction produces a
// scalar. A contraction over a zero extent produces zeros.
// Inputs may be strided. Products and compensated sums use F64; the result
// is narrowed once to F32. The result owns contiguous storage, bounded by
// max_bytes. Errors are returned through Result.
Result<Tensor> tensordot(TensorView a, TensorView b,
                         std::span<const std::size_t> axes_a,
                         std::span<const std::size_t> axes_b,
                         std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
