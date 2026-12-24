// SPDX-License-Identifier: Apache-2.0
#include "unwind_call_query.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace cx::analyzer {
namespace {
bool natural_id(const Json& v) {
    return v.is_number_unsigned() ||
        (v.is_number_integer() && v.get<std::int64_t>() >= 0);
}

bool identity(const Json& v) {
    return natural_id(v) || (v.is_string() && !v.get_ref<const std::string&>().empty());
}

bool matches(const Json& row, const Json& query, const char* key) {
    return !query.contains(key) || (row.is_object() && row.contains(key) &&
                                    row.at(key) == query.at(key));
}
} // namespace

Json unwind_call_query(const Json& report, const Json& query) {
    Json result{{"format", "cx-analyzer-unwind-call-query/1"},
        {"status", "unknown"}, {"calls", Json::array()}, {"coverage", Json::array()},
        {"relation", "may-reach"}, {"advisory", true},
        {"provesConcreteUnwindPath", false},
        {"limitations", Json::array({
            "Only explicitly reported unwind calls are projected.",
            "Local structural cleanup exits do not establish destructor execution.",
            "Missing records do not establish that a call cannot unwind."})}};
    if (!query.is_object()) {
        result["reason"] = "query-must-be-object";
        return result;
    }
    constexpr std::array<const char*, 4> keys{{"caller", "callee", "instruction", "boundary"}};
    for (auto it = query.begin(); it != query.end(); ++it) {
        bool supported = false;
        for (const char* key : keys) if (it.key() == key) supported = true;
        if (!supported) {
            result["reason"] = "unsupported-selector";
            return result;
        }
        if (!identity(it.value())) {
            result["reason"] = "invalid-selector";
            return result;
        }
    }
    result["query"] = query;
    if (!report.is_object() || !report.contains("factsSchema") ||
        report.at("factsSchema") != "cxc.lowir-facts.v1") {
        result["status"] = "unsupported";
        result["reason"] = "unsupported-lowir-report";
        return result;
    }
    if (report.contains("complete")) result["reportComplete"] = report.at("complete");
    if (!report.contains("unwindCalls")) {
        result["reason"] = "unwind-calls-not-reported";
        return result;
    }

    const auto& stage = report.at("unwindCalls");
    Json coverage = Json::object();
    const Json* rows = nullptr;
    const char* field = "unwindCalls";
    if (stage.is_array()) {
        rows = &stage;
    } else if (stage.is_object()) {
        for (const char* key : {"status", "completed", "coverage", "limitations"})
            if (stage.contains(key)) coverage[key] = stage.at(key);
        // Retain the reported stage state even when it is unknown or incomplete.
        // Explicit records remain useful as reported observations.
        for (const char* key : {"calls", "records", "rows"}) {
            if (stage.contains(key) && stage.at(key).is_array()) {
                rows = &stage.at(key);
                field = key;
                break;
            }
        }
    }
    if (!rows) {
        coverage["reason"] = "call-array-unavailable";
        result["coverage"].push_back(std::move(coverage));
        result["reason"] = "unwind-calls-unavailable";
        return result;
    }
    coverage["field"] = field;
    coverage["recordCount"] = rows->size();
    result["coverage"].push_back(std::move(coverage));
    std::size_t index = 0;
    for (const auto& row : *rows) {
        const auto ri = index++;
        if (!row.is_object()) continue;
        bool selected = true;
        for (const char* key : keys) if (!matches(row, query, key)) selected = false;
        if (!selected) continue;
        // Copy the complete record, including explicit unknown values and local
        // structural cleanup exits, without resolving or synthesizing identities.
        result["calls"].push_back(Json{{"field", field}, {"recordIndex", ri}, {"record", row}});
    }
    if (!result.at("calls").empty()) result["status"] = "reported";
    else result["reason"] = "no-matching-reported-calls";
    return result;
}
} // namespace cx::analyzer
