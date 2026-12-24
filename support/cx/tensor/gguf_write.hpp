#pragma once

#include <cx/core/buffer.hpp>
#include <cx/tensor/tensor.hpp>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::tensor {

// GGUF metadata string values are encoded with GGUF metadata type 8.
struct GgufStringMetadata {
    std::string key;
    std::string value;
};

struct NamedTensorView {
    std::string name;
    TensorView tensor;
};

struct GgufWriteOptions {
    std::uint32_t alignment = 32;
    std::size_t max_output_bytes = default_max_bytes;
    std::vector<GgufStringMetadata> string_metadata;
};

// Builds a complete GGUF v3 image in memory. Tensor storage is borrowed only
// for the duration of this call; no file I/O is performed.
Result<cx::Buffer> write_gguf(std::string_view architecture,
                              const std::vector<NamedTensorView>& tensors,
                              GgufWriteOptions options = {});

} // namespace cx::tensor
