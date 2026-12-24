// SPDX-License-Identifier: Apache-2.0
#include "cps_native_tool_exports.hpp"

#include <algorithm>
#include <exception>
#include <map>
#include <queue>
#include <set>
#include <string_view>
#include <utility>

namespace cx::cps {
namespace {

Result<void> validate_artifact_report(const Json& report) {
    if (!report.is_object()) {
        return std::unexpected(Error{"invalid_artifact_report", "Artifact report must be a JSON object.", {}});
    }
    if (report.value("format", string{}) != "cx-build-artifacts/1") {
        return std::unexpected(Error{"invalid_artifact_report", "Unsupported artifact report format.", {}});
    }
    if (report.value("status", string{}) != "produced") {
        return std::unexpected(Error{"unproduced_artifact_report", "Artifact report status must be 'produced'.", {}});
    }
    if (report.contains("ok") && (!report["ok"].is_boolean() || !report["ok"].get<bool>())) {
        return std::unexpected(Error{"failed_artifact_report", "Artifact report ok flag must be true.", {}});
    }
    if (!report.contains("artifacts") || !report["artifacts"].is_array()) {
        return std::unexpected(Error{"invalid_artifact_report", "Artifact report must contain an artifacts array.", {}});
    }
    if (report.contains("graph")) {
        if (!report["graph"].is_object()) {
            return std::unexpected(Error{"invalid_artifact_report", "Artifact report graph must be an object.", {}});
        }
        if (report["graph"].contains("nodes") && !report["graph"]["nodes"].is_array()) {
            return std::unexpected(Error{"invalid_artifact_report", "Artifact report graph.nodes must be an array.", {}});
        }
    }
    return {};
}

bool is_executable_tool_kind(std::string_view kind) {
    return kind == "tool" || kind == "executable" || kind == "app";
}

Result<string> normalize_relative_destination(const Path& destination) {
    if (destination.empty()) {
        return std::unexpected(Error{"invalid_destination", "Tool destination path must not be empty.", destination});
    }
    const string raw = destination.generic_string();
    if (raw.starts_with('/') || raw.starts_with('\\') || raw.starts_with('@')) {
        return std::unexpected(Error{"invalid_destination", "Tool destination must be prefix-relative.", destination});
    }
    if (destination.is_absolute() || destination.has_root_name() || destination.has_root_directory()) {
        return std::unexpected(Error{"invalid_destination", "Tool destination must be prefix-relative.", destination});
    }
    const Path normalized = destination.lexically_normal();
    if (normalized.empty() || normalized == Path(".")) {
        return std::unexpected(Error{"invalid_destination", "Tool destination must name a file under the prefix.", destination});
    }
    for (const Path& part : normalized) {
        const string segment = part.generic_string();
        if (segment == ".." || segment == ".") {
            return std::unexpected(Error{"invalid_destination", "Tool destination must stay within the installation prefix.", destination});
        }
    }
    return normalized.generic_string();
}

void append_unique_string(Strings& list, const string& value) {
    if (value.empty()) return;
    if (std::find(list.begin(), list.end(), value) == list.end()) {
        list.push_back(value);
    }
}

void append_unique_json_string(Json& arr, const string& value) {
    if (value.empty()) return;
    if (!arr.is_array()) arr = Json::array();
    for (const auto& item : arr) {
        if (item.is_string() && item.get<string>() == value) return;
    }
    arr.push_back(value);
}

bool json_array_contains_string(const Json& arr, const string& value) {
    if (!arr.is_array()) return false;
    for (const auto& item : arr) {
        if (item.is_string() && item.get<string>() == value) return true;
    }
    return false;
}

string default_cps_path_for_descriptor(const Path& descriptor) {
    const Path parent = descriptor.parent_path().lexically_normal();
    if (parent.empty() || parent == Path(".")) return "@prefix@";
    return "@prefix@/" + parent.generic_string();
}

Path default_descriptor_for_package(const string& package) {
    return Path("lib") / "cps" / package / (package + ".cps");
}

std::size_t find_master_document_index(const std::vector<PackageLayoutDocument>& documents,
                                        const Path& preferred_descriptor) {
    if (!preferred_descriptor.empty()) {
        const string preferred = preferred_descriptor.lexically_normal().generic_string();
        for (std::size_t i = 0; i < documents.size(); ++i) {
            if (documents[i].destination.lexically_normal().generic_string() == preferred) {
                return i;
            }
        }
    }
    for (std::size_t i = 0; i < documents.size(); ++i) {
        if (documents[i].sources.empty()) return i;
    }
    return 0;
}

bool is_target_library_type(std::string_view type) {
    return type == "archive" || type == "dylib";
}

bool component_exposes_tool_in_runtime(const Json& component_json, const Strings& tool_paths) {
    auto check_array = [&](const Json& obj, const char* key) {
        if (!obj.contains(key) || !obj[key].is_array()) return false;
        for (const auto& path : tool_paths) {
            if (json_array_contains_string(obj[key], path)) return true;
        }
        return false;
    };
    if (check_array(component_json, "runtime_files") || check_array(component_json, "link_libraries")) {
        return true;
    }
    if (component_json.contains("configurations") && component_json["configurations"].is_object()) {
        for (const auto& [cfg_name, cfg_obj] : component_json["configurations"].items()) {
            (void)cfg_name;
            if (cfg_obj.is_object() &&
                (check_array(cfg_obj, "runtime_files") || check_array(cfg_obj, "link_libraries"))) {
                return true;
            }
        }
    }
    return false;
}

void add_tool_entry_to_component_json(Json& comp,
                                      const ObservedHostTool& tool,
                                      bool multiple_configs_for_component) {
    comp["type"] = "executable";
    Json host_meta = {
        {"role", "host"},
        {"target", tool.host_target},
        {"targetTriple", tool.host_triple}
    };
    if (tool.host_platform.is_object() && !tool.host_platform.empty()) {
        host_meta["platform"] = tool.host_platform;
    }
    comp["host"] = std::move(host_meta);

    if (tool.configuration.empty()) {
        comp["location"] = tool.relocatable_path;
        append_unique_json_string(comp["tools"], tool.relocatable_path);
        return;
    }

    if (!comp.contains("configurations") || !comp["configurations"].is_object()) {
        comp["configurations"] = Json::object();
    }
    Json& cfg_obj = comp["configurations"][tool.configuration];
    if (!cfg_obj.is_object()) cfg_obj = Json::object();
    cfg_obj["location"] = tool.relocatable_path;
    append_unique_json_string(cfg_obj["tools"], tool.relocatable_path);

    if (multiple_configs_for_component) {
        // Avoid ambiguous fallback paths when distinct configurations bind separate binaries.
        comp.erase("location");
        comp.erase("tools");
    } else if (!comp.contains("location")) {
        comp["location"] = tool.relocatable_path;
        append_unique_json_string(comp["tools"], tool.relocatable_path);
    }
}

void attach_tool_path_to_target_component(Json& comp, const ObservedHostTool& tool) {
    if (!tool.configuration.empty() &&
        comp.contains("configurations") &&
        comp["configurations"].is_object() &&
        comp["configurations"].contains(tool.configuration) &&
        comp["configurations"][tool.configuration].is_object()) {
        append_unique_json_string(comp["configurations"][tool.configuration]["tools"], tool.relocatable_path);
        return;
    }
    append_unique_json_string(comp["tools"], tool.relocatable_path);
}

bool supplement_matches_configuration(const PackageLayoutDocument& doc, const string& configuration) {
    if (configuration.empty()) return false;
    if (doc.document.value("configuration", string{}) == configuration) return true;
    for (const auto& src : doc.sources) {
        if (src.is_object() && src.value("configuration", string{}) == configuration) return true;
    }
    return false;
}

std::map<string, Json> build_graph_node_map(const Json& report) {
    std::map<string, Json> nodes;
    if (!report.contains("graph") || !report["graph"].contains("nodes")) return nodes;
    for (const auto& node : report["graph"]["nodes"]) {
        if (!node.is_object()) continue;
        const string id = node.value("id", string{});
        if (!id.empty()) nodes[id] = node;
    }
    return nodes;
}

std::map<string, std::vector<Json>> build_artifact_map(const Json& report) {
    std::map<string, std::vector<Json>> by_node;
    for (const auto& art : report["artifacts"]) {
        if (!art.is_object()) continue;
        const string node = art.value("node", string{});
        if (!node.empty()) by_node[node].push_back(art);
    }
    return by_node;
}

bool is_host_node_in_report(const string& id,
                            const std::map<string, Json>& graph_nodes,
                            const std::map<string, std::vector<Json>>& artifacts) {
    if (const auto it = graph_nodes.find(id); it != graph_nodes.end()) {
        if (it->second.value("role", string{}) == "host") return true;
    }
    if (const auto it = artifacts.find(id); it != artifacts.end()) {
        for (const auto& art : it->second) {
            if (art.value("role", string{}) == "host") return true;
        }
    }
    return false;
}

Json build_host_targets_summary(const std::vector<ObservedHostTool>& tools) {
    Json arr = Json::array();
    std::set<std::pair<string, string>> seen;
    for (const auto& tool : tools) {
        const auto key = std::make_pair(tool.host_target, tool.host_triple);
        if (!seen.insert(key).second) continue;
        Json entry = {
            {"role", "host"},
            {"target", tool.host_target},
            {"targetTriple", tool.host_triple}
        };
        if (tool.host_platform.is_object() && !tool.host_platform.empty()) {
            entry["platform"] = tool.host_platform;
        }
        arr.push_back(std::move(entry));
    }
    return arr;
}

Json closure_to_json(const TargetRuntimeClosure& closure) {
    Json artifacts = Json::array();
    for (const auto& path : closure.runtime_artifacts) {
        artifacts.push_back(path.generic_string());
    }
    return {
        {"target", closure.target},
        {"targetTriple", closure.target_triple},
        {"runtimeNodes", closure.runtime_nodes},
        {"excludedHostNodes", closure.excluded_host_nodes},
        {"runtimeArtifacts", std::move(artifacts)}
    };
}

} // namespace

Result<ObservedHostTool> select_host_tool_artifact(
    const HostToolExportSpec& spec,
    const Json& artifact_report) {
    if (const auto valid = validate_artifact_report(artifact_report); !valid) {
        return std::unexpected(valid.error());
    }
    if (spec.node.empty()) {
        return std::unexpected(Error{"invalid_tool_spec", "Host tool spec must name a build node.", {}});
    }
    const auto rel_dest = normalize_relative_destination(spec.destination);
    if (!rel_dest) {
        return std::unexpected(rel_dest.error());
    }

    const auto graph_nodes = build_graph_node_map(artifact_report);
    if (const auto it = graph_nodes.find(spec.node); it != graph_nodes.end()) {
        const string graph_role = it->second.value("role", string{});
        if (!graph_role.empty() && graph_role != "host") {
            return std::unexpected(Error{
                "non_host_tool_node",
                "Selected node '" + spec.node + "' has non-host role '" + graph_role + "'.",
                spec.destination
            });
        }
    }

    std::vector<Json> matches;
    for (const auto& art : artifact_report["artifacts"]) {
        if (!art.is_object()) continue;
        if (art.value("node", string{}) != spec.node) continue;
        if (!spec.source_configuration.empty() &&
            art.value("configuration", string{}) != spec.source_configuration) {
            continue;
        }
        matches.push_back(art);
    }

    if (matches.empty()) {
        return std::unexpected(Error{
            "missing_tool_artifact",
            "No observed artifact found for selected host-tool node '" + spec.node + "'.",
            spec.destination
        });
    }
    if (matches.size() > 1) {
        return std::unexpected(Error{
            "ambiguous_tool_artifact",
            "Multiple observed artifacts match host-tool node '" + spec.node + "'; specify source_configuration.",
            spec.destination
        });
    }

    const Json& art = matches.front();
    const string role = art.value("role", string{});
    if (role != "host") {
        return std::unexpected(Error{
            "non_host_tool_artifact",
            "Observed artifact for node '" + spec.node + "' has role '" + role + "', expected 'host'.",
            spec.destination
        });
    }
    const string kind = art.value("kind", string{});
    if (!is_executable_tool_kind(kind)) {
        return std::unexpected(Error{
            "non_executable_tool_artifact",
            "Observed artifact for node '" + spec.node + "' has non-executable kind '" + kind + "'.",
            spec.destination
        });
    }
    const string observed_path_str = art.value("path", string{});
    if (observed_path_str.empty()) {
        return std::unexpected(Error{
            "missing_tool_path",
            "Observed artifact for host-tool node '" + spec.node + "' has an empty path.",
            spec.destination
        });
    }

    const string component = !spec.component.empty()
        ? spec.component
        : (!art.value("component", string{}).empty() ? art.value("component", string{}) : spec.node);
    const string package_name = !spec.package.empty() ? spec.package : art.value("package", string{});
    if (package_name.empty()) {
        return std::unexpected(Error{
            "missing_package_name",
            "Host tool spec for node '" + spec.node + "' has no package name.",
            spec.destination
        });
    }

    const string relocatable_path = "@prefix@/" + *rel_dest;
    const string host_target = art.value("target", string{});
    const string host_triple = art.value("targetTriple", string{});
    const string src_cfg = art.value("configuration", string{});
    const string version = art.value("version", string{});

    Json source_record = {
        {"node", spec.node},
        {"component", component},
        {"package", package_name},
        {"observedPackage", art.value("package", string{})},
        {"version", version},
        {"kind", kind},
        {"role", "host"},
        {"target", host_target},
        {"targetTriple", host_triple},
        {"path", observed_path_str},
        {"destination", *rel_dest},
        {"relocatablePath", relocatable_path},
        {"configuration", spec.configuration},
        {"sourceConfiguration", src_cfg},
        {"targetRuntimeClosureExcluded", true}
    };
    for (const char* optional_key : {"state", "linkStatus", "sourceKind", "sourceDirectory", "workspaceMember"}) {
        if (art.contains(optional_key)) {
            source_record[optional_key] = art[optional_key];
        }
    }

    return ObservedHostTool{
        spec.node,
        package_name,
        component,
        version,
        kind,
        "host",
        host_target,
        host_triple,
        src_cfg,
        spec.configuration,
        Path(observed_path_str),
        Path(*rel_dest),
        relocatable_path,
        spec.host_platform.is_object() ? spec.host_platform : Json::object(),
        std::move(source_record)
    };
}

Result<TargetRuntimeClosure> extract_target_runtime_closure(
    const Json& artifact_report,
    const Strings& root_target_nodes) {
    if (const auto valid = validate_artifact_report(artifact_report); !valid) {
        return std::unexpected(valid.error());
    }

    const auto graph_nodes = build_graph_node_map(artifact_report);
    const auto artifacts = build_artifact_map(artifact_report);

    TargetRuntimeClosure closure;
    closure.target = artifact_report.value("target", string{});
    closure.target_triple = artifact_report.value("targetTriple", string{});

    std::queue<string> pending;
    std::set<string> visited;
    std::set<string> seen_artifacts;

    for (const auto& root : root_target_nodes) {
        if (root.empty()) continue;
        if (is_host_node_in_report(root, graph_nodes, artifacts)) {
            return std::unexpected(Error{
                "host_node_in_target_closure",
                "Host node '" + root + "' cannot be part of a target runtime closure.",
                {}
            });
        }
        if (visited.insert(root).second) {
            pending.push(root);
        }
    }

    while (!pending.empty()) {
        const string current = std::move(pending.front());
        pending.pop();
        closure.runtime_nodes.push_back(current);

        if (const auto art_it = artifacts.find(current); art_it != artifacts.end()) {
            for (const auto& art : art_it->second) {
                if (art.value("role", string{}) != "target") continue;
                const string kind = art.value("kind", string{});
                if (kind != "shared") continue;
                const string path_str = art.value("path", string{});
                if (!path_str.empty() && seen_artifacts.insert(path_str).second) {
                    closure.runtime_artifacts.emplace_back(path_str);
                }
            }
        }

        const auto node_it = graph_nodes.find(current);
        if (node_it == graph_nodes.end()) continue;
        const Json& node = node_it->second;

        if (node.contains("tools") && node["tools"].is_array()) {
            for (const auto& tool_id : node["tools"]) {
                if (tool_id.is_string()) {
                    append_unique_string(closure.excluded_host_nodes, tool_id.get<string>());
                }
            }
        }

        for (const char* edge_key : {"dependencies", "runtimeDependencies"}) {
            if (!node.contains(edge_key) || !node[edge_key].is_array()) continue;
            for (const auto& dep_val : node[edge_key]) {
                if (!dep_val.is_string()) continue;
                const string dep = dep_val.get<string>();
                if (dep.empty()) continue;
                if (is_host_node_in_report(dep, graph_nodes, artifacts)) {
                    // Never allow host tools to enter the target runtime closure.
                    append_unique_string(closure.excluded_host_nodes, dep);
                    continue;
                }
                if (visited.insert(dep).second) {
                    pending.push(dep);
                }
            }
        }
    }

    return closure;
}

Result<NativeToolPackageExport> export_native_tool_package(
    const PackageLayoutExport& base_export,
    const std::vector<HostToolExportSpec>& tool_specs,
    const Json& artifact_report,
    const Strings& target_root_nodes) {
    if (base_export.package.empty()) {
        return std::unexpected(Error{"invalid_package_layout", "Base package export must have a package name.", {}});
    }
    if (const auto valid = validate_artifact_report(artifact_report); !valid) {
        return std::unexpected(valid.error());
    }

    auto closure = extract_target_runtime_closure(artifact_report, target_root_nodes);
    if (!closure) return std::unexpected(closure.error());

    std::vector<ObservedHostTool> observed_tools;
    observed_tools.reserve(tool_specs.size());

    std::map<std::pair<string, string>, string> component_nodes;
    std::map<std::pair<string, string>, string> destination_nodes;
    std::map<string, std::size_t> component_counts;
    Strings all_tool_paths;

    for (const auto& raw_spec : tool_specs) {
        HostToolExportSpec spec = raw_spec;
        if (spec.package.empty()) {
            spec.package = base_export.package;
        } else if (spec.package != base_export.package) {
            return std::unexpected(Error{
                "package_mismatch",
                "Host tool spec package '" + spec.package + "' does not match layout package '" + base_export.package + "'.",
                spec.destination
            });
        }

        auto observed = select_host_tool_artifact(spec, artifact_report);
        if (!observed) return std::unexpected(observed.error());

        const auto comp_key = std::make_pair(observed->component, observed->configuration);
        if (const auto it = component_nodes.find(comp_key); it != component_nodes.end() && it->second != observed->node) {
            return std::unexpected(Error{
                "duplicate_tool_component",
                "Tool component '" + observed->component + "' is bound to conflicting host-tool nodes.",
                observed->destination
            });
        }
        component_nodes[comp_key] = observed->node;

        const auto dest_key = std::make_pair(observed->destination.generic_string(), observed->configuration);
        if (const auto it = destination_nodes.find(dest_key); it != destination_nodes.end() && it->second != observed->node) {
            return std::unexpected(Error{
                "duplicate_tool_destination",
                "Tool destination '" + observed->destination.generic_string() + "' is bound to conflicting host-tool nodes.",
                observed->destination
            });
        }
        destination_nodes[dest_key] = observed->node;

        ++component_counts[observed->component];
        append_unique_string(all_tool_paths, observed->relocatable_path);
        observed_tools.push_back(std::move(*observed));
    }

    PackageLayoutExport updated_export = base_export;
    Path descriptor = default_descriptor_for_package(base_export.package);
    if (updated_export.documents.empty()) {
        PackageLayoutDocument master;
        master.destination = descriptor;
        master.document = {
            {"cps_version", "0.15.0"},
            {"name", base_export.package},
            {"cps_path", default_cps_path_for_descriptor(descriptor)},
            {"configurations", Json::array()},
            {"default_components", Json::array()},
            {"components", Json::object()}
        };
        if (!observed_tools.empty() && !observed_tools.front().version.empty()) {
            master.document["version"] = observed_tools.front().version;
        }
        updated_export.documents.push_back(std::move(master));
    } else {
        const std::size_t master_idx = find_master_document_index(updated_export.documents, descriptor);
        descriptor = updated_export.documents[master_idx].destination;
    }

    const std::size_t master_idx = find_master_document_index(updated_export.documents, descriptor);
    Json& master_doc = updated_export.documents[master_idx].document;
    if (!master_doc.is_object()) master_doc = Json::object();
    if (!master_doc.contains("cps_version")) master_doc["cps_version"] = "0.15.0";
    if (!master_doc.contains("name")) master_doc["name"] = base_export.package;
    if (!master_doc.contains("cps_path")) master_doc["cps_path"] = default_cps_path_for_descriptor(descriptor);
    if (!master_doc.contains("components") || !master_doc["components"].is_object()) {
        master_doc["components"] = Json::object();
    }
    if (!master_doc.contains("configurations") || !master_doc["configurations"].is_array()) {
        master_doc["configurations"] = Json::array();
    }
    if (!master_doc.contains("default_components") || !master_doc["default_components"].is_array()) {
        master_doc["default_components"] = Json::array();
    }
    if (!master_doc.contains("version") && !observed_tools.empty() && !observed_tools.front().version.empty()) {
        master_doc["version"] = observed_tools.front().version;
    }

    Json& master_components = master_doc["components"];
    for (const auto& [comp_name, comp_json] : master_components.items()) {
        if (!comp_json.is_object()) continue;
        if (is_target_library_type(comp_json.value("type", string{})) &&
            component_exposes_tool_in_runtime(comp_json, all_tool_paths)) {
            return std::unexpected(Error{
                "host_tool_in_target_runtime",
                "Target component '" + comp_name + "' contains a host tool path in its runtime_files or link_libraries.",
                descriptor
            });
        }
    }

    for (std::size_t i = 0; i < observed_tools.size(); ++i) {
        const auto& tool = observed_tools[i];
        const auto& spec = tool_specs[i];

        if (master_components.contains(tool.component) && master_components[tool.component].is_object()) {
            const string existing_type = master_components[tool.component].value("type", string{});
            if (!existing_type.empty() && existing_type != "executable" && existing_type != "tool") {
                return std::unexpected(Error{
                    "tool_component_collision",
                    "Cannot export host tool as component '" + tool.component + "' because a non-tool component with that name already exists.",
                    descriptor
                });
            }
        }

        if (!tool.configuration.empty()) {
            append_unique_json_string(master_doc["configurations"], tool.configuration);
        }
        if (spec.include_in_default_components) {
            append_unique_json_string(master_doc["default_components"], tool.component);
        }

        Json& tool_comp = master_components[tool.component];
        if (!tool_comp.is_object()) tool_comp = Json::object();
        const bool multi_cfg = component_counts[tool.component] > 1;
        add_tool_entry_to_component_json(tool_comp, tool, multi_cfg);

        for (std::size_t doc_idx = 0; doc_idx < updated_export.documents.size(); ++doc_idx) {
            if (doc_idx == master_idx) continue;
            auto& doc = updated_export.documents[doc_idx];
            if (!supplement_matches_configuration(doc, tool.configuration)) continue;
            if (!doc.document.contains("components") || !doc.document["components"].is_object()) {
                doc.document["components"] = Json::object();
            }
            Json& sup_comp = doc.document["components"][tool.component];
            if (!sup_comp.is_object()) sup_comp = Json::object();
            sup_comp["type"] = "executable";
            sup_comp["location"] = tool.relocatable_path;
            append_unique_json_string(sup_comp["tools"], tool.relocatable_path);
            doc.sources.push_back(tool.source_record);
        }

        for (const auto& target_comp_name : spec.attach_to_components) {
            if (target_comp_name == tool.component) {
                return std::unexpected(Error{
                    "invalid_tool_attachment",
                    "Cannot attach host tool '" + tool.component + "' to itself.",
                    descriptor
                });
            }
            if (!master_components.contains(target_comp_name) || !master_components[target_comp_name].is_object()) {
                return std::unexpected(Error{
                    "missing_target_component",
                    "Target component '" + target_comp_name + "' does not exist in package '" + base_export.package + "'.",
                    descriptor
                });
            }
            attach_tool_path_to_target_component(master_components[target_comp_name], tool);

            for (std::size_t doc_idx = 0; doc_idx < updated_export.documents.size(); ++doc_idx) {
                if (doc_idx == master_idx) continue;
                auto& doc = updated_export.documents[doc_idx];
                if (!supplement_matches_configuration(doc, tool.configuration)) continue;
                if (doc.document.contains("components") &&
                    doc.document["components"].is_object() &&
                    doc.document["components"].contains(target_comp_name) &&
                    doc.document["components"][target_comp_name].is_object()) {
                    append_unique_json_string(doc.document["components"][target_comp_name]["tools"], tool.relocatable_path);
                }
            }
        }
    }

    if (!updated_export.install_manifest.is_object()) {
        updated_export.install_manifest = Json::object();
    }
    Json tool_records = Json::array();
    for (const auto& tool : observed_tools) {
        tool_records.push_back(tool.source_record);
    }
    Json host_targets = build_host_targets_summary(observed_tools);
    updated_export.install_manifest["tools"] = std::move(tool_records);
    updated_export.install_manifest["hostTargets"] = host_targets;
    updated_export.install_manifest["targetRuntimeClosure"] = closure_to_json(*closure);

    return NativeToolPackageExport{
        base_export.package,
        base_export.prefix,
        descriptor,
        std::move(observed_tools),
        std::move(*closure),
        std::move(host_targets),
        std::move(updated_export)
    };
}

Result<NativeToolPackageExport> export_native_package_with_tools(
    const NativePackageLayout& target_layout,
    const std::vector<HostToolExportSpec>& tool_specs,
    const Json& artifact_report) {
    if (target_layout.package.empty()) {
        return std::unexpected(Error{"invalid_package_layout", "NativePackageLayout must specify a package name.", {}});
    }
    if (const auto valid = validate_artifact_report(artifact_report); !valid) {
        return std::unexpected(valid.error());
    }

    Strings target_root_nodes;
    bool has_target_artifacts = false;
    for (const auto& cfg : target_layout.configurations) {
        for (const auto& binding : cfg.artifacts) {
            has_target_artifacts = true;
            append_unique_string(target_root_nodes, binding.node);
        }
    }
    for (const auto& stage : target_layout.runtime_stages) {
        append_unique_string(target_root_nodes, stage.node);
    }

    PackageLayoutExport base_export;
    if (has_target_artifacts) {
        try {
            auto exports = export_native_package_layouts({target_layout}, artifact_report);
            if (exports.empty()) {
                return std::unexpected(Error{
                    "empty_layout_export",
                    "export_native_package_layouts produced no export for '" + target_layout.package + "'.",
                    target_layout.descriptor
                });
            }
            base_export = std::move(exports.front());
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"layout_export_failed", ex.what(), target_layout.descriptor});
        }
    } else {
        const Path descriptor = target_layout.descriptor.empty()
            ? default_descriptor_for_package(target_layout.package)
            : target_layout.descriptor;
        Json doc = target_layout.description.is_object() ? target_layout.description : Json::object();
        if (!doc.contains("cps_version")) doc["cps_version"] = "0.15.0";
        if (!doc.contains("name")) doc["name"] = target_layout.package;
        if (!doc.contains("version") && !target_layout.version.empty()) doc["version"] = target_layout.version;
        if (!doc.contains("cps_path")) doc["cps_path"] = default_cps_path_for_descriptor(descriptor);

        base_export.package = target_layout.package;
        base_export.prefix = target_layout.prefix;
        base_export.install_manifest = {
            {"format", "cx-cps-install-manifest/1"},
            {"package", target_layout.package},
            {"prefix", target_layout.prefix.generic_string()}
        };
        base_export.documents.push_back(PackageLayoutDocument{descriptor, std::move(doc), {}});
    }

    return export_native_tool_package(base_export, tool_specs, artifact_report, target_root_nodes);
}

