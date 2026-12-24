// SPDX-License-Identifier: Apache-2.0
#include "msvc_incremental_explain.hpp"
#include "msvc_config_material_roles.hpp"
#include "msvc_dependency_integration.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace cx::msvc {
namespace {
Json file_json(const FileObservation& file) {
    return {{"path", file.path}, {"exists", file.exists}, {"size", file.size}, {"mtime_ticks", file.mtime_ticks}};
}
void append(Json& values, const Json& value) {
    if (std::find(values.begin(), values.end(), value) == values.end()) values.push_back(value);
}
void rebuild(IncrementalDecision& decision, const string& reason) {
    decision.rebuild = true;
    if (std::find(decision.reasons.begin(), decision.reasons.end(), reason) == decision.reasons.end())
        decision.reasons.push_back(reason);
}
Json identity_changes(const Json& before, const Json& after) {
    std::set<string> keys;
    for (const auto& [key, _] : before.items()) keys.insert(key);
    for (const auto& [key, _] : after.items()) keys.insert(key);
    Json result = Json::array();
    for (const auto& key : keys) {
        const auto old = before.contains(key) ? before.at(key) : Json(nullptr);
        const auto current = after.contains(key) ? after.at(key) : Json(nullptr);
        if (old != current) result.push_back({{"field", key}, {"previous", old}, {"current", current}});
    }
    return result;
}
Json observation_identity(const ActionObservation& value) {
    return {{"toolsetVersion", value.toolset}, {"sdkVersion", value.sdk}, {"target", value.target},
        {"configuration", value.configuration}, {"runtime", value.runtime}};
}
using RoleMap = std::map<string, Json>;
void collect_roles(RoleMap& roles, const Json& context) {
    for (const auto* direction : {"inputs", "outputs"})
        for (const auto& material : context.value(direction, Json::array())) {
            const auto name = material.at("path").get<string>();
            auto& selected = roles[name];
            if (selected.is_null()) selected = Json::array();
            for (const auto& role : material.at("roles")) append(selected, role);
        }
    if (context.contains("tool"))
        roles[context.at("tool").at("path").get<string>()] = Strings{"host-build-tool"};
}
Json file_changes(const std::vector<FileObservation>& before,
                  const std::vector<FileObservation>& after, const string& direction,
                  RoleMap& roles, const Json& dependency_context) {
    std::map<string, FileObservation> old, current;
    std::set<string> paths;
    for (const auto& item : before) { old[item.path] = item; paths.insert(item.path); }
    for (const auto& item : after) { current[item.path] = item; paths.insert(item.path); }
    Json result = Json::array();
    for (const auto& file : paths) {
        const auto previous = old.find(file), now = current.find(file);
        Json changes = Json::array();
        if (previous == old.end()) changes.push_back("added");
        if (now == current.end()) changes.push_back("removed");
        if (now != current.end() && !now->second.exists) changes.push_back("missing");
        if (previous != old.end() && now != current.end()) {
            if (previous->second.exists != now->second.exists) changes.push_back("presence_changed");
            if (previous->second.mtime_ticks != now->second.mtime_ticks) changes.push_back("mtime_changed");
            if (previous->second.size != now->second.size) changes.push_back("size_changed");
        }
        if (changes.empty()) continue;
        auto labels = roles.contains(file) ? roles.at(file) : Json::array();
        for (const auto& header : dependency_context.value("headers", Json::array()))
            if (header == file) append(labels, "compiler-discovered-header");
        for (const auto& ifc : dependency_context.value("ifcs", Json::array()))
            if (ifc.value("path", Json(nullptr)) == file)
                append(labels, ifc.value("kind", string{}) == "header-unit" ? "header-unit-ifc" : "named-module-ifc");
        if (labels.empty()) labels.push_back(direction == "input" ? "dependency-input" : "declared-output");
        Json row{{"path", file}, {"direction", direction}, {"roles", labels}, {"changes", changes},
            {"previous", previous == old.end() ? Json(nullptr) : file_json(previous->second)},
            {"current", now == current.end() ? Json(nullptr) : file_json(now->second)}};
        for (const auto& generated : dependency_context.value("generators", Json::array()))
            if (generated.at("path") == file) row["generator"] = generated.at("generator");
        result.push_back(std::move(row));
    }
    return result;
}
} // namespace

