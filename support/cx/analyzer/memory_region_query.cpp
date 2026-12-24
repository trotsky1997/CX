// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>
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

bool matches(const Json& filters, const char* key, const Json& value) {
    return !filters.contains(key) || (!value.is_null() && filters.at(key) == value);
}

void validate(const Json& filters) {
    if (!filters.is_object()) throw std::invalid_argument("memory query must be an object");
    for (const char* key : {"function", "materialId"})
        if (filters.contains(key) && !filters.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"symbol", "instruction", "slot", "temporary", "definition"})
        if (filters.contains(key) && !natural(filters.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
}

// Match only identities explicitly present in a record. Multiple supplied
// filters must match the same record. No name-based or positional joins.
bool row_matches(const Json& filters, const Json& row) {
    if (!row.is_object()) return false;
    const auto matches_any = [&](const char* selector, std::initializer_list<const char*> keys) {
        if (!filters.contains(selector)) return true;
        for (const auto* key : keys)
            if (row.contains(key) && row.at(key) == filters.at(selector)) return true;
        return false;
    };
    if (filters.contains("definition")) {
        if (!row.contains("definitions") || !row.at("definitions").is_array()) return false;
        bool found = false;
        for (const auto& definition : row.at("definitions")) {
            if (natural(definition) && definition == filters.at("definition")) {
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return matches_any("instruction", {"instruction", "first", "second", "overwrittenBy"}) &&
           matches_any("slot", {"slot", "sourceSlot", "destinationSlot"}) &&
           matches_any("temporary", {"temporary", "temp"});
}

struct Collection {
    const char* name;
    const char* member;
};

// Only a completed computed reaching-definitions stage contributes rows.
// Other collections retain their existing direct-payload and array behavior.
void collect(const Json& function, const Collection& spec, const Json& filters,
             Json& observations, Json& coverage) {
    observations = Json::array();
    coverage = "absent";
    if (!function.contains(spec.name)) return;
    const auto& stage = function.at(spec.name);
    const Json* rows = nullptr;
    const std::string name = spec.name;
    if (stage.is_array()) {
        if (name == "reachingDefinitions") {
            coverage = "unsupported";
            return;
        }
        coverage = "reported";
        rows = &stage;
    } else if (stage.is_object()) {
        coverage = "unsupported";
        const bool direct_payload = name == "localStoreLiveness" || name == "adjacentSlotOverlaps" || name == "localAliasPairs";
        if (((!direct_payload || stage.contains("status")) && field(stage, "status") != "computed") ||
            (stage.contains("completed") && stage.at("completed") != true) ||
            (name == "reachingDefinitions" && field(stage, "completed") != true)) {
            coverage = "unavailable";
            return;
        }
        const char* member = spec.member;
        if (!stage.contains(member) && name == "adjacentSlotOverlaps") member = "overlaps";
        if (!stage.contains(member) && name == "localAliasPairs") member = "pairs";
        if (stage.contains(member) && stage.at(member).is_array()) {
            coverage = direct_payload ? (stage.value("truncated", false) ? "partial" : "reported") : "computed";
            rows = &stage.at(member);
        }
    } else {
        coverage = "unsupported";
    }
    if (!rows) return;
    for (const auto& row : *rows)
        if (row_matches(filters, row)) observations.push_back(row);
}
}

MemoryRegionQuery::MemoryRegionQuery(nlohmann::json report) : report_(std::move(report)) {}

nlohmann::json MemoryRegionQuery::query(const nlohmann::json& filters) const {
    validate(filters);
    Json result{{"status", "unknown"}, {"functions", Json::array()},
                {"coverage", Json::array()}, {"provesNoAlias", false}};
    const Json schema = field(report_, "factsSchema");
    if (schema != "cxc.lowir-facts.v1" &&
        !(schema.is_null() && field(report_, "schema") == "cxc.lowir-facts.v1")) return result;
    if (!report_.contains("functions") || !report_.at("functions").is_array()) return result;
    const Json material = field(report_, "materialId");
    result["materialId"] = material;
    result["compilerSchema"] = "cxc.lowir-facts.v1";
    if (!matches(filters, "materialId", material)) return result;

    const Collection collections[] = {
        {"localMemoryRanges", "ranges"},
        {"localStoreLiveness", "stores"},
        {"adjacentSlotOverlaps", "pairs"},
        {"localAliasPairs", "rows"},
        {"memoryTransferOverlap", "rows"},
        {"returnPointerOrigins", "rows"},
        {"instructionLocations", "rows"},
        {"pointerOrigins", "dereferences"},
        {"reachingDefinitions", "loads"}
    };
    for (const auto& function : report_.at("functions")) {
        if (!function.is_object()) continue;
        const Json name = field(function, "name");
        const Json symbol = field(function, "symbol");
        if (!matches(filters, "function", name) || !matches(filters, "symbol", symbol)) continue;
        Json identity{{"materialId", material}, {"function", name}, {"symbol", symbol}};
        Json entry = identity;
        Json coverage = identity;
        for (const auto& spec : collections) {
            Json rows, state;
            collect(function, spec, filters, rows, state);
            entry[spec.name] = std::move(rows);
            coverage[spec.name] = std::move(state);
        }
        result["functions"].push_back(std::move(entry));
        result["coverage"].push_back(std::move(coverage));
    }
    if (!result["functions"].empty()) result["status"] = "reported-subset";
    return result;
}

nlohmann::json memory_region_query(const nlohmann::json& report,
                                   const nlohmann::json& filters) {
    return MemoryRegionQuery(report).query(filters);
}
}
