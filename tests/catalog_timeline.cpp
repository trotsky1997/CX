// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_timeline.hpp"
#include <cassert>
#include <stdexcept>
#include <vector>

using namespace cx::upstream_native;

namespace {

Json package(const string& id, const string& name, const string& version, int revision) {
    return Json{{"id", id},
        {"identity", {{"provider", "test"}, {"registry", "local"}, {"name", name}}},
        {"name", name}, {"version", version}, {"revision", revision}};
}

CatalogHistoryObservation observation(const string& scope, bool complete,
                                      const Json& records, const string& time) {
    CollectionResult result;
    result.records = records;
    result.coverage = Json{{"provider", "test"}, {"registry", "local"}};
    return {result, scope, time, complete};
}

void expect_kind(const Json& events, std::size_t index, const char* kind, std::size_t at) {
    assert(events.at(index).at("kind") == kind);
    assert(events.at(index).at("observation").at("index") == at);
}

void timeline_lifecycle() {
    const Json empty = Json::array();
    const Json initial = Json::array({package("p1", "alpha", "1.0", 1),
                                      package("other", "beta", "9", 0)});
    const Json updated = Json::array({package("p1", "alpha", "1.0", 2),
                                      package("p2", "alpha", "2.0", 1)});
    std::vector<CatalogHistoryObservation> observations{
        observation("all", true, initial, "t0"),
        observation("all", false, empty, "t1"),
        observation("subset", true, empty, "t2"),
        observation("all", true, empty, "t3"),
        observation("all", true, updated, "t4")};
    CatalogTimelineQuery query{"test", "local", "alpha", 20};
    const Json report = catalog_timeline(observations, query);
    const Json& events = report.at("events");
    assert(events.size() == 4);
    expect_kind(events, 0, "added", 0);
    expect_kind(events, 1, "withdrawn", 3);
    expect_kind(events, 2, "reappeared", 4);
    expect_kind(events, 3, "added", 4);
    assert(events.at(0).at("revision") == 1);
    assert(events.at(2).at("revision") == 2);
    assert(report.at("scopes").size() == 5);
    assert(report.at("scopes").at(1).at("complete") == false);
    const Json history = catalog_history(observations);
    const Json from_history = catalog_timeline(history, query);
    assert(from_history.at("events").size() == 4);
    assert(from_history.at("attributes") == "latest-record");
    assert(from_history.at("events").at(0).at("revision") == 2);
    expect_kind(from_history.at("events"), 1, "withdrawn", 3);
    assert(catalog_timeline(history, query) == from_history);
}

void timeline_bounds_and_identity() {
    const Json records = Json::array({package("b", "alpha", "2", 1),
                                       package("a", "alpha", "1", 1)});
    std::vector<CatalogHistoryObservation> observations{
        observation("all", false, records, "same"),
        observation("all", true, Json::array(), "same")};
    CatalogTimelineQuery query{"test", "local", "alpha", 1};
    const Json report = catalog_timeline(observations, query);
    assert(report.at("events").size() == 1);
    assert(report.at("events").at(0).at("id") == "a");
    assert(report.at("eventCount") == 2);
    assert(report.at("eventsTruncated") == true);
    assert(report.at("scopeCount") == 2);
    assert(report.at("scopesTruncated") == true);
    query.limit = 0;
    assert(catalog_timeline(observations, query).at("events").empty());
    query.limit = 20;
    query.registry = "elsewhere";
    assert(catalog_timeline(observations, query).at("eventCount") == 0);
    query.registry = "local";
    query.provider = "other";
    assert(catalog_timeline(catalog_history(observations), query).at("eventCount") == 0);
    query.provider = "test";
    query.package = "Alpha";
    assert(catalog_timeline(observations, query).at("eventCount") == 0);
}

void timeline_scope_safety() {
    const Json records = Json::array({package("p", "alpha", "1", 1)});
    std::vector<CatalogHistoryObservation> observations{
        observation("all", true, records, "0"),
        observation("other", true, Json::array(), "1"),
        observation("all", false, Json::array(), "2"),
        observation("", true, Json::array(), "3"),
        observation("all", true, Json::array(), "4")};
    CatalogTimelineQuery query{"test", "local", "alpha", 20};
    const Json report = catalog_timeline(observations, query);
    assert(report.at("events").size() == 2);
    expect_kind(report.at("events"), 1, "withdrawn", 4);
    observations[2] = observation("all", false, records, "2");
    assert(catalog_timeline(observations, query).at("eventCount") == 1);
}

void timeline_invalid_input() {
    bool rejected = false;
    try {
        (void)catalog_timeline(Json::object(), CatalogTimelineQuery{"test", "local", "alpha", 1});
    } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    rejected = false;
    try {
        (void)catalog_timeline(std::vector<CatalogHistoryObservation>{},
                               CatalogTimelineQuery{"test", "", "alpha", 1});
    } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}

} // namespace

int main() {
    timeline_lifecycle();
    timeline_bounds_and_identity();
    timeline_scope_safety();
    timeline_invalid_input();
}