Result<std::vector<NativeToolPackageExport>> export_workspace_tool_exports(
    const std::vector<PackageLayoutExport>& base_exports,
    const std::vector<HostToolExportSpec>& tool_specs,
    const Json& artifact_report) {
    if (const auto valid = validate_artifact_report(artifact_report); !valid) {
        return std::unexpected(valid.error());
    }

    std::map<string, PackageLayoutExport> by_package;
    std::vector<string> package_order;
    for (const auto& base : base_exports) {
        if (base.package.empty()) {
            return std::unexpected(Error{"invalid_package_layout", "Base package export must have a package name.", {}});
        }
        if (!by_package.contains(base.package)) {
            package_order.push_back(base.package);
            by_package.emplace(base.package, base);
        }
    }

    std::map<string, std::vector<HostToolExportSpec>> grouped_specs;
    for (const auto& spec : tool_specs) {
        if (spec.package.empty()) {
            return std::unexpected(Error{
                "missing_package_name",
                "Workspace host tool spec for node '" + spec.node + "' must specify a package.",
                spec.destination
            });
        }
        if (!by_package.contains(spec.package)) {
            PackageLayoutExport standalone;
            standalone.package = spec.package;
            if (!base_exports.empty()) standalone.prefix = base_exports.front().prefix;
            by_package.emplace(spec.package, std::move(standalone));
            package_order.push_back(spec.package);
        }
        grouped_specs[spec.package].push_back(spec);
    }

    std::vector<NativeToolPackageExport> results;
    results.reserve(package_order.size());
    for (const auto& pkg_name : package_order) {
        const auto& specs = grouped_specs[pkg_name];
        auto exported = export_native_tool_package(by_package.at(pkg_name), specs, artifact_report);
        if (!exported) return std::unexpected(exported.error());
        results.push_back(std::move(*exported));
    }
    return results;
}

