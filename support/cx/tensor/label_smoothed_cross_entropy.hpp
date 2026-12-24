// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "loss.hpp"
#include <optional>
#include <stop_token>

namespace cx::tensor {

struct LabelSmoothedCrossEntropyOptions {
    float smoothing = 0.0f;
    std::size_t class_axis = 1;
    CrossEntropyOptions cross_entropy;
    std::stop_token stop;
};

// Targets follow the row-major order of the logits shape with class_axis removed.
// Each included target has probability (1 - smoothing) + smoothing / classes;
// every other class has probability smoothing / classes. Smoothing is in [0,1].
// The loss and logits gradient are averaged over included targets. Missing targets
// and ignored_id are excluded, with zero gradients. All logits must be finite.
// Empty included sets follow cross_entropy.empty_policy. Cancellation returns an
// error without a partial result. The gradient has the original logits shape.
Result<LossResult> label_smoothed_cross_entropy(TensorView logits,
    std::span<const std::optional<std::size_t>> targets,
    LabelSmoothedCrossEntropyOptions options = {});

Result<LossResult> label_smoothed_cross_entropy(TensorView logits,
    std::span<const std::size_t> targets,
    LabelSmoothedCrossEntropyOptions options = {});

} // namespace cx::tensor
