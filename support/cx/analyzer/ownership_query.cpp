// SPDX-License-Identifier: Apache-2.0
#include "ownership_query.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace cx::analyzer {
namespace {

std::string string_field(const Json& value, const char* key) {
    if (!value.is_object()) return {};
    const auto it = value.find(key);
    return it != value.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

bool equal_if_requested(const Json& record, const Json& query, const char* key) {
    const auto wanted = query.find(key);
    return wanted == query.end() || (record.is_object() && record.contains(key) && record.at(key) == *wanted);
}

bool has_source(const Json& record, const std::string& source) {
    if (source.empty()) return true;
    if (string_field(record, "source") == source || string_field(record, "uri") == source ||
        string_field(record, "path") == source) return true;
    if (record.contains("location") && record.at("location").is_object()) {
        const auto& location = record.at("location");
        if (string_field(location, "source") == source || string_field(location, "uri") == source ||
            string_field(location, "path") == source || string_field(location, "file") == source) return true;
    }
    return false;
}

bool exact_offset(const Json& record, const Json& query) {
    const auto wanted = query.find("offset");
    if (wanted == query.end()) return true;
    if (!wanted->is_number_unsigned() && !wanted->is_number_integer()) return false;
    if (!record.contains("offset") || record.at("offset") != *wanted) return false;
    // An ownership observation is point evidence. Do not treat an interval or
    // a nearby location as a match to an exact offset request.
    return true;
}

void add_coverage(Json& result, const Json& entry) {
    if (entry.is_object() || entry.is_string()) result["coverage"].push_back(entry);
}

} // namespace

Json ownership_query(const Json& analysis, const Json& query) {
    if (!query.is_object()) return {{"format", "cx-analyzer-ownership-query/1"}, {"status", "unknown"},
        {"ownership", Json::array()}, {"pathReasons", Json::array()}, {"coverage", Json::array()},
        {"reason", "query-must-be-object"}};

    Json result{{"format", "cx-analyzer-ownership-query/1"}, {"status", "unknown"},
        {"ownership", Json::array()}, {"pathReasons", Json::array()}, {"coverage", Json::array()},
        {"ownershipInferred", false}};
    if (!analysis.is_object()) {
        result["reason"] = "analysis-must-be-object";
        return result;
    }

    if (analysis.contains("snapshot")) result["snapshot"] = analysis.at("snapshot");
    if (query.contains("snapshot")) {
        result["requestedSnapshot"] = query.at("snapshot");
        if (!analysis.contains("snapshot") || analysis.at("snapshot") != query.at("snapshot")) {
            result["status"] = "stale";
            result["reason"] = "snapshot-mismatch";
            return result;
        }
    }
    if (analysis.contains("format") && analysis.at("format").is_string() &&
        analysis.at("format") != "cx-analyzer-report/1") {
        result["reason"] = "unsupported-analysis-format";
        return result;
    }

    const auto source = string_field(query, "source");
    const auto material = string_field(query, "materialId");
    const auto report = string_field(query, "reportId");
    if (!source.empty()) result["source"] = source;
    if (!material.empty()) result["materialId"] = material;
    if (!report.empty()) result["reportId"] = report;
    if (query.contains("version")) result["requestedVersion"] = query.at("version");
    if (query.contains("offset")) result["requestedOffset"] = query.at("offset");

    auto matches_identity = [&](const Json& row) {
        if (!row.is_object()) return false;
        if (!equal_if_requested(row, query, "materialId") || !equal_if_requested(row, query, "reportId") ||
            !equal_if_requested(row, query, "snapshot") || !equal_if_requested(row, query, "version")) return false;
        if (!has_source(row, source) || !exact_offset(row, query)) return false;
        // Context-owned records commonly put identity and source metadata in
        // provenance. Honor it when present and keep its original payload.
        if (row.contains("provenance") && row.at("provenance").is_object()) {
            const auto& provenance = row.at("provenance");
            for (const char* key : {"materialId", "reportId"}) {
                auto wanted = query.find(key);
                if (wanted != query.end() && (!provenance.contains(key) || provenance.at(key) != *wanted)) return false;
            }
        }
        return true;
    };

    auto collect_array = [&](const char* field, Json& destination, const char* payload_field) {
        auto it = analysis.find(field);
        if (it == analysis.end() || !it->is_array()) return;
        for (const auto& row : *it) {
            if (!matches_identity(row)) continue;
            if (payload_field && row.contains(payload_field)) destination.push_back(row.at(payload_field));
            else destination.push_back(row);
        }
    };

    collect_array("observations", result["ownership"], "ownershipContext");
    collect_array("pathReasons", result["pathReasons"], nullptr);

    // Keep report-level and native lifetime coverage visible, including when
    // no matching ownership observation exists. Coverage is descriptive evidence.
    if (analysis.contains("coverage")) {
        if (analysis.at("coverage").is_array()) for (const auto& item : analysis.at("coverage")) add_coverage(result, item);
        else add_coverage(result, analysis.at("coverage"));
    }
    if (analysis.contains("limitations") && analysis.at("limitations").is_array())
        for (const auto& item : analysis.at("limitations")) add_coverage(result, item);
    if (analysis.contains("pathReasons") && analysis.at("pathReasons").is_array()) {
        for (const auto& row : analysis.at("pathReasons")) {
            if (!row.is_object() || !equal_if_requested(row, query, "materialId") ||
                !equal_if_requested(row, query, "reportId") || !has_source(row, source) || !exact_offset(row, query)) continue;
            if (row.contains("coverage")) add_coverage(result, row.at("coverage"));
        }
    }

    if (!result.at("ownership").empty() || !result.at("pathReasons").empty()) result["status"] = "reported";
    else result["reason"] = "no-matching-ownership-evidence";
    return result;
}
} // namespace cx::analyzer
