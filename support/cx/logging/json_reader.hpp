#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/event.hpp>
#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace cx::logging {

enum class JsonReaderErrorCode {
    empty, syntax, truncated, schema, unknown_field, duplicate_field, limit, allocation
};

struct JsonReaderError {
    JsonReaderErrorCode code;
    std::size_t line = 1;
    std::size_t offset = 0;
    std::string message;
};

struct JsonReaderOptions {
    std::size_t max_line_bytes = 1024u * 1024u;
    std::size_t max_events = 100'000;
    std::size_t max_depth = 32;
    bool ignore_unknown_fields = false;
    bool skip_blank_lines = false;
    Limits event_limits{};
};

template<class T>
using JsonReaderResult = std::expected<T, JsonReaderError>;

// Reads one JSON object. A single trailing LF or CRLF is accepted.
// Offsets are zero-based byte offsets within the input line, and lines are one-based.
[[nodiscard]] JsonReaderResult<Event> read_json_event(
    std::string_view input, const JsonReaderOptions& options = {});

// Reads complete JSON Lines records. The final record need not end in LF.
// Stops at the first error and returns no partial result.
[[nodiscard]] JsonReaderResult<std::vector<Event>> read_json_events(
    std::string_view input, const JsonReaderOptions& options = {});

} // namespace cx::logging
