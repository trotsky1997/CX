// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#define CX_HTTP_BUILDING_MODULE
#endif

#include "events.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::http {

namespace {

constexpr std::string_view kDefaultEventType = "message";

[[nodiscard]] constexpr bool is_utf8_cont(unsigned char b) noexcept {
    return (b & 0xC0u) == 0x80u;
}

[[nodiscard]] constexpr bool valid_utf8_next_byte(unsigned char b0, std::uint8_t pos,
                                                  unsigned char b) noexcept {
    if (pos == 1) {
        if (b0 == 0xE0u)
            return b >= 0xA0u && b <= 0xBFu;
        if (b0 == 0xEDu)
            return b >= 0x80u && b <= 0x9Fu;
        if (b0 == 0xF0u)
            return b >= 0x90u && b <= 0xBFu;
        if (b0 == 0xF4u)
            return b >= 0x80u && b <= 0x8Fu;
        return is_utf8_cont(b);
    }
    return is_utf8_cont(b);
}

[[nodiscard]] constexpr std::optional<std::size_t> checked_add(std::size_t a,
                                                               std::size_t b) noexcept {
    if (a > std::numeric_limits<std::size_t>::max() - b)
        return std::nullopt;
    return a + b;
}

[[nodiscard]] constexpr std::optional<std::size_t>
checked_add3(std::size_t a, std::size_t b, std::size_t c) noexcept {
    const auto ab = checked_add(a, b);
    if (!ab.has_value())
        return std::nullopt;
    return checked_add(*ab, c);
}

[[nodiscard]] std::optional<std::uint64_t> parse_retry_decimal(std::string_view value) noexcept {
    if (value.empty())
        return std::nullopt;
    std::uint64_t parsed = 0;
    for (const char ch : value) {
        if (ch < '0' || ch > '9')
            return std::nullopt;
        const auto digit = static_cast<std::uint64_t>(ch - '0');
        if (parsed > (std::numeric_limits<std::uint64_t>::max() - digit) / std::uint64_t{10})
            return std::nullopt;
        parsed = parsed * std::uint64_t{10} + digit;
    }
    return parsed;
}

// Assumes `text` is already validated UTF-8. Rejects C0 (0x00..0x1F), DEL (0x7F),
// C1 controls (U+0080..U+009F), and Unicode line/paragraph separators (U+2028/U+2029).
[[nodiscard]] std::optional<std::size_t>
find_disallowed_header_char(std::string_view text) noexcept {
    const std::size_t n = text.size();
    for (std::size_t i = 0; i < n; ++i) {
        const auto b0 = static_cast<unsigned char>(text[i]);
        if (b0 <= 0x1Fu || b0 == 0x7Fu)
            return i;
        if (b0 == 0xC2u && i + 1 < n) {
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            if (b1 >= 0x80u && b1 <= 0x9Fu)
                return i;
        }
        if (b0 == 0xE2u && i + 2 < n) {
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            if (b1 == 0x80u && (b2 == 0xA8u || b2 == 0xA9u))
                return i;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::size_t u64_decimal_len(std::uint64_t value) noexcept {
    std::size_t digits = 1;
    while (value >= 10u) {
        value /= 10u;
        ++digits;
    }
    return digits;
}

[[nodiscard]] std::optional<std::size_t> compute_serialized_size(
    std::string_view event_to_emit, bool emit_id, std::string_view id,
    std::optional<std::uint64_t> retry, std::string_view data) noexcept {
    std::size_t total = 0;
    if (!event_to_emit.empty()) {
        const auto next = checked_add3(total, std::size_t{8}, event_to_emit.size());
        if (!next.has_value())
            return std::nullopt;
        total = *next;
    }
    if (emit_id) {
        const auto next = checked_add3(total, std::size_t{5}, id.size());
        if (!next.has_value())
            return std::nullopt;
        total = *next;
    }
    if (retry.has_value()) {
        const auto next = checked_add3(total, std::size_t{8}, u64_decimal_len(*retry));
        if (!next.has_value())
            return std::nullopt;
        total = *next;
    }
    if (data.empty()) {
        const auto next = checked_add(total, std::size_t{7});
        if (!next.has_value())
            return std::nullopt;
        total = *next;
    } else {
        std::size_t pos = 0;
        while (true) {
            const std::size_t nl = data.find('\n', pos);
            const std::size_t seg_len =
                (nl == std::string_view::npos) ? (data.size() - pos) : (nl - pos);
            const auto next = checked_add3(total, std::size_t{7}, seg_len);
            if (!next.has_value())
                return std::nullopt;
            total = *next;
            if (nl == std::string_view::npos)
                break;
            pos = nl + 1;
        }
    }
    return checked_add(total, std::size_t{1});
}

} // namespace

EventParser::EventParser(ParserConfig limits) : limits_(limits) {}

cx::Result<std::size_t, EventError>
EventParser::process_line(std::size_t line_end_stream_offset, std::size_t chunk_offset) {
    if (line_buf_.empty()) {
        if (data_buf_.empty()) {
            event_buf_.clear();
            pending_retry_.reset();
            current_event_fields_ = 0;
            return std::size_t{0};
        }

        const std::size_t data_size =
            data_buf_.back() == '\n' ? data_buf_.size() - 1 : data_buf_.size();
        const std::string_view ev_type =
            event_buf_.empty() ? kDefaultEventType : std::string_view(event_buf_);
        const auto entry_bytes =
            checked_add3(ev_type.size(), last_event_id_.size(), data_size);
        if (!entry_bytes.has_value() || queue_.size() >= limits_.max_queue_events) {
            return std::unexpected(EventError::make(EventErrorCode::queue_events_exceeded,
                                                    line_end_stream_offset, chunk_offset,
                                                    EventOperation::parser_feed));
        }
        if (queued_bytes_ > limits_.max_queue_bytes ||
            *entry_bytes > limits_.max_queue_bytes - queued_bytes_) {
            return std::unexpected(EventError::make(EventErrorCode::queue_bytes_exceeded,
                                                    line_end_stream_offset, chunk_offset,
                                                    EventOperation::parser_feed));
        }

        Event ev;
        ev.event.assign(ev_type);
        ev.id = last_event_id_;
        ev.data = std::move(data_buf_);
        if (!ev.data.empty() && ev.data.back() == '\n')
            ev.data.pop_back();
        ev.retry = pending_retry_;

        data_buf_.clear();
        event_buf_.clear();
        pending_retry_.reset();
        current_event_fields_ = 0;
        queued_bytes_ += *entry_bytes;
        queue_.push_back(std::move(ev));
        return std::size_t{1};
    }

    if (line_buf_[0] == ':')
        return std::size_t{0};

    if (current_event_fields_ >= limits_.max_event_fields) {
        faulted_ = true;
        return std::unexpected(EventError::make(EventErrorCode::event_fields_exceeded,
                                                line_end_stream_offset, chunk_offset,
                                                EventOperation::parser_feed));
    }

    const std::string_view line_sv(line_buf_);
    const std::size_t colon = line_sv.find(':');
    std::string_view field;
    std::string_view value;
    if (colon == std::string_view::npos) {
        field = line_sv;
    } else {
        field = line_sv.substr(0, colon);
        value = line_sv.substr(colon + 1);
        if (!value.empty() && value.front() == ' ')
            value.remove_prefix(1);
    }

    const std::size_t logical_data_bytes =
        data_buf_.empty() ? std::size_t{0} : data_buf_.size() - std::size_t{1};

    if (field == "event") {
        const auto next_bytes = checked_add3(value.size(), logical_data_bytes, last_event_id_.size());
        if (!next_bytes.has_value() || *next_bytes > limits_.max_event_bytes) {
            faulted_ = true;
            return std::unexpected(EventError::make(EventErrorCode::event_too_large,
                                                    line_end_stream_offset, chunk_offset,
                                                    EventOperation::parser_feed));
        }
        event_buf_.assign(value);
    } else if (field == "data") {
        const auto next_data = checked_add(data_buf_.size(), value.size());
        const auto next_bytes =
            next_data.has_value()
                ? checked_add3(event_buf_.size(), *next_data, last_event_id_.size())
                : std::nullopt;
        if (!next_bytes.has_value() || *next_bytes > limits_.max_event_bytes) {
            faulted_ = true;
            return std::unexpected(EventError::make(EventErrorCode::event_too_large,
                                                    line_end_stream_offset, chunk_offset,
                                                    EventOperation::parser_feed));
        }
        data_buf_.append(value);
        data_buf_.push_back('\n');
    } else if (field == "id") {
        if (value.find('\0') == std::string_view::npos) {
            const auto next_bytes =
                checked_add3(event_buf_.size(), logical_data_bytes, value.size());
            if (!next_bytes.has_value() || *next_bytes > limits_.max_event_bytes) {
                faulted_ = true;
                return std::unexpected(EventError::make(EventErrorCode::event_too_large,
                                                        line_end_stream_offset, chunk_offset,
                                                        EventOperation::parser_feed));
            }
            last_event_id_.assign(value);
        }
    } else if (field == "retry") {
        if (const auto parsed = parse_retry_decimal(value); parsed.has_value()) {
            retry_ms_ = *parsed;
            pending_retry_ = *parsed;
        }
    }

    ++current_event_fields_;
    return std::size_t{0};
}

cx::Result<FeedSummary, EventError> EventParser::feed(cx::Bytes chunk) {
    if (finished_) {
        return std::unexpected(EventError::make(EventErrorCode::already_finished, stream_offset_,
                                                0, EventOperation::parser_feed));
    }
    if (faulted_) {
        return std::unexpected(EventError::make(EventErrorCode::parser_faulted, stream_offset_, 0,
                                                EventOperation::parser_feed));
    }

    std::size_t dispatched = 0;
    const std::size_t n = chunk.size();
    for (std::size_t i = 0; i < n; ++i) {
        const auto b = static_cast<unsigned char>(chunk[i]);

        if (utf8_pending_len_ > 0) {
            if (!valid_utf8_next_byte(utf8_pending_[0], utf8_pending_len_, b)) {
                faulted_ = true;
                stream_offset_ += i;
                return std::unexpected(EventError::make(EventErrorCode::invalid_utf8,
                                                        utf8_start_offset_, i,
                                                        EventOperation::parser_feed));
            }

            const bool is_bom_prefix =
                at_stream_start_ && utf8_expected_ == 3 && utf8_pending_[0] == 0xEFu &&
                ((utf8_pending_len_ == 1 && b == 0xBBu) ||
                 (utf8_pending_len_ == 2 && utf8_pending_[1] == 0xBBu && b == 0xBFu));

            if (!is_bom_prefix) {
                const std::size_t needed = line_buf_.size() + utf8_pending_len_ + std::size_t{1};
                if (needed > limits_.max_line_bytes) {
                    faulted_ = true;
                    stream_offset_ += i;
                    return std::unexpected(EventError::make(EventErrorCode::line_too_long,
                                                            stream_offset_, i,
                                                            EventOperation::parser_feed));
                }
            }

            utf8_pending_[utf8_pending_len_++] = b;
            if (utf8_pending_len_ == utf8_expected_) {
                const std::uint8_t cp_len = utf8_expected_;
                utf8_pending_len_ = 0;
                utf8_expected_ = 0;
                pending_cr_ = false;

                if (at_stream_start_) {
                    at_stream_start_ = false;
                    if (cp_len == 3 && utf8_pending_[0] == 0xEFu && utf8_pending_[1] == 0xBBu &&
                        utf8_pending_[2] == 0xBFu) {
                        continue;
                    }
                }

                for (std::uint8_t k = 0; k < cp_len; ++k)
                    line_buf_.push_back(static_cast<char>(utf8_pending_[k]));
            }
            continue;
        }

        if (b <= 0x7Fu) {
            at_stream_start_ = false;
            if (b == 0x0Du) {
                pending_cr_ = false;
                auto res = process_line(stream_offset_ + i, i);
                if (!res.has_value()) {
                    stream_offset_ += i;
                    return std::unexpected(res.error());
                }
                dispatched += *res;
                line_buf_.clear();
                pending_cr_ = true;
                continue;
            }
            if (b == 0x0Au) {
                if (pending_cr_) {
                    pending_cr_ = false;
                    continue;
                }
                auto res = process_line(stream_offset_ + i, i);
                if (!res.has_value()) {
                    stream_offset_ += i;
                    return std::unexpected(res.error());
                }
                dispatched += *res;
                line_buf_.clear();
                continue;
            }

            pending_cr_ = false;
            if (line_buf_.size() + std::size_t{1} > limits_.max_line_bytes) {
                faulted_ = true;
                stream_offset_ += i;
                return std::unexpected(EventError::make(EventErrorCode::line_too_long,
                                                        stream_offset_, i,
                                                        EventOperation::parser_feed));
            }
            line_buf_.push_back(static_cast<char>(b));
            continue;
        }

        if (b >= 0xC2u && b <= 0xF4u) {
            pending_cr_ = false;
            std::uint8_t expected = 2;
            if (b >= 0xE0u && b <= 0xEFu)
                expected = 3;
            else if (b >= 0xF0u)
                expected = 4;

            const bool could_be_bom = at_stream_start_ && b == 0xEFu;
            if (!could_be_bom && line_buf_.size() + std::size_t{1} > limits_.max_line_bytes) {
                faulted_ = true;
                stream_offset_ += i;
                return std::unexpected(EventError::make(EventErrorCode::line_too_long,
                                                        stream_offset_, i,
                                                        EventOperation::parser_feed));
            }

            utf8_pending_[0] = b;
            utf8_pending_len_ = 1;
            utf8_expected_ = expected;
            utf8_start_offset_ = stream_offset_ + i;
            continue;
        }

        faulted_ = true;
        stream_offset_ += i;
        return std::unexpected(EventError::make(EventErrorCode::invalid_utf8, stream_offset_, i,
                                                EventOperation::parser_feed));
    }

    stream_offset_ += n;
    return FeedSummary{n, dispatched};
}

cx::Result<FinishSummary, EventError> EventParser::finish() {
    if (finished_) {
        return std::unexpected(EventError::make(EventErrorCode::already_finished, stream_offset_,
                                                0, EventOperation::parser_finish));
    }
    if (faulted_) {
        return std::unexpected(EventError::make(EventErrorCode::parser_faulted, stream_offset_, 0,
                                                EventOperation::parser_finish));
    }
    if (utf8_pending_len_ > 0) {
        faulted_ = true;
        return std::unexpected(EventError::make(EventErrorCode::invalid_utf8, utf8_start_offset_,
                                                0, EventOperation::parser_finish));
    }

    const std::size_t discarded_line_bytes = line_buf_.size();
    const bool discarded_partial_event = (discarded_line_bytes > 0) || !data_buf_.empty() ||
                                         !event_buf_.empty() || pending_retry_.has_value() ||
                                         (current_event_fields_ > 0);

    line_buf_.clear();
    data_buf_.clear();
    event_buf_.clear();
    pending_retry_.reset();
    current_event_fields_ = 0;
    pending_cr_ = false;
    finished_ = true;

    return FinishSummary{discarded_partial_event, discarded_line_bytes, queue_.size()};
}

void EventParser::reset() noexcept {
    queue_.clear();
    line_buf_.clear();
    event_buf_.clear();
    data_buf_.clear();
    last_event_id_.clear();
    retry_ms_.reset();
    pending_retry_.reset();
    queued_bytes_ = 0;
    current_event_fields_ = 0;
    stream_offset_ = 0;
    utf8_start_offset_ = 0;
    utf8_pending_len_ = 0;
    utf8_expected_ = 0;
    at_stream_start_ = true;
    pending_cr_ = false;
    finished_ = false;
    faulted_ = false;
}

std::optional<Event> EventParser::pop_event() {
    if (queue_.empty())
        return std::nullopt;
    Event ev = std::move(queue_.front());
    queue_.pop_front();
    const std::size_t entry_bytes = ev.event.size() + ev.id.size() + ev.data.size();
    queued_bytes_ = queued_bytes_ >= entry_bytes ? queued_bytes_ - entry_bytes : 0;
    return ev;
}

std::vector<Event> EventParser::take_events() {
    std::vector<Event> out;
    out.reserve(queue_.size());
    while (!queue_.empty()) {
        out.push_back(std::move(queue_.front()));
        queue_.pop_front();
    }
    queued_bytes_ = 0;
    return out;
}

cx::Result<std::size_t, EventError> serialize_event_into(const Event &event, std::string &out,
                                                        const SerializerConfig &config) {
    if (const std::size_t bad = cx::detail::find_first_invalid_utf8(event.event);
        bad != event.event.size()) {
        return std::unexpected(EventError::make(EventErrorCode::invalid_utf8, bad, 0,
                                                EventOperation::serialize_event));
    }
    if (const auto bad = find_disallowed_header_char(event.event); bad.has_value()) {
        return std::unexpected(EventError::make(EventErrorCode::invalid_event_name, *bad, 0,
                                                EventOperation::serialize_event));
    }

    if (const std::size_t bad = cx::detail::find_first_invalid_utf8(event.id);
        bad != event.id.size()) {
        return std::unexpected(EventError::make(EventErrorCode::invalid_utf8, bad, 0,
                                                EventOperation::serialize_event));
    }
    if (const auto bad = find_disallowed_header_char(event.id); bad.has_value()) {
        return std::unexpected(EventError::make(EventErrorCode::invalid_event_id, *bad, 0,
                                                EventOperation::serialize_event));
    }

    if (const std::size_t bad = cx::detail::find_first_invalid_utf8(event.data);
        bad != event.data.size()) {
        return std::unexpected(EventError::make(EventErrorCode::invalid_utf8, bad, 0,
                                                EventOperation::serialize_event));
    }
    if (const std::size_t cr = event.data.find('\r'); cr != std::string::npos) {
        return std::unexpected(EventError::make(EventErrorCode::invalid_event_data, cr, 0,
                                                EventOperation::serialize_event));
    }

    std::string_view event_to_emit;
    if (!event.event.empty() && event.event != kDefaultEventType) {
        event_to_emit = event.event;
    } else if (config.emit_default_event_type) {
        event_to_emit = kDefaultEventType;
    }

    const bool emit_id = !event.id.empty() || config.emit_empty_id;
    const auto required =
        compute_serialized_size(event_to_emit, emit_id, event.id, event.retry, event.data);
    if (!required.has_value() || *required > config.max_output_bytes) {
        return std::unexpected(EventError::make(EventErrorCode::output_too_large,
                                                required.value_or(config.max_output_bytes), 0,
                                                EventOperation::serialize_event));
    }

    const auto target_capacity = checked_add(out.size(), *required);
    if (!target_capacity.has_value()) {
        return std::unexpected(EventError::make(EventErrorCode::output_too_large, *required, 0,
                                                EventOperation::serialize_event));
    }
    out.reserve(*target_capacity);

    if (!event_to_emit.empty()) {
        out.append("event: ");
        out.append(event_to_emit);
        out.push_back('\n');
    }
    if (emit_id) {
        out.append("id: ");
        out.append(event.id);
        out.push_back('\n');
    }
    if (event.retry.has_value()) {
        out.append("retry: ");
        std::array<char, 24> buf{};
        const auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), *event.retry);
        (void)ec;
        out.append(buf.data(), static_cast<std::size_t>(ptr - buf.data()));
        out.push_back('\n');
    }
    if (event.data.empty()) {
        out.append("data: \n");
    } else {
        std::size_t pos = 0;
        while (true) {
            const std::size_t nl = event.data.find('\n', pos);
            const std::string_view seg =
                (nl == std::string_view::npos)
                    ? std::string_view(event.data).substr(pos)
                    : std::string_view(event.data).substr(pos, nl - pos);
            out.append("data: ");
            out.append(seg);
            out.push_back('\n');
            if (nl == std::string_view::npos)
                break;
            pos = nl + 1;
        }
    }
    out.push_back('\n');
    return *required;
}

cx::Result<std::string, EventError> serialize_event(const Event &event,
                                                    const SerializerConfig &config) {
    std::string out;
    const auto res = serialize_event_into(event, out, config);
    if (!res.has_value())
        return std::unexpected(res.error());
    return out;
}

} // namespace cx::http
