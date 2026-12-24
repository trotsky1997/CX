// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_result_capability_path.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <variant>

namespace {
namespace rpc = cx::model::capnp::rpc::standard;
namespace wire = cx::model::capnp::impl;

// Construct a local standard Return frame. Its result is a struct with one
// pointer field containing capability-table index zero.
rpc::Payload field_payload() {
    constexpr std::array<std::uint64_t, 12> words{
        0x0001000100000000ULL, // Message root
        3,                     // return arm
        0x0001000200000000ULL, // Return struct
        0, 0,                  // Return data
        0x0002000000000000ULL, // Payload struct
        0x0001000000000004ULL, // content struct at word 8
        1ULL | (1ULL << 2) | (7ULL << 32) | (2ULL << 35),
        3,                     // capability pointer, index 0
        (1ULL << 2) | (1ULL << 32) | (1ULL << 48), // composite tag
        1ULL | (42ULL << 32),  // senderHosted 42, default attachedFd
        0
    };
    std::array<std::byte, 8 + words.size() * 8> frame{};
    frame[4] = std::byte{12}; // one segment of 12 words
    for (std::size_t i = 0; i < words.size(); ++i)
        for (unsigned j = 0; j < 8; ++j)
            frame[8 + i * 8 + j] = static_cast<std::byte>((words[i] >> (8 * j)) & 255);
    auto message = rpc::decode_message(::cx::Bytes{frame.data(), frame.size()});
    assert(message);
    auto* result = std::get_if<rpc::Return>(&*message);
    assert(result);
    return std::move(result->results);
}

void root_selection() {
    rpc::Payload payload;
    payload.content_is_capability = true;
    payload.capability_index = 1;
    payload.capabilities = {{rpc::CapabilityKind::none, 0, {}},
                            {rpc::CapabilityKind::sender_hosted, 73, {}}};
    auto selected = rpc::select_result_capability(payload, {});
    assert(selected && selected->descriptor_index == 1 && selected->sender_hosted_id == 73);
    const std::array<std::uint16_t, 1> field{0};
    assert(!rpc::select_result_capability(payload, field));
    payload.capabilities[1].kind = rpc::CapabilityKind::sender_promise;
    auto unsupported = rpc::select_result_capability(payload, {});
    assert(!unsupported && unsupported.error().kind == wire::ErrorCode::unsupported_capability);
    payload.capability_index = 2;
    auto invalid = rpc::select_result_capability(payload, {});
    assert(!invalid && invalid.error().kind == wire::ErrorCode::invalid_value);
    payload.capability_index = 0;
    assert(!rpc::select_result_capability(payload, {}));
}

void field_selection() {
    auto payload = field_payload();
    const std::array<std::uint16_t, 1> field{0};
    const std::array<std::uint16_t, 1> absent{1};
    const std::array<std::uint16_t, 2> through_capability{0, 0};
    auto selected = rpc::select_result_capability(payload, field);
    assert(selected && selected->descriptor_index == 0 && selected->sender_hosted_id == 42);
    assert(!rpc::select_result_capability(payload, {}));
    assert(!rpc::select_result_capability(payload, absent));
    assert(!rpc::select_result_capability(payload, through_capability));
    wire::Limits limits;
    limits.max_depth = 0;
    auto bounded = rpc::select_result_capability(payload, field, limits);
    assert(!bounded && bounded.error().kind == wire::ErrorCode::limit);
    payload.capabilities[0].kind = rpc::CapabilityKind::receiver_hosted;
    auto unsupported = rpc::select_result_capability(payload, field);
    assert(!unsupported && unsupported.error().kind == wire::ErrorCode::unsupported_capability);
    payload.capabilities.clear();
    auto invalid = rpc::select_result_capability(payload, field);
    assert(!invalid && invalid.error().kind == wire::ErrorCode::invalid_value);
}

} // namespace

int main() {
    root_selection();
    field_selection();
}
