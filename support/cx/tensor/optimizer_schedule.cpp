// SPDX-License-Identifier: Apache-2.0
#include "optimizer_schedule.hpp"
#include "scheduled_adamw.hpp"
#include "cpu_detail.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cx::tensor {
namespace {

void validate_rate(float rate) {
    if (!std::isfinite(rate) || rate < 0.0f)
        throw std::invalid_argument("learning rate must be finite and nonnegative");
}

// Integer exponentiation keeps step boundaries exact even for large counters.
double integer_power(double base, std::size_t exponent) noexcept {
    double result = 1.0;
    while (exponent != 0) {
        if (exponent & 1U) result *= base;
        exponent >>= 1U;
        if (exponent != 0) base *= base;
    }
    return result;
}

} // namespace

OptimizerSchedule::OptimizerSchedule(ScheduleConfig config) : config_(config) {
    validate_rate(config_.learning_rate);
    switch (config_.kind) {
    case ScheduleKind::constant:
        break;
    case ScheduleKind::warmup_cosine:
        validate_rate(config_.minimum_rate);
        if (config_.minimum_rate > config_.learning_rate)
            throw std::invalid_argument("minimum rate exceeds learning rate");
        if (config_.total_steps == 0 || config_.warmup_steps >= config_.total_steps)
            throw std::invalid_argument("total steps must exceed warmup steps");
        break;
    case ScheduleKind::step:
        if (config_.step_size == 0)
            throw std::invalid_argument("step size must be positive");
        if (!std::isfinite(config_.gamma) || config_.gamma <= 0.0f || config_.gamma > 1.0f)
            throw std::invalid_argument("gamma must be finite and in (0, 1]");
        break;
    default:
        throw std::invalid_argument("unknown schedule kind");
    }
}

OptimizerSchedule OptimizerSchedule::constant(float learning_rate) {
    ScheduleConfig config;
    config.learning_rate = learning_rate;
    return OptimizerSchedule(config);
}

OptimizerSchedule OptimizerSchedule::warmup_cosine(float learning_rate,
                                                   float minimum_rate,
                                                   std::size_t warmup_steps,
                                                   std::size_t total_steps) {
    ScheduleConfig config;
    config.kind = ScheduleKind::warmup_cosine;
    config.learning_rate = learning_rate;
    config.minimum_rate = minimum_rate;
    config.warmup_steps = warmup_steps;
    config.total_steps = total_steps;
    return OptimizerSchedule(config);
}

OptimizerSchedule OptimizerSchedule::step(float learning_rate, std::size_t step_size,
                                          float gamma) {
    ScheduleConfig config;
    config.kind = ScheduleKind::step;
    config.learning_rate = learning_rate;
    config.step_size = step_size;
    config.gamma = gamma;
    return OptimizerSchedule(config);
}

OptimizerSchedule OptimizerSchedule::from_state(const ScheduleState& state) {
    return OptimizerSchedule(state.config);
}

float OptimizerSchedule::rate_at(std::size_t completed_steps) const noexcept {
    const double base = config_.learning_rate;
    switch (config_.kind) {
    case ScheduleKind::constant:
        return config_.learning_rate;
    case ScheduleKind::step:
        return static_cast<float>(base * integer_power(config_.gamma, completed_steps / config_.step_size));
    case ScheduleKind::warmup_cosine: {
        if (completed_steps >= config_.total_steps) return config_.minimum_rate;
        if (completed_steps < config_.warmup_steps)
            return static_cast<float>(base * (static_cast<double>(completed_steps) /
                                               static_cast<double>(config_.warmup_steps)));
        if (completed_steps == config_.warmup_steps) return config_.learning_rate;
        const double progress = static_cast<double>(completed_steps - config_.warmup_steps) /
                                static_cast<double>(config_.total_steps - config_.warmup_steps);
        constexpr double pi = 3.14159265358979323846264338327950288;
        const double minimum = config_.minimum_rate;
        const double factor = (1.0 + std::cos(pi * progress)) * 0.5;
        return static_cast<float>(minimum + (base - minimum) * factor);
    }
    }
    return 0.0f; // Unreachable after configuration validation.
}

ScheduleState OptimizerSchedule::state(std::size_t completed_steps) const noexcept {
    return {config_, completed_steps};
}

Result<ScheduledAdamWGroup> ScheduledAdamWGroup::from_optimizers(
    std::vector<AdamW> states, OptimizerSchedule schedule) {
    if (states.empty()) return detail::fail(ErrorCode::invalid_shape, "AdamW group must be nonempty");
    const auto completed=states.front().step_count();
    for (const auto& state:states)
        if (state.step_count()!=completed)
            return detail::fail(ErrorCode::invalid_data, "AdamW group completed steps differ");
    return ScheduledAdamWGroup(std::move(states),std::move(schedule));
}
Result<std::vector<Tensor>> ScheduledAdamWGroup::step(std::span<const TensorView> parameters,
    std::span<const TensorView> gradients, std::stop_token stop) {
    return detail::guard([&]() -> Result<std::vector<Tensor>> {
        if (states_.empty() || parameters.size()!=states_.size() || gradients.size()!=states_.size())
            return detail::fail(ErrorCode::invalid_shape, "AdamW group parameter or gradient count differs");
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "AdamW group update cancelled");
        const auto rate=next_learning_rate();
        std::vector<AdamW> next; next.reserve(states_.size());
        std::vector<Tensor> outputs; outputs.reserve(states_.size());
        for (std::size_t i=0;i<states_.size();++i) {
            if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "AdamW group update cancelled");
            auto snapshot=states_[i].clone(); if (!snapshot) return std::unexpected(snapshot.error());
            auto updated=snapshot->step(parameters[i],gradients[i],rate);
            if (!updated) return std::unexpected(updated.error());
            next.push_back(std::move(*snapshot)); outputs.push_back(std::move(*updated));
        }
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "AdamW group update cancelled");
        states_=std::move(next);
        return outputs;
    });
}

} // namespace cx::tensor
