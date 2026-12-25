// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "loss_more.hpp"
#include <cstdint>
#include <span>

namespace cx::tensor {

// Masked Huber loss and analytic gradient with respect to prediction.
// Requires equal logical F32 shapes for prediction and target, finite strictly
// positive delta, and an explicit F32 or U8 tensor mask matching the logical element layout with
// 0 (excluded) / 1 (included) validity. Supports strided TensorView inputs;
// gradient owns contiguous F32 storage with zeros at excluded positions.
// Reduction is the arithmetic mean over included elements; nonfinite inputs
// are rejected even at excluded positions and in zero-reduction mode.
Result<LossResult> masked_huber_loss(TensorView prediction, TensorView target,
                                    TensorView mask, float delta,
                                    MeanLossOptions options = {});

Result<LossResult> masked_huber_loss(TensorView prediction, TensorView target,
                                    std::span<const std::uint8_t> mask,
                                    float delta, MeanLossOptions options = {});

Result<LossResult> masked_huber_loss(TensorView prediction, TensorView target,
                                    std::span<const bool> mask, float delta,
                                    MeanLossOptions options = {});

} // namespace cx::tensor
