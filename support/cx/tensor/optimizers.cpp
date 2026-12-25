// SPDX-License-Identifier: Apache-2.0
#include "optimizers.hpp"
#include "cpu_detail.hpp"

#include <cmath>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {
Result<void> pair_status(TensorView parameters, TensorView gradient) {
    if (auto status = detail::f32_view(parameters); !status)
        return std::unexpected(status.error());
    if (auto status = detail::f32_view(gradient); !status)
        return std::unexpected(status.error());
    if (parameters.layout.shape != gradient.layout.shape)
        return detail::fail(ErrorCode::incompatible_shape,
                            "Optimizer parameter and gradient shapes differ");
    return {};
}

bool finite_f32(double value) {
    return std::isfinite(value) &&
           std::abs(value) <= std::numeric_limits<float>::max();
}

bool base_hyperparameters(float learning_rate, float weight_decay) {
    return std::isfinite(learning_rate) && learning_rate >= 0.0f &&
           std::isfinite(weight_decay) && weight_decay >= 0.0f;
}

Result<void> finite_state(TensorView state, const char* message) {
    if (auto status = detail::f32_view(state); !status)
        return std::unexpected(status.error());
    auto count = elements(state.layout.shape);
    if (!count) return std::unexpected(count.error());
    for (std::size_t i = 0; i < *count; ++i) {
        auto value = detail::linear(state, i);
        if (!value) return std::unexpected(value.error());
        if (!std::isfinite(*value))
            return detail::fail(ErrorCode::invalid_data, message);
    }
    return {};
}

Result<void> validate_pair_state(TensorView parameters, TensorView gradient,
                                 TensorView state, const char* name) {
    if (auto status = pair_status(parameters, gradient); !status)
        return std::unexpected(status.error());
    if (auto status = detail::f32_view(state); !status)
        return std::unexpected(status.error());
    if (parameters.layout.shape != state.layout.shape)
        return detail::fail(ErrorCode::incompatible_shape,
                            std::string(name) + " state shape differs from parameters");
    return {};
}
}

MomentumSGD::MomentumSGD(Tensor velocity, float learning_rate, float momentum,
                         float weight_decay) noexcept
    : velocity_(std::move(velocity)), learning_rate_(learning_rate),
      momentum_(momentum), weight_decay_(weight_decay) {}

Result<MomentumSGD> MomentumSGD::create(TensorView parameters, float learning_rate,
                                        float momentum, float weight_decay) {
    return detail::guard([&]() -> Result<MomentumSGD> {
        if (auto status = detail::f32_view(parameters); !status)
            return std::unexpected(status.error());
        if (!base_hyperparameters(learning_rate, weight_decay) ||
            !std::isfinite(momentum) || momentum < 0.0f || momentum >= 1.0f)
            return detail::fail(ErrorCode::invalid_data,
                                "Momentum SGD hyperparameters are invalid");
        auto velocity = Tensor::zeros(DType::f32, parameters.layout.shape);
        if (!velocity) return std::unexpected(velocity.error());
        return MomentumSGD(std::move(*velocity), learning_rate, momentum, weight_decay);
    });
}

Result<MomentumSGD> MomentumSGD::from_state(Tensor velocity,
                                            std::size_t completed_steps,
                                            float learning_rate, float momentum,
                                            float weight_decay) {
    return detail::guard([&]() -> Result<MomentumSGD> {
        if (!base_hyperparameters(learning_rate, weight_decay) ||
            !std::isfinite(momentum) || momentum < 0.0f || momentum >= 1.0f)
            return detail::fail(ErrorCode::invalid_data,
                                "Momentum SGD hyperparameters are invalid");
        if (auto status = finite_state(velocity.view(),
                                       "Momentum SGD state must be finite"); !status)
            return std::unexpected(status.error());
        MomentumSGD result(std::move(velocity), learning_rate, momentum, weight_decay);
        result.step_ = completed_steps;
        return result;
    });
}

