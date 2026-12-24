#pragma once

#include <cx/tensor/checkpoint.hpp>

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

} // namespace cx::tensor::training_checkpoint
