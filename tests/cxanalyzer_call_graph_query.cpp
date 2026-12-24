// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/call_graph_query.hpp>
#include <cassert>
using namespace cx::analyzer;

int main() {
    Json report{{"factsSchema", "cxc.lowir-facts.v1"}, {"functions", Json::array({
        {{"symbol", 1}, {"name", "entry"}},
        {{"symbol", 2}, {"name", "worker"}},
        {{"symbol", 3}, {"name", "worker"}},
        {{"symbol", 4}, {"name", "leaf"}}
    })}};
    report["interproceduralEffects"] = {
        {"scope", "program-local-direct-definitions"}, {"identity", "lowir-symbol-id"},
        {"bodyCoverageComplete", false},
        {"functions", Json::array({{{"symbol", 1}, {"recursive", true}, {"effects", {{"mayUnwind", true}}}}})},
        {"calls", Json::array({
            {{"caller", 1}, {"callee", 2}, {"instruction", 7}, {"targetKind", "direct"}},
            {{"caller", 2}, {"callee", 1}, {"instruction", 11}, {"targetKind", "direct"}},
            {{"caller", 2}, {"callee", 4}, {"instruction", 12}, {"targetKind", "direct"}},
            {{"caller", 1}, {"callee", nullptr}, {"instruction", 19}, {"targetKind", "indirect"}, {"boundaryPresent", false}}
        })}
    };
    auto result = call_graph_query(report, {{"symbol", 1}});
    assert(result.at("status") == "reported-subset");
    assert(!result.contains("path"));
    assert(result.at("incoming").size() == 1 && result.at("incoming")[0].at("instruction") == 11);
    assert(result.at("outgoing").size() == 2 && result.at("outgoing")[0].at("instruction") == 7);
    assert(result.at("unavailableEdges")[0].at("record").at("instruction") == 19);
    assert(result.at("recursive") == true && result.at("recursiveComponent") == Json::array({1, 2}));
    assert(result.at("reachable").size() == 2 && result.at("truncated") == false);
    assert(result.at("effects")[0].at("effects").at("mayUnwind") == true);
    auto bounded = call_graph_query(report, {{"function", "entry"}, {"maxDepth", 1}});
    assert(bounded.at("truncated") == true && bounded.at("reachable").size() == 1);
    auto zero = call_graph_query(report, {{"symbol", 1}, {"maxDepth", 0}});
    assert(zero.at("reachable").empty() && zero.at("truncated") == true);
    auto ambiguous = call_graph_query(report, {{"function", "worker"}});
    assert(ambiguous.at("status") == "ambiguous" && ambiguous.at("matches").size() == 2);
    assert(call_graph_query(report, {{"symbol", 99}}).at("status") == "unknown");
    auto missing = report;
    missing.erase("interproceduralEffects");
    assert(call_graph_query(missing, {{"symbol", 1}}).at("status") == "edges-unavailable");
    missing["callGraph"] = {{"edges", Json::array({{{"caller", 1}, {"callee", 1}, {"instruction", 42}}})}};
    auto self = call_graph_query(missing, {{"symbol", 1}});
    assert(self.at("recursive") == true && self.at("recursiveComponent") == Json::array({1}));
    assert(self.at("outgoing")[0].at("instruction") == 42);
    missing["callGraph"]["edges"].push_back({{"caller", 1}, {"callee", 2}});
    missing["callGraph"]["edges"].push_back({{"caller", 1}, {"callee", 99}, {"instruction", 43}});
    auto unavailable = call_graph_query(missing, {{"symbol", 1}});
    assert(unavailable.at("unavailableEdges").size() == 2);
    assert(unavailable.at("recursiveComponentComplete") == false);
    bool invalid = false;
    try { (void)call_graph_query(report, {{"symbol", -1}}); }
    catch (const Error&) { invalid = true; }
    assert(invalid);
    invalid = false;
    try { (void)call_graph_query(report, {{"symbol", 1}, {"maxDepth", 65}}); }
    catch (const Error&) { invalid = true; }
    assert(invalid);

    auto query_path = [](const Json& facts, int target, int depth = 8) {
        return call_graph_query(facts, {{"function", "entry"}, {"targetSymbol", target}, {"maxDepth", depth}}).at("path");
    };
    auto direct = query_path(report, 2);
    assert(direct.at("status") == "found" && direct.at("edges").size() == 1);
    assert(direct.at("edges")[0] == report.at("interproceduralEffects").at("calls")[0]);
    auto multi = query_path(report, 4);
    assert(multi.at("status") == "found" && multi.at("edges").size() == 2);
    assert(multi.at("edges")[0].at("instruction") == 7);
    assert(multi.at("edges")[1].at("instruction") == 12);
    auto same = query_path(report, 1, 0);
    assert(same.at("status") == "found" && same.at("edges").empty());
    assert(query_path(report, 4, 1).at("status") == "unknown");
    assert(query_path(report, 2, 0).at("status") == "unknown");
    assert(query_path(report, 3).at("status") == "unknown");
    assert(query_path(report, 99).at("status") == "unknown");

    auto graph = report;
    graph.erase("interproceduralEffects");
    graph["callGraph"] = {{"edges", Json::array({
        {{"caller", 1}, {"callee", 3}, {"instruction", 30}, {"extra", "first"}},
        {{"caller", 1}, {"callee", 2}, {"instruction", 10}},
        {{"caller", 2}, {"callee", 4}, {"instruction", 20}},
        {{"caller", 3}, {"callee", 4}, {"instruction", 40}},
        {{"caller", 1}, {"callee", 3}, {"instruction", 31}}
    })}};
    auto competing = query_path(graph, 4);
    assert(competing.at("status") == "found" && competing.at("edges").size() == 2);
    assert(competing.at("edges")[0] == graph.at("callGraph").at("edges")[0]);
    assert(competing.at("edges")[1].at("instruction") == 40);
    graph["callGraph"]["edges"].push_back({{"caller", 1}, {"callee", 4}, {"instruction", 50}});
    auto shorter = query_path(graph, 4);
    assert(shorter.at("edges").size() == 1 && shorter.at("edges")[0].at("instruction") == 50);
    graph["callGraph"]["edges"] = Json::array({{{"caller", 1}, {"callee", 2}, {"instruction", 7}}});
    auto disconnected = query_path(graph, 4);
    assert(disconnected.at("status") == "not-reachable-in-reported-edges" && disconnected.at("edges").empty());
    assert(query_path(graph, 4, 0).at("status") == "unknown");
    assert(query_path(graph, 4, 1).at("status") == "not-reachable-in-reported-edges");
    graph["callGraph"]["edges"].push_back({{"caller", 2}, {"instruction", 8}, {"targetKind", "indirect"}});
    assert(query_path(graph, 4).at("status") == "unknown");
    graph["callGraph"]["edges"] = Json::array({{{"caller", 1}, {"callee", 4}}});
    assert(query_path(graph, 4).at("status") == "unknown");
    graph.erase("callGraph");
    assert(query_path(graph, 4).at("status") == "unknown");
    assert(query_path(graph, 1, 0).at("status") == "found");
    graph["functions"].push_back({{"symbol", 4}, {"name", "duplicate"}});
    graph["callGraph"] = {{"edges", Json::array()}};
    assert(query_path(graph, 4).at("status") == "unknown");
    for (const Json& target : Json::array({-1, 1.5, "2", nullptr, true, Json::array()})) {
        invalid = false;
        try { (void)call_graph_query(report, {{"symbol", 1}, {"targetSymbol", target}}); }
        catch (const Error& error) { invalid = error.code == "invalid_call_graph_query"; }
        assert(invalid);
    }
    report["functions"].clear();
    report["interproceduralEffects"]["calls"].clear();
    graph["callGraph"]["edges"].clear();
    assert(result.at("outgoing")[0].at("instruction") == 7);
    assert(multi.at("edges")[1].at("instruction") == 12);
    assert(competing.at("edges")[0].at("extra") == "first");
}
