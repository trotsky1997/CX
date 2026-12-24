// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/atomic_observations.hpp>
#include <cstdint>
#include <stdexcept>
#include <string>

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

bool matches(const Json& query, const char* key, const Json& value) {
    return !query.contains(key) || query.at(key) == value;
}

void validate_query(const Json& query) {
    if (!query.is_object()) throw std::invalid_argument("atomic query must be an object");
    for (const char* key : {"function", "materialId", "opcode", "order"})
        if (query.contains(key) && !query.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"symbol", "instruction"})
        if (query.contains(key) && !natural(query.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
}

// A bare array is a supplied collection of rows. A staged collection must
// explicitly be computed and must not report incomplete completion.
const Json* atomic_rows(const Json& function, const char*& coverage) {
    coverage = "absent";
    if (!function.contains("atomicOrders")) return nullptr;
    const auto& stage = function.at("atomicOrders");
    if (stage.is_array()) {
        coverage = "reported";
        return &stage;
    }
    coverage = "unsupported";
    if (!stage.is_object()) return nullptr;
    if (field(stage, "status") != "computed" ||
        (stage.contains("completed") && stage.at("completed") != true)) {
        coverage = "unavailable";
        return nullptr;
    }
    for (const char* key : {"rows", "orders", "observations"}) {
        if (stage.contains(key) && stage.at(key).is_array()) {
            coverage = "computed";
            return &stage.at(key);
        }
    }
    return nullptr;
}
}

nlohmann::json atomic_observations(const nlohmann::json& report,
                                   const nlohmann::json& query) {
    validate_query(query);
    Json result{{"status", "unknown"}, {"functions", Json::array()},
        {"coverage", Json::array()}, {"effectCoverage", "unknown"},
        {"synchronizationContext", "unknown"}, {"provesDataRace", false},
        {"provesRaceFreedom", false}};
    if (!report.is_object()) return result;
    const auto schema = field(report, "factsSchema");
    const auto root_schema = field(report, "schema");
    if (schema != "cxc.lowir-facts.v1" &&
        !(schema.is_null() && root_schema == "cxc.lowir-facts.v1")) return result;
    if (!report.contains("functions") || !report.at("functions").is_array()) return result;
    const Json material = field(report, "materialId");
    result["materialId"] = material;
    result["compilerSchema"] = "cxc.lowir-facts.v1";
    if (!matches(query, "materialId", material)) return result;

    const Json effects = field(report, "interproceduralEffects");
    const bool supported_effects = effects.is_object() &&
        field(effects, "scope") == "program-local-direct-definitions" &&
        field(effects, "identity") == "lowir-symbol-id" &&
        field(effects, "functions").is_array();
    if (supported_effects) {
        result["effectCoverage"] = "reported";
        Json coverage = Json::object();
        for (const char* key : {"scope", "identity", "bodyCoverageComplete",
                "allNonlocalCallsHaveBoundary", "unavailableDefinitions", "executionDevice"})
            if (effects.contains(key)) coverage[key] = effects.at(key);
        result["effectCoverageDetails"] = std::move(coverage);
    }
    for (const auto& function : report.at("functions")) {
        if (!function.is_object()) continue;
        const Json name = field(function, "name");
        const Json symbol = field(function, "symbol");
        if (!matches(query, "function", name) || !matches(query, "symbol", symbol)) continue;
        Json identity{{"materialId", material}, {"function", name}, {"symbol", symbol}};
        const char* coverage;
        const Json* rows = atomic_rows(function, coverage);
        Json coverage_row = identity;
        coverage_row["atomicOrders"] = coverage;
        result["coverage"].push_back(coverage_row);
        Json entry = identity;
        entry["observations"] = Json::array();
        entry["mayHaveAtomicOperations"] = nullptr;
        entry["effectRecords"] = Json::array();
        if (rows) {
            for (const auto& row : *rows) {
                if (!row.is_object()) continue;
                if (!matches(query, "instruction", field(row, "instruction")) ||
                    !matches(query, "opcode", field(row, "opcode")) ||
                    !matches(query, "order", field(row, "order"))) continue;
                entry["observations"].push_back(row);
            }
        }
        // Never join across names or reports. Duplicate symbols remain visible.
        if (supported_effects && natural(symbol)) {
            for (const auto& effect : effects.at("functions")) {
                if (!effect.is_object() || field(effect, "symbol") != symbol) continue;
                entry["effectRecords"].push_back(effect);
                const Json summary = field(effect, "effects");
                const Json flag = field(summary, "mayHaveAtomicOperations");
                if (flag.is_boolean()) {
                    if (flag == true || entry["mayHaveAtomicOperations"].is_null())
                        entry["mayHaveAtomicOperations"] = flag;
                }
            }
        }
        result["functions"].push_back(std::move(entry));
    }
    if (!result["functions"].empty()) result["status"] = "reported-subset";
    return result;
}
}
