// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>

using namespace cx;
using namespace cx::migration;
int main() {
    Graph graph;
    GeneratorAction action;
    action.id = "header";
    action.program = "original-fixture-tool";
    action.arguments = {"original"};
    action.inputs = {"input.txt"};
    action.outputs = {"generated/header.hpp"};
    action.origin = {"CMakeLists.txt", 12, 3};
    graph.generators.push_back(action);

    auto check = [&](const Json& replacement, const char* program, const Json& arguments) {
        const auto plan = generated_action_specification(graph, Json{{"header", replacement}});
        const auto& row = plan.at("actions").at(0);
        assert(row.at("program") == program && row.at("arguments") == arguments);
        assert(row.at("inputs") == Json(action.inputs) && row.at("outputs") == Json(action.outputs));
        assert(graph.generators[0].program == action.program && graph.generators[0].arguments == action.arguments);
    };
    check(Json::object(), "original-fixture-tool", Json::array({"original"}));
    check(Json{{"program", "replacement-tool"}}, "replacement-tool", Json::array({"original"}));
    check(Json{{"arguments", Json::array({"", "argument"})}}, "original-fixture-tool",
          Json::array({"", "argument"}));
    check(Json{{"arguments", Json::array()}}, "original-fixture-tool", Json::array());
    check(Json{{"program", "replacement-tool"}, {"arguments", Json::array({"", "literal"})}},
          "replacement-tool", Json::array({"", "literal"}));
    check(Json{{"argv", Json::array({"argv-tool", "", "literal"})}}, "argv-tool",
          Json::array({"", "literal"}));
    check(Json{{"argv", Json::array({"argv-tool"})}}, "argv-tool", Json::array());

    auto rejects = [&](const Json& replacement, const char* message) {
        bool rejected = false;
        try { (void)generated_action_specification(graph, Json{{"header", replacement}}); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-generator");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 12 && diag.at("column") == 3);
            assert(diag.at("message") == message);
            rejected = true;
        }
        assert(rejected && graph.generators[0].program == action.program);
    };
    const char* conflict = "argv cannot be combined with program or arguments";
    const char* argv_error = "argv requires a nonempty executable and explicit string arguments";
    rejects(Json{{"argv", Json::array({"tool"})}, {"program", "other"}}, conflict);
    rejects(Json{{"argv", Json::array({"tool"})}, {"arguments", Json::array()}}, conflict);
    rejects(Json{{"program", ""}}, "program override must name a nonempty executable");
    rejects(Json{{"program", false}}, "program must be an explicit string");
    rejects(Json{{"argv", Json::array({"", "arg"})}}, argv_error);
    rejects(Json{{"argv", Json::array()}}, argv_error);
    rejects(Json{{"argv", Json::array({"tool", false})}}, argv_error);
    rejects(Json{{"argv", "tool"}}, argv_error);
    rejects(Json{{"arguments", Json::array({false})}}, "arguments must contain explicit strings");
    rejects(Json{{"arguments", "arg"}}, "arguments must contain explicit strings");
}
