// SPDX-License-Identifier: Apache-2.0
#include "type_graph.hpp"
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace cx::analyzer {
namespace {
bool type_id(const Json& id) {
    return id.is_number_integer() || id.is_string();
}

struct Reference {
    Json target;
    const char* field;
    std::size_t position;
};

std::vector<Reference> references(const Json& record) {
    std::vector<Reference> result;
    for (const char* field : {"element", "owner", "alias", "aliasOf", "underlying", "underlyingType", "qualified", "unqualified", "pointee"}) {
        if (!record.contains(field) || record.at(field).is_null()) continue;
        const auto& value = record.at(field);
        if (value.is_object() && value.contains("type") && type_id(value.at("type")))
            result.push_back({value.at("type"), field, 0});
        else if (value.is_object() && value.contains("typeId") && type_id(value.at("typeId")))
            result.push_back({value.at("typeId"), field, 0});
        else result.push_back({value, field, 0});
    }
    if (record.contains("parameters") && record.at("parameters").is_array()) {
        const auto& parameters = record.at("parameters");
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            const auto& value = parameters[i];
            if (value.is_object() && value.contains("type") && type_id(value.at("type")))
                result.push_back({value.at("type"), "parameters", i});
            else if (value.is_object() && value.contains("typeId") && type_id(value.at("typeId")))
                result.push_back({value.at("typeId"), "parameters", i});
            else result.push_back({value, "parameters", i});
        }
    }
    return result;
}

struct Frame {
    std::string id;
    std::size_t node;
    std::vector<Reference> refs;
    std::size_t next = 0;
};

enum class Visit { active, finished };
}

Json type_graph(const Json& report, const Json& root, std::size_t max_nodes) {
    if (!report.is_object() || !report.contains("format") ||
        report.at("format") != "cxc.editor-facts.v1" ||
        !report.contains("types") || !report.at("types").is_array())
        throw std::invalid_argument("Expected a cxc.editor-facts.v1 type table");
    if (!type_id(root))
        throw std::invalid_argument("The root must be a report-local type ID");

    // JSON serialization distinguishes string IDs from numeric IDs and retains
    // the full integer range within this report.
    std::map<std::string, const Json*> table;
    for (const auto& record : report.at("types")) {
        if (!record.is_object() || !record.contains("id") || !type_id(record.at("id")))
            continue;
        if (!table.emplace(record.at("id").dump(), &record).second)
            throw std::invalid_argument("Duplicate type ID in report");
    }

    Json graph{{"unit", report.contains("unit") ? report.at("unit") : Json(nullptr)},
               {"root", root}, {"nodes", Json::array()}, {"truncated", false}};
    const auto root_key = root.dump();
    if (table.find(root_key) == table.end()) {
        graph["status"] = "unknown-root";
        return graph;
    }
    if (max_nodes == 0) {
        graph["status"] = "truncated";
        graph["truncated"] = true;
        return graph;
    }

    std::map<std::string, Visit> visited;
    std::vector<Frame> stack;
    const auto enter = [&](const std::string& key, const Json& record) {
        const auto index = graph["nodes"].size();
        // Retain the complete compiler record, including qualifiers and any
        // fields introduced by the producer after this reader was written.
        graph["nodes"].push_back(Json{{"id", record.at("id")}, {"record", record},
                                      {"edges", Json::array()}});
        visited.emplace(key, Visit::active);
        stack.push_back(Frame{key, index, references(record), 0});
    };
    enter(root_key, *table.at(root_key));
    while (!stack.empty()) {
        auto& frame = stack.back();
        if (frame.next == frame.refs.size()) {
            visited.at(frame.id) = Visit::finished;
            stack.pop_back();
            continue;
        }
        const Reference ref = frame.refs[frame.next++];
        // Zero denotes an absent relation unless the report defines ID zero.
        if (ref.target.is_number_integer() && ref.target == 0 && !table.contains(ref.target.dump())) continue;
        Json edge{{"field", ref.field}, {"target", ref.target}};
        if (std::string(ref.field) == "parameters") edge["position"] = ref.position;
        const auto node = frame.node;
        const auto key = type_id(ref.target) ? ref.target.dump() : std::string{};
        const auto target = table.find(key);
        const auto seen = visited.find(key);
        bool descend = false;
        if (target == table.end()) {
            edge["status"] = "unknown";
        } else if (seen != visited.end()) {
            edge["status"] = seen->second == Visit::active ? "cycle" : "resolved";
        } else if (graph["nodes"].size() >= max_nodes) {
            edge["status"] = "bounded";
            graph["truncated"] = true;
        } else {
            edge["status"] = "resolved";
            descend = true;
        }
        graph["nodes"][node]["edges"].push_back(std::move(edge));
        if (descend) enter(key, *target->second);
    }
    graph["status"] = graph["truncated"].get<bool>() ? "truncated" : "available";
    return graph;
}
}
