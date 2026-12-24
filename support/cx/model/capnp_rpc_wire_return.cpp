// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_wire_return.hpp"

namespace cx::model::capnp::rpc::standard {
namespace {
wire::Error invalid_return(wire::Position position, std::string_view message) {
    return {wire::ErrorCode::invalid_value, position, message};
}

bool has_capabilities(const Payload& payload) {
    return payload.content_is_capability || !payload.capabilities.empty();
}
}

wire::Result<void> encode_exception(wire::PointerBuilder pointer, const RemoteException& value) {
    auto object = pointer.init_struct({1, 2});
    if (!object) return std::unexpected(object.error());
    auto type = object->set_scalar<std::uint16_t>(32, value.type);
    if (!type) return std::unexpected(type.error());
    auto reason = object->pointer(0);
    if (!reason) return std::unexpected(reason.error());
    return reason->set_text(value.reason);
}

wire::Result<RemoteException> decode_exception(wire::PointerReader pointer) {
    auto object = pointer.as_struct();
    if (!object) return std::unexpected(object.error());
    auto type = object->scalar<std::uint16_t>(32);
    if (!type) return std::unexpected(type.error());
    auto reason = object->pointer(0).text();
    if (!reason) return std::unexpected(reason.error());
    return RemoteException{std::string(*reason), *type};
}

wire::Result<void> encode_return(wire::PointerBuilder pointer, const Return& value, wire::Limits limits) {
    std::uint16_t tag;
    switch (value.kind) {
    case ReturnKind::results:
        if (value.no_finish_needed && has_capabilities(value.results))
            return std::unexpected(invalid_return({}, "noFinishNeeded cannot be used with capabilities"));
        tag = 0;
        break;
    case ReturnKind::exception: tag = 1; break;
    case ReturnKind::canceled: tag = 2; break;
    default: return std::unexpected(invalid_return({}, "Unsupported return kind"));
    }
    auto object = pointer.init_struct({2, 1});
    if (!object) return std::unexpected(object.error());
    auto answer = object->set_scalar<std::uint32_t>(0, value.answer);
    if (!answer) return std::unexpected(answer.error());
    auto release = object->set_scalar<bool>(32, value.release_parameter_caps, true);
    if (!release) return std::unexpected(release.error());
    auto finish = object->set_scalar<bool>(33, value.no_finish_needed);
    if (!finish) return std::unexpected(finish.error());
    auto discriminant = object->set_scalar<std::uint16_t>(48, tag);
    if (!discriminant) return std::unexpected(discriminant.error());
    if (value.kind == ReturnKind::canceled) return {};
    auto arm = object->pointer(0);
    if (!arm) return std::unexpected(arm.error());
    if (value.kind == ReturnKind::exception) return encode_exception(*arm, value.exception);
    return encode_payload(*arm, value.results, limits);
}

wire::Result<Return> decode_return(wire::PointerReader pointer, wire::Limits limits) {
    auto object = pointer.as_struct();
    if (!object) return std::unexpected(object.error());
    auto answer = object->scalar<std::uint32_t>(0);
    if (!answer) return std::unexpected(answer.error());
    auto release = object->scalar<bool>(32, true);
    if (!release) return std::unexpected(release.error());
    auto finish = object->scalar<bool>(33);
    if (!finish) return std::unexpected(finish.error());
    auto tag = object->scalar<std::uint16_t>(48);
    if (!tag) return std::unexpected(tag.error());
    Return result;
    result.answer = *answer;
    result.release_parameter_caps = *release;
    result.no_finish_needed = *finish;
    switch (*tag) {
    case 0: {
        result.kind = ReturnKind::results;
        auto payload = decode_payload(object->pointer(0), limits);
        if (!payload) return std::unexpected(payload.error());
        if (*finish && has_capabilities(*payload))
            return std::unexpected(invalid_return(object->position(), "noFinishNeeded cannot be used with capabilities"));
        result.results = std::move(*payload);
        break;
    }
    case 1: {
        result.kind = ReturnKind::exception;
        auto exception = decode_exception(object->pointer(0));
        if (!exception) return std::unexpected(exception.error());
        result.exception = std::move(*exception);
        break;
    }
    case 2:
        result.kind = ReturnKind::canceled;
        break;
    default:
        return std::unexpected(invalid_return(object->position(), "Unsupported return routing variant"));
    }
    return result;
}
} // namespace cx::model::capnp::rpc::standard
