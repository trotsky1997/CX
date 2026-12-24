// SPDX-License-Identifier: Apache-2.0
#include "backend_extensions.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace cx::msvc {
namespace {

[[noreturn]] void graph_error(const std::string& message) {
  cx::fail("native-graph-invalid", message);
}

const Json& required_member(const Json& object, const char* key,
                            const std::string& context) {
  if (!object.is_object() || !object.contains(key))
    graph_error(context + " is missing required field '" + key + "'");
  return object.at(key);
}

std::string required_string(const Json& object, const char* key,
                            const std::string& context) {
  const Json& value = required_member(object, key, context);
  if (!value.is_string())
    graph_error(context + " field '" + key + "' must be a string");
  return value.get<std::string>();
}

Json package_abi(const Json& package, const std::string& id) {
  const auto it = package.find("abi");
  if (it == package.end()) return Json();
  if (!it->is_object()) graph_error("package '" + id + "' abi must be an object");
  return *it;
}

void check_declared_abi(const Json& toolchain, const Json& abi,
                        const std::string& id) {
  if (abi.is_null()) return;
  // Compare only metadata explicitly present in both declarations. This does
  // not inspect produced binaries or infer ABI properties from filenames.
  for (const char* key : {"family", "host", "target", "toolsetVersion", "sdkVersion"}) {
    const auto expected = abi.find(key);
    if (expected == abi.end()) continue;
    const auto actual = toolchain.find(key);
    if (actual == toolchain.end() || *actual != *expected)
      graph_error("package '" + id + "' ABI metadata does not match toolchain field '" + key + "'");
  }
}

Json action_array(const Json& value, const std::string& context) {
  if (!value.is_array()) graph_error(context + " planner result must be an array");
  return value;
}

void append_actions(Json& destination, const Json& source,
                    const std::string& context) {
  for (const auto& action : action_array(source, context))
    destination.push_back(action);
}

}  // namespace

