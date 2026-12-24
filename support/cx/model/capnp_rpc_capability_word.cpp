// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_capability_word.hpp"

namespace cx::model::capnp::rpc::standard {

wire::Result<std::uint32_t> decode_capability_word(
    std::uint64_t word, wire::Position position) {
    if ((word & 3u) != 3u) {
        return std::unexpected(wire::Error{
            wire::ErrorCode::wrong_kind, position,
            "RPC capability pointer must have pointer type 3"});
    }
    if (static_cast<std::uint32_t>(word) != 3u) {
        return std::unexpected(wire::Error{
            wire::ErrorCode::invalid_pointer, position,
            "RPC capability pointer has nonzero reserved bits"});
    }
    return static_cast<std::uint32_t>(word >> 32);
}

std::uint64_t encode_capability_word(std::uint32_t index) noexcept {
    return (static_cast<std::uint64_t>(index) << 32) | std::uint64_t{3};
}

wire::Result<std::uint32_t> decode_capability_bytes(
    std::span<const std::byte, 8> bytes, wire::Position position) {
    std::uint64_t word = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        word |= static_cast<std::uint64_t>(std::to_integer<unsigned>(bytes[i])) << (8 * i);
    }
    return decode_capability_word(word, position);
}

CapabilityWordBytes encode_capability_bytes(std::uint32_t index) noexcept {
    const auto word = encode_capability_word(index);
    CapabilityWordBytes bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::byte>((word >> (8 * i)) & 0xffu);
    }
    return bytes;
}

} // namespace cx::model::capnp::rpc::standard
