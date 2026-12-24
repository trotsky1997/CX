#pragma once

#include "tensor.hpp"
#include <optional>

namespace cx::tensor {

enum class ReduceOp { sum, mean, maximum, minimum };

// Reduces F32 values in logical row-major order. A missing axis reduces the
// whole tensor to a scalar (shape {}), or all-one extents with keep_dims.
// With an axis, keep_dims retains that
// axis with extent 1. Empty sum reductions produce zero; empty mean/maximum/
// minimum reductions whose output contains elements return an error. Empty
// outputs are valid. NaNs propagate: any NaN in a reduction group produces
// a quiet NaN for that group. Out-of-range axes and non-F32 inputs return an
// error. Sums are accumulated in double precision before conversion to F32.
Result<Tensor> reduce(TensorView input, ReduceOp op,
                      std::optional<std::size_t> axis = std::nullopt,
                      bool keep_dims = false);

} // namespace cx::tensor
