#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "../core/text.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifndef CX_HTTP_API
#if defined(CX_HTTP_SHARED)
#if defined(_WIN32)
#ifdef CX_HTTP_BUILDING_MODULE
#define CX_HTTP_API __declspec(dllexport)
#else
#define CX_HTTP_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define CX_HTTP_API __attribute__((visibility("default")))
#else
#define CX_HTTP_API
#endif
#else
#define CX_HTTP_API
#endif
#endif

namespace cx::http {

enum class EventErrorCode : std::uint8_t {
    invalid_utf8,
    line_too_long,
    event_too_large,
    event_fields_exceeded,
    queue_events_exceeded,
    queue_bytes_exceeded,
    already_finished,
    parser_faulted,
    invalid_event_name,
    invalid_event_id,
    invalid_event_data,
    output_too_large,
};

enum class EventOperation : std::uint8_t {
    none,
    parser_feed,
    parser_finish,
    serialize_event,
};

// Fixed-size owning error value for SSE parsing and serialization.
// Carries exact byte positions without allocating or echoing payload bytes.
class EventError {
    std::size_t byte_offset_;
    std::size_t chunk_offset_;
    EventErrorCode kind_;
    EventOperation operation_;

  public:
    EventError() = delete;

    constexpr EventError(EventErrorCode kind, std::size_t byte_offset,
                         std::size_t chunk_offset = 0,
                         EventOperation operation = EventOperation::none) noexcept
        : byte_offset_(byte_offset), chunk_offset_(chunk_offset), kind_(kind),
          operation_(operation) {}

    [[nodiscard]] static constexpr EventError
    make(EventErrorCode kind, std::size_t byte_offset, std::size_t chunk_offset = 0,
         EventOperation operation = EventOperation::none) noexcept {
        return EventError(kind, byte_offset, chunk_offset, operation);
    }

    [[nodiscard]] constexpr EventErrorCode kind() const noexcept { return kind_; }

    [[nodiscard]] constexpr EventOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr std::size_t byte_offset() const noexcept { return byte_offset_; }

    [[nodiscard]] constexpr std::size_t chunk_offset() const noexcept { return chunk_offset_; }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.http.events"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case EventErrorCode::invalid_utf8:
            return "cx.http.events.invalid_utf8";
        case EventErrorCode::line_too_long:
            return "cx.http.events.line_too_long";
        case EventErrorCode::event_too_large:
            return "cx.http.events.event_too_large";
        case EventErrorCode::event_fields_exceeded:
            return "cx.http.events.event_fields_exceeded";
        case EventErrorCode::queue_events_exceeded:
            return "cx.http.events.queue_events_exceeded";
        case EventErrorCode::queue_bytes_exceeded:
            return "cx.http.events.queue_bytes_exceeded";
        case EventErrorCode::already_finished:
            return "cx.http.events.already_finished";
        case EventErrorCode::parser_faulted:
            return "cx.http.events.parser_faulted";
        case EventErrorCode::invalid_event_name:
            return "cx.http.events.invalid_event_name";
        case EventErrorCode::invalid_event_id:
            return "cx.http.events.invalid_event_id";
        case EventErrorCode::invalid_event_data:
            return "cx.http.events.invalid_event_data";
        case EventErrorCode::output_too_large:
            return "cx.http.events.output_too_large";
        }
        return "cx.http.events.unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case EventOperation::none:
            return "";
        case EventOperation::parser_feed:
            return "EventParser::feed";
        case EventOperation::parser_finish:
            return "EventParser::finish";
        case EventOperation::serialize_event:
            return "serialize_event";
        }
        return "";
    }

    [[nodiscard]] constexpr bool is_recoverable_backpressure() const noexcept {
        return kind_ == EventErrorCode::queue_events_exceeded ||
               kind_ == EventErrorCode::queue_bytes_exceeded;
    }

    constexpr bool operator==(const EventError &) const noexcept = default;
};

struct Event {
    std::string event;
    std::string id;
    std::string data;
    std::optional<std::uint64_t> retry;

    [[nodiscard]] bool operator==(const Event &) const noexcept = default;
};

