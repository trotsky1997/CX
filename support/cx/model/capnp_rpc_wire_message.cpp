// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_wire_message.hpp"

#include <type_traits>
#include <utility>

namespace cx::model::capnp::rpc::standard {
namespace {

wire::Error unsupported_tag(wire::Position position) {
    return {wire::ErrorCode::invalid_value, position, "Unsupported rpc.capnp Message tag"};
}

} // namespace

wire::Result<::cx::Buffer> encode_message(const Message& message, wire::Limits limits) {
    wire::Builder builder(limits);
    auto root = builder.root().init_struct({1, 1});
    if (!root) return std::unexpected(root.error());

    auto arm = root->pointer(0);
    if (!arm) return std::unexpected(arm.error());

    wire::Result<void> encoded;
    std::uint16_t tag = 0;
    auto result = std::visit([&](const auto& value) -> wire::Result<void> {
        using T = std::remove_cvref_t<decltype(value)>;
        if constexpr (std::same_as<T, Bootstrap>) {
            tag = static_cast<std::uint16_t>(MessageKind::bootstrap);
            return encode_bootstrap(*arm, value);
        } else if constexpr (std::same_as<T, Call>) {
            tag = static_cast<std::uint16_t>(MessageKind::call);
            return encode_call(*arm, value, limits);
        } else if constexpr (std::same_as<T, Return>) {
            tag = static_cast<std::uint16_t>(MessageKind::returned);
            return encode_return(*arm, value, limits);
        } else if constexpr (std::same_as<T, Finish>) {
            tag = static_cast<std::uint16_t>(MessageKind::finish);
            return encode_finish(*arm, value);
        } else if constexpr (std::same_as<T, Release>) {
            tag = static_cast<std::uint16_t>(MessageKind::release);
            return encode_release(*arm, value);
        } else {
            tag = static_cast<std::uint16_t>(MessageKind::abort);
            return encode_exception(*arm, value);
        }
    }, message);
    if (!result) return std::unexpected(result.error());

    auto tagged = root->set_scalar<std::uint16_t>(0, tag);
    if (!tagged) return std::unexpected(tagged.error());
    return builder.finish();
}

wire::Result<Message> decode_message(::cx::Bytes bytes, wire::Limits limits) {
    auto reader = wire::Reader::parse(bytes, limits);
    if (!reader) return std::unexpected(reader.error());

    auto root_pointer = reader->root();
    auto root = root_pointer.as_struct();
    if (!root) return std::unexpected(root.error());
    if (root->layout().data_words < 1 || root->layout().pointer_count < 1) {
        return std::unexpected(wire::Error{wire::ErrorCode::invalid_layout, root->position(),
                                           "rpc.capnp Message requires one data word and one pointer"});
    }

    auto tag = root->scalar<std::uint16_t>(0);
    if (!tag) return std::unexpected(tag.error());
    auto arm = root->pointer(0);

    switch (*tag) {
    case static_cast<std::uint16_t>(MessageKind::bootstrap): {
        auto value = decode_bootstrap(arm);
        if (!value) return std::unexpected(value.error());
        return Message{std::move(*value)};
    }
    case static_cast<std::uint16_t>(MessageKind::call): {
        auto value = decode_call(arm, limits);
        if (!value) return std::unexpected(value.error());
        return Message{std::move(*value)};
    }
    case static_cast<std::uint16_t>(MessageKind::returned): {
        auto value = decode_return(arm, limits);
        if (!value) return std::unexpected(value.error());
        return Message{std::move(*value)};
    }
    case static_cast<std::uint16_t>(MessageKind::finish): {
        auto value = decode_finish(arm);
        if (!value) return std::unexpected(value.error());
        return Message{std::move(*value)};
    }
    case static_cast<std::uint16_t>(MessageKind::release): {
        auto value = decode_release(arm);
        if (!value) return std::unexpected(value.error());
        return Message{std::move(*value)};
    }
    case static_cast<std::uint16_t>(MessageKind::abort): {
        auto value = decode_exception(arm);
        if (!value) return std::unexpected(value.error());
        return Message{std::move(*value)};
    }
    default:
        return std::unexpected(unsupported_tag(root->position()));
    }
}

} // namespace cx::model::capnp::rpc::standard
