// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "gradient_accumulation.hpp"
#include "gradient_clip_value.hpp"
#include "scheduled_adamw.hpp"
#include "scheduled_momentum_rmsprop.hpp"
#include <optional>
#include <type_traits>
#include <new>
#include <stdexcept>

namespace cx::tensor {

struct AccumulatedTrainingStep {
    std::vector<Tensor> parameters;
    std::size_t completed_steps;
    std::size_t microbatches;
    std::size_t total_weight; // equal-microbatch accumulator uses its count.
    float learning_rate;
    std::optional<double> pre_clip_norm;
    double clip_scale=1.0;
};

// Consume an accumulated mean exactly once on successful native group
// training update. Optional global L2 clipping happens before the step.
// Errors/cancellation retain accumulated gradients and all optimizer state.
template<class Group,class Accumulator>
Result<AccumulatedTrainingStep> apply_accumulated_gradients(Group& group,Accumulator& accumulator,
    std::span<const TensorView> parameters,std::optional<double> max_norm={},std::stop_token stop={}) {
    static_assert(std::is_same_v<Group,ScheduledAdamWGroup> ||
        std::is_same_v<Group,ScheduledMomentumSGDGroup> || std::is_same_v<Group,ScheduledRMSPropGroup>);
    static_assert(std::is_same_v<Accumulator,GradientAccumulator> ||
        std::is_same_v<Accumulator,WeightedGradientAccumulator>);
    try {
        if (stop.stop_requested()) return std::unexpected(Error{ErrorCode::cancelled,"Training step cancelled"});
        const auto batches=accumulator.microbatches();
        std::size_t weight=batches;
        if constexpr(std::is_same_v<Accumulator,WeightedGradientAccumulator>) weight=accumulator.total_weight();
        const float rate=group.next_learning_rate();
        auto means=accumulator.mean();if (!means) return std::unexpected(means.error());
        std::vector<TensorView> views;views.reserve(means->size());
        for (const auto& m:*means) views.push_back(m.view());
        std::optional<GradientClipNormResult> clipped;
        if (max_norm) {
            auto result=clip_grad_norm(views,*max_norm,stop);
            if (!result) return std::unexpected(result.error());
            clipped=std::move(*result);
            views.clear();for (const auto& m:clipped->gradients) views.push_back(m.view());
        }
        auto updated=group.step(parameters,views,stop);
        if (!updated) return std::unexpected(updated.error());
        // Everything that can fail has completed. Only now consume the batch.
        AccumulatedTrainingStep result{std::move(*updated),group.step_count(),batches,weight,rate,
            clipped?std::optional<double>{clipped->total_norm}:std::nullopt,
            clipped?clipped->scale:1.0};
        accumulator.clear();
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Training step allocation failed"});
    } catch (const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Training step allocation exceeds container limits"});
    }
}

} // namespace cx::tensor
