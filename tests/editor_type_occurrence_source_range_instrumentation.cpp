// SPDX-License-Identifier: Apache-2.0
#include "editor_type_occurrence_source_range_fixture.hpp"
#include <cassert>
#include <iostream>

using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;

int main() {
    TypeOccurrenceSourceRangeFixture f;
    Json events=Json::array();
    auto probe=[&](const char* phase, int begin, int end, int limit) {
        auto params=f.query();
        params["sourceRange"]=f.range(begin,end);
        params["limit"]=limit;
        const auto answer=native_type_occurrences(f.session,params);
        Json event{{"phase",phase},{"input",params},{"answer",answer},{"snapshot",f.session.snapshot}};
        events.push_back(event);
        std::cout<<event.dump()<<'\n';
    };
    probe("first-token",0,3,1);
    probe("between",3,7,1);
    probe("point",14,14,1);
    probe("filtered-limit",7,15,1);
    assert(events[0]["answer"]["total"]==1 && events[0]["answer"]["occurrences"][0]["range"]==f.range(0,3));
    assert(events[1]["answer"]["total"]==0 && events[1]["answer"]["occurrences"].empty());
    assert(events[2]["answer"]["total"]==1 && events[2]["answer"]["occurrences"][0]["range"]==f.range(14,14));
    assert(events[3]["answer"]["total"]==2 && events[3]["answer"]["returned"]==1 &&
           events[3]["answer"]["truncated"]==true && events[3]["answer"]["occurrences"][0]["range"]==f.range(7,10));
}
