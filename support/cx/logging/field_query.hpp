#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "event.hpp"

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace cx::logging {

struct FieldQuery {
    // An engaged category matches the complete category, including empty strings.
    std::optional<std::string> category;
    std::optional<Level> minimum_level;
    // Both time bounds are inclusive.
    std::optional<std::chrono::system_clock::time_point> from;
    std::optional<std::chrono::system_clock::time_point> through;
    // Every requested field must match at least one field in the event.
    // Values are compared using FieldValue equality, including the variant type.
    std::vector<Field> fields;
    std::size_t limit = 256;
    // Inclusive input index to resume from; size or larger yields no results.
    // This is an input position, not a count of matching events.
    std::size_t start_index = 0;
};

// Returns matching indices in input order. The caller owns the events and must
// keep their positions stable while using the indices. A zero limit returns no
// indices. A monostate value matches an explicitly present monostate field.
[[nodiscard]] std::vector<std::size_t> select_event_fields(
    std::span<const Event> events, const FieldQuery& query);

} // namespace cx::logging
