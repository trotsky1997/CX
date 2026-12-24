// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/format.hpp>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <limits>
#include <string>

namespace {
using namespace cx::logging;

void require(bool condition) {
    if (!condition) std::abort();
}

std::string record(const Event& event, Format format) {
    auto result = format_event(event, format);
    require(result.has_value());
    const auto& line = *result;
    require(!line.empty() && line.back() == '\n');
    require(std::count(line.begin(), line.end(), '\n') == 1);
    require(line.find('\r') == std::string::npos);
    require(line.find('\0') == std::string::npos);
    return line;
}

void types_and_order() {
    Event e{};
    e.time = std::chrono::system_clock::time_point{} - std::chrono::microseconds(1);
    e.sequence = 42;
    e.level = Level::warn;
    e.category = "worker";
    e.message = "ready";
    e.source = {"unit.cpp", "test", 12, 3};
    e.fields = {{"n", std::monostate{}}, {"b", true}, {"i", std::int64_t{-9}},
                {"u", std::numeric_limits<std::uint64_t>::max()}, {"d", 1.5},
                {"n", std::string("hello")}};
    const auto json = record(e, Format::json_lines);
    require(json == "{\"timestamp_ms\":-1,\"sequence\":42,\"level\":\"warn\","
                    "\"category\":\"worker\",\"message\":\"ready\","
                    "\"source\":{\"file\":\"unit.cpp\",\"function\":\"test\",\"line\":12,\"column\":3},"
                    "\"fields\":[{\"name\":\"n\",\"type\":\"null\",\"value\":null},"
                    "{\"name\":\"b\",\"type\":\"bool\",\"value\":true},"
                    "{\"name\":\"i\",\"type\":\"int64\",\"value\":-9},"
                    "{\"name\":\"u\",\"type\":\"uint64\",\"value\":18446744073709551615},"
                    "{\"name\":\"d\",\"type\":\"double\",\"value\":1.5},"
                    "{\"name\":\"n\",\"type\":\"string\",\"value\":\"hello\"}]}\n");
    const auto text = record(e, Format::text);
    require(text.find("timestamp_ms=-1 sequence=42 level=warn") != std::string::npos);
    require(text.find("category=\"worker\" message=\"ready\"") != std::string::npos);
    e.sequence = 43;
    require(record(e, Format::json_lines).find("\"sequence\":43") != std::string::npos);
}

void escaping() {
    Event e{};
    e.message = std::string("a\n\r\t\0\"\\", 7) + "\xc3\xa9\xe2\x80\xa8" + "\xc0\xaf";
    e.category = "cat\n";
    e.source.file = "file\r";
    e.fields = {{"key\n", e.message}};
    const auto original = e.message;
    for (auto format : {Format::text, Format::json_lines}) {
        const auto line = record(e, format);
        require(line.find("a\\u000a\\u000d\\u0009\\u0000\\\"\\\\") != std::string::npos);
        require(line.find("\xc3\xa9\\u2028\\ufffd\\ufffd") != std::string::npos);
        require(line.find("\\u00c0") == std::string::npos);
        require(e.message == original);
        require(std::get<std::string>(e.fields[0].value) == original);
    }
}

void nonfinite_and_empty() {
    Event e{};
    require(record(e, Format::json_lines).find("\"fields\":[]") != std::string::npos);
    const auto inf = std::numeric_limits<double>::infinity();
    e.fields = {{"nan", std::numeric_limits<double>::quiet_NaN()}, {"pos", inf}, {"neg", -inf}};
    for (auto format : {Format::text, Format::json_lines}) {
        const auto line = record(e, format);
        require(line.find("\"NaN\"") != std::string::npos);
        require(line.find("\"Infinity\"") != std::string::npos);
        require(line.find("\"-Infinity\"") != std::string::npos);
    }
    const auto invalid = format_event(e, static_cast<Format>(99));
    require(!invalid && invalid.error().code == ErrorCode::invalid_event);
}
} // namespace

int main() {
    types_and_order();
    escaping();
    nonfinite_and_empty();
}
