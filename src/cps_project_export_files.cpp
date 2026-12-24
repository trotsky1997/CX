// SPDX-License-Identifier: Apache-2.0
#include "cps_project_export_files.hpp"

#include "cps_public_components.hpp"

namespace cx::cps {
namespace {

Result<Json> failure(string code, string message) {
    return std::unexpected(Error{std::move(code), std::move(message), {}});
}

bool has_string(const Json& value, const char* key) {
    return value.is_object() && value.contains(key) && value.at(key).is_string();
}

} // namespace

Result<Json> project_export_files(const Json& manifest,
                                  const Json& installation,
                                  const Json& artifact_report,
                                  const Json& artifact_description) {
    auto package_result = public_components(manifest, installation);
    if (!package_result) return std::unexpected(package_result.error());

    Json description = *package_result;
    if (!artifact_description.is_object() || !artifact_description.contains("artifactMappings") ||
        !artifact_description.contains("components") || !artifact_description.at("components").is_object())
        return failure("project_export_files_mapping", "Artifact description requires explicit mappings and component declarations");
    for (const auto* field : {"name", "version", "cps_path", "prefix"})
        if (artifact_description.contains(field) && description.contains(field) && artifact_description.at(field) != description.at(field))
            return failure("project_export_files_identity", string("Public installation and artifact mapping differ in ") + field);
    description["artifactMappings"] = artifact_description.at("artifactMappings");
    for (const auto& [name, attributes] : artifact_description.at("components").items()) {
        if (!attributes.is_object() || !description.at("components").contains(name))
            return failure("project_export_files_component", "Artifacts must map to actual public component declarations");
        description["components"][name].update(attributes);
    }
    auto artifact_result = artifact_export(artifact_report, description);
    if (!artifact_result) return std::unexpected(artifact_result.error());

    Json package = std::move(*artifact_result);
    if (!package.is_object())
        return failure("project_export_files_output", "CPS exporters must return JSON objects");

    // The same primary descriptor owns both public usage and installed artifact
    // configuration locations, so the ordinary CPS loader consumes them together.
    Json records = Json::array();
    string package_name;
    if (has_string(package, "name")) package_name = package.at("name").get<string>();
    if (package_name.empty())
        return failure("project_export_files_name", "The public package must have a string name");
    if (package_name == "." || package_name == ".." || package_name.find_first_of("/\\:") != string::npos || package_name.find('\0') != string::npos)
        return failure("project_export_files_name", "The public package name must be one local descriptor filename stem");

    records.push_back(Json{{"path", package_name + ".cps"},
                           {"content", package.dump(2) + "\n"}});
    return records;
}

} // namespace cx::cps
