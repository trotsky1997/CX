// SPDX-License-Identifier: Apache-2.0
#include "msvc_config_material_roles.hpp"
#include "filesystem.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace cx::msvc {
namespace {
using Roles = std::map<string, std::map<string, string>>;

string file_path(const Json& value, const Path& directory) {
    if (!value.is_string() || value.get_ref<const string&>().empty()) return {};
    auto selected = path(value.get<string>());
    return u8((selected.is_absolute() ? selected : directory / selected).lexically_normal());
}
void declare(Roles& roles, const Json& value, const Path& directory,
             const string& role, const string& evidence) {
    const auto file = file_path(value, directory);
    if (!file.empty()) roles[file][role] = evidence;
}
void field(Roles& roles, const Json& object, const char* name, const Path& directory,
           const string& role, const string& evidence) {
    if (object.is_object() && object.contains(name))
        declare(roles, object.at(name), directory, role, evidence);
}
Json target_for(const Json& plan, const Json& metadata) {
    const auto package = metadata.value("package", string{});
    if (plan.contains("graph") && plan.at("graph").is_object()) {
        const auto artifacts = plan.at("graph").value("artifacts", Json::object());
        if (!package.empty() && artifacts.contains(package))
            return artifacts.at(package).value("target", Json::object());
        if (artifacts.size() == 1)
            return artifacts.begin().value().value("target", Json::object());
        return Json::object();
    }
    return plan.value("target", Json::object());
}
Json configuration_identity(const Json& abi, const Json& package) {
    Json result = Json::object();
    for (const char* name : {"family", "target", "toolsetVersion", "sdkVersion", "runtime", "configuration"})
        if (abi.contains(name)) result[name] = abi.at(name);
    if (package.contains("target")) result["targetProfile"] = package.at("target");
    return result;
}
Roles declarations(const Json& action, const Json& metadata, const Json& target) {
    const auto directory = path(action.at("directory").get<string>());
    Roles result;
    field(result, metadata, "source", directory, "source", "metadata.source");
    field(result, metadata, "object", directory, "object", "metadata.object");
    field(result, metadata, "compilerPdb", directory, "compiler-pdb", "metadata.compilerPdb");
    field(result, metadata, "dependencyFile", directory, "dependency-report", "metadata.dependencyFile");
    field(result, metadata, "resourceSource", directory, "resource-source", "metadata.resourceSource");
    field(result, metadata, "resourceObject", directory, "resource-object", "metadata.resourceObject");
    field(result, metadata, "generatedManifest", directory, "manifest-document", "metadata.generatedManifest");
    for (const auto& file : metadata.value("manifestInputs", Json::array()))
        declare(result, file, directory, "manifest-document", "metadata.manifestInputs");
    if (metadata.contains("pch")) {
        const auto& pch = metadata.at("pch");
        field(result, pch, "path", directory, "pch", "metadata.pch.path");
        field(result, pch, "header", directory, "pch-header", "metadata.pch.header");
    }
    if (metadata.contains("headerUnit"))
        field(result, metadata.at("headerUnit"), "ifc", directory, "header-unit-ifc", "metadata.headerUnit.ifc");
    if (metadata.contains("module")) {
        const auto& module = metadata.at("module");
        if (module.value("interface", false))
            field(result, module, "ifc", directory, "named-module-ifc", "metadata.module.ifc");
        const auto references = module.value("references", Json::object());
        for (const auto& [name, file] : references.items())
            declare(result, file, directory, "named-module-ifc", "metadata.module.references." + name);
        for (const auto& header : module.value("headerUnits", Json::array())) {
            field(result, header, "ifc", directory, "header-unit-ifc", "metadata.module.headerUnits.ifc");
            field(result, header, "path", directory, "header-unit-source", "metadata.module.headerUnits.path");
        }
    }
    if (metadata.contains("moduleDelivery"))
        field(result, metadata.at("moduleDelivery"), "ifc", directory, "named-module-ifc", "metadata.moduleDelivery.ifc");
    for (const auto& file : metadata.value("cpsModuleMetadata", Json::array()))
        declare(result, file, directory, "module-metadata", "metadata.cpsModuleMetadata");
    for (const auto& file : metadata.value("responseImport", Json::object()).value("files", Json::array()))
        declare(result, file, directory, "response-file", "metadata.responseImport.files");
    if (metadata.contains("cpp2Translation")) {
        const auto& translation = metadata.at("cpp2Translation");
        field(result, translation, "source", directory, "cpp2-source", "metadata.cpp2Translation.source");
        field(result, translation, "generatedSource", directory, "cpp2-generated-source", "metadata.cpp2Translation.generatedSource");
        for (const auto& input : translation.value("frontend", Json::object()).value("inputs", Json::array()))
            field(result, input, "sourceMap", directory, "cpp2-source-map", "metadata.cpp2Translation.frontend.inputs.sourceMap");
    }
    if (metadata.contains("importLibraryDeclaration")) {
        field(result, metadata.at("importLibraryDeclaration"), "importLibrary", directory,
              "import-library", "metadata.importLibraryDeclaration.importLibrary");
        field(result, metadata.at("importLibraryDeclaration"), "exp", directory,
              "export-description", "metadata.importLibraryDeclaration.exp");
    }
    if (target.is_object() && !target.empty()) {
        const auto base = path(target.value("directory", u8(directory)));
        const auto kind = target.value("kind", string{});
        if (kind == "app" || kind == "static" || kind == "shared")
            field(result, target, "output", base, kind == "app" ? "executable" :
                  kind == "static" ? "static-library" : "dynamic-library", "target.output");
        field(result, target, "pdb", base, "program-pdb", "target.pdb");
        field(result, target, "importLibrary", base, "import-library", "target.importLibrary");
        field(result, target, "exp", base, "export-description", "target.exp");
        field(result, target, "definitionFile", base, "export-definition", "target.definitionFile");
    }
    return result;
}
bool output_named(const Json& files, const string& file, const Path& directory) {
    if (!files.is_array()) return false;
    return std::any_of(files.begin(), files.end(), [&](const Json& value) {
        return file_path(value, directory) == file;
    });
}
} // namespace

