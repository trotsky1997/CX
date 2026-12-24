// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_wire_control.hpp"

namespace cx::model::capnp::rpc::standard {

wire::Result<void> encode_bootstrap(wire::PointerBuilder pointer, const Bootstrap& value) {
    auto object = pointer.init_struct({1, 1});
    if (!object) return std::unexpected(object.error());
    // The deprecated object pointer remains null in the initialized struct.
    return object->set_scalar<std::uint32_t>(0, value.question);
}

wire::Result<Bootstrap> decode_bootstrap(wire::PointerReader pointer) {
    auto object = pointer.as_struct();
    if (!object) return std::unexpected(object.error());
    if (!object->pointer(0).is_null()) {
        return std::unexpected(wire::Error{wire::ErrorCode::invalid_value,
            object->position(), "Bootstrap deprecated object ID is unsupported"});
    }
    auto question = object->scalar<std::uint32_t>(0);
    if (!question) return std::unexpected(question.error());
    return Bootstrap{*question};
}

wire::Result<void> encode_finish(wire::PointerBuilder pointer, const Finish& value) {
    auto object = pointer.init_struct({1, 0});
    if (!object) return std::unexpected(object.error());
    auto question = object->set_scalar<std::uint32_t>(0, value.question);
    if (!question) return std::unexpected(question.error());
    auto release = object->set_scalar<bool>(32, value.release_result_caps, true);
    if (!release) return std::unexpected(release.error());
    return object->set_scalar<bool>(33, value.early_cancellation_workaround, true);
}

wire::Result<Finish> decode_finish(wire::PointerReader pointer) {
    auto object = pointer.as_struct();
    if (!object) return std::unexpected(object.error());
    auto question = object->scalar<std::uint32_t>(0);
    if (!question) return std::unexpected(question.error());
    // Cap'n Proto stores scalar fields XORed with their schema defaults.
    auto release = object->scalar<bool>(32, true);
    if (!release) return std::unexpected(release.error());
    auto early = object->scalar<bool>(33, true);
    if (!early) return std::unexpected(early.error());
    return Finish{*question, *release, *early};
}

wire::Result<void> encode_release(wire::PointerBuilder pointer, const Release& value) {
    if (value.reference_count == 0) {
        return std::unexpected(wire::Error{wire::ErrorCode::invalid_value, {},
            "Release reference count must be positive"});
    }
    auto object = pointer.init_struct({1, 0});
    if (!object) return std::unexpected(object.error());
    auto id = object->set_scalar<std::uint32_t>(0, value.id);
    if (!id) return std::unexpected(id.error());
    return object->set_scalar<std::uint32_t>(32, value.reference_count);
}

wire::Result<Release> decode_release(wire::PointerReader pointer) {
    auto object = pointer.as_struct();
    if (!object) return std::unexpected(object.error());
    auto id = object->scalar<std::uint32_t>(0);
    if (!id) return std::unexpected(id.error());
    auto count = object->scalar<std::uint32_t>(32);
    if (!count) return std::unexpected(count.error());
    if (*count == 0) {
        return std::unexpected(wire::Error{wire::ErrorCode::invalid_value,
            object->position(), "Release reference count must be positive"});
    }
    return Release{*id, *count};
}

} // namespace cx::model::capnp::rpc::standard
