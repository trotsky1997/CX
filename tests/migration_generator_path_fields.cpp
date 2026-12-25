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
    action.outputs = {"generated/header.hpp"};
    action.origin = {"CMakeLists.txt", 14, 3};
    action.directory = "src";
    action.depfile = "gen/header.d";
    graph.generators.push_back(action);
    auto no_depfile = graph;
    no_depfile.generators[0].depfile.clear();

    auto check = [&](const Graph& specimen, const Json& replacement,
                     const char* dir, const char* depfile) {
        const auto original = specimen.generators[0].data();
        const auto projected = generated_action_specification(specimen, Json{{"header", replacement}});
        const auto& row = projected.at("actions").at(0);
        assert(row.at("directory") == dir && row.at("program") == action.program);
        if (depfile) assert(row.at("depfile") == depfile);
        else assert(!row.contains("depfile"));
        assert(row.at("outputs") == Json(action.outputs));
        assert(specimen.generators[0].data() == original);
    };
    check(graph, Json::object(), "src", "gen/header.d");
    check(graph, Json{{"directory", "."}}, ".", "gen/header.d");
    check(graph, Json{{"depfile", "gen/new.d"}}, "src", "gen/new.d");
    check(no_depfile, Json::object(), "src", nullptr);
    check(no_depfile, Json{{"directory", "other"}, {"depfile", "new.d"}}, "other", "new.d");

    auto rejects = [&](const Graph& specimen, const char* field, const Json& bad, const string& message) {
        const auto original = specimen.generators[0].data();
        bool rejected = false;
        try { (void)generated_action_specification(specimen, Json{{"header", {{field, bad}}}}); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 14 && diag.at("column") == 3);
            assert(diag.at("message") == message);
            rejected = true;
        }
        assert(rejected && specimen.generators[0].data() == original);
    };
    for (const auto* field : {"directory", "depfile"}) {
        rejects(graph, field, "", string(field) + " override must name a nonempty path");
        rejects(graph, field, nullptr, string(field) + " must be an explicit string");
        rejects(graph, field, 12, string(field) + " must be an explicit string");
    }
    rejects(no_depfile, "depfile", "", "depfile override must name a nonempty path");
    rejects(graph, "program", "", "program override must name a nonempty executable");
}
