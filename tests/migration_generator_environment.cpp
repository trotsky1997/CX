// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    Graph graph;
    graph.profile = "Debug";
    GeneratorAction action;
    action.id = "header";
    action.program = "local-fixture-tool";
    action.arguments = {"literal"};
    action.inputs = {"input.txt"};
    action.outputs = {"generated/header.hpp"};
    action.origin = {"CMakeLists.txt", 23, 5};
    action.environment = {{"MODE", "debug"}};
    graph.generators.push_back(action);

    auto project = [&](const Json& overrides) {
        const auto plan = generated_action_specification(graph, overrides);
        assert(plan.at("schema") == "cx-generated-plan/1");
        assert(plan.at("actions").size() == 1);
        const auto value = plan.at("actions").at(0);
        assert(value.at("program") == action.program && value.at("id") == action.id);
        assert(value.at("arguments") == Json(action.arguments));
        assert(value.at("inputs") == Json(action.inputs) && value.at("outputs") == Json(action.outputs));
        assert(graph.generators[0].environment == action.environment);
        return value.at("environment");
    };
    assert(project(Json::object()) == Json(action.environment));
    const Json replacement = {{"MODE", "release"}, {"OPTIONAL", ""}};
    assert(project(Json{{"header", {{"environment", replacement}}}}) == replacement);
    assert(project(Json{{"generated/header.hpp", {{"environment", Json::object()}}}}).empty());
    assert(project(Json::array({Json{{"id", "header"}, {"environment", replacement}}})) == replacement);

    auto rejects = [&](const Json& environment) {
        bool rejected = false;
        try {
            (void)generated_action_specification(graph, Json{{"header", {{"environment", environment}}}});
        } catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 23 && diag.at("column") == 5);
            assert(diag.at("message") == "environment override must be an object of explicit strings");
            rejected = true;
        }
        assert(rejected && graph.generators[0].environment == action.environment);
    };
    rejects(nullptr);
    rejects(Json::array());
    rejects("text");
    rejects(Json{{"MODE", 7}});
    rejects(Json{{"MODE", false}});
    rejects(Json{{"MODE", nullptr}});
    rejects(Json{{"MODE", Json::array({"debug"})}});
}