Strings incremental_dependency_inputs(const Json& report, const Json& context) {
    std::set<string> result;
    for (const auto& header : report.value("includes", Json::array())) result.insert(header.get<string>());
    for (const char* field : {"modules", "headerUnits"})
        for (const auto& imported : report.value(field, Json::array()))
            if (imported.contains("bmi") && imported.at("bmi").is_string() && !imported.at("bmi").get_ref<const string&>().empty())
                result.insert(imported.at("bmi").get<string>());
    for (const auto& header : context.value("headers", Json::array())) result.insert(header.get<string>());
    for (const auto& imported : context.value("ifcs", Json::array()))
        if (imported.contains("path") && imported.at("path").is_string() && !imported.at("path").get_ref<const string&>().empty())
            result.insert(imported.at("path").get<string>());
    for (const auto& generated : context.value("generators", Json::array()))
        result.insert(generated.at("path").get<string>());
    return {result.begin(), result.end()};
}
bool incremental_dependency_complete(const Json& report, const Json& context) {
    if (!report.is_object() || report.empty() || !report.value("unsupportedFields", Json::object()).empty()) return false;
    for (const auto& record : report.value("records", Json::array()))
        if (!record.value("unsupportedFields", Json::object()).empty()) return false;
    if (!context.empty())
        return context.value("format", string{}) == "cx-msvc-dependency-context/1" && context.value("complete", false);
    for (const char* field : {"modules", "headerUnits"})
        for (const auto& imported : report.value(field, Json::array()))
            if (!imported.contains("bmi") || !imported.at("bmi").is_string() || imported.at("bmi").get_ref<const string&>().empty())
                return false;
    return true;
}

Json action_material_context(const Json& plan, std::size_t index) {
    const auto& action = plan.at("actions").at(index);
    const auto metadata = action.value("metadata", Json::object());
    const auto report = config_material_roles(plan);
    const auto& summary = report.at("actions").at(index);
    Json result{{"format", "cx-msvc-action-material-context/1"}, {"mode", plan.at("mode")},
        {"kind", action.at("kind")}, {"directory", action.at("directory")}, {"abi", summary.at("abi")},
        {"inputs", Json::array()}, {"outputs", Json::array()}, {"producers", Json::array()}};
    for (const char* field : {"package", "packageMetadata", "source", "sourceLinks", "cpp2Translation"})
        if (summary.contains(field)) result[field] = summary.at(field);
    for (const auto& material : report.at("materials")) {
        if (material.at("actionIndex") != index) continue;
        Json row{{"path", material.at("path")}, {"roles", material.at("roles")},
            {"declarations", material.at("declarations")}, {"identity", material.at("identity")}};
        const auto direction = material.at("direction").get<string>();
        if (direction == "program") result["tool"] = std::move(row);
        else result[direction + "s"].push_back(std::move(row));
    }
    for (const auto& edge : report.at("dependencyEdges")) {
        if (edge.at("consumerAction") != summary.at("id")) continue;
        for (const auto& material : report.at("materials")) {
            if (material.at("id") != edge.at("producerMaterial")) continue;
            Json row{{"path", edge.at("path")}, {"actionIndex", material.at("actionIndex")},
                {"kind", plan.at("actions").at(material.at("actionIndex").get<std::size_t>()).at("kind")},
                {"roles", material.at("roles")}, {"identity", material.at("identity")}};
            if (material.contains("package")) row["package"] = material.at("package");
            result["producers"].push_back(std::move(row));
        }
    }
    if (metadata.contains("dependencyFile")) result["dependencyFile"] = metadata.at("dependencyFile");
    return result;
}

