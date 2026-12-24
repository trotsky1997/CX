// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <stop_token>

namespace cx::tensor {

// Computes dy - exp(y) * sum(dy) independently along axis. y contains the
// output log probabilities of log_softmax, and dy is the explicit upstream
// gradient. Both views must be F32 with identical logical shapes. Strided
// views are supported. The result owns contiguous F32 storage.
// Arithmetic follows IEEE behavior for non-finite values.
Result<Tensor> log_softmax_backward(
    TensorView y, TensorView dy, std::size_t axis,
    std::size_t max_bytes = default_max_bytes,
    std::stop_token stop = {});

} // namespace cx::tensor
