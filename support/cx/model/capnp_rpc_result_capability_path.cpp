// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_result_capability_path.hpp"

#include <limits>

namespace cx::model::capnp::rpc::standard {
namespace {

std::unexpected<wire::Error> failure(wire::ErrorCode kind, const char* message,
                                      wire::Position position = {}) {
    return std::unexpected(wire::Error{kind, position, message});
}

wire::Result<ResultCapability> resolve_descriptor(const Payload& payload,
                                                   std::uint32_t index,
                                                   wire::Position position = {}) {
    if (index >= payload.capabilities.size())
        return failure(wire::ErrorCode::invalid_value,
                       "Capability index is outside the result table", position);
    const auto& descriptor = payload.capabilities[index];
    if (descriptor.kind == CapabilityKind::none)
        return failure(wire::ErrorCode::wrong_kind,
                       "Result capability descriptor is missing", position);
    if (descriptor.kind != CapabilityKind::sender_hosted)
        return failure(wire::ErrorCode::unsupported_capability,
                       "Result capability is not senderHosted", position);
    return ResultCapability{index, descriptor.id};
}

} // namespace

wire::Result<ResultCapability> select_result_capability(
    const Payload& payload, std::span<const std::uint16_t> pointer_fields,
    wire::Limits limits) {
    if (pointer_fields.size() > limits.max_depth)
        return failure(wire::ErrorCode::limit, "Result capability path exceeds depth limit");
    if (payload.capabilities.size() > limits.max_list_elements)
        return failure(wire::ErrorCode::limit, "Result capability table exceeds list limit");

    if (payload.content_is_capability) {
        if (!pointer_fields.empty())
            return failure(wire::ErrorCode::wrong_kind,
                           "Cannot traverse a root capability as a struct");
        return resolve_descriptor(payload, payload.capability_index);
    }
    if (pointer_fields.empty())
        return failure(wire::ErrorCode::wrong_kind, "Result has no explicit root capability");

    auto reader = wire::Reader::parse(payload.content, limits);
    if (!reader) return std::unexpected(reader.error());
    auto pointer = reader->root();
    for (auto field : pointer_fields) {
        if (pointer.is_null())
            return failure(wire::ErrorCode::wrong_kind, "Result path contains a null pointer",
                           pointer.position());
        auto structure = pointer.as_struct();
        if (!structure) return std::unexpected(structure.error());
        if (field >= structure->layout().pointer_count)
            return failure(wire::ErrorCode::wrong_kind, "Result pointer field is absent",
                           structure->position());
        pointer = structure->pointer(field);
    }
    if (pointer.is_null())
        return failure(wire::ErrorCode::wrong_kind, "Result capability pointer is null",
                       pointer.position());
    auto index = pointer.capability_index();
    if (!index) return std::unexpected(index.error());
    return resolve_descriptor(payload, *index, pointer.position());
}

} // namespace cx::model::capnp::rpc::standard