MaterialIncrementalDecision incremental_material_decision(
    const Json& plan, std::size_t index,
    const std::optional<ActionObservation>& previous, const ActionObservation& current,
    const Json& previous_state, const Json& preceding_actions, bool force) {
    MaterialIncrementalDecision result;
    result.decision = compare(previous, current);
    auto& decision = result.decision;
    const auto& action = plan.at("actions").at(index);
    const auto metadata = action.value("metadata", Json::object());
    const auto context = action_material_context(plan, index);
    const auto old_context = previous_state.value("materialContext", Json::object());
    if (previous && old_context.empty()) rebuild(decision, "material_context_unavailable");
    else if (previous && old_context != context) rebuild(decision, "material_context_changed");
    Json declared_changes = Json::array();
    if (metadata.contains("dependencyFile")) {
        const auto bound = action_dependency_context(plan, action, current);
        const auto before = previous_state.value("dependencyIdentities", Json::object());
        const Json after = bound.identities;
        declared_changes = identity_changes(before, after);
        if (!previous_state.contains("dependencyIdentities") || !declared_changes.empty())
            rebuild(decision, "declared_dependency_identities_changed");
    }
    const auto kind = action.at("kind").get<string>();
    const bool complete = kind == "archive" || (kind == "compile" && metadata.contains("dependencyFile") &&
        previous_state.value("completeDependencies", Json(false)) == true);
    if (!complete) rebuild(decision, "dependency_closure_unavailable");
    if (force) rebuild(decision, "forced");
    if (std::any_of(current.inputs.begin(), current.inputs.end(), [](const auto& file) { return !file.exists; }))
        rebuild(decision, "input_missing");
    if (previous && previous->outputs.size() == current.outputs.size()) {
        for (std::size_t i = 0; i < current.outputs.size(); ++i)
            if (previous->outputs[i].path != current.outputs[i].path ||
                previous->outputs[i].size != current.outputs[i].size ||
                previous->outputs[i].mtime_ticks != current.outputs[i].mtime_ticks) {
                rebuild(decision, "output_observation_changed"); break;
            }
    } else if (previous) rebuild(decision, "output_set_changed");

    Json producers = Json::array();
    for (const auto& producer : context.at("producers")) {
        auto row = producer;
        const auto producer_index = producer.at("actionIndex").get<std::size_t>();
        row["execution"] = "not-reported";
        if (producer_index < index && producer_index < preceding_actions.size()) {
            const auto& executed = preceding_actions.at(producer_index);
            const auto& declaration = plan.at("actions").at(producer_index);
            if (executed.value("actionIndex", producer_index) == producer_index &&
                executed.value("kind", string{}) == declaration.value("kind", string{}) &&
                executed.value("outputs", Json::array()) == declaration.at("outputs") &&
                executed.value("package", string{}) == declaration.value("metadata", Json::object()).value("package", string{})) {
                row["execution"] = executed.value("execution", string("not-reported"));
                if (previous && row.at("execution") == "completed" && executed.value("status", 1) == 0)
                    rebuild(decision, "producer_rebuilt");
            }
        }
        producers.push_back(std::move(row));
    }
    RoleMap roles;
    collect_roles(roles, old_context); collect_roles(roles, context);
    const auto dependency_context = previous_state.value("dependencyContext", Json::object());
    const std::vector<FileObservation> empty;
    Json files = file_changes(previous ? previous->inputs : empty, current.inputs, "input", roles, dependency_context);
    for (auto& file : file_changes(previous ? previous->outputs : empty, current.outputs, "output", roles, dependency_context))
        files.push_back(std::move(file));
    Json environment_keys = Json::array();
    if (previous) {
        std::set<string> keys;
        for (const auto& [key, _] : previous->environment) keys.insert(key);
        for (const auto& [key, _] : current.environment) keys.insert(key);
        for (const auto& key : keys) {
            const auto before = previous->environment.find(key), after = current.environment.find(key);
            if (before == previous->environment.end() || after == current.environment.end() || before->second != after->second)
                environment_keys.push_back(key);
        }
    }
    result.explanation = {{"format", "cx-msvc-incremental-explanation/1"}, {"enabled", true},
        {"actionIndex", index}, {"kind", kind}, {"decision", decision.rebuild ? "rebuild" : "reuse"},
        {"reasons", decision.reasons}, {"abi", context.at("abi")}, {"dependencyClosureComplete", complete},
        {"files", std::move(files)}, {"producers", std::move(producers)},
        {"identityChanges", previous ? identity_changes(observation_identity(*previous), observation_identity(current)) : Json::array()},
        {"declaredIdentityChanges", std::move(declared_changes)}, {"environmentKeysChanged", std::move(environment_keys)},
        {"argumentsChanged", previous && previous->argv != current.argv},
        {"materialContextAvailable", !old_context.empty()},
        {"materialContextChanged", previous && old_context != context},
        {"observationKind", "caller-supplied-size-and-mtime"}};
    if (context.contains("package")) result.explanation["package"] = context.at("package");
    if (context.contains("source")) result.explanation["source"] = context.at("source");
    if (context.contains("dependencyFile")) result.explanation["dependencyFile"] = context.at("dependencyFile");
    if (previous && old_context != context)
        result.explanation["materialContextChanges"] = {{"previous", old_context}, {"current", context}};
    return result;
}
} // namespace cx::msvc
