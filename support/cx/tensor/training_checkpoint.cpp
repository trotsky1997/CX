#include <cx/tensor/training_checkpoint.hpp>

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::tensor::training_checkpoint {
namespace {

constexpr std::string_view parameters_prefix = "parameters/";
constexpr std::string_view gradients_prefix = "gradients/";
constexpr std::string_view first_moments_prefix = "first_moments/";
constexpr std::string_view second_moments_prefix = "second_moments/";

void append_views(std::vector<checkpoint::NamedTensorView>& output,
                  std::string_view prefix,
                  std::span<const checkpoint::NamedTensorView> input) {
    for (const auto& entry : input) {
        std::string name;
        name.reserve(prefix.size() + entry.name.size());
        name.append(prefix);
        name.append(entry.name);
        output.push_back({std::move(name), entry.tensor});
    }
}

void extract_group(std::vector<checkpoint::NamedTensor>& tensors,
                   std::string_view prefix,
                   std::vector<checkpoint::NamedTensor>& destination) {
    for (auto& entry : tensors) {
        if (entry.name.starts_with(prefix)) {
            entry.name.erase(0, prefix.size());
            destination.emplace_back(std::move(entry.name), std::move(entry.tensor));
        }
    }
}

} // namespace

checkpoint::Result<cx::Buffer> save(const TrainingCheckpointView& training,
                                    GgufWriteOptions options) {
    std::vector<checkpoint::NamedTensorView> tensors;
    tensors.reserve(training.parameters.size() + training.gradients.size() +
                    training.first_moments.size() + training.second_moments.size());
    append_views(tensors, parameters_prefix, training.parameters);
    append_views(tensors, gradients_prefix, training.gradients);
    append_views(tensors, first_moments_prefix, training.first_moments);
    append_views(tensors, second_moments_prefix, training.second_moments);
    return checkpoint::save(training.step, tensors, std::move(options));
}

checkpoint::Result<TrainingCheckpoint> load(cx::Bytes image,
                                            checkpoint::LoadLimits limits,
                                            gguf::Limits gguf_limits) {
    auto loaded = checkpoint::load(image, limits, gguf_limits);
    if (!loaded) {
        return std::unexpected(std::move(loaded.error()));
    }

    TrainingCheckpoint result;
    result.step = std::move(loaded->step);
    extract_group(loaded->tensors, parameters_prefix, result.parameters);
    extract_group(loaded->tensors, gradients_prefix, result.gradients);
    extract_group(loaded->tensors, first_moments_prefix, result.first_moments);
    extract_group(loaded->tensors, second_moments_prefix, result.second_moments);
    return result;
}

} // namespace cx::tensor::training_checkpoint
