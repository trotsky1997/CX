#pragma once

#include <cx/tensor/checkpoint.hpp>
#include <cx/tensor/scheduled_adamw.hpp>
#include <cx/tensor/scheduled_momentum_rmsprop.hpp>
#include <cx/tensor/gradient_accumulation.hpp>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::tensor::training_checkpoint {

// The four collections are independent named tensor maps. Names are preserved
// exactly within each collection; dtypes and logical shapes are preserved by
// the underlying checkpoint format.
struct TrainingCheckpoint {
    std::string step;
    std::vector<checkpoint::NamedTensor> parameters;
    std::vector<checkpoint::NamedTensor> gradients;
    std::vector<checkpoint::NamedTensor> first_moments;
    std::vector<checkpoint::NamedTensor> second_moments;
};

struct TrainingCheckpointView {
    std::string_view step;
    std::span<const checkpoint::NamedTensorView> parameters;
    std::span<const checkpoint::NamedTensorView> gradients;
    std::span<const checkpoint::NamedTensorView> first_moments;
    std::span<const checkpoint::NamedTensorView> second_moments;
};

// Writes all four named maps and the completed-step metadata using the native
// CX checkpoint serializer.
checkpoint::Result<cx::Buffer> save(const TrainingCheckpointView& training,
                                    GgufWriteOptions options = {});

// Loads a native checkpoint produced by save(), restoring each map's names,
// tensor dtype, and logical shape.
checkpoint::Result<TrainingCheckpoint> load(
    cx::Bytes image, checkpoint::LoadLimits limits = {},
    gguf::Limits gguf_limits = {});

// Hyperparameters and schedule are caller-provided on restore, not stored
// in the existing cx.checkpoint/1 format. Names select the exact member order.
struct AdamWGroupEntryConfig {
    std::string name;
    float learning_rate = 0.0f;
    float beta1 = 0.9f, beta2 = 0.999f, epsilon = 1e-8f, weight_decay = 0.0f;
};
struct RestoredAdamWGroup {
    ScheduledAdamWGroup optimizer;
    std::vector<checkpoint::NamedTensor> parameters;
    std::vector<checkpoint::NamedTensor> gradients;
};

// Parameters are in group member order; optional gradients may be in any
// name order but must exactly cover the parameter map when supplied.
checkpoint::Result<cx::Buffer> save_adamw_group(
    const ScheduledAdamWGroup&, std::span<const checkpoint::NamedTensorView> parameters,
    std::span<const checkpoint::NamedTensorView> gradients = {}, GgufWriteOptions = {});

// Strictly match all parameter/moment names to the explicit ordered configs,
// validate F32 shapes, and restore the numeric completed-step counter.
checkpoint::Result<RestoredAdamWGroup> load_adamw_group(cx::Bytes image,
    std::span<const AdamWGroupEntryConfig> configs, OptimizerSchedule schedule,
    checkpoint::LoadLimits = {}, gguf::Limits = {});

// MomentumSGD velocity lives in the first-moments map only. Hyperparameters
// and schedule are supplied explicitly at restore time.
struct MomentumGroupEntryConfig {
    std::string name;
    float learning_rate = 0.0f, momentum = 0.9f, weight_decay = 0.0f;
};
struct RestoredMomentumGroup {
    ScheduledMomentumSGDGroup optimizer;
    std::vector<checkpoint::NamedTensor> parameters;
    std::vector<checkpoint::NamedTensor> gradients;
};
checkpoint::Result<cx::Buffer> save_momentum_group(
    const ScheduledMomentumSGDGroup&, std::span<const checkpoint::NamedTensorView> parameters,
    std::span<const checkpoint::NamedTensorView> gradients = {}, GgufWriteOptions = {});
checkpoint::Result<RestoredMomentumGroup> load_momentum_group(cx::Bytes image,
    std::span<const MomentumGroupEntryConfig> configs, OptimizerSchedule schedule,
    checkpoint::LoadLimits = {}, gguf::Limits = {});

