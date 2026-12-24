// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_rpc_capability_word.hpp"
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace rpc = cx::model::capnp::rpc::standard;
namespace wire = cx::model::capnp::impl;

int main() {
    constexpr std::array<std::uint32_t, 5> indices{
        0u, 1u, 0x12345678u, 0x80000000u,
        std::numeric_limits<std::uint32_t>::max()};
    constexpr std::array<std::uint64_t, 5> words{
        0x0000000000000003ULL, 0x0000000100000003ULL,
        0x1234567800000003ULL, 0x8000000000000003ULL,
        0xffffffff00000003ULL};
    for (std::size_t i = 0; i < indices.size(); ++i) {
        assert(rpc::encode_capability_word(indices[i]) == words[i]);
        const auto decoded = rpc::decode_capability_word(words[i]);
        assert(decoded && *decoded == indices[i]);
        const auto bytes = rpc::encode_capability_bytes(indices[i]);
        const auto decoded_bytes = rpc::decode_capability_bytes(bytes);
        assert(decoded_bytes && *decoded_bytes == indices[i]);
    }

    const rpc::CapabilityWordBytes canonical{
        std::byte{0x03}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x78}, std::byte{0x56}, std::byte{0x34}, std::byte{0x12}};
    assert(rpc::encode_capability_bytes(0x12345678u) == canonical);
    const auto index = rpc::decode_capability_bytes(canonical);
    assert(index && *index == 0x12345678u);

    const wire::Position position{2, 17, 136};
    for (std::uint64_t kind = 0; kind < 3; ++kind) {
        const auto result = rpc::decode_capability_word(0x1234567800000000ULL | kind, position);
        assert(!result);
        assert(result.error().kind == wire::ErrorCode::wrong_kind);
        assert(result.error().position == position);
    }
    for (unsigned bit = 2; bit < 32; ++bit) {
        const auto malformed = 0x1234567800000003ULL | (std::uint64_t{1} << bit);
        const auto result = rpc::decode_capability_word(malformed, position);
        assert(!result);
        assert(result.error().kind == wire::ErrorCode::invalid_pointer);
        assert(result.error().position == position);
    }
    auto malformed_bytes = canonical;
    malformed_bytes[3] = std::byte{0x80};
    const auto malformed = rpc::decode_capability_bytes(malformed_bytes, position);
    assert(!malformed);
    assert(malformed.error().kind == wire::ErrorCode::invalid_pointer);
    assert(malformed.error().position == position);
}
