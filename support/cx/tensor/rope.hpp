#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// Applies interleaved rotary positional embedding to an F32 tensor shaped
// [sequence, features] or [batch, sequence, features]. The rotary dimension
// must be even and no larger than the feature dimension. Features after it
// are copied unchanged. CPU phase construction uses long double and rejects
// positions beyond its consecutive-integer range on narrower platforms.
// The result owns its storage.
Result<Tensor> rope(TensorView input, std::size_t rotary_dimension,
                   std::size_t position_offset, double theta);

// The VJP of the rotation is its transpose (negative phase).
Result<Tensor> rope_backward(TensorView output_gradient,
                            std::size_t rotary_dimension,
                            std::size_t position_offset, double theta);
Result<void> validate_rope_shape(const Shape& shape, std::size_t rotary_dimension,
                                 std::size_t position_offset, double theta);

} // namespace cx::tensor
