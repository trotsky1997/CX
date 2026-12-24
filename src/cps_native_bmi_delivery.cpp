// SPDX-License-Identifier: Apache-2.0
#include "cps_native_bmi_delivery.hpp"
#include "cps_install_package_layout.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>
#include <tuple>
#include <utility>

namespace cx::cps::bmi_delivery {
namespace {

using native_modules::FileKind;

std::unexpected<Error> make_error(string code, string message, Path source = {}) {
    return std::unexpected(Error{std::move(code), std::move(message), std::move(source)});
}

string file_kind_string(FileKind kind) {
    switch (kind) {
    case FileKind::source_module:
        return "source_module";
    case FileKind::prebuilt_bmi:
        return "prebuilt_bmi";
    }
    return "prebuilt_bmi";
}

std::optional<FileKind> parse_explicit_kind(const string& value) {
    if (value == "prebuilt_bmi") {
        return FileKind::prebuilt_bmi;
    }
    if (value == "source_module") {
        return FileKind::source_module;
    }
    return std::nullopt;
}

bool is_non_module_kind_or_role(const string& value) {
    return value == "static" || value == "shared" || value == "app" ||
           value == "executable" || value == "tool" || value == "object" ||
           value == "archive" || value == "dylib" || value == "primary" ||
           value == "library" || value == "import_library" || value == "debug" ||
           value == "pdb" || value == "runtime" || value == "link" ||
           value == "header";
}

std::optional<FileKind> parse_explicit_module_role(const string& role) {
    if (role == "prebuilt_bmi" || role == "module_bmi" || role == "bmi" ||
        role == "ifc") {
        return FileKind::prebuilt_bmi;
    }
    if (role == "source_module" || role == "module_interface" ||
        role == "module_source") {
        return FileKind::source_module;
    }
    return std::nullopt;
}

Result<string> optional_string_field(const Json& obj, const char* key,
                                     const Path& source = {}) {
    if (!obj.contains(key)) {
        return string{};
    }
    if (!obj.at(key).is_string()) {
        return make_error("invalid_artifact_record",
                          string{"expected string field '"} + key + "'", source);
    }
    return obj.at(key).get<string>();
}

Result<ModuleCompilerIdentity> parse_identity_object(const Json& obj,
                                                     const Path& source) {
    if (!obj.is_object()) {
        return make_error("invalid_artifact_record",
                          "identity must be a JSON object", source);
    }

    ModuleCompilerIdentity id;
    auto read_into = [&](const char* key, string& target) -> Result<void> {
        auto val = optional_string_field(obj, key, source);
        if (!val) {
            return std::unexpected(val.error());
        }
        target = std::move(*val);
        return {};
    };

    if (auto r = read_into("compiler", id.compiler); !r) return std::unexpected(r.error());
    if (auto r = read_into("compiler_version", id.compiler_version); !r) return std::unexpected(r.error());
    if (auto r = read_into("target", id.target); !r) return std::unexpected(r.error());
    if (auto r = read_into("abi", id.abi); !r) return std::unexpected(r.error());
    if (auto r = read_into("cpp_standard", id.cpp_standard); !r) return std::unexpected(r.error());
    if (auto r = read_into("stdlib", id.stdlib); !r) return std::unexpected(r.error());
    if (auto r = read_into("bmi_format", id.bmi_format); !r) return std::unexpected(r.error());
    if (id.bmi_format.empty()) {
        if (auto r = read_into("format", id.bmi_format); !r) return std::unexpected(r.error());
    }

    static const std::set<string> kKnownKeys{
        "compiler", "compiler_version", "target", "abi",
        "cpp_standard", "stdlib", "bmi_format", "format"};
    for (const auto& [k, v] : obj.items()) {
        if (!kKnownKeys.contains(k)) {
            id.extra[k] = v;
        }
    }
    return id;
}

Result<string> normalize_relocatable_destination(const Path& destination) {
    if (destination.empty()) {
        return make_error("invalid_destination",
                          "module install destination must not be empty");
    }

    const string raw = destination.generic_string();
    const string raw_native = destination.string();
    if (raw.empty()) {
        return make_error("invalid_destination",
                          "module install destination must not be empty",
                          destination);
    }

    if (destination.is_absolute() || destination.has_root_name() ||
        destination.has_root_directory() || raw.front() == '/' ||
        raw.front() == '\\' || raw_native.front() == '\\' ||
        (raw.size() >= 2 &&
         std::isalpha(static_cast<unsigned char>(raw[0])) && raw[1] == ':')) {
        return make_error("non_relocatable_destination",
                          "module destination must be prefix-relative, not absolute",
                          destination);
    }

    if (raw.starts_with("@prefix@")) {
        return make_error("non_relocatable_destination",
                          "module destination must be prefix-relative without '@prefix@'",
                          destination);
    }

    if (raw.back() == '/' || raw.back() == '\\' ||
        (!raw_native.empty() && raw_native.back() == '\\')) {
        return make_error("invalid_destination",
                          "module destination must identify a file, not a directory",
                          destination);
    }

    std::vector<string> segments;
    std::size_t start = 0;
    while (start <= raw.size()) {
        const std::size_t slash = raw.find('/', start);
        const std::size_t end = (slash == string::npos) ? raw.size() : slash;
        const string seg = raw.substr(start, end - start);
        if (seg == "..") {
            return make_error("non_relocatable_destination",
                              "module destination must not escape the install prefix with '..'",
                              destination);
        }
        if (!seg.empty() && seg != ".") {
            segments.push_back(seg);
        }
        if (slash == string::npos) {
            break;
        }
        start = slash + 1;
    }

    if (segments.empty()) {
        return make_error("invalid_destination",
                          "module destination must contain a relative file path",
                          destination);
    }

    string normalized;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        if (i > 0) {
            normalized.push_back('/');
        }
        normalized += segments[i];
    }
    return normalized;
}

string normalize_comparable_path(const Path& p) {
    return p.lexically_normal().generic_string();
}

Json identity_to_json(const ModuleCompilerIdentity& id) {
    Json out = Json::object();
    if (!id.compiler.empty()) out["compiler"] = id.compiler;
    if (!id.compiler_version.empty()) out["compiler_version"] = id.compiler_version;
    if (!id.target.empty()) out["target"] = id.target;
    if (!id.abi.empty()) out["abi"] = id.abi;
    if (!id.cpp_standard.empty()) out["cpp_standard"] = id.cpp_standard;
    if (!id.stdlib.empty()) out["stdlib"] = id.stdlib;
    if (!id.bmi_format.empty()) out["bmi_format"] = id.bmi_format;
    if (id.extra.is_object()) {
        for (const auto& [k, v] : id.extra.items()) {
            if (!out.contains(k)) {
                out[k] = v;
            }
        }
    }
    return out;
}

Result<ModuleCompilerIdentity> reconcile_identity(
    const ModuleCompilerIdentity& declared,
    const std::optional<ModuleCompilerIdentity>& observed,
    const Path& source) {
    if (declared.compiler.empty()) {
        return make_error("missing_compiler_identity",
                          "declared module must specify compiler identity",
                          source);
    }
    if (declared.abi.empty()) {
        return make_error("missing_abi_identity",
                          "declared module must specify explicit ABI identity",
                          source);
    }
    if (!declared.extra.is_null() && !declared.extra.is_object()) {
        return make_error("invalid_identity",
                          "declared identity extra attributes must be a JSON object",
                          source);
    }

    ModuleCompilerIdentity merged = declared;
    if (!observed.has_value()) {
        return merged;
    }

    auto check_or_retain = [&](const string& obs_val, string& decl_val,
                               const char* code, const char* field) -> Result<void> {
        if (obs_val.empty()) {
            return {};
        }
        if (decl_val.empty()) {
            decl_val = obs_val;
            return {};
        }
        if (decl_val != obs_val) {
            return make_error(code,
                              string{"observed module "} + field + " '" + obs_val +
                                  "' does not match declared '" + decl_val + "'",
                              source);
        }
        return {};
    };

    if (auto r = check_or_retain(observed->abi, merged.abi,
                                 "abi_mismatch", "ABI"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = check_or_retain(observed->compiler, merged.compiler,
                                 "identity_mismatch", "compiler"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = check_or_retain(observed->compiler_version, merged.compiler_version,
                                 "identity_mismatch", "compiler_version"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = check_or_retain(observed->target, merged.target,
                                 "identity_mismatch", "target"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = check_or_retain(observed->cpp_standard, merged.cpp_standard,
                                 "identity_mismatch", "cpp_standard"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = check_or_retain(observed->stdlib, merged.stdlib,
                                 "identity_mismatch", "stdlib"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = check_or_retain(observed->bmi_format, merged.bmi_format,
                                 "identity_mismatch", "bmi_format"); !r) {
        return std::unexpected(r.error());
    }

    if (observed->extra.is_object()) {
        if (!merged.extra.is_object()) {
            merged.extra = Json::object();
        }
        for (const auto& [k, v] : observed->extra.items()) {
            if (merged.extra.contains(k)) {
                if (merged.extra.at(k) != v) {
                    return make_error("identity_mismatch",
                                      "observed identity attribute '" + k +
                                          "' does not match declared value",
                                      source);
                }
            } else {
                merged.extra[k] = v;
            }
        }
    }

    return merged;
}

Result<const ObservedModuleArtifact*> resolve_observed_artifact(
    const DeclaredModuleMapping& decl,
    const std::vector<ObservedModuleArtifact>& observed,
    bool verify_on_disk) {
    const string effective_src_cfg = decl.source_configuration.empty()
                                         ? decl.configuration
                                         : decl.source_configuration;

    std::vector<const ObservedModuleArtifact*> candidates;
    for (const auto& item : observed) {
        if (item.node == decl.node) {
            candidates.push_back(&item);
        }
    }
    if (candidates.empty()) {
        return make_error("missing_observed_module",
                          "no observed build artifact found for node '" + decl.node + "'",
                          decl.destination);
    }

    auto filter = [&](auto pred) {
        std::vector<const ObservedModuleArtifact*> next;
        for (const auto* item : candidates) {
            if (pred(*item)) {
                next.push_back(item);
            }
        }
        candidates = std::move(next);
    };

    filter([&](const ObservedModuleArtifact& item) {
        return item.configuration == effective_src_cfg;
    });
    if (candidates.empty()) {
        return make_error("configuration_mismatch",
                          "observed artifact for node '" + decl.node +
                              "' does not match source configuration '" +
                              effective_src_cfg + "'",
                          decl.destination);
    }

    filter([&](const ObservedModuleArtifact& item) {
        return item.module_name.empty() || item.module_name == decl.module_name;
    });
    if (candidates.empty()) {
        return make_error("module_name_mismatch",
                          "observed artifact for node '" + decl.node +
                              "' does not match module '" + decl.module_name + "'",
                          decl.destination);
    }

    filter([&](const ObservedModuleArtifact& item) {
        return item.kind == decl.kind;
    });
    if (candidates.empty()) {
        return make_error("kind_mismatch",
                          "observed artifact for node '" + decl.node +
                              "' does not match declared kind '" +
                              file_kind_string(decl.kind) + "'",
                          decl.destination);
    }

    if (decl.expected_observed_path.has_value()) {
        const string expected_norm =
            normalize_comparable_path(*decl.expected_observed_path);
        filter([&](const ObservedModuleArtifact& item) {
            return normalize_comparable_path(item.path) == expected_norm;
        });
        if (candidates.empty()) {
            return make_error("observed_path_mismatch",
                              "observed artifact path for node '" + decl.node +
                                  "' does not match expected path '" +
                                  expected_norm + "'",
                              *decl.expected_observed_path);
        }
    }

    if (candidates.size() > 1) {
        return make_error("ambiguous_observed_module",
                          "multiple observed artifacts match node '" + decl.node +
                              "' and module '" + decl.module_name + "'",
                          decl.destination);
    }

    const ObservedModuleArtifact* matched = candidates.front();
    if (!matched->present || matched->path.empty()) {
        return make_error("missing_observed_file",
                          "observed artifact for node '" + decl.node +
                              "' has a missing or unbuilt file",
                          matched->path);
    }

    if (verify_on_disk) {
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(matched->path, ec);
        if (ec || !std::filesystem::is_regular_file(status)) {
            return make_error("missing_observed_file",
                              "observed module file does not exist as a regular file",
                              matched->path);
        }
    }

    return matched;
}

void merge_unique_json_strings(Json& target, const Strings& additions) {
    if (!target.is_array()) {
        target = Json::array();
    }
    std::set<string> seen;
    for (const auto& item : target) {
        if (item.is_string()) {
            seen.insert(item.get<string>());
        }
    }
    for (const auto& val : additions) {
        if (seen.insert(val).second) {
            target.push_back(val);
        }
    }
}

Json to_json_array(const Strings& values) {
    Json arr = Json::array();
    for (const auto& v : values) {
        arr.push_back(v);
    }
    return arr;
}

Json module_entry_json(const ModuleInstallMapping& m) {
    Json entry = Json::object();
    entry["name"] = m.module_name;
    entry["kind"] = file_kind_string(m.kind);
    entry["node"] = m.node;
    entry["location"] = m.cps_location;
    entry["destination"] = m.destination.generic_string();
    entry["header_unit"] = m.requirements.header_unit;
    entry["requires"] = to_json_array(m.requirements.imported_modules);
    if (!m.requirements.compile_features.empty()) {
        entry["compile_features"] = to_json_array(m.requirements.compile_features);
    }
    if (!m.requirements.compile_definitions.empty()) {
        entry["definitions"] = to_json_array(m.requirements.compile_definitions);
    }
    if (!m.requirements.compile_flags.empty()) {
        entry["compile_flags"] = to_json_array(m.requirements.compile_flags);
    }
    if (!m.requirements.includes.empty()) {
        entry["includes"] = to_json_array(m.requirements.includes);
    }
    entry["identity"] = identity_to_json(m.identity);
    return entry;
}

Result<void> validate_declared_mapping(const DeclaredModuleMapping& decl) {
    if (decl.component.empty()) {
        return make_error("invalid_component",
                          "declared module mapping must specify a component name");
    }
    if (decl.configuration.empty()) {
        return make_error("invalid_configuration",
                          "declared module mapping must specify a configuration");
    }
    if (decl.node.empty()) {
        return make_error("invalid_node",
                          "declared module mapping must specify a native build node");
    }
    if (decl.module_name.empty()) {
        return make_error("invalid_module_name",
                          "declared module mapping must specify an explicit module name");
    }
    if (decl.kind == FileKind::prebuilt_bmi && decl.identity.bmi_format.empty()) {
        return make_error("missing_bmi_format",
                          "prebuilt BMI mapping must declare explicit bmi_format (e.g. ifc, pcm, gcm)",
                          decl.destination);
    }
    for (const auto& req : decl.requirements.imported_modules) {
        if (req.empty()) {
            return make_error("invalid_module_requirement",
                              "module requirement must not be empty",
                              decl.destination);
        }
        if (req == decl.module_name) {
            return make_error("invalid_module_requirement",
                              "module '" + decl.module_name + "' cannot import itself",
                              decl.destination);
        }
    }
    return {};
}

Result<void> parse_record_array(const Json& arr,
                                std::vector<ObservedModuleArtifact>& out) {
    if (!arr.is_array()) {
        return make_error("invalid_artifact_report",
                          "artifact report collection must be a JSON array");
    }

    for (const auto& record : arr) {
        if (!record.is_object()) {
            return make_error("invalid_artifact_record",
                              "artifact report record must be a JSON object");
        }

        auto path_val = optional_string_field(record, "path");
        if (!path_val) return std::unexpected(path_val.error());
        const Path record_path(*path_val);

        auto kind_val = optional_string_field(record, "kind", record_path);
        if (!kind_val) return std::unexpected(kind_val.error());

        auto role_val = optional_string_field(record, "role", record_path);
        if (!role_val) return std::unexpected(role_val.error());

        auto module_name_val = optional_string_field(record, "module_name", record_path);
        if (!module_name_val) return std::unexpected(module_name_val.error());
        if (module_name_val->empty()) {
            auto alt = optional_string_field(record, "module", record_path);
            if (!alt) return std::unexpected(alt.error());
            *module_name_val = std::move(*alt);
        }

        std::optional<FileKind> resolved_kind;
        if (!kind_val->empty()) {
            resolved_kind = parse_explicit_kind(*kind_val);
            if (!resolved_kind.has_value()) {
                if (is_non_module_kind_or_role(*kind_val) && module_name_val->empty()) {
                    continue;
                }
                return make_error("invalid_module_kind",
                                  "unsupported module kind '" + *kind_val + "'",
                                  record_path);
            }
        } else if (!role_val->empty()) {
            resolved_kind = parse_explicit_module_role(*role_val);
            if (!resolved_kind.has_value()) {
                if (is_non_module_kind_or_role(*role_val) && module_name_val->empty()) {
                    continue;
                }
                if (module_name_val->empty()) {
                    continue;
                }
                return make_error("missing_module_kind",
                                  "module record role '" + *role_val +
                                      "' does not explicitly declare source_module or prebuilt_bmi",
                                  record_path);
            }
        } else {
            if (module_name_val->empty()) {
                continue;
            }
            return make_error("missing_module_kind",
                              "module record must declare explicit 'kind' or module 'role'",
                              record_path);
        }

        auto node_val = optional_string_field(record, "node", record_path);
        if (!node_val) return std::unexpected(node_val.error());
        if (node_val->empty()) {
            return make_error("invalid_artifact_record",
                              "module artifact record must specify 'node'",
                              record_path);
        }

        auto cfg_val = optional_string_field(record, "configuration", record_path);
        if (!cfg_val) return std::unexpected(cfg_val.error());
        if (cfg_val->empty()) {
            auto alt_cfg = optional_string_field(record, "source_configuration", record_path);
            if (!alt_cfg) return std::unexpected(alt_cfg.error());
            *cfg_val = std::move(*alt_cfg);
        }

        auto target_val = optional_string_field(record, "target", record_path);
        if (!target_val) return std::unexpected(target_val.error());

        bool present = true;
        if (record.contains("present")) {
            if (!record.at("present").is_boolean()) {
                return make_error("invalid_artifact_record",
                                  "'present' must be a boolean", record_path);
            }
            present = record.at("present").get<bool>();
        } else if (record.contains("exists")) {
            if (!record.at("exists").is_boolean()) {
                return make_error("invalid_artifact_record",
                                  "'exists' must be a boolean", record_path);
            }
            present = record.at("exists").get<bool>();
        }

        std::optional<ModuleCompilerIdentity> id;
        if (record.contains("identity")) {
            auto parsed = parse_identity_object(record.at("identity"), record_path);
            if (!parsed) return std::unexpected(parsed.error());
            id = std::move(*parsed);
        }

        ObservedModuleArtifact obs;
        obs.node = std::move(*node_val);
        obs.target = std::move(*target_val);
        obs.configuration = std::move(*cfg_val);
        obs.role = role_val->empty() ? file_kind_string(*resolved_kind) : std::move(*role_val);
        obs.module_name = std::move(*module_name_val);
        obs.kind = *resolved_kind;
        obs.path = record_path;
        obs.present = present;
        obs.identity = std::move(id);
        obs.source_record = record;
        out.push_back(std::move(obs));
    }

    return {};
}

} // namespace

Result<std::vector<ObservedModuleArtifact>> parse_observed_module_artifacts(
    const Json& artifact_report) {
    std::vector<ObservedModuleArtifact> out;

    if (artifact_report.is_array()) {
        if (auto r = parse_record_array(artifact_report, out); !r) {
            return std::unexpected(r.error());
        }
        return out;
    }

    if (!artifact_report.is_object()) {
        return make_error("invalid_artifact_report",
                          "artifact_report must be a JSON array or object");
    }

    bool found_collection = false;
    for (const char* key : {"artifacts", "modules", "records"}) {
        if (artifact_report.contains(key)) {
            found_collection = true;
            if (auto r = parse_record_array(artifact_report.at(key), out); !r) {
                return std::unexpected(r.error());
            }
        }
    }

    if (!found_collection) {
        return make_error("invalid_artifact_report",
                          "artifact_report object must contain 'artifacts', 'modules', or 'records'");
    }
    return out;
}

Result<std::vector<DeclaredModuleMapping>> bind_module_layout(
    const PackageConfigurationLayout& layout,
    const std::vector<DeclaredModuleSpec>& specs) {
    if (layout.configuration.empty()) {
        return make_error("invalid_configuration",
                          "PackageConfigurationLayout must specify public CPS configuration");
    }

    const string source_cfg = layout.source_configuration.empty()
                                  ? layout.configuration
                                  : layout.source_configuration;

    std::map<string, const PackageArtifactBinding*> by_node;
    for (const auto& binding : layout.artifacts) {
        if (binding.node.empty()) {
            return make_error("invalid_layout_binding",
                              "PackageArtifactBinding node must not be empty",
                              binding.destination);
        }
        if (!by_node.emplace(binding.node, &binding).second) {
            return make_error("duplicate_layout_node",
                              "duplicate PackageArtifactBinding for node '" +
                                  binding.node + "'",
                              binding.destination);
        }
    }

    std::vector<DeclaredModuleMapping> result;
    result.reserve(specs.size());
    for (const auto& spec : specs) {
        const auto it = by_node.find(spec.node);
        if (it == by_node.end()) {
            return make_error("missing_layout_binding",
                              "no PackageArtifactBinding found for module node '" +
                                  spec.node + "'");
        }
        DeclaredModuleMapping mapping;
        mapping.component = spec.component;
        mapping.configuration = layout.configuration;
        mapping.source_configuration = source_cfg;
        mapping.node = spec.node;
        mapping.module_name = spec.module_name;
        mapping.kind = spec.kind;
        mapping.destination = it->second->destination;
        mapping.expected_observed_path = spec.expected_observed_path;
        mapping.identity = spec.identity;
        mapping.requirements = spec.requirements;
        result.push_back(std::move(mapping));
    }
    return result;
}

Result<ModuleDeliveryResult> deliver_native_modules(
    const ModuleDeliveryRequest& request,
    const std::vector<ObservedModuleArtifact>& observed) {
    if (request.package.empty()) {
        return make_error("invalid_package",
                          "package name must not be empty");
    }
    if (!request.base_components.is_null() && !request.base_components.is_object()) {
        return make_error("invalid_components",
                          "base_components must be a JSON object");
    }

    ModuleDeliveryResult result;
    result.package = request.package;
    result.version = request.version;
    result.components = request.base_components.is_object()
                            ? request.base_components
                            : Json::object();

    std::set<string> seen_destinations;
    std::set<std::tuple<string, string, string, int>> seen_modules;
    std::map<std::pair<string, string>, string> comp_cfg_source_cfg;

    for (const auto& decl : request.modules) {
        if (auto r = validate_declared_mapping(decl); !r) {
            return std::unexpected(r.error());
        }

        auto norm_dest = normalize_relocatable_destination(decl.destination);
        if (!norm_dest) {
            return std::unexpected(norm_dest.error());
        }
        if (!seen_destinations.insert(*norm_dest).second) {
            return make_error("duplicate_destination",
                              "multiple module mappings target destination '" +
                                  *norm_dest + "'",
                              decl.destination);
        }

        const auto mod_key = std::make_tuple(
            decl.component, decl.configuration, decl.module_name,
            static_cast<int>(decl.kind));
        if (!seen_modules.insert(mod_key).second) {
            return make_error("duplicate_module_mapping",
                              "duplicate module mapping for '" + decl.module_name +
                                  "' in component '" + decl.component +
                                  "' (" + decl.configuration + ")",
                              decl.destination);
        }

        const string effective_src_cfg = decl.source_configuration.empty()
                                             ? decl.configuration
                                             : decl.source_configuration;
        const auto cfg_key = std::make_pair(decl.component, decl.configuration);
        if (const auto it = comp_cfg_source_cfg.find(cfg_key);
            it != comp_cfg_source_cfg.end() && it->second != effective_src_cfg) {
            return make_error("configuration_mismatch",
                              "component '" + decl.component + "' configuration '" +
                                  decl.configuration +
                                  "' maps conflicting source configurations",
                              decl.destination);
        }
        comp_cfg_source_cfg.emplace(cfg_key, effective_src_cfg);

        auto obs = resolve_observed_artifact(
            decl, observed, request.verify_observed_files_exist);
        if (!obs) {
            return std::unexpected(obs.error());
        }

        auto merged_id = reconcile_identity(
            decl.identity, (*obs)->identity, (*obs)->path);
        if (!merged_id) {
            return std::unexpected(merged_id.error());
        }

        ModuleInstallMapping mapping;
        mapping.component = decl.component;
        mapping.configuration = decl.configuration;
        mapping.source_configuration = effective_src_cfg;
        mapping.node = decl.node;
        mapping.module_name = decl.module_name;
        mapping.kind = decl.kind;
        mapping.observed_path = (*obs)->path;
        mapping.destination = Path(*norm_dest);
        mapping.cps_location = "@prefix@/" + *norm_dest;
        mapping.identity = std::move(*merged_id);
        mapping.requirements = decl.requirements;
        mapping.observed_record = (*obs)->source_record;
        result.install_mappings.push_back(std::move(mapping));
    }

    struct FileSetGroup {
        string name;
        string component;
        string configuration;
        string source_configuration;
        FileKind kind;
        ModuleCompilerIdentity identity;
        std::vector<const ModuleInstallMapping*> items;
    };

    std::vector<FileSetGroup> groups;
    std::map<std::tuple<string, string, int, string>, std::size_t> group_index;
    std::map<std::tuple<string, string, int>, std::size_t> base_name_counts;

    for (const auto& m : result.install_mappings) {
        const string id_dump = identity_to_json(m.identity).dump();
        const auto gkey = std::make_tuple(
            m.component, m.configuration, static_cast<int>(m.kind), id_dump);
        auto it = group_index.find(gkey);
        if (it == group_index.end()) {
            const auto name_key = std::make_tuple(
                m.component, m.configuration, static_cast<int>(m.kind));
            const std::size_t ordinal = ++base_name_counts[name_key];
            string fs_name = m.component + "." + m.configuration + "." +
                             file_kind_string(m.kind);
            if (ordinal > 1) {
                fs_name += "." + std::to_string(ordinal);
            }
            group_index.emplace(gkey, groups.size());
            groups.push_back(FileSetGroup{
                std::move(fs_name),
                m.component,
                m.configuration,
                m.source_configuration,
                m.kind,
                m.identity,
                {&m}});
        } else {
            groups[it->second].items.push_back(&m);
        }
    }

    result.file_sets = Json::array();
    std::set<string> all_configurations;

    for (const auto& g : groups) {
        all_configurations.insert(g.configuration);

        Json fs = Json::object();
        fs["name"] = g.name;
        fs["type"] = "cxx_modules";
        fs["kind"] = file_kind_string(g.kind);
        fs["component"] = g.component;
        fs["configuration"] = g.configuration;
        fs["source_configuration"] = g.source_configuration;
        fs["base_directories"] = Json::array({"@prefix@"});
        fs["identity"] = identity_to_json(g.identity);

        Json files = Json::array();
        Json modules_json = Json::array();
        for (const auto* m : g.items) {
            files.push_back(m->cps_location);
            modules_json.push_back(module_entry_json(*m));
        }
        fs["files"] = std::move(files);
        fs["modules"] = std::move(modules_json);
        result.file_sets.push_back(fs);

        if (!result.components.contains(g.component)) {
            result.components[g.component] = Json::object();
        }
        Json& comp = result.components[g.component];
        if (!comp.is_object()) {
            return make_error("invalid_components",
                              "base_components entry for '" + g.component +
                                  "' must be a JSON object");
        }
        if (!comp.contains("type")) {
            comp["type"] = "module";
        }
        if (!comp.contains("configurations")) {
            comp["configurations"] = Json::object();
        }
        if (!comp["configurations"].is_object()) {
            return make_error("invalid_components",
                              "component '" + g.component +
                                  "' configurations must be a JSON object");
        }
        Json& cfg = comp["configurations"][g.configuration];
        if (cfg.is_null()) {
            cfg = Json::object();
        }
        if (!cfg.is_object()) {
            return make_error("invalid_components",
                              "component '" + g.component + "' configuration '" +
                                  g.configuration + "' must be a JSON object");
        }
        if (cfg.contains("source_configuration")) {
            if (!cfg.at("source_configuration").is_string() ||
                cfg.at("source_configuration").get<string>() != g.source_configuration) {
                return make_error("configuration_mismatch",
                                  "base_components source_configuration conflicts with '" +
                                      g.source_configuration + "'");
            }
        } else {
            cfg["source_configuration"] = g.source_configuration;
        }

        merge_unique_json_strings(cfg["file_sets"], Strings{g.name});
        if (!cfg.contains("modules") || !cfg["modules"].is_array()) {
            cfg["modules"] = Json::array();
        }
        for (const auto* m : g.items) {
            cfg["modules"].push_back(module_entry_json(*m));
            merge_unique_json_strings(cfg["module_metadata"], Strings{m->cps_location});
            merge_unique_json_strings(cfg["compile_features"],
                                      m->requirements.compile_features);
            merge_unique_json_strings(cfg["definitions"],
                                      m->requirements.compile_definitions);
            merge_unique_json_strings(cfg["compile_flags"],
                                      m->requirements.compile_flags);
            merge_unique_json_strings(cfg["includes"],
                                      m->requirements.includes);
        }
    }

    Json pkg = Json::object();
    pkg["cps_version"] = "0.15";
    pkg["name"] = result.package;
    if (!result.version.empty()) {
        pkg["version"] = result.version;
    }
    Json cfg_list = Json::array();
    for (const auto& c : all_configurations) {
        cfg_list.push_back(c);
    }
    pkg["configurations"] = std::move(cfg_list);
    pkg["file_sets"] = result.file_sets;
    pkg["components"] = result.components;
    result.cps_package = std::move(pkg);

    Json manifest = Json::object();
    manifest["package"] = result.package;
    if (!result.version.empty()) {
        manifest["version"] = result.version;
    }
    Json manifest_entries = Json::array();
    for (const auto& m : result.install_mappings) {
        Json item = Json::object();
        item["node"] = m.node;
        item["component"] = m.component;
        item["configuration"] = m.configuration;
        item["source_configuration"] = m.source_configuration;
        item["module_name"] = m.module_name;
        item["kind"] = file_kind_string(m.kind);
        item["source"] = m.observed_path.generic_string();
        item["destination"] = m.destination.generic_string();
        item["cps_location"] = m.cps_location;
        item["identity"] = identity_to_json(m.identity);
        manifest_entries.push_back(std::move(item));
    }
    manifest["artifacts"] = std::move(manifest_entries);
    result.install_manifest = std::move(manifest);

    return result;
}

Result<ModuleDeliveryResult> deliver_native_modules(
    const ModuleDeliveryRequest& request,
    const Json& artifact_report) {
    auto parsed = parse_observed_module_artifacts(artifact_report);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    return deliver_native_modules(request, *parsed);
}

Result<std::vector<native_modules::DeclaredFile>> declared_module_files(
    const ModuleDeliveryResult& delivery,
    const string& component,
    const string& configuration,
    const Path& prefix) {
    std::vector<native_modules::DeclaredFile> files;
    for (const auto& m : delivery.install_mappings) {
        if (m.component == component && m.configuration == configuration) {
            files.push_back(native_modules::DeclaredFile{
                m.kind, prefix.empty() ? m.destination : (prefix / m.destination)});
        }
    }
    if (files.empty()) {
        return make_error("missing_component_configuration",
                          "no delivered module files for component '" + component +
                              "' (" + configuration + ")");
    }
    return files;
}

Result<Usage> module_component_usage(
    const ModuleDeliveryResult& delivery,
    const string& component,
    const string& configuration) {
    if (!delivery.components.is_object() ||
        !delivery.components.contains(component)) {
        return make_error("missing_component",
                          "delivered package has no component '" + component + "'");
    }
    const Json& comp = delivery.components.at(component);
    if (!comp.is_object() || !comp.contains("configurations") ||
        !comp.at("configurations").is_object() ||
        !comp.at("configurations").contains(configuration)) {
        return make_error("missing_component_configuration",
                          "component '" + component + "' has no configuration '" +
                              configuration + "'");
    }

    const Json& cfg = comp.at("configurations").at(configuration);
    Usage usage;
    auto copy_strings = [&](const char* key, Strings& dst) {
        if (!cfg.contains(key) || !cfg.at(key).is_array()) {
            return;
        }
        for (const auto& item : cfg.at(key)) {
            if (item.is_string()) {
                dst.push_back(item.get<string>());
            }
        }
    };

    copy_strings("includes", usage.includes);
    copy_strings("definitions", usage.definitions);
    copy_strings("compile_flags", usage.compile_flags);
    copy_strings("compile_features", usage.compile_features);
    copy_strings("module_metadata", usage.module_metadata);
    return usage;
}

} // namespace cx::cps::bmi_delivery