Result<Json> attach_workspace_tool_exports(
    const Json& workspace_installation,
    const std::vector<HostToolExportSpec>& tool_specs,
    const Json& artifact_report,
    const Path& prefix) {
    if (!workspace_installation.is_object()) {
        return std::unexpected(Error{"invalid_workspace_export", "Workspace installation must be a JSON object.", {}});
    }
    if (prefix.empty()) {
        return std::unexpected(Error{"invalid_prefix", "Installation prefix must not be empty.", {}});
    }
    if (const auto valid = validate_artifact_report(artifact_report); !valid) {
        return std::unexpected(valid.error());
    }

    Strings target_root_nodes;
    if (artifact_report.contains("graph") && artifact_report["graph"].contains("roots") &&
        artifact_report["graph"]["roots"].is_array()) {
        const auto graph_nodes = build_graph_node_map(artifact_report);
        const auto artifacts = build_artifact_map(artifact_report);
        for (const auto& root : artifact_report["graph"]["roots"]) {
            if (!root.is_string()) continue;
            const string id = root.get<string>();
            if (!is_host_node_in_report(id, graph_nodes, artifacts)) {
                append_unique_string(target_root_nodes, id);
            }
        }
    }

    auto closure = extract_target_runtime_closure(artifact_report, target_root_nodes);
    if (!closure) return std::unexpected(closure.error());

    std::vector<ObservedHostTool> tools;
    tools.reserve(tool_specs.size());
    for (const auto& spec : tool_specs) {
        auto observed = select_host_tool_artifact(spec, artifact_report);
        if (!observed) return std::unexpected(observed.error());
        tools.push_back(std::move(*observed));
    }

    Json updated = workspace_installation;
    Json tool_records = Json::array();
    for (const auto& tool : tools) {
        tool_records.push_back(tool.source_record);
    }

    updated["prefix"] = prefix.generic_string();
    updated["toolExports"] = std::move(tool_records);
    updated["hostTargets"] = build_host_targets_summary(tools);
    updated["targetRuntimeClosure"] = closure_to_json(*closure);

    if (updated.contains("packages") && updated["packages"].is_object()) {
        for (const auto& [idx, tool] : [&] {
            std::vector<std::pair<std::size_t, const ObservedHostTool*>> items;
            for (std::size_t i = 0; i < tools.size(); ++i) items.emplace_back(i, &tools[i]);
            return items;
        }()) {
            const auto& spec = tool_specs[idx];
            if (!updated["packages"].contains(tool->package) || !updated["packages"][tool->package].is_object()) {
                continue;
            }
            Json& pkg_doc = updated["packages"][tool->package];
            if (!pkg_doc.contains("components") || !pkg_doc["components"].is_object()) {
                pkg_doc["components"] = Json::object();
            }
            Json& comp = pkg_doc["components"][tool->component];
            if (!comp.is_object()) comp = Json::object();
            add_tool_entry_to_component_json(comp, *tool, false);

            for (const auto& target_comp_name : spec.attach_to_components) {
                if (pkg_doc["components"].contains(target_comp_name) &&
                    pkg_doc["components"][target_comp_name].is_object()) {
                    attach_tool_path_to_target_component(pkg_doc["components"][target_comp_name], *tool);
                }
            }
        }
    }

    return updated;
}

