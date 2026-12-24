// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "optimizers.hpp"
#include "optimizer_schedule.hpp"

#include <utility>

namespace cx::tensor {

class ScheduledMomentumSGD {
    MomentumSGD optimizer_;
    OptimizerSchedule schedule_;
public:
    ScheduledMomentumSGD(MomentumSGD optimizer, OptimizerSchedule schedule)
        : optimizer_(std::move(optimizer)), schedule_(std::move(schedule)) {}

    Result<Tensor> step(TensorView parameters, TensorView gradient) {
        return optimizer_.step(parameters, gradient, schedule_.rate_for(optimizer_));
    }

    std::size_t step_count() const noexcept { return optimizer_.step_count(); }
    float next_learning_rate() const noexcept { return schedule_.rate_for(optimizer_); }
    const MomentumSGD& optimizer() const & noexcept { return optimizer_; }
    const MomentumSGD& optimizer() const && = delete;
    ScheduleState schedule_state() const noexcept {
        return schedule_.state_for(optimizer_);
    }
};

class ScheduledRMSProp {
    RMSProp optimizer_;
    OptimizerSchedule schedule_;
public:
    ScheduledRMSProp(RMSProp optimizer, OptimizerSchedule schedule)
        : optimizer_(std::move(optimizer)), schedule_(std::move(schedule)) {}

    Result<Tensor> step(TensorView parameters, TensorView gradient) {
        return optimizer_.step(parameters, gradient, schedule_.rate_for(optimizer_));
    }

    std::size_t step_count() const noexcept { return optimizer_.step_count(); }
    float next_learning_rate() const noexcept { return schedule_.rate_for(optimizer_); }
    const RMSProp& optimizer() const & noexcept { return optimizer_; }
    const RMSProp& optimizer() const && = delete;
    ScheduleState schedule_state() const noexcept {
        return schedule_.state_for(optimizer_);
    }
};

} // namespace cx::tensor
