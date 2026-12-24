// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <string>
#include <string_view>
#include <unordered_map>
#include <map>
#include <set>
#include <algorithm>

namespace cx::cps {
namespace {

Result<Json> failure(string code, string message) {
    return std::unexpected(Error{std::move(code), std::move(message), {}});
}

bool has_string(const Json& value, std::string_view key) {
    return value.is_object() && value.contains(key) && value.at(key).is_string();
}

string artifact_identity(const Json& artifact) {
    // `node` is the build graph product identity. The fallback handles reports
    // whose producer uses the component identity as its product identity.
    if (has_string(artifact, "node")) return artifact.at("node").get<string>();
    if (has_string(artifact, "component")) return artifact.at("component").get<string>();
    return {};
}

bool safe_relative_path(const string& path) {
    if (path.empty() || path.front() == '/' || path.front() == '\\') return false;
    if (path.size() > 1 && path[1] == ':') return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        const auto end = path.find_first_of("/\\", start);
        const auto part = path.substr(start, end == string::npos ? string::npos : end - start);
        if (part == ".." || part.empty()) return false;
        if (end == string::npos) break;
        start = end + 1;
    }
    return true;
}

} // namespace

Result<Json> artifact_export(const Json& input_report, const Json& description) {
    if (!input_report.is_object() || !description.is_object())
        return failure("artifact_export_input", "Report and description must be JSON objects");

    const Json* report = &input_report;
    if (input_report.contains("artifactReport")) {
        if (!input_report.at("artifactReport").is_object())
            return failure("artifact_export_report", "artifactReport must be an object");
        report = &input_report.at("artifactReport");
    }
    if (!has_string(*report, "format") || report->at("format") != "cx-build-artifacts/1" ||
        !has_string(*report, "command") || report->at("command") != "build" ||
        !has_string(*report, "status") || report->at("status") != "produced" ||
        !report->value("ok", false))
        return failure("artifact_export_report", "Expected a successful cx-build-artifacts/1 build report");
    if (!report->contains("artifacts") || !report->at("artifacts").is_array())
        return failure("artifact_export_report", "Report artifacts must be an array");
    if (!description.contains("artifactMappings") || !description.at("artifactMappings").is_array())
        return failure("artifact_export_mapping", "description.artifactMappings must explicitly map products to installed components");
    if (!description.contains("components") || !description.at("components").is_object())
        return failure("artifact_export_components", "description.components must declare component usage");

    std::unordered_map<string, const Json*> mappings;
    for (const auto& mapping : description.at("artifactMappings")) {
        if (!has_string(mapping, "identity") || !has_string(mapping, "component") ||
            !has_string(mapping, "type") || !has_string(mapping, "installedPath"))
            return failure("artifact_export_mapping", "Each mapping requires identity, component, type, and installedPath strings");
        const auto identity = mapping.at("identity").get<string>();
        const auto installed = mapping.at("installedPath").get<string>();
        if (!safe_relative_path(installed))
            return failure("artifact_export_path", "installedPath must be an explicit relocatable relative path");
        if (!mappings.emplace(identity, &mapping).second)
            return failure("artifact_export_mapping", "Artifact mapping identities must be unique");
        if (!description.at("components").contains(mapping.at("component").get<string>()))
            return failure("artifact_export_component", "Every mapped public component must be declared in description.components");
    }

    Json package_description = description;
    Json components = description.at("components");
    std::set<std::pair<string, string>> destinations;
    std::map<string, string> component_types;
    Strings configurations;
    if (description.contains("configurations")) {
        if (!description.at("configurations").is_array()) return failure("artifact_export_configuration", "Configurations must be an array of nonempty names");
        for (const auto& name : description.at("configurations")) {
            if (!name.is_string() || name.get_ref<const string&>().empty()) return failure("artifact_export_configuration", "Configurations must be an array of nonempty names");
            configurations.push_back(name.get<string>());
        }
    }
    for (const auto& artifact : report->at("artifacts")) {
        const auto identity = artifact_identity(artifact);
        const auto found = mappings.find(identity);
        if (identity.empty() || found == mappings.end())
            return failure("artifact_export_mapping", "Every reported product requires an explicit identity mapping");
        const Json& mapping = *found->second;
        const auto component = mapping.at("component").get<string>();
        Json& exported = components.at(component);
        if (!exported.is_object())
            return failure("artifact_export_component", "Component declarations must be objects");
        // Preserve declared includes, definitions and dependencies while attaching
        // the artifact's public type and install location from the explicit map.
        const auto type = mapping.at("type").get<string>();
        if (const auto prior = component_types.find(component); prior != component_types.end() && prior->second != type)
            return failure("artifact_export_component", "A component cannot change its artifact type by configuration");
        component_types[component] = type; exported["type"] = type;
        const auto configuration = has_string(artifact, "configuration") ? artifact.at("configuration").get<string>() :
            has_string(*report, "configuration") ? report->at("configuration").get<string>() : string{};
        if (!destinations.emplace(component, configuration).second)
            return failure("artifact_export_mapping", "Multiple products map to the same component/configuration");
        Json attributes{{"location", "@prefix@/" + mapping.at("installedPath").get<string>()}};
        // PE link artifacts may name their import library separately. It must be
        // supplied in the mapping as another explicit installed relative path.
        if (mapping.contains("importLibrary")) {
            if (!mapping.at("importLibrary").is_string() ||
                !safe_relative_path(mapping.at("importLibrary").get<string>()))
                return failure("artifact_export_path", "importLibrary must be an explicit relocatable relative path");
            attributes["link_location"] = "@prefix@/" + mapping.at("importLibrary").get<string>();
        }
        if (configuration.empty()) exported.update(attributes);
        else {
            if (!exported.contains("configurations")) exported["configurations"] = Json::object();
            if (!exported.at("configurations").is_object()) return failure("artifact_export_component", "Component configurations must be an object");
            if (!exported["configurations"].contains(configuration)) exported["configurations"][configuration] = Json::object();
            exported["configurations"][configuration].update(attributes);
            if (std::find(configurations.begin(), configurations.end(), configuration) == configurations.end()) configurations.push_back(configuration);
        }
        if (!exported.contains("x_cx_artifacts")) exported["x_cx_artifacts"] = Json::array();
        exported["x_cx_artifacts"].push_back({{"identity", identity}, {"configuration", configuration}, {"declaration", artifact}});
    }
    package_description["components"] = std::move(components);
    if (!configurations.empty()) package_description["configurations"] = configurations;

    if (report->contains("targetTriple")) {
        Json platform = package_description.value("platform", Json::object());
        if (!platform.is_object()) platform = Json::object();
        platform["triple"] = report->at("targetTriple");
        package_description["platform"] = std::move(platform);
    }
    return export_package(package_description);
}

} // namespace cx::cps
