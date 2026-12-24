// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_install_manifest.hpp"
#include "cps_native_file_delivery.hpp"
#include "cps_native_bmi_delivery.hpp"

#include <vector>

namespace cx::cps {

// One explicit association between a native build node and its installed name.
// Destination is relative to the package installation prefix.
struct PackageArtifactBinding {
    string node;
    Path destination;
    Path link_destination{};
    std::map<string,Path> debug_destinations{};
};
struct PackageRuntimeStage {
    string node;
    string configuration;
    Path destination;
};

// source_configuration matches the native report verbatim (for example, dev).
// configuration is the public CPS spelling (for example, Debug).
struct PackageConfigurationLayout {
    string source_configuration;
    string configuration;
    std::vector<PackageArtifactBinding> artifacts;
};

// Explicit association with a target application and its installed resource root.
// staged_root is the managed application resource directory in the native build.
struct PackageResourceBinding {
    string package;
    string component;
    string node;
    string target;
    string source_configuration;
    string configuration;
    Path staged_root;
    Path destination; // Relative to the package prefix.
};

struct NativePackageLayout {
    string package;
    string version;
    Path prefix;
    Path descriptor; // Prefix-relative, for example lib/cps/Foo/Foo.cps.
    // An unsplit CPS description containing the public usage requirements and
    // component declarations. Native locations are supplied by the bindings.
    Json description;
    std::vector<PackageConfigurationLayout> configurations;
    std::vector<PackageRuntimeStage> runtime_stages{};
    Path source_root{};
    std::vector<NativePublicFile> public_files{};
    string target{};
    std::vector<bmi_delivery::DeclaredModuleMapping> modules{};
    // Keys are component@public-configuration; every generated metadata
    // document has an explicitly selected prefix-relative destination.
    std::map<string,Path> module_metadata_destinations{};
    Json external_runtime = Json::array();
    Json host_tools = Json::array();
    std::vector<PackageResourceBinding> resources{};
};

struct PackageLayoutDocument {
    Path destination; // Relative to the installation prefix.
    Json document;
    // Observed native records used by this document, including node, path,
    // configuration, role, target and source identity. Empty for the master.
    std::vector<Json> sources;
};

struct PackageLayoutExport {
    string package;
    Path prefix;
    Json install_manifest;
    std::vector<PackageLayoutDocument> documents;
};

// Owning export. Throws std::invalid_argument for invalid/unsupported input.
// Binary/module mappings require explicitly observed completed products.
// Explicit public_files inspect only their declared paths and ancestors; the
// exporter never copies files, creates directories or runs producers.
//
// Caller integration: pass native_artifact_report(...) and one layout per
// package. Populate description from project_export_files(...) when available,
// using its public usage declarations. Bind each configuration's plan node to
// its actual prefix-relative destination. Schedule documents for deployment
// separately, using destination and document. install_manifest describes the
// observed artifacts; it does not claim generated documents were installed.
//
// Supported native kinds are static, shared, app, executable and tool. A shared
// product may bind a separately observed import library and explicit debug
// products. Runtime stages consume actual native graph relationships separately.
std::vector<PackageLayoutExport> export_native_package_layouts(
    const std::vector<NativePackageLayout>& packages, const Json& artifact_report);

} // namespace cx::cps
