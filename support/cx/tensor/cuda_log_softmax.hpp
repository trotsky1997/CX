#pragma once

#include "tensor.hpp"
#include <cstddef>

namespace cx::tensor {

// Computes F32 log-softmax independently along axis. Strided host views are
// packed before transfer. NaN propagates across a slice. Positive infinities
// share probability equally, and all-negative-infinity slices are uniform.
// Empty tensors retain their shape. The result owns its storage.
Result<Tensor> cuda_log_softmax(TensorView input, std::size_t axis);

} // namespace cx::tensor
