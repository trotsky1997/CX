// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "loss_more.hpp"
#include <cstdint>
#include <span>

namespace cx::tensor {

// Mean squared error over included elements. Prediction and target must have
// equal logical F32 shapes. Tensor masks may be F32 or U8, match that shape, and contain only 0 or 1.
// Span masks use logical row-major order. Strided tensor views are supported.
// The gradient with respect to prediction owns contiguous F32 storage and is
// zero at excluded positions. Nonfinite inputs are rejected even when excluded.
// An empty reduction follows options.empty_policy.
Result<LossResult> masked_mean_squared_error(TensorView prediction, TensorView target,
                                            TensorView mask, MeanLossOptions options = {});

Result<LossResult> masked_mean_squared_error(TensorView prediction, TensorView target,
                                            std::span<const std::uint8_t> mask,
                                            MeanLossOptions options = {});

Result<LossResult> masked_mean_squared_error(TensorView prediction, TensorView target,
                                            std::span<const bool> mask,
                                            MeanLossOptions options = {});

} // namespace cx::tensor
