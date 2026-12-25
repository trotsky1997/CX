// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    Graph graph;
    GeneratorAction action;
    action.id = "fixture";
    action.program = "fixture-tool";
    action.outputs = {"generated/header.hpp"};
    action.origin = {"CMakeLists.txt", 22, 7};
    graph.generators.push_back(action);
    const auto represented = action.origin.data();
    auto check = [&](const Json& replacement) {
        auto plan = generated_action_specification(graph, Json{{"fixture", replacement}});
        const auto& result = plan.at("actions").at(0);
        assert(result.at("origin") == represented && result.at("program") == "replacement-tool");
        assert(graph.generators[0].origin.data() == represented);
    };
    check(Json{{"program", "replacement-tool"}});
    check(Json{{"program", "replacement-tool"}, {"origin", represented}});

    auto rejects = [&](const Json& origin, const char* message) {
        bool rejected = false;
        try { (void)generated_action_specification(graph, Json{{"fixture", {{"origin", origin}}}}); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 22 && diag.at("column") == 7);
            assert(diag.at("message") == message);
            rejected = true;
        }
        assert(rejected && graph.generators[0].origin.data() == represented);
    };
    const char* mismatch = "a command override cannot change the represented origin";
    const char* invalid = "origin override assertion must be a source location";
    auto altered = represented;
    altered["file"] = "another.cmake"; rejects(altered, mismatch);
    altered = represented; altered["line"] = 23; rejects(altered, mismatch);
    altered = represented; altered["column"] = 8; rejects(altered, mismatch);
    altered = represented; altered["extra"] = "note"; rejects(altered, mismatch);
    altered = represented; altered.erase("column"); rejects(altered, invalid);
    altered = represented; altered["file"] = 7; rejects(altered, invalid);
    altered = represented; altered["line"] = 22.0; rejects(altered, invalid);
    altered = represented; altered["column"] = "7"; rejects(altered, invalid);
    rejects(nullptr, invalid);
}
