// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "scatter_reduce.hpp"
#include <optional>

namespace cx::tensor {

// Sum/mean currently have implementations; min/max return a typed invalid_shape error.
enum class ScatterBackwardOp { sum, mean, minimum, maximum };

struct ScatterGradients {
    std::optional<Tensor> base;
    std::optional<Tensor> updates;
};

// Gradients own their storage and have the original input shapes. Set either
// need flag to false to omit that gradient. Mean divides by the number of
// updates at each destination, plus one when include_base is true.
Result<ScatterGradients> scatter_reduce_backward(
    TensorView base, std::size_t axis, const Indices& indices,
    TensorView updates, TensorView output_gradient, ScatterBackwardOp op,
    bool include_base = true, bool need_base = true, bool need_updates = true,
    std::size_t max_bytes = default_max_bytes);

// Full indices name logical row-major elements of base. Their shape must
// match updates.shape, as in the full-index forward overload.
Result<ScatterGradients> scatter_reduce_backward(
    TensorView base, const Indices& indices, TensorView updates,
    TensorView output_gradient, ScatterBackwardOp op,
    bool include_base = true, bool need_base = true, bool need_updates = true,
    std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
