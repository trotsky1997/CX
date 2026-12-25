#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// AdamW owns its moments. step() is functional: state advances only if the
// complete output tensor has been created successfully. Parameters and gradients
// must be finite f32 with equal shape; a failed step keeps state unchanged.
class AdamW {
    Tensor first_moment_;
    Tensor second_moment_;
    std::size_t step_ = 0;
    float beta1_;
    float beta2_;
    float epsilon_;
    float weight_decay_;
    float learning_rate_;

    AdamW(Tensor first, Tensor second, float learning_rate, float beta1,
          float beta2, float epsilon, float weight_decay) noexcept;

public:
    AdamW(const AdamW&) = delete;
    AdamW& operator=(const AdamW&) = delete;
    AdamW(AdamW&&) noexcept = default;
    AdamW& operator=(AdamW&&) noexcept = default;

    static Result<AdamW> create(TensorView parameters, float learning_rate,
                                float beta1 = 0.9f, float beta2 = 0.999f,
                                float epsilon = 1e-8f, float weight_decay = 0.0f);

    // Adopt owned moment tensors and the completed-step count from a checkpoint.
    // A zero completed-step count requires both moments to be zero.
    static Result<AdamW> from_state(Tensor first, Tensor second, std::size_t completed_steps,
                                    float learning_rate, float beta1 = 0.9f,
                                    float beta2 = 0.999f, float epsilon = 1e-8f,
                                    float weight_decay = 0.0f);
    // Snapshot all moments, hyperparameters and completed-step count.
    Result<AdamW> clone() const;
    Result<Tensor> step(TensorView parameters, TensorView gradient);
    // A per-step rate override preserves the default rate and commits moments
    // and the completed-step count only on a successful update.
    Result<Tensor> step(TensorView parameters, TensorView gradient, float learning_rate);
    std::size_t step_count() const noexcept { return step_; }
    // Moment views borrow this state until the next successful step or destruction.
    TensorView first_moment() const & { return first_moment_.view(); }
    TensorView second_moment() const & { return second_moment_.view(); }
    TensorView first_moment() const && = delete;
    TensorView second_moment() const && = delete;
};

// Returns parameters - learning_rate * (gradient + weight_decay * parameters).
Result<Tensor> sgd(TensorView parameters, TensorView gradient,
                   float learning_rate, float weight_decay = 0.0f);

} // namespace cx::tensor