struct ParserConfig {
    std::size_t max_line_bytes = std::size_t{64} * std::size_t{1024};
    std::size_t max_event_bytes = std::size_t{1024} * std::size_t{1024};
    std::size_t max_event_fields = std::size_t{65536};
    std::size_t max_queue_events = std::size_t{1024};
    std::size_t max_queue_bytes = std::size_t{4} * std::size_t{1024} * std::size_t{1024};
};

struct FeedSummary {
    std::size_t bytes_consumed = 0;
    std::size_t events_dispatched = 0;

    constexpr bool operator==(const FeedSummary &) const noexcept = default;
};

struct FinishSummary {
    bool discarded_partial_event = false;
    std::size_t discarded_line_bytes = 0;
    std::size_t queued_events = 0;

    constexpr bool operator==(const FinishSummary &) const noexcept = default;
};

struct SerializerConfig {
    std::size_t max_output_bytes = std::size_t{1024} * std::size_t{1024};
    bool emit_default_event_type = false;
    bool emit_empty_id = false;
};

class EventParser {
    ParserConfig limits_{};
    std::deque<Event> queue_{};
    std::string line_buf_{};
    std::string event_buf_{};
    std::string data_buf_{};
    std::string last_event_id_{};
    std::optional<std::uint64_t> retry_ms_{};
    std::optional<std::uint64_t> pending_retry_{};
    std::size_t queued_bytes_ = 0;
    std::size_t current_event_fields_ = 0;
    std::size_t stream_offset_ = 0;
    std::size_t utf8_start_offset_ = 0;
    unsigned char utf8_pending_[4]{};
    std::uint8_t utf8_pending_len_ = 0;
    std::uint8_t utf8_expected_ = 0;
    bool at_stream_start_ = true;
    bool pending_cr_ = false;
    bool finished_ = false;
    bool faulted_ = false;

    [[nodiscard]] cx::Result<std::size_t, EventError>
    process_line(std::size_t line_end_stream_offset, std::size_t chunk_offset);

  public:
    EventParser() = default;
    CX_HTTP_API explicit EventParser(ParserConfig limits);

    [[nodiscard]] CX_HTTP_API cx::Result<FeedSummary, EventError> feed(cx::Bytes chunk);
    [[nodiscard]] CX_HTTP_API cx::Result<FinishSummary, EventError> finish();
    CX_HTTP_API void reset() noexcept;

    [[nodiscard]] CX_HTTP_API std::optional<Event> pop_event();
    [[nodiscard]] CX_HTTP_API std::vector<Event> take_events();

    [[nodiscard]] const ParserConfig &limits() const noexcept { return limits_; }
    [[nodiscard]] bool has_events() const noexcept { return !queue_.empty(); }
    [[nodiscard]] std::size_t queued_count() const noexcept { return queue_.size(); }
    [[nodiscard]] std::size_t queued_bytes() const noexcept { return queued_bytes_; }
    [[nodiscard]] std::string_view last_event_id() const noexcept { return last_event_id_; }
    [[nodiscard]] std::optional<std::uint64_t> retry_ms() const noexcept { return retry_ms_; }
    [[nodiscard]] std::size_t bytes_consumed() const noexcept { return stream_offset_; }
    [[nodiscard]] bool is_finished() const noexcept { return finished_; }
    [[nodiscard]] bool is_faulted() const noexcept { return faulted_; }
    [[nodiscard]] std::string_view pending_line() const noexcept { return line_buf_; }
    [[nodiscard]] std::string_view pending_event_type() const noexcept { return event_buf_; }
    [[nodiscard]] std::string_view pending_data() const noexcept { return data_buf_; }
    [[nodiscard]] bool has_pending_partial() const noexcept {
        return !line_buf_.empty() || !event_buf_.empty() || !data_buf_.empty() ||
               pending_retry_.has_value() || utf8_pending_len_ != 0;
    }
};

[[nodiscard]] CX_HTTP_API cx::Result<std::string, EventError>
serialize_event(const Event &event, const SerializerConfig &config = {});

[[nodiscard]] CX_HTTP_API cx::Result<std::size_t, EventError>
serialize_event_into(const Event &event, std::string &out, const SerializerConfig &config = {});

} // namespace cx::http
