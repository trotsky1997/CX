// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace cx::upstream_native {

// Input is already parsed by the caller. No XML, archive, script or network
// processing occurs in this adapter. Strings retain their supplied spelling.
enum class NuspecDependencyKind {
    package,
    framework_assembly,
    prerequisite
};

struct NuspecDependency {
    std::string id;
    std::string range;
    NuspecDependencyKind kind = NuspecDependencyKind::package;
};

struct NuspecDependencyGroup {
    // Absence denotes an unqualified group. An explicitly empty string is
    // rejected. An empty dependencies vector denotes a real empty group.
    std::optional<std::string> target_framework;
    std::vector<NuspecDependency> dependencies;
};

struct ChocolateyNuspecMetadata {
    std::string id;
    std::string version;
    std::string description;
    // Opaque caller-supplied artifact coordinate, such as a local package key.
    // It is never opened or interpreted as a URL.
    std::string artifact_coordinate;
    std::vector<std::string> target_frameworks;
    std::vector<NuspecDependencyGroup> dependency_groups;
};

struct NuspecMetadataBounds {
    std::size_t max_string_bytes = 65536;
    std::size_t max_total_string_bytes = 1048576;
    std::size_t max_frameworks = 128;
    std::size_t max_groups = 256;
    std::size_t max_dependencies = 4096;
};

struct ChocolateyNuspecProjection {
    std::string name;
    std::string version;
    std::string native_id;
    Json revision = Json::object();
    Json variant = Json::object();
    Json dependencies = Json::array();
    Json metadata = Json::object();
};

// Throws std::invalid_argument for unsupported or invalid typed input, and
// std::length_error for exceeded bounds. Version ranges remain native text;
// this adapter does not implement NuGet version resolution or framework matching.
ChocolateyNuspecProjection project_chocolatey_nuspec(
    const ChocolateyNuspecMetadata&, const NuspecMetadataBounds& = {});

// Caller integration: construct CollectionBuilder with the supplied local
// CollectionInput, provider "chocolatey" and the catalog Bounds. Call this
// once per parsed nuspec with its logical source path, then call finish with
// the desired snapshot scope. Validation completes before builder.add runs.
void collect_chocolatey_nuspec_metadata(
    CollectionBuilder&, const ChocolateyNuspecMetadata&,
    const std::string& source_path, const NuspecMetadataBounds& = {});

} // namespace cx::upstream_native
