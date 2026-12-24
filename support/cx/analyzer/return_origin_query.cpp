// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/return_origin_query.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::analyzer {
namespace {
using Json = nlohmann::json;

bool natural(const Json& value) {
    return value.is_number_unsigned() ||
        (value.is_number_integer() && value.get<std::int64_t>() >= 0);
}

Json field(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key)) return nullptr;
    return object.at(key);
}

void validate(const Json& filters) {
    if (!filters.is_object()) throw std::invalid_argument("origin query must be an object");
    for (const char* key : {"materialId", "reportId", "function"})
        if (filters.contains(key) && !filters.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"symbol", "caller", "callee", "instruction", "ordinal"})
        if (filters.contains(key) && !natural(filters.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
}

bool matches(const Json& filters, const char* key, const Json& value) {
    return !filters.contains(key) || (!value.is_null() && filters.at(key) == value);
}

struct Stage {
    const Json* rows = nullptr;
    std::string status = "absent";
    bool truncated = false;
};

Stage stage_rows(const Json& function, const char* key) {
    Stage stage;
    if (!function.contains(key)) return stage;
    const auto& payload = function.at(key);
    stage.status = "unsupported";
    if (payload.is_array()) {
        stage.rows = &payload;
        stage.status = "reported";
    } else if (payload.is_object()) {
        if (field(payload, "truncated") == true) stage.truncated = true;
        if (payload.contains("status") && payload.at("status") != "computed") {
            stage.status = "unavailable";
            return stage;
        }
        if (payload.contains("completed") && payload.at("completed") != true) {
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

// Require every requested row selector to be present in the same row.
// The enclosing function supplies the caller identity for argument origins.
bool row_matches(const Json& filters, const Json& row, const Json& symbol, bool argument) {
    if (!row.is_object()) return false;
    Json caller = field(row, "caller");
    if (argument && caller.is_null()) caller = symbol;
    Json ordinal = field(row, "ordinal");
    if (ordinal.is_null()) ordinal = field(row, "argumentOrdinal");
    if (ordinal.is_null()) ordinal = field(row, "argumentIndex");
    return matches(filters, "caller", caller) &&
        matches(filters, "callee", field(row, "callee")) &&
        matches(filters, "instruction", field(row, "instruction")) &&
        matches(filters, "ordinal", ordinal);
}
}

ReturnOriginQuery::ReturnOriginQuery(Json report) : report_(std::move(report)) {}

Json ReturnOriginQuery::query(const Json& filters, ReturnOriginLimits limits) const {
    validate(filters);
    Json result{{"format", "cx-analyzer-return-origin-query/1"}, {"status", "unknown"},
        {"functions", Json::array()}, {"coverage", Json::array()},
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

    std::size_t function_count = 0, row_count = 0;
    bool reported = false;
    for (const auto& function : report_.at("functions")) {
        if (!function.is_object()) continue;
        const Json name = field(function, "name"), symbol = field(function, "symbol");
        if (!matches(filters, "function", name) || !matches(filters, "symbol", symbol)) continue;
        if (filters.contains("caller") && !matches(filters, "caller", symbol)) continue;
        if (function_count == limits.functions) { result["truncated"] = true; break; }
        ++function_count;
        Json entry{{"materialId", material}, {"reportId", report_id}, {"function", name}, {"symbol", symbol}};
        Json coverage = entry;
        for (const char* key : {"callArgumentOrigins", "returnPointerOrigins"}) {
            const Stage stage = stage_rows(function, key);
            coverage[key] = stage.status;
            if (stage.truncated) result["truncated"] = true;
            entry[key] = Json::array();
            if (!stage.rows) continue;
            reported = true;
            const bool argument = std::string(key) == "callArgumentOrigins";
            for (const auto& row : *stage.rows) {
                if (!row_matches(filters, row, symbol, argument)) continue;
                if (row_count == limits.rows) { result["truncated"] = true; break; }
                ++row_count;
                // Preserve compiler provenance, including unknown origins and
                // explicit local, global and parameter identities, verbatim.
                entry[key].push_back(row);
            }
        }
        result["functions"].push_back(std::move(entry));
        result["coverage"].push_back(std::move(coverage));
    }
    if (result.at("truncated") == true) result["status"] = "partial";
    else if (reported) result["status"] = "reported-subset";
    else result["reason"] = "No matching origin facts are available";
    return result;
}

Json return_origin_query(const Json& report, const Json& filters, ReturnOriginLimits limits) {
    return ReturnOriginQuery(report).query(filters, limits);
}
} // namespace cx::analyzer
