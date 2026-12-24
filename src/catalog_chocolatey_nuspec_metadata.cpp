// SPDX-License-Identifier: Apache-2.0
#include "catalog_chocolatey_nuspec_metadata.hpp"

#include <stdexcept>

namespace cx::upstream_native {
namespace {

class StringBudget {
    const NuspecMetadataBounds& bounds_;
    std::size_t used_ = 0;
public:
    explicit StringBudget(const NuspecMetadataBounds& bounds) : bounds_(bounds) {}

    void check(const std::string& value, bool required) {
        if (required && value.empty())
            throw std::invalid_argument("empty required nuspec field");
        if (value.size() > bounds_.max_string_bytes ||
            used_ > bounds_.max_total_string_bytes ||
            value.size() > bounds_.max_total_string_bytes - used_)
            throw std::length_error("nuspec string budget exceeded");
        if (value.find('\0') != std::string::npos)
            throw std::invalid_argument("NUL in nuspec field");
        used_ += value.size();
    }
};

const char* role_name(NuspecDependencyKind kind) {
    switch (kind) {
    case NuspecDependencyKind::package: return "package";
    case NuspecDependencyKind::framework_assembly: return "framework_assembly";
    case NuspecDependencyKind::prerequisite: return "prerequisite";
    }
    throw std::invalid_argument("unsupported nuspec dependency kind");
}

} // namespace

ChocolateyNuspecProjection project_chocolatey_nuspec(
    const ChocolateyNuspecMetadata& input, const NuspecMetadataBounds& bounds) {
    if (input.target_frameworks.size() > bounds.max_frameworks ||
        input.dependency_groups.size() > bounds.max_groups)
        throw std::length_error("nuspec framework or group limit exceeded");

    StringBudget budget(bounds);
    budget.check(input.id, true);
    budget.check(input.version, true);
    budget.check(input.description, false);
    budget.check(input.artifact_coordinate, true);
    for (const auto& framework : input.target_frameworks)
        budget.check(framework, true);

    std::size_t count = 0;
    for (const auto& group : input.dependency_groups) {
        if (group.target_framework) budget.check(*group.target_framework, true);
        if (group.dependencies.size() > bounds.max_dependencies - count)
            throw std::length_error("nuspec dependency limit exceeded");
        count += group.dependencies.size();
        for (const auto& dep : group.dependencies) {
            budget.check(dep.id, true);
            // An absent range is represented by an empty string. Preserve it
            // without assigning a version constraint on the caller's behalf.
            budget.check(dep.range, false);
            (void)role_name(dep.kind);
        }
    }

    ChocolateyNuspecProjection result;
    result.name = input.id;
    result.native_id = input.id;
    result.version = input.version;
    result.metadata["description"] = input.description;
    result.metadata["artifact_coordinate"] = input.artifact_coordinate;
    result.metadata["target_frameworks"] = input.target_frameworks;
    result.metadata["dependency_groups"] = Json::array();

    // Keep groups, including empty groups, in their original order. The flat
    // catalog dependency list also carries group scope and prerequisite role.
    for (std::size_t i = 0; i < input.dependency_groups.size(); ++i) {
        const auto& group = input.dependency_groups[i];
        Json framework = group.target_framework ? Json(*group.target_framework) : Json(nullptr);
        Json members = Json::array();
        for (const auto& dep : group.dependencies) {
            Json row = Json::object();
            row["name"] = dep.id;
            row["requirement"] = dep.range;
            row["role"] = role_name(dep.kind);
            row["target_framework"] = framework;
            row["group_index"] = i;
            members.push_back(row);
            result.dependencies.push_back(row);
        }
        Json group_row = Json::object();
        group_row["target_framework"] = framework;
        group_row["dependencies"] = members;
        result.metadata["dependency_groups"].push_back(group_row);
    }
    return result;
}

void collect_chocolatey_nuspec_metadata(
    CollectionBuilder& builder, const ChocolateyNuspecMetadata& input,
    const std::string& source_path, const NuspecMetadataBounds& bounds) {
    if (source_path.empty() || source_path.find('\0') != std::string::npos)
        throw std::invalid_argument("invalid nuspec source path");
    auto record = project_chocolatey_nuspec(input, bounds);
    builder.add(record.name, record.version, "nuspec:" + Json::array({record.native_id, record.version}).dump(), record.revision,
                record.variant, record.dependencies, record.metadata, source_path);
}

} // namespace cx::upstream_native