Json native_graph(const Json& toolchain, const Json& project) {
    if (!toolchain.is_object() || !project.is_object() ||
        toolchain.value("format", std::string{}) != "cx-msvc-toolchain/1" ||
        toolchain.value("family", std::string{}) != "msvc" ||
        project.value("format", std::string{}) != "cx-msvc-native-project/1")
        graph_error("expected an MSVC toolchain and cx-msvc-native-project/1");
    const auto& declarations = required_member(project, "packages", "project");
    if (!declarations.is_array() || declarations.empty() || declarations.size() > 4096)
        graph_error("packages must contain 1..4096 explicit package declarations");
    std::map<std::string, Json> packages, targets, abi;
    std::map<std::string, Strings> dependencies, link_dependencies;
    for (const auto& package : declarations) {
        const auto id = required_string(package, "id", "package");
        if (id.empty() || !packages.emplace(id, package).second) graph_error("empty or duplicate package id");
        const auto& deps = required_member(package, "dependencies", "package " + id);
        if (!deps.is_array()) graph_error("package dependencies must be an array");
        std::set<std::string> seen;
        for (const auto& dependency : deps) {
            if (!dependency.is_string() || !seen.insert(dependency.get<std::string>()).second)
                graph_error("package dependencies must contain unique ids");
            dependencies[id].push_back(dependency.get<std::string>());
        }
        dependencies.try_emplace(id);
        const auto links = package.value("linkDependencies", deps);
        if (!links.is_array()) graph_error("linkDependencies must be an array");
        for (const auto& dependency : links) {
            if (!dependency.is_string() || !seen.contains(dependency.get<std::string>()))
                graph_error("each link dependency must be a declared package dependency");
            link_dependencies[id].push_back(dependency.get<std::string>());
        }
        link_dependencies.try_emplace(id);
    }
    for (const auto& [id, deps] : dependencies)
        for (const auto& dependency : deps)
            if (!packages.contains(dependency)) graph_error(id + " depends on missing package " + dependency);
    const auto entry = required_string(project, "entry", "project");
    if (!packages.contains(entry)) graph_error("entry package does not exist");
    Strings roots = project.value("entries", Strings{entry}), order;
    if (roots.empty() || std::find(roots.begin(), roots.end(), entry) == roots.end())
        graph_error("entries must include the selected entry package");
    std::map<std::string, unsigned char> state;
    std::function<void(const std::string&)> visit = [&](const std::string& id) {
        if (!packages.contains(id)) graph_error("selected package does not exist: " + id);
        if (state[id] == 1) graph_error("package dependency cycle includes " + id);
        if (state[id] == 2) return;
        state[id] = 1;
        for (const auto& dependency : dependencies.at(id)) visit(dependency);
        state[id] = 2; order.push_back(id);
    };
    for (const auto& id : roots) visit(id);
    const bool syntax_only = project.value("syntaxOnly", false);
    const auto directory = fs::absolute(path(project.value("directory", std::string(".")))).lexically_normal();
    auto normalized = [&](const std::string& value, const Path& base) {
        const auto p = path(value);
        return u8((p.is_absolute() ? p : base / p).lexically_normal());
    };
    auto identity_equal = [&](const Json& expected, const Json& actual, const std::string& label) {
        if (!expected.is_object()) graph_error(label + " requires an explicit ABI object");
        for (const char* key : {"family", "target", "toolsetVersion", "sdkVersion", "runtime", "configuration"}) {
            if (expected.contains(key) && (!actual.contains(key) || expected.at(key) != actual.at(key)))
                graph_error(label + " differs in ABI/configuration field " + key);
        }
    };
    Json actions = Json::array();
    std::map<std::string, Json> compiler_actions;
    std::map<std::string, Json> module_exports;
    for (const auto& id : order) {
        const auto& package = packages.at(id);
        compiler_actions[id] = Json::array();
        check_declared_abi(toolchain, package_abi(package, id), id);
        Json target = required_member(package, "target", "package " + id);
        if (!target.is_object()) graph_error("target must be an object");
        const auto target_directory = path(target.value("directory", u8(directory)));
        const auto cwd = target_directory.is_absolute() ? target_directory : directory / target_directory;
        target["directory"] = u8(cwd.lexically_normal());
        target["output"] = normalized(required_string(target, "output", "target"), cwd);
        Json objects = Json::array();
        Json package_identity = package.value("abi", Json::object());
        if (package_identity.is_null()) package_identity = Json::object();
        package_identity["family"] = "msvc";
        for (const char* key : {"target", "toolsetVersion", "sdkVersion"}) {
            if (toolchain.contains(key)) package_identity[key] = toolchain.at(key);
        }
        auto add_compiler_action = [&](Json action) {
            const auto facts = action.at("metadata").at("abi");
            identity_equal(package_identity, facts, "package " + id);
            if (!package_identity.contains("runtime")) package_identity["runtime"] = facts.at("runtime");
            if (!package_identity.contains("configuration")) package_identity["configuration"] = facts.at("configuration");
            if (!syntax_only) objects.push_back(action.at("metadata").at("object"));
            action["metadata"]["package"] = id;
            action["metadata"]["incremental"] = package.value("incremental", project.value("incremental", false));
            compiler_actions[id].push_back(std::move(action));
        };
        const auto units = package.value("units", Json::array());
        if (!units.is_array()) graph_error("units must be an array");
        for (auto unit : units) {
            if (!unit.is_object()) graph_error("compile unit must be an object");
            if (syntax_only && unit.value("pch", Json::object()).value("mode", std::string{}) == "create" &&
                !unit.value("pchDeclaredSource",false)) continue;
            if (syntax_only && unit.contains("pch")) {
                const auto pch = unit.at("pch");
                if (pch.value("forceInclude", false)) {
                    if (!unit.contains("forceIncludes")) unit["forceIncludes"] = Json::array();
                    unit["forceIncludes"].push_back(pch.at("header"));
                }
                unit.erase("pch");
            }
            if (!unit.contains("directory")) unit["directory"] = target["directory"];
            else unit["directory"] = normalized(unit.at("directory").get<std::string>(), directory);
            unit["syntaxOnly"] = syntax_only;
            if (!unit.contains("configuration") && package_identity.contains("configuration"))
                unit["configuration"] = package_identity.at("configuration");
            if (!unit.contains("runtime") && package_identity.contains("runtime")) unit["runtime"] = package_identity.at("runtime");
            add_compiler_action(compile_action(toolchain, unit));
        }
        Json inherited_modules = Json::array();
        std::map<std::string, Json> inherited_names;
        for (const auto& dependency : dependencies.at(id))
            for (const auto& material : module_exports[dependency]) {
                const auto name = material.at("name").get<std::string>();
                const auto [position, added] = inherited_names.emplace(name, material);
                if (!added && position->second != material) graph_error("workspace module provider is ambiguous: " + name);
                if (added) inherited_modules.push_back(material);
            }
        module_exports[id] = inherited_modules;
        if (package.contains("modules")) {
            auto module_request = package.at("modules");
            module_request["directory"] = normalized(module_request.value("directory", u8(directory)), directory);
            if (!module_request.contains("runtime") && package_identity.contains("runtime")) module_request["runtime"] = package_identity.at("runtime");
            if (!module_request.contains("configuration") && package_identity.contains("configuration")) module_request["configuration"] = package_identity.at("configuration");
            module_request["syntaxOnly"] = syntax_only;
            if (!module_request.contains("externalModules")) module_request["externalModules"] = Json::array();
            for (const auto& material : inherited_modules)
                if (std::find(module_request["externalModules"].begin(), module_request["externalModules"].end(), material) == module_request["externalModules"].end())
                    module_request["externalModules"].push_back(material);
            const auto modules = module_actions(toolchain, module_request);
            for (const auto& action : modules.at("actions")) add_compiler_action(action);
            for (const auto& material : modules.at("exports")) module_exports[id].push_back(material);
        }
        // IFC/PCH inputs identify real producer actions. Sort those edges while
        // preserving source order for independent compilation units.
        {
            auto& sequence = compiler_actions[id];
            std::map<std::string, std::size_t> producers;
            for (std::size_t i = 0; i < sequence.size(); ++i)
                for (const auto& output : sequence[i].at("outputs"))
                    if (!producers.emplace(output.get<std::string>(), i).second) graph_error("duplicate compiler output");
            std::vector<unsigned char> visited(sequence.size(), 0);
            Json sorted = Json::array();
            auto emit = [&](auto&& self, std::size_t index) -> void {
                if (visited[index] == 2) return;
                if (visited[index] == 1) graph_error("IFC/PCH compile dependency cycle");
                visited[index] = 1;
                for (const auto& input : sequence[index].at("inputs")) {
                    const auto producer = producers.find(input.get<std::string>());
                    if (producer != producers.end() && producer->second != index) self(self, producer->second);
                }
                visited[index] = 2; sorted.push_back(sequence[index]);
            };
            for (std::size_t i = 0; i < sequence.size(); ++i) emit(emit, i);
            sequence = std::move(sorted);
        }
        for (const auto& external : package.value("externalObjects", Json::array())) {
            if (syntax_only) continue;
            const auto object = normalized(required_string(external, "path", "external object"), cwd);
            const auto declared_abi = required_member(external, "abi", "external object");
            for (const char* key : {"family", "target", "toolsetVersion", "sdkVersion", "runtime", "configuration"})
                if (!declared_abi.contains(key)) graph_error("external object ABI is incomplete");
            identity_equal(declared_abi, package_identity, "external object " + object);
            objects.push_back(object);
        }
        if (!syntax_only && target.contains("objects")) {
            Json declared = Json::array();
            for (const auto& object : target.at("objects")) declared.push_back(normalized(object.get<std::string>(), cwd));
            const auto declared_set = declared.get<std::set<std::string>>(), actual_set = objects.get<std::set<std::string>>();
            if (declared_set != actual_set || declared.size() != declared_set.size() || objects.size() != actual_set.size())
                graph_error("target objects must be exactly its declared MSVC units/externalObjects");
            objects = std::move(declared);
        }
        target["objects"] = objects;
        target["abi"] = package_identity;
        if (!syntax_only && target.at("kind") == "shared" && !target.contains("importLibrary")) {
            bool consumed = !target.value("exports", Json::array()).empty() || target.contains("definitionFile");
            for (const auto& consumer : order)
                if (std::find(link_dependencies.at(consumer).begin(), link_dependencies.at(consumer).end(), id) != link_dependencies.at(consumer).end()) consumed = true;
            if (consumed) {
                auto import_library = path(target.at("output").get<std::string>());
                import_library.replace_extension(".lib"); target["importLibrary"] = u8(import_library);
            }
        }
        if (target.contains("importLibrary")) target["importLibrary"] = normalized(target.at("importLibrary").get<std::string>(), cwd);
        abi[id] = package_identity;
        targets[id] = std::move(target);
    }
    // Emit complete package actions in dependency order. Static dependencies
    // remain separate archives until their final PE consumer is linked.
    if (!syntax_only) {
        std::map<std::string, std::string> written;
        for (const auto& id : order) {
            for (const auto& action : compiler_actions.at(id)) actions.push_back(action);
            auto& target = targets.at(id);
            const auto kind = target.at("kind").get<std::string>();
            for (const auto& dependency : link_dependencies.at(id))
                identity_equal(abi.at(dependency), abi.at(id), "linked package " + dependency + " -> " + id);
            Json libraries = Json::array(), library_directories = Json::array();
            std::set<std::string> linked;
            std::function<void(const std::string&)> link_dependency = [&](const std::string& dependency) {
                if (!linked.insert(dependency).second) return;
                identity_equal(abi.at(dependency), abi.at(id), "linked package " + dependency + " -> " + id);
                const auto& dep = targets.at(dependency);
                const auto dep_kind = dep.at("kind").get<std::string>();
                if (dep_kind == "static") {
                    libraries.push_back(dep.at("output"));
                    for (const auto& nested : link_dependencies.at(dependency)) link_dependency(nested);
                    for (const auto& library : dep.value("interfaceLibraries", Json::array())) libraries.push_back(library);
                    for (const auto& directory : dep.value("interfaceLibraryDirectories", Json::array())) library_directories.push_back(directory);
                } else if (dep_kind == "shared") {
                    if (!dep.contains("importLibrary")) graph_error("DLL dependency requires an expected import library");
                    libraries.push_back(dep.at("importLibrary"));
                } else graph_error("an executable cannot be a library dependency");
            };
            if (kind != "static") for (const auto& dependency : link_dependencies.at(id)) link_dependency(dependency);
            if (kind == "static") {
                target["interfaceLibraries"] = target.value("libraries", Json::array());
                for (auto& library : target["interfaceLibraries"])
                    if (path(library.get<std::string>()).has_parent_path())
                        library = normalized(library.get<std::string>(), path(target.at("directory").get<std::string>()));
                target["interfaceLibraryDirectories"] = target.value("libraryDirectories", Json::array());
                for (auto& directory : target["interfaceLibraryDirectories"])
                    directory = normalized(directory.get<std::string>(), path(target.at("directory").get<std::string>()));
                target["libraries"] = Json::array();
            } else {
                for (const auto& library : target.value("libraries", Json::array())) libraries.push_back(library);
                for (const auto& directory : target.value("libraryDirectories", Json::array())) library_directories.push_back(directory);
                target["libraries"] = std::move(libraries);
                target["libraryDirectories"] = std::move(library_directories);
            }
            const auto links = link_actions(toolchain, target);
            for (auto action : links) {
                action["metadata"]["package"] = id;
                action["metadata"]["abi"] = abi.at(id);
                action["metadata"]["incremental"] = packages.at(id).value("incremental", project.value("incremental", false));
                actions.push_back(std::move(action));
            }
        }
        for (const auto& action : actions)
            for (const auto& output : action.at("outputs")) {
                auto key = output.get<std::string>();
                std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (!written.emplace(key, action.value("metadata", Json::object()).value("package", std::string{})).second)
                    graph_error("MSVC action output collision: " + output.get<std::string>());
            }
    } else for (const auto& id : order)
        for (const auto& action : compiler_actions.at(id)) actions.push_back(action);
    Json artifacts = Json::object(), runtime_directories = Json::array(), runtime_nodes=Json::array();
    Json runtime_files = Json::array(), runtime_declarations = Json::array();
    for (const auto& id : order) {
        artifacts[id] = {{"target", targets.at(id)}, {"abi", abi.at(id)}};
        runtime_nodes.push_back({{"id",id},{"kind",targets.at(id).at("kind")},{"role","target"},
            {"dependencies",dependencies.at(id)},{"runtimeDependencies",link_dependencies.at(id)},
            {"packageMetadata",targets.at(id).value("packageMetadata",Json::object())}});
    }
    std::set<std::string> runtime_seen, runtime_names, runtime_files_seen, runtime_dirs_seen;
    std::function<void(const std::string&)> runtime_closure = [&](const std::string& id) {
        if (!runtime_seen.insert(id).second) return;
        if (targets.at(id).at("kind") == "shared") {
            auto full = targets.at(id).at("output").get<std::string>();
            std::transform(full.begin(), full.end(), full.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            if (runtime_files_seen.insert(full).second) {
            const auto source = targets.at(id).at("output");
            runtime_files.push_back(source);
            runtime_declarations.push_back({{"source", source}, {"dependency", id}});
            auto name = u8(path(full).filename());
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            if (!runtime_names.insert(name).second) graph_error("DLL runtime dependencies have an ambiguous file name: " + name);
            const auto directory = u8(path(targets.at(id).at("output").get<std::string>()).parent_path());
            if (runtime_dirs_seen.insert(directory).second) runtime_directories.push_back(directory);
            }
        }
        for (const auto& file : targets.at(id).value("runtimeFiles", Json::array())) {
            const auto absolute = normalized(file.get<std::string>(), path(targets.at(id).at("directory").get<std::string>()));
            auto folded = absolute;
            std::transform(folded.begin(), folded.end(), folded.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            if (!runtime_files_seen.insert(folded).second) continue;
            runtime_files.push_back(absolute);
            runtime_declarations.push_back({{"source", absolute}, {"dependency", id + ":declared-material"}});
            auto name = u8(path(absolute).filename());
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            if (!runtime_names.insert(name).second) graph_error("runtime DLL material name collision: " + name);
            const auto directory = u8(path(absolute).parent_path());
            if (runtime_dirs_seen.insert(directory).second) runtime_directories.push_back(directory);
        }
        for (const auto& dependency : link_dependencies.at(id)) runtime_closure(dependency);
    };
    runtime_closure(entry);
    auto selected = targets.at(entry);
    selected["runtimeDirectories"] = runtime_directories;
    selected["runtimeFiles"] = std::move(runtime_files);
    selected["runtimeDllDeclarations"] = std::move(runtime_declarations);
    return {{"format", "cx-msvc-native-graph/1"}, {"mode", syntax_only ? "syntax-only" : "build"},
            {"actions", actions}, {"packages", order}, {"entry", entry}, {"target", selected},
            {"artifacts", artifacts}, {"dependencyClosure", order}, {"declaredAbiOnly", true},
            {"runtimeGraph",{{"nodes",runtime_nodes},{"roots",roots},{"edgeModel","msvc-link-dependencies"}}}};
}
} // namespace cx::msvc
