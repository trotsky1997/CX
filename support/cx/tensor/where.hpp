// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor.hpp"

namespace cx::tensor {

// Selects element bytes from when_true where mask is nonzero, otherwise from
// when_false. All three inputs use right-aligned NumPy-style broadcasting.
// The branches must have the same dtype; the result keeps that dtype and the
// selected branch's bytes exactly. Any nonzero u8 mask value means true.
Result<Tensor> where(TensorView mask, TensorView when_true, TensorView when_false,
                     std::size_t max_bytes = default_max_bytes);

// Convenience for selecting a scalar f32 fill value at masked positions.
Result<Tensor> masked_fill_f32(TensorView input, TensorView mask, float value,
                               std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
