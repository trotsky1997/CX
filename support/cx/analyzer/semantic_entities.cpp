// SPDX-License-Identifier: Apache-2.0
#include "semantic_entities.hpp"
#include <map>
#include <stdexcept>
#include <string>

namespace cx::analyzer {
namespace {
bool identity(const Json& value) {
    return value.is_number_integer() || (value.is_string() && !value.get<std::string>().empty());
}

const Json& table(const Json& report, const char* field) {
    static const Json empty = Json::array();
    if (!report.contains(field)) return empty;
    if (!report.at(field).is_array())
        throw std::invalid_argument(std::string("Expected an array for ") + field);
    return report.at(field);
}

// Resolve only explicit type references. Preserve the original source record
// independently of the resolved records, including unknown reference values.
Json source_record(const Json& row, const std::map<std::string, const Json*>& types) {
    Json result{{"record", row}, {"typeReferences", Json::array()}};
    const auto add = [&](const Json& owner, const char* field, const std::string& path) {
        if (!owner.is_object() || !owner.contains(field) || owner.at(field).is_null()) return;
        const auto& id = owner.at(field);
        Json ref{{"field", path}, {"id", id}, {"record", nullptr}};
        const auto found = identity(id) ? types.find(id.dump()) : types.end();
        if (found != types.end()) ref["record"] = *found->second;
        result["typeReferences"].push_back(std::move(ref));
    };
    for (const char* field : {"type", "computed", "declared", "expected"}) add(row, field, field);
    if (row.is_object() && row.contains("callContext") && row.at("callContext").is_object()) {
        const auto& call = row.at("callContext");
        add(call, "returnType", "callContext.returnType");
        if (call.contains("parameters") && call.at("parameters").is_array()) {
            const auto& parameters = call.at("parameters");
            for (std::size_t i = 0; i < parameters.size(); ++i)
                add(parameters[i], "type", "callContext.parameters[" + std::to_string(i) + "].type");
        }
    }
    return result;
}

Json query(const Json& report, const Json* id, const std::string* name) {
    if (!report.is_object() || !report.contains("format") || report.at("format") != "cxc.editor-facts.v1")
        throw std::invalid_argument("Expected a cxc.editor-facts.v1 report");
    if (id && !identity(*id)) throw std::invalid_argument("Expected a string or integer entity ID");
    const auto& entities = table(report, "entities");
    const auto& occurrences = table(report, "occurrences");
    const auto& observations = table(report, "observations");
    const auto& type_table = table(report, "types");
    std::map<std::string, const Json*> types;
    for (const auto& type : type_table) {
        if (!type.is_object() || !type.contains("id") || !identity(type.at("id"))) continue;
        if (!types.emplace(type.at("id").dump(), &type).second)
            throw std::invalid_argument("Duplicate type ID in report");
    }
    Json result{{"unit", report.contains("unit") ? report.at("unit") : Json(nullptr)},
                {"matches", Json::array()}, {"ambiguous", false}};
    std::map<std::string, std::size_t> selected;
    std::map<std::string, bool> seen;
    for (const auto& entity : entities) {
        if (!entity.is_object() || !entity.contains("id") || !identity(entity.at("id"))) continue;
        const auto key = entity.at("id").dump();
        if (!seen.emplace(key, true).second) throw std::invalid_argument("Duplicate entity ID in report");
        const bool match = id ? key == id->dump() :
            entity.contains("name") && entity.at("name").is_string() && entity.at("name") == *name;
        if (!match) continue;
        selected.emplace(key, result["matches"].size());
        Json match_record = source_record(entity, types);
        match_record["occurrences"] = Json::array();
        match_record["observations"] = Json::array();
        result["matches"].push_back(std::move(match_record));
    }
    const auto attach = [&](const Json& rows, const char* destination) {
        for (const auto& row : rows) {
            if (!row.is_object()) continue;
            // The compiler's entity field is a reference. An explicit entityId
            // is also accepted when present. Never derive an ID from a name.
            const char* field = row.contains("entity") ? "entity" : "entityId";
            if (!row.contains(field) || !identity(row.at(field))) continue;
            const auto found = selected.find(row.at(field).dump());
            if (found != selected.end())
                result["matches"][found->second][destination].push_back(source_record(row, types));
        }
    };
    attach(occurrences, "occurrences");
    attach(observations, "observations");
    const auto count = result["matches"].size();
    result["ambiguous"] = count > 1;
    result["status"] = count == 0 ? "not-found" : count == 1 ? "available" : "ambiguous";
    return result;
}
} // namespace

Json semantic_entities_by_id(const Json& report, const Json& id) {
    return query(report, &id, nullptr);
}

Json semantic_entities_by_name(const Json& report, const std::string& name) {
    return query(report, nullptr, &name);
}
} // namespace cx::analyzer
