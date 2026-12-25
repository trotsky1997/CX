// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/field_query.hpp>

#include <cassert>
#include <chrono>
#include <cstdint>
#include <string>
#include <limits>
#include <vector>

using namespace cx::logging;

int main() {
    using namespace std::chrono;
    const auto start = system_clock::time_point{};
    std::vector<Event> events(4);
    for (std::size_t i = 0; i < events.size(); ++i) {
        events[i].time = start + seconds(i);
        events[i].category = "worker";
    }
    events[0].level = Level::debug;
    events[0].fields = {{"id", std::int64_t{7}}, {"id", std::int64_t{8}}};
    events[1].level = Level::warn;
    events[1].fields = {{"id", std::int64_t{7}}, {"id", std::int64_t{7}}};
    events[2].level = Level::error;
    events[2].fields = {{"id", std::uint64_t{7}}, {"empty", std::monostate{}}};
    events[3].level = Level::fatal;
    events[3].category = "Worker";

    FieldQuery query;
    query.category = "worker";
    query.fields = {{"id", std::int64_t{7}}};
    assert((select_event_fields(events, query) == std::vector<std::size_t>{0, 1}));
    query.fields = {{"id", std::int64_t{8}}};
    assert((select_event_fields(events, query) == std::vector<std::size_t>{0}));
    query.fields = {{"id", std::int64_t{7}}, {"id", std::int64_t{8}}};
    assert((select_event_fields(events, query) == std::vector<std::size_t>{0}));

    query.fields = {{"empty", std::monostate{}}};
    assert((select_event_fields(events, query) == std::vector<std::size_t>{2}));
    query.fields = {{"missing", std::monostate{}}};
    assert(select_event_fields(events, query).empty());
    query.fields = {{"id", std::uint64_t{7}}};
    assert((select_event_fields(events, query) == std::vector<std::size_t>{2}));
    query.fields = {{"id", std::string{"7"}}};
    assert(select_event_fields(events, query).empty());

    query.fields.clear();
    query.limit = 2;
    assert((select_event_fields(events, query) == std::vector<std::size_t>{0, 1}));
    query.limit = 0;
    assert(select_event_fields(events, query).empty());
    query.limit = 10;
    query.minimum_level = Level::warn;
    query.from = start + seconds(1);
    query.through = start + seconds(2);
    assert((select_event_fields(events, query) == std::vector<std::size_t>{1, 2}));
    query.from = start + seconds(3);
    assert(select_event_fields(events, query).empty());
    query = FieldQuery{};
    query.category = "Worker";
    assert((select_event_fields(events, query) == std::vector<std::size_t>{3}));
    assert(select_event_fields({}, query).empty());

    // Page through sparse matches using the original input positions.
    query = FieldQuery{};
    query.category = "worker";
    query.minimum_level = Level::warn;
    query.limit = 1;
    auto first = select_event_fields(events, query);
    assert((first == std::vector<std::size_t>{1}));
    query.start_index = first.back() + 1;
    auto next = select_event_fields(events, query);
    assert((next == std::vector<std::size_t>{2}));
    query.start_index = next.back() + 1;
    assert(select_event_fields(events, query).empty());
    query.start_index = events.size();
    assert(select_event_fields(events, query).empty());
    query.start_index = std::numeric_limits<std::size_t>::max();
    assert(select_event_fields(events, query).empty());
    query.start_index = 1;
    query.limit = 0;
    assert(select_event_fields(events, query).empty());
}
