// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    Graph graph;
    GeneratorAction header;
    header.id = "header";
    header.program = "fixture-tool";
    header.outputs = {"generated/header.hpp", "generated/other.hpp"};
    header.origin = {"CMakeLists.txt", 14, 3};
    graph.generators.push_back(header);
    auto other = header;
    other.id = "other";
    other.outputs = {"other.out"};
    other.origin.line = 28;
    graph.generators.push_back(other);

    const auto check = [&](const Json& overrides) {
        auto result = generated_action_specification(graph, overrides);
        const auto& actions = result.at("actions");
        assert(actions[0].at("id") == "header" && actions[0].at("program") == "replacement");
        assert(actions[0].at("outputs") == Json(header.outputs));
        assert(actions[1] == other.data() && graph.generators[0].data() == header.data());
    };
    check(Json{{"header", {{"program", "replacement"}}}});
    check(Json{{"header", {{"id", "header"}, {"program", "replacement"}}}});
    check(Json{{"generated/header.hpp", {{"id", "header"}, {"program", "replacement"}}}});
    check(Json{{"generated/header.hpp", {{"id", "generated/header.hpp"}, {"program", "replacement"}}}});
    check(Json::array({Json{{"id", "header"}, {"program", "replacement"}}}));
    check(Json{{"actions", Json::array({Json{{"id", "generated/header.hpp"}, {"program", "replacement"}}})}});

    auto rejects = [&](const char* selector, const Json& bad, const char* msg) {
        bool rejected = false;
        try { (void)generated_action_specification(graph, Json{{selector, {{"id", bad}}}}); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 14 &&
                   diag.at("column") == 3 && diag.at("message") == msg);
            rejected = true;
        }
        assert(rejected && graph.generators[0].data() == header.data());
    };
    for (const auto& bad : {Json("other"), Json(""), Json("generated/other.hpp")})
        rejects("generated/header.hpp", bad, "a command override cannot change the represented action id");
    rejects("header", "generated/header.hpp", "a command override cannot change the represented action id");
    for (const auto& bad : {Json(3), Json(nullptr), Json::array()})
        rejects("header", bad, "id override assertion must be a string");
}
