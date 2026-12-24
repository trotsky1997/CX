// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/direct_call_constant_query.hpp>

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
    if (!filters.is_object())
        throw std::invalid_argument("direct call constant query must be an object");
    for (const char* key : {"materialId", "reportId"})
        if (filters.contains(key) && !filters.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"caller", "callee", "instruction", "ordinal"})
        if (filters.contains(key) && !natural(filters.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
}

bool matches(const Json& filters, const char* key, const Json& value) {
    return !filters.contains(key) || (!value.is_null() && filters.at(key) == value);
}

bool row_matches(const Json& filters, const Json& row) {
    if (!row.is_object()) return false;
    for (const char* key : {"caller", "callee", "instruction", "ordinal"})
        if (!matches(filters, key, field(row, key))) return false;
    return true;
}
} // namespace

DirectCallConstantQuery::DirectCallConstantQuery(Json report) : report_(std::move(report)) {}

Json DirectCallConstantQuery::query(const Json& filters, DirectCallConstantLimits limits) const {
    validate(filters);
    Json result{{"format", "cx-analyzer-direct-call-constant-query/1"},
                {"status", "unknown"}, {"coverage", "absent"},
                {"rows", Json::array()}, {"truncated", false}};
    Json schema = field(report_, "factsSchema");
    if (schema.is_null()) schema = field(report_, "schema");
    if (schema != "cxc.lowir-facts.v1" || !report_.is_object()) {
        result["reason"] = "A single cxc.lowir-facts.v1 Program is required";
        return result;
    }
    result["compilerSchema"] = schema;
    const Json material = field(report_, "materialId");
    const Json report_id = field(report_, "reportId");
    result["materialId"] = material;
    result["reportId"] = report_id;
    if (!matches(filters, "materialId", material) || !matches(filters, "reportId", report_id)) {
        result["reason"] = "Report identity does not match";
        return result;
    }
    if (!report_.contains("directCallConstants")) {
        result["reason"] = "Direct call constant facts are unavailable";
        return result;
    }

    const Json& payload = report_.at("directCallConstants");
    const Json* rows = nullptr;
    result["coverage"] = "unsupported";
    if (payload.is_array()) {
        rows = &payload;
        result["coverage"] = "reported";
    } else if (payload.is_object()) {
        if (payload.contains("status") && payload.at("status") != "computed") {
            result["coverage"] = "unavailable";
            result["reason"] = "Direct call constant facts are unavailable";
            return result;
        }
        if (payload.contains("completed") && payload.at("completed") != true) {
            result["coverage"] = "unavailable";
            result["reason"] = "Direct call constant facts are unavailable";
            return result;
        }
        if (payload.contains("rows") && payload.at("rows").is_array()) {
            rows = &payload.at("rows");
            result["coverage"] = payload.contains("status") ? "computed" : "reported";
            if (field(payload, "truncated") == true) {
                result["truncated"] = true;
                result["coverage"] = "partial";
            }
        }
    }
    if (!rows) {
        result["reason"] = "Direct call constant facts are unavailable";
        return result;
    }
    for (const auto& row : *rows) {
        if (!row_matches(filters, row)) continue;
        if (result.at("rows").size() == limits.rows) {
            result["truncated"] = true;
            break;
        }
        // Copy the entire compiler row, including its value and state.
        result["rows"].push_back(row);
    }
    result["status"] = result.at("truncated") == true ? "partial" : "reported-subset";
    return result;
}

Json direct_call_constant_query(const Json& report, const Json& filters, DirectCallConstantLimits limits) {
    return DirectCallConstantQuery(report).query(filters, limits);
}
} // namespace cx::analyzer
