#pragma once

#include "activation.hpp"
#include <stop_token>

namespace cx::tensor {

// Computes output_gradient * activation'(input) elementwise. Both views must
// be F32 and have the same logical shape. The result owns contiguous storage.
Result<Tensor> activation_backward(TensorView input,
                                    TensorView output_gradient,
                                    ActivationOp operation,
                                    std::size_t max_bytes = default_max_bytes,
                                    std::stop_token stop = {});

} // namespace cx::tensor
