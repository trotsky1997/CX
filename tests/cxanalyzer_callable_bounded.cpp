// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/callable_signature.hpp>
#include <cx/analyzer/type_graph.hpp>
#include <cassert>
using namespace cx::analyzer;
int main() {
    const Json report{
        {"format", "cxc.editor-facts.v1"},
        {"types", Json::array({
            {{"id", 1}, {"kind", 0}},
            {{"id", 2}, {"kind", 0}},
            {{"id", 3}, {"kind", 10}, {"element", 1}, {"parameters", Json::array({2})}},
            {{"id", 4}, {"kind", 10}, {"element", 99}, {"parameters", Json::array({1})}}
        })}
    };
    const auto query = [&](int id, std::size_t max_nodes) {
        const auto graph = type_graph(report, id, max_nodes);
        Json rows = Json::array();
        for (const auto& node : graph.at("nodes")) rows.push_back(node.at("record"));
        return callable_signature(id, rows, graph.at("truncated").get<bool>());
    };
    const auto exact = query(3, 3);
    assert(exact.at("status") == "available");
    assert(exact.at("returnType").at("status") == "resolved");
    assert(exact.at("parameters").at(0).at("status") == "resolved");
    const auto no_parameter = query(3, 2);
    assert(no_parameter.at("status") == "limited");
    assert(no_parameter.at("reason") == "function-types-outside-graph");
    assert(no_parameter.at("returnType").at("status") == "resolved");
    assert(no_parameter.at("parameters").at(0).at("status") == "limited");
    assert(no_parameter.at("parameters").at(0).at("reason") == "type-record-outside-graph");
    assert(no_parameter.at("parameters").at(0).at("typeId") == 2);
    const auto no_return = query(3, 1);
    assert(no_return.at("status") == "limited");
    assert(no_return.at("returnType").at("status") == "limited");
    assert(no_return.at("returnType").at("typeId") == 1);
    const auto absent = query(4, 3);
    assert(absent.at("graphTruncated") == false);
    assert(absent.at("status") == "unresolved");
    assert(absent.at("returnType").at("reason") == "type-record-unavailable");
}