Result<MomentumSGD> MomentumSGD::clone() const {
    return detail::guard([&]() -> Result<MomentumSGD> {
        auto velocity=velocity_.clone();if (!velocity) return std::unexpected(velocity.error());
        MomentumSGD snapshot(std::move(*velocity),learning_rate_,momentum_,weight_decay_);
        snapshot.step_=step_;return snapshot;
    });
}
Result<Tensor> MomentumSGD::step(TensorView parameters, TensorView gradient) {
    return step(parameters,gradient,learning_rate_);
}
Result<Tensor> MomentumSGD::step(TensorView parameters, TensorView gradient,float learning_rate) {
    return detail::guard([&]() -> Result<Tensor> {
        if(!base_hyperparameters(learning_rate,weight_decay_))return detail::fail(ErrorCode::invalid_data,"Invalid learning rate");
        if (auto status = validate_pair_state(parameters, gradient, velocity_.view(),
                                              "Momentum SGD"); !status)
            return std::unexpected(status.error());
        if (step_ == std::numeric_limits<std::size_t>::max())
            return detail::fail(ErrorCode::overflow, "Momentum SGD step counter overflows");
        auto next_velocity = Tensor::allocate(DType::f32, parameters.layout.shape);
        auto output = Tensor::allocate(DType::f32, parameters.layout.shape);
        if (!next_velocity) return std::unexpected(next_velocity.error());
        if (!output) return std::unexpected(output.error());
        auto count = elements(parameters.layout.shape);
        if (!count) return std::unexpected(count.error());
        for (std::size_t i = 0; i < *count; ++i) {
            const auto index = index_from_linear(parameters.layout.shape, i);
            auto p = read_f32(parameters, index);
            auto g = read_f32(gradient, index);
            auto old = read_f32(velocity_.view(), index);
            if (!p) return std::unexpected(p.error());
            if (!g) return std::unexpected(g.error());
            if (!old) return std::unexpected(old.error());
            if (!std::isfinite(*p) || !std::isfinite(*g))
                return detail::fail(ErrorCode::invalid_data,
                                    "Momentum SGD parameters and gradients must be finite");
            // The previous velocity and coupled decay may nearly cancel.
            // Retain a smaller gradient through that cancellation before
            // rounding the next owning F32 momentum state.
            double sum=static_cast<double>(momentum_)* *old, correction=0;
            for(double term : {static_cast<double>(*g),static_cast<double>(weight_decay_)* *p}) {
                const double next=sum+term;
                correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
                sum=next;
            }
            const double velocity=sum+correction;
            const double value = static_cast<double>(*p) -
                                 static_cast<double>(learning_rate) * velocity;
            if (!finite_f32(velocity) || !finite_f32(value))
                return detail::fail(ErrorCode::overflow,
                                    "Momentum SGD state or result is outside finite f32");
            auto a = write_f32(next_velocity->view(), index, static_cast<float>(velocity));
            auto b = write_f32(output->view(), index, static_cast<float>(value));
            if (!a) return std::unexpected(a.error());
            if (!b) return std::unexpected(b.error());
        }
        velocity_ = std::move(*next_velocity);
        ++step_;
        return std::move(*output);
    });
}

RMSProp::RMSProp(Tensor mean_square, float learning_rate, float decay,
                 float epsilon, float weight_decay) noexcept
    : mean_square_(std::move(mean_square)), learning_rate_(learning_rate),
      decay_(decay), epsilon_(epsilon), weight_decay_(weight_decay) {}

Result<RMSProp> RMSProp::create(TensorView parameters, float learning_rate,
                                float decay, float epsilon, float weight_decay) {
    return detail::guard([&]() -> Result<RMSProp> {
        if (auto status = detail::f32_view(parameters); !status)
            return std::unexpected(status.error());
        if (!base_hyperparameters(learning_rate, weight_decay) ||
            !std::isfinite(decay) || decay < 0.0f || decay >= 1.0f ||
            !std::isfinite(epsilon) || epsilon <= 0.0f)
            return detail::fail(ErrorCode::invalid_data, "RMSProp hyperparameters are invalid");
        auto state = Tensor::zeros(DType::f32, parameters.layout.shape);
        if (!state) return std::unexpected(state.error());
        return RMSProp(std::move(*state), learning_rate, decay, epsilon, weight_decay);
    });
}

