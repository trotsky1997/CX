// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    Graph disabled;
    GeneratorAction action;
    action.id = "header";
    action.program = "fixture-tool";
    action.outputs = {"generated/header.hpp"};
    action.origin = {"CMakeLists.txt", 16, 4};
    disabled.generators.push_back(action);
    auto enabled = disabled;
    enabled.generators[0].always = true;
    enabled.generators[0].restat = true;

    auto check = [&](const Graph& graph, const Json& replacement) {
        const auto before = graph.generators[0].data();
        const auto plan = generated_action_specification(graph, Json{{"header", replacement}});
        const auto& row = plan.at("actions").at(0);
        assert(row.at("always") == before.at("always"));
        assert(row.contains("restat") == before.contains("restat"));
        assert(row.value("restat", false) == before.value("restat", false));
        assert(row.at("program") == "replacement-tool");
        assert(graph.generators[0].data() == before);
    };
    check(disabled, Json{{"program", "replacement-tool"}});
    check(enabled, Json{{"program", "replacement-tool"}});
    check(disabled, Json{{"program", "replacement-tool"}, {"always", false}, {"restat", false}});
    check(enabled, Json{{"program", "replacement-tool"}, {"always", true}, {"restat", true}});

    auto rejects = [&](const Graph& graph, const char* field, const Json& changed, const string& message) {
        bool rejected = false;
        try { (void)generated_action_specification(graph, Json{{"header", {{field, changed}}}}); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 16 && diag.at("column") == 4);
            assert(diag.at("message") == message);
            rejected = true;
        }
        assert(rejected);
    };
    for (const auto* field : {"always", "restat"}) {
        const auto mismatch = string("a command override cannot change the represented ") + field;
        rejects(disabled, field, true, mismatch);
        rejects(enabled, field, false, mismatch);
        const auto wrong = string(field) + " override assertion must be boolean";
        rejects(disabled, field, 0, wrong);
        rejects(disabled, field, "false", wrong);
        rejects(disabled, field, nullptr, wrong);
    }
}
