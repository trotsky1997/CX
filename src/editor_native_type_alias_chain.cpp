// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_alias_chain.hpp"
#include "editor_native_type_graph.hpp"
#include "editor_current.hpp"
#include <map>
#include <set>
#include <vector>

namespace cx::editor {
namespace {
bool valid_id(const Json& id) {
    return id.is_string() || id.is_number_integer();
}

bool is_cxc(const Json& material) {
    return material.is_object() && material.contains("report") &&
        material.at("report").is_object() && material.at("report").contains("format") &&
        material.at("report").at("format") == "cxc.editor-facts.v1";
}

bool current_material(const Session& session, const Json& material) {
    if (!material.contains("snapshot") || material.at("snapshot") != session.snapshot ||
        !material.contains("documents") || !material.at("documents").is_object()) return false;
    for (const auto& entry : material.at("documents").items()) {
        const auto* document = editor_document(session.documents, entry.key());
        const auto& binding = entry.value();
        if (!document || !document->is_object() || !binding.is_object() ||
            !binding.contains("version") || !binding.contains("text") ||
            !document->contains("version") || !document->contains("text") ||
            binding.at("version") != document->at("version") ||
            binding.at("text") != document->at("text")) return false;
    }
    return true;
}

// Only explicit IDs are references. Never interpret spelling as an ID.
const Json* target_id(const Json& value) {
    if (valid_id(value)) return &value;
    if (!value.is_object()) return nullptr;
    if (value.contains("typeId") && valid_id(value.at("typeId"))) return &value.at("typeId");
    if (value.contains("type") && valid_id(value.at("type"))) return &value.at("type");
    return nullptr;
}
}

Json native_type_alias_chain(const Session& session, const Json& params) {
    if (!params.is_object() || !params.contains("typeId") || !valid_id(params.at("typeId")))
        throw RpcFault(-32602, "A report-local typeId is required");
    if (params.contains("snapshot") && params.at("snapshot") != session.snapshot)
        throw RpcFault(-32802, "Type query snapshot is stale");
    if (!session.analyzer_materials.is_array())
        throw RpcFault(-32602, "No CXC editor facts are available");

    std::size_t index = 0;
    const bool aggregate = params.contains("compileUnit");
    Json selected_graph;
    if (aggregate) {
        selected_graph = native_type_graph(session, params);
        index = selected_graph.at("compilerMaterial").get<std::size_t>();
    } else if (params.contains("compilerMaterial")) {
        const auto& selected = params.at("compilerMaterial");
        if (!selected.is_number_integer() || (!selected.is_number_unsigned() && selected.get<std::int64_t>() < 0) ||
            selected.get<std::uint64_t>() >= session.analyzer_materials.size())
            throw RpcFault(-32602, "compilerMaterial must identify an imported compiler material");
        index = selected.get<std::size_t>();
        if (!is_cxc(session.analyzer_materials.at(index)))
            throw RpcFault(-32602, "Selected material is not CXC editor facts");
    } else {
        bool found = false, stale = false;
        for (std::size_t i = 0; i < session.analyzer_materials.size(); ++i) {
            const auto& material = session.analyzer_materials.at(i);
            if (!is_cxc(material)) continue;
            if (!current_material(session, material)) { stale = true; continue; }
            if (found) throw RpcFault(-32602, "Select a compilerMaterial for the report-local typeId");
            found = true;
            index = i;
        }
        if (!found) {
            if (stale) throw RpcFault(-32802, "CXC editor facts are stale");
            throw RpcFault(-32602, "No CXC editor facts are available");
        }
    }
    const auto& material = session.analyzer_materials.at(index);
    if (!current_material(session, material))
        throw RpcFault(-32802, "Compiler source bindings are not current");
    if (params.contains("textDocument")) {
        string uri;
        const auto& document = current_editor_document(session, params, uri);
        const auto* binding = editor_document(material.at("documents"), uri);
        if (aggregate && document_uri_key(uri) != document_uri_key(selected_graph.at("primaryUri").get<string>()))
            throw RpcFault(-32802, "Document is not the selected compile unit primary source");
        if (!binding || binding->at("version") != document.at("version") ||
            binding->at("text") != document.at("text"))
            throw RpcFault(-32802, "Document is not bound to the selected report");
    }
    const auto& report = aggregate ? native_type_graph_report(session, selected_graph) : material.at("report");
    if (!report.contains("types") || !report.at("types").is_array())
        throw RpcFault(-32602, "CXC editor facts have no type records");
    std::map<Json, const Json*> types;
    for (const auto& record : report.at("types")) {
        if (!record.is_object() || !record.contains("id") || !valid_id(record.at("id"))) continue;
        if (!types.emplace(record.at("id"), &record).second)
            throw RpcFault(-32602, "Duplicate type ID in CXC editor facts");
    }
    const auto& root = params.at("typeId");
    if (types.find(root) == types.end()) throw RpcFault(-32602, "Unknown report-local typeId");

    // Breadth-first traversal retains the original records and visits each ID
    // once, including when an edge closes a cycle.
    std::vector<Json> pending{root};
    std::set<Json> visited{root};
    Json nodes = Json::array(), edges = Json::array(), unresolved = Json::array();
    while (!pending.empty()) {
        // Copy before appending to pending, which may reallocate.
        Json id = pending.front();
        const auto& record = *types.at(id);
        nodes.push_back(record);
        for (const char* field : {"alias", "aliasOf", "underlying", "underlyingType", "pointee", "qualified", "unqualified", "element"}) {
            if (!record.contains(field)) continue;
            const auto* target = target_id(record.at(field));
            if (!target) continue;
            // Native CXC serializes a missing element as integer zero. A
            // legacy report that actually owns ID zero retains that edge.
            if (string(field) == "element" && target->is_number_integer() &&
                *target == 0 && !types.contains(*target)) continue;
            const bool available = types.find(*target) != types.end();
            edges.push_back(Json{{"from", id}, {"to", *target}, {"field", field},
                                 {"status", available ? "available" : "unresolved"}});
            if (!available) unresolved.push_back(*target);
            else if (visited.insert(*target).second) pending.push_back(*target);
        }
        // Advance without retaining references into the vector.
        pending.erase(pending.begin());
    }
    Json result{{"typeId", root}, {"compilerMaterial", index}, {"snapshot", session.snapshot},
                {"nodes", std::move(nodes)}, {"edges", std::move(edges)},
                {"unresolved", std::move(unresolved)}};
    if (aggregate) for (const char* field : {"compileUnit", "reportUnit", "primaryUri"})
        result[field] = selected_graph.at(field);
    return result;
}
} // namespace cx::editor