Json config_material_roles(const Json& plan, const Json& execution) {
    if (!plan.is_object() || plan.value("format", string{}) != "cx-msvc-plan/1" ||
        !plan.contains("actions") || !plan.at("actions").is_array())
        fail("msvc_material_roles", "material roles require a real cx-msvc-plan/1 action plan");
    if (!execution.is_object()) fail("msvc_material_roles", "execution material must be an owning object");
    const bool observed = !execution.empty();
    if (observed && execution.value("format", string{}) != "cx-msvc-build/1" &&
        execution.value("format", string{}) != "cx-msvc-check/1")
        fail("msvc_material_roles", "material execution must be a normal MSVC build/check report");
    if (execution.contains("mode") && execution.at("mode") != plan.at("mode"))
        fail("msvc_material_roles", "material execution belongs to a different build/check mode");
    const bool matching_identity = observed && execution.contains("identity") &&
        execution.at("identity") == plan.value("identity", Json::object());
    Json report{{"format", "cx-msvc-config-material-roles/1"}, {"scope", "one-plan-declared-actions"},
        {"mode", plan.at("mode")}, {"execution", matching_identity ? execution.value("execution", string("not-reported")) :
            observed ? string("unmatched-report") : string("not-started")},
        {"buildSuccess", matching_identity ? Json(execution.value("success", false)) : Json(nullptr)},
        {"executionIdentityMatched", matching_identity},
        {"actions", Json::array()}, {"materials", Json::array()}, {"configurations", Json::array()},
        {"dependencyEdges", Json::array()}, {"hostTools", Json::array()},
        {"stateSource", "declared-plan-and-matching-execution-report"},
        {"generatorMaterials", "separate-generators-report"}, {"runtimeStaging", "separate-runtime-staging-report"}};
    if (plan.contains("planning")) report["planning"] = plan.at("planning");
    const auto toolchain = plan.value("toolchain", Json::object());
    Json host_identity = Json::object();
    for (const char* key : {"family", "host", "toolsetVersion", "sdkVersion"})
        if (toolchain.contains(key)) host_identity[key] = toolchain.at(key);
    std::map<string, std::size_t> contexts, producers;
    const auto executions = execution.value("actions", Json::array());
    const auto root = path(plan.at("root").get<string>());
    for (std::size_t index = 0; index < plan.at("actions").size(); ++index) {
        const auto& action = plan.at("actions").at(index);
        const auto metadata = action.value("metadata", Json::object());
        const auto target = target_for(plan, metadata);
        const auto package = target.value("packageMetadata", Json::object());
        const auto owner = metadata.value("package", package.value("node", string{}));
        const auto abi = metadata.value("abi", target.value("abi", plan.value("identity", Json::object())));
        const auto context = configuration_identity(abi, package);
        const auto [context_it, inserted] = contexts.emplace(context.dump(), contexts.size());
        const auto context_id = "configuration:" + std::to_string(context_it->second);
        if (inserted) report["configurations"].push_back({{"id", context_id}, {"identity", context}, {"actions", Json::array()}});
        const auto id = "action:" + std::to_string(index);
        report["configurations"][context_it->second]["actions"].push_back(id);
        const auto directory = path(action.at("directory").get<string>());
        const auto kind = action.at("kind").get<string>();
        const Json* actual = nullptr;
        if (matching_identity && index < executions.size()) {
            const auto& row = executions.at(index);
            if (row.is_object() && row.value("actionIndex", index) == index &&
                row.value("kind", string{}) == kind &&
                row.value("outputs", Json::array()) == action.value("outputs", Json::array()) &&
                row.value("package", string{}) == metadata.value("package", string{}))
                actual = &row;
        }
        const auto action_state = actual ? actual->value("execution", string("not-reported")) :
            observed ? string("not-reported") : string("not-started");
        Json summary{{"id", id}, {"actionIndex", index}, {"kind", kind}, {"directory", u8(directory)},
            {"configuration", context_id}, {"abi", abi}, {"execution", action_state},
            {"program", action.at("program")}, {"arguments", action.value("arguments", Json::array())},
            {"inputs", Json::array()}, {"outputs", Json::array()}};
        if (!owner.empty()) summary["package"] = owner;
        if (!package.empty()) summary["packageMetadata"] = package;
        if (metadata.contains("source")) summary["source"] = metadata.at("source");
        if (metadata.contains("sourceLinks")) summary["sourceLinks"] = metadata.at("sourceLinks");
        if (metadata.contains("cpp2Translation")) summary["cpp2Translation"] = metadata.at("cpp2Translation");
        if (actual && actual->contains("dependencyContext")) summary["dependencyContext"] = actual->at("dependencyContext");
        if (actual && actual->contains("incremental")) summary["incremental"] = actual->at("incremental");
        if (actual && actual->contains("responseFile")) {
            summary["responseFile"] = actual->at("responseFile");
            summary["responseFile"]["role"] = "generated-response-file";
            summary["responseFile"]["executionRole"] = "host-input";
            summary["responseFile"]["state"] = "reported-written";
            summary["responseFile"]["targetContext"] = abi;
        }
        auto declared = declarations(action, metadata, target);
        auto material = [&](const Json& spelling, const string& direction, const bool host) {
            const auto file = file_path(spelling, directory);
            if (file.empty()) return;
            const auto number = report.at("materials").size();
            const auto material_id = "material:" + std::to_string(number);
            Json roles = Json::array(), evidence = Json::object();
            if (host) { roles.push_back("host-build-tool"); evidence["host-build-tool"] = "action.program"; }
            else {
                for (const auto& [role, declaration] : declared[file]) {
                    roles.push_back(role); evidence[role] = declaration;
                }
                if (direction == "input") {
                    const auto previous = producers.find(file);
                    if (previous != producers.end()) {
                        const auto& producer = report["materials"][previous->second];
                        for (const auto& role : producer.at("roles"))
                            if (role != "declared-output" && std::find(roles.begin(), roles.end(), role) == roles.end()) {
                                roles.push_back(role); evidence[role.get<string>()] = "producer:" + producer.at("id").get<string>();
                            }
                        report["dependencyEdges"].push_back({{"path", file}, {"producerAction", producer.at("action")},
                            {"consumerAction", id}, {"producerMaterial", producer.at("id")}, {"consumerMaterial", material_id}});
                    }
                }
                if (roles.empty()) { roles.push_back("declared-" + direction); evidence["declared-" + direction] = "action." + direction + "s"; }
            }
            string state = host || direction == "input" ? "declared" : observed ? "not-reported-produced" : "planned";
            if (!host && direction == "output" && actual) {
                if (action_state == "completed" && actual->value("status", 1) == 0 &&
                    output_named(execution.value("producedOutputs", Json::array()), file, root)) state = "produced";
                else if (action_state == "reused" && actual->value("status", 1) == 0 &&
                    output_named(execution.value("reusedOutputs", Json::array()), file, root)) state = "reused";
            }
            Json item{{"id", material_id}, {"path", file}, {"direction", direction}, {"roles", roles},
                {"declarations", evidence}, {"executionRole", host ? "host" : "target"}, {"state", state},
                {"action", id}, {"actionIndex", index}, {"configuration", context_id},
                {"identity", host ? host_identity : abi}};
            if (host) item["targetContext"] = abi;
            else if (!owner.empty()) item["package"] = owner;
            if (!package.empty() && !host) item["packageMetadata"] = package;
            report["materials"].push_back(std::move(item));
            if (host) { summary["toolMaterial"] = material_id; report["hostTools"].push_back(material_id); }
            else {
                summary[direction + "s"].push_back(material_id);
                if (direction == "output") producers[file] = number;
            }
        };
        material(action.at("program"), "program", true);
        for (const auto& file : action.value("inputs", Json::array())) material(file, "input", false);
        for (const auto& file : action.value("outputs", Json::array())) material(file, "output", false);
        report["actions"].push_back(std::move(summary));
    }
    return report;
}
} // namespace cx::msvc
