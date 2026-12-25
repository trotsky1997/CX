// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    Graph graph;
    GeneratorAction action;
    action.id = "schema";
    action.program = "fixture-tool";
    action.outputs = {"generated/header.hpp"};
    action.origin = {"CMakeLists.txt", 14, 3};
    graph.generators.push_back(action);
    Json entry = {{"id", "schema"}, {"program", "replacement"}};
    Json keyed = {{"schema", entry}};
    Json array = Json::array({entry});
    auto check = [&](const Json& overrides, const char* program) {
        auto result = generated_action_specification(graph, overrides);
        assert(result.at("schema") == "cx-generated-plan/1");
        auto& row = result.at("actions").at(0);
        assert(row.at("id") == "schema" && row.at("program") == program);
        assert(row.at("outputs") == Json(action.outputs));
        assert(graph.generators[0].data() == action.data());
    };
    check(keyed, "replacement"); // an unwrapped key named schema remains an ordinary action.
    check(array, "replacement");
    check(Json{{"actions", keyed}}, "replacement");
    check(Json{{"actions", array}}, "replacement");
    check(Json{{"schema", "cx-generated-plan/1"}, {"actions", keyed}}, "replacement");
    check(Json{{"schema", "cx-generated-plan/1"}, {"actions", array}}, "replacement");
    check(Json{{"schema", "cx-generated-plan/1"}, {"actions", Json::array()}}, "fixture-tool");
    auto rejects = [&](const Graph& specimen, const Json& overrides, const char* msg, const char* file) {
        bool rejected = false;
        try { (void)generated_action_specification(specimen, overrides); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == file && diag.at("message") == msg);
            rejected = true;
        }
        assert(rejected);
    };
    const char* unsupported = "unsupported generator command override schema; expected cx-generated-plan/1";
    for (const auto& bad : {Json("cx-generated-plan/2"), Json(""), Json(1), Json(nullptr), Json::object()})
        rejects(graph, Json{{"schema", bad}, {"actions", array}}, unsupported, "CMakeLists.txt");
    rejects(Graph{}, Json{{"schema", "v2"}, {"actions", Json::array()}}, unsupported, "generator-actions");
    for (const auto& invalid : {Json(nullptr), Json("bad"), Json(12)})
        rejects(graph, Json{{"schema", "cx-generated-plan/1"}, {"actions", invalid}},
                "actions must be an array or a keyed object", "CMakeLists.txt");
}
