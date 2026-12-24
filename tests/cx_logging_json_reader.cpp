// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/format.hpp>
#include <cx/logging/json_reader.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>
#include <variant>

namespace {
using namespace cx::logging;
void check(bool condition) {
    if (!condition) std::abort();
}
void round_trip() {
    Event original{};
    original.time = std::chrono::system_clock::time_point{std::chrono::milliseconds{-1234567}};
    original.sequence = (std::numeric_limits<std::uint64_t>::max)();
    original.level = Level::warn;
    original.category = "network";
    original.message = "quote \" slash \\ newline\n";
    original.source = {"file.cpp", "function", 42, 7};
    original.fields = {
        {"same", std::monostate{}}, {"same", true},
        {"signed", (std::numeric_limits<std::int64_t>::min)()},
        {"unsigned", (std::numeric_limits<std::uint64_t>::max)()},
        {"double", 1.25}, {"text", std::string("hello\0world", 11)},
        {"nan", std::numeric_limits<double>::quiet_NaN()},
        {"inf", std::numeric_limits<double>::infinity()},
        {"negative inf", -std::numeric_limits<double>::infinity()}
    };
    auto encoded = format_event(original, Format::json_lines);
    check(encoded.has_value());
    auto decoded = read_json_event(*encoded);
    check(decoded.has_value());
    const auto& event = *decoded;
    check(event.time == original.time && event.sequence == original.sequence);
    check(event.level == original.level && event.category == original.category && event.message == original.message);
    check(event.source.file == original.source.file && event.source.function == original.source.function);
    check(event.source.line == 42 && event.source.column == 7);
    check(event.fields.size() == original.fields.size());
    for (std::size_t i = 0; i < event.fields.size(); ++i) {
        check(event.fields[i].name == original.fields[i].name);
        check(event.fields[i].value.index() == original.fields[i].value.index());
        if (i < 6) check(event.fields[i].value == original.fields[i].value);
    }
    check(std::isnan(std::get<double>(event.fields[6].value)));
    check(std::get<double>(event.fields[7].value) == std::numeric_limits<double>::infinity());
    check(std::get<double>(event.fields[8].value) == -std::numeric_limits<double>::infinity());
    auto lines = read_json_events(*encoded + *encoded);
    check(lines.has_value() && lines->size() == 2);
}

void malformed_and_limits() {
    const std::string record = R"({"timestamp_ms":0,"sequence":1,"level":"info","category":"c","message":"m","source":{"file":"f","function":"g","line":1,"column":2},"fields":[{"name":"x","type":"uint64","value":42}]})";
    check(read_json_event(record).has_value());
    auto empty = read_json_event("  ");
    check(!empty && empty.error().code == JsonReaderErrorCode::empty);
    auto truncated = read_json_event("{\"timestamp_ms\":");
    check(!truncated && truncated.error().code == JsonReaderErrorCode::truncated);
    check(!read_json_event("{bad}"));
    check(!read_json_event(record + "x"));
    check(!read_json_event(R"({"sequence":1,"sequence":2})"));
    auto duplicate = read_json_event(R"({"sequence":1,"sequence":2})");
    check(!duplicate && duplicate.error().code == JsonReaderErrorCode::duplicate_field);
    auto unknown = record;
    unknown.insert(1, "\"extra\":true,");
    auto rejected = read_json_event(unknown);
    check(!rejected && rejected.error().code == JsonReaderErrorCode::unknown_field);
    JsonReaderOptions options;
    options.ignore_unknown_fields = true;
    check(read_json_event(unknown, options).has_value());
    options.max_line_bytes = record.size() - 1;
    auto large = read_json_event(record, options);
    check(!large && large.error().code == JsonReaderErrorCode::limit);
    options = {};
    options.max_events = 1;
    auto count = read_json_events(record + "\n" + record, options);
    check(!count && count.error().code == JsonReaderErrorCode::limit && count.error().line == 2);
    options = {};
    options.event_limits.max_fields = 0;
    check(!read_json_event(record, options));
    options = {};
    auto blank = read_json_events(record + "\n\n");
    check(!blank && blank.error().line == 2 && blank.error().code == JsonReaderErrorCode::empty);
    options.skip_blank_lines = true;
    auto skipped = read_json_events("\r\n" + record + "\r\n", options);
    check(skipped && skipped->size() == 1);
    auto broken = read_json_events(record + "\n{\"x\":");
    check(!broken && broken.error().line == 2 && broken.error().code == JsonReaderErrorCode::truncated);
    auto wrong_type = record;
    auto at = wrong_type.find("uint64");
    wrong_type.replace(at, 6, "bool");
    check(!read_json_event(wrong_type));
}
} // namespace

int main() {
    round_trip();
    malformed_and_limits();
}
