// SPDX-License-Identifier: Apache-2.0
#include "cleanup_exit_query.hpp"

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

Json function_identity(const Json& function) {
    Json result = Json::object();
    for (const char* key : {"name", "symbol", "objectName"})
        if (function.contains(key)) result[key] = function.at(key);
    return result;
}

// A wrapped stage must explicitly report successful computation.
bool computed(const Json& stage) {
    return stage.is_object() && stage.contains("status") &&
        stage.at("status") == "computed" &&
        (!stage.contains("completed") || stage.at("completed") == true);
}
} // namespace

Json cleanup_exit_query(const Json& report, const Json& query) {
    Json result{{"format", "cx-analyzer-cleanup-exit-query/1"},
        {"status", "unknown"}, {"paths", Json::array()}, {"coverage", Json::array()},
        {"relation", "may-reach"}, {"advisory", true},
        {"provesConcreteDestructionPath", false}, {"provesDestructorExecution", false},
        {"limitations", Json::array({"Projected exits describe a may-reach relation only.",
          "No language-level destructor execution is established.",
          "Locations are copied only when explicitly reported; no source binding is inferred."})}};
    if (!query.is_object()) {
        result["reason"] = "query-must-be-object";
        return result;
    }
    constexpr std::array<const char*, 6> keys{{"function", "symbol", "handler", "origin", "exit", "block"}};
    for (auto it = query.begin(); it != query.end(); ++it) {
        bool supported = false;
        for (const char* key : keys) if (it.key() == key) supported = true;
        if (!supported) {
            result["reason"] = "unsupported-selector";
            return result;
        }
        if (!identity(it.value()) || (it.key() == "symbol" && !natural_id(it.value()))) {
            result["reason"] = "invalid-selector";
            return result;
        }
    }
    result["query"] = query;
    if (!report.is_object() || !report.contains("factsSchema") ||
        report.at("factsSchema") != "cxc.lowir-facts.v1" ||
        !report.contains("functions") || !report.at("functions").is_array()) {
        result["status"] = "unsupported";
        result["reason"] = "unsupported-lowir-report";
        return result;
    }
    if (report.contains("complete")) result["reportComplete"] = report.at("complete");
    bool available = false;
    std::size_t function_index = 0;
    for (const auto& function : report.at("functions")) {
        const auto index = function_index++;
        if (!function.is_object() || !matches(function, query, "symbol")) continue;
        if (query.contains("function") &&
            (!function.contains("name") || function.at("name") != query.at("function"))) continue;
        const Json fid = function_identity(function);
        Json coverage{{"function", fid}, {"functionIndex", index}};
        const Json* stage = nullptr;
        if (function.contains("nativeExceptionFlow")) {
            const auto& flow = function.at("nativeExceptionFlow");
            if (flow.is_object()) {
                if (flow.contains("cleanupExitPaths")) {
                    stage = &flow.at("cleanupExitPaths");
                    for (const char* key : {"status", "completed", "coverage", "limitations"})
                        if (flow.contains(key)) coverage[key] = flow.at(key);
                    if ((flow.contains("status") && flow.at("status") != "computed") ||
                        (flow.contains("completed") && flow.at("completed") != true)) {
                        coverage["reason"] = "native-flow-not-completed-computed";
                        result["coverage"].push_back(std::move(coverage));
                        continue;
                    }
                }
            }
        }
        if (!stage) {
            coverage["reason"] = "cleanup-exit-paths-not-reported";
            result["coverage"].push_back(std::move(coverage));
            continue;
        }
        if (stage->is_object()) {
            Json stage_coverage = Json::object();
            for (const char* key : {"status", "completed", "coverage", "limitations"})
                if (stage->contains(key)) stage_coverage[key] = stage->at(key);
            coverage["stage"] = std::move(stage_coverage);
            if (!computed(*stage)) {
                coverage["reason"] = "stage-not-completed-computed";
                result["coverage"].push_back(std::move(coverage));
                continue;
            }
        }
        const auto collect = [&](const Json& rows, const char* field) {
            available = true;
            std::size_t record_index = 0;
            for (const auto& row : rows) {
                const auto ri = record_index++;
                if (!row.is_object() || !matches(row, query, "handler") ||
                    !matches(row, query, "origin") || !matches(row, query, "exit") ||
                    !matches(row, query, "block")) continue;
                Json path{{"function", fid}, {"functionIndex", index}, {"field", field},
                    {"recordIndex", ri}, {"record", row}};
                if (row.contains("instructionLocations"))
                    path["instructionLocations"] = row.at("instructionLocations");
                result["paths"].push_back(std::move(path));
            }
        };
        bool found = false;
        if (stage->is_array()) {
            collect(*stage, "cleanupExitPaths");
            found = true;
        } else if (stage->is_object()) {
            for (const char* field : {"paths", "records", "rows"}) {
                if (stage->contains(field) && stage->at(field).is_array()) {
                    collect(stage->at(field), field);
                    found = true;
                }
            }
        }
        if (!found) coverage["reason"] = "path-array-unavailable";
        // Function-level locations retain their original scope and identities.
        if (function.contains("instructionLocations"))
            coverage["instructionLocations"] = function.at("instructionLocations");
        result["coverage"].push_back(std::move(coverage));
    }
    if (!result.at("paths").empty()) result["status"] = "reported";
    else result["reason"] = available ? "no-matching-reported-paths" : "native-cleanup-exits-unavailable";
    return result;
}
} // namespace cx::analyzer
