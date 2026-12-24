// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "optimizer.hpp"
#include "optimizer_schedule.hpp"

namespace cx::tensor {
class ScheduledAdamW {
    AdamW optimizer_;
    OptimizerSchedule schedule_;
public:
    ScheduledAdamW(AdamW optimizer, OptimizerSchedule schedule)
        : optimizer_(std::move(optimizer)), schedule_(std::move(schedule)) {}
    Result<Tensor> step(TensorView parameters, TensorView gradient) {
        return optimizer_.step(parameters, gradient, schedule_.rate_for(optimizer_));
    }
    std::size_t step_count() const noexcept { return optimizer_.step_count(); }
    float next_learning_rate() const noexcept { return schedule_.rate_for(optimizer_); }
    const AdamW& optimizer() const noexcept { return optimizer_; }
    ScheduleState schedule_state() const noexcept {
        return schedule_.state_for(optimizer_);
    }
};
}
