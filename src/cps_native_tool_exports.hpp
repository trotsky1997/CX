// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"
#include "cps_install_package_layout.hpp"

#include <vector>

namespace cx::cps {

// Explicit selection of a host-built executable/tool node to export into a
// public CPS installation without launching it or merging its host target into
// the exported target runtime closure.
struct HostToolExportSpec {
    string node;
    string package;
    string component;
    Path destination; // Prefix-relative installed path, e.g. bin/codegen.
    string source_configuration;
    string configuration;
    Strings attach_to_components;
    Json host_platform = Json::object();
    bool include_in_default_components = false;
};

// Validated host-tool artifact observed in a produced cx-build-artifacts/1
// report together with its relocatable CPS installation location.
struct ObservedHostTool {
    string node;
    string package;
    string component;
    string version;
    string kind;
    string role;
    string host_target;
    string host_triple;
    string source_configuration;
    string configuration;
    Path observed_path;
    Path destination;
    string relocatable_path; // @prefix@/...
    Json host_platform = Json::object();
    Json source_record = Json::object();
};

// Target-side runtime closure extracted strictly from role=="target" nodes
// and runtime dependencies; host tools and tool edges remain excluded.
struct TargetRuntimeClosure {
    string target;
    string target_triple;
    Strings runtime_nodes;
    Strings excluded_host_nodes;
    std::vector<Path> runtime_artifacts;
};

struct NativeToolPackageExport {
    string package;
    Path prefix;
    Path descriptor; // Prefix-relative, e.g. lib/cps/Foo/Foo.cps.
    std::vector<ObservedHostTool> tools;
    TargetRuntimeClosure target_runtime_closure;
    Json host_targets = Json::array();
    PackageLayoutExport layout_export;
};

// Validate and resolve one explicitly selected host-tool node against an
// observed cx-build-artifacts/1 report. Rejects target-role or non-executable
// artifacts and non-relocatable destinations. Never launches any process.
Result<ObservedHostTool> select_host_tool_artifact(
    const HostToolExportSpec& spec,
    const Json& artifact_report);

// Extract target runtime closure from root_target_nodes while preserving host
// tools and host targets separate from the target runtime closure.
Result<TargetRuntimeClosure> extract_target_runtime_closure(
    const Json& artifact_report,
    const Strings& root_target_nodes);

// Attach explicitly selected host-tool exports to an existing package layout
// export, emitting relocatable @prefix@/... tool paths into CPS components and
// install_manifest while keeping host target separate from target runtime
// closure.
Result<NativeToolPackageExport> export_native_tool_package(
    const PackageLayoutExport& base_export,
    const std::vector<HostToolExportSpec>& tool_specs,
    const Json& artifact_report,
    const Strings& target_root_nodes = {});

// Combined target-layout and host-tool export from a NativePackageLayout,
// explicit host-tool selections, and an observed artifact report.
Result<NativeToolPackageExport> export_native_package_with_tools(
    const NativePackageLayout& target_layout,
    const std::vector<HostToolExportSpec>& tool_specs,
    const Json& artifact_report);

// Export host tools across multiple workspace packages, matching each tool's
// package against base_exports or producing a standalone host-tool package.
Result<std::vector<NativeToolPackageExport>> export_workspace_tool_exports(
    const std::vector<PackageLayoutExport>& base_exports,
    const std::vector<HostToolExportSpec>& tool_specs,
    const Json& artifact_report);

// Attach validated host-tool exports and separated target runtime closure
// metadata to a workspace installation JSON document.
Result<Json> attach_workspace_tool_exports(
    const Json& workspace_installation,
    const std::vector<HostToolExportSpec>& tool_specs,
    const Json& artifact_report,
    const Path& prefix);

// Materialize a cx::cps::Package from an exported NativeToolPackageExport using
// merge_documents and parse_package so ordinary CPS resolution can run on it.
Result<Package> load_exported_package(
    const NativeToolPackageExport& exported,
    Limits limits = {});

// Select and resolve components from an exported package via the ordinary CPS
// resolver (cx::cps::resolve), returning expanded relocatable tool paths.
Result<Resolution> resolve_exported_package_tools(
    const NativeToolPackageExport& exported,
    const Strings& requested_components,
    const ResolveOptions& options = {});

} // namespace cx::cps
