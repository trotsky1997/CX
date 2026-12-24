// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/operation_timeline.hpp>

#include <array>
#include <chrono>
#include <cstdlib>
#include <string>
#include <variant>
#include <vector>

namespace {
using namespace cx::logging;
using namespace std::chrono_literals;

void require(bool condition) {
    if (!condition) std::abort();
}

Event make_operation(std::string phase, std::uint64_t id, int seconds,
                     std::uint64_t sequence) {
    Event event;
    event.time = std::chrono::system_clock::time_point{} + std::chrono::seconds(seconds);
    event.sequence = sequence;
    event.fields = {{"operation.phase", std::move(phase)}, {"operation.id", id}};
    return event;
}

void nested_and_unpaired() {
    std::vector<Event> events;
    events.push_back(make_operation("end", 9, 1, 40));
    events.push_back(make_operation("begin", 1, 2, 41));
    events.push_back(make_operation("begin", 2, 3, 42));
    events.back().fields.push_back({"operation.parent_id", std::uint64_t{1}});
    events.push_back(make_operation("end", 2, 5, 43));
    events.push_back(make_operation("end", 1, 8, 44));
    events.push_back(make_operation("begin", 3, 9, 45));
    events.emplace_back();
    events.back().sequence = 46;
    const auto timeline = project_operation_timeline(events);
    require(timeline.entries.size() == 4);
    const auto& orphan = timeline.entries[0];
    require(orphan.state == OperationTimelineState::end_only && !orphan.begin && !orphan.duration);
    require(orphan.end->input_index == 0 && orphan.end->event.sequence == 40);
    const auto& outer = timeline.entries[1];
    const auto& inner = timeline.entries[2];
    require(outer.state == OperationTimelineState::complete && outer.duration == 6s);
    require(inner.state == OperationTimelineState::complete && inner.duration == 2s);
    require(inner.parent_entry == 1 && inner.parent_id == FieldValue{std::uint64_t{1}});
    require(inner.begin->input_index == 2 && inner.end->input_index == 3);
    require(timeline.entries[3].state == OperationTimelineState::begin_only);
    require(!timeline.entries[3].end && !timeline.entries[3].duration);
    require(timeline.other_events.size() == 1 && timeline.other_events[0].input_index == 6);
    require(timeline.other_events[0].event.sequence == 46);
}

void timestamps_and_reused_ids() {
    const std::array events{
        make_operation("begin", 1, 10, 1),
        make_operation("begin", 1, 11, 2),
        make_operation("end", 1, 9, 3),
        make_operation("end", 1, 0, 4),
        make_operation("end", 1, 12, 5)};
    const auto timeline = project_operation_timeline(events);
    require(timeline.entries.size() == 3);
    require(timeline.entries[1].end->input_index == 2 && !timeline.entries[1].duration);
    require(timeline.entries[0].end->input_index == 3 && !timeline.entries[0].duration);
    require(timeline.entries[2].state == OperationTimelineState::end_only);
}

void custom_fields() {
    OperationTimelineFields fields;
    fields.phase = "phase";
    fields.id = "id";
    fields.begin = "start";
    fields.end = "finish";
    Event begin;
    begin.fields = {{"phase", std::string("start")}, {"id", std::string("a")}};
    Event end;
    end.fields = {{"phase", std::string("finish")}, {"id", std::string("a")}};
    Event invalid;
    invalid.fields = {{"phase", std::string("start")}, {"id", true}};
    const std::array events{begin, end, invalid};
    const auto timeline = project_operation_timeline(events, fields);
    require(timeline.entries.size() == 1);
    require(timeline.entries[0].state == OperationTimelineState::complete);
    require(!timeline.entries[0].duration);
    require(timeline.other_events.size() == 1 && timeline.other_events[0].input_index == 2);
}
} // namespace

int main() {
    nested_and_unpaired();
    timestamps_and_reused_ids();
    custom_fields();
}