Result<RMSProp> RMSProp::from_state(Tensor mean_square,
                                    std::size_t completed_steps,
                                    float learning_rate, float decay,
                                    float epsilon, float weight_decay) {
    return detail::guard([&]() -> Result<RMSProp> {
        if (!base_hyperparameters(learning_rate, weight_decay) ||
            !std::isfinite(decay) || decay < 0.0f || decay >= 1.0f ||
            !std::isfinite(epsilon) || epsilon <= 0.0f)
            return detail::fail(ErrorCode::invalid_data, "RMSProp hyperparameters are invalid");
        if (auto status = finite_state(mean_square.view(),
                                       "RMSProp state must be finite"); !status)
            return std::unexpected(status.error());
        auto count = elements(mean_square.shape());
        if (!count) return std::unexpected(count.error());
        for (std::size_t i = 0; i < *count; ++i) {
            auto value = detail::linear(mean_square.view(), i);
            if (!value) return std::unexpected(value.error());
            if (*value < 0.0f)
                return detail::fail(ErrorCode::invalid_data,
                                    "RMSProp state must be nonnegative");
        }
        RMSProp result(std::move(mean_square), learning_rate, decay, epsilon, weight_decay);
        result.step_ = completed_steps;
        return result;
    });
}

Result<RMSProp> RMSProp::clone() const {
    return detail::guard([&]() -> Result<RMSProp> {
        auto mean=mean_square_.clone();if (!mean) return std::unexpected(mean.error());
        RMSProp snapshot(std::move(*mean),learning_rate_,decay_,epsilon_,weight_decay_);
        snapshot.step_=step_;return snapshot;
    });
}
Result<Tensor> RMSProp::step(TensorView parameters, TensorView gradient) {
    return step(parameters,gradient,learning_rate_);
}
Result<Tensor> RMSProp::step(TensorView parameters, TensorView gradient,float learning_rate) {
    return detail::guard([&]() -> Result<Tensor> {
        if(!base_hyperparameters(learning_rate,weight_decay_))return detail::fail(ErrorCode::invalid_data,"Invalid learning rate");
        if (auto status = validate_pair_state(parameters, gradient, mean_square_.view(),
                                              "RMSProp"); !status)
            return std::unexpected(status.error());
        if (step_ == std::numeric_limits<std::size_t>::max())
            return detail::fail(ErrorCode::overflow, "RMSProp step counter overflows");
        auto next_state = Tensor::allocate(DType::f32, parameters.layout.shape);
        auto output = Tensor::allocate(DType::f32, parameters.layout.shape);
        if (!next_state) return std::unexpected(next_state.error());
        if (!output) return std::unexpected(output.error());
        auto count = elements(parameters.layout.shape);
        if (!count) return std::unexpected(count.error());
        for (std::size_t i = 0; i < *count; ++i) {
            const auto index = index_from_linear(parameters.layout.shape, i);
            auto p = read_f32(parameters, index);
            auto g = read_f32(gradient, index);
            auto old = read_f32(mean_square_.view(), index);
            if (!p) return std::unexpected(p.error());
            if (!g) return std::unexpected(g.error());
            if (!old) return std::unexpected(old.error());
            if (!std::isfinite(*p) || !std::isfinite(*g))
                return detail::fail(ErrorCode::invalid_data,
                                    "RMSProp parameters and gradients must be finite");
            const double adjusted = static_cast<double>(*g) +
                                    static_cast<double>(weight_decay_) * *p;
            const double square = static_cast<double>(decay_) * *old +
                                  (1.0 - static_cast<double>(decay_)) * adjusted * adjusted;
            const double value = static_cast<double>(*p) -
                                 static_cast<double>(learning_rate) * adjusted /
                                     (std::sqrt(square) + epsilon_);
            if (!finite_f32(square) || square < 0.0 || !finite_f32(value))
                return detail::fail(ErrorCode::overflow,
                                    "RMSProp state or result is outside finite f32");
            auto a = write_f32(next_state->view(), index, static_cast<float>(square));
            auto b = write_f32(output->view(), index, static_cast<float>(value));
            if (!a) return std::unexpected(a.error());
            if (!b) return std::unexpected(b.error());
        }
        mean_square_ = std::move(*next_state);
        ++step_;
        return std::move(*output);
    });
}

} // namespace cx::tensor
