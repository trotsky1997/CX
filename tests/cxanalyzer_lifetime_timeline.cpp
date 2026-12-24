// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/analyzer/lifetime_timeline.hpp"

#include <cassert>

using cx::analyzer::Json;
using cx::analyzer::lifetime_timeline_query;

int main() {
    const Json first{{"slot", 3}, {"temp", 8}, {"kind", "begin"},
        {"location", {{"file", "a.cpp"}, {"offset", 90}}}, {"flow", 2}};
    const Json second{{"slot", 3}, {"temp", 8}, {"kind", "end"},
        {"location", {{"file", "a.cpp"}, {"offset", 10}}}, {"flow", 2}};
    const Json other{{"slot", 4}, {"temp", 9}, {"kind", "begin"}};
    const Json computed{{"status", "computed"}, {"completed", true}};
    Json epochs = computed;
    epochs["events"] = Json::array({first, other, second});
    Json lifetime = computed;
    lifetime["records"] = Json::array({second});
    Json borrow = computed;
    borrow["events"] = Json::array({other});
    Json initialization = computed;
    initialization["diagnostics"] = Json::array({first});
    Json ownership = computed;
    ownership["events"] = Json::array({second});
    const Json report{{"complete", true}, {"functions", Json::array({
        Json{{"name", "f"}, {"symbol", 11}, {"stackEpochs", epochs},
            {"stackLifetime", lifetime}, {"liveBorrow", borrow},
            {"localInitialization", initialization}, {"localOwnership", ownership}},
        Json{{"name", "g"}, {"symbol", 12}, {"stackEpochs", epochs}}
    })}};
    const auto original = report;
    const auto result = lifetime_timeline_query(report, Json{{"function", 11}, {"slot", 3}, {"temp", 8}});
    assert(report == original);
    assert(result.at("status") == "reported");
    assert(result.at("orderingInferred") == false);
    const auto& events = result.at("events");
    assert(events.size() == 5);
    assert(events.at(0).at("record") == first);
    assert(events.at(1).at("record") == second);
    assert(events.at(1).at("recordIndex") == 2);
    assert(events.at(2).at("stage") == "stackLifetime");
    assert(events.at(3).at("stage") == "localInitialization");
    assert(events.at(4).at("stage") == "localOwnership");
    assert(events.at(0).at("record").at("location").at("offset") == 90);
    assert(events.at(1).at("record").at("location").at("offset") == 10);

    const auto named = lifetime_timeline_query(report, Json{{"function", "g"}, {"slot", 4}});
    assert(named.at("events").size() == 1);
    assert(named.at("events").at(0).at("function").at("symbol") == 12);
    const auto absent = lifetime_timeline_query(report, Json{{"function", 99}});
    assert(absent.at("status") == "unknown");
    assert(absent.at("events").empty());
    const auto invalid = lifetime_timeline_query(report, Json{{"slot", nullptr}});
    assert(invalid.at("reason") == "invalid-selector");
    assert(invalid.at("events").empty());
    const auto unsupported = lifetime_timeline_query(report, Json{{"offset", 90}});
    assert(unsupported.at("reason") == "unsupported-selector");

    const Json partial{{"complete", false}, {"functions", Json::array({
        Json{{"name", "partial"}, {"stackEpochs", {{"status", "computed"},
            {"completed", false}, {"events", Json::array({first})}}}}
    })}};
    const auto incomplete = lifetime_timeline_query(partial, Json::object());
    assert(incomplete.at("status") == "unknown");
    assert(incomplete.at("events").empty());
    assert(!incomplete.at("coverage").empty());
    assert(incomplete.at("complete") == false);
    const auto malformed = lifetime_timeline_query(Json::object(), Json::object());
    assert(malformed.at("reason") == "lowir-functions-unavailable");
    return 0;
}
