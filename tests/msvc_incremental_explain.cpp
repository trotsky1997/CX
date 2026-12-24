// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "msvc_incremental_explain.hpp"
#include "msvc_dependency_integration.hpp"
#include "msvc_config_material_roles.hpp"
#include <algorithm>
#include <cassert>
#include <set>

using namespace cx;
using namespace cx::msvc;
namespace {
bool reason(const MaterialIncrementalDecision& value, const string& name) {
    return std::find(value.decision.reasons.begin(), value.decision.reasons.end(), name) != value.decision.reasons.end();
}
ActionObservation observation(const Json& action, const Strings& discovered = {}) {
    ActionObservation result;
    const auto abi = action.at("metadata").at("abi");
    result.toolset = abi.at("toolsetVersion"); result.sdk = abi.at("sdkVersion");
    result.target = abi.at("target"); result.configuration = abi.at("configuration"); result.runtime = abi.at("runtime");
    result.argv = action.at("arguments").get<Strings>();
    result.argv.insert(result.argv.begin(), action.at("program").get<string>());
    result.environment = action.at("environment").get<std::map<string,string>>();
    result.sources = {action.at("metadata").at("source").get<string>()};
    std::set<string> files{action.at("program").get<string>()};
    for (const auto& file : action.at("inputs")) files.insert(file.get<string>());
    files.insert(discovered.begin(), discovered.end());
    for (const auto& file : files) result.inputs.push_back({file, true, 40, 100});
    for (const auto& file : action.at("outputs")) result.outputs.push_back({file.get<string>(), true, 80, 200});
    return result;
}
Json executed(const Json& action, std::size_t index, const string& state = "reused") {
    return {{"actionIndex", index}, {"kind", action.at("kind")}, {"outputs", action.at("outputs")},
        {"package", action.at("metadata").value("package", string{})}, {"execution", state}, {"status", 0}};
}
bool file_role(const Json& explanation, const string& file, const string& role) {
    for (const auto& item : explanation.at("files"))
        if (item.at("path") == file && std::find(item.at("roles").begin(), item.at("roles").end(), Json(role)) != item.at("roles").end())
            return true;
    return false;
}
}
int main() {
    // All observations are supplied records. No source, SDK, PCH, IFC or tool
    // files are opened and no compiler action is run by this unit.
    const auto root = fs::absolute(path("incremental-material-project")).lexically_normal();
    Json descriptor{{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"host", "x64"}, {"target", "x64"},
        {"toolsetVersion", "14.40"}, {"sdkVersion", "10.0"}, {"tools", {{"cl", u8(root/"cl.exe")}}},
        {"environment", {{"BUILD_PRIVATE", "keep-this-value-out-of-explanations"}}},
        {"capabilities", {{"sourceDependencies", true}}}};
    const auto unit = [&](string source, string object, string dependency) {
        return Json{{"directory", u8(root)}, {"source", source}, {"object", object},
            {"dependencyFile", dependency}, {"standard", 20}, {"runtime", "MDd"}, {"configuration", "dev"}};
    };
    auto creator = unit("prefix.cpp", "out/prefix.obj", "out/prefix.json");
    creator["pch"] = {{"mode", "create"}, {"header", "prefix.hpp"}, {"output", "out/shared.pch"}};
    auto consumer = unit("use.cpp", "out/use.obj", "out/use.json");
    consumer["pch"] = {{"mode", "use"}, {"header", "prefix.hpp"}, {"output", "out/shared.pch"}};
    auto interface_unit = unit("core.ixx", "out/core.obj", "out/core.json");
    interface_unit["module"] = {{"interface", true}, {"name", "Core"}, {"ifc", "out/core.ifc"}};
    auto importer = unit("import.cpp", "out/import.obj", "out/import.json");
    importer["module"] = {{"interface", false}, {"references", {{"Core", "out/core.ifc"}}}};
    Json input{{"descriptor", descriptor}, {"outputDirectory", u8(root/"out/actions")},
        {"units", Json::array({creator, consumer, interface_unit, importer})}};
    const auto plan = make_plan(root, input);
    const auto header = u8(root/"include/only-reported.hpp");
    const auto prior = observation(plan.at("actions")[1], {header});
    const auto bindings = action_dependency_context(plan, plan.at("actions")[1], prior);
    const Json source_document{{"Version", "1.2"}, {"Data", {{"Source", "use.cpp"}, {"Includes", Strings{"include/only-reported.hpp"}}}}};
    const auto dependency = dependency_context_report(source_document, bindings);
    Json state{{"materialContext", action_material_context(plan, 1)}, {"dependencyIdentities", bindings.identities},
        {"dependencyContext", dependency}, {"completeDependencies", true}};
    Json preceding = Json::array({executed(plan.at("actions")[0], 0)});
    const auto reused = incremental_material_decision(plan, 1, prior, prior, state, preceding);
    assert(!reused.decision.rebuild && reused.explanation.at("decision") == "reuse");
    assert(reused.explanation.at("files").empty() && reused.explanation.at("producers")[0].at("execution") == "reused");
    preceding[0]["execution"] = "completed";
    const auto producer = incremental_material_decision(plan, 1, prior, prior, state, preceding);
    assert(reason(producer, "producer_rebuilt") && producer.explanation.at("files").empty());
    assert(producer.explanation.at("producers")[0].at("path") == u8(root/"out/shared.pch"));
    preceding[0]["execution"] = "reused";

    auto missing = prior;
    for (auto& file : missing.inputs) if (file.path == u8(root/"out/shared.pch")) file.exists = false;
    const auto absent = incremental_material_decision(plan, 1, prior, missing, state, preceding);
    assert(reason(absent, "input_missing") && file_role(absent.explanation, u8(root/"out/shared.pch"), "pch"));
    auto changed = prior;
    for (auto& file : changed.inputs) if (file.path == header) ++file.size;
    const auto header_changed = incremental_material_decision(plan, 1, prior, changed, state, preceding);
    assert(reason(header_changed, "input_size_changed"));
    assert(file_role(header_changed.explanation, header, "compiler-discovered-header"));
    assert(header_changed.explanation.at("dependencyFile") == u8(root/"out/use.json"));
    auto environment = prior; environment.environment["BUILD_PRIVATE"] = "new-private-value";
    const auto env_change = incremental_material_decision(plan, 1, prior, environment, state, preceding);
    assert(reason(env_change, "options_changed") && env_change.explanation.at("environmentKeysChanged") == Strings{"BUILD_PRIVATE"});
    assert(env_change.explanation.dump().find("new-private-value") == string::npos);
    assert(env_change.explanation.dump().find("keep-this-value-out-of-explanations") == string::npos);
    auto old_caller = state; old_caller.erase("materialContext");
    assert(reason(incremental_material_decision(plan, 1, prior, prior, old_caller, preceding), "material_context_unavailable"));
    assert(!compare(prior, prior).rebuild); // Existing pure API keeps its contract.
    assert(reason(incremental_material_decision(plan, 1, prior, prior, state, preceding, true), "forced"));

    auto release_input = input;
    for (auto& selected : release_input["units"]) { selected["configuration"] = "release"; selected["runtime"] = "MD"; }
    const auto release_plan = make_plan(root, release_input);
    const auto release_observation = observation(release_plan.at("actions")[1], {header});
    const auto configured = incremental_material_decision(release_plan, 1, prior, release_observation, state, Json::array());
    assert(reason(configured, "configuration_changed") && reason(configured, "material_context_changed"));
    bool runtime = false, configuration = false;
    for (const auto& item : configured.explanation.at("identityChanges")) {
        if (item.at("field") == "runtime") runtime = item.at("previous") == "MDd" && item.at("current") == "MD";
        if (item.at("field") == "configuration") configuration = item.at("previous") == "dev" && item.at("current") == "release";
    }
    assert(runtime && configuration);

    // A real parsed compiler import may omit BMI while the actual scheduled
    // /reference binding supplies its unambiguous IFC. The normal persisted
    // dependency list includes that bound path and remains complete.
    const auto module_observation = observation(plan.at("actions")[3], {header});
    const auto module_bindings = action_dependency_context(plan, plan.at("actions")[3], module_observation);
    const Json module_document{{"Version", "1.2"}, {"Data", {{"Source", "import.cpp"},
        {"Includes", Strings{"include/only-reported.hpp"}},
        {"ImportedModules", Json::array({{{"Name", "Core"}}})}}}};
    const auto module_context = dependency_context_report(module_document, module_bindings);
    assert(module_context.at("complete") == true && module_context.at("ifcs")[0].at("path") == u8(root/"out/core.ifc"));
    Json normalized{{"includes", Strings{header}}, {"modules", Json::array({{{"name", "Core"}, {"bmi", ""}}})},
        {"headerUnits", Json::array()}, {"unsupportedFields", Json::object()}};
    const auto dependencies = incremental_dependency_inputs(normalized, module_context);
    assert(std::find(dependencies.begin(), dependencies.end(), u8(root/"out/core.ifc")) != dependencies.end());
    assert(incremental_dependency_complete(normalized, module_context));
    assert(!incremental_dependency_complete(normalized));
    auto unresolved = module_context; unresolved["complete"] = false;
    assert(!incremental_dependency_complete(normalized, unresolved));
    auto unsupported = normalized; unsupported["unsupportedFields"] = {{"UnknownCompilerField", true}};
    assert(!incremental_dependency_complete(unsupported, module_context));
    Json module_state{{"materialContext", action_material_context(plan, 3)}, {"dependencyIdentities", module_bindings.identities},
        {"dependencyContext", module_context}, {"completeDependencies", true}};
    Json module_preceding = Json::array();
    for (std::size_t i = 0; i < 3; ++i) module_preceding.push_back(executed(plan.at("actions")[i], i));
    assert(!incremental_material_decision(plan, 3, module_observation, module_observation, module_state, module_preceding).decision.rebuild);
    module_preceding[2]["execution"] = "completed";
    const auto rebuilt_ifc = incremental_material_decision(plan, 3, module_observation, module_observation, module_state, module_preceding);
    assert(reason(rebuilt_ifc, "producer_rebuilt"));
    bool has_ifc = false;
    for (const auto& item : rebuilt_ifc.explanation.at("producers"))
        if (item.at("path") == u8(root/"out/core.ifc")) has_ifc = true;
    assert(has_ifc);
}
