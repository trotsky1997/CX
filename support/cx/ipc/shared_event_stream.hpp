// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "shared_mailbox.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace cx::ipc {

enum class EventEncoding : std::uint8_t { json = 1, capnp = 2 };

enum class EventStreamFault {
    cancelled,
    invalid_configuration,
    malformed_envelope,
    unsupported_envelope,
    unexpected_event_type,
    unsupported_event_version,
    unexpected_encoding,
    payload_too_large
};

using MailboxError = std::remove_cvref_t<decltype(
    std::declval<SharedMailbox&>().publish(
        std::declval<::cx::Bytes>(), std::chrono::milliseconds{}).error())>;

struct EventMailboxError { MailboxError error; };
struct EventCodecError { std::string message; };
using EventStreamError = std::variant<EventStreamFault, EventMailboxError, EventCodecError>;
template<class T> using EventResult = std::expected<T, EventStreamError>;

// The codec owns its validation policy. Both callbacks must enforce the supplied
// byte limit during encoding/decoding, including any parser traversal limits.
template<class T>
struct EventCodec {
    EventEncoding encoding;
    std::function<std::expected<::cx::Buffer, std::string>(const T&, std::size_t)> encode;
    std::function<std::expected<T, std::string>(::cx::Bytes, std::size_t)> decode;
};

struct EventSchema {
    std::uint32_t type;
    std::uint32_t version;
    std::size_t max_payload;
};

template<class T>
struct ReceivedEvent {
    std::uint64_t generation;
    std::uint32_t type;
    std::uint32_t version;
    T value;
};

namespace event_stream_detail {
inline constexpr std::size_t header_size = 20;
bool valid_encoding(EventEncoding) noexcept;
EventResult<::cx::Buffer> pack(EventSchema, EventEncoding, ::cx::Bytes);
EventResult<::cx::Bytes> unpack(EventSchema, EventEncoding, ::cx::Bytes);
inline std::unexpected<EventStreamError> fail(EventStreamFault fault) {
    return std::unexpected(EventStreamError{fault});
}
} // namespace event_stream_detail

// Owns one mailbox endpoint. One producer and one consumer share a logical
// mailbox name and capacity. Intermediate publishes may coalesce. There is
// no durable queue or acknowledgement. Do not move, close or destroy an
// endpoint while an operation is in progress.
//
// Mailbox capacity must accommodate header_size + max_payload. The wire
// envelope is independent of the codec. A receive returns an owning value;
// its generation is the original mailbox generation.
template<class T>
class SharedEventStream {
    SharedMailbox mailbox_;
    EventSchema schema_;
    EventCodec<T> codec_;

    bool configured() const noexcept {
        return schema_.type != 0 && schema_.version != 0 &&
            event_stream_detail::valid_encoding(codec_.encoding) &&
            static_cast<bool>(codec_.encode) && static_cast<bool>(codec_.decode);
    }
public:
    SharedEventStream(SharedMailbox mailbox, EventSchema schema, EventCodec<T> codec)
        : mailbox_(std::move(mailbox)), schema_(schema), codec_(std::move(codec)) {}
    SharedEventStream(SharedEventStream&&) = default;
    SharedEventStream& operator=(SharedEventStream&&) = default;
    SharedEventStream(const SharedEventStream&) = delete;
    SharedEventStream& operator=(const SharedEventStream&) = delete;

    EventResult<void> publish(const T& value, std::chrono::milliseconds timeout,
                              std::stop_token stop = {}) {
        using namespace event_stream_detail;
        if (stop.stop_requested()) return fail(EventStreamFault::cancelled);
        if (!configured()) return fail(EventStreamFault::invalid_configuration);
        auto payload = codec_.encode(value, schema_.max_payload);
        if (stop.stop_requested()) return fail(EventStreamFault::cancelled);
        if (!payload) return std::unexpected(EventStreamError{EventCodecError{std::move(payload.error())}});
        auto envelope = pack(schema_, codec_.encoding, payload->bytes());
        if (!envelope) return std::unexpected(std::move(envelope.error()));
        auto result = mailbox_.publish(envelope->bytes(), timeout, stop);
        if (!result) return std::unexpected(EventStreamError{EventMailboxError{std::move(result.error())}});
        return {};
    }

    // Empty optional means the mailbox timed out. A malformed or incompatible
    // snapshot is consumed by the mailbox even if decoding fails.
    EventResult<std::optional<ReceivedEvent<T>>> receive(
        std::chrono::milliseconds timeout, std::stop_token stop = {}) {
        using namespace event_stream_detail;
        if (stop.stop_requested()) return fail(EventStreamFault::cancelled);
        if (!configured()) return fail(EventStreamFault::invalid_configuration);
        auto snapshot = mailbox_.receive(timeout, stop);
        if (!snapshot) return std::unexpected(EventStreamError{EventMailboxError{std::move(snapshot.error())}});
        if (!*snapshot) return std::optional<ReceivedEvent<T>>{};
        if (stop.stop_requested()) return fail(EventStreamFault::cancelled);
        auto& record = **snapshot;
        auto payload = unpack(schema_, codec_.encoding, record.payload.bytes());
        if (!payload) return std::unexpected(std::move(payload.error()));
        auto value = codec_.decode(*payload, schema_.max_payload);
        if (stop.stop_requested()) return fail(EventStreamFault::cancelled);
        if (!value) return std::unexpected(EventStreamError{EventCodecError{std::move(value.error())}});
        return std::optional<ReceivedEvent<T>>{ReceivedEvent<T>{
            record.generation, schema_.type, schema_.version, std::move(*value)}};
    }

    bool valid() const noexcept { return mailbox_.valid() && configured(); }
    void close() noexcept { mailbox_.close(); }
};

} // namespace cx::ipc
