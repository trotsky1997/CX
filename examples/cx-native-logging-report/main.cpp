// SPDX-License-Identifier: Apache-2.0
#include "cx/logging/field_query.hpp"
#include "cx/logging/ring_sink.hpp"
#include "cx/test/runner_main.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

cx::logging::Event make_event(const std::string& category,
                              const std::string& operation,
                              const std::string& phase) {
    cx::logging::Event event{};
    event.category = category;
    event.fields.push_back({"operation.id", operation});
    event.fields.push_back({"operation.phase", phase});
    return event;
}

void ring_retention(cx::test::Context& context) {
    cx::logging::RingSink sink(2);
    (void)sink.write(make_event("report", "job-1", "begin"));
    (void)sink.write(make_event("report", "job-1", "end"));
    (void)sink.write(make_event("report", "job-2", "begin"));

    const auto snapshot = sink.snapshot_with_cursor();
    context.require(snapshot.events.size() == 2, "ring retains two events");
    context.check(sink.overwritten() == 1, "one event was overwritten");
    context.check(snapshot.next_record - snapshot.first_record == 2,
                  "cursor covers the retained records");

    cx::logging::FieldQuery query;
    query.category = "report";
    query.fields.push_back({"operation.id", std::string("job-1")});
    query.fields.push_back({"operation.phase", std::string("end")});
    const auto matches = cx::logging::select_event_fields(snapshot.events, query);
    context.require(matches.size() == 1, "one retained end event matches");
    context.check(matches.front() == 0, "retained events are oldest first");
    std::cout<<"retained="<<snapshot.events.size()<<" overwritten="<<sink.overwritten()<<" match="<<matches.front();
}

void structured_selection(cx::test::Context& context) {
    cx::logging::RingSink sink(8);
    (void)sink.write(make_event("report", "job-2", "begin"));
    (void)sink.write(make_event("worker", "job-2", "end"));
    (void)sink.write(make_event("report", "job-3", "end"));
    (void)sink.write(make_event("report", "job-2", "end"));

    const auto events = sink.snapshot();
    context.require(events.size() == 4, "all four events were recorded");
    cx::logging::FieldQuery query;
    query.category = "report";
    query.fields.push_back({"operation.id", std::string("job-2")});
    query.fields.push_back({"operation.phase", std::string("end")});
    const auto matches = cx::logging::select_event_fields(events, query);
    context.require(matches.size() == 1, "all requested fields and category match");
    context.check(matches.front() == 3, "matching event has the original input index");

    query.limit = 0;
    const auto limited=cx::logging::select_event_fields(events, query);
    context.check(limited.empty(), "zero limit selects no events");
    std::cout<<"recorded="<<events.size()<<" match="<<matches.front()<<" limit0="<<limited.size();
}

const cx::test::Registrar retention_test("logging-report", "ring retention", ring_retention);
const cx::test::Registrar selection_test("logging-report", "structured selection", structured_selection);

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
