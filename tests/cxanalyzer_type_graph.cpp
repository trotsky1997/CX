// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/type_graph.hpp>
#include <cassert>
#include <stdexcept>

using namespace cx::analyzer;

int main() {
    Json report{{"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"},
        {"types", Json::array({
            {{"id", 1}, {"kind", "function"}, {"cppSpelling", "int *(const int&, ...)"},
             {"element", 2}, {"parameters", Json::array({3, 4, 99})}, {"variadic", true}},
            {{"id", 2}, {"kind", "pointer"}, {"element", 5}, {"cppSpelling", "int *"}},
            {{"id", 3}, {"kind", "reference"}, {"element", 5}, {"ref", "lvalue"}, {"cv", "const"}},
            {{"id", 4}, {"kind", "pointer"}, {"element", 4}, {"cppSpelling", "recursive"}},
            {{"id", 5}, {"kind", "integer"}, {"cppSpelling", "int"}},
            {{"id", 6}, {"kind", "integer"}, {"cppSpelling", "int"}}
        })}};
    auto graph = type_graph(report, 1, 20);
    assert(graph.at("unit") == "unit-a");
    assert(graph.at("status") == "available");
    assert(graph.at("nodes").size() == 5);
    assert(graph.at("nodes")[0].at("record").at("variadic") == true);
    const auto& edges = graph.at("nodes")[0].at("edges");
    assert(edges.size() == 4 && edges[0].at("target") == 2);
    assert(edges[1].at("field") == "parameters" && edges[1].at("position") == 0);
    assert(edges[3].at("target") == 99 && edges[3].at("status") == "unknown");
    assert(graph.at("nodes")[3].at("record").at("ref") == "lvalue");
    assert(graph.at("nodes")[3].at("edges")[0].at("status") == "resolved");
    assert(graph.at("nodes")[4].at("edges")[0].at("status") == "cycle");
    report["types"][0]["cppSpelling"] = "changed";
    assert(graph.at("nodes")[0].at("record").at("cppSpelling") == "int *(const int&, ...)");

    auto bounded = type_graph(report, 1, 2);
    assert(bounded.at("truncated") == true && bounded.at("nodes").size() == 2);
    assert(bounded.at("nodes")[1].at("edges")[0].at("status") == "bounded");
    assert(type_graph(report, 1, 0).at("status") == "truncated");
    assert(type_graph(report, 99, 10).at("status") == "unknown-root");
    assert(type_graph(report, 6, 10).at("nodes")[0].at("id") == 6);
    report["unit"] = "unit-b";
    report["types"][4]["cppSpelling"] = "long";
    auto other = type_graph(report, 5, 1);
    assert(other.at("unit") == "unit-b" && other.at("nodes")[0].at("record").at("cppSpelling") == "long");
    assert(graph.at("unit") == "unit-a");

    Json cycle{{"format", "cxc.editor-facts.v1"}, {"types", Json::array({
        {{"id", 10}, {"element", 11}}, {{"id", 11}, {"element", 10}}
    })}};
    const auto loop = type_graph(cycle, 10, 2);
    assert(loop.at("nodes")[1].at("edges")[0].at("status") == "cycle");
    cycle["types"].push_back({{"id", 10}});
    bool duplicate = false;
    try { (void)type_graph(cycle, 10, 3); }
    catch (const std::invalid_argument&) { duplicate = true; }
    assert(duplicate);

    Json aliases{{"format", "cxc.editor-facts.v1"}, {"types", Json::array({
        {{"id", 1}, {"alias", "1"}, {"aliasOf", 2}, {"underlying", 0}, {"underlyingType", 99}},
        {{"id", "1"}, {"qualified", {{"typeId", 3}}}},
        {{"id", 2}, {"unqualified", 3}},
        {{"id", 3}, {"pointee", 1}}
    })}};
    const auto alias_graph = type_graph(aliases, 1, 4);
    assert(alias_graph.at("status") == "available");
    assert(alias_graph.at("nodes").size() == 4);
    const auto& alias_edges = alias_graph.at("nodes")[0].at("edges");
    assert(alias_edges.size() == 3);
    assert(alias_edges[0].at("field") == "alias" && alias_edges[0].at("target") == "1");
    assert(alias_edges[1].at("field") == "aliasOf" && alias_edges[1].at("target") == 2);
    assert(alias_edges[2].at("field") == "underlyingType" && alias_edges[2].at("status") == "unknown");
    assert(alias_graph.at("nodes")[1].at("edges")[0].at("field") == "qualified");
    assert(alias_graph.at("nodes")[2].at("edges")[0].at("field") == "pointee");
    assert(alias_graph.at("nodes")[2].at("edges")[0].at("status") == "cycle");
    assert(alias_graph.at("nodes")[3].at("edges")[0].at("field") == "unqualified");
    assert(alias_graph.at("nodes")[3].at("edges")[0].at("status") == "resolved");
    assert(type_graph(aliases, 1, 1).at("nodes")[0].at("edges")[0].at("status") == "bounded");
    aliases["types"].push_back({{"id", 0}});
    const auto zero_graph = type_graph(aliases, 1, 5);
    assert(zero_graph.at("nodes")[0].at("edges")[2].at("field") == "underlying");
    assert(zero_graph.at("nodes")[0].at("edges")[2].at("target") == 0);
    assert(zero_graph.at("nodes").size() == 5);
}
