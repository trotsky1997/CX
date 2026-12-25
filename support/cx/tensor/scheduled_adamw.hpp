// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "optimizer.hpp"
#include "optimizer_schedule.hpp"
#include <span>
#include <vector>
#include <stop_token>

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
    // Transactional cancellation path: preserve both moment owners and the
    // completed-step schedule until the cloned update is ready to commit.
    Result<Tensor> step(TensorView parameters,TensorView gradient,std::stop_token stop) {
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Scheduled AdamW update cancelled"});
        auto staged=optimizer_.clone();if(!staged)return std::unexpected(staged.error());
        auto updated=staged->step(parameters,gradient,schedule_.rate_for(optimizer_));
        if(!updated)return std::unexpected(updated.error());
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Scheduled AdamW update cancelled"});
        optimizer_=std::move(*staged);return updated;
    }
    std::size_t step_count() const noexcept { return optimizer_.step_count(); }
    float next_learning_rate() const noexcept { return schedule_.rate_for(optimizer_); }
    const AdamW& optimizer() const noexcept { return optimizer_; }
    ScheduleState schedule_state() const noexcept {
        return schedule_.state_for(optimizer_);
    }
};
 // A group of independently configured AdamW states shares one completed-step
 // schedule. All updates are committed together; failures leave every moment
 // and the schedule index unchanged. Outputs own their parameter tensors.
class ScheduledAdamWGroup {
    std::vector<AdamW> states_;
    OptimizerSchedule schedule_;
    ScheduledAdamWGroup(std::vector<AdamW> states, OptimizerSchedule schedule)
        : states_(std::move(states)), schedule_(std::move(schedule)) {}
public:
    static Result<ScheduledAdamWGroup> from_optimizers(std::vector<AdamW> states,
        OptimizerSchedule schedule);
    Result<std::vector<Tensor>> step(std::span<const TensorView> parameters,
        std::span<const TensorView> gradients, std::stop_token stop = {});
    std::size_t step_count() const noexcept { return states_.empty()?0:states_.front().step_count(); }
    float next_learning_rate() const noexcept { return schedule_.rate_at(step_count()); }
    ScheduleState schedule_state() const noexcept { return schedule_.state(step_count()); }
    std::span<const AdamW> optimizers() const & noexcept { return states_; }
    std::span<const AdamW> optimizers() const && = delete;
};
}
