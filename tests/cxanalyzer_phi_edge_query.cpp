// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/phi_edge_query.hpp>
#include <cassert>
#include <stdexcept>

using nlohmann::json;
using cx::analyzer::phi_edge_query;

int main() {
    const json first{{"phi", 7}, {"predecessor", 2}, {"destination", 3},
        {"sourceTemp", 11}, {"status", "contradictory"}};
    const json second{{"phi", 7}, {"predecessor", 4}, {"destination", 3},
        {"sourceTemp", 12}, {"status", "unavailable"}};
    const json report{{"factsSchema", "cxc.lowir-facts.v1"}, {"materialId", "fixture"},
        {"functions", json::array({
            {{"name", "f"}, {"symbol", 1}, {"phiEdgeRanges", json::array({first, second})}},
            {{"name", "g"}, {"symbol", 2}, {"phiEdgeRanges", {{"status", "unavailable"}}}},
            {{"name", "h"}, {"symbol", 3}}
        })}};
    const auto all = phi_edge_query(report, json::object());
    assert(all.at("status") == "reported-subset");
    assert(all.at("functions").size() == 3);
    assert(all.at("functions").at(0).at("phiEdgeRanges").at(0) == first);
    assert(all.at("functions").at(0).at("phiEdgeRanges").at(1) == second);
    assert(all.at("functions").at(1).at("coverage").at("status") == "unavailable");
    assert(all.at("functions").at(2).at("coverage").at("status") == "absent");

    const json selector{{"function", "f"}, {"symbol", 1}, {"phi", 7},
        {"predecessor", 2}, {"destination", 3}, {"sourceTemp", 11}};
    const auto selected = phi_edge_query(report, selector);
    assert(selected.at("functions").size() == 1);
    assert(selected.at("functions").at(0).at("phiEdgeRanges") == json::array({first}));
    for (const char* key : {"phi", "predecessor", "destination", "sourceTemp", "symbol"}) {
        auto mismatch = selector;
        mismatch[key] = 999;
        assert(phi_edge_query(report, mismatch).at("status") == "unknown");
    }
    auto nullable = report;
    auto explicit_null = first;
    explicit_null["sourceTemp"] = nullptr;
    auto absent_temp = first;
    absent_temp.erase("sourceTemp");
    nullable["functions"][0]["phiEdgeRanges"].push_back(explicit_null);
    nullable["functions"][0]["phiEdgeRanges"].push_back(absent_temp);
    auto null_query = phi_edge_query(nullable, {{"function", "f"}, {"sourceTemp", nullptr}});
    assert(null_query.at("functions").at(0).at("phiEdgeRanges") == json::array({explicit_null}));
    auto numeric_query = phi_edge_query(nullable, {{"function", "f"}, {"sourceTemp", 11}});
    assert(numeric_query.at("functions").at(0).at("phiEdgeRanges") == json::array({first}));
    auto unfiltered = phi_edge_query(nullable, {{"function", "f"}});
    assert(unfiltered.at("functions").at(0).at("phiEdgeRanges").size() == 4);
    bool bad_temp = false;
    try { phi_edge_query(nullable, {{"sourceTemp", "11"}}); }
    catch (const std::invalid_argument&) { bad_temp = true; }
    assert(bad_temp);
    const auto limited = phi_edge_query(report, {{"function", "f"}, {"maxRecords", 9}}, 1);
    assert(limited.at("truncated") == true);
    assert(limited.at("functions").at(0).at("phiEdgeRanges").size() == 1);
    assert(phi_edge_query(report, {{"maxRecords", 0}}).at("truncated") == true);
    assert(phi_edge_query(report, {{"materialId", "other"}}).at("status") == "unknown");
    assert(phi_edge_query(json::object(), json::object()).at("status") == "unknown");
    bool rejected = false;
    try { phi_edge_query(report, {{"sourceTemp", -1}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