Result<Package> load_exported_package(
    const NativeToolPackageExport& exported,
    Limits limits) {
    if (exported.layout_export.documents.empty()) {
        return std::unexpected(Error{"missing_cps_document", "Exported package contains no CPS documents.", exported.descriptor});
    }
    const auto& docs = exported.layout_export.documents;
    const std::size_t master_idx = find_master_document_index(docs, exported.descriptor);
    const auto& master = docs[master_idx];

    std::vector<std::pair<Path, Json>> supplements;
    for (std::size_t i = 0; i < docs.size(); ++i) {
        if (i == master_idx) continue;
        supplements.emplace_back(exported.prefix / docs[i].destination, docs[i].document);
    }

    Json effective_doc = master.document;
    if (!supplements.empty()) {
        auto merged = merge_documents(master.document, supplements, limits);
        if (!merged) return std::unexpected(merged.error());
        effective_doc = std::move(*merged);
    }

    return parse_package(effective_doc, exported.prefix / master.destination, limits);
}

Result<Resolution> resolve_exported_package_tools(
    const NativeToolPackageExport& exported,
    const Strings& requested_components,
    const ResolveOptions& options) {
    auto pkg = load_exported_package(exported, options.limits);
    if (!pkg) return std::unexpected(pkg.error());
    return resolve({*pkg}, requested_components, options);
}

} // namespace cx::cps
