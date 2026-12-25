// SPDX-License-Identifier: Apache-2.0
#include "constraint_query.hpp"
#include "detail.hpp"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace cx::analyzer {
namespace {

constexpr std::size_t kMaxNestedEntries = 1024;

struct QueryFilter {
    std::optional<Json> snapshot;
    std::optional<Json> entity;
    std::optional<std::string> type_id_dump;
    std::optional<std::string> type_spelling;
    std::optional<std::string> type_id_or_spelling;
    std::optional<std::string> file;
    std::optional<std::uint64_t> begin_byte;
    std::optional<std::uint64_t> end_byte;
    std::optional<std::uint64_t> start_line;
    std::optional<std::uint64_t> end_line;
    bool include_constraints = true;
    bool include_overloads = true;
    std::size_t limit = Limits{}.records;

    bool has_byte_range() const noexcept {
        return begin_byte.has_value() && end_byte.has_value();
    }

    bool has_line_range() const noexcept {
        return start_line.has_value() && end_line.has_value();
    }
};

struct MaterialState {
    const Json unit;
    std::string material_id;
    std::map<std::string, Json> types;
    bool string_type_ids = false;
    Json limitations = Json::array();
    std::set<std::string> seen_limitations;

    void add_limitation(const std::string& code, const std::string& message) {
        const std::string key = code + '\0' + message;
        if (!seen_limitations.insert(key).second) return;
        if (limitations.size() >= Limits{}.records) return;
        Json entry{{"code", code}, {"message", message}};
        if (!material_id.empty()) entry["materialId"] = material_id;
        limitations.push_back(std::move(entry));
    }
};

std::string normalize_path(const std::string& raw) {
    if (raw.empty()) return {};
    return std::filesystem::path(raw).lexically_normal().generic_string();
}

std::string first_non_empty_text(const Json& obj, std::initializer_list<const char*> keys) {
    for (const char* key : keys) {
        const auto value = detail::text(obj, key);
        if (!value.empty()) return value;
    }
    return {};
}

bool is_valid_type_id(const Json& value) {
    return value.is_number_integer() || value.is_string();
}

Json resolve_type(const Json& value, bool explicit_id, MaterialState& state) {
    if (value.is_null()) return nullptr;
    if (value.is_object() && detail::text(value, "kind") == "cx.native-type/1") return value;

    if (is_valid_type_id(value)) {
        const auto found = state.types.find(value.dump());
        if (found != state.types.end()) {
            Json result{
                {"kind", "cx.native-type/1"},
                {"provider", "cxc"},
                {"origin", "cxc.editor-facts.v1"},
                {"spelling", found->second.at("spelling")},
                {"reportTypeId", value},
                {"reportUnit", state.unit},
                {"typeRecord", found->second}
            };
            if (!state.material_id.empty()) result["materialId"] = state.material_id;
            if (found->second.contains("kind")) result["typeKind"] = found->second.at("kind");
            return result;
        }
        if (value.is_number_integer() || explicit_id || (value.is_string() && state.string_type_ids)) {
            state.add_limitation("unknown_type", "A record refers to a type absent from this material");
            return nullptr;
        }
    }
    return value;
}

void resolve_type_field(Json& target, const char* field, MaterialState& state) {
    if (!target.contains(field) || target.at(field).is_null()) return;
    const Json raw = target.at(field);
    Json resolved = resolve_type(raw, false, state);
    if (resolved.is_null() && is_valid_type_id(raw)) {
        target["reportTypeId"] = raw;
    }
    target[field] = std::move(resolved);
}

void resolve_type_id_field(Json& target, const char* id_field, const char* out_field, MaterialState& state) {
    if (!target.contains(id_field) || target.at(id_field).is_null()) return;
    const Json raw = target.at(id_field);
    if (!target.contains("reportTypeId")) target["reportTypeId"] = raw;
    Json resolved = resolve_type(raw, true, state);
    if (!target.contains(out_field) || target.at(out_field).is_null()) {
        target[out_field] = std::move(resolved);
    }
}

Json normalize_parameter(const Json& raw, MaterialState& state) {
    if (!raw.is_object()) return raw;
    Json out = raw;
    resolve_type_id_field(out, "typeId", "type", state);
    resolve_type_field(out, "type", state);
    return out;
}

void normalize_parameter_array(Json& container, const char* field, MaterialState& state) {
    if (!container.contains(field) || !container.at(field).is_array()) return;
    if (container.at(field).size() > kMaxNestedEntries) {
        throw Error("record_limit", "Parameters exceed the analyzer budget");
    }
    for (auto& item : container[field]) {
        item = normalize_parameter(item, state);
    }
}

Json normalize_constraint_context(const Json& raw, MaterialState& state) {
    Json out = raw;
    out["reportUnit"] = state.unit;
    if (!state.material_id.empty()) out["materialId"] = state.material_id;

    // Never infer satisfiability from expressions, types, or statuses.
    if (!raw.contains("satisfiability") || raw.at("satisfiability").is_null()) {
        out["satisfiability"] = "unavailable";
    }
    out["satisfiabilityInferred"] = false;

    resolve_type_id_field(out, "typeId", "type", state);
    resolve_type_id_field(out, "subjectTypeId", "subjectType", state);
    for (const char* field : {"type", "subjectType", "targetType"}) {
        resolve_type_field(out, field, state);
    }
    for (const char* array_field : {"parameters", "templateParameters", "arguments", "templateArguments"}) {
        normalize_parameter_array(out, array_field, state);
    }
    for (const char* sub_field : {"constraints", "clauses", "atoms"}) {
        if (!out.contains(sub_field) || !out.at(sub_field).is_array()) continue;
        if (out.at(sub_field).size() > kMaxNestedEntries) {
            throw Error("record_limit", "Constraint clauses exceed the analyzer budget");
        }
        for (auto& clause : out[sub_field]) {
            if (clause.is_object()) {
                clause = normalize_constraint_context(clause, state);
            }
        }
    }
    return out;
}

Json normalize_call_context(const Json& raw, MaterialState& state) {
    Json out = raw;
    resolve_type_field(out, "returnType", state);
    normalize_parameter_array(out, "parameters", state);
    out["reportUnit"] = state.unit;
    if (!state.material_id.empty()) out["materialId"] = state.material_id;
    return out;
}

bool extract_location(const Json& row, Json& out, MaterialState& state) {
    const std::string extent = detail::text(row, "extent");
    if (row.contains("range")) {
        if (!row.at("range").is_object()) {
            state.add_limitation("invalid_physical_range", "Observation range is not an object");
            return extent != "byte-range";
        }
        const auto& range = row.at("range");
        std::string file = first_non_empty_text(range, {"file", "source"});
        if (file.empty()) file = first_non_empty_text(row, {"file", "source"});
        file = normalize_path(file);

        const bool has_begin = range.contains("beginByte") && detail::natural(range.at("beginByte"));
        const bool has_end = range.contains("endByte") && detail::natural(range.at("endByte"));
        if (has_begin && has_end) {
            const auto begin = range.at("beginByte").get<std::uint64_t>();
            const auto end = range.at("endByte").get<std::uint64_t>();
            if (begin > end) {
                state.add_limitation("invalid_physical_range", "Compiler byte-range has beginByte greater than endByte");
                return false;
            }
            Json out_range{{"beginByte", begin}, {"endByte", end}};
            if (!file.empty()) {
                out_range["file"] = file;
                out["source"] = file;
            }
            out["range"] = std::move(out_range);
            out["offset"] = begin;
            out["length"] = end - begin;
            out["rangeMeaning"] = (extent == "byte-range")
                ? "compiler-identifier-byte-range"
                : "compiler-byte-range";
        } else if (extent == "byte-range") {
            state.add_limitation("missing_physical_range", "Compiler byte-range observation has no valid beginByte/endByte");
            return false;
        } else if (!file.empty()) {
            out["source"] = file;
        }

        if (range.contains("startLine") && detail::natural(range.at("startLine"))) {
            out["line"] = range.at("startLine");
        }
        if (range.contains("endLine") && detail::natural(range.at("endLine"))) {
            out["endLine"] = range.at("endLine");
        }
    } else if (extent == "byte-range") {
        state.add_limitation("missing_physical_range", "Compiler byte-range observation has no physical range");
        return false;
    } else {
        const std::string file = normalize_path(first_non_empty_text(row, {"file", "source"}));
        if (!file.empty()) out["source"] = file;
        if (row.contains("offset") && detail::natural(row.at("offset"))) {
            const auto offset = row.at("offset").get<std::uint64_t>();
            std::uint64_t length = 0;
            if (row.contains("length")) {
                if (!detail::natural(row.at("length"))) {
                    state.add_limitation("invalid_physical_range", "Compiler offset length is not a non-negative integer");
                    return false;
                }
                length = row.at("length").get<std::uint64_t>();
            }
            if (offset > std::numeric_limits<std::uint64_t>::max() - length) {
                state.add_limitation("invalid_physical_range", "Compiler offset plus length overflows");
                return false;
            }
            out["offset"] = offset;
            out["length"] = length;
            Json out_range{{"beginByte", offset}, {"endByte", offset + length}};
            if (!file.empty()) out_range["file"] = file;
            out["range"] = std::move(out_range);
        }
    }

    if (row.contains("location") && row.at("location").is_object()) {
        out["location"] = row.at("location");
        if (!out.contains("line") && row.at("location").contains("line") &&
            detail::natural(row.at("location").at("line"))) {
            out["line"] = row.at("location").at("line");
        }
    }
    if (!out.contains("line") && row.contains("line") && detail::natural(row.at("line"))) {
        out["line"] = row.at("line");
    }
    if (row.contains("column") && detail::natural(row.at("column"))) {
        out["column"] = row.at("column");
    }
    return true;
}

Json normalize_candidate(const Json& raw, MaterialState& state) {
    if (!raw.is_object()) return raw;
    Json out = raw;
    if (!state.material_id.empty()) out["materialId"] = state.material_id;
    resolve_type_id_field(out, "typeId", "type", state);
    resolve_type_id_field(out, "returnTypeId", "returnType", state);
    resolve_type_field(out, "type", state);
    resolve_type_field(out, "returnType", state);
    normalize_parameter_array(out, "parameters", state);
    if (raw.contains("constraintContext") && raw.at("constraintContext").is_object()) {
        out["constraintContext"] = normalize_constraint_context(raw.at("constraintContext"), state);
    }
    if (raw.contains("range") || raw.contains("file") || raw.contains("source")) {
        Json loc = Json::object();
        if (extract_location(raw, loc, state)) {
            for (const char* field : {"source", "range", "offset", "length", "line", "endLine", "column", "location"}) {
                if (loc.contains(field) && !out.contains(field)) {
                    out[field] = loc.at(field);
                }
            }
        }
    }
    return out;
}

void copy_common_fields(const Json& src, Json& dst, MaterialState& state) {
    for (const char* field : {"name", "entity", "kind", "expectedContext", "status", "reason", "diagnostic"}) {
        if (src.contains(field)) dst[field] = src.at(field);
    }
    for (const char* type_field : {"computed", "declared", "expected", "type", "returnType", "expectedType"}) {
        if (src.contains(type_field)) {
            dst[type_field] = src.at(type_field);
            resolve_type_field(dst, type_field, state);
        }
    }
    if (src.contains("callContext") && src.at("callContext").is_object()) {
        dst["callContext"] = normalize_call_context(src.at("callContext"), state);
    }
    dst["reportUnit"] = state.unit;
    if (!state.material_id.empty()) dst["materialId"] = state.material_id;
}

std::optional<Json> build_constraint_record(const Json& row, const Json& cc_obj, MaterialState& state) {
    Json record = Json::object();
    if (!extract_location(row, record, state)) return std::nullopt;
    copy_common_fields(row, record, state);
    record["recordKind"] = "constraint-context";
    record["constraintContext"] = normalize_constraint_context(cc_obj, state);
    if (!record.contains("entity") && record["constraintContext"].contains("entity")) {
        record["entity"] = record["constraintContext"].at("entity");
    }
    return record;
}

std::optional<Json> build_overload_record(const Json& row, const Json* overload_sub, MaterialState& state) {
    Json record = Json::object();
    if (!extract_location(row, record, state)) return std::nullopt;
    copy_common_fields(row, record, state);
    record["recordKind"] = "overload-resolution";

    const Json& payload = overload_sub != nullptr ? *overload_sub : row;
    if (overload_sub != nullptr) {
        for (const char* field : {"entity", "name", "callee", "kind", "status", "selected", "winner", "reason", "diagnostic", "viable"}) {
            if (payload.contains(field)) record[field] = payload.at(field);
        }
        for (const char* type_field : {"type", "returnType", "expectedType"}) {
            if (payload.contains(type_field)) {
                record[type_field] = payload.at(type_field);
                resolve_type_field(record, type_field, state);
            }
        }
    } else if (payload.contains("callee")) {
        record["callee"] = payload.at("callee");
    } else {
        for (const char* field : {"selected", "winner", "viable"}) {
            if (payload.contains(field)) record[field] = payload.at(field);
        }
    }

    if (payload.contains("parameters") && payload.at("parameters").is_array()) {
        record["parameters"] = payload.at("parameters");
        normalize_parameter_array(record, "parameters", state);
    }
    if (payload.contains("candidates") && payload.at("candidates").is_array()) {
        if (payload.at("candidates").size() > kMaxNestedEntries) {
            throw Error("record_limit", "Overload candidates exceed the analyzer budget");
        }
        Json candidates = Json::array();
        for (const auto& candidate : payload.at("candidates")) {
            candidates.push_back(normalize_candidate(candidate, state));
        }
        record["candidates"] = std::move(candidates);
    }
    if (payload.contains("constraintContext") && payload.at("constraintContext").is_object()) {
        record["constraintContext"] = normalize_constraint_context(payload.at("constraintContext"), state);
    }
    return record;
}

void collect_types(const Json& node, const MaterialState& state, std::set<std::string>& id_dumps, std::set<std::string>& spellings) {
    if (node.is_object()) {
        if (detail::text(node, "kind") == "cx.native-type/1") {
            if (node.contains("reportTypeId") && !node.at("reportTypeId").is_null()) {
                id_dumps.insert(node.at("reportTypeId").dump());
            }
            const auto spelling = detail::text(node, "spelling");
            if (!spelling.empty()) spellings.insert(spelling);
            return;
        }
        for (const char* id_key : {"reportTypeId", "typeId", "subjectTypeId", "returnTypeId"}) {
            if (node.contains(id_key) && is_valid_type_id(node.at(id_key))) {
                const auto dump = node.at(id_key).dump();
                id_dumps.insert(dump);
                const auto found = state.types.find(dump);
                if (found != state.types.end()) {
                    spellings.insert(found->second.at("spelling").get<std::string>());
                }
            }
        }
        for (const char* type_key : {"computed", "declared", "expected", "type", "returnType", "subjectType", "targetType", "expectedType"}) {
            if (!node.contains(type_key)) continue;
            const auto& val = node.at(type_key);
            if (val.is_object()) {
                collect_types(val, state, id_dumps, spellings);
            } else if (is_valid_type_id(val)) {
                const auto dump = val.dump();
                id_dumps.insert(dump);
                if (val.is_string()) spellings.insert(val.get<std::string>());
                const auto found = state.types.find(dump);
                if (found != state.types.end()) {
                    spellings.insert(found->second.at("spelling").get<std::string>());
                }
            }
        }
        for (const auto& [key, child] : node.items()) {
            if (key == "typeRecord") continue;
            if (child.is_object() || child.is_array()) {
                collect_types(child, state, id_dumps, spellings);
            }
        }
    } else if (node.is_array()) {
        for (const auto& item : node) {
            if (item.is_object() || item.is_array()) {
                collect_types(item, state, id_dumps, spellings);
            }
        }
    }
}

bool matches_entity(const Json& record, const Json& expected_entity) {
    if (record.contains("entity") && record.at("entity") == expected_entity) return true;
    if (record.contains("constraintContext") && record.at("constraintContext").is_object()) {
        const auto& cc = record.at("constraintContext");
        if (cc.contains("entity") && cc.at("entity") == expected_entity) return true;
    }
    if (record.contains("candidates") && record.at("candidates").is_array()) {
        for (const auto& candidate : record.at("candidates")) {
            if (candidate.is_object() && candidate.contains("entity") && candidate.at("entity") == expected_entity) {
                return true;
            }
        }
    }
    return false;
}

bool matches_type(const Json& record, const QueryFilter& filter, const MaterialState& state) {
    if (!filter.type_id_dump && !filter.type_spelling && !filter.type_id_or_spelling) return true;
    std::set<std::string> id_dumps;
    std::set<std::string> spellings;
    collect_types(record, state, id_dumps, spellings);

    if (filter.type_id_dump && id_dumps.find(*filter.type_id_dump) == id_dumps.end()) {
        return false;
    }
    if (filter.type_spelling && spellings.find(*filter.type_spelling) == spellings.end()) {
        return false;
    }
    if (filter.type_id_or_spelling) {
        const std::string raw_dump = Json(*filter.type_id_or_spelling).dump();
        if (id_dumps.find(raw_dump) == id_dumps.end() && spellings.find(*filter.type_id_or_spelling) == spellings.end()) {
            return false;
        }
    }
    return true;
}

bool matches_source_range(const Json& record, const QueryFilter& filter) {
    if (filter.file) {
        const std::string rec_file = normalize_path(detail::text(record, "source"));
        if (rec_file.empty() || rec_file != *filter.file) return false;
    }
    if (filter.has_byte_range()) {
        if (!record.contains("range") || !record.at("range").is_object()) return false;
        const auto& r = record.at("range");
        if (!r.contains("beginByte") || !r.contains("endByte")) return false;
        const auto rec_begin = r.at("beginByte").get<std::uint64_t>();
        const auto rec_end = r.at("endByte").get<std::uint64_t>();
        const auto f_begin = *filter.begin_byte;
        const auto f_end = *filter.end_byte;

        if (rec_begin < rec_end && f_begin < f_end) {
            if (!(rec_begin < f_end && f_begin < rec_end)) return false;
        } else if (rec_begin == rec_end && f_begin < f_end) {
            if (!(f_begin <= rec_begin && rec_begin < f_end)) return false;
        } else if (rec_begin < rec_end && f_begin == f_end) {
            if (!(rec_begin <= f_begin && f_begin < rec_end)) return false;
        } else {
            if (rec_begin != f_begin) return false;
        }
    }
    if (filter.has_line_range()) {
        if (!record.contains("line") || !detail::natural(record.at("line"))) return false;
        const auto rec_start = record.at("line").get<std::uint64_t>();
        const auto rec_end = (record.contains("endLine") && detail::natural(record.at("endLine")))
            ? record.at("endLine").get<std::uint64_t>()
            : rec_start;
        if (rec_end < *filter.start_line || rec_start > *filter.end_line) return false;
    }
    return true;
}

bool matches_filter(const Json& record, const QueryFilter& filter, const MaterialState& state) {
    if (filter.entity && !matches_entity(record, *filter.entity)) return false;
    if (!matches_type(record, filter, state)) return false;
    if (!matches_source_range(record, filter)) return false;
    return true;
}

QueryFilter parse_filter(const Json& request, std::size_t max_records) {
    if (!request.is_null() && !request.is_object()) {
        throw Error("invalid_constraint_query", "CXC constraint query request must be an object or null");
    }
    QueryFilter filter;
    filter.limit = max_records;
    if (request.is_null()) return filter;

    if (request.contains("snapshot") && !request.at("snapshot").is_null()) {
        filter.snapshot = request.at("snapshot");
    }
    if (request.contains("limit") && !request.at("limit").is_null()) {
        if (!detail::natural(request.at("limit"))) {
            throw Error("invalid_constraint_query", "Query limit must be a non-negative integer");
        }
        const auto req_limit = request.at("limit").get<std::uint64_t>();
        if (req_limit < static_cast<std::uint64_t>(filter.limit)) {
            filter.limit = static_cast<std::size_t>(req_limit);
        }
    }
    if (request.contains("entity") && !request.at("entity").is_null()) {
        filter.entity = request.at("entity");
    }
    if (request.contains("include") && !request.at("include").is_null()) {
        if (!request.at("include").is_string()) {
            throw Error("invalid_constraint_query", "Query include must be a string");
        }
        const auto include = request.at("include").get<std::string>();
        if (include == "constraints") {
            filter.include_constraints = true;
            filter.include_overloads = false;
        } else if (include == "overloads") {
            filter.include_constraints = false;
            filter.include_overloads = true;
        } else if (include == "all") {
            filter.include_constraints = true;
            filter.include_overloads = true;
        } else {
            throw Error("invalid_constraint_query", "Unsupported query include mode");
        }
    }

    if (request.contains("typeId") && !request.at("typeId").is_null()) {
        if (!is_valid_type_id(request.at("typeId"))) {
            throw Error("invalid_constraint_query", "Query typeId must be an integer or string");
        }
        filter.type_id_dump = request.at("typeId").dump();
    }
    if (request.contains("reportTypeId") && !request.at("reportTypeId").is_null()) {
        if (!is_valid_type_id(request.at("reportTypeId"))) {
            throw Error("invalid_constraint_query", "Query reportTypeId must be an integer or string");
        }
        filter.type_id_dump = request.at("reportTypeId").dump();
    }
    if (request.contains("typeSpelling") && !request.at("typeSpelling").is_null()) {
        if (!request.at("typeSpelling").is_string()) {
            throw Error("invalid_constraint_query", "Query typeSpelling must be a string");
        }
        filter.type_spelling = request.at("typeSpelling").get<std::string>();
    }
    if (request.contains("type") && !request.at("type").is_null()) {
        const auto& type = request.at("type");
        if (type.is_number_integer()) {
            filter.type_id_dump = type.dump();
        } else if (type.is_string()) {
            filter.type_id_or_spelling = type.get<std::string>();
        } else if (type.is_object()) {
            if (type.contains("id") && is_valid_type_id(type.at("id"))) {
                filter.type_id_dump = type.at("id").dump();
            } else if (type.contains("reportTypeId") && is_valid_type_id(type.at("reportTypeId"))) {
                filter.type_id_dump = type.at("reportTypeId").dump();
            }
            if (type.contains("spelling") && type.at("spelling").is_string()) {
                filter.type_spelling = type.at("spelling").get<std::string>();
            }
        } else {
            throw Error("invalid_constraint_query", "Query type filter must be an ID, spelling string, or object");
        }
    }

    const Json* range_obj = nullptr;
    if (request.contains("range") && !request.at("range").is_null()) {
        if (!request.at("range").is_object()) {
            throw Error("invalid_constraint_query", "Query range must be an object");
        }
        range_obj = &request.at("range");
    }

    auto read_file = [&](const Json& src) {
        for (const char* key : {"file", "source"}) {
            if (src.contains(key) && !src.at(key).is_null()) {
                if (!src.at(key).is_string()) {
                    throw Error("invalid_constraint_query", "Query source file filter must be a string");
                }
                filter.file = normalize_path(src.at(key).get<std::string>());
                return true;
            }
        }
        return false;
    };
    if (!(range_obj != nullptr && read_file(*range_obj))) {
        read_file(request);
    }

    auto read_bytes = [&](const Json& src) {
        const bool has_begin = src.contains("beginByte") && !src.at("beginByte").is_null();
        const bool has_end = src.contains("endByte") && !src.at("endByte").is_null();
        if (has_begin != has_end) {
            throw Error("invalid_constraint_query", "Source byte range requires both beginByte and endByte");
        }
        if (has_begin && has_end) {
            if (!detail::natural(src.at("beginByte")) || !detail::natural(src.at("endByte"))) {
                throw Error("invalid_constraint_query", "Source byte range bounds must be non-negative integers");
            }
            const auto begin = src.at("beginByte").get<std::uint64_t>();
            const auto end = src.at("endByte").get<std::uint64_t>();
            if (begin > end) {
                throw Error("invalid_constraint_query", "Source byte range requires beginByte <= endByte");
            }
            filter.begin_byte = begin;
            filter.end_byte = end;
            return true;
        }
        if (src.contains("offset") && !src.at("offset").is_null()) {
            if (!detail::natural(src.at("offset"))) {
                throw Error("invalid_constraint_query", "Source offset must be a non-negative integer");
            }
            const auto offset = src.at("offset").get<std::uint64_t>();
            std::uint64_t length = 0;
            if (src.contains("length") && !src.at("length").is_null()) {
                if (!detail::natural(src.at("length"))) {
                    throw Error("invalid_constraint_query", "Source length must be a non-negative integer");
                }
                length = src.at("length").get<std::uint64_t>();
            }
            if (length > std::numeric_limits<std::uint64_t>::max() - offset) {
                throw Error("invalid_constraint_query", "Source offset + length overflows");
            }
            filter.begin_byte = offset;
            filter.end_byte = offset + length;
            return true;
        }
        return false;
    };
    if (!(range_obj != nullptr && read_bytes(*range_obj))) {
        read_bytes(request);
    }

    auto read_lines = [&](const Json& src) {
        if (src.contains("line") && !src.at("line").is_null()) {
            if (!detail::natural(src.at("line"))) {
                throw Error("invalid_constraint_query", "Source line must be a non-negative integer");
            }
            const auto line = src.at("line").get<std::uint64_t>();
            filter.start_line = line;
            filter.end_line = line;
            return true;
        }
        const bool has_start = src.contains("startLine") && !src.at("startLine").is_null();
        const bool has_end = src.contains("endLine") && !src.at("endLine").is_null();
        if (has_start || has_end) {
            if (!has_start || !has_end || !detail::natural(src.at("startLine")) || !detail::natural(src.at("endLine"))) {
                throw Error("invalid_constraint_query", "Source line range requires natural startLine <= endLine");
            }
            const auto start = src.at("startLine").get<std::uint64_t>();
            const auto end = src.at("endLine").get<std::uint64_t>();
            if (start > end) {
                throw Error("invalid_constraint_query", "Source line range requires startLine <= endLine");
            }
            filter.start_line = start;
            filter.end_line = end;
            return true;
        }
        return false;
    };
    if (!(range_obj != nullptr && read_lines(*range_obj))) {
        read_lines(request);
    }

    return filter;
}

Json build_filter_echo(const QueryFilter& filter) {
    Json out = Json::object();
    if (filter.entity) out["entity"] = *filter.entity;
    if (filter.type_id_dump) out["typeId"] = Json::parse(*filter.type_id_dump);
    if (filter.type_spelling) out["typeSpelling"] = *filter.type_spelling;
    if (filter.type_id_or_spelling) out["type"] = *filter.type_id_or_spelling;
    if (filter.file || filter.has_byte_range() || filter.has_line_range()) {
        Json range = Json::object();
        if (filter.file) range["file"] = *filter.file;
        if (filter.has_byte_range()) {
            range["beginByte"] = *filter.begin_byte;
            range["endByte"] = *filter.end_byte;
        }
        if (filter.has_line_range()) {
            range["startLine"] = *filter.start_line;
            range["endLine"] = *filter.end_line;
        }
        out["range"] = std::move(range);
    }
    return out;
}

} // namespace

