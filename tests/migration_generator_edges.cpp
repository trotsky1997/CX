// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    Graph graph;
    GeneratorAction action;
    action.id = "header";
    action.program = "fixture-tool";
    action.inputs = {"seed.txt", "generated/seed.hpp"};
    action.outputs = {"generated/header.hpp"};
    action.depends_on = {"seed"};
    action.order_only = {"prepare"};
    action.origin = {"CMakeLists.txt", 19, 4};
    graph.generators.push_back(action);
    const auto original = graph.generators[0].data();

    auto check = [&](const Graph& input, const Json& replacement) {
        const auto actual = generated_action_specification(input, Json{{"header", replacement}});
        const auto before = input.generators[0].data();
        const auto& row = actual.at("actions").at(0);
        for (const auto* field : {"inputs", "outputs", "dependsOn", "orderOnly"})
            assert(row.value(field, Json::array()) == before.value(field, Json::array()));
        assert(row.at("program") == "replacement-tool");
    };
    check(graph, Json{{"program", "replacement-tool"}});
    const Json matching = {
        {"program", "replacement-tool"},
        {"inputs", action.inputs}, {"outputs", action.outputs},
        {"dependsOn", action.depends_on}, {"orderOnly", action.order_only},
    };
    check(graph, matching);
    auto no_order = graph;
    no_order.generators[0].order_only.clear();
    check(no_order, Json{{"program", "replacement-tool"}, {"orderOnly", Json::array()}});

    auto rejects = [&](const Graph& input, const char* field, const Json& altered) {
        bool failed = false;
        try {
            (void)generated_action_specification(input, Json{{"header", {{field, altered}}}});
        } catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 19 && diag.at("column") == 4);
            assert(diag.at("message") == string("a command override cannot change the represented ") + field);
            failed = true;
        }
        assert(failed);
    };
    rejects(graph, "outputs", Json::array({"generated/other.hpp"}));
    rejects(graph, "inputs", Json::array({"generated/seed.hpp", "seed.txt"}));
    rejects(graph, "inputs", Json::array({"seed.txt"}));
    rejects(graph, "inputs", "seed.txt");
    rejects(graph, "dependsOn", Json::array());
    rejects(graph, "dependsOn", Json::array({"other"}));
    rejects(graph, "orderOnly", Json::array());
    rejects(graph, "orderOnly", nullptr);
    rejects(no_order, "orderOnly", Json::array({"extra"}));
    assert(graph.generators[0].data() == original);
}
