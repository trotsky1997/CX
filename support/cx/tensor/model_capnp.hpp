// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cx/model.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace cx::tensor::capnp {

// Wire identifiers are permanent. Unknown values are rejected.
enum class MetadataDType : std::uint16_t { f32 = 0 };
enum class MetadataDevice : std::uint16_t { cpu = 0 };
enum class MetadataEncoding : std::uint16_t { dense_row_major = 0 };

struct TensorMetadata {
    std::string name;
    std::vector<std::uint64_t> shape;
    MetadataDType dtype = MetadataDType::f32;
    MetadataDevice device = MetadataDevice::cpu;
    MetadataEncoding encoding = MetadataEncoding::dense_row_major;
};

// Nodes are stored in evaluation order. Inputs and outputs reference tensor names.
struct NodeMetadata {
    std::string name;
    std::string operation;
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
};

struct ModelMetadata {
    std::uint32_t version = 1;
    std::string name;
    std::vector<TensorMetadata> tensors;
    std::vector<NodeMetadata> nodes;
    std::vector<std::string> outputs;
};

struct MetadataLimits {
    std::size_t max_message_bytes = 8 * 1024 * 1024;
    std::size_t max_tensors = 100000;
    std::size_t max_nodes = 100000;
    std::size_t max_rank = 32;
    std::uint64_t max_tensor_bytes = 1024ULL * 1024 * 1024;
};

// Describes an owning, contiguous CPU tensor. No storage bytes are included.
cx::model::result<TensorMetadata> describe_tensor(std::string name, const Tensor& tensor,
                                                  MetadataLimits limits = {});

// Unpacked Cap'n Proto messages using the native cx-model binding.
// GGUF parsing and tensor payload serialization are outside this format.
cx::model::result<cx::Buffer> encode_metadata(const ModelMetadata& model,
                                               MetadataLimits limits = {});
cx::model::result<ModelMetadata> decode_metadata(cx::Bytes message,
                                                 MetadataLimits limits = {});

} // namespace cx::tensor::capnp
