// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    auto make = [](const char* id, const char* program, Strings outputs, int line) {
        GeneratorAction action;
        action.id = id;
        action.program = program;
        action.outputs = std::move(outputs);
        action.origin = {"CMakeLists.txt", line, 2};
        return action;
    };
    Graph graph;
    graph.generators = {make("alpha", "alpha-tool", {"gen/a", "gen/a-extra"}, 11),
                        make("beta", "beta-tool", {"gen/b"}, 21)};
    const Json command = {{"program", "fixture-replacement"}};
    const auto check = [&](const Graph& specimen, const Json& overrides,
                           const char* first, const char* second) {
        auto result = generated_action_specification(specimen, overrides);
        const auto& actions = result.at("actions");
        assert(actions[0].at("program") == first && actions[1].at("program") == second);
        assert(actions[0].at("id") == specimen.generators[0].id &&
               actions[1].at("id") == specimen.generators[1].id);
        assert(actions[0].at("outputs") == Json(specimen.generators[0].outputs));
    };
    check(graph, Json{{"alpha", command}}, "fixture-replacement", "beta-tool");
    check(graph, Json{{"gen/b", command}}, "alpha-tool", "fixture-replacement");
    check(graph, Json{{"alpha", command}, {"gen/b", Json{{"program", "other-tool"}}}},
          "fixture-replacement", "other-tool");
    auto same_owner = graph;
    same_owner.generators[0].outputs.push_back("alpha");
    check(same_owner, Json{{"alpha", command}}, "fixture-replacement", "beta-tool");

    auto rejects = [&](const Graph& specimen, const Json& overrides, int line, const char* message) {
        bool rejected = false;
        try { (void)generated_action_specification(specimen, overrides); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == line &&
                   diag.at("column") == 2 && diag.at("message") == message);
            rejected = true;
        }
        assert(rejected);
    };
    rejects(graph, Json{{"alpha", command}, {"gen/a", command}}, 11,
            "multiple command overrides for represented action: alpha");
    rejects(graph, Json{{"gen/a", command}, {"gen/a-extra", command}}, 11,
            "multiple command overrides for represented action: alpha");
    auto shared_output = graph;
    shared_output.generators[1].outputs.push_back("gen/a");
    rejects(shared_output, Json{{"gen/a", command}}, 21,
            "ambiguous command override alias: gen/a");
    auto id_collision = graph;
    id_collision.generators[0].outputs.push_back("beta");
    rejects(id_collision, Json{{"beta", command}}, 21,
            "ambiguous command override alias: beta");
    auto duplicate_id = graph;
    duplicate_id.generators[1].id = "alpha";
    rejects(duplicate_id, Json{{"alpha", command}}, 21,
            "ambiguous command override alias: alpha");
    rejects(graph, Json{{"unknown", command}}, 11,
            "command override does not name a represented action: unknown");
    assert(graph.generators[0].program == "alpha-tool" && graph.generators[1].program == "beta-tool");
}
