// SPDX-License-Identifier: Apache-2.0
#include "type_context_query.hpp"
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace cx::analyzer {
namespace {
using Json = nlohmann::json;
bool id_valid(const Json& id) {
    return id.is_number_integer() || id.is_string();
}
bool natural(const Json& value) {
    return value.is_number_unsigned() ||
        (value.is_number_integer() && value.get<std::int64_t>() >= 0);
}
bool equal_field(const Json& object, const char* field, const Json& value) {
    return object.is_object() && object.contains(field) && object.at(field) == value;
}
bool source_matches(const Json& object, const Json& source) {
    return equal_field(object, "file", source) || equal_field(object, "source", source);
}
// A CXC byte range belongs to its physical file. Presumed source/line
// coordinates may refer to a different file after preprocessing.
const Json* physical_range(const Json& row, const Json& source) {
    const auto it = row.find("range");
    if (it == row.end() || !it->is_object() || !equal_field(*it, "file", source) ||
        !it->contains("beginByte") || !natural(it->at("beginByte")) ||
        !it->contains("endByte") || !natural(it->at("endByte")) ||
        it->at("endByte").get<std::uint64_t>() <= it->at("beginByte").get<std::uint64_t>())
        return nullptr;
    return &*it;
}
bool location_matches(const Json& row, const Json& request) {
    if (!row.is_object()) return false;
    const bool range = equal_field(row, "extent", "byte-range");
    if (request.contains("byteOffset") || request.contains("beginByte")) {
        const auto* physical = range ? physical_range(row, request.at("source")) : nullptr;
        if (!physical) return false;
        if (request.contains("byteOffset")) {
            const auto offset = request.at("byteOffset").get<std::uint64_t>();
            return physical->at("beginByte").get<std::uint64_t>() <= offset &&
                   offset < physical->at("endByte").get<std::uint64_t>();
        }
        return equal_field(*physical, "beginByte", request.at("beginByte")) &&
               equal_field(*physical, "endByte", request.at("endByte"));
    }
    if (request.contains("line")) {
        if (range) return false;
        return source_matches(row, request.at("source")) &&
            equal_field(row, "line", request.at("line")) &&
            equal_field(row, "column", request.at("column"));
    }
    if (request.contains("source")) {
        if (range) return physical_range(row, request.at("source")) != nullptr;
        return source_matches(row, request.at("source"));
    }
    return true;
}
struct Ref {
    Json id;
    std::string field;
    std::size_t position;
};
std::vector<Ref> references(const Json& record) {
    std::vector<Ref> refs;
    const auto add = [&](const Json& value, const char* field, std::size_t position) {
        if (value.is_object() && value.contains("type") && id_valid(value.at("type")))
            refs.push_back({value.at("type"), field, position});
        else if (value.is_object() && value.contains("typeId") && id_valid(value.at("typeId")))
            refs.push_back({value.at("typeId"), field, position});
        else refs.push_back({value, field, position});
    };
    for (const char* field : {"element", "owner", "alias", "aliasOf", "underlying",
                              "underlyingType", "qualified", "unqualified", "pointee"}) {
        if (record.contains(field) && !record.at(field).is_null())
            add(record.at(field), field, 0);
    }
    if (record.contains("parameters") && record.at("parameters").is_array()) {
        const auto& params = record.at("parameters");
        for (std::size_t i = 0; i < params.size(); ++i)
            add(params[i], "parameters", i);
    }
    return refs;
}
struct Frame {
    std::string key;
    std::size_t node;
    std::vector<Ref> refs;
    std::size_t next = 0;
};
}

Json type_context_query(const Json& report, const Json& request, std::size_t max_output) {
    if (!report.is_object() || !equal_field(report, "format", "cxc.editor-facts.v1") ||
        !report.contains("types") || !report.at("types").is_array() ||
        !report.contains("observations") || !report.at("observations").is_array())
        throw std::invalid_argument("Expected cxc.editor-facts.v1 types and observations");
    if (!request.is_object()) throw std::invalid_argument("Expected a query object");
    const bool range = request.contains("beginByte") || request.contains("endByte");
    const bool point = request.contains("line") || request.contains("column");
    const bool offset = request.contains("byteOffset");
    if ((range && point) || (offset && (range || point)) ||
        ((range || point || offset) && !request.contains("source")) ||
        (offset && (!natural(request.at("byteOffset")) || request.at("source")=="" ||
            (report.contains("columnUnit") && report.at("columnUnit")!="byte"))) ||
        (request.contains("source") && !request.at("source").is_string()) ||
        (range && (!request.contains("beginByte") || !request.contains("endByte") ||
            !natural(request.at("beginByte")) || !natural(request.at("endByte")) ||
            request.at("endByte") < request.at("beginByte"))) ||
        (point && (!request.contains("line") || !request.contains("column") ||
            !natural(request.at("line")) || !natural(request.at("column")) ||
            request.at("line") == 0 || request.at("column") == 0 ||
            (report.contains("columnUnit") && report.at("columnUnit") != "byte"))) ||
        (request.contains("typeId") && !id_valid(request.at("typeId"))))
        throw std::invalid_argument("Invalid type context selector");

    std::map<std::string, const Json*> table;
    for (const auto& record : report.at("types")) {
        if (!record.is_object() || !record.contains("id") || !id_valid(record.at("id"))) continue;
        if (!table.emplace(record.at("id").dump(), &record).second)
            throw std::invalid_argument("Duplicate type ID in report");
    }
    Json result{{"unit", report.contains("unit") ? report.at("unit") : Json(nullptr)},
                {"observations", Json::array()}, {"typeShapeQueries", Json::array()},
                {"nodes", Json::array()}, {"issues", Json::array()}, {"truncated", false}};
    if (report.contains("snapshot")) result["snapshot"] = report.at("snapshot");
    std::size_t remaining = max_output;
    const auto take = [&]() {
        if (!remaining) { result["truncated"] = true; return false; }
        --remaining;
        return true;
    };
    std::vector<Json> roots;
    std::set<std::string> root_keys;
    const auto root = [&](const Json& id) {
        if (id_valid(id) && root_keys.insert(id.dump()).second) roots.push_back(id);
    };
    const auto resolve = [&](const Json& id) -> Json {
        if (id.is_null()) return Json{{"status", "unavailable"}};
        if (!id_valid(id)) return Json{{"status", "invalid"}, {"id", id}};
        const auto found = table.find(id.dump());
        if (found == table.end()) return Json{{"status", "unknown"}, {"id", id}};
        return Json{{"status", "resolved"}, {"id", id}, {"record", *found->second}};
    };
    if (request.contains("typeId") && !range && !point && !offset && !request.contains("source"))
        root(request.at("typeId"));
    for (const auto& row : report.at("observations")) {
        if (!location_matches(row, request)) continue;
        Json types = Json::array();
        const auto add = [&](const Json& owner, const char* field, const std::string& role) {
            if (!owner.is_object() || !owner.contains(field)) return;
            const auto& id = owner.at(field);
            Json entry = resolve(id);
            entry["role"] = role;
            types.push_back(std::move(entry));
        };
        add(row, "computed", "computed");
        add(row, "declared", "declared");
        add(row, "expected", "expected");
        if (row.contains("callContext") && row.at("callContext").is_object()) {
            const auto& call = row.at("callContext");
            add(call, "returnType", "call-return");
            if (call.contains("parameters") && call.at("parameters").is_array()) {
                const auto& params = call.at("parameters");
                for (std::size_t i = 0; i < params.size(); ++i) {
                    const auto before = types.size();
                    add(params[i], "type", "call-parameter");
                    if (types.size() != before) types.back()["position"] = i;
                }
            }
        }
        if (request.contains("typeId")) {
            bool found = false;
            for (const auto& t : types)
                if (equal_field(t, "id", request.at("typeId"))) found = true;
            if (!found) continue;
        }
        if (!take()) break;
        for (const auto& t : types) if (t.contains("id")) root(t.at("id"));
        result["observations"].push_back(Json{{"observation", row}, {"types", std::move(types)}});
    }
    if (report.contains("typeShapeQueries") && report.at("typeShapeQueries").is_array()) {
        for (const auto& query : report.at("typeShapeQueries")) {
            if (!query.is_object()) continue;
            if (range || point || offset || request.contains("source")) {
                if (!location_matches(query, request)) continue;
            }
            const char* fields[] = {"typeId", "root"};
            if (request.contains("typeId") &&
                !equal_field(query, "typeId", request.at("typeId")) &&
                !equal_field(query, "root", request.at("typeId"))) continue;
            if (!take()) break;
            result["typeShapeQueries"].push_back(query);
            for (const auto field : fields) if (query.contains(field)) root(query.at(field));
        }
    }
    if (request.contains("typeId") && table.find(request.at("typeId").dump()) == table.end()) {
        if (take()) result["issues"].push_back(Json{{"status", "unknown-type"}, {"id", request.at("typeId")}});
    }

    std::set<std::string> active, finished;
    std::vector<Frame> stack;
    const auto enter = [&](const Json& id) {
        const auto key = id.dump();
        const auto& record = *table.at(key);
        const auto index = result["nodes"].size();
        result["nodes"].push_back(Json{{"id", id}, {"record", record}, {"edges", Json::array()}});
        active.insert(key);
        stack.push_back(Frame{key, index, references(record), 0});
    };
    for (const auto& id : roots) {
        const auto key = id.dump();
        if (table.find(key) == table.end() || finished.count(key)) continue;
        if (!take()) break;
        enter(id);
        while (!stack.empty()) {
            auto& frame = stack.back();
            if (frame.next == frame.refs.size()) {
                active.erase(frame.key);
                finished.insert(frame.key);
                stack.pop_back();
                continue;
            }
            const auto ref = frame.refs[frame.next++];
            const auto index = frame.node;
            Json edge{{"field", ref.field}, {"target", ref.id}};
            if (ref.field == "parameters") edge["position"] = ref.position;
            const auto target = id_valid(ref.id) ? ref.id.dump() : std::string{};
            bool descend = false;
            if (table.find(target) == table.end()) edge["status"] = "unknown";
            else if (active.count(target)) edge["status"] = "cycle";
            else if (finished.count(target)) edge["status"] = "resolved";
            else if (!take()) edge["status"] = "bounded";
            else { edge["status"] = "resolved"; descend = true; }
            result["nodes"][index]["edges"].push_back(std::move(edge));
            if (descend) enter(ref.id);
        }
    }
    return result;
}
}
