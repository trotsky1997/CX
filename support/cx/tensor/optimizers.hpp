// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// Owning momentum SGD. The velocity is updated as
// velocity = momentum * velocity + gradient + weight_decay * parameters.
// A failed step leaves the velocity and completed-step count unchanged.
class MomentumSGD {
    Tensor velocity_;
    std::size_t step_ = 0;
    float learning_rate_;
    float momentum_;
    float weight_decay_;

    MomentumSGD(Tensor velocity, float learning_rate, float momentum,
                float weight_decay) noexcept;

public:
    MomentumSGD(const MomentumSGD&) = delete;
    MomentumSGD& operator=(const MomentumSGD&) = delete;
    MomentumSGD(MomentumSGD&&) noexcept = default;
    MomentumSGD& operator=(MomentumSGD&&) noexcept = default;

    static Result<MomentumSGD> create(TensorView parameters, float learning_rate,
                                      float momentum = 0.9f,
                                      float weight_decay = 0.0f);
    static Result<MomentumSGD> from_state(Tensor velocity,
                                          std::size_t completed_steps,
                                          float learning_rate,
                                          float momentum = 0.9f,
                                          float weight_decay = 0.0f);
    Result<MomentumSGD> clone() const;
    Result<Tensor> step(TensorView parameters, TensorView gradient);
    Result<Tensor> step(TensorView parameters, TensorView gradient, float learning_rate);
    std::size_t step_count() const noexcept { return step_; }
    TensorView velocity() const & { return velocity_.view(); }
    TensorView velocity() const && = delete;
};

// Owning RMSProp with an exponentially weighted mean of squared gradients.
// A failed step leaves the running square and completed-step count unchanged.
class RMSProp {
    Tensor mean_square_;
    std::size_t step_ = 0;
    float learning_rate_;
    float decay_;
    float epsilon_;
    float weight_decay_;

    RMSProp(Tensor mean_square, float learning_rate, float decay,
            float epsilon, float weight_decay) noexcept;

public:
    RMSProp(const RMSProp&) = delete;
    RMSProp& operator=(const RMSProp&) = delete;
    RMSProp(RMSProp&&) noexcept = default;
    RMSProp& operator=(RMSProp&&) noexcept = default;

    static Result<RMSProp> create(TensorView parameters, float learning_rate,
                                  float decay = 0.9f, float epsilon = 1e-8f,
                                  float weight_decay = 0.0f);
    static Result<RMSProp> from_state(Tensor mean_square,
                                      std::size_t completed_steps,
                                      float learning_rate, float decay = 0.9f,
                                      float epsilon = 1e-8f,
                                      float weight_decay = 0.0f);
    Result<RMSProp> clone() const;
    Result<Tensor> step(TensorView parameters, TensorView gradient);
    Result<Tensor> step(TensorView parameters, TensorView gradient, float learning_rate);
    std::size_t step_count() const noexcept { return step_; }
    TensorView mean_square() const & { return mean_square_.view(); }
    TensorView mean_square() const && = delete;
};

} // namespace cx::tensor
