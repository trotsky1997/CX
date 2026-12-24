// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_graph.hpp"
#include "editor_current.hpp"
#include <map>
#include <set>
#include <vector>

namespace cx::editor {
namespace {
bool type_id(const Json& value) {
    return value.is_string() || value.is_number_integer();
}

bool cxc_material(const Json& material) {
    if (!material.is_object() || !material.contains("report")) return false;
    const auto& report = material.at("report");
    return report.is_object() && report.contains("format") &&
        report.at("format") == "cxc.editor-facts.v1";
}

void require_current(const Session& session, const Json& material) {
    if (!material.contains("snapshot") || material.at("snapshot") != session.snapshot ||
        !material.contains("documents") || !material.at("documents").is_object())
        throw RpcFault(-32802, "Compiler analysis material belongs to another snapshot");
    for (const auto& [uri, binding] : material.at("documents").items()) {
        const auto* current = editor_document(session.documents, uri);
        if (!current || !current->is_object() || !binding.is_object() ||
            !binding.contains("version") || !binding.contains("text") ||
            !current->contains("version") || !current->contains("text") ||
            binding.at("version") != current->at("version") ||
            binding.at("text") != current->at("text"))
            throw RpcFault(-32802, "Compiler source bindings are not current");
    }
}

// Parameter records may carry their type reference in a type field.
// Preserve the original record in the node regardless of reference availability.
const Json* reference(const Json& value) {
    if (type_id(value)) return &value;
    if (!value.is_object()) return nullptr;
    if (value.contains("type") && type_id(value.at("type"))) return &value.at("type");
    if (value.contains("typeId") && type_id(value.at("typeId"))) return &value.at("typeId");
    return nullptr;
}
}

Json native_type_graph(const Session& session, const Json& params) {
    if (!params.is_object() || !params.contains("typeId") || !type_id(params.at("typeId")))
        throw RpcFault(-32602, "A report-local typeId is required");
    if (params.contains("snapshot") && params.at("snapshot") != session.snapshot)
        throw RpcFault(-32802, "Type graph snapshot is stale");
    if (!session.analyzer_materials.is_array())
        throw RpcFault(-32602, "No CXC editor facts are available");

    std::size_t index = 0;
    if (params.contains("compilerMaterial")) {
        const auto& selected = params.at("compilerMaterial");
        if (!selected.is_number_integer() ||
            (selected.is_number_unsigned() ? selected.get<std::uint64_t>() >= session.analyzer_materials.size() :
             selected.get<std::int64_t>() < 0 || static_cast<std::uint64_t>(selected.get<std::int64_t>()) >= session.analyzer_materials.size()))
            throw RpcFault(-32602, "compilerMaterial must identify an imported compiler material");
        index = selected.get<std::size_t>();
        if (!cxc_material(session.analyzer_materials.at(index)))
            throw RpcFault(-32602, "Selected material is not CXC editor facts");
    } else {
        bool found = false;
        bool stale = false;
        for (std::size_t i = 0; i < session.analyzer_materials.size(); ++i) {
            const auto& material = session.analyzer_materials.at(i);
            if (!cxc_material(material)) continue;
            try { require_current(session, material); }
            catch (const RpcFault& fault) {
                if (fault.code != -32802) throw;
                stale = true;
                continue;
            }
            if (found) throw RpcFault(-32602, "Select a compilerMaterial for the report-local typeId");
            index = i;
            found = true;
        }
        if (!found) {
            if (stale) throw RpcFault(-32802, "CXC editor facts are stale");
            throw RpcFault(-32602, "No CXC editor facts are available");
        }
    }

    const auto& material = session.analyzer_materials.at(index);
    require_current(session, material);
    const auto& report = material.at("report");
    if (!report.contains("types") || !report.at("types").is_array())
        throw RpcFault(-32602, "CXC editor facts have no type records");
    std::map<Json, const Json*> types;
    for (const auto& record : report.at("types")) {
        if (!record.is_object() || !record.contains("id") || !type_id(record.at("id"))) continue;
        if (!types.emplace(record.at("id"), &record).second)
            throw RpcFault(-32602, "Duplicate type ID in CXC editor facts");
    }
    const auto& root = params.at("typeId");
    if (types.find(root) == types.end()) throw RpcFault(-32602, "Unknown report-local typeId");

    // A visited set handles recursive types. Bound both expansion and depth so
    // even a large acyclic report cannot produce an unbounded response.
    constexpr std::size_t max_nodes = 256, max_depth = 32, max_edges = 1024;
    struct Pending { Json id; std::size_t depth; };
    std::vector<Pending> pending{{root, 0}};
    std::set<Json> scheduled{root};
    Json nodes = Json::array(), edges = Json::array(), unresolved = Json::array();
    bool truncated = false;
    for (std::size_t cursor = 0; cursor < pending.size(); ++cursor) {
        const auto item = pending[cursor];
        const auto& record = *types.at(item.id);
        nodes.push_back(record);
        auto add = [&](const Json& value, const string& field, std::size_t position) {
            const auto* target = reference(value);
            if (!target) return;
            // Native CXC reserves zero for an absent type relation. Legacy
            // imported material may explicitly assign a record with ID zero.
            if (target->is_number_integer() && *target == 0 && !types.contains(*target)) return;
            if (edges.size() >= max_edges) { truncated = true; return; }
            Json edge = {{"from", item.id}, {"to", *target}, {"field", field}};
            if (field == "parameters") edge["index"] = position;
            const auto match = types.find(*target);
            if (match == types.end()) {
                edge["status"] = "unresolved";
                unresolved.push_back(*target);
            } else if (scheduled.find(*target) != scheduled.end()) {
                edge["status"] = "available";
            } else if (item.depth >= max_depth || scheduled.size() >= max_nodes) {
                edge["status"] = "limited";
                truncated = true;
            } else {
                edge["status"] = "available";
                scheduled.insert(*target);
                pending.push_back({*target, item.depth + 1});
            }
            edges.push_back(std::move(edge));
        };
        for (const char* field : {"element", "owner", "alias", "aliasOf", "underlying", "underlyingType", "qualified", "unqualified", "pointee"})
            if (record.contains(field)) add(record.at(field), field, 0);
        if (record.contains("parameters") && record.at("parameters").is_array()) {
            std::size_t position = 0;
            for (const auto& parameter : record.at("parameters")) {
                if (edges.size() >= max_edges) { truncated = true; break; }
                add(parameter, "parameters", position++);
            }
        }
    }
    Json result{{"kind", "cx.native-type-graph/1"}, {"snapshot", session.snapshot},
        {"compilerMaterial", index}, {"typeId", root}, {"nodes", std::move(nodes)},
        {"edges", std::move(edges)}, {"unresolved", std::move(unresolved)}, {"truncated", truncated}};
    if (report.contains("typeShapeQueries") && report.at("typeShapeQueries").is_object()) {
        const auto& source = report.at("typeShapeQueries");
        Json shapes{{"rows", Json::array()}, {"compatibilityInferred", false}, {"scope", "same-report-type-ids-in-returned-graph"}};
        for (const char* field : {"requested", "device", "status"}) if (source.contains(field)) shapes[field] = source.at(field);
        if (source.contains("rows") && source.at("rows").is_array()) for (const auto& row : source.at("rows")) {
            if (shapes.at("rows").size() >= 4096) { shapes["truncated"] = true; break; }
            if (!row.is_object() || !row.contains("sourceTypeId") || !row.contains("targetTypeId") || !scheduled.contains(row.at("sourceTypeId")) || !scheduled.contains(row.at("targetTypeId"))) continue;
            auto copied = row;
            const auto state = copied.value("shapeEquality", Json{});
            if (!state.is_string() || (state != "equal" && state != "equality" && state != "different" && state != "unknown")) {
                copied["reportedShapeEquality"] = state; copied["shapeEquality"] = "unknown";
            }
            shapes["rows"].push_back(std::move(copied));
        }
        result["typeShapeQueries"] = std::move(shapes);
    }
    return result;
}

} // namespace cx::editor
