// SPDX-License-Identifier: Apache-2.0
#include "field_query.hpp"

#include <algorithm>

namespace cx::logging {
namespace {

bool matches_query(const Event& event, const FieldQuery& query) {
    if (query.category && event.category != *query.category) return false;
    if (query.minimum_level && !enabled(event.level, *query.minimum_level)) return false;
    if (query.from && event.time < *query.from) return false;
    if (query.through && event.time > *query.through) return false;

    return std::all_of(query.fields.begin(), query.fields.end(), [&](const Field& wanted) {
        return std::any_of(event.fields.begin(), event.fields.end(), [&](const Field& field) {
            return field.name == wanted.name && field.value == wanted.value;
        });
    });
}

} // namespace

std::vector<std::size_t> select_event_fields(std::span<const Event> events,
                                              const FieldQuery& query) {
    std::vector<std::size_t> selected;
    if (query.limit == 0) return selected;

    for (std::size_t i = query.start_index; i < events.size(); ++i) {
        if (!matches_query(events[i], query)) continue;
        selected.push_back(i);
        if (selected.size() == query.limit) break;
    }
    return selected;
}

} // namespace cx::logging
