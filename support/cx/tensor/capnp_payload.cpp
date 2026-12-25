// SPDX-License-Identifier: Apache-2.0
#include "capnp_payload.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <vector>

namespace cx::tensor::capnp {
namespace {
namespace wire = ::cx::model::capnp::impl;
constexpr std::uint16_t wire_version = 1;
constexpr std::uint16_t wire_f32 = static_cast<std::uint16_t>(PayloadDType::f32);
constexpr wire::StructLayout root_layout{1, 2};

wire::Error error(wire::ErrorCode code, std::string_view message) {
    return {code, {}, message};
}

bool shape_size(const Shape& shape, const PayloadLimits& limits,
                std::size_t& count, std::size_t& bytes) {
    if (shape.size() > limits.max_rank) return false;
    for (const auto dim : shape)
        if (static_cast<std::uint64_t>(dim) > limits.max_dimension) return false;
    // Exactly the owning Tensor shape contract: rank zero is a scalar,
    // any zero extent means zero elements, including with other nonzero extents.
    auto logical_count = elements(shape);
    if (!logical_count || *logical_count > limits.max_elements) return false;
    count = *logical_count;
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(float)) return false;
    bytes = count * sizeof(float);
    return bytes <= limits.max_storage_bytes;
}

wire::Limits reader_limits(const PayloadLimits& limits) {
    wire::Limits out;
    out.max_message_bytes = limits.max_message_bytes;
    out.traversal_words = static_cast<std::uint64_t>(limits.max_message_bytes / 8 + 1);
    out.max_segment_words = limits.max_message_bytes / 8 + 1;
    out.max_segments = 1;
    out.max_list_elements = std::max<std::size_t>(limits.max_rank,
                                                   limits.max_storage_bytes);
    return out;
}
} // namespace

EncodedPayloadResult encode_payload(TensorView tensor, PayloadLimits limits) {
    if (tensor.dtype() != DType::f32)
        return std::unexpected(error(wire::ErrorCode::invalid_value,
                                     "Only CPU F32 tensor payloads are supported"));
    std::size_t count = 0, storage_bytes = 0;
    if (!shape_size(tensor.shape(), limits, count, storage_bytes))
        return std::unexpected(error(wire::ErrorCode::limit,
                                     "Tensor shape or storage exceeds payload limits"));

    auto dense = pack(tensor, limits.max_storage_bytes);
    if (!dense)
        return std::unexpected(error(wire::ErrorCode::invalid_value,
                                     "Tensor view cannot be packed"));

    wire::Limits build_limits;
    build_limits.max_message_bytes = limits.max_message_bytes;
    build_limits.max_segment_words = limits.max_message_bytes / 8 + 1;
    build_limits.traversal_words = static_cast<std::uint64_t>(limits.max_message_bytes / 8 + 1);
    build_limits.max_segments = 1;
    wire::Builder builder(build_limits);
    auto root = builder.root().init_struct(root_layout);
    if (!root) return std::unexpected(root.error());
    auto set_version = root->set_scalar<std::uint16_t>(0, wire_version);
    if (!set_version) return std::unexpected(set_version.error());
    auto set_dtype = root->set_scalar<std::uint16_t>(16, wire_f32);
    if (!set_dtype) return std::unexpected(set_dtype.error());

    auto shape_ptr = root->pointer(0);
    if (!shape_ptr) return std::unexpected(shape_ptr.error());
    auto shape_list = shape_ptr->init_list(wire::ElementSize::eight_bytes, tensor.shape().size());
    if (!shape_list) return std::unexpected(shape_list.error());
    for (std::size_t i = 0; i < tensor.shape().size(); ++i) {
        auto set = shape_list->set_scalar<std::uint64_t>(i,
                                      static_cast<std::uint64_t>(tensor.shape()[i]));
        if (!set) return std::unexpected(set.error());
    }

    auto data_ptr = root->pointer(1);
    if (!data_ptr) return std::unexpected(data_ptr.error());
    auto data_list = data_ptr->init_list(wire::ElementSize::byte, storage_bytes);
    if (!data_list) return std::unexpected(data_list.error());
    const auto packed_bytes = dense->view().storage;
    for (std::size_t i = 0; i < count; ++i) {
        float value;
        std::memcpy(&value, packed_bytes.data() + i * sizeof(float), sizeof(float));
        const auto bits = std::bit_cast<std::uint32_t>(value);
        for (unsigned j = 0; j < 4; ++j) {
            auto set = data_list->set_scalar<std::uint8_t>(i * 4 + j,
                static_cast<std::uint8_t>((bits >> (j * 8)) & 0xffu));
            if (!set) return std::unexpected(set.error());
        }
    }
    auto message = builder.finish();
    if (!message) return std::unexpected(message.error());
    if (message->size() > limits.max_message_bytes)
        return std::unexpected(error(wire::ErrorCode::limit,
                                     "Encoded payload exceeds message byte limit"));
    return std::move(*message);
}

