// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "frame.hpp"
#include <cx/model.hpp>
#include <cx/model/capnp_model.hpp>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <variant>

namespace cx::ipc {

enum class ModelFrameError { wrong_format, payload_too_large };
using ModelError = std::variant<ModelFrameError, ::cx::model::validation_error>;
template<class T> using ModelResult = std::expected<T, ModelError>;

namespace model_adapter_detail {
inline bool fits(std::size_t size, FrameLimits limits) noexcept {
    return size <= limits.max_payload && size <= std::numeric_limits<std::uint32_t>::max();
}

inline std::unexpected<ModelError> failure(ModelFrameError error) {
    return std::unexpected(ModelError{error});
}

inline std::unexpected<ModelError> failure(::cx::model::validation_error error) {
    return std::unexpected(ModelError{std::move(error)});
}

inline ModelResult<Frame> frame(::cx::Buffer payload, PayloadFormat format,
                                FrameKind kind, std::uint64_t id, FrameLimits limits) {
    if (!fits(payload.size(), limits)) return failure(ModelFrameError::payload_too_large);
    return Frame{kind, format, id, std::move(payload)};
}
} // namespace model_adapter_detail

// Payloads own their storage. Codec errors retain the original model diagnostics.
template<class T>
ModelResult<Frame> make_json_frame(const T& value, FrameKind kind = FrameKind::data,
                                  std::uint64_t id = 0, FrameLimits limits = {},
                                  ::cx::model::options options = {}) {
    namespace detail = model_adapter_detail;
    if (options.max_bytes > limits.max_payload) options.max_bytes = limits.max_payload;
    auto json = ::cx::model::dump_json(value, options);
    if (!json) return detail::failure(std::move(json.error()));
    if (!detail::fits(json->size(), limits)) return detail::failure(ModelFrameError::payload_too_large);
    auto bytes = std::as_bytes(std::span(json->data(), json->size()));
    return detail::frame(::cx::Buffer::copy(bytes), PayloadFormat::json, kind, id, limits);
}

template<class T>
ModelResult<T> decode_json_frame(const Frame& frame, FrameLimits limits = {},
                                ::cx::model::options options = {}) {
    namespace detail = model_adapter_detail;
    if (frame.format != PayloadFormat::json) return detail::failure(ModelFrameError::wrong_format);
    if (!detail::fits(frame.payload.size(), limits)) return detail::failure(ModelFrameError::payload_too_large);
    if (options.max_bytes > limits.max_payload) options.max_bytes = limits.max_payload;
    const auto bytes = frame.payload.bytes();
    const auto text = bytes.empty() ? std::string_view{} :
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    auto value = ::cx::model::validate_json<T>(text, options);
    if (!value) return detail::failure(std::move(value.error()));
    return std::move(*value);
}

template<class T>
ModelResult<Frame> make_capnp_frame(const T& value, FrameKind kind = FrameKind::data,
                                   std::uint64_t id = 0, FrameLimits limits = {},
                                   ::cx::model::capnp::CodecOptions options = {}) {
    namespace detail = model_adapter_detail;
    if (options.model.max_bytes > limits.max_payload) options.model.max_bytes = limits.max_payload;
    auto payload = ::cx::model::capnp::encode_model(value, options);
    if (!payload) return detail::failure(std::move(payload.error()));
    return detail::frame(std::move(*payload), PayloadFormat::capnp, kind, id, limits);
}

template<class T>
ModelResult<T> decode_capnp_frame(const Frame& frame, FrameLimits limits = {},
                                 ::cx::model::capnp::CodecOptions options = {}) {
    namespace detail = model_adapter_detail;
    if (frame.format != PayloadFormat::capnp) return detail::failure(ModelFrameError::wrong_format);
    if (!detail::fits(frame.payload.size(), limits)) return detail::failure(ModelFrameError::payload_too_large);
    if (options.model.max_bytes > limits.max_payload) options.model.max_bytes = limits.max_payload;
    auto value = ::cx::model::capnp::decode_model<T>(frame.payload.bytes(), options);
    if (!value) return detail::failure(std::move(value.error()));
    return std::move(*value);
}

} // namespace cx::ipc
