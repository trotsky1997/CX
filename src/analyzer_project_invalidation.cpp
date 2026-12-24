// SPDX-License-Identifier: Apache-2.0
#include "analyzer_project_invalidation.hpp"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cx {
namespace {
using analyzer::DependencyId;
using analyzer::DependencyKind;

// Identity normalization is purely lexical. It deliberately performs no I/O.
string identity(const Path& root, const Json& value) {
    if (!value.is_string()) return {};
    const auto spelling = value.get<string>();
    if (spelling.empty() || spelling.find('\0') != string::npos ||
        spelling.find("://") != string::npos || spelling.starts_with("//") ||
        spelling.starts_with("\\\\")) return {};
    const auto file = path(spelling);
    return u8((file.is_absolute() ? file : root / file).lexically_normal());
}

string kind_name(DependencyKind kind) {
    switch (kind) {
    case DependencyKind::document: return "document";
    case DependencyKind::translation: return "translation";
    case DependencyKind::material: return "material";
    }
    return {};
}
Json describe(const DependencyId& id) {
    return {{"kind", kind_name(id.kind)}, {"id", id.id}};
}

const Json* observed_inputs(const Json& unit) {
    if (unit.contains("observedInputs")) return &unit.at("observedInputs");
    if (unit.contains("inputMaterials")) return &unit.at("inputMaterials");
    return nullptr;
}

// An array of observations alone does not establish that the compiler observed
// every dependency. Require an explicit completeness declaration.
bool complete_observations(const Json& unit) {
    if (unit.contains("dependencyCoverage")) {
        const auto& coverage = unit.at("dependencyCoverage");
        if (coverage.is_string()) return coverage == "complete";
        if (coverage.is_object() && coverage.contains("complete"))
            return coverage.at("complete") == true;
    }
    return unit.contains("observedInputsComplete") && unit.at("observedInputsComplete") == true;
}

struct UnitBinding {
    std::size_t index;
    string source;
    string context;
};
}

Json analyzer_project_invalidation(const Path& root, const Json& collection,
                                   const Json& changed_inputs) {
    Json result{{"fullRefresh", false}, {"reasons", Json::array()},
                {"affectedUnits", Json::array()}};
    auto fallback = [&](const string& reason) {
        result["fullRefresh"] = true;
        result["reasons"].push_back({{"reason", reason}});
    };
    if (!collection.is_object() || !collection.contains("context") ||
        !collection.at("context").is_object() || !collection.contains("units") ||
        !collection.at("units").is_array()) {
        fallback("collection-context-or-units-unavailable");
        return result;
    }
    if (!changed_inputs.is_array()) {
        fallback("changed-input-identities-unavailable");
        return result;
    }
    if (changed_inputs.empty()) return result;

    const auto& context = collection.at("context");
    const auto& units = collection.at("units");
    std::set<DependencyId> nodes;
    std::vector<analyzer::DependencyEdge> edges;
    std::map<DependencyId, UnitBinding> translations;
    std::set<DependencyId> materials;
    auto add = [&](DependencyKind kind, const string& name) {
        DependencyId id{kind, name};
        nodes.insert(id);
        return id;
    };
    auto material = [&](const string& name) {
        auto id = add(DependencyKind::material, name);
        materials.insert(id);
        return id;
    };

    std::set<string> explicit_inputs;
    if (!context.contains("inputMaterials") || !context.at("inputMaterials").is_array()) {
        fallback("explicit-input-materials-unavailable");
    } else {
        for (const auto& item : context.at("inputMaterials")) {
            const auto name = item.is_object() && item.contains("path") ? identity(root, item.at("path")) : string{};
            if (name.empty()) { fallback("explicit-input-identity-unavailable"); continue; }
            explicit_inputs.insert(name);
            material(name);
        }
    }

    for (std::size_t index = 0; index < units.size(); ++index) {
        const auto& unit = units[index];
        if (!unit.is_object()) { fallback("unit-context-unavailable"); continue; }
        Path directory = root;
        if (unit.contains("directory")) {
            const auto dir = identity(root, unit.at("directory"));
            if (dir.empty()) { fallback("unit-directory-unavailable"); continue; }
            directory = path(dir);
        }
        const auto source = unit.contains("source") ? identity(directory, unit.at("source")) : string{};
        const auto compiler_source = unit.contains("compilerSource") ? identity(directory, unit.at("compilerSource")) : source;
        if (source.empty() || compiler_source.empty()) { fallback("unit-source-identity-unavailable"); continue; }
        // Include the complete persisted context, including target, profile and
        // package, and distinguish multiple compilations of the same source.
        const auto context_id = context.dump() + "\n" + unit.value("package", string{}) +
            "\n" + u8(directory) + "\n" + source + "\n" + compiler_source + "\n" + std::to_string(index);
        auto translation = add(DependencyKind::translation, context_id);
        translations.emplace(translation, UnitBinding{index, source, context_id});
        edges.push_back({translation, add(DependencyKind::document, source)});
        edges.push_back({translation, add(DependencyKind::document, compiler_source)});
        edges.push_back({translation, material(source)});
        edges.push_back({translation, material(compiler_source)});
        for (const auto& name : explicit_inputs) edges.push_back({translation, material(name)});
        const auto* observations = observed_inputs(unit);
        if (!observations || !observations->is_array() || !complete_observations(unit))
            fallback("unit-dependency-coverage-unavailable");
        if (!observations || !observations->is_array()) continue;
        for (const auto& observation : *observations) {
            const Json* value = &observation;
            if (observation.is_object() && observation.contains("path")) value = &observation.at("path");
            const auto name = identity(directory, *value);
            if (name.empty()) { fallback("observed-input-identity-unavailable"); continue; }
            edges.push_back({translation, material(name)});
        }
    }

    std::set<DependencyId> seeds;
    for (const auto& change : changed_inputs) {
        const auto name = change.is_object() && change.contains("path") ? identity(root, change.at("path")) : string{};
        if (name.empty()) { fallback("changed-input-identity-unavailable"); continue; }
        DependencyId id{DependencyKind::material, name};
        if (!materials.contains(id)) { fallback("changed-input-outside-dependency-graph"); continue; }
        seeds.insert(id);
    }
    if (result.at("fullRefresh") == true) return result;
    std::vector<analyzer::DependencyNode> graph_nodes;
    for (const auto& id : nodes) graph_nodes.push_back({id, 0});
    analyzer::DependencyInvalidation graph(graph_nodes, edges);
    const auto closure = graph.affected(std::vector<DependencyId>(seeds.begin(), seeds.end()),
                                       {nodes.size(), nodes.size()});
    if (closure.truncated) { fallback("dependency-closure-incomplete"); return result; }
    for (const auto& affected : closure.affected) {
        const auto found = translations.find(affected.id);
        if (found == translations.end()) continue;
        const auto& unit = found->second;
        Json reason_path = Json::array();
        for (const auto& step : affected.reason_path) reason_path.push_back(describe(step));
        result["affectedUnits"].push_back({{"index", unit.index}, {"source", unit.source},
            {"contextIdentity", unit.context}, {"reasonPath", std::move(reason_path)}});
    }
    return result;
}
} // namespace cx
