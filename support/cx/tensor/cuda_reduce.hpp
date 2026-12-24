#pragma once

#include "reduce.hpp"

namespace cx::tensor {

// F32 CUDA reductions with the same shape and empty-group rules as reduce().
Result<Tensor> cuda_reduce(TensorView input, ReduceOp op,
                           std::optional<std::size_t> axis = std::nullopt,
                           bool keep_dims = false);

} // namespace cx::tensor
