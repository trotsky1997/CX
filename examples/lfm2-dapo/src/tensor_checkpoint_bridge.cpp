// SPDX-License-Identifier: Apache-2.0
#if defined(CX_LFM2_NATIVE_TENSOR)
#include "tensor_checkpoint_bridge.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dapo::tensor_checkpoint_bridge {
namespace {
using namespace cx::tensor;
using cx::tensor::checkpoint::Error;
using cx::tensor::checkpoint::NamedTensorView;

Error invalid(std::string message) {
    return {Error::Code::invalid_argument, std::move(message)};
}

bool valid_name(std::string_view name) {
    return !name.empty() && name.find('\0') == std::string_view::npos;
}

cx::tensor::checkpoint::Result<std::size_t> element_count(
    std::span<const std::size_t> shape) {
    std::size_t count = 1;
    for (const auto dim : shape) {
        if (dim != 0 && count > std::numeric_limits<std::size_t>::max() / dim)
            return std::unexpected(invalid("tensor shape element count overflows"));
        count *= dim;
    }
    return count;
}

cx::tensor::checkpoint::Result<void> validate_collection(
    std::span<const F32TensorView> tensors, std::string_view collection) {
    std::unordered_set<std::string> names;
    for (const auto& item : tensors) {
        if (!valid_name(item.name))
            return std::unexpected(invalid(std::string(collection) + " contains an empty or invalid name"));
        if (!names.emplace(item.name).second)
            return std::unexpected(Error{Error::Code::duplicate_name,
                                         std::string(collection) + " contains duplicate name " +
                                             std::string(item.name)});
        auto count = element_count(item.shape);
        if (!count) return std::unexpected(count.error());
        if (*count != item.values.size())
            return std::unexpected(invalid(std::string(collection) + " value count disagrees with shape for " +
                                           std::string(item.name)));
        if (std::any_of(item.values.begin(), item.values.end(),
                        [](float value) { return !std::isfinite(value); }))
            return std::unexpected(invalid(std::string(collection) + " contains a non-finite value"));
    }
    return {};
}

cx::tensor::checkpoint::Result<std::vector<NamedTensorView>> make_views(
    std::span<const F32TensorView> inputs) {
    std::vector<NamedTensorView> result;
    result.reserve(inputs.size());
    for (const auto& input : inputs) {
        auto layout = contiguous_layout(DType::f32, Shape(input.shape.begin(), input.shape.end()));
        if (!layout) return std::unexpected(invalid("cannot describe tensor " + std::string(input.name) +
                                                    ": " + layout.error().message));
        // save() consumes these views synchronously. They borrow the caller's
        // arrays, not a temporary Tensor destroyed at the end of this loop.
        result.push_back({std::string(input.name), TensorView{std::move(*layout),
            cx::Bytes(reinterpret_cast<const std::byte*>(input.values.data()), input.values.size_bytes())}});
    }
    return result;
}

cx::tensor::checkpoint::Result<std::vector<cx::tensor::checkpoint::NamedTensor>> own(
    std::vector<cx::tensor::checkpoint::NamedTensor>&& tensors) {
    for (const auto& tensor : tensors) {
        if (tensor.tensor.dtype() != DType::f32)
            return std::unexpected(Error{Error::Code::invalid_format,
                                         "LFM2 bridge accepts only F32 tensor arrays"});
    }
    return std::move(tensors);
}
} // namespace

cx::tensor::checkpoint::Result<cx::Buffer> save(const TrainingStateView& state,
                                                GgufWriteOptions options) {
    if (state.completed_step.empty())
        return std::unexpected(invalid("completed step must not be empty"));
    for (auto [tensors, label] : {std::pair{state.parameters, std::string_view("parameters")},
                                  std::pair{state.first_moments, std::string_view("first moments")},
                                  std::pair{state.second_moments, std::string_view("second moments")}}) {
        auto checked = validate_collection(tensors, label);
        if (!checked) return std::unexpected(checked.error());
    }

    auto parameters = make_views(state.parameters);
    if (!parameters) return std::unexpected(parameters.error());
    auto first = make_views(state.first_moments);
    if (!first) return std::unexpected(first.error());
    auto second = make_views(state.second_moments);
    if (!second) return std::unexpected(second.error());

    const training_checkpoint::TrainingCheckpointView view{state.completed_step, *parameters, {}, *first, *second};
    return training_checkpoint::save(view, std::move(options));
}

cx::tensor::checkpoint::Result<RestoredTrainingState> load(
    cx::Bytes image, cx::tensor::checkpoint::LoadLimits limits,
    gguf::Limits gguf_limits) {
    auto decoded = training_checkpoint::load(image, limits, gguf_limits);
    if (!decoded) return std::unexpected(decoded.error());
    auto parameters = own(std::move(decoded->parameters));
    if (!parameters) return std::unexpected(parameters.error());
    auto first = own(std::move(decoded->first_moments));
    if (!first) return std::unexpected(first.error());
    auto second = own(std::move(decoded->second_moments));
    if (!second) return std::unexpected(second.error());
    RestoredTrainingState restored;
    restored.completed_step = std::move(decoded->step);
    restored.parameters = std::move(*parameters);
    restored.first_moments = std::move(*first);
    restored.second_moments = std::move(*second);
    return restored;
}

cx::tensor::checkpoint::Result<cx::Buffer> save_snapshot(
    std::string_view step, const SnapshotSource& source, GgufWriteOptions options) {
    struct Owned {
        Collection collection;
        std::string name;
        std::vector<std::size_t> shape;
        std::vector<float> values;
    };
    try {
        if (!source) return std::unexpected(invalid("missing training snapshot source"));
        std::vector<Owned> owned;
        std::size_t bytes = 0;
        source([&](Collection collection, const F32TensorView& item) {
            if (collection != Collection::parameters && collection != Collection::first_moments &&
                collection != Collection::second_moments)
                throw std::invalid_argument("unknown training snapshot collection");
            if (item.values.size_bytes() > options.max_output_bytes - bytes)
                throw std::length_error("training snapshot exceeds byte budget");
            bytes += item.values.size_bytes();
            owned.push_back({collection, std::string(item.name),
                {item.shape.begin(), item.shape.end()}, {item.values.begin(), item.values.end()}});
        });
        std::vector<F32TensorView> parameters, first, second;
        for (const auto& item : owned) {
            F32TensorView view{item.name, item.shape, item.values};
            if (item.collection == Collection::parameters) parameters.push_back(view);
            else if (item.collection == Collection::first_moments) first.push_back(view);
            else second.push_back(view);
        }
        return save({step, parameters, first, second}, std::move(options));
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{Error::Code::limit_exceeded, "cannot allocate training snapshot"});
    } catch (const std::length_error& error) {
        return std::unexpected(Error{Error::Code::limit_exceeded, error.what()});
    } catch (const std::invalid_argument& error) {
        return std::unexpected(invalid(error.what()));
    }
}

} // namespace dapo::tensor_checkpoint_bridge
#endif // CX_LFM2_NATIVE_TENSOR
