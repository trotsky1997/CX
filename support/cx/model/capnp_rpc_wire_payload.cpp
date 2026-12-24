// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_wire_payload.hpp"

#include <optional>
#include <utility>

namespace cx::model::capnp::rpc::standard {
namespace {

std::unexpected<wire::Error> invalid(const char* message, wire::Position position = {}) {
    return std::unexpected(wire::Error{wire::ErrorCode::invalid_value, position, message});
}

std::unexpected<wire::Error> unsupported(const char* message, wire::Position position = {}) {
    return std::unexpected(wire::Error{wire::ErrorCode::unsupported_capability, position, message});
}

// These operations are available only in SDK revisions exposing capability
// pointers. Ordinary content can still be copied on revisions without them.
template<class Pointer>
wire::Result<void> write_capability(Pointer destination, std::uint32_t index) {
    if constexpr (requires { destination.set_capability_index(index); }) {
        return destination.set_capability_index(index);
    } else {
        return unsupported("PointerBuilder does not support capability indices");
    }
}

template<class Pointer>
wire::Result<std::optional<std::uint32_t>> read_capability(Pointer source) {
    if constexpr (requires { source.capability_index(); }) {
        auto index = source.capability_index();
        if (index) return std::optional<std::uint32_t>{*index};
        if (index.error().kind != wire::ErrorCode::wrong_kind)
            return std::unexpected(index.error());
    }
    return std::optional<std::uint32_t>{};
}

wire::Result<void> encode_descriptor(wire::StructBuilder entry,
                                     const CapabilityDescriptor& descriptor) {
    std::uint16_t tag;
    switch (descriptor.kind) {
    case CapabilityKind::none: tag = 0; break;
    case CapabilityKind::sender_hosted: tag = 1; break;
    case CapabilityKind::sender_promise: tag = 2; break;
    case CapabilityKind::receiver_hosted: tag = 3; break;
    case CapabilityKind::receiver_answer: tag = 4; break;
    default: return unsupported("Unsupported capability descriptor arm");
    }
    auto result = entry.set_scalar<std::uint16_t>(0, tag);
    if (!result) return result;
    if (tag >= 1 && tag <= 3)
        return entry.set_scalar<std::uint32_t>(32, descriptor.id);
    if (tag == 4) {
        auto pointer = entry.pointer(0);
        if (!pointer) return std::unexpected(pointer.error());
        return encode_promised_answer(*pointer, descriptor.id, descriptor.pointer_fields);
    }
    return {};
}

wire::Result<CapabilityDescriptor> decode_descriptor(wire::StructReader entry) {
    auto fd = entry.scalar<std::uint8_t>(16, 255);
    if (!fd) return std::unexpected(fd.error());
    if (*fd != 255) return unsupported("Attached file descriptors are unsupported", entry.position());
    auto tag = entry.scalar<std::uint16_t>(0);
    if (!tag) return std::unexpected(tag.error());
    CapabilityDescriptor descriptor;
    switch (*tag) {
    case 0: descriptor.kind = CapabilityKind::none; break;
    case 1: descriptor.kind = CapabilityKind::sender_hosted; break;
    case 2: descriptor.kind = CapabilityKind::sender_promise; break;
    case 3: descriptor.kind = CapabilityKind::receiver_hosted; break;
    case 4: {
        auto answer = decode_promised_answer(entry.pointer(0));
        if (!answer) return std::unexpected(answer.error());
        descriptor.kind = CapabilityKind::receiver_answer;
        descriptor.id = answer->id;
        descriptor.pointer_fields = std::move(answer->pointer_fields);
        return descriptor;
    }
    default: return unsupported("Unsupported capability descriptor arm", entry.position());
    }
    if (*tag >= 1 && *tag <= 3) {
        auto id = entry.scalar<std::uint32_t>(32);
        if (!id) return std::unexpected(id.error());
        descriptor.id = *id;
    }
    return descriptor;
}

} // namespace

wire::Result<void> encode_payload(wire::PointerBuilder destination,
                                  const Payload& payload, wire::Limits limits) {
    if (payload.capabilities.size() > limits.max_list_elements)
        return invalid("Capability table exceeds list limit");
    if (payload.content_is_capability && payload.capability_index >= payload.capabilities.size())
        return invalid("Root capability index is outside the capability table");

    auto object = destination.init_struct({0, 2});
    if (!object) return std::unexpected(object.error());
    auto content = object->pointer(0);
    if (!content) return std::unexpected(content.error());
    if (payload.content_is_capability) {
        auto result = write_capability(*content, payload.capability_index);
        if (!result) return result;
    } else {
        auto reader = wire::Reader::parse(payload.content, limits);
        if (!reader) return std::unexpected(reader.error());
        auto result = copy_rpc_content(reader->root(), *content, payload.capabilities.size(), limits);
        if (!result) return result;
    }

    auto table_pointer = object->pointer(1);
    if (!table_pointer) return std::unexpected(table_pointer.error());
    auto table = table_pointer->init_struct_list({1, 1}, payload.capabilities.size());
    if (!table) return std::unexpected(table.error());
    for (std::size_t i = 0; i < payload.capabilities.size(); ++i) {
        auto entry = table->structure(i);
        if (!entry) return std::unexpected(entry.error());
        auto result = encode_descriptor(*entry, payload.capabilities[i]);
        if (!result) return result;
    }
    return {};
}

wire::Result<Payload> decode_payload(wire::PointerReader source, wire::Limits limits) {
    auto object = source.as_struct();
    if (!object) return std::unexpected(object.error());
    auto table = object->pointer(1).as_list();
    if (!table) return std::unexpected(table.error());
    if (table->size() > limits.max_list_elements)
        return invalid("Capability table exceeds list limit", table->position());
    if (table->size() != 0 && table->element_size() != wire::ElementSize::composite)
        return std::unexpected(wire::Error{wire::ErrorCode::wrong_kind, table->position(),
                                           "Capability table must be a composite list"});

    Payload payload;
    payload.capabilities.reserve(static_cast<std::size_t>(table->size()));
    for (std::size_t i = 0; i < table->size(); ++i) {
        auto entry = table->structure(i);
        if (!entry) return std::unexpected(entry.error());
        auto descriptor = decode_descriptor(*entry);
        if (!descriptor) return std::unexpected(descriptor.error());
        payload.capabilities.push_back(std::move(*descriptor));
    }

    auto content = object->pointer(0);
    auto index = read_capability(content);
    if (!index) return std::unexpected(index.error());
    if (*index) {
        if (**index >= payload.capabilities.size())
            return invalid("Root capability index is outside the capability table", content.position());
        payload.content_is_capability = true;
        payload.capability_index = **index;
        return payload;
    }

    wire::Builder owned(limits);
    auto copied = copy_rpc_content(content, owned.root(), payload.capabilities.size(), limits);
    if (!copied) return std::unexpected(copied.error());
    auto frame = owned.finish();
    if (!frame) return std::unexpected(frame.error());
    payload.content = std::move(*frame);
    return payload;
}

} // namespace cx::model::capnp::rpc::standard
