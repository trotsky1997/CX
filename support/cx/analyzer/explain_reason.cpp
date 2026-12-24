// SPDX-License-Identifier: Apache-2.0
#include "explain_reason.hpp"
#include "detail.hpp"

namespace cx::analyzer {
namespace {
using detail::text;

bool same_if_present(const Json& object, const char* field, const Json& expected) {
    return !object.contains(field) || object.at(field) == expected;
}

bool natural(const Json& value) { return detail::natural(value); }

Json positions(const Json& row) {
    Json result = Json::array();
    if (!row.is_object()) return result;
    for (const char* field : {"sourcePosition", "position", "location", "relatedPositions", "relatedLocations"}) {
        if (!row.contains(field)) continue;
        const auto& value = row.at(field);
        if (value.is_array()) {
            for (const auto& item : value) if (item.is_object()) result.push_back(item);
        } else if (value.is_object()) result.push_back(value);
    }
    return result;
}

const Json* array_field(const Json& object, const char* field) {
    return object.is_object() && object.contains(field) && object.at(field).is_array() ? &object.at(field) : nullptr;
}
}

Json explain_reason(const Json& report, const Json& query) {
    if (!query.is_object()) throw Error("invalid_query", "Reason explanation query must be an object");
    if (!report.is_object() || text(report, "format") != "cx-analyzer-report/1")
        throw Error("invalid_report", "Reason explanation requires an owning cx-analyzer-report/1 report");

    const auto id = text(query, "reasonId");
    const auto material = text(query, "materialId");
    if (id.empty() || material.empty()) throw Error("invalid_query", "Reason explanation requires reasonId and materialId");
    if (!query.contains("analysisContext") || !query.at("analysisContext").is_object())
        throw Error("invalid_query", "Reason explanation requires an analysisContext object");
    const auto& context = query.at("analysisContext");

    Json result{{"format", "cx-analyzer-reason/1"}, {"status", "unknown"}, {"reasonId", id},
                {"materialId", material}, {"analysisContext", context}, {"diagnostics", Json::array()},
                {"relatedPositions", Json::array()}};
    if (report.contains("snapshot") && query.contains("snapshot") && report.at("snapshot") != query.at("snapshot")) {
        result["status"] = "stale";
        result["reason"] = "The query snapshot does not match the supplied report snapshot";
        return result;
    }

    const auto* reasons = array_field(report, "reasons");
    const auto* diagnostics = array_field(report, "diagnostics");
    if (!reasons || !diagnostics) {
        result["reason"] = "The supplied report has no reasons or diagnostics array";
        return result;
    }

    Json matches = Json::array();
    for (const auto& reason : *reasons) {
        if (!reason.is_object() || text(reason, "reasonId") != id || text(reason, "materialId") != material) continue;
        if (!reason.contains("analysisContext") || reason.at("analysisContext") != context) continue;
        matches.push_back(reason);
    }
    if (matches.empty()) {
        result["reason"] = "No exact reasonId, materialId, and analysisContext match exists in the supplied report";
        return result;
    }
    if (matches.size() != 1) {
        result["status"] = "ambiguous";
        result["matches"] = std::move(matches);
        return result;
    }

    const auto& reason = matches.front();
    result["reason"] = reason;
    if (reason.contains("basis")) result["basis"] = reason.at("basis");
    else if (reason.contains("record")) result["basis"] = reason.at("record");
    if (reason.contains("provenance")) result["provenance"] = reason.at("provenance");
    result["relatedPositions"] = positions(reason);

    for (const auto& diagnostic : *diagnostics) {
        if (!diagnostic.is_object() || text(diagnostic, "reasonId") != id || text(diagnostic, "materialId") != material) continue;
        if (!same_if_present(diagnostic, "analysisContext", context)) continue;
        if (diagnostic.contains("snapshot") && report.contains("snapshot") && diagnostic.at("snapshot") != report.at("snapshot")) continue;
        result["diagnostics"].push_back(diagnostic);
        for (const auto& position : positions(diagnostic)) result["relatedPositions"].push_back(position);
    }
    result["status"] = result.at("diagnostics").empty() ? "available-without-diagnostic" : "available";
    return result;
}
}
