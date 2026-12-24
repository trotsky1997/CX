// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/direct_return_alias_query.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::analyzer {
namespace {
using Json = nlohmann::json;

Json field(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key)) return nullptr;
    return object.at(key);
}

bool natural(const Json& value) {
    return value.is_number_unsigned() ||
        (value.is_number_integer() && value.get<std::int64_t>() >= 0);
}

void validate(const Json& filters) {
    if (!filters.is_object()) throw std::invalid_argument("alias query must be an object");
    for (const char* key : {"materialId", "reportId", "function"})
        if (filters.contains(key) && !filters.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"symbol", "caller", "callee", "instruction"})
        if (filters.contains(key) && !natural(filters.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
}

bool matches(const Json& filters, const char* key, const Json& value) {
    return !filters.contains(key) || (!value.is_null() && filters.at(key) == value);
}

struct Stage {
    const Json* rows = nullptr;
    const char* status = "absent";
    bool truncated = false;
};

Stage alias_stage(const Json& function) {
    Stage stage;
    if (!function.contains("directReturnAliases")) return stage;
    const auto& payload = function.at("directReturnAliases");
    stage.status = "unsupported";
    if (payload.is_array()) {
        stage.rows = &payload;
        stage.status = "reported";
    } else if (payload.is_object()) {
        stage.truncated = field(payload, "truncated") == true;
        if ((payload.contains("status") && payload.at("status") != "computed") ||
            (payload.contains("completed") && payload.at("completed") != true)) {
            stage.status = "unavailable";
            return stage;
        }
        if (payload.contains("rows") && payload.at("rows").is_array()) {
            stage.rows = &payload.at("rows");
            stage.status = payload.contains("status") ? "computed" : "reported";
        }
    }
    if (stage.truncated && stage.rows) stage.status = "partial";
    return stage;
}

bool row_matches(const Json& filters, const Json& row, const Json& symbol) {
    if (!row.is_object()) return false;
    Json caller = field(row, "caller");
    if (caller.is_null()) caller = symbol;
    return matches(filters, "caller", caller) &&
        matches(filters, "callee", field(row, "callee")) &&
        matches(filters, "instruction", field(row, "instruction"));
}
} // namespace

DirectReturnAliasQuery::DirectReturnAliasQuery(Json report) : report_(std::move(report)) {}

Json DirectReturnAliasQuery::query(const Json& filters, DirectReturnAliasLimits limits) const {
    validate(filters);
    Json result{{"format", "cx-analyzer-direct-return-alias-query/1"},
        {"status", "unknown"}, {"functions", Json::array()}, {"coverage", Json::array()},
        {"truncated", false}, {"sourceSpellingInferred", false}};
    Json schema = field(report_, "factsSchema");
    if (schema.is_null()) schema = field(report_, "schema");
    if (schema != "cxc.lowir-facts.v1" || !report_.contains("functions") ||
        !report_.at("functions").is_array()) {
        result["reason"] = "A single cxc.lowir-facts.v1 Program is required";
        return result;
    }
    const Json material = field(report_, "materialId");
    const Json report_id = field(report_, "reportId");
    result["materialId"] = material;
    result["reportId"] = report_id;
    result["compilerSchema"] = schema;
    if (!matches(filters, "materialId", material) || !matches(filters, "reportId", report_id)) {
        result["reason"] = "Report identity does not match";
        return result;
    }

    std::size_t functions = 0, rows = 0;
    bool reported = false;
    for (const auto& function : report_.at("functions")) {
        if (!function.is_object()) continue;
        const Json name = field(function, "name");
        const Json symbol = field(function, "symbol");
        if (!matches(filters, "function", name) || !matches(filters, "symbol", symbol)) continue;
        const Stage stage = alias_stage(function);
        // A caller explicitly recorded on a row takes precedence over its container.
        // Include a container if its caller matches or it contains a matching row.
        bool selected = matches(filters, "caller", symbol);
        if (!selected && stage.rows) {
            for (const auto& row : *stage.rows)
                if (row_matches(filters, row, symbol)) { selected = true; break; }
        }
        if (!selected) continue;
        if (functions == limits.functions) { result["truncated"] = true; break; }
        ++functions;
        Json entry{{"materialId", material}, {"reportId", report_id},
            {"function", name}, {"symbol", symbol}, {"directReturnAliases", Json::array()}};
        Json coverage{{"materialId", material}, {"reportId", report_id},
            {"function", name}, {"symbol", symbol}, {"directReturnAliases", stage.status}};
        if (stage.truncated) result["truncated"] = true;
        if (stage.rows) {
            reported = true;
            for (const auto& row : *stage.rows) {
                if (!row_matches(filters, row, symbol)) continue;
                if (rows == limits.rows) { result["truncated"] = true; break; }
                ++rows;
                // Preserve nested evidence without resolving IDs or rewriting its scope.
                entry["directReturnAliases"].push_back(row);
            }
        }
        result["functions"].push_back(std::move(entry));
        result["coverage"].push_back(std::move(coverage));
    }
    if (result.at("truncated") == true) result["status"] = "partial";
    else if (reported) result["status"] = "reported-subset";
    else result["reason"] = "No matching direct return alias facts are available";
    return result;
}

Json direct_return_alias_query(const Json& report, const Json& filters,
                               DirectReturnAliasLimits limits) {
    return DirectReturnAliasQuery(report).query(filters, limits);
}
} // namespace cx::analyzer
