#pragma once

#include "tensor.hpp"

namespace cx::tensor {

enum class ActivationOp { sigmoid, silu, gelu, tanh, relu };

// Applies an elementwise F32 activation and returns a contiguous owning tensor
// with the same logical shape as input. GELU uses the erf form. NaNs propagate;
// SiLU/GELU at negative infinity use their negative-zero limiting value.
// ReLU returns positive zero for nonpositive inputs.
Result<Tensor> activate(TensorView input, ActivationOp operation,
                        std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