Json constraint_query(const Json& report, const Json& request, std::size_t max_records) {
    if (!report.is_object()) {
        throw Error("invalid_constraint_report", "CXC constraint query expects a report object");
    }
    const QueryFilter filter = parse_filter(request, max_records);

    if (report.contains("columnUnit") && detail::text(report, "columnUnit") != "byte") {
        throw Error("invalid_constraint_report", "CXC constraint facts require byte columns");
    }

    const bool has_observations = report.contains("observations");
    const bool has_constraints = report.contains("constraints");
    const bool has_overloads = report.contains("overloads");
    if (!has_observations && !has_constraints && !has_overloads) {
        throw Error("invalid_constraint_report", "CXC report must contain observations, constraints, or overloads");
    }
    for (const char* array_field : {"types", "observations", "constraints", "overloads"}) {
        if (!report.contains(array_field)) continue;
        if (!report.at(array_field).is_array()) {
            throw Error("invalid_constraint_report", "CXC report sections must be arrays");
        }
        if (report.at(array_field).size() > Limits{}.records) {
            throw Error("record_limit", "CXC report exceeds the analyzer budget");
        }
    }

    std::string material_id = detail::text(request, "materialId");
    if (material_id.empty()) material_id = detail::text(report, "materialId");
    MaterialState state{
        report.contains("unit") ? report.at("unit") : Json(nullptr),
        std::move(material_id),
        {},
        false,
        Json::array(),
        {}
    };

    if (report.contains("types")) {
        for (const auto& type : report.at("types")) {
            if (!type.is_object() || !type.contains("id") || !is_valid_type_id(type.at("id")) ||
                detail::text(type, "spelling").empty()) {
                continue;
            }
            if (type.at("id").is_string()) state.string_type_ids = true;
            if (!state.types.emplace(type.at("id").dump(), type).second) {
                throw Error("duplicate_report_type", "Type identity is ambiguous inside this material");
            }
        }
    }

    const Json snapshot = report.contains("snapshot") ? report.at("snapshot") : Json(nullptr);
    Json constraints_out = Json::array();
    Json overloads_out = Json::array();
    std::size_t constraints_matched = 0;
    std::size_t overloads_matched = 0;

    if (filter.snapshot && report.contains("snapshot") && report.at("snapshot") != *filter.snapshot) {
        state.add_limitation("stale_snapshot", "Material carries another snapshot");
        return Json{
            {"kind", "cx.constraint-query/1"},
            {"provider", "cxc"},
            {"materialLocal", true},
            {"snapshot", snapshot},
            {"reportUnit", state.unit},
            {"materialId", state.material_id.empty() ? Json(nullptr) : Json(state.material_id)},
            {"columnUnit", report.contains("columnUnit") ? report.at("columnUnit") : Json("byte")},
            {"filters", build_filter_echo(filter)},
            {"constraints", std::move(constraints_out)},
            {"overloads", std::move(overloads_out)},
            {"limitations", std::move(state.limitations)},
            {"counts", {
                {"constraintsMatched", 0},
                {"constraintsReturned", 0},
                {"overloadsMatched", 0},
                {"overloadsReturned", 0},
                {"totalMatched", 0},
                {"totalReturned", 0}
            }},
            {"maxRecords", filter.limit},
            {"bounded", true},
            {"truncated", false}
        };
    }

    auto emit_constraint = [&](const Json& row, const Json& cc_obj) {
        if (!filter.include_constraints) return;
        auto record = build_constraint_record(row, cc_obj, state);
        if (!record || !matches_filter(*record, filter, state)) return;
        ++constraints_matched;
        if (constraints_out.size() + overloads_out.size() < filter.limit) {
            constraints_out.push_back(std::move(*record));
        }
    };

    auto emit_overload = [&](const Json& row, const Json* overload_sub) {
        if (!filter.include_overloads) return;
        auto record = build_overload_record(row, overload_sub, state);
        if (!record || !matches_filter(*record, filter, state)) return;
        ++overloads_matched;
        if (constraints_out.size() + overloads_out.size() < filter.limit) {
            overloads_out.push_back(std::move(*record));
        }
    };

    if (has_observations) {
        for (const auto& row : report.at("observations")) {
            if (!row.is_object()) continue;
            if (row.contains("constraintContext") && row.at("constraintContext").is_object()) {
                emit_constraint(row, row.at("constraintContext"));
            }
            const Json* overload_sub = nullptr;
            for (const char* key : {"overloadContext", "overloadResolution", "overload"}) {
                if (row.contains(key) && row.at(key).is_object()) {
                    overload_sub = &row.at(key);
                    break;
                }
            }
            if (overload_sub != nullptr || (row.contains("candidates") && row.at("candidates").is_array())) {
                emit_overload(row, overload_sub);
            }
        }
    }

    if (has_constraints) {
        for (const auto& row : report.at("constraints")) {
            if (!row.is_object()) continue;
            const Json& cc_obj = (row.contains("constraintContext") && row.at("constraintContext").is_object())
                ? row.at("constraintContext")
                : row;
            emit_constraint(row, cc_obj);
        }
    }

    if (has_overloads) {
        for (const auto& row : report.at("overloads")) {
            if (!row.is_object()) continue;
            const Json* overload_sub = nullptr;
            for (const char* key : {"overloadContext", "overloadResolution", "overload"}) {
                if (row.contains(key) && row.at(key).is_object()) {
                    overload_sub = &row.at(key);
                    break;
                }
            }
            emit_overload(row, overload_sub);
        }
    }

    const std::size_t total_matched = constraints_matched + overloads_matched;
    const auto constraints_returned = constraints_out.size(), overloads_returned = overloads_out.size();
    const std::size_t total_returned = constraints_returned + overloads_returned;
    const bool truncated = total_returned < total_matched;
    if (truncated) {
        state.add_limitation("record_limit", "Constraint and overload query results were bounded");
    }

    return Json{
        {"kind", "cx.constraint-query/1"},
        {"provider", "cxc"},
        {"materialLocal", true},
        {"snapshot", snapshot},
        {"reportUnit", state.unit},
        {"materialId", state.material_id.empty() ? Json(nullptr) : Json(state.material_id)},
        {"columnUnit", report.contains("columnUnit") ? report.at("columnUnit") : Json("byte")},
        {"filters", build_filter_echo(filter)},
        {"constraints", std::move(constraints_out)},
        {"overloads", std::move(overloads_out)},
        {"limitations", std::move(state.limitations)},
        {"counts", {
            {"constraintsMatched", constraints_matched},
            {"constraintsReturned", constraints_returned},
            {"overloadsMatched", overloads_matched},
            {"overloadsReturned", overloads_returned},
            {"totalMatched", total_matched},
            {"totalReturned", total_returned}
        }},
        {"maxRecords", filter.limit},
        {"bounded", true},
        {"truncated", truncated}
    };
}

} // namespace cx::analyzer
