// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/diagnostic_related_paths.hpp>
#include <cassert>
using namespace cx::analyzer;

int main() {
    const Json context{{"kind", "type"}, {"source", "main.cpp"}, {"offset", 12}};
    const Json primary{{"source", "main.cpp"}, {"line", 2}, {"column", 3}, {"columnUnit", "byte"}};
    const Json related{{"source", "include/example.hpp"}, {"line", 8}, {"column", 1}, {"columnUnit", "byte"}};
    Json root{{"reasonId", "r-1"}, {"materialId", "m-1"}, {"analysisContext", context},
              {"kind", "reported-fact"}, {"sourcePosition", primary},
              {"basis", {{"stage", "localInitialization"}, {"record", {{"slot", 2}}}}},
              {"relatedReasonIds", Json::array({"r-2", "missing"})}};
    Json child{{"reasonId", "r-2"}, {"materialId", "m-1"}, {"analysisContext", context},
               {"location", related}, {"parentReasonId", "r-1"}};
    Json diagnostic{{"reasonId", "r-1"}, {"materialId", "m-1"}, {"analysisContext", context},
                    {"code", "CxAanalyzer.uninitialized-local"}, {"location", primary}};
    Json report{{"format", "cx-analyzer-report/1"}, {"snapshot", 9},
                {"reasons", Json::array({root, child})}, {"diagnostics", Json::array({diagnostic})}};
    const auto projection = project_related_paths(report);
    const auto& item = projection.at("diagnostics").at(0);
    assert(item.at("diagnostic") == diagnostic);
    assert(item.at("positions").at(0) == primary);
    const auto& events = item.at("events");
    assert(events.size() == 4);
    assert(events.at(0).at("reasonId") == "r-1");
    assert(events.at(0).at("reason") == root);
    assert(events.at(1).at("positions").at(0) == related);
    assert(events.at(2).at("status") == "cycle");
    assert(events.at(3).at("status") == "missing-reason");
    assert(!item.at("truncated").get<bool>());

    const auto bounded = project_related_paths(report, {2, 64});
    assert(bounded.at("diagnostics").at(0).at("events").size() == 2);
    assert(bounded.at("diagnostics").at(0).at("truncated") == true);
    const auto shallow = project_related_paths(report, {20, 0});
    assert(shallow.at("diagnostics").at(0).at("events").at(1).at("status") == "depth-limit");

    auto stale_child = report;
    stale_child["reasons"][1]["snapshot"] = 8;
    auto stale_event = project_related_paths(stale_child)["diagnostics"][0]["events"][1];
    assert(stale_event["status"] == "stale" && !stale_event.contains("reason") && stale_event["positions"].empty());

    // A current candidate wins over an obsolete candidate for the same ID.
    stale_child["reasons"].push_back(child);
    auto current_event = project_related_paths(stale_child)["diagnostics"][0]["events"][1];
    assert(current_event["status"] == "available" && current_event["reason"] == child);
    stale_child["reasons"].erase(2);
    stale_child["reasons"][1]["materialId"] = "different";
    assert(project_related_paths(stale_child)["diagnostics"][0]["events"][1]["status"] == "missing-reason");

    report["reasons"].push_back(root);
    assert(project_related_paths(report).at("diagnostics").at(0).at("events").at(0).at("status") == "ambiguous-reason");
    report["diagnostics"][0]["snapshot"] = 8;
    assert(project_related_paths(report).at("diagnostics").at(0).at("events").at(0).at("status") == "stale");
    report["diagnostics"][0].erase("reasonId");
    assert(project_related_paths(report).at("diagnostics").at(0).at("events").at(0).at("status") == "missing-reason-id");
    report = nullptr;
    assert(projection.at("diagnostics").at(0).at("events").at(1).at("positions").at(0) == related);
    bool rejected = false;
    try { project_related_paths(report); }
    catch (const Error& error) { rejected = error.code == "invalid_report"; }
    assert(rejected);
}
