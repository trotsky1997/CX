// SPDX-License-Identifier: Apache-2.0
#include "editor_tsp_python_type_records.hpp"
#include <algorithm>
#include <map>
#include <set>
namespace cx::editor {
namespace {
constexpr std::uint64_t max_json_integer = 9007199254740991ull;
constexpr std::size_t max_records = 8192, max_nodes = 65535, max_depth = 64;
constexpr const char* reference_kind = "cx.python-type-record-ref/1";
[[noreturn]] void invalid(const string& field, const string& message) { throw RpcFault(-32602, field + ": " + message, {{"field", field}, {"provider", "explicit-python-records"}}); }
std::uint64_t identifier(const Json& value, const string& field) {
    if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<std::int64_t>() < 0)) invalid(field, "expected a nonnegative integer");
    const auto result = value.get<std::uint64_t>();
    if (result > max_json_integer) invalid(field, "integer exceeds the JSON exact-integer range");
    return result;
}
int base(const Json& type, const string& field) {
    if (!type.is_object() || !type.contains("id") || !type.contains("kind") || !type.contains("flags")) invalid(field, "expected an explicit TSP Type record with id/kind/flags");
    identifier(type.at("id"), field + ".id"); identifier(type.at("flags"), field + ".flags");
    const auto kind = identifier(type.at("kind"), field + ".kind");
    if (kind > 10) invalid(field + ".kind", "unsupported TSP Type discriminator");
    if (kind == 9) {
        if (!type.contains("typeReferenceId")) invalid(field, "TypeReference requires typeReferenceId");
        identifier(type.at("typeReferenceId"), field + ".typeReferenceId");
    }
    if (kind == 0 && (!type.contains("name") || !type.at("name").is_string() ||
        std::set<string>{"unknown", "any", "unbound", "ellipsis", "never", "noreturn"}.count(type.at("name").get<string>()) == 0))
        invalid(field, "BuiltIn Type requires its supplied special-type name");
    if ((kind == 1 || kind == 2 || kind == 3) && (!type.contains("declaration") || !type.at("declaration").is_object())) invalid(field, "declared/function/class Type requires an explicit declaration");
    if (kind == 4 && (!type.contains("subTypes") || !type.at("subTypes").is_array())) invalid(field, "Union Type requires subTypes");
    if (kind == 5 && (!type.contains("moduleName") || !type.at("moduleName").is_string() || !type.contains("uri") || !type.at("uri").is_string())) invalid(field, "Module Type requires moduleName and uri");
    if (kind == 7 && (!type.contains("overloads") || !type.at("overloads").is_array())) invalid(field, "Overloaded Type requires overloads");
    if (kind == 8 && (!type.contains("stubContent") || !type.at("stubContent").is_string() || !type.contains("metadata") || !type.at("metadata").is_object())) invalid(field, "Synthesized Type requires explicit stubContent and metadata");
    if (kind == 10 && (!type.contains("candidates") || !type.at("candidates").is_array() || !type.contains("baselineType") || !type.at("baselineType").is_object() ||
        !type.contains("uncertaintyKind") || (type.at("uncertaintyKind") != "any" && type.at("uncertaintyKind") != "unknown"))) invalid(field, "OverloadResult requires explicit candidates, baselineType and uncertaintyKind");
    return static_cast<int>(kind);
}
bool is_type(const Json& value) {
    return value.is_object() && ((value.contains("id") && value.contains("kind") && value.contains("flags")) || value.contains("typeReferenceId"));
}
void collect_ids(const Json& value, std::set<std::uint64_t>& ids, std::size_t& nodes, std::size_t depth = 0) {
    if (depth > max_depth || ++nodes > max_nodes) invalid("pythonTypeRecords", "record graph exceeds its structural bounds");
    if (is_type(value)) {
        const auto kind = base(value, "pythonTypeRecords"); ids.insert(identifier(value.at("id"), "Type.id"));
        if (kind == 9) ids.insert(identifier(value.at("typeReferenceId"), "Type.typeReferenceId"));
    }
    if (value.is_structured()) for (const auto& child : value) collect_ids(child, ids, nodes, depth + 1);
}
void range_binding(const Json& range, const string& source) {
    if (!range.is_object() || !range.contains("start") || !range.contains("end")) invalid("observations.range", "expected an exact UTF-16 source range");
    try {
        const auto begin = position_offset(source, range.at("start")), end = position_offset(source, range.at("end"));
        if (begin > end || offset_position(source, begin) != range.at("start") || offset_position(source, end) != range.at("end")) invalid("observations.range", "range does not address the supplied exact buffer");
    } catch (const RpcFault&) { throw; }
      catch (const std::exception&) { invalid("observations.range", "range does not address the supplied exact buffer"); }
}
class Response {
    std::map<std::uint64_t, Json> records_;
    std::map<std::uint64_t, std::uint64_t> wire_;
    std::map<std::uint64_t, Json> definitions_;
    std::set<std::uint64_t> emitted_, resolving_;
    std::size_t nodes_ = 0;
    void index(const Json& value) {
        if (is_type(value)) {
            const auto kind = base(value, "Type");
            const auto id = identifier(value.at("id"), "Type.id");
            const auto prior = records_.find(id);
            if (prior == records_.end() || (prior->second.at("kind") == 9 && kind != 9)) records_[id] = value;
            else if (kind != 9 && prior->second.at("kind") != 9 && prior->second != value)
                invalid("Type.id", "document contains conflicting concrete definitions for a type ID");
        }
        if (value.is_structured()) for (const auto& child : value) index(child);
    }
    Json type(const Json& value, std::size_t depth) {
        const auto kind = base(value, "Type");
        const auto id = identifier(value.at("id"), "Type.id");
        if (kind == 9) {
            const auto target = identifier(value.at("typeReferenceId"), "Type.typeReferenceId");
            if (!emitted_.contains(target)) return record(target, depth + 1);
            Json reference = value; reference["id"] = wire_.at(id); reference["typeReferenceId"] = wire_.at(target); return reference;
        }
        if (const auto prior = definitions_.find(id); prior != definitions_.end() && prior->second != value) invalid("Type.id", "one response contains conflicting definitions for a type ID");
        definitions_[id] = value;
        if (!emitted_.insert(id).second) return {{"id", wire_.at(id)}, {"kind", 9}, {"flags", value.at("flags")}, {"typeReferenceId", wire_.at(id)}};
        Json result = value; result["id"] = wire_.at(id);
        for (auto& [field, child] : result.items()) if (field != "id" && field != "kind" && field != "flags") child = visit(child, depth + 1);
        return result;
    }
    Json record(std::uint64_t id, std::size_t depth) {
        const auto found = records_.find(id);
        if (found == records_.end()) invalid("Type.typeReferenceId", "referenced record is absent from this document/report");
        if (!resolving_.insert(id).second && !emitted_.contains(id)) invalid("Type.typeReferenceId", "reference-only cycle has no concrete type definition");
        auto result = visit(found->second, depth + 1); resolving_.erase(id); return result;
    }
    Json visit(const Json& value, std::size_t depth) {
        if (depth > max_depth || ++nodes_ > max_nodes) invalid("Type", "response graph exceeds its structural bounds");
        if (is_type(value)) return type(value, depth);
        if (value.is_array()) { Json result = Json::array(); for (const auto& item : value) result.push_back(visit(item, depth + 1)); return result; }
        if (value.is_object()) { Json result = Json::object(); for (const auto& [key, child] : value.items()) result[key] = visit(child, depth + 1); return result; }
        return value;
    }
public:
    Response(const Json& table, const Json& root, std::uint64_t space) {
        const auto normalized = normalize_python_type_records(table);
        std::set<std::uint64_t> ids; std::size_t nodes = 0;
        collect_ids(normalized, ids, nodes);
        if (!python_type_record_reference(root)) collect_ids(root, ids, nodes);
        index(normalized);
        if (!python_type_record_reference(root)) index(root);
        std::uint64_t ordinal = 0;
        for (const auto id : ids) wire_[id] = space * (max_nodes + 1) + ++ordinal;
    }
    Json run(const Json& value) {
        if (python_type_record_reference(value)) {
            if (!value.contains("id")) invalid("type record root", "record reference requires an explicit ID");
            return record(identifier(value.at("id"), "type record root"), 0);
        }
        return visit(value, 0);
    }
};
}
bool python_type_record_reference(const Json& value) { return value.is_object() && value.value("kind", Json{}) == reference_kind; }
Json normalize_python_type_records(const Json& input) {
    if (!input.is_array() || input.size() > max_records) invalid("pythonTypeRecords", "expected at most 8192 explicit Type records");
    std::set<std::uint64_t> ids; std::size_t nodes = 0;
    for (const auto& row : input) {
        base(row, "pythonTypeRecords[]");
        if (!ids.insert(identifier(row.at("id"), "pythonTypeRecords[].id")).second) invalid("pythonTypeRecords[].id", "duplicate top-level type record ID");
    }
    ids.clear(); collect_ids(input, ids, nodes);
    return input;
}
Json python_type_record_facts(const Json& report) {
    if (!report.is_object() || report.value("format", string{}) != "cx-python-type-records/1" || !report.contains("provider") || !report.at("provider").is_string() || report.at("provider").get_ref<const string&>().empty() ||
        !report.contains("documents") || !report.at("documents").is_object() || report.at("documents").size() > 4096) invalid("report", "expected an explicit Python type-record provider report");
    Json facts{{"format", "cx-editor-facts/1"}, {"provider", report.at("provider")}, {"language", "python"}, {"documents", Json::object()}};
    if (report.contains("snapshot")) { identifier(report.at("snapshot"), "snapshot"); facts["snapshot"] = report.at("snapshot"); }
    std::set<string> documents;
    for (const auto& [uri, input] : report.at("documents").items()) {
        if (!documents.insert(document_uri_key(uri)).second) invalid("documents", "URI aliases cannot introduce multiple record tables for one document");
        if (!input.is_object() || !input.contains("version") || !input.at("version").is_number_integer() || !input.contains("sourceText") || !input.at("sourceText").is_string() ||
            !input.contains("typeRecords")) invalid("documents", "each Python document requires version, exact sourceText and typeRecords");
        const auto table = normalize_python_type_records(input.at("typeRecords"));
        const auto observations = input.value("observations", input.value("types", Json::array()));
        if (!observations.is_array() || observations.size() > 16384) invalid("observations", "expected a bounded type observation array");
        Json document{{"language", "python"}, {"version", input.at("version")}, {"sourceText", input.at("sourceText")},
            {"pythonTypeRecords", table}, {"types", Json::array()}};
        if (input.contains("snapshot")) { identifier(input.at("snapshot"), "documents.snapshot"); document["snapshot"] = input.at("snapshot"); }
        for (const auto& observation : observations) {
            if (!observation.is_object() || !observation.contains("range")) invalid("observations", "an observation requires an exact source range");
            range_binding(observation.at("range"), input.at("sourceText").get_ref<const string&>());
            Json type{{"range", observation.at("range")}};
            for (const auto* field : {"computed", "declared", "expected"}) if (observation.contains(field)) {
                const auto& value = observation.at(field);
                if (value.is_null()) type[field] = nullptr;
                else if (value.is_number_integer()) type[field] = {{"kind", reference_kind}, {"id", identifier(value, string("observations.") + field)}};
                else if (value.is_object()) { base(value, string("observations.") + field); type[field] = value; }
                else invalid(string("observations.") + field, "expected an explicit record ID, TSP Type object, or null");
            }
            document["types"].push_back(std::move(type));
        }
        facts["documents"][uri] = std::move(document);
        if (input.contains("searchPaths")) facts["pythonSearchPaths"][uri] = input.at("searchPaths");
        else if (report.contains("searchPaths")) facts["pythonSearchPaths"][uri] = report.at("searchPaths");
    }
    return facts;
}
Json python_type_record_response(const Session& session, const string& uri, const Json& document, const Json& value) {
    if (!document.contains("pythonTypeRecords")) {
        if (python_type_record_reference(value)) invalid("pythonTypeRecords", "this document has no owning record table");
        return value;
    }
    std::uint64_t space = 0; bool found = false;
    if (session.facts.contains("documents")) for (const auto& [key, ignored] : session.facts.at("documents").items()) {
        (void)ignored; ++space;
        if (document_uri_key(key) == document_uri_key(uri)) { found = true; break; }
    }
    if (!found || space > 4096) invalid("documents", "type graph has no current document ownership");
    return Response(document.at("pythonTypeRecords"), value, space).run(value);
}
}
