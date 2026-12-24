// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"
#include "cps_native_module_requirements.hpp"

#include <optional>
#include <vector>

namespace cx::cps { struct PackageConfigurationLayout; }
namespace cx::cps::bmi_delivery {

// Explicit compiler, target, and ABI identity for a native C++ module or BMI/IFC.
// Neither compiler nor ABI is ever inferred from filenames or suffixes.
struct ModuleCompilerIdentity {
    string compiler;
    string compiler_version;
    string target;
    string abi;
    string cpp_standard;
    string stdlib;
    string bmi_format;
    Json extra = Json::object();
};

// One observed module build artifact produced by a native build report.
struct ObservedModuleArtifact {
    string node;
    string target;
    string configuration;
    string role;
    string module_name;
    native_modules::FileKind kind = native_modules::FileKind::prebuilt_bmi;
    Path path;
    bool present = true;
    std::optional<ModuleCompilerIdentity> identity;
    Json source_record = Json::object();
};

// Explicit compile and module-import requirements for a declared module.
struct ModuleRequirements {
    Strings imported_modules;
    Strings compile_features;
    Strings compile_definitions;
    Strings compile_flags;
    Strings includes;
    bool header_unit = false;
};

// Explicit mapping from a native build node and observed module artifact to a
// relocatable prefix-relative CPS install destination and component.
struct DeclaredModuleMapping {
    string component;
    string configuration;
    string source_configuration;
    string node;
    string module_name;
    native_modules::FileKind kind = native_modules::FileKind::prebuilt_bmi;
    Path destination;
    std::optional<Path> expected_observed_path;
    ModuleCompilerIdentity identity;
    ModuleRequirements requirements;
};

// Configuration-independent module spec paired with PackageConfigurationLayout
// via bind_module_layout.
struct DeclaredModuleSpec {
    string component;
    string node;
    string module_name;
    native_modules::FileKind kind = native_modules::FileKind::prebuilt_bmi;
    std::optional<Path> expected_observed_path;
    ModuleCompilerIdentity identity;
    ModuleRequirements requirements;
};

struct ModuleDeliveryRequest {
    string package;
    string version;
    Path prefix;
    bool verify_observed_files_exist = false;
    std::vector<DeclaredModuleMapping> modules;
    Json base_components = Json::object();
};

struct ModuleInstallMapping {
    string component;
    string configuration;
    string source_configuration;
    string node;
    string module_name;
    native_modules::FileKind kind = native_modules::FileKind::prebuilt_bmi;
    Path observed_path;
    Path destination;
    string cps_location;
    ModuleCompilerIdentity identity;
    ModuleRequirements requirements;
    Json observed_record = Json::object();
};

struct ModuleDeliveryResult {
    string package;
    string version;
    std::vector<ModuleInstallMapping> install_mappings;
    Json file_sets = Json::array();
    Json components = Json::object();
    Json cps_package = Json::object();
    Json install_manifest = Json::object();
};

// Parses explicit module build records from an observed native artifact_report
// JSON (array or object containing "artifacts", "modules", or "records").
// Non-module native artifacts are skipped; module records without an explicit
// kind or unambiguous module role are rejected without suffix inspection.
Result<std::vector<ObservedModuleArtifact>> parse_observed_module_artifacts(
    const Json& artifact_report);

// Binds explicit module specs against a PackageConfigurationLayout's node
// destinations and source_configuration -> configuration mapping.
Result<std::vector<DeclaredModuleMapping>> bind_module_layout(
    const PackageConfigurationLayout& layout,
    const std::vector<DeclaredModuleSpec>& specs);

// Validates declared module mappings against observed native build artifacts,
// enforces relocatable destinations and compiler/ABI/configuration identity,
// rejects missing observed module files or mismatches without manufacturing
// artifacts, and returns install mappings plus ordinary CPS module file_sets
// and component maps.
Result<ModuleDeliveryResult> deliver_native_modules(
    const ModuleDeliveryRequest& request,
    const std::vector<ObservedModuleArtifact>& observed);

// Overload accepting a raw native artifact_report JSON.
Result<ModuleDeliveryResult> deliver_native_modules(
    const ModuleDeliveryRequest& request,
    const Json& artifact_report);

// Converts delivered modules for one (component, configuration) into explicit
// native_modules::DeclaredFile entries for consumer requirements selection.
Result<std::vector<native_modules::DeclaredFile>> declared_module_files(
    const ModuleDeliveryResult& delivery,
    const string& component,
    const string& configuration,
    const Path& prefix = {});

// Builds ordinary cps::Usage for one delivered (component, configuration).
Result<Usage> module_component_usage(
    const ModuleDeliveryResult& delivery,
    const string& component,
    const string& configuration);

} // namespace cx::cps::bmi_delivery
