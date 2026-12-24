// SPDX-License-Identifier: Apache-2.0
#include "cx/analyzer/call_path_query.hpp"
#include <cassert>

using cx::analyzer::Json;
using cx::analyzer::call_path_query;

namespace {
Json fixture() {
    return Json{
        {"factsSchema", "cxc.lowir-facts.v1"},
        {"functions", Json::array({
            {{"symbol", 10}, {"name", "entry"}},
            {{"symbol", 20}, {"name", "left"}},
            {{"symbol", 30}, {"name", "right"}},
            {{"symbol", 40}, {"name", "target"}},
            {{"symbol", 50}, {"name", "isolated"}}
        })},
        {"callGraph", {{"edges", Json::array({
            {{"caller", 10}, {"callee", 30}, {"instruction", 3}, {"source", "test.cpp"}},
            {{"caller", 30}, {"callee", 40}, {"instruction", 4}},
            {{"caller", 10}, {"callee", 20}, {"instruction", 2}, {"source", "test.cpp"}},
            {{"caller", 20}, {"callee", 40}, {"instruction", 5}},
            {{"caller", 40}, {"callee", 10}, {"instruction", 6}},
            {{"caller", 20}, {"instruction", 7}, {"targetKind", "indirect"}}
        })}}}
    };
}

Json request(int from, int to) {
    return Json{{"fromSymbol", from}, {"toSymbol", to}};
}
}

int main() {
    const Json report = fixture();
    cx::analyzer::Context context({17, std::filesystem::current_path(), {}});
    context.import_report(report, "local-compiler-report");
    const auto query = context.query({{"kind","callPath"},{"fromSymbol",10},{"toSymbol",40},{"snapshot",17}});
    assert(query.at("status") == "reachable" && query.at("snapshot") == 17);
    assert(query.at("symbols") == Json::array({10,20,40}));
    const Json path = call_path_query(report, request(10, 40));
    assert(path.at("status") == "reachable");
    assert(path.at("distance") == 2);
    assert(path.at("symbols") == Json::array({10, 20, 40}));
    assert(path.at("edges").at(0) == report.at("callGraph").at("edges").at(2));
    assert(path.at("edges").at(1).at("instruction") == 5);
    assert(path.at("unavailableEdges").size() == 1);
    assert(path.at("exact") == false);

    const Json self = call_path_query(report, request(10, 10));
    assert(self.at("status") == "reachable");
    assert(self.at("symbols") == Json::array({10}));
    assert(self.at("edges").empty());
    assert(self.at("distance") == 0);

    const Json cycle = call_path_query(report, request(40, 20));
    assert(cycle.at("symbols") == Json::array({40, 10, 20}));
    const Json absent = call_path_query(report, request(10, 50));
    assert(absent.at("status") == "unreachable-in-known-graph");
    assert(absent.at("visitedNodes") == 4);
    assert(absent.at("truncated") == false);

    Json limited = request(10, 40);
    limited["maxDepth"] = 1;
    const Json shallow = call_path_query(report, limited);
    assert(shallow.at("status") == "unavailable");
    assert(shallow.at("depthTruncated") == true);
    limited["maxDepth"] = 2;
    limited["maxNodes"] = 2;
    const Json budget = call_path_query(report, limited);
    assert(budget.at("status") == "unavailable");
    assert(budget.at("nodeTruncated") == true);
    assert(budget.at("visitedNodes") == 2);
    limited["maxNodes"] = 4;
    assert(call_path_query(report, limited).at("status") == "reachable");
    limited["maxDepth"] = 0;
    assert(call_path_query(report, limited).at("depthTruncated") == true);

    assert(call_path_query(report, request(10, 99)).at("status") == "unavailable");
    Json malformed = report;
    malformed["functions"].push_back({{"symbol", 40}});
    assert(call_path_query(malformed, request(10, 40)).at("status") == "unavailable");
    malformed = report;
    malformed.erase("callGraph");
    assert(call_path_query(malformed, request(10, 40)).at("status") == "unavailable");
    malformed = report;
    malformed["factsSchema"] = "other";
    assert(call_path_query(malformed, request(10, 40)).at("status") == "unavailable");

    Json fallback = report;
    fallback["interproceduralEffects"] = {
        {"scope", "program-local-direct-definitions"}, {"identity", "lowir-symbol-id"},
        {"calls", fallback.at("callGraph").at("edges")}
    };
    fallback.erase("callGraph");
    const Json effects_path = call_path_query(fallback, request(10, 40));
    assert(effects_path.at("edgeSource") == "interproceduralEffects");
    assert(effects_path.at("symbols") == path.at("symbols"));

    bool rejected = false;
    try {
        Json invalid = request(10, 40);
        invalid["maxNodes"] = 0;
        (void)call_path_query(report, invalid);
    } catch (const cx::analyzer::Error& e) {
        rejected = e.code == "invalid_call_path_query";
    }
    assert(rejected);
}
