// SPDX-License-Identifier: Apache-2.0

#include "cx/http/events.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

cx::Bytes bytes(std::string_view value) {
    return {reinterpret_cast<const std::byte *>(value.data()), value.size()};
}

void parser_handles_fragmented_lines_and_owned_events() {
    cx::http::EventParser parser;
    {
        const std::string first = ": keepalive\r\nevent: update\r\nid: 42\r\nretry: 1500\r\ndata: first\r\ndata: second\r\n\r";
        for (const char ch : first) {
            const std::string fragment(1, ch);
            const auto fed = parser.feed(bytes(fragment));
            assert(fed.has_value());
            assert(fed->bytes_consumed == 1);
        }
        const std::string second = "\ndata: tail\n\n";
        assert(parser.feed(bytes(second)).has_value());
        // The first event was dispatched at the CRLF blank line. The second
        // is also complete and has no explicit event name or retry field.
    }

    const auto events = parser.take_events();
    assert(events.size() == 2);
    assert(events[0] == (cx::http::Event{"update", "42", "first\nsecond", 1500}));
    assert(events[1] == (cx::http::Event{"message", "42", "tail", std::nullopt}));
    assert(parser.last_event_id() == "42");
    assert(parser.retry_ms() == 1500);

    // Returned Events own their strings after parser queue/source storage is gone.
    parser.reset();
    assert(events[0].event == "update");
    assert(events[0].id == "42");
    assert(events[0].data == "first\nsecond");
}

void parser_finish_discards_unterminated_partial_event() {
    cx::http::EventParser parser;
    const std::string input = "data: unfinished";
    assert(parser.feed(bytes(input)).has_value());
    const auto finished = parser.finish();
    assert(finished.has_value());
    assert(finished->discarded_partial_event);
    assert(finished->discarded_line_bytes == input.size());
    assert(finished->queued_events == 0);
    assert(parser.take_events().empty());
}

void parser_reports_limits_and_invalid_values() {
    cx::http::ParserConfig line_limits;
    line_limits.max_line_bytes = 4;
    cx::http::EventParser long_line(line_limits);
    const auto line_result = long_line.feed(bytes("12345"));
    assert(!line_result.has_value());
    assert(line_result.error().kind() == cx::http::EventErrorCode::line_too_long);
    assert(long_line.is_faulted());

    cx::http::ParserConfig field_limits;
    field_limits.max_event_fields = 1;
    cx::http::EventParser too_many_fields(field_limits);
    assert(too_many_fields.feed(bytes("data: a\nid: 1\n")).has_value());
    const auto field_result = too_many_fields.feed(bytes("\n"));
    assert(!field_result.has_value());
    assert(field_result.error().kind() == cx::http::EventErrorCode::event_fields_exceeded);

    cx::http::EventParser invalid_utf8;
    const std::string bad("data: \xFF\n", 8);
    const auto utf8_result = invalid_utf8.feed(bytes(bad));
    assert(!utf8_result.has_value());
    assert(utf8_result.error().kind() == cx::http::EventErrorCode::invalid_utf8);

    cx::http::EventParser bad_retry;
    assert(bad_retry.feed(bytes("retry: 12x\ndata: ok\n\n")).has_value());
    const auto parsed = bad_retry.pop_event();
    assert(parsed.has_value());
    assert(!parsed->retry.has_value());
    assert(parsed->data == "ok");
}

void parser_enforces_queue_bounds_and_backpressure() {
    cx::http::ParserConfig limits;
    limits.max_queue_events = 1;
    cx::http::EventParser parser(limits);
    assert(parser.feed(bytes("data: one\n\n")).has_value());
    const auto blocked = parser.feed(bytes("data: two\n\n"));
    assert(!blocked.has_value());
    assert(blocked.error().kind() == cx::http::EventErrorCode::queue_events_exceeded);
    assert(blocked.error().is_recoverable_backpressure());

    const auto first = parser.pop_event();
    assert(first.has_value() && first->data == "one");
    parser.reset();
    limits.max_queue_bytes = 3;
    cx::http::EventParser byte_limited(limits);
    const auto byte_result = byte_limited.feed(bytes("data: x\n\n"));
    assert(!byte_result.has_value());
    assert(byte_result.error().kind() == cx::http::EventErrorCode::queue_bytes_exceeded);
}

void serializer_formats_fields_and_checks_output_bounds() {
    const cx::http::Event event{"update", "abc", "one\ntwo", 250};
    const auto serialized = cx::http::serialize_event(event);
    assert(serialized.has_value());
    assert(*serialized == "event: update\nid: abc\nretry: 250\ndata: one\ndata: two\n\n");

    std::string appended = "prefix:";
    const auto appended_count = cx::http::serialize_event_into(event, appended);
    assert(appended_count.has_value());
    assert(*appended_count == serialized->size());
    assert(appended == "prefix:" + *serialized);

    cx::http::SerializerConfig defaults;
    defaults.emit_default_event_type = true;
    defaults.emit_empty_id = true;
    const auto empty = cx::http::serialize_event(cx::http::Event{"message", "", "", std::nullopt}, defaults);
    assert(empty.has_value());
    assert(*empty == "event: message\nid: \ndata: \n\n");

    cx::http::SerializerConfig small;
    small.max_output_bytes = 5;
    const auto too_large = cx::http::serialize_event(event, small);
    assert(!too_large.has_value());
    assert(too_large.error().kind() == cx::http::EventErrorCode::output_too_large);

    const auto bad_name = cx::http::serialize_event(cx::http::Event{"bad\nname", "", "x", std::nullopt});
    assert(!bad_name.has_value());
    assert(bad_name.error().kind() == cx::http::EventErrorCode::invalid_event_name);
    const auto bad_id = cx::http::serialize_event(cx::http::Event{"", "bad\rid", "x", std::nullopt});
    assert(!bad_id.has_value());
    assert(bad_id.error().kind() == cx::http::EventErrorCode::invalid_event_id);
    const auto bad_data = cx::http::serialize_event(cx::http::Event{"", "", "bad\rdata", std::nullopt});
    assert(!bad_data.has_value());
    assert(bad_data.error().kind() == cx::http::EventErrorCode::invalid_event_data);
}

} // namespace

int main() {
    parser_handles_fragmented_lines_and_owned_events();
    parser_finish_discards_unterminated_partial_event();
    parser_reports_limits_and_invalid_values();
    parser_enforces_queue_bounds_and_backpressure();
    serializer_formats_fields_and_checks_output_bounds();
}
