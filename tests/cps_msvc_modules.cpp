// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_msvc_modules.hpp"
#include "../src/backend_extensions.hpp"
#include "../src/msvc_backend.hpp"
#include "../src/manifest.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class Action> string blocked(Action action) {
    try { action(); }
    catch (const internal::Failure& error) { return error.what(); }
    throw std::runtime_error("expected an unsupported installed module material");
}
Json configuration(const Path& fixtures) {
    return check_manifest(read_manifest(fixtures / "project"), fixtures / "project/cx.toml", false);
}
Json toolchain(const Path& fixtures) { return Json::parse(read(fixtures / "toolchain.json")); }
Json abi() {
    return {{"family", "msvc"}, {"target", "x64"}, {"toolsetVersion", "14.40.33807"},
            {"sdkVersion", "10.0.22621.0"}, {"runtime", "MDd"}, {"configuration", "dev"}, {"standard", 20}};
}
Plan installed_plan(const Path& fixtures) {
    Plan plan; plan.root = fixtures / "project"; plan.target = machine("windows-x64-msvc");
    const auto cfg = configuration(fixtures);
    Node owner{"app", "app", plan.root, false, cfg, {"cps:app:demo"}, {}};
    plan.nodes.emplace(owner.id, owner);
    plan.nodes.emplace("cps:app:demo", cps_dependency_node("cps:app:demo", cfg.at("dependencies").at("demo"),
        plan.root, plan.target, cfg, Options{}));
    return plan;
}
const Json& compile_action(const Json& plan) {
    for (const auto& action : plan.at("actions"))
        if (action.at("kind") == "compile" || action.at("kind") == "syntax-check") return action;
    throw std::runtime_error("missing real compiler action");
}
Json actions_for_materials(const Path& fixtures, const Json& materials) {
    const auto descriptor = toolchain(fixtures);
    auto request = msvc::project_input(fixtures / "project", configuration(fixtures), Options{}, &descriptor).at("modules");
    request["externalModules"] = materials.at("externalModules");
    for (auto& unit : request["units"]) unit["cpsModuleMetadata"] = materials.at("metadataFiles");
    return msvc::module_actions(descriptor, request);
}
void actual_project_build_check_and_compdb(const Path& fixtures) {
    Options options; options.command = "build";
    auto cfg = configuration(fixtures); const auto descriptor = toolchain(fixtures);
    const auto input = msvc::project_input(fixtures / "project", cfg, options, &descriptor);
    require(input.at("target").at("cpsModuleMaterials").size() == 1, "normal project retains declared IFC material provenance");
    require(input.at("modules").at("externalModules").size() == 1, "actual module planner receives the installed provider");
    const auto planned = msvc::make_plan(fixtures / "project", input, false);
    const auto& action = compile_action(planned);
    const auto ifc = u8(fixtures / "installed/lib/cxxmodules/demo.core.ifc");
    const auto metadata = u8(fixtures / "installed/share/DemoModules/modules.json");
    const auto& arguments = action.at("arguments");
    require(std::find(arguments.begin(), arguments.end(), Json("/reference")) != arguments.end() &&
        std::find(arguments.begin(), arguments.end(), Json("demo.core=" + ifc)) != arguments.end(),
        "normal MSVC compiler action receives the actual /reference named IFC argument");
    require(std::find(action.at("inputs").begin(), action.at("inputs").end(), Json(ifc)) != action.at("inputs").end() &&
        std::find(action.at("inputs").begin(), action.at("inputs").end(), Json(metadata)) != action.at("inputs").end(),
        "IFC and its explicit metadata are declared compiler inputs");
    require(action.at("metadata").at("module").at("references").at("demo.core") == ifc, "action describes the installed module reference");
    const auto database = msvc::compilation_database(planned);
    require(database.at("commands").size() == 1, "ordinary module importer has one compilation command");
    const auto& command = database.at("commands").front().at("arguments");
    require(std::find(command.begin(), command.end(), Json("demo.core=" + ifc)) != command.end(),
        "compilation database contains replayable IFC arguments");
    const auto checking = msvc::make_plan(fixtures / "project", input, true);
    require(compile_action(checking).at("kind") == "syntax-check", "check consumes existing IFC without inventing a producer");
    require(std::none_of(checking.at("actions").begin(), checking.at("actions").end(), [](const Json& a) {
        return a.at("kind") == "link" || a.at("kind") == "archive";
    }), "syntax checking does not link the application");
    cfg["native"]["modules"] = false;
    require(blocked([&] { msvc::project_input(fixtures / "project", cfg, options, &descriptor); }).find("native.modules") != string::npos,
        "ordinary non-module compile cannot silently ignore installed module metadata");
}
void identity_and_backend_boundaries(const Path& fixtures) {
    auto plan = installed_plan(fixtures); const auto descriptor = toolchain(fixtures);
    auto& attributes = plan.nodes.at("cps:app:demo").cfg["installedCps"]["selected"][0]["attributes"];
    const auto original = attributes;
    const Json mismatches{{"target", "windows-arm64-msvc"}, {"compiler", "cxc"},
             {"toolset", "14.41"}, {"crt", "MD"}, {"configuration", "Release"}};
    for (const auto& [field, value] : mismatches.items()) {
        attributes = original;
        attributes["cpp_module_metadata"]["identity"][field] = value;
        require(blocked([&] { cps_msvc_module_materials(plan, plan.nodes.at("app"), descriptor, abi()); }).find("incompatible") != string::npos,
            "mismatched target/compiler/toolset/CRT/configuration is rejected by the existing CPS identity model");
    }
    attributes = original;
    for (const auto* backend : {"gnu", "cxc", "msvc"})
        require(blocked([&] { cps_backend_arguments(plan, plan.nodes.at("app"), backend); }).find("installed-IFC adapter") != string::npos,
            "unconnected backends retain explicit unsupported metadata behavior");
    auto different = abi(); different["sdkVersion"] = "other-sdk";
    require(blocked([&] { cps_msvc_module_materials(plan, plan.nodes.at("app"), descriptor, different); }).find("sdkVersion") != string::npos,
        "metadata native ABI must match the actual backend SDK identity");
}
void metadata_failures_and_provider_conflicts(const Path& fixtures) {
    auto plan = installed_plan(fixtures); const auto descriptor = toolchain(fixtures);
    auto& declaration = plan.nodes.at("cps:app:demo").cfg["installedCps"]["selected"][0]["attributes"]["cpp_module_metadata"];
    const auto document = Json::parse(read(fixtures / "installed/share/DemoModules/modules.json"));
    Temp scratch;
    const auto file = scratch.dir / "modules.json";
    declaration["path"] = u8(file);
    auto changed = document; changed["modules"][0]["imports"] = {"base"}; write(file, changed.dump());
    const auto incomplete = cps_msvc_module_materials(plan, plan.nodes.at("app"), descriptor, abi());
    require(blocked([&] { actions_for_materials(fixtures, incomplete); }).find("explicitly selected installed provider for base") != string::npos,
        "a declared transitive import does not trigger implicit module discovery");
    changed = document; changed["modules"][0]["ifc"] = "@prefix@/lib/cxxmodules/missing.ifc"; write(file, changed.dump());
    require(blocked([&] { cps_msvc_module_materials(plan, plan.nodes.at("app"), descriptor, abi()); }).find("absent") != string::npos,
        "missing declared IFC has a material error");
    changed = document; auto duplicate = changed["modules"][0]; duplicate["ifc"] = "@prefix@/lib/cxxmodules/other.ifc";
    changed["modules"].push_back(duplicate); write(file, changed.dump());
    require(blocked([&] { cps_msvc_module_materials(plan, plan.nodes.at("app"), descriptor, abi()); }).find("multiple installed") != string::npos,
        "two distinct installed providers cannot replace each other silently");
    auto cfg = configuration(fixtures); cfg["native"]["sources"].push_back("duplicate.cppm");
    const auto input = msvc::project_input(fixtures / "project", cfg, Options{}, &descriptor);
    require(blocked([&] { msvc::make_plan(fixtures / "project", input, false); }).find("duplicate external") != string::npos,
        "local and installed module providers cannot claim the same logical name");
}
void transitive_ifcs_and_explicit_cross_package_selection(const Path& fixtures) {
    const auto descriptor = toolchain(fixtures);
    auto cfg = configuration(fixtures); cfg["dependencies"]["demo"]["components"] = {"chain"};
    auto input = msvc::project_input(fixtures / "project", cfg, Options{}, &descriptor);
    const auto planned = msvc::make_plan(fixtures / "project", input, false);
    const auto& action = compile_action(planned);
    const Json expected = Strings{"demo.base", "demo.middle", "demo.core"};
    require(action.at("metadata").at("module").at("referenceOrder") == expected,
        "normal product action references the full installed closure in dependency-first order");
    require(action.at("metadata").at("module").at("references").size() == 3 &&
        !action.at("metadata").at("module").at("references").contains("demo.unused"),
        "unrelated installed modules are not added to consumer references");
    const auto modules = msvc::module_actions(descriptor, input.at("modules"));
    const auto order = modules.at("externalOrder").get<Strings>();
    require(std::find(order.begin(), order.end(), "demo.base") < std::find(order.begin(), order.end(), "demo.middle") &&
        std::find(order.begin(), order.end(), "demo.middle") < std::find(order.begin(), order.end(), "demo.core"),
        "external declarations use their actual import graph rather than file or JSON order");
    const auto& arguments = action.at("arguments");
    std::size_t previous = 0;
    for (const auto& [name, filename] : std::vector<std::pair<string,string>>{{"demo.base","base.ifc"}, {"demo.middle","middle.ifc"}, {"demo.core","demo.core.ifc"}}) {
        const auto path_text = u8(fixtures / "installed/lib/cxxmodules" / path(filename));
        const auto position = std::find(arguments.begin(), arguments.end(), Json(name + "=" + path_text));
        require(position != arguments.end() && static_cast<std::size_t>(position - arguments.begin()) > previous,
            "real /reference argv order preserves the installed dependency closure");
        previous = static_cast<std::size_t>(position - arguments.begin());
        require(std::find(action.at("inputs").begin(), action.at("inputs").end(), Json(path_text)) != action.at("inputs").end(),
            "every transitive IFC is an actual compiler input");
    }
    const auto database = msvc::compilation_database(planned);
    require(std::count(database.at("commands")[0].at("arguments").begin(), database.at("commands")[0].at("arguments").end(), Json("/reference")) == 3,
        "compdb preserves all three required references");
    cfg["dependencies"]["demo"] = {{"cps", "CrossModules"}, {"descriptor", "../installed/lib/cps/CrossModules/CrossModules.cps"},
        {"components", {"core"}}, {"configuration", "Debug"}};
    input = msvc::project_input(fixtures / "project", cfg, Options{}, &descriptor);
    const auto cross = msvc::make_plan(fixtures / "project", input, true);
    require(compile_action(cross).at("metadata").at("module").at("referenceOrder") == Json(Strings{"base.core", "demo.core"}),
        "explicit CPS requires closure supplies matching providers from a separate descriptor/package");
    require(compile_action(cross).at("metadata").at("cpsModuleMetadata").size() == 2,
        "cross-package module metadata files remain compiler inputs");
}
void installed_cycles_and_shared_dependencies(const Path& fixtures) {
    auto plan = installed_plan(fixtures); const auto descriptor = toolchain(fixtures);
    auto& declaration = plan.nodes.at("cps:app:demo").cfg["installedCps"]["selected"][0]["attributes"]["cpp_module_metadata"];
    const auto original = Json::parse(read(fixtures / "installed/share/DemoModules/modules-transitive.json"));
    Temp scratch; const auto file = scratch.dir / "modules.json"; declaration["path"] = u8(file);
    auto changed = original;
    changed["modules"][0]["imports"].push_back("demo.base"); write(file, changed.dump());
    auto materials = cps_msvc_module_materials(plan, plan.nodes.at("app"), descriptor, abi());
    const auto diamond = actions_for_materials(fixtures, materials);
    require(compile_action(diamond).at("metadata").at("module").at("referenceOrder") == Json(Strings{"demo.base","demo.middle","demo.core"}),
        "shared transitive providers are referenced once");
    changed = original; changed["modules"][3]["imports"] = {"demo.core"}; write(file, changed.dump());
    materials = cps_msvc_module_materials(plan, plan.nodes.at("app"), descriptor, abi());
    const auto cycle = blocked([&] { actions_for_materials(fixtures, materials); });
    require(cycle.find("import cycle") != string::npos && cycle.find("demo.core") != string::npos && cycle.find("modules.json") != string::npos,
        "installed module cycle has actual names and explicit metadata source");
    changed = original; changed["modules"][0]["imports"] = {":part"}; write(file, changed.dump());
    require(blocked([&] { cps_msvc_module_materials(plan, plan.nodes.at("app"), descriptor, abi()); }).find("partition") != string::npos,
        "unconnected CPS partition semantics remain explicit");
}
void workspace_module_exports_keep_their_installed_closure(const Path& fixtures) {
    const auto descriptor = toolchain(fixtures);
    auto cfg = configuration(fixtures); cfg["dependencies"]["demo"]["components"] = {"chain"};
    auto wrapper_cfg = cfg; wrapper_cfg["native"]["kind"] = "static"; wrapper_cfg["native"]["sources"] = {"wrapper.cppm"};
    const auto wrapper = msvc::project_input(fixtures / "project", wrapper_cfg, Options{}, &descriptor, "wrapper");
    for (const bool direct_cps : {false, true}) {
        auto app_cfg = cfg; app_cfg["native"]["sources"] = {"use-wrapper.cpp"};
        if (!direct_cps) app_cfg["dependencies"] = Json::object();
        const auto app = msvc::project_input(fixtures / "project", app_cfg, Options{}, &descriptor, "app");
        Json packages = Json::array();
        packages.push_back({{"id","wrapper"},{"dependencies",Json::array()}, {"abi",wrapper.at("abi")},
            {"units",wrapper.at("units")},{"modules",wrapper.at("modules")},{"target",wrapper.at("target")}});
        packages.push_back({{"id","app"},{"dependencies",Strings{"wrapper"}}, {"abi",app.at("abi")},
            {"units",app.at("units")},{"modules",app.at("modules")},{"target",app.at("target")}});
        const auto graph = msvc::make_plan(fixtures / "project", {{"descriptor",descriptor},
            {"graph",{{"directory",u8(fixtures/"project")},{"entry","app"},{"packages",packages}}}}, false);
        const Json* consumer = nullptr; std::size_t wrapper_index = 0, app_index = 0;
        for (std::size_t index = 0; index < graph.at("actions").size(); ++index) {
            const auto& action = graph.at("actions")[index]; const auto meta = action.value("metadata",Json::object());
            if (meta.value("moduleName",string{}) == "wrapper") wrapper_index = index;
            if (meta.value("source",string{}).ends_with("use-wrapper.cpp")) { consumer = &action; app_index = index; }
        }
        require(consumer && wrapper_index < app_index, "workspace consumer follows its real local IFC producer action");
        require(consumer->at("metadata").at("module").at("referenceOrder") == Json(Strings{"demo.base","demo.middle","demo.core","wrapper"}),
            "workspace provider carries the installed module closure into the downstream compile action");
        require(consumer->at("metadata").at("cpsModuleMetadata").size() == 1,
            "inherited installed metadata remains an input even without a direct CPS dependency");
    }
}
}
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: cx-cps-msvc-modules-unit FIXTURE_DIRECTORY\n"; return 2; }
    try {
        const auto fixtures = cx::fs::absolute(cx::path(argv[1])).lexically_normal();
        actual_project_build_check_and_compdb(fixtures); identity_and_backend_boundaries(fixtures);
        metadata_failures_and_provider_conflicts(fixtures);
        transitive_ifcs_and_explicit_cross_package_selection(fixtures);
        installed_cycles_and_shared_dependencies(fixtures);
        workspace_module_exports_keep_their_installed_closure(fixtures);
        std::cout << "CPS installed IFC integration units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
