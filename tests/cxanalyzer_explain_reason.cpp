// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/explain_reason.hpp>
#include <cassert>
using namespace cx::analyzer;

int main() {
    const Json context{{"kind", "type"}, {"source", "main.cpp"}, {"offset", 12}};
    const Json position{{"source", "main.cpp"}, {"line", 2}, {"column", 3}, {"columnUnit", "byte"}};
    Json report{{"format", "cx-analyzer-report/1"}, {"snapshot", 9},
        {"reasons", Json::array({{{"reasonId", "r-1"}, {"materialId", "m-1"}, {"analysisContext", context},
            {"kind", "reported-fact"}, {"basis", {{"stage", "localInitialization"}, {"record", {{"slot", 2}}}}},
            {"sourcePosition", position}}})},
        {"diagnostics", Json::array({{{"reasonId", "r-1"}, {"materialId", "m-1"}, {"analysisContext", context},
            {"code", "CxAanalyzer.uninitialized-local"}, {"location", position}}})}};
    const auto explained = explain_reason(report, {{"reasonId", "r-1"}, {"materialId", "m-1"}, {"analysisContext", context}, {"snapshot", 9}});
    assert(explained.at("status") == "available");
    assert(explained.at("diagnostics").size() == 1);
    assert(explained.at("basis").at("stage") == "localInitialization");
    assert(explained.at("relatedPositions").size() == 2);

    assert(explain_reason(report, {{"reasonId", "missing"}, {"materialId", "m-1"}, {"analysisContext", context}}).at("status") == "unknown");
    assert(explain_reason(report, {{"reasonId", "r-1"}, {"materialId", "m-1"}, {"analysisContext", context}, {"snapshot", 8}}).at("status") == "stale");
    report["reasons"].push_back(report.at("reasons").at(0));
    assert(explain_reason(report, {{"reasonId", "r-1"}, {"materialId", "m-1"}, {"analysisContext", context}}).at("status") == "ambiguous");
}
