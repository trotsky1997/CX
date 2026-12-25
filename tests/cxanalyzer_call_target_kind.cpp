// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/call_graph_query.hpp>
#include <cx/analyzer/call_path_query.hpp>
#include <cassert>

using namespace cx::analyzer;

int main() {
    const Json edge{{"caller", 1}, {"callee", 2}, {"instruction", 7}};
    Json report{{"factsSchema", "cxc.lowir-facts.v1"},
        {"functions", Json::array({{{"symbol", 1}}, {{"symbol", 2}}})},
        {"callGraph", {{"edges", Json::array({edge})}}}};
    auto graph = [&] {
        return call_graph_query(report, {{"symbol", 1}, {"targetSymbol", 2}});
    };
    auto path = [&] {
        return call_path_query(report, {{"fromSymbol", 1}, {"toSymbol", 2}});
    };
    for (const Json& kind : Json::array({0, "direct", "defined-function"})) {
        report["callGraph"]["edges"][0]["targetKind"] = kind;
        assert(graph()["path"]["status"] == "found");
        assert(path()["status"] == "reachable");
    }
    for (const Json& kind : Json::array({1, 2, 3, "unresolved", "external-function", "indirect", 99, nullptr, true})) {
        report["callGraph"]["edges"][0]["targetKind"] = kind;
        const auto g = graph(), p = path();
        assert(g["path"]["status"] == "unknown" && g["path"]["edges"].empty());
        assert(p["status"] != "reachable" && p["edges"].empty());
        assert(g["unavailableEdges"].size() == 1 && p["unavailableEdges"].size() == 1);
        assert(g["unavailableEdges"][0]["record"] == report["callGraph"]["edges"][0]);
        assert(p["unavailableEdges"][0]["record"] == report["callGraph"]["edges"][0]);
    }
    report["callGraph"]["edges"][0].erase("targetKind");
    assert(graph()["path"]["status"] == "found" && path()["status"] == "reachable");
}
