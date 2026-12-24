// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/tensor/training_checkpoint.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dapo::tensor_checkpoint_bridge {

// Borrowed, contiguous local F32 tensor data. `shape` is the logical tensor
// shape and `values` must contain exactly the product of its dimensions.
struct F32TensorView {
    std::string_view name;
    std::span<const std::size_t> shape;
    std::span<const float> values;
};

// Explicit local training state. Gradients are not stored by this adapter;
// parameters and both optimizer moment maps are stored independently.
struct TrainingStateView {
    std::string_view completed_step;
    std::span<const F32TensorView> parameters;
    std::span<const F32TensorView> first_moments;
    std::span<const F32TensorView> second_moments;
};

struct RestoredTrainingState {
    std::string completed_step;
    std::vector<cx::tensor::checkpoint::NamedTensor> parameters;
    std::vector<cx::tensor::checkpoint::NamedTensor> first_moments;
    std::vector<cx::tensor::checkpoint::NamedTensor> second_moments;

    RestoredTrainingState() = default;
    RestoredTrainingState(RestoredTrainingState&&) noexcept = default;
    RestoredTrainingState& operator=(RestoredTrainingState&&) noexcept = default;
    RestoredTrainingState(const RestoredTrainingState&) = delete;
    RestoredTrainingState& operator=(const RestoredTrainingState&) = delete;
};

// Serializes this explicitly supplied local state with the native CX training
// checkpoint format. It performs no model or remote artifact retrieval.
cx::tensor::checkpoint::Result<cx::Buffer> save(const TrainingStateView& state,
                                                cx::tensor::GgufWriteOptions options = {});

// Loads and owns a native CX training checkpoint. The returned tensors retain
// their exact names, dtypes, logical shapes, and completed-step string.
cx::tensor::checkpoint::Result<RestoredTrainingState> load(
    cx::Bytes image, cx::tensor::checkpoint::LoadLimits limits = {},
    cx::tensor::gguf::Limits gguf_limits = {});

enum class Collection { parameters, first_moments, second_moments };
using SnapshotSink = std::function<void(Collection, const F32TensorView&)>;
using SnapshotSource = std::function<void(const SnapshotSink&)>;
// The source may reuse its temporary download arrays immediately after sink()
// returns. This adapter owns each emitted name/shape/value array until save.
cx::tensor::checkpoint::Result<cx::Buffer> save_snapshot(
    std::string_view completed_step, const SnapshotSource& source,
    cx::tensor::GgufWriteOptions options = {});

} // namespace dapo::tensor_checkpoint_bridge

/* Caller integration: include this header and call
 * dapo::tensor_checkpoint_bridge::save with spans over the local parameter and
 * optimizer moment arrays when a caller explicitly requests the CX format.
 * Call load on CX checkpoint bytes and move each returned NamedTensor into the
 * caller's owned state. Existing dapo::checkpoint.hpp checkpoint()/restore()
 * calls and their legacy on-disk format are unchanged.
 */
