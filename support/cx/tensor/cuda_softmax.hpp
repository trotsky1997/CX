#pragma once

#include "tensor.hpp"
#include <cstddef>

namespace cx::tensor {

// Computes F32 softmax along axis. Strided host views are packed before transfer.
// NaN propagates across a slice; positive infinities share probability equally;
// an all-negative-infinity slice is uniform.
Result<Tensor> cuda_softmax(TensorView input, std::size_t axis);

} // namespace cx::tensor
