// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace cx::model::capnp::rpc::standard {
namespace wire = ::cx::model::capnp::impl;

// A capability pointer is an RPC capability-table index, never an address.
// The low 32 bits must equal 3. The upper 32 bits hold the index.
using CapabilityWordBytes = std::array<std::byte, 8>;

// Numeric words use host integers with wire bit numbering.
wire::Result<std::uint32_t> decode_capability_word(
    std::uint64_t word, wire::Position position = {});
std::uint64_t encode_capability_word(std::uint32_t index) noexcept;

// Byte forms always use little-endian order, independent of host endianness.
// The fixed extent requires exactly one complete pointer word.
wire::Result<std::uint32_t> decode_capability_bytes(
    std::span<const std::byte, 8> bytes, wire::Position position = {});
CapabilityWordBytes encode_capability_bytes(std::uint32_t index) noexcept;

} // namespace cx::model::capnp::rpc::standard
