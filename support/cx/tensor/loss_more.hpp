// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "loss.hpp"

namespace cx::tensor {

enum class NonfiniteLossPolicy { error };

struct MeanLossOptions {
    EmptyLossPolicy empty_policy = EmptyLossPolicy::error;
    NonfiniteLossPolicy nonfinite_policy = NonfiniteLossPolicy::error;
};

// All losses require equal F32 shapes and support strided views. Reduction is
// the arithmetic mean over all logical elements. Gradients are with respect
// to prediction (logits for BCE) and own contiguous F32 storage.
// Nonfinite inputs are rejected, including in zero-reduction mode.
// Empty inputs either fail or return zero and an empty gradient.

// Targets must be in [0, 1]. Uses stable softplus and sigmoid expressions.
Result<LossResult> mean_bce_with_logits(TensorView logits, TensorView target,
                                        MeanLossOptions options = {});

Result<LossResult> mean_absolute_error(TensorView prediction, TensorView target,
                                      MeanLossOptions options = {});

// delta must be finite and strictly positive. For |prediction-target| <= delta,
// the element loss is 0.5 * difference^2. Outside that interval it is
// delta * (|difference| - 0.5 * delta).
Result<LossResult> mean_huber_loss(TensorView prediction, TensorView target,
                                  float delta, MeanLossOptions options = {});

} // namespace cx::tensor
