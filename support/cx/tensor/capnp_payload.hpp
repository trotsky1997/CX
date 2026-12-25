// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tensor.hpp"
#include <cx/model/capnp.hpp>
#include <cstddef>
#include <cstdint>

namespace cx::tensor::capnp {

// Local cx-tensor payload format. This is an unpacked Cap'n Proto message,
// not a standard Cap'n Proto RPC protocol. Wire identity is the root struct
// layout: data word 0 contains UInt16 version at bit 0 and UInt16 dtype at
// bit 16; pointer 0 is List(UInt64) shape; pointer 1 is List(UInt8) data.
// Version 1 uses dtype 0 for CPU F32 and stores each IEEE-754 value as four
// little-endian bytes in dense row-major logical order.
enum class PayloadDType : std::uint16_t { f32 = 0 };

struct PayloadLimits {
    std::size_t max_message_bytes = 8 * 1024 * 1024;
    std::size_t max_storage_bytes = default_max_bytes;
    std::size_t max_rank = ::cx::tensor::max_rank;
    std::uint64_t max_dimension = static_cast<std::uint64_t>(-1);
    std::uint64_t max_elements = static_cast<std::uint64_t>(-1);
};

using PayloadResult = ::cx::model::capnp::impl::Result<Tensor>;
using EncodedPayloadResult = ::cx::model::capnp::impl::Result<cx::Buffer>;

// Packs any valid CPU F32 view by logical index order. The serialized payload
// always owns dense row-major bytes and carries its shape and dtype. Rank zero
// denotes one scalar; any zero extent denotes empty storage.
EncodedPayloadResult encode_payload(TensorView tensor, PayloadLimits limits = {});
// Decodes into an owning, contiguous CPU tensor.
PayloadResult decode_payload(cx::Bytes message, PayloadLimits limits = {});

} // namespace cx::tensor::capnp