PayloadResult decode_payload(cx::Bytes message, PayloadLimits limits) {
    if (message.size() > limits.max_message_bytes)
        return std::unexpected(error(wire::ErrorCode::limit,
                                     "Payload exceeds message byte limit"));
    auto parsed = wire::Reader::parse(message, reader_limits(limits));
    if (!parsed) return std::unexpected(parsed.error());
    auto root = parsed->root().as_struct();
    if (!root) return std::unexpected(root.error());
    auto version = root->scalar<std::uint16_t>(0);
    if (!version) return std::unexpected(version.error());
    auto dtype = root->scalar<std::uint16_t>(16);
    if (!dtype) return std::unexpected(dtype.error());
    if (*version != wire_version)
        return std::unexpected(error(wire::ErrorCode::invalid_value,
                                     "Unsupported tensor payload version"));
    if (*dtype != wire_f32)
        return std::unexpected(error(wire::ErrorCode::invalid_value,
                                     "Unsupported tensor payload dtype"));

    auto shape_reader = root->pointer(0).as_list();
    if (!shape_reader) return std::unexpected(shape_reader.error());
    if (shape_reader->element_size() != wire::ElementSize::eight_bytes ||
        shape_reader->size() > limits.max_rank)
        return std::unexpected(error(wire::ErrorCode::invalid_layout,
                                     "Malformed tensor shape list"));
    Shape shape;
    shape.reserve(static_cast<std::size_t>(shape_reader->size()));
    for (std::size_t i = 0; i < shape_reader->size(); ++i) {
        auto dim = shape_reader->scalar<std::uint64_t>(i);
        if (!dim) return std::unexpected(dim.error());
        if (*dim > limits.max_dimension ||
            *dim > std::numeric_limits<std::size_t>::max())
            return std::unexpected(error(wire::ErrorCode::invalid_value,
                                         "Invalid tensor dimension"));
        shape.push_back(static_cast<std::size_t>(*dim));
    }
    std::size_t count = 0, storage_bytes = 0;
    if (!shape_size(shape, limits, count, storage_bytes))
        return std::unexpected(error(wire::ErrorCode::limit,
                                     "Tensor shape or storage exceeds payload limits"));

    auto data_reader = root->pointer(1).as_list();
    if (!data_reader) return std::unexpected(data_reader.error());
    if (data_reader->element_size() != wire::ElementSize::byte ||
        data_reader->size() != storage_bytes)
        return std::unexpected(error(wire::ErrorCode::invalid_layout,
                                     "Tensor payload length does not match its shape"));
    auto tensor = Tensor::allocate(DType::f32, std::move(shape), limits.max_storage_bytes);
    if (!tensor)
        return std::unexpected(error(wire::ErrorCode::limit,
                                     "Unable to allocate tensor payload storage"));
    auto destination = tensor->view().storage;
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t bits = 0;
        for (unsigned j = 0; j < 4; ++j) {
            auto byte = data_reader->scalar<std::uint8_t>(i * 4 + j);
            if (!byte) return std::unexpected(byte.error());
            bits |= static_cast<std::uint32_t>(*byte) << (j * 8);
        }
        const float value = std::bit_cast<float>(bits);
        std::memcpy(destination.data() + i * sizeof(float), &value, sizeof(float));
    }
    return std::move(*tensor);
}

} // namespace cx::tensor::capnp
