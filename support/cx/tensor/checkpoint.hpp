#pragma once

#include <cx/core/buffer.hpp>
#include <cx/tensor/gguf_write.hpp>
#include <cx/tensor/gguf.hpp>
#include <cx/tensor/tensor.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::tensor::checkpoint {

using NamedTensorView = cx::tensor::NamedTensorView;

inline constexpr std::string_view architecture = "cxcheckpoint";
inline constexpr std::string_view step_metadata_key = "cx.checkpoint.step";
inline constexpr std::string_view format_metadata_key = "cx.checkpoint.format";
inline constexpr std::string_view format_version = "cx.checkpoint/1";

struct Error {
    enum class Code { invalid_argument, invalid_format, missing_step, duplicate_name,
                      limit_exceeded, gguf_error } code;
    std::string message;
};

template<class T>
using Result = std::expected<T, Error>;

struct NamedTensor {
    std::string name;
    Tensor tensor;

    NamedTensor(std::string tensor_name, Tensor owned_tensor)
        : name(std::move(tensor_name)), tensor(std::move(owned_tensor)) {}
    NamedTensor(NamedTensor&&) noexcept = default;
    NamedTensor& operator=(NamedTensor&&) noexcept = default;
    NamedTensor(const NamedTensor&) = delete;
    NamedTensor& operator=(const NamedTensor&) = delete;
};

struct Checkpoint {
    std::string step;
    std::vector<NamedTensor> tensors;
};

struct LoadLimits {
    std::size_t max_total_tensor_bytes = default_max_bytes;
    std::size_t max_entries = 1u << 20;
};

// Serializes borrowed views into an owned GGUF image. The step is stored as
// the string metadata value cx.checkpoint.step. A versioned manifest preserves
// logical shapes/dtypes, including scalars, empty tensors, rank 5-8 and u8.
// GGUF payloads are flat positive rows; restore returns contiguous owners.
Result<cx::Buffer> save(std::string_view step,
                        std::span<const NamedTensorView> tensors,
                        GgufWriteOptions options = {});
inline Result<cx::Buffer> save(std::string_view step,
                               const std::vector<NamedTensorView>& tensors,
                               GgufWriteOptions options = {}) {
    return save(step, std::span<const NamedTensorView>(tensors), std::move(options));
}

// Reads and owns every named tensor in a native CX checkpoint GGUF image.
Result<Checkpoint> load(cx::Bytes image, LoadLimits limits = {},
                        gguf::Limits gguf_limits = {});

} // namespace cx::tensor::checkpoint
