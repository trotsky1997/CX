#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/result.hpp>
#include <chrono>
#include <cstdint>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::logging {

enum class Level : std::uint8_t { trace, debug, info, warn, error, fatal, off };
constexpr std::string_view level_name(Level level) noexcept {
    switch (level) {
    case Level::trace: return "trace";
    case Level::debug: return "debug";
    case Level::info: return "info";
    case Level::warn: return "warn";
    case Level::error: return "error";
    case Level::fatal: return "fatal";
    case Level::off: return "off";
    }
    return "unknown";
}
constexpr bool enabled(Level level, Level minimum) noexcept {
    return level < Level::off && minimum < Level::off && level >= minimum;
}
using FieldValue = std::variant<std::monostate, bool, std::int64_t, std::uint64_t, double, std::string>;
struct Field {
    std::string name;
    FieldValue value;
};
struct Source {
    std::string file, function;
    std::uint_least32_t line = 0, column = 0;
};
struct Event {
    std::chrono::system_clock::time_point time;
    std::uint64_t sequence = 0;
    Level level = Level::info;
    std::string category, message;
    std::vector<Field> fields;
    Source source;
};
enum class ErrorCode { invalid_event, limit, io, closed, full, cancelled, allocation };
struct Error {
    ErrorCode code;
    std::string message;
};
template<class T> using Result = ::cx::Result<T,Error>;

struct Limits {
    std::size_t max_message_bytes = 1024u * 1024u;
    std::size_t max_category_bytes = 4096;
    std::size_t max_fields = 128;
    std::size_t max_field_bytes = 64u * 1024u;
    std::size_t max_source_bytes = 64u * 1024u;
};

Result<void> event_limits(const Event&, const Limits&);
Result<Event> make_event(Level, std::string_view category, std::string_view message,
                         std::span<const Field> fields = {}, const Limits& = {},
                         std::source_location source = std::source_location::current());
} // namespace cx::logging
