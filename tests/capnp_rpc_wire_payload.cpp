// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_rpc_wire_payload.hpp"

#include <cassert>
#include <cstdint>
#include <utility>

namespace {
namespace rpc = cx::model::capnp::rpc::standard;
namespace wire = cx::model::capnp::impl;

void ordinary_payload_round_trip() {
    wire::Builder content;
    auto root = content.root().init_struct({1, 1});
    assert(root);
    auto scalar = root->set_scalar<std::uint32_t>(0, 123456);
    assert(scalar);
    auto text_pointer = root->pointer(0);
    assert(text_pointer);
    auto text = text_pointer->set_text("payload text");
    assert(text);
    auto frame = content.finish();
    assert(frame);

    rpc::Payload payload;
    payload.content = std::move(*frame);
    payload.capabilities = {
        {rpc::CapabilityKind::none, 0, {}},
        {rpc::CapabilityKind::sender_hosted, 12, {}},
        {rpc::CapabilityKind::sender_promise, 13, {}},
        {rpc::CapabilityKind::receiver_hosted, 14, {}},
        {rpc::CapabilityKind::receiver_answer, 15, {0, 2, 7}}
    };
    wire::Builder message;
    auto encoded = rpc::encode_payload(message.root(), payload);
    assert(encoded);
    auto bytes = message.finish();
    assert(bytes);
    auto reader = wire::Reader::parse(*bytes);
    assert(reader);
    auto decoded = rpc::decode_payload(reader->root());
    assert(decoded);
    assert(!decoded->content_is_capability);
    assert(decoded->capabilities.size() == payload.capabilities.size());
    for (std::size_t i = 0; i < payload.capabilities.size(); ++i) {
        assert(decoded->capabilities[i].kind == payload.capabilities[i].kind);
        assert(decoded->capabilities[i].id == payload.capabilities[i].id);
        assert(decoded->capabilities[i].pointer_fields == payload.capabilities[i].pointer_fields);
    }
    auto content_reader = wire::Reader::parse(decoded->content);
    assert(content_reader);
    auto structure = content_reader->root().as_struct();
    assert(structure);
    auto value = structure->scalar<std::uint32_t>(0);
    assert(value && *value == 123456);
    auto value_text = structure->pointer(0).text();
    assert(value_text && *value_text == "payload text");
}

void root_capability_bounds() {
    rpc::Payload payload;
    payload.content_is_capability = true;
    payload.capability_index = 0;
    wire::Builder message;
    auto empty_table = rpc::encode_payload(message.root(), payload);
    assert(!empty_table && empty_table.error().kind == wire::ErrorCode::invalid_value);
    payload.capabilities.push_back({rpc::CapabilityKind::sender_hosted, 42, {}});
    payload.capability_index = 1;
    auto past_end = rpc::encode_payload(message.root(), payload);
    assert(!past_end && past_end.error().kind == wire::ErrorCode::invalid_value);
}

template<class Pointer>
void root_capability_round_trip() {
    if constexpr (requires(Pointer p) { p.set_capability_index(std::uint32_t{}); } &&
                  requires(wire::PointerReader p) { p.capability_index(); }) {
        rpc::Payload payload;
        payload.content_is_capability = true;
        payload.capability_index = 1;
        payload.capabilities = {{rpc::CapabilityKind::none, 0, {}},
                                {rpc::CapabilityKind::sender_hosted, 42, {}}};
        wire::Builder message;
        auto encoded = rpc::encode_payload(message.root(), payload);
        assert(encoded);
        auto bytes = message.finish();
        assert(bytes);
        auto reader = wire::Reader::parse(*bytes);
        assert(reader);
        auto decoded = rpc::decode_payload(reader->root());
        assert(decoded && decoded->content_is_capability && decoded->capability_index == 1);
        assert(decoded->capabilities.size() == 2);
        assert(decoded->capabilities[1].id == 42);

        wire::Builder malformed;
        auto object = malformed.root().init_struct({0, 2});
        assert(object);
        auto pointer = object->pointer(0);
        assert(pointer);
        Pointer cap = *pointer;
        auto set = cap.set_capability_index(1);
        assert(set);
        auto bad_bytes = malformed.finish();
        assert(bad_bytes);
        auto bad_reader = wire::Reader::parse(*bad_bytes);
        assert(bad_reader);
        auto rejected = rpc::decode_payload(bad_reader->root());
        assert(!rejected && rejected.error().kind == wire::ErrorCode::invalid_value);
    }
}

void unsupported_descriptor_rejected() {
    wire::Builder message;
    auto object = message.root().init_struct({0, 2});
    assert(object);
    auto pointer = object->pointer(1);
    assert(pointer);
    auto table = pointer->init_struct_list({1, 1}, 1);
    assert(table);
    auto entry = table->structure(0);
    assert(entry);
    auto tag = entry->set_scalar<std::uint16_t>(0, 5);
    assert(tag);
    auto bytes = message.finish();
    assert(bytes);
    auto reader = wire::Reader::parse(*bytes);
    assert(reader);
    auto result = rpc::decode_payload(reader->root());
    assert(!result && result.error().kind == wire::ErrorCode::unsupported_capability);
}

void attached_fd_rejected() {
    wire::Builder message;
    auto object = message.root().init_struct({0, 2});
    assert(object);
    auto pointer = object->pointer(1);
    assert(pointer);
    auto table = pointer->init_struct_list({1, 1}, 1);
    assert(table);
    auto entry = table->structure(0);
    assert(entry);
    auto fd = entry->set_scalar<std::uint8_t>(16, 3, 255);
    assert(fd);
    auto bytes = message.finish();
    assert(bytes);
    auto reader = wire::Reader::parse(*bytes);
    assert(reader);
    auto result = rpc::decode_payload(reader->root());
    assert(!result && result.error().kind == wire::ErrorCode::unsupported_capability);
}

} // namespace

int main() {
    ordinary_payload_round_trip();
    root_capability_bounds();
    root_capability_round_trip<wire::PointerBuilder>();
    unsupported_descriptor_rejected();
    attached_fd_rejected();
}
