#pragma once

#include "tensor.hpp"
#include <span>

namespace cx::tensor {

// Neural-network operations return owning F32 tensors with the input shape.
// Invalid axes, non-F32 inputs, invalid epsilon, and invalid embedding IDs
// return typed expected errors. Softmax propagates NaN
// across its slice; +infinity entries share probability equally, and an
// all-negative-infinity slice is uniform. Normalization follows IEEE-754
// arithmetic for non-finite input values.
Result<Tensor> softmax(TensorView input, std::size_t axis);
Result<Tensor> layer_norm(TensorView input, std::size_t axis, float epsilon);
Result<Tensor> rms_norm(TensorView input, std::size_t axis, float epsilon);
// Per-axis learnable affine parameters have exact shape [input.shape[axis]].
Result<Tensor> layer_norm_affine(TensorView input, TensorView scale, TensorView bias,
                                std::size_t axis, float epsilon);
Result<Tensor> rms_norm_affine(TensorView input, TensorView scale,
                              std::size_t axis, float epsilon);
Result<Tensor> embedding(TensorView table, std::span<const std::size_t> ids);

} // namespace cx::tensor
