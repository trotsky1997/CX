// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/source_location_projection.hpp>

#include <cassert>
#include <vector>

using namespace cx::logging;

int main() {
    SourceLocationProjection projection;
    std::vector<Event> events(6);
    events[0].sequence = 42;
    events[0].message = "first";
    events[0].source = {"a.cpp", "first_fn", 12, 3};
    events[0].fields.push_back({"value", std::string("original")});
    events[1].sequence = 42;
    events[1].source = {"a.cpp", "second_fn", 12, 9};
    events[2].source = {"b.cpp", "", 12, 0};
    events[3].source = {"a.cpp", "", 13, 0};
    events[5].source = {"", "fn", 12, 0};
    projection.ingest(events);

    assert(projection.size() == 6);
    assert(projection.groups().size() == 5);
    const auto groups = projection.groups();
    assert(groups[0].location.file == "a.cpp" && groups[0].location.line == 12);
    assert((groups[0].row_indices == std::vector<std::size_t>{0, 1}));
    assert(groups[0].state == SourceLocationState::valid);
    assert(groups[1].location.file == "b.cpp");
    assert(groups[2].location.line == 13);
    assert(projection.rows()[4].state == SourceLocationState::missing);
    assert(projection.rows()[5].state == SourceLocationState::invalid);
    assert(projection.rows()[0].event.sequence == projection.rows()[1].event.sequence);
    assert(projection.rows()[1].event.source.function == "second_fn");
    assert(projection.rows()[1].event.source.column == 9);

    events[0].source.file = "changed";
    events[0].message.clear();
    events[0].fields.clear();
    events.clear();
    assert(projection.rows()[0].event.message == "first");
    assert(projection.rows()[0].event.source.file == "a.cpp");
    assert(std::get<std::string>(projection.rows()[0].event.fields[0].value) == "original");

    Event invalid;
    invalid.source = {"a.cpp", "fn", 0, 2};
    projection.ingest(invalid);
    assert(projection.rows()[6].state == SourceLocationState::invalid);
    assert(projection.groups()[5].location.line == 0);
    projection.clear();
    assert(projection.rows().empty() && projection.groups().empty());
    projection.ingest(invalid);
    assert(projection.groups().size() == 1);
    assert(projection.groups()[0].row_indices[0] == 0);
}
