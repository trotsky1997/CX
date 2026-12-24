// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "optimizer.hpp"
#include "training_checkpoint.hpp"

#include <memory>
#include <string>
#include <vector>

namespace cx::tensor {

// Names are unique across the optimizer. Each parameter belongs to exactly one
// group. Configuration must be saved alongside the native training checkpoint.
struct AdamWGroupConfig {
    std::string name;
    std::vector<std::string> parameters;
    float learning_rate = 0.001f;
    float weight_decay = 0.0f;
    float beta1 = 0.9f;
    float beta2 = 0.999f;
    float epsilon = 1e-8f;
};

struct AdamWGradient {
    std::string name;
    TensorView gradient;
};

// Owns parameters and one AdamW instance per parameter. All updates in a
// step commit together. Inputs to step borrow storage only for that call.
// Invalid names, shapes and configuration throw std::invalid_argument. Errors
// from Tensor and AdamW are propagated through their Result::value() accessors.
//
// Integration: compile parameter_group_adamw.cpp into the tensor library and
// link its existing optimizer and checkpoint dependencies. Construct with group
// configs and a moved vector of checkpoint::NamedTensor parameters. Pass one
// named gradient per parameter to step(). Read parameter(name) after success.
// Save checkpoint() through training_checkpoint::save after constructing its
// TrainingCheckpointView; persist configs() with the checkpoint. Restore with
// restore(configs, std::move(loaded_checkpoint)). No GPU or sparse tensors.
class ParameterGroupAdamW {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit ParameterGroupAdamW(std::unique_ptr<Impl>);

public:
    ParameterGroupAdamW(std::vector<AdamWGroupConfig> configs,
                        std::vector<checkpoint::NamedTensor> parameters);
    ~ParameterGroupAdamW();
    ParameterGroupAdamW(ParameterGroupAdamW&&) noexcept;
    ParameterGroupAdamW& operator=(ParameterGroupAdamW&&) noexcept;
    ParameterGroupAdamW(const ParameterGroupAdamW&) = delete;
    ParameterGroupAdamW& operator=(const ParameterGroupAdamW&) = delete;

    void step(const std::vector<AdamWGradient>& gradients);
    std::size_t step_count() const noexcept;
    // Borrowed view, invalidated by a successful step or destruction.
    TensorView parameter(const std::string& name) const &;
    TensorView parameter(const std::string&) const && = delete;
    const std::vector<AdamWGroupConfig>& configs() const & noexcept;
    const std::vector<AdamWGroupConfig>& configs() const && = delete;
    // Returns independent owned tensors. Gradients are omitted.
    training_checkpoint::TrainingCheckpoint checkpoint() const;
    static ParameterGroupAdamW restore(std::vector<AdamWGroupConfig> configs,
        training_checkpoint::TrainingCheckpoint checkpoint);
};

} // namespace cx::tensor
