// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/exception_flow_query.hpp>
#include <cassert>
using namespace cx::analyzer;

int main() {
    const Json flow{{"kind", "declared-handler-may-reach"},
        {"paths", Json::array({{{"from", 10}, {"to", 40}, {"region", 2},
            {"catch", 7}, {"throw", 3}, {"cleanup", 9}},
            {{"from", 11}, {"to", nullptr}, {"region", 2}, {"catch", nullptr}}})}};
    const Json function{{"name", "f"}, {"symbol", 5}, {"nativeExceptionFlow", flow},
        {"ehRegions", Json::array({{{"id", 2}, {"catches", Json::array({7})}}})},
        {"cleanupRecords", Json::array({{{"id", 9}, {"region", 2}}})}};
    Json report{{"factsSchema", "cxc.lowir-facts.v1"}, {"complete", false},
        {"functions", Json::array({function})}};
    const Json query{{"function", "f"}, {"symbol", 5}};
    const auto result = exception_flow_query(report, query);
    assert(result.at("status") == "reported");
    assert(result.at("reportComplete") == false);
    assert(result.at("provesConcreteDestructionPath") == false);
    const auto& row = result.at("functions").at(0);
    assert(row.at("nativeExceptionFlow") == flow);
    assert(row.at("ehRegions") == function.at("ehRegions"));
    assert(row.at("cleanupRecords") == function.at("cleanupRecords"));
    assert(row.at("nativeExceptionFlow").at("paths").at(1).at("to").is_null());

    const auto limited = exception_flow_query(report, query, 1);
    assert(limited.at("status") == "reported-subset" && limited.at("truncated") == true);
    assert(limited.at("functions").at(0).at("nativeExceptionFlow").at("paths").size() == 1);
    assert(exception_flow_query(report, Json{{"symbol", 99}}).at("status") == "unknown");
    assert(exception_flow_query(report, Json{{"symbol", -1}}).at("reason") == "invalid-symbol");
    assert(exception_flow_query(report, Json::object()).at("reason") == "function-selector-required");
    assert(exception_flow_query(Json::object(), query).at("status") == "unsupported");

    report["functions"].push_back(Json{{"name", "f"}, {"symbol", 6},
        {"nativeExceptionFlow", {{"status", "unsupported"}, {"completed", false}}}});
    assert(exception_flow_query(report, Json{{"function", "f"}}).at("status") == "ambiguous-function");
    const auto unsupported = exception_flow_query(report, Json{{"symbol", 6}});
    assert(unsupported.at("status") == "unknown");
    assert(unsupported.at("functions").at(0).at("nativeExceptionFlow").at("status") == "unsupported");
    report["functions"].at(1).erase("nativeExceptionFlow");
    assert(exception_flow_query(report, Json{{"symbol", 6}}).at("reason") == "native-exception-flow-unavailable");
}
