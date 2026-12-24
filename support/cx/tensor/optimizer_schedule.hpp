// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>

namespace cx::tensor {

enum class ScheduleKind { constant, warmup_cosine, step };

// Step indices count successfully completed optimizer updates. The rate at
// index zero is used for the first update.
struct ScheduleConfig {
    ScheduleKind kind = ScheduleKind::constant;
    float learning_rate = 0.0f;
    float minimum_rate = 0.0f;
    std::size_t warmup_steps = 0;
    std::size_t total_steps = 0;
    std::size_t step_size = 0;
    float gamma = 1.0f;
};

// Persist the configuration alongside the optimizer's completed-step count.
struct ScheduleState {
    ScheduleConfig config;
    std::size_t completed_steps = 0;
};

// An immutable schedule. The optimizer owns the authoritative step counter.
// Invalid configurations throw std::invalid_argument.
class OptimizerSchedule {
    ScheduleConfig config_;
    explicit OptimizerSchedule(ScheduleConfig config);

public:
    static OptimizerSchedule constant(float learning_rate);
    static OptimizerSchedule warmup_cosine(float learning_rate,
                                          float minimum_rate,
                                          std::size_t warmup_steps,
                                          std::size_t total_steps);
    static OptimizerSchedule step(float learning_rate, std::size_t step_size,
                                  float gamma);
    static OptimizerSchedule from_state(const ScheduleState& state);

    float rate_at(std::size_t completed_steps) const noexcept;

    // Accepts AdamW, MomentumSGD and RMSProp through their step_count() API.
    template<class Optimizer>
    float rate_for(const Optimizer& optimizer) const noexcept(noexcept(optimizer.step_count())) {
        return rate_at(optimizer.step_count());
    }

    ScheduleState state(std::size_t completed_steps) const noexcept;

    template<class Optimizer>
    ScheduleState state_for(const Optimizer& optimizer) const noexcept(noexcept(optimizer.step_count())) {
        return state(optimizer.step_count());
    }

    const ScheduleConfig& config() const noexcept { return config_; }
};

} // namespace cx::tensor
