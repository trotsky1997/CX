// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api/app.hpp>
#include <cx/http/events.hpp>
#include <cx/http/exchange.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <exception>
#include <expected>
#include <functional>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {
using SseEventResult = std::expected<std::optional<cx::http::Event>, cx::http::ProducerError>;
using SseProducer = std::function<SseEventResult()>;
template<class Producer>
concept SseProducerLike = requires(Producer& producer) {
    { producer() } -> std::same_as<SseEventResult>;
};

enum class SseErrorCode {
    invalid_producer = 1,
    invalid_options = 2,
    header = 3,
    // Runtime failures travel in the existing HTTP ProducerError::code.
    serialization = 1001,
    byte_limit = 1002,
    producer_exception = 1003
};
struct SseError {
    SseErrorCode code;
    std::string detail;
    std::optional<cx::http::HeaderError> header_error;
};
struct SseOptions {
    cx::http::SerializerConfig serializer{};
    cx::http::HeaderOptions headers{};
    std::size_t max_events = 1024;
    // Serialized SSE text, including field prefixes and event terminators.
    // The HTTP server retains its separate total wire/timeout limits.
    std::size_t max_bytes = 16u * 1024u * 1024u;
};

// The callable and its state are moved into the returned Response. Each event
// becomes one complete HTTP chunk. At max_events the adapter ends normally
// without calling the source again; byte/serialization failures stay failures.
template<SseProducerLike Producer>
[[nodiscard]] std::expected<cx::http::Response, SseError> sse_response(
    Producer producer, SseOptions options = {}) {
    if constexpr (std::same_as<Producer, SseProducer> || std::is_pointer_v<Producer>) {
        if (!producer) return std::unexpected(SseError{
            SseErrorCode::invalid_producer, "SSE requires an event producer", {}});
    }
    if (options.max_events == 0 || options.max_events == std::numeric_limits<std::size_t>::max() ||
        options.max_bytes == 0 || options.serializer.max_output_bytes == 0) {
        return std::unexpected(SseError{SseErrorCode::invalid_options,
            "SSE requires positive event/byte limits and a representable EOF call", {}});
    }

    cx::http::Response response;
    response.headers = cx::http::Headers(options.headers);
    if (auto set = response.headers.set("Content-Type", "text/event-stream"); !set)
        return std::unexpected(SseError{SseErrorCode::header, "Could not set SSE Content-Type", set.error()});
    if (auto set = response.headers.set("Cache-Control", "no-cache, no-transform"); !set)
        return std::unexpected(SseError{SseErrorCode::header, "Could not set SSE Cache-Control", set.error()});

    auto chunks = [producer = std::move(producer), options, emitted = std::size_t{0},
        bytes = std::size_t{0}, finished = false,
        failure = std::optional<cx::http::ProducerError>{}]() mutable -> cx::http::ChunkResult {
        const auto fail = [&](cx::http::ProducerError error) -> cx::http::ChunkResult {
            failure = std::move(error);
            return std::unexpected(*failure);
        };
        if (failure) return std::unexpected(*failure);
        if (finished || emitted == options.max_events) {
            finished = true;
            return std::optional<std::vector<std::byte>>{};
        }
        SseEventResult next;
        try {
            next = producer();
        } catch (const std::bad_alloc&) {
            throw;
        } catch (...) {
            return fail({"SSE event producer threw an exception",
                static_cast<int>(SseErrorCode::producer_exception)});
        }
        if (!next) return fail(std::move(next.error()));
        if (!next->has_value()) {
            finished = true;
            return std::optional<std::vector<std::byte>>{};
        }
        auto serialized = cx::http::serialize_event(**next, options.serializer);
        if (!serialized) {
            const auto& error = serialized.error();
            return fail({std::string(error.code()) + " at byte " + std::to_string(error.byte_offset()),
                static_cast<int>(SseErrorCode::serialization)});
        }
        if (serialized->size() > options.max_bytes - bytes) {
            return fail({"SSE serialized events exceed max_bytes",
                static_cast<int>(SseErrorCode::byte_limit)});
        }
        bytes += serialized->size();
        ++emitted;
        std::vector<std::byte> payload;
        payload.reserve(serialized->size());
        for (const unsigned char ch : *serialized) payload.push_back(static_cast<std::byte>(ch));
        return std::optional<std::vector<std::byte>>(std::move(payload));
    };
    response.stream = cx::http::ResponseStream::own(std::move(chunks));
    response.stream->max_producer_calls = options.max_events + 1;
    response.stream->chunk.max_chunks = options.max_events;
    response.stream->chunk.max_chunk_bytes = std::min(options.serializer.max_output_bytes, options.max_bytes);
    response.stream->chunk.max_payload_bytes = options.max_bytes;
    return response;
}

// SSE's successful EventSource response is 200 text/event-stream. The body
// schema describes its serialized text rather than a buffered JSON array.
[[nodiscard]] inline ResponseSpec sse_response_spec(std::string description = "Server-sent events") {
    return {200, std::move(description),
        BodySpec{"text/event-stream", cx::json::object{{"type", "string"}}, true}};
}
} // namespace cx::api
