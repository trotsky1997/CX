// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/atomic_candidates_query.hpp>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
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

bool matches(const Json& query, const char* key, const Json& value) {
    return !query.contains(key) || query.at(key) == value;
}

void validate(const Json& query) {
    if (!query.is_object()) throw std::invalid_argument("atomic candidates query must be an object");
    for (const char* key : {"materialId", "function"})
        if (query.contains(key) && !query.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for(const char* key:{"opcode","order"})
        if(query.contains(key) && !query.at(key).is_string() && !natural(query.at(key)))
            throw std::invalid_argument(std::string(key)+" must be a string or nonnegative integer");
    for (const char* key : {"symbol", "instruction"})
        if (query.contains(key) && !natural(query.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
}

// Retain the stage itself alongside the selected records so consumers can
// inspect producer-specific coverage, limits and truncation without losing it.
const Json* rows(const Json& function, const char* key, const char*& coverage) {
    coverage = "absent";
    if (!function.contains(key)) return nullptr;
    const auto& stage = function.at(key);
    if (stage.is_array()) {
        coverage = "reported";
        return &stage;
    }
    coverage = "unsupported";
    if (!stage.is_object()) return nullptr;
    if (stage.contains("status") && stage.at("status") != "computed") {
        coverage = "unavailable";
        return nullptr;
    }
    if (stage.contains("completed") && stage.at("completed") != true) {
        coverage = "incomplete";
        return nullptr;
    }
    const bool truncated = field(stage, "truncated") == true;
    const bool computed = field(stage, "status") == "computed";
    const char* const* keys = nullptr;
    const char* candidate_keys[] = {"candidates", "pairs", "rows", nullptr};
    const char* order_keys[] = {"rows", "orders", "observations", nullptr};
    keys = std::string_view(key) == "atomicOrders" ? order_keys : candidate_keys;
    for (; *keys; ++keys) {
        if (stage.contains(*keys) && stage.at(*keys).is_array()) {
            coverage = truncated ? "truncated" : computed ? "computed" : "reported";
            return &stage.at(*keys);
        }
    }
    return nullptr;
}

bool instruction_matches(const Json& query, const Json& row, bool candidate) {
    if (!query.contains("instruction")) return true;
    const auto& id = query.at("instruction");
    if (field(row, "instruction") == id) return true;
    if (!candidate) return false;
    if (field(row, "releaseInstruction") == id || field(row, "acquireInstruction") == id ||
        field(row, "release") == id || field(row, "acquire") == id ||
        field(row, "atomicInstruction") == id || field(row, "plainInstruction") == id)
        return true;
    return field(field(row, "release"), "instruction") == id ||
           field(field(row, "acquire"), "instruction") == id;
}

bool row_matches(const Json& query, const Json& row, bool candidate) {
    if (!row.is_object() || !instruction_matches(query, row, candidate)) return false;
    auto storage=field(row,"storageOrigin");
    if(storage.is_null() && row.contains("storageKind") && row.contains("storageId"))
        storage={{"kind",row.at("storageKind")},{"id",row.at("storageId")}};
    if(!matches(query,"storageOrigin",storage)) return false;
    for(const auto& [key,alternate]:{std::pair{"opcode","atomicOpcode"},std::pair{"order","atomicOrder"}}) {
        auto observed=field(row,key);
        if(observed.is_null()) observed=field(row,alternate);
        if(!matches(query,key,observed)) return false;
    }
    return true;
}
}

nlohmann::json atomic_candidates_query(const nlohmann::json& report,
                                      const nlohmann::json& query) {
    validate(query);
    Json result{{"status", "unknown"}, {"functions", Json::array()},
        {"coverage", Json::array()}, {"readsFrom", "unknown"},
        {"happensBefore", "unknown"}, {"provesDataRace", false},
        {"provesRaceFreedom", false}};
    const auto schema = field(report, "factsSchema");
    if (schema != "cxc.lowir-facts.v1" &&
        !(schema.is_null() && field(report, "schema") == "cxc.lowir-facts.v1")) return result;
    if (!report.contains("functions") || !report.at("functions").is_array()) return result;
    const auto material = field(report, "materialId");
    result["materialId"] = material;
    result["compilerSchema"] = "cxc.lowir-facts.v1";
    if (!matches(query, "materialId", material)) return result;
    for (const auto& function : report.at("functions")) {
        if (!function.is_object()) continue;
        const auto name = field(function, "name");
        const auto symbol = field(function, "symbol");
        if (!matches(query, "function", name) || !matches(query, "symbol", symbol)) continue;
        Json identity{{"materialId", material}, {"function", name}, {"symbol", symbol}};
        Json entry = identity;
        Json coverage = identity;
        for (const char* key : {"releaseAcquireCandidates", "atomicOrders", "mixedAtomicAccesses"}) {
            const char* state;
            const auto* records = rows(function, key, state);
            coverage[key] = state;
            entry[key] = Json::array();
            if (function.contains(key)) entry[std::string(key) + "Stage"] = function.at(key);
            if (!records) continue;
            for (const auto& row : *records)
                if (row_matches(query, row, std::string_view(key) != "atomicOrders"))
                    entry[key].push_back(row);
        }
        result["coverage"].push_back(std::move(coverage));
        result["functions"].push_back(std::move(entry));
    }
    if (!result.at("functions").empty()) result["status"] = "reported-subset";
    return result;
}
}
