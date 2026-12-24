// SPDX-License-Identifier: Apache-2.0
#include "cps_multi_configuration_artifacts.hpp"
#include "cps_layout_host_tools.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>

namespace cx::cps {
namespace {
[[noreturn]] void invalid_report(const string& message) {
    throw std::invalid_argument(message);
}

string required_string(const Json& value, const char* key) {
    if (!value.is_object() || !value.contains(key) || !value.at(key).is_string() ||
        value.at(key).get<string>().empty())
        invalid_report(string("Missing or invalid ") + key);
    return value.at(key).get<string>();
}

void merge_graph(Json& graph, const Json& incoming) {
    if (!incoming.is_object() || !incoming.contains("nodes") ||
        !incoming.at("nodes").is_array() || !incoming.contains("roots") ||
        !incoming.at("roots").is_array())
        invalid_report("Invalid native graph");
    if (required_string(incoming, "edgeModel") != required_string(graph, "edgeModel"))
        invalid_report("Conflicting native graph edge models");
    auto& nodes = graph["nodes"];
    for (const auto& node : incoming.at("nodes")) {
        const auto id = required_string(node, "id");
        auto found = std::find_if(nodes.begin(), nodes.end(), [&](const Json& existing) {
            return required_string(existing, "id") == id;
        });
        if (found == nodes.end()) nodes.push_back(node);
        else if (*found != node) invalid_report("Conflicting native graph node: " + id);
    }
    auto& roots = graph["roots"];
    for (const auto& root : incoming.at("roots")) {
        if (!root.is_string() || root.get<string>().empty()) invalid_report("Invalid native graph root");
        if (std::find(roots.begin(), roots.end(), root) == roots.end()) roots.push_back(root);
    }
}

void merge_named_objects(Json& dest, const Json& source, const char* name) {
    if (!source.is_object()) invalid_report(string("Invalid ") + name);
    if (!dest.is_object()) dest = Json::object();
    for (auto it = source.begin(); it != source.end(); ++it) {
        if (dest.contains(it.key()) && dest.at(it.key()) != it.value())
            invalid_report(string("Conflicting ") + name + ": " + it.key());
        dest[it.key()] = it.value();
    }
}

// Merge the public declarations emitted by the existing package exporter.
// Configuration-specific component locations live in the appendices.
void merge_master(Json& master, const Json& incoming) {
    if (!master.is_object() || !incoming.is_object()) invalid_report("Invalid CPS master");
    for (auto it = incoming.begin(); it != incoming.end(); ++it) {
        const auto& key = it.key();
        if (!master.contains(key)) { master[key] = it.value(); continue; }
        if (master.at(key) == it.value()) continue;
        if (key == "configurations" && master.at(key).is_array() && it.value().is_array()) {
            auto& values = master[key];
            for (const auto& value : it.value())
                if (std::find(values.begin(), values.end(), value) == values.end()) values.push_back(value);
        } else if (key == "components") {
            merge_named_objects(master[key], it.value(), "CPS component declaration");
        } else {
            invalid_report("Conflicting CPS master field: " + key);
        }
    }
}
} // namespace

std::vector<Json> native_artifact_reports(const Json& input) {
    if(input.empty()) return {};
    const auto unwrap=[](const Json& report) {
        return report.contains("artifactReport")?report.at("artifactReport"):report;
    };
    if(input.value("format",string{})!="cx-build-artifact-reports/1") return {unwrap(input)};
    if(!input.contains("reports") || !input.at("reports").is_array() || input.at("reports").empty() ||
       input.at("reports").size()>256) invalid_report("Artifact report bundle needs 1..256 explicit reports");
    std::vector<Json> result;
    for(const auto& report:input.at("reports")) result.push_back(unwrap(report));
    return result;
}
string native_report_target(const NativePackageLayout& layout,const std::vector<Json>& reports) {
    if(!layout.target.empty()) return layout.target;
    std::set<string> targets;
    for(const auto& report:reports) targets.insert(required_string(report,"target"));
    if(targets.size()!=1) invalid_report("Package target must be explicit when artifact reports contain multiple targets");
    return *targets.begin();
}
std::vector<PackageLayoutExport> export_native_report_batch(
    const std::vector<NativePackageLayout>& layouts,const Json& input) {
    const auto reports=native_artifact_reports(input);
    std::vector<PackageLayoutExport> result;
    if(reports.empty()) result=export_native_package_layouts(layouts,Json::object());
    else if(reports.size()==1) result=export_native_package_layouts(layouts,reports.front());
    else {
        std::set<string> names;
        for(const auto& layout:layouts) {
            if(!names.insert(layout.package).second) invalid_report("Duplicate installed package: "+layout.package);
            if(layout.configurations.empty()) {
                auto exported=export_native_package_layouts({layout},Json::object());
                result.push_back(std::move(exported.front()));
            } else result.push_back(export_multi_configuration_artifacts(layout,native_report_target(layout,reports),reports));
        }
    }
    for(const auto& layout:layouts) if(!layout.host_tools.empty()) {
        const auto output=std::find_if(result.begin(),result.end(),[&](const PackageLayoutExport& package) { return package.package==layout.package; });
        if(output==result.end()) invalid_report("Host tool owner has no exported package");
        auto attached=attach_layout_host_tools(layout,std::move(*output),reports);
        if(!attached) invalid_report(attached.error().message);
        *output=std::move(*attached);
    }
    return result;
}

Json select_native_artifacts(const std::vector<Json>& reports,
                             const NativeReportSelection& selection) {
    if (selection.target.empty() || selection.configuration.empty())
        invalid_report("Explicit native target and configuration are required");
    Json result;
    std::set<std::pair<string, string>> products;
    bool selected = false;
    for (const auto& report : reports) {
        const auto target = required_string(report, "target");
        const auto configuration = required_string(report, "configuration");
        if (target != selection.target || configuration != selection.configuration) continue;
        if (required_string(report, "format") != "cx-build-artifacts/1" ||
            required_string(report, "command") != "build" ||
            required_string(report, "status") != "produced" ||
            !report.contains("ok") || report.at("ok") != true)
            invalid_report("Expected a completed native build report");
        if (!report.contains("artifacts") || !report.at("artifacts").is_array() ||
            !report.contains("graph")) invalid_report("Incomplete native build report");
        if (!selected) {
            result = report;
            result["artifacts"] = Json::array();
            result["modules"] = Json::array();
            result["graph"] = {{"nodes", Json::array()}, {"roots", Json::array()},
                               {"edgeModel", required_string(report.at("graph"), "edgeModel")}};
            selected = true;
        } else {
            for (const char* key : {"workspace", "targetTriple"})
                if (report.contains(key) && result.contains(key) && report.at(key) != result.at(key))
                    invalid_report(string("Conflicting report ") + key);
        }
        merge_graph(result["graph"], report.at("graph"));
        for (const auto& artifact : report.at("artifacts")) {
            const auto node = required_string(artifact, "node");
            const auto path = required_string(artifact, "path");
            if (required_string(artifact, "configuration") != configuration)
                invalid_report("Artifact configuration differs from its report");
            if(artifact.value("role",string{})=="target" && required_string(artifact,"target")!=target)
                invalid_report("Target artifact differs from its selected report target");
            if (!products.emplace(node, path).second)
                invalid_report("Duplicate native product: " + node + " " + path);
            result["artifacts"].push_back(artifact);
        }
        for(const auto& module:report.value("modules",Json::array())) {
            if(required_string(module,"configuration")!=configuration || required_string(module,"target")!=target)
                invalid_report("Module observation differs from its native report identity");
            if(std::find(result["modules"].begin(),result["modules"].end(),module)==result["modules"].end())
                result["modules"].push_back(module);
        }
    }
    if (!selected) invalid_report("No native report for " + selection.target + " / " + selection.configuration);
    return result;
}

PackageLayoutExport export_multi_configuration_artifacts(
    const NativePackageLayout& layout, const string& target,
    const std::vector<Json>& reports) {
    if (layout.configurations.empty()) invalid_report("No package configurations");
    std::set<string> public_names, native_names;
    PackageLayoutExport result;
    result.package = layout.package;
    result.prefix = layout.prefix;
    bool have_master = false;
    for (const auto& configuration : layout.configurations) {
        if (configuration.configuration.empty() || configuration.source_configuration.empty() ||
            !public_names.insert(configuration.configuration).second ||
            !native_names.insert(configuration.source_configuration).second)
            invalid_report("Missing or duplicate package configuration");
        auto report = select_native_artifacts(reports, {target, configuration.source_configuration});
        auto single = layout;
        single.configurations = {configuration};
        single.modules.erase(std::remove_if(single.modules.begin(),single.modules.end(),
            [&](const bmi_delivery::DeclaredModuleMapping& module) { return module.configuration!=configuration.configuration; }),single.modules.end());
        single.resources.clear();
        for(const auto& resource:layout.resources)
            if(resource.configuration==configuration.configuration)single.resources.push_back(resource);
        single.runtime_stages.clear();
        for (const auto& stage : layout.runtime_stages)
            if (stage.configuration == configuration.configuration)
                single.runtime_stages.push_back(stage);
        auto exports = export_native_package_layouts({single}, report);
        if (exports.size() != 1) invalid_report("Expected one package export");
        auto& exported = exports.front();
        if (!have_master) {
            result.install_manifest=exported.install_manifest;
            result.install_manifest["files"]=Json::array();
            result.install_manifest["configurationManifests"]=Json::object();
        }
        result.install_manifest["configurationManifests"][configuration.configuration]=exported.install_manifest;
        const auto incoming_components=exported.install_manifest.value("components",Json::object());
        for(const auto& [component,declaration]:incoming_components.items()) {
            auto& current=result.install_manifest["components"][component];
            if(current.is_null()) { current=declaration; continue; }
            for(const auto& [field,value]:declaration.items()) {
                if(field=="configurations") {
                    if(!current.contains(field)) current[field]=Json::object();
                    merge_named_objects(current[field],value,"installed component configuration");
                } else if(!current.contains(field)) current[field]=value;
                else if(current.at(field)!=value) invalid_report("Public installed component changes across configurations: "+component);
            }
        }
        for(auto file:exported.install_manifest.at("files")) {
            const auto kind=file.value("kind",string{});
            if(kind=="component" || kind=="link" || kind=="debug" || kind=="module" || kind=="runtime") {
                file["configuration"]=configuration.configuration;
                file["sourceConfiguration"]=configuration.source_configuration;
            }
            auto& files=result.install_manifest["files"];
            const auto found=std::find_if(files.begin(),files.end(),[&](const Json& existing) {
                return existing.at("destination")==file.at("destination");
            });
            if(found==files.end()) files.push_back(std::move(file));
            else if(*found!=file) invalid_report("Configurations install different files to the same destination");
        }
        bool found_master = false;
        for (auto& doc : exported.documents) {
            if (doc.destination == layout.descriptor) {
                found_master = true;
                if (!have_master) {
                    result.documents.push_back(std::move(doc));
                    have_master = true;
                } else {
                    auto master = std::find_if(result.documents.begin(), result.documents.end(),
                        [&](const PackageLayoutDocument& d) { return d.destination == layout.descriptor; });
                    merge_master(master->document, doc.document);
                }
            } else {
                auto existing = std::find_if(result.documents.begin(), result.documents.end(),
                    [&](const PackageLayoutDocument& d) { return d.destination == doc.destination; });
                if (existing != result.documents.end()) invalid_report("Duplicate CPS destination");
                result.documents.push_back(std::move(doc));
            }
        }
        if (!found_master) invalid_report("Package exporter did not return the master descriptor");
    }
    for (const auto& stage : layout.runtime_stages)
        if (!public_names.contains(stage.configuration)) invalid_report("Unknown runtime stage configuration");
    result.install_manifest["configurations"]=public_names;
    result.install_manifest["documents"]=Json::array();
    for(const auto& [configuration,manifest]:result.install_manifest.at("configurationManifests").items())
        for(const auto& document:manifest.value("documents",Json::array())) {
            auto& documents=result.install_manifest["documents"];
            const auto found=std::find_if(documents.begin(),documents.end(),[&](const Json& entry) {
                return entry.at("destination")==document.at("destination");
            });
            if(found==documents.end()) documents.push_back(document);
            else if(*found!=document) invalid_report("Configuration document ownership collides");
        }
    return result;
}

} // namespace cx::cps
