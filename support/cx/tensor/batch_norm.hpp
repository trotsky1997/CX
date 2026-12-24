// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// CPU F32 batch normalization for rank >= 2 tensors, with channels on axis 1.
// The four parameter tensors must be rank-one F32 vectors of length C.
// Borrowed input views may use any valid declared strides; outputs own their
// storage and are contiguous. Epsilon must be finite and nonnegative.
// Nonfinite input or parameter values and negative variances are rejected.
// Computation uses double intermediates and converts the affine result to F32.
// Empty tensors are accepted when C is positive; parameter validation still
// applies. Nonempty normalization with zero variance and zero epsilon fails.
Result<Tensor> batch_norm_inference(TensorView input, TensorView scale,
                                    TensorView bias, TensorView mean,
                                    TensorView variance, float epsilon);

struct BatchNormTrainingResult {
    Tensor output;
    Tensor mean;
    Tensor variance;

    BatchNormTrainingResult(Tensor&& output_value, Tensor&& mean_value,
                            Tensor&& variance_value)
        : output(std::move(output_value)), mean(std::move(mean_value)),
          variance(std::move(variance_value)) {}
    BatchNormTrainingResult(BatchNormTrainingResult&&) noexcept = default;
    BatchNormTrainingResult& operator=(BatchNormTrainingResult&&) noexcept = default;
    BatchNormTrainingResult(const BatchNormTrainingResult&) = delete;
    BatchNormTrainingResult& operator=(const BatchNormTrainingResult&) = delete;
};

// Compute population statistics over N, H, and W for each NCHW channel,
// then normalize and apply scale and bias. Scale and bias are rank-one F32
// vectors of length C. Result tensors own their storage.
Result<BatchNormTrainingResult> batch_norm_training(
    TensorView input, TensorView scale, TensorView bias, float epsilon);

} // namespace cx::tensor
