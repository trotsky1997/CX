// SPDX-License-Identifier: Apache-2.0
#include "exception_flow_query.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>

namespace cx::analyzer {
namespace {
bool natural_id(const Json& value) {
    return value.is_number_unsigned() ||
        (value.is_number_integer() && value.get<std::int64_t>() >= 0);
}

// Bound arrays without interpreting compiler-local identities or replacing
// unknown values. Object members retain their original names and values.
Json bounded_records(const Json& value, std::size_t limit, bool& truncated) {
    if (value.is_array()) {
        Json result = Json::array();
        const auto count = std::min(limit, value.size());
        if (count != value.size()) truncated = true;
        for (std::size_t i = 0; i < count; ++i)
            result.push_back(bounded_records(value.at(i), limit, truncated));
        return result;
    }
    if (value.is_object()) {
        Json result = Json::object();
        for (auto it = value.begin(); it != value.end(); ++it)
            result[it.key()] = bounded_records(it.value(), limit, truncated);
        return result;
    }
    return value;
}
}

Json exception_flow_query(const Json& report, const Json& query, std::size_t max_records) {
    Json result{{"format", "cx-analyzer-exception-flow-query/1"}, {"status", "unknown"},
        {"functions", Json::array()}, {"truncated", false},
        {"provesConcreteDestructionPath", false}};
    if (!query.is_object()) {
        result["reason"] = "query-must-be-object";
        return result;
    }
    if (query.contains("symbol") && !natural_id(query.at("symbol"))) {
        result["reason"] = "invalid-symbol";
        return result;
    }
    if (query.contains("function") && (!query.at("function").is_string() ||
        query.at("function").get<std::string>().empty())) {
        result["reason"] = "invalid-function";
        return result;
    }
    if (!query.contains("symbol") && !query.contains("function")) {
        result["reason"] = "function-selector-required";
        return result;
    }
    if (!report.is_object() || !report.contains("factsSchema") ||
        report.at("factsSchema") != "cxc.lowir-facts.v1" ||
        !report.contains("functions") || !report.at("functions").is_array()) {
        result["status"] = "unsupported";
        result["reason"] = "unsupported-lowir-report";
        return result;
    }
    if (query.contains("function")) result["function"] = query.at("function");
    if (query.contains("symbol")) result["symbol"] = query.at("symbol");
    if (report.contains("complete")) result["reportComplete"] = report.at("complete");

    std::size_t matches = 0;
    const Json* selected = nullptr;
    for (const auto& function : report.at("functions")) {
        if (!function.is_object()) continue;
        if (query.contains("symbol") && (!function.contains("symbol") ||
            function.at("symbol") != query.at("symbol"))) continue;
        if (query.contains("function") && (!function.contains("name") ||
            function.at("name") != query.at("function"))) continue;
        ++matches;
        selected = &function;
    }
    if (!matches) {
        result["reason"] = "no-matching-function";
        return result;
    }
    if (matches != 1) {
        result["status"] = "ambiguous-function";
        result["matchCount"] = matches;
        return result;
    }

    Json row = Json::object();
    for (const char* key : {"name", "symbol", "objectName"})
        if (selected->contains(key)) row[key] = selected->at(key);
    bool truncated = false;
    bool available = false;
    // Keep native records together. Their region, catch, throw and cleanup
    // references remain in the compiler's own identity space.
    for (const char* key : {"nativeExceptionFlow", "ehRegions", "exceptionRegions", "cleanupRecords", "cleanupExitPaths", "instructionLocations"}) {
        if (!selected->contains(key)) continue;
        const auto& value = selected->at(key);
        row[key] = bounded_records(value, max_records, truncated);
        if ((std::string(key) == "nativeExceptionFlow" || std::string(key)=="cleanupExitPaths") && value.is_object()) {
            const bool computed = !value.contains("status") || value.at("status") == "computed";
            const bool completed = !value.contains("completed") || value.at("completed") == true;
            available = available || (computed && completed && !value.empty());
        }
    }
    result["functions"].push_back(std::move(row));
    result["truncated"] = truncated;
    if (available) result["status"] = truncated ? "reported-subset" : "reported";
    else result["reason"] = "native-exception-flow-unavailable";
    return result;
}
}
