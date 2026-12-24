// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "native_api.hpp"
#include "cx_test_runner.hpp"
#include "compile_device.hpp"
#include "config_patterns.hpp"
#include "native_sources.hpp"
#include "native_workflow.hpp"
#include "msvc_manifest_stages.hpp"
#include "msvc_material.hpp"
#include "msvc_cpp2.hpp"
#include "cps_consumer.hpp"
#include "cps_msvc_modules.hpp"
#include <algorithm>
#include <cctype>
#include <functional>
#include <set>
#include <stdexcept>

namespace cx::msvc {
namespace {
CompileDeviceSelection package_device(const Json& cfg, const Options& options, const string& id) {
    Plan scope;
    scope.target = machine(options.target.empty() ? "windows-x64-msvc" : options.target);
    scope.nodes.emplace(id, Node{id, id, {}, false, cfg, {}, {}});
    return select_compile_device(compile_device_request(scope, options, "msvc"));
}
string component(const string& value, const char* field) {
    if (value.empty() || value == "." || value == ".." ||
        !std::all_of(value.begin(), value.end(), [](unsigned char ch) {
            return std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_';
        })) fail("msvc_identity", string("invalid ") + field + " identity component");
    return value;
}
string absolute(const Path& root, const Json& value) {
    if (!value.is_string()) fail("msvc_project", "a native MSVC path must be a string");
    const auto input = path(value.get<string>());
    return u8((input.is_absolute() ? input : root / input).lexically_normal());
}
void append(Json& destination, const Json& usage, const char* field, const Path& root, bool paths) {
    if (!usage.contains(field)) return;
    if (!usage.at(field).is_array()) fail("msvc_project", string(field) + " must be an array");
    for (const auto& item : usage.at(field)) destination.push_back(paths ? Json(absolute(root, item)) : item);
}
void language_boundary(const Json& cfg, const Options& options, bool cpp2_sources) {
    if (!cfg.contains("native")) fail("msvc_project", "MSVC requires an explicit native source set");
    const auto safety=cfg.value("safety",Json::object()).value("mode",string("strict"));
    if (cpp2_sources) {
        if (!options.safety_mode.empty() && options.safety_mode!="strict")
            fail("msvc_cpp2_safety","an explicit safety override cannot disable or upgrade the Cpp2/MSVC Strict precondition");
        if (safety!="strict") fail("msvc_cpp2_safety","Cpp2/MSVC requires an actual Strict CXC precondition; legacy or verified are not substituted");
        if (cfg.value("cpp",23)!=20 && cfg.value("cpp",23)!=23)
            fail("msvc_cpp2_language","the initial Cpp2/MSVC project supports cpp=20 or cpp=23");
        if (cfg.at("native").value("modules",false) || cfg.at("native").contains("precompile"))
            fail("msvc_cpp2_combination","Cpp2/MSVC modules and precompiled headers are not connected in the initial staged path");
    } else {
        if (options.strict || safety!="legacy")
            fail("msvc_strict", "MSVC cannot enforce CXC Strict for ordinary C/C++; choose an explicitly declared legacy native project");
        if (options.cpp2 || cfg.contains("cppfront")) fail("msvc_cpp2","the Cpp2/MSVC staged entry requires explicit .cpp2 sources");
    }
    if (cfg.value("cpp", 23) > 23) fail("msvc_language", "the MSVC backend does not declare C++26/C++29 support");
    const auto requirements = cfg.value("requires", Json::object());
    if (requirements.value("reflection", false) || requirements.value("contracts", false) ||
        !requirements.value("proposals", Json::array()).empty())
        fail("msvc_language", "this MSVC backend does not provide the declared CXC reflection/contracts/proposals");
    if (options.asan || options.ubsan || options.tsan)
        fail("msvc_capability", "sanitizer options need an explicit MSVC capability profile");
    if (cfg.at("native").contains("generateHeader"))
        fail("msvc_project", "MSVC stdout-header scripts require an explicit native.generators action with declared output; the separate header sandbox is not replaced");
}
}

Json project_input(const Path& root, const Json& cfg, const Options& options,
                   const Json* descriptor, const string& package_id, bool generated_ready, bool defer_modules) {
    if (!cfg.contains("native")) fail("msvc_project", "MSVC requires an explicit native source set");
    const auto device = package_device(cfg, options, package_id);
    auto native = cfg.at("native");
    (void)cx_test_target(native);
    const auto api = native_api_configuration(native);
    expand_native_patterns(native, root);
    const auto sources=native_sources(native,options.release);
    const bool cpp2_sources=std::any_of(sources.begin(),sources.end(),[](const Json& source){
        return path(source.get<string>()).extension()==".cpp2";
    });
    language_boundary(cfg, options, cpp2_sources);
    auto settings = native.value("msvc", Json::object());
    const auto defaults=cfg.value("toolchain",Json::object()).value("msvc",Json::object());
    if(!settings.contains("pch") && defaults.contains("pch")) settings["pch"]=defaults.at("pch");
    const bool incremental = settings.value("incremental", false);
    for (const auto& [dependency, requirement] : cfg.value("dependencies", Json::object()).items()) {
        if (cps::project::is_cps_dependency(requirement)) continue;
        if (requirement == "workspace") continue;
        bool supplied = false;
        for (const auto& material : settings.value("materials", Json::array()))
            if (material.value("name", string{}) == dependency && material.contains("requirement") && material.at("requirement") == requirement) supplied = true;
        if (!supplied) fail("msvc_material", "dependency needs an explicit matching MSVC material: " + dependency);
    }
    const auto request = cfg.value("toolchain", Json::object()).value("msvc", Json::object());
    const Json toolchain = descriptor ? *descriptor : discover(root, request);
    if (toolchain.value("format", string{}) != "cx-msvc-toolchain/1" || toolchain.value("family", string{}) != "msvc")
        fail("msvc_toolchain", "manifest stages require the selected MSVC descriptor");
    if (!options.target.empty()) {
        const auto selected_target = machine(options.target);
        const auto architecture = selected_target.arch == "x86_64" ? string("x64") : selected_target.arch == "aarch64" ? string("arm64") : selected_target.arch;
        if (selected_target.os != "windows" || selected_target.abi != "msvc" || toolchain.at("target") != architecture)
            fail("msvc_target", "the selected Machine differs from the MSVC descriptor architecture");
    }
    for (const char* field : {"host", "target", "toolsetVersion", "sdkVersion"})
        if (request.contains(field) && (!toolchain.contains(field) || request.at(field) != toolchain.at(field)))
            fail("msvc_identity", string("package MSVC ") + field + " differs from the selected toolchain");
    const string runtime = settings.value("runtime", options.release ? string("MD") : string("MDd"));
    if (runtime != "MD" && runtime != "MDd" && runtime != "MT" && runtime != "MTd")
        fail("msvc_identity", "MSVC runtime must be MD, MDd, MT or MTd");
    const string configuration = options.release ? "release" : "dev";
    const auto output_directory = root / ".cx" / "msvc" /
        path(component(toolchain.at("toolsetVersion").get<string>(), "toolset")) /
        path(component(toolchain.at("sdkVersion").get<string>(), "SDK")) /
        path(component(toolchain.at("target").get<string>(), "target")) /
        path(runtime) / path(configuration) / path(component(package_id, "package"));
    const auto kind_value = native.value("kind", string("app"));
    const string kind = kind_value == "test" ? "app" : kind_value;
    if (kind != "app" && kind != "static" && kind != "shared") fail("msvc_project", "MSVC project kinds are app, static, shared and native test executables");
    string output = native.value(options.release ? "outputRelease" : "outputDev", native.value("output", cfg.value("name", string("app"))));
    const string suffix = kind == "static" ? ".lib" : kind == "shared" ? ".dll" : ".exe";
    if (path(output).has_parent_path() || output.empty() || output == "." || output == "..")
        fail("msvc_output", "native.output must name one MSVC artifact file");
    if (path(output).extension().empty()) output += suffix;
    else {
        string actual = u8(path(output).extension());
        std::transform(actual.begin(), actual.end(), actual.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
        if (actual != suffix) fail("msvc_output", "native.output has a foreign or mismatched backend extension");
    }
    Json target{{"kind", kind}, {"output", u8(output_directory / path(output))},
                {"directory", u8(root)}, {"objects", Json::array()},
                {"libraries", Json::array()}, {"libraryDirectories", Json::array()},
                {"debug", !options.release}, {"resources", Json::array()}};
    target["packageMetadata"]={{"node",package_id},{"component",cfg.value("name",package_id)},
        {"package",cfg.value("name",string{})},{"version",cfg.value("version",string{})},
        {"cpp",cfg.value("cpp",23)},{"sourceDirectory",u8(root)},{"sourceKind","workspace"}};
    if (!api.is_null()) {
        target["api"] = api;
        if (native.contains("arguments")) target["arguments"] = native.at("arguments");
    }
    if (kind_value == "test") {
        Json invocation{{"kind", "test"}};
        for (const auto* field : {"label", "arguments", "testRunner", "test-runner", "tests", "timeout", "testComponents", "test-components"})
            if (native.contains(field)) invocation[field] = native.at(field);
        target["cxTest"] = {{"package", package_id}, {"native", invocation}};
        if (cfg.value("selection", Json::object()).contains("tests"))
            target["cxTest"]["selection"] = cfg.at("selection").at("tests");
    }
    const auto common = native.value("common", Json::object());
    const auto mode = native.value(options.release ? "release" : "dev", Json::object());
    const auto target_id = options.target.empty() ? "windows-" + toolchain.at("target").get<string>() + "-msvc" : options.target;
    target["packageMetadata"]["target"]=target_id;
    const auto platform = native.value("target", Json::object()).value(target_id, Json::object()).value("common", Json::object());
    Json units = Json::array();
    std::size_t ordinal = 0;
    for (const auto& entry : sources) {
        const auto source = path(absolute(root, entry));
        const auto extension = u8(source.extension());
        if (extension == ".rc") {
            target["resources"].push_back({{"source", u8(source)},
                {"output", u8(output_directory / ("resource-" + std::to_string(ordinal++) + ".res"))}});
            continue;
        }
        const bool cpp2_source=extension==".cpp2";
        if (cpp2_sources && !cpp2_source)
            fail("msvc_cpp2_combination","the initial Strict Cpp2/MSVC package accepts .cpp2 units and .rc resources; place legacy C/C++ in an explicit legacy dependency: "+u8(source));
        const bool module_extension = extension == ".ixx" || extension == ".cppm" || extension == ".mpp";
        if (module_extension && !native.value("modules", false)) fail("msvc_modules", "module source extensions require native.modules");
        if (!cpp2_source && !module_extension && extension != ".c" && extension != ".C" && extension != ".cc" && extension != ".cpp" && extension != ".cxx" && extension != ".c++" && extension != ".CPP")
            fail(extension == ".cpp2" || extension == ".h2" ? "msvc_cpp2" : "msvc_language", "MSVC source set contains an unsupported translation unit: " + u8(source));
        const bool c = extension == ".c" && !native.value("cxxForC", false);
        const auto stem = "unit-" + std::to_string(ordinal++);
        Json unit{{"source", u8(source)}, {"object", u8(output_directory / (stem + ".obj"))},
                  {"sourceName", entry},
                  {"directory", u8(root)}, {"language", c ? "c" : "c++"},
                  {"standard", c ? native.value("cStandard", 17) : cfg.value("cpp", 23)},
                  {"runtime", runtime}, {"configuration", configuration}, {"debug", !options.release},
                  {"optimization", options.release ? "speed" : "none"},
                  {"exceptions", settings.value("exceptions", string("sc"))}, {"rtti", settings.value("rtti", true)},
                  {"defines", Json::array()}, {"includes", Json::array()}, {"systemIncludes", Json::array()},
                  {"options", Json::array()}};
        Json per_file = native.value("perFile", Json::object()).value(entry.get<string>(), Json::object());
        const auto per_mode = native.value(options.release ? "perFileRelease" : "perFileDev", Json::object()).value(entry.get<string>(), Json::object());
        for (const auto& usage : {native, common, platform, mode, per_file, per_mode}) {
            append(unit["defines"], usage, "defines", root, false);
            append(unit["includes"], usage, "includes", root, true);
            append(unit["systemIncludes"], usage, "systemIncludes", root, true);
            append(unit["options"], usage, "flags", root, false);
        }
        append(unit["options"], settings, "compileOptions", root, false);
        if (cpp2_source) unit["cpp2Frontend"]={{"package",package_id},{"packageRoot",u8(root)},
            {"configuration",cfg},{"outputDirectory",u8(output_directory/"cpp2")}};
        if (!options.release) unit["pdb"] = u8(output_directory / (stem + ".pdb"));
        if (toolchain.value("capabilities", Json::object()).value("sourceDependencies", false))
            unit["dependencyFile"] = u8(output_directory / (stem + ".deps.json"));
        target["objects"].push_back(unit.at("object"));
        units.push_back(std::move(unit));
    }
    for (auto resource : settings.value("resources", Json::array())) {
        resource["source"] = absolute(root, resource.at("source"));
        resource["output"] = resource.contains("output") ? absolute(root, resource.at("output"))
            : u8(output_directory / ("resource-" + std::to_string(ordinal++) + ".res"));
        target["resources"].push_back(std::move(resource));
    }
    for (auto& resource : target["resources"]) {
        if (!resource.contains("includes")) resource["includes"] = Json::array();
        if (!resource.contains("defines")) resource["defines"] = Json::array();
        append(resource["includes"], common, "includes", root, true);
        append(resource["defines"], common, "defines", root, false);
    }
    append(target["libraries"], native, "libraries", root, false);
    append(target["libraries"], settings, "libraries", root, false);
    append(target["libraryDirectories"], native, "libraryDirectories", root, true);
    append(target["libraryDirectories"], settings, "libraryDirectories", root, true);
    for (const char* field : {"exports", "subsystem"}) if (settings.contains(field)) target[field] = settings.at(field);
    if (settings.contains("linkOptions")) target["options"] = settings.at("linkOptions");
    else if (native.contains("link")) target["options"] = native.at("link");
    for (const char* field : {"importLibrary", "definitionFile", "exp", "pdb"}) if (settings.contains(field)) target[field] = absolute(root, settings.at(field));
    if (settings.contains("manifest")) {
        auto manifest = settings.at("manifest");
        if (!manifest.is_object()) fail("msvc_manifest", "native.msvc.manifest must be an object");
        if (manifest.contains("source")) manifest["source"] = absolute(root, manifest.at("source"));
        if (manifest.contains("inputs")) {
            if (!manifest.at("inputs").is_array()) fail("msvc_manifest", "native.msvc.manifest.inputs must be an array");
            for (auto& input : manifest["inputs"]) input = absolute(root, input);
        }
        if (!manifest.contains("generatedFile") && manifest.contains("generated-file")) manifest["generatedFile"] = manifest.at("generated-file");
        if (manifest.contains("generatedFile")) manifest["generatedFile"] = absolute(root, manifest.at("generatedFile"));
        target["manifest"] = std::move(manifest);
    }
    if (settings.contains("runtimeStage") || settings.contains("runtime-stage")) {
        target["runtimeStage"] = settings.contains("runtimeStage") ? settings.at("runtimeStage") : settings.at("runtime-stage");
        if (!target.at("runtimeStage").is_object()) fail("msvc_runtime_stage", "native.msvc.runtime-stage must be an object");
        if (target.at("runtimeStage").contains("directory")) target["runtimeStage"]["directory"] = absolute(root, target["runtimeStage"].at("directory"));
    }
    if (!options.release && kind != "static" && !target.contains("pdb")) target["pdb"] = u8(output_directory / (u8(path(output).stem()) + ".pdb"));
    Json abi{{"family", "msvc"}, {"target", toolchain.at("target")}, {"toolsetVersion", toolchain.at("toolsetVersion")},
             {"sdkVersion", toolchain.at("sdkVersion")}, {"runtime", runtime}, {"configuration", configuration}};
    Json profile = abi; profile["crt"] = runtime;
    target["runtimeFiles"] = Json::array();
    target["runtimeDirectories"] = Json::array();
    for (auto material : settings.value("materials", Json::array())) {
        if (!material.contains("includes")) material["includes"] = Json::array();
        if (!material.contains("libraryDirectories")) material["libraryDirectories"] = Json::array();
        if (material.contains("abi") && !material["abi"].contains("crt") && material["abi"].contains("runtime")) material["abi"]["crt"] = material["abi"]["runtime"];
        Json imported;
        try { imported = material_input(material, profile, root); }
        catch (const std::invalid_argument& error) { fail("msvc_material", error.what()); }
        for (auto& unit : units) for (const auto& include : imported.at("includes")) unit["includes"].push_back(include);
        for (const auto& library : imported.at("linkLibraries")) target["libraries"].push_back(library.at("path"));
        for (const auto& directory : imported.at("libraryDirectories")) target["libraryDirectories"].push_back(directory);
        for (const auto& file : imported.at("runtimeFiles")) {
            target["runtimeFiles"].push_back(file);
            const auto directory = u8(path(file.get<string>()).parent_path());
            if (std::find(target["runtimeDirectories"].begin(), target["runtimeDirectories"].end(), Json(directory)) == target["runtimeDirectories"].end()) target["runtimeDirectories"].push_back(directory);
        }
    }
    Plan cps_plan;
    cps_plan.root = root;
    const auto architecture = toolchain.at("target").get<string>();
    cps_plan.target = machine("windows-" + architecture + "-msvc");
    Node cps_consumer{package_id, package_id, root, false, cfg, {}, {}};
    for (const auto& [dependency, requirement] : cfg.value("dependencies", Json::object()).items()) {
        if (!cps::project::is_cps_dependency(requirement)) continue;
        const auto id = "cps:" + package_id + ":" + dependency;
        cps_plan.nodes.emplace(id, cps_dependency_node(id, requirement, root, cps_plan.target, cfg, options));
        cps_consumer.deps.push_back(id);
    }
    cps_plan.nodes[package_id] = cps_consumer;
    cps_msvc_native_identity(cps_plan,cps_consumer,abi);
    const auto installed = cps_backend_arguments(cps_plan, cps_consumer, "msvc", false, true);
    for (auto& unit : units) for (const auto& value : installed.at("compile")) {
        const auto argument = value.get<string>();
        if (argument.starts_with("/I")) unit["includes"].push_back(argument.substr(2));
        else if (argument.starts_with("/D")) unit["defines"].push_back(argument.substr(2));
        else unit["options"].push_back(argument);
    }
    for (const auto& library : installed.at("link")) target["libraries"].push_back(library);
    for (const auto& file : installed.at("runtimeFiles")) {
        target["runtimeFiles"].push_back(file);
        target["runtimeDirectories"].push_back(u8(path(file.get<string>()).parent_path()));
    }
    target["cpsMaterials"] = installed.at("materials");
    Json generators = Json::object();
    if (const auto* declared = native_generators(native, options.release)) {
        auto specification = *declared;
        for (auto& action : specification.at("actions")) {
            action["id"] = package_id + ":" + action.at("id").get<string>();
            if (action.contains("depends-on") && !action.contains("dependsOn")) action["dependsOn"] = action.at("depends-on");
            if (!action.contains("dependsOn")) action["dependsOn"] = Json::array();
            for (auto& dependency : action["dependsOn"]) dependency = package_id + ":" + dependency.get<string>();
            action.erase("depends-on");
        }
        generators = generator_plan(root, specification);
    }
    const bool pending_generators = !generated_ready && (defer_modules || (generators.contains("actions") && !generators.at("actions").empty()));
    auto staged = manifest_stages(root, units, native, settings, abi, output_directory, cfg.value("cpp", 23), pending_generators, toolchain);
    auto module_abi = abi;
    module_abi["standard"] = staged.contains("modules") ? staged.at("modules").at("standard") : Json(cfg.value("cpp", 23));
    const auto installed_modules = cps_msvc_module_materials(cps_plan, cps_consumer, toolchain, module_abi);
    if (!installed_modules.at("externalModules").empty()) {
        if (!staged.contains("modules"))
            fail("cps", "installed CPS IFC consumption requires native.modules and an explicit C++20-or-newer MSVC profile");
        for (const auto& provider : installed_modules.at("externalModules")) staged["modules"]["externalModules"].push_back(provider);
        for (auto& unit : staged["modules"]["units"]) unit["cpsModuleMetadata"] = installed_modules.at("metadataFiles");
        target["cpsModuleMaterials"] = installed_modules.at("materials");
    }
    Json ordered_objects = Json::array();
    std::set<string> object_names;
    const auto object=[&](const Json& value) {
        if(object_names.insert(value.get<string>()).second) ordered_objects.push_back(value);
    };
    for (const auto& unit : staged.at("units")) if (unit.value("pchCreator", false)) object(unit.at("object"));
    for (const auto& value : staged.value("additionalObjects", Json::array())) object(value);
    for (const auto& value : target.at("objects")) object(value);
    target["objects"] = std::move(ordered_objects);
    target["abi"] = abi;
    target["incremental"] = incremental;
    Json result{{"descriptor", toolchain}, {"units", staged.at("units")}, {"target", target}, {"abi", abi},
                {"outputDirectory", u8(output_directory)}, {"root", u8(root)},
                {"materializations", staged.at("materializations")}, {"deferredModules", staged.value("deferredModules", false)}};
    result["incremental"] = incremental;
    if (device.configured()) result["compileDevice"] = compile_device_data(device);
    if (staged.contains("modules")) result["modules"] = staged.at("modules");
    if (staged.contains("pchGroups")) result["pchGroups"] = staged.at("pchGroups");
    if (generators.contains("actions") && !generators.at("actions").empty()) result["generators"] = generators;
    result["manifestRequest"] = {{"descriptor", toolchain}, {"entry", package_id}, {"entries", Json::array({package_id})},
        {"release", options.release}, {"outputDirectory", u8(output_directory)},
        {"packages", Json::array({{{"id", package_id}, {"configuration", cfg}, {"dependencies", Json::array()}, {"linkDependencies", Json::array()}}})}};
    return result;
}

namespace {
Json compose_manifest_input(const Path& root, const Json& request, const Options& options, bool generated_ready) {
    Options selected = options;
    selected.release = request.value("release", options.release);
    const auto& descriptor = request.at("descriptor");
    std::map<string, Json> declarations;
    for (const auto& declaration : request.at("packages"))
        if (!declarations.emplace(declaration.at("id").get<string>(), declaration).second) fail("msvc_project", "duplicate manifest package id");
    Strings order;
    std::map<string, unsigned char> state;
    auto visit = [&](auto&& self, const string& id) -> void {
        if (!declarations.contains(id)) fail("msvc_project", "missing manifest package " + id);
        if (state[id] == 2) return;
        if (state[id] == 1) fail("msvc_project", "manifest package dependency cycle");
        state[id] = 1;
        for (const auto& dependency : declarations.at(id).at("dependencies")) self(self, dependency.get<string>());
        state[id] = 2; order.push_back(id);
    };
    for (const auto& entry : request.at("entries")) visit(visit, entry.get<string>());
    Plan device_scope;
    device_scope.target = machine(options.target.empty() ? "windows-x64-msvc" : options.target);
    for (const auto& id : order)
        device_scope.nodes.emplace(id, Node{id, id, root, false, declarations.at(id).at("configuration"), {}, {}});
    const auto device = select_compile_device(compile_device_request(device_scope, selected, "msvc"));
    bool pending_generators = false;
    for (const auto& id : order) {
        const auto& native = declarations.at(id).at("configuration").at("native");
        if (const auto* generators = native_generators(native, selected.release))
            pending_generators = pending_generators || !generators->at("actions").empty();
    }
    Json packages = Json::array(), actions = Json::array(), files = Json::array();
    std::map<string, Json> targets;
    Json entry_input;
    std::map<string, Strings> generator_closure;
    bool deferred = false, incremental = false;
    for (const auto& id : order) {
        const auto& declaration = declarations.at(id);
        const auto input = project_input(root, declaration.at("configuration"), selected, &descriptor, id, generated_ready, pending_generators);
        Json package{{"id", id}, {"dependencies", declaration.at("dependencies")},
                     {"linkDependencies", declaration.value("linkDependencies", declaration.at("dependencies"))},
                     {"units", input.at("units")}, {"target", input.at("target")}, {"abi", input.at("abi")}};
        package["incremental"] = input.value("incremental", false);
        incremental = incremental || package.at("incremental").get<bool>();
        if (input.contains("modules")) package["modules"] = input.at("modules");
        packages.push_back(std::move(package));
        targets[id] = input.at("target");
        Strings predecessors;
        for (const auto& dependency : declaration.at("dependencies"))
            for (const auto& action : generator_closure[dependency.get<string>()])
                if (std::find(predecessors.begin(), predecessors.end(), action) == predecessors.end()) predecessors.push_back(action);
        generator_closure[id] = predecessors;
        if (input.contains("generators")) for (auto action : input.at("generators").at("actions")) {
            for (const auto& dependency : predecessors)
                if (std::find(action["dependsOn"].begin(), action["dependsOn"].end(), Json(dependency)) == action["dependsOn"].end()) action["dependsOn"].push_back(dependency);
            generator_closure[id].push_back(action.at("id").get<string>());
            actions.push_back(std::move(action));
        }
        for (const auto& file : input.at("materializations")) files.push_back(file);
        deferred = deferred || input.value("deferredModules", false);
        if (Json(id) == request.at("entry")) entry_input = input;
    }
    if (entry_input.is_null()) fail("msvc_project", "manifest entries omit the selected package");
    Json runtime_directories = Json::array();
    std::set<string> visited_runtime, runtime_paths, runtime_names, runtime_dirs;
    auto runtime = [&](auto&& self, const string& id) -> void {
        if (!visited_runtime.insert(id).second) return;
        const auto& target = targets.at(id);
        Json files = target.value("runtimeFiles", Json::array());
        if (target.at("kind") == "shared") files.push_back(target.at("output"));
        for (const auto& file : files) {
            string full = file.get<string>();
            std::transform(full.begin(), full.end(), full.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            if (!runtime_paths.insert(full).second) continue;
            const auto name = u8(path(full).filename());
            if (!runtime_names.insert(name).second) fail("msvc_material", "ambiguous runtime DLL file name: " + name);
            const auto directory = u8(path(file.get<string>()).parent_path());
            if (runtime_dirs.insert(directory).second) runtime_directories.push_back(directory);
        }
        const auto& declaration = declarations.at(id);
        for (const auto& dependency : declaration.value("linkDependencies", declaration.at("dependencies"))) self(self, dependency.get<string>());
    };
    runtime(runtime, request.at("entry").get<string>());
    entry_input["target"]["runtimeDirectories"] = runtime_directories;
    const auto output = request.value("outputDirectory", u8(path(entry_input.at("outputDirectory").get<string>()).parent_path()/"workspace"));
    Json result{{"descriptor", descriptor}, {"target", entry_input.at("target")}, {"abi", entry_input.at("abi")},
                {"outputDirectory", output}, {"materializations", files}, {"deferredModules", deferred},
                {"incremental", incremental},
                {"graph", {{"format", "cx-msvc-native-project/1"}, {"directory", u8(root)},
                           {"entry", request.at("entry")}, {"entries", request.at("entries")}, {"packages", packages}}}};
    if (device.configured()) result["compileDevice"] = compile_device_data(device);
    if (!actions.empty() && !generated_ready) result["generators"] = generator_plan(root, {{"actions", actions}});
    if (!generated_ready) {
        result["manifestRequest"] = request;
        result["manifestRequest"]["outputDirectory"] = output;
    }
    return result;
}
}
Json rebuild_manifest_input(const Path& root, const Json& request, const Options& options) {
    return compose_manifest_input(root, request, options, true);
}
Json workspace_input(Project& project, const string& selected, const Options& options) {
    const auto platform = machine(options.target.empty() ? "windows-x64-msvc" : options.target);
    if (platform.os != "windows" || platform.abi != "msvc") fail("msvc_target", "an MSVC project requires a Windows MSVC target");
    const auto selected_cfg = project.package(selected, platform, options.cpp, options.experiment, options.features);
    (void)package_device(selected_cfg, options, selected);
    const auto selected_compiler = options.compiler.empty() ? selected_cfg.value("toolchain", Json::object()).value("compiler", string{}) : options.compiler;
    if (selected_compiler != "msvc") fail("msvc_abi", "the selected workspace package must explicitly choose the MSVC backend");
    const string target_arch = platform.arch == "x86_64" ? "x64" : platform.arch == "aarch64" ? "arm64" : platform.arch;
    auto toolchain_request = selected_cfg.value("toolchain", Json::object()).value("msvc", Json::object());
    if (toolchain_request.contains("target") && toolchain_request.at("target") != target_arch) fail("msvc_target", "the project target differs from toolchain.msvc.target");
    toolchain_request["target"] = target_arch;
    const auto descriptor = discover(project.root, toolchain_request);
    Json declarations = Json::array();
    std::map<string, unsigned char> state;
    auto add = [&](auto&& self, const string& id) -> void {
        if (state[id] == 1) fail("msvc_project", "workspace dependency cycle includes " + id);
        if (state[id] == 2) return;
        if (!project.dirs.contains(id)) fail("msvc_project", "workspace package is missing: " + id);
        state[id] = 1;
        auto cfg = project.package(id, platform, options.cpp, options.experiment, options.features);
        const auto compiler = options.compiler.empty() ? cfg.value("toolchain", Json::object()).value("compiler", string{}) : options.compiler;
        if (compiler != "msvc") fail("msvc_abi", "workspace dependencies must use the selected MSVC backend: " + id);
        Json dependencies = Json::array();
        for (const auto& [dependency, requirement] : cfg.value("dependencies", Json::object()).items()) {
            if (cps::project::is_cps_dependency(requirement)) {
                auto& supplied = cfg["dependencies"][dependency];
                for (const char* field : {"descriptor"}) if (supplied.contains(field)) supplied[field] = absolute(project.dirs.at(id), supplied.at(field));
                for (const char* field : {"paths", "prefixes"}) if (supplied.contains(field))
                    for (auto& item : supplied[field]) item = absolute(project.dirs.at(id), item);
                continue;
            }
            if (requirement != "workspace") {
                bool supplied = false;
                for (const auto& material : cfg.at("native").value("msvc", Json::object()).value("materials", Json::array()))
                    if (material.value("name", string{}) == dependency && material.contains("requirement") && material.at("requirement") == requirement) supplied = true;
                if (!supplied) fail("msvc_project", "foreign dependency requires an explicit MSVC material with its declared requirement: " + dependency);
                continue;
            }
            self(self, dependency); dependencies.push_back(dependency);
        }
        Json links = Json::array();
        const auto& native = cfg.at("native");
        const auto only = native.value("orderOnly", Strings{});
        if (native.contains("linkOrder")) for (const auto& dependency : native.at("linkOrder")) links.push_back(dependency);
        else for (const auto& dependency : dependencies)
            if (std::find(only.begin(), only.end(), dependency.get<string>()) == only.end()) links.push_back(dependency);
        declarations.push_back({{"id", id}, {"configuration", cfg}, {"dependencies", dependencies}, {"linkDependencies", links}});
        state[id] = 2;
    };
    add(add, selected);
    Strings entries{selected};
    if (options.workspace) for (const auto& [id, _] : project.dirs) { add(add, id); if (id != selected) entries.push_back(id); }
    Json request{{"descriptor", descriptor}, {"entry", selected}, {"entries", entries}, {"release", options.release}, {"packages", declarations}};
    return compose_manifest_input(project.root, request, options, false);
}
} // namespace cx::msvc
