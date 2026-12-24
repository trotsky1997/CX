// SPDX-License-Identifier: Apache-2.0
#pragma once
#if defined(CX_LFM2_NATIVE_TENSOR)
#include "checkpoint.hpp"
#include "tensor_checkpoint_bridge.hpp"

namespace dapo {
// A native Tensor state export. Safetensors retains the example's complete
// resume contract (schedule, RNG and setup); this explicit second format owns
// parameters, first/second moments and the completed optimizer step.
inline void tensor_checkpoint(const fs::path& path, const Network& network,
                              const TrainingState& state, std::size_t max_bytes) {
    namespace bridge = tensor_checkpoint_bridge;
    cx::tensor::GgufWriteOptions options;
    options.max_output_bytes = max_bytes;
    options.string_metadata.push_back({"cx.lfm2.state", "parameters-and-adam-moments/1"});
    auto image = bridge::save_snapshot(std::to_string(state.updates),
        [&](const bridge::SnapshotSink& sink) {
            network.save([&](const ParamShape& shape, std::span<const float> values) {
                auto collection = bridge::Collection::parameters;
                std::string_view name = shape.name;
                constexpr std::string_view first = "optimizer.m.", second = "optimizer.v.";
                if (name.starts_with(first)) { collection = bridge::Collection::first_moments; name.remove_prefix(first.size()); }
                else if (name.starts_with(second)) { collection = bridge::Collection::second_moments; name.remove_prefix(second.size()); }
                std::vector<std::size_t> dimensions;
                dimensions.reserve(shape.shape.size());
                for (int dimension : shape.shape) {
                    require(dimension >= 0, "negative native checkpoint dimension");
                    dimensions.push_back(static_cast<std::size_t>(dimension));
                }
                sink(collection, {name, dimensions, values});
            }, true);
        }, std::move(options));
    require(bool(image), image ? std::string{} : image.error().message);
    require(!path.empty() && path.extension() == ".gguf", "native checkpoint output must end with .gguf");
    require(!fs::exists(path) && !fs::is_symlink(path), "native checkpoint output already exists " + path.string());
    const auto parent = path.has_parent_path() ? path.parent_path() : fs::current_path();
    fs::create_directories(parent);
    const auto temporary = parent / (".lfm2-tensor-" + std::to_string(std::random_device{}()) + ".partial");
    std::ofstream out(temporary, std::ios::binary | std::ios::noreplace);
    require(bool(out), "cannot create native checkpoint temporary file");
    try {
        const auto bytes = image->bytes();
        write_exact(out, bytes.data(), bytes.size());
        out.close();
        require(bool(out), "native checkpoint flush failed");
        fs::create_hard_link(temporary, path);
    } catch (...) {
        out.close();
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
    fs::remove(temporary);
}
} // namespace dapo
#endif // CX_LFM2_NATIVE_TENSOR