// RMSProp running mean-square lives in the second-moments map only. Hyperparameters
// and schedule are supplied explicitly at restore time.
struct RMSPropGroupEntryConfig {
    std::string name;
    float learning_rate = 0.0f, decay = 0.9f, epsilon = 1e-8f, weight_decay = 0.0f;
};
struct RestoredRMSPropGroup {
    ScheduledRMSPropGroup optimizer;
    std::vector<checkpoint::NamedTensor> parameters;
    std::vector<checkpoint::NamedTensor> gradients;
};
checkpoint::Result<cx::Buffer> save_rmsprop_group(
    const ScheduledRMSPropGroup&, std::span<const checkpoint::NamedTensorView> parameters,
    std::span<const checkpoint::NamedTensorView> gradients = {}, GgufWriteOptions = {});
checkpoint::Result<RestoredRMSPropGroup> load_rmsprop_group(cx::Bytes image,
    std::span<const RMSPropGroupEntryConfig> configs, OptimizerSchedule schedule,
    checkpoint::LoadLimits = {}, gguf::Limits = {});

// Standalone in-flight weighted microbatch state (not optimizer state).
// Names are supplied in the exact accumulator-member order.
checkpoint::Result<cx::Buffer> save_weighted_accumulator(const WeightedGradientAccumulator&,
    std::span<const std::string_view> names, GgufWriteOptions = {});
checkpoint::Result<WeightedGradientAccumulator> load_weighted_accumulator(cx::Bytes image,
    std::span<const std::string_view> names, checkpoint::LoadLimits = {}, gguf::Limits = {});

// Single GGUF containing parameters, AdamW moments and exact pending
// weighted gradient sums. Caller provides the original optimizer config.
struct RestoredAccumulatedAdamWGroup {
    ScheduledAdamWGroup optimizer;
    std::vector<checkpoint::NamedTensor> parameters;
    WeightedGradientAccumulator accumulator;
};
checkpoint::Result<cx::Buffer> save_accumulated_adamw_group(
    const ScheduledAdamWGroup&,std::span<const checkpoint::NamedTensorView> parameters,
    const WeightedGradientAccumulator&,GgufWriteOptions = {});
checkpoint::Result<RestoredAccumulatedAdamWGroup> load_accumulated_adamw_group(cx::Bytes image,
    std::span<const AdamWGroupEntryConfig> configs,OptimizerSchedule schedule,
    checkpoint::LoadLimits = {},gguf::Limits = {});

// Single GGUF containing parameters, MomentumSGD velocity and exact pending
// weighted gradient sums. Caller provides the original optimizer config.
struct RestoredAccumulatedMomentumGroup {
    ScheduledMomentumSGDGroup optimizer;
    std::vector<checkpoint::NamedTensor> parameters;
    WeightedGradientAccumulator accumulator;
};
checkpoint::Result<cx::Buffer> save_accumulated_momentum_group(
    const ScheduledMomentumSGDGroup&,std::span<const checkpoint::NamedTensorView> parameters,
    const WeightedGradientAccumulator&,GgufWriteOptions = {});
checkpoint::Result<RestoredAccumulatedMomentumGroup> load_accumulated_momentum_group(cx::Bytes image,
    std::span<const MomentumGroupEntryConfig> configs,OptimizerSchedule schedule,
    checkpoint::LoadLimits = {},gguf::Limits = {});

// Single GGUF containing parameters, RMSProp mean-square and exact pending
// weighted gradient sums. Caller provides the original optimizer config.
struct RestoredAccumulatedRMSPropGroup {
    ScheduledRMSPropGroup optimizer;
    std::vector<checkpoint::NamedTensor> parameters;
    WeightedGradientAccumulator accumulator;
};
checkpoint::Result<cx::Buffer> save_accumulated_rmsprop_group(
    const ScheduledRMSPropGroup&,std::span<const checkpoint::NamedTensorView> parameters,
    const WeightedGradientAccumulator&,GgufWriteOptions = {});
checkpoint::Result<RestoredAccumulatedRMSPropGroup> load_accumulated_rmsprop_group(cx::Bytes image,
    std::span<const RMSPropGroupEntryConfig> configs,OptimizerSchedule schedule,
    checkpoint::LoadLimits = {},gguf::Limits = {});

} // namespace cx::tensor::training_checkpoint
