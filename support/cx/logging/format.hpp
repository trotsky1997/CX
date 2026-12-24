#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/event.hpp>
#include <string>

namespace cx::logging {

enum class Format { text, json_lines };

// Produces one newline-terminated record without modifying the event.
// Invalid UTF-8 bytes are replaced individually with U+FFFD in the output.
// JSON fields retain their type and order, including duplicate names.
// Nonfinite doubles use the strings NaN, Infinity and -Infinity with type "double".
[[nodiscard]] Result<std::string> format_event(const Event&, Format);

} // namespace cx::logging
