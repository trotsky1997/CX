// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "optimizers.hpp"
#include "optimizer_schedule.hpp"

#include <utility>
#include <span>
#include <vector>
#include <stop_token>
#include <new>
#include <stdexcept>

namespace cx::tensor {

namespace detail {
template<class Optimizer>
Result<Tensor> cancellable_scheduled_step(Optimizer& optimizer,const OptimizerSchedule& schedule,
    TensorView parameters,TensorView gradient,std::stop_token stop) {
    if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Scheduled optimizer update cancelled"});
    auto staged=optimizer.clone();if(!staged)return std::unexpected(staged.error());
    auto updated=staged->step(parameters,gradient,schedule.rate_for(optimizer));
    if(!updated)return std::unexpected(updated.error());
    if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Scheduled optimizer update cancelled"});
    optimizer=std::move(*staged);
    return updated;
}
} // namespace detail


class ScheduledMomentumSGD {
    MomentumSGD optimizer_;
    OptimizerSchedule schedule_;
public:
    ScheduledMomentumSGD(MomentumSGD optimizer, OptimizerSchedule schedule)
        : optimizer_(std::move(optimizer)), schedule_(std::move(schedule)) {}

    Result<Tensor> step(TensorView parameters, TensorView gradient) {
        return optimizer_.step(parameters, gradient, schedule_.rate_for(optimizer_));
    }
    // Optional cancellation uses the native transactional clone; only a
    // successful, non-cancelled result advances the optimizer/schedule.
    Result<Tensor> step(TensorView parameters,TensorView gradient,std::stop_token stop) {
        return detail::cancellable_scheduled_step(optimizer_,schedule_,parameters,gradient,stop);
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
    // Optional cancellation uses the native transactional clone; only a
    // successful, non-cancelled result advances the optimizer/schedule.
    Result<Tensor> step(TensorView parameters,TensorView gradient,std::stop_token stop) {
        return detail::cancellable_scheduled_step(optimizer_,schedule_,parameters,gradient,stop);
    }

    std::size_t step_count() const noexcept { return optimizer_.step_count(); }
    float next_learning_rate() const noexcept { return schedule_.rate_for(optimizer_); }
    const RMSProp& optimizer() const & noexcept { return optimizer_; }
    const RMSProp& optimizer() const && = delete;
    ScheduleState schedule_state() const noexcept {
        return schedule_.state_for(optimizer_);
    }
};

namespace detail {
// Shared implementation for native MomentumSGD/RMSProp parameter groups.
template<class Optimizer> class ScheduledMomentumRmsGroup {
    std::vector<Optimizer> states_;
    OptimizerSchedule schedule_;
    ScheduledMomentumRmsGroup(std::vector<Optimizer> states,OptimizerSchedule schedule)
        : states_(std::move(states)),schedule_(std::move(schedule)) {}
public:
    static Result<ScheduledMomentumRmsGroup> from_optimizers(
        std::vector<Optimizer> states,OptimizerSchedule schedule) {
        if (states.empty()) return std::unexpected(Error{ErrorCode::invalid_shape,"Optimizer group must be nonempty"});
        const auto steps=states.front().step_count();
        for (const auto& state:states)
            if (state.step_count()!=steps)
                return std::unexpected(Error{ErrorCode::invalid_data,"Optimizer group completed steps differ"});
        return ScheduledMomentumRmsGroup(std::move(states),std::move(schedule));
    }
    Result<std::vector<Tensor>> step(std::span<const TensorView> parameters,
        std::span<const TensorView> gradients,std::stop_token stop={}) {
        try {
            if (states_.empty() || parameters.size()!=states_.size() || gradients.size()!=states_.size())
                return std::unexpected(Error{ErrorCode::invalid_shape,"Optimizer group parameter or gradient count differs"});
            if (stop.stop_requested())
                return std::unexpected(Error{ErrorCode::cancelled,"Optimizer group update cancelled"});
            const auto rate=next_learning_rate();
            std::vector<Optimizer> next;next.reserve(states_.size());
            std::vector<Tensor> outputs;outputs.reserve(states_.size());
            for (std::size_t i=0;i<states_.size();++i) {
                if (stop.stop_requested()) return std::unexpected(Error{ErrorCode::cancelled,"Optimizer group update cancelled"});
                auto snapshot=states_[i].clone();if (!snapshot) return std::unexpected(snapshot.error());
                auto update=snapshot->step(parameters[i],gradients[i],rate);
                if (!update) return std::unexpected(update.error());
                next.push_back(std::move(*snapshot));outputs.push_back(std::move(*update));
            }
            if (stop.stop_requested())
                return std::unexpected(Error{ErrorCode::cancelled,"Optimizer group update cancelled"});
            states_=std::move(next);return outputs;
        } catch (const std::bad_alloc&) {
            return std::unexpected(Error{ErrorCode::allocation,"Optimizer group allocation failed"});
        } catch (const std::length_error&) {
            return std::unexpected(Error{ErrorCode::allocation,"Optimizer group allocation exceeds container limits"});
        }
    }
    std::size_t step_count() const noexcept { return states_.empty()?0:states_.front().step_count(); }
    float next_learning_rate() const noexcept { return schedule_.rate_at(step_count()); }
    ScheduleState schedule_state() const noexcept { return schedule_.state(step_count()); }
    std::span<const Optimizer> optimizers() const & noexcept { return states_; }
    std::span<const Optimizer> optimizers() const && = delete;
};
} // namespace detail

// Transactional parameter groups: member moments/hyperparameters are
// independent, but the learning-rate schedule advances only on group success.
using ScheduledMomentumSGDGroup=detail::ScheduledMomentumRmsGroup<MomentumSGD>;
using ScheduledRMSPropGroup=detail::ScheduledMomentumRmsGroup<RMSProp>;

} // namespace cx::tensor
