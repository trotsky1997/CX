#pragma once

#include <cx/core/buffer.hpp>
#include <cx/tensor/tensor.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::tensor::gguf {

struct Limits {
    std::size_t max_document_bytes = 1ull << 30;
    std::size_t max_tensors = 1ull << 20;
    std::size_t max_metadata_entries = 1ull << 20;
    std::size_t max_string_bytes = 1ull << 20;
    std::size_t max_array_elements = 1ull << 24;
    std::size_t max_total_array_elements = 1ull << 26;
    std::size_t max_tensor_bytes = 1ull << 30;
    std::size_t max_array_depth = 64;
};

struct Array {
    std::uint32_t element_type = 0;
    std::vector<std::uint8_t> bytes; // Canonical little-endian primitive values; strings are length-prefixed.
    std::uint64_t count = 0;
};
using MetadataValue = std::variant<std::uint8_t, std::int8_t, std::uint16_t, std::int16_t,
    std::uint32_t, std::int32_t, std::uint64_t, std::int64_t, float, double, bool, std::string, Array>;
struct MetadataEntry {
    std::string key;
    std::uint32_t type = 0;
    MetadataValue value;
};
struct TensorInfo {
    std::string name;
    std::vector<std::uint64_t> dimensions; // GGML fastest-first order.
    std::uint32_t type = 0;
    std::uint64_t offset = 0; // Relative to the aligned data section.
};
struct Document {
    std::uint32_t version = 0;
    std::uint64_t tensor_count = 0;
    std::uint64_t metadata_count = 0;
    std::uint64_t alignment = 32;
    std::size_t data_offset = 0;
    std::vector<MetadataEntry> metadata;
    std::vector<TensorInfo> tensors;
};

Result<Document> read(cx::Bytes, Limits = {});
// Exact encoded size for a supported GGUF storage layout.
Result<std::size_t> encoded_tensor_bytes(const TensorInfo&);
Result<Tensor> load_tensor(const Document&, cx::Bytes, std::string_view,
                           std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor::gguf
