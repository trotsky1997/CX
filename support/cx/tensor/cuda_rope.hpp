#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// Applies interleaved rotary positional embedding to an F32 tensor shaped
// [sequence, features] or [batch, sequence, features]. The rotary dimension
// must be even and no larger than features. Remaining features are copied.
// Positions start at position_offset and repeat for each batch. Strided
// inputs are packed on the host. The result owns contiguous CPU storage.
// The selected CUDA device is required even for empty tensors.
Result<Tensor> cuda_rope(TensorView input, std::size_t rotary_dimension,
                         std::size_t position_offset, double theta,
                         int device = 0, std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
