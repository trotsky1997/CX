// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cstddef>

namespace cx::tensor {

// Normalize each slice along axis. Inputs must be F32 and epsilon must be
// finite and nonnegative. Results own their storage and retain the input shape.
// Non-finite input values follow IEEE-754 arithmetic, as in the CPU operations.
Result<Tensor> cuda_layer_norm(TensorView input, std::size_t axis, float epsilon);
Result<Tensor> cuda_rms_norm(TensorView input, std::size_t axis, float epsilon);

} // namespace cx::tensor
