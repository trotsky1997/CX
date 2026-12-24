// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/call_effect_coverage_query.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>

namespace cx::analyzer {
namespace {
using Json = nlohmann::json;

Json field(const Json& object, const char* key) {
    return object.is_object() && object.contains(key) ? object.at(key) : Json(nullptr);
}

bool natural(const Json& value) {
    return value.is_number_unsigned() ||
        (value.is_number_integer() && value.get<std::int64_t>() >= 0);
}

void validate(const Json& filters) {
    if (!filters.is_object())
        throw std::invalid_argument("call effect coverage query must be an object");
    for (auto it = filters.begin(); it != filters.end(); ++it) {
        const auto& key = it.key();
        const auto& value = it.value();
        if (key == "reportId") {
            if (!value.is_string()) throw std::invalid_argument("reportId must be a string");
        } else if (key == "caller" || key == "callee") {
            if (!value.is_null() && !natural(value))
                throw std::invalid_argument(key + " must be null or a nonnegative integer");
        } else if (key == "instruction") {
            if (!natural(value))
                throw std::invalid_argument("instruction must be a nonnegative integer");
        } else {
            throw std::invalid_argument("unknown call effect coverage filter: " + key);
        }
    }
}

bool valid_row(const Json& row) {
    if (!row.is_object()) return false;
    for (const char* key : {"caller", "callee"}) {
        if (!row.contains(key)) return false;
        const auto& value = row.at(key);
        if (!value.is_null() && !natural(value)) return false;
    }
    if (!row.contains("instruction") || !natural(row.at("instruction"))) return false;
    for (const char* key : {"usesSummary", "bodyCoverageComplete", "allBoundariesPresent",
                            "mayRead", "mayWrite", "mayUnwind"})
        if (!row.contains(key) || !row.at(key).is_boolean()) return false;
    return true;
}

bool matches(const Json& filters, const Json& row) {
    for (const char* key : {"caller", "callee", "instruction"})
        if (filters.contains(key) && filters.at(key) != row.at(key)) return false;
    return true;
}
} // namespace

Json call_effect_coverage_query(const Json& report, const Json& filters, std::size_t limit) {
    validate(filters);
    Json result{{"format", "cx-analyzer-call-effect-coverage-query/1"},
                {"status", "unknown"}, {"coverage", "absent"},
                {"rows", Json::array()}, {"truncated", false}, {"maxRecords", limit}};
    Json schema = field(report, "factsSchema");
    if (schema.is_null()) schema = field(report, "schema");
    if (!report.is_object() || schema != "cxc.lowir-facts.v1") {
        result["reason"] = "A single cxc.lowir-facts.v1 Program is required";
        return result;
    }
    result["compilerSchema"] = schema;
    result["reportId"] = field(report, "reportId");
    result["materialId"] = field(report, "materialId");
    if (filters.contains("reportId") && filters.at("reportId") != result.at("reportId")) {
        result["reason"] = "Report identity does not match";
        return result;
    }
    if (!report.contains("callEffectCoverage")) {
        result["reason"] = "Call effect coverage facts are unavailable";
        return result;
    }
    const auto& rows = report.at("callEffectCoverage");
    if (!rows.is_array()) {
        result["coverage"] = "unsupported";
        result["reason"] = "Call effect coverage must be an array";
        return result;
    }
    result["coverage"] = "reported";
    std::size_t invalid = 0;
    for (const auto& row : rows) {
        if (!valid_row(row)) {
            ++invalid;
            continue;
        }
        if (!matches(filters, row)) continue;
        if (result.at("rows").size() >= limit) {
            result["truncated"] = true;
            continue;
        }
        // Retain the compiler's values, including null IDs and incomplete coverage.
        result["rows"].push_back(row);
    }
    if (invalid) {
        result["invalidRows"] = invalid;
        result["coverage"] = "partial";
        result["reason"] = "Malformed call effect coverage rows were omitted";
    }
    result["status"] = invalid || result.at("truncated") == true ? "partial" : "reported-subset";
    return result;
}
} // namespace cx::analyzer
