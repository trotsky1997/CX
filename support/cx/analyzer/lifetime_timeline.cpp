// SPDX-License-Identifier: Apache-2.0
#include "lifetime_timeline.hpp"
#include "detail.hpp"

#include <array>
#include <string>

namespace cx::analyzer {
namespace {

bool identity(const Json& value) {
    return value.is_string() || detail::natural(value);
}

bool matches(const Json& row, const Json& query, const char* key) {
    return !query.contains(key) ||
        (row.is_object() && row.contains(key) && row.at(key) == query.at(key));
}

bool matches_function(const Json& function, const Json& query) {
    if (!query.contains("function")) return true;
    const auto& wanted = query.at("function");
    return (function.contains("name") && function.at("name") == wanted) ||
           (function.contains("symbol") && function.at("symbol") == wanted);
}

Json function_identity(const Json& function) {
    Json result = Json::object();
    for (const char* key : {"name", "symbol", "objectName"})
        if (function.contains(key)) result[key] = function.at(key);
    return result;
}

void coverage_entry(Json& result, const Json& function, const char* stage,
                    const char* reason) {
    result["coverage"].push_back({{"function", function_identity(function)},
                                  {"stage", stage}, {"reason", reason}});
}

// A stage may contain an event array directly or wrap it in a computed
// stage result. Keep each array separate so its indices retain their meaning.
void collect_stage(Json& result, const Json& function, std::size_t function_index,
                   const char* stage, const Json& query) {
    if (!function.contains(stage)) {
        coverage_entry(result, function, stage, "stage-not-reported");
        return;
    }
    const auto& value = function.at(stage);
    if (value.is_object()) {
        Json coverage{{"function", function_identity(function)}, {"stage", stage}};
        for (const char* key : {"status", "completed", "coverage", "limitations"})
            if (value.contains(key)) coverage[key] = value.at(key);
        result["coverage"].push_back(std::move(coverage));
        if (!value.contains("status") || value.at("status") != "computed" ||
            (value.contains("completed") && value.at("completed") != true)) {
            coverage_entry(result, function, stage, "stage-not-completed-computed");
            return;
        }
    }

    const auto collect_array = [&](const Json& rows, const char* field) {
        if (!rows.is_array()) return;
        std::size_t index = 0;
        for (const auto& row : rows) {
            const auto row_index = index++;
            if (!row.is_object() || !matches(row, query, "slot") ||
                !matches(row, query, "temp")) continue;
            result["events"].push_back({{"function", function_identity(function)},
                {"functionIndex", function_index}, {"stage", stage}, {"field", field},
                {"recordIndex", row_index}, {"record", row}});
        }
    };
    if (value.is_array()) {
        collect_array(value, stage);
        return;
    }
    bool found = false;
    if (value.is_object()) {
        for (const char* field : {"events", "records", "diagnostics", "observations", "rows", "uses", "paths"}) {
            if (!value.contains(field) || !value.at(field).is_array()) continue;
            found = true;
            collect_array(value.at(field), field);
        }
    }
    if (!found) coverage_entry(result, function, stage, "event-array-unavailable");
}

} // namespace

Json lifetime_timeline_query(const Json& report, const Json& query) {
    Json result{{"format", "cx-analyzer-lifetime-timeline/1"}, {"status", "unknown"},
        {"events", Json::array()}, {"coverage", Json::array()},
        {"ordering", "report-array-order-within-stage"}, {"orderingInferred", false},
        {"limitations", Json::array({"No ordering is inferred across functions, stages or flows.",
            "Only explicitly reported event identities are matched.",
            "Locations are copied from the report without source binding."})}};
    if (!query.is_object()) {
        result["reason"] = "query-must-be-object";
        return result;
    }
    for (const char* key : {"function", "slot", "temp"}) {
        if (query.contains(key) && !identity(query.at(key))) {
            result["reason"] = "invalid-selector";
            return result;
        }
    }
    for (auto it = query.begin(); it != query.end(); ++it) {
        if (it.key() != "function" && it.key() != "slot" && it.key() != "temp") {
            result["reason"] = "unsupported-selector";
            return result;
        }
    }
    result["query"] = query;
    if (!report.is_object() || !report.contains("functions") ||
        !report.at("functions").is_array()) {
        result["reason"] = "lowir-functions-unavailable";
        return result;
    }
    for (const char* key : {"input", "complete"})
        if (report.contains(key)) result[key] = report.at(key);
    if (report.contains("complete") && report.at("complete") != true)
        result["limitations"].push_back("CXC reports incomplete LowIR fact stages.");

    // Stage enumeration is presentation order only. Each record retains its
    // stage, array field and original index for interpreting the source report.
    constexpr std::array<const char*, 11> stages{{"stackEpochs", "stackEpochAccesses", "stackLifetime", "liveAliases",
        "liveBorrow", "liveBorrowUses", "liveBorrows", "localInitialization", "localOwnership", "returnPointerOrigins", "cleanupExitPaths"}};
    std::size_t function_index = 0;
    for (const auto& function : report.at("functions")) {
        const auto index = function_index++;
        if (!function.is_object() || !matches_function(function, query)) continue;
        for (const char* stage : stages) collect_stage(result, function, index, stage, query);
    }
    if (result.at("events").empty()) result["reason"] = "no-matching-reported-events";
    else result["status"] = "reported";
    return result;
}

} // namespace cx::analyzer
