// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cstdint>
#include <initializer_list>
#include <limits>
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

// These selectors refer only to the transfer observer, never to an unrelated
// relation enum or a different collection's local offset.
constexpr std::pair<const char*, const char*> transfer_selectors[] = {
    {"transferSourceOffset", "sourceOffset"},
    {"transferDestinationOffset", "destinationOffset"},
    {"transferRelation", "relation"}
};

void validate(const Json& filters) {
    if (!filters.is_object()) throw std::invalid_argument("memory query must be an object");
    for (const char* key : {"function", "materialId"})
        if (filters.contains(key) && !filters.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"symbol", "instruction", "slot", "temporary", "definition"})
        if (filters.contains(key) && !natural(filters.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
    for (const auto& [selector, member] : transfer_selectors)
        if (filters.contains(selector) && !natural(filters.at(selector)))
            throw std::invalid_argument(std::string(selector) + " must be a nonnegative integer");
}

// Match only identities explicitly present in a record. Multiple supplied
// filters must match the same record. No name-based or positional joins.
bool row_matches(const Json& filters, const Json& row, const std::string& collection) {
    if (!row.is_object()) return false;
    for (const auto& [selector, member] : transfer_selectors) {
        if (!filters.contains(selector)) continue;
        if (collection != "memoryTransferOverlap") return false;
        const auto value = field(row, member);
        if (!natural(value) || value != filters.at(selector)) return false;
    }
    const auto matches_any = [&](const char* selector, std::initializer_list<const char*> keys) {
        if (!filters.contains(selector)) return true;
        for (const auto* key : keys)
            if (row.contains(key) && row.at(key) == filters.at(selector)) return true;
        return false;
    };
    if (collection == "lowirValueTypes") {
        // CXC type rows have distinct source namespaces sharing numeric
        // indices. These are LowIR types, not C++ source type identities.
        if (filters.contains("instruction")) return false;
        const auto source = field(row, "source");
        const auto exact_id = [&](const char* selector, const char* member, const char* expected_source) {
            if (!filters.contains(selector)) return true;
            const auto id = field(row, member);
            return source == expected_source && natural(id) &&
                id < std::numeric_limits<std::uint32_t>::max() && id == filters.at(selector);
        };
        return exact_id("temporary", "index", "temporary") &&
            exact_id("slot", "index", "slot") &&
            exact_id("definition", "definition", "temporary");
    }
    if (collection == "useDef") {
        // A value-use record is not a memory reaching-definitions record.
        // A parameter's missing definition is never instruction zero.
        if (filters.contains("temporary") || filters.contains("slot")) return false;
        for (const char* key : {"instruction", "definition"}) {
            if (!filters.contains(key)) continue;
            if (std::string(key) == "definition" && field(row, "definitionKind") != "instruction") return false;
            const auto id = field(row, key);
            if (!natural(id) || id >= std::numeric_limits<std::uint32_t>::max() ||
                id != filters.at(key)) return false;
        }
        return true;
    }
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
    if (collection == "indexRanges") {
        if (filters.contains("temporary") || filters.contains("definition")) return false;
        for (const char* key : {"instruction", "slot"}) {
            if (!filters.contains(key)) continue;
            const auto id = field(row, key);
            if (!natural(id) || id >= std::numeric_limits<std::uint32_t>::max() ||
                id != filters.at(key)) return false;
        }
        return true;
    }
    if (collection == "memoryCopies") {
        // Native v1 ValueKind discriminates operand identity. A Temp index
        // is never a Slot index (or vice versa), even if the numbers match.
        const auto operand_matches = [&](const char* selector, unsigned expected_kind) {
            if (!filters.contains(selector)) return true;
            for (const auto& [kind_key, index_key] : {
                     std::pair{"sourceKind", "sourceIndex"},
                     std::pair{"destinationKind", "destinationIndex"}}) {
                const auto kind = field(row, kind_key), index = field(row, index_key);
                if (natural(kind) && kind == expected_kind && natural(index) &&
                    index < std::numeric_limits<std::uint32_t>::max() &&
                    index == filters.at(selector)) return true;
            }
            return false;
        };
        return !filters.contains("definition") &&
            matches_any("instruction", {"instruction"}) &&
            operand_matches("temporary", 1) && operand_matches("slot", 2);
    }
    if (collection == "localInitializationPartitions") {
        // Membership in the analyzed partition is merely coverage evidence,
        // not an initialized value or a diagnostic at an instruction.
        if (filters.contains("instruction") || filters.contains("temporary") ||
            filters.contains("definition")) return false;
        if (!filters.contains("slot")) return true;
        const auto slots = field(row, "slots");
        if (!slots.is_array()) return false;
        for (const auto& slot : slots)
            if (natural(slot) && slot < std::numeric_limits<std::uint32_t>::max() &&
                slot == filters.at("slot")) return true;
        return false;
    }
    // Pointer values do not identify a dereference or a uniquely proved slot.
    if (collection == "pointerOriginValues" &&
        (filters.contains("slot") || filters.contains("instruction") || filters.contains("definition"))) return false;
    if (collection == "pointerOriginValues" && filters.contains("temporary")) {
        const auto id = field(row, "temp");
        if (!natural(id) || id >= std::numeric_limits<std::uint32_t>::max() ||
            id != filters.at("temporary")) return false;
    }
    if (collection == "localMemoryRanges") {
        // Native v1 writes the absent LowIR ID sentinel for unknown range
        // identity instead of null. Keep raw rows, but do not match that ID.
        for (const char* key : {"slot", "temporary"}) {
            if (!filters.contains(key)) continue;
            const auto id = field(row, key);
            if (!natural(id) || id >= std::numeric_limits<std::uint32_t>::max() ||
                id != filters.at(key)) return false;
        }
    }
    bool slot_matches = true;
    if (filters.contains("slot") && collection == "copyLifetimeEffects") {
        // The producer owns these nested identities. A missing/null or
        // malformed nested slot must not be guessed from a sibling field.
        slot_matches = false;
        for (const char* range : {"sourceRange", "destinationRange"}) {
            const auto slot = field(field(row, range), "slot");
            if (natural(slot) && slot == filters.at("slot")) {
                slot_matches = true;
                break;
            }
        }
    } else {
        slot_matches = matches_any("slot", {"slot", "sourceSlot", "destinationSlot"});
    }
    return matches_any("instruction", {"instruction", "first", "second", "overwrittenBy"}) &&
           slot_matches && matches_any("temporary", {"temporary", "temp"});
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
    const std::string name = spec.name;
    if (name == "indexRanges") {
        // The batch stage is separate from its advisory array. Neither an
        // absent/incomplete batch nor an absent array proves anything.
        if (!function.contains("indexRanges") && !function.contains("indexRangeBatch")) return;
        const auto batch = field(function, "indexRangeBatch");
        coverage = "unavailable";
        if (!batch.is_object() || field(batch, "status") != "computed" ||
            field(batch, "completed") != true) return;
        coverage = "unsupported";
        if (!function.contains("indexRanges") || !function.at("indexRanges").is_array()) return;
        coverage = "computed";
        for (const auto& row : function.at("indexRanges"))
            if (row_matches(filters, row, name)) observations.push_back(row);
        return;
    }
    const bool local_init = name == "localInitializationPartitions";
    const char* producer = local_init ? "localInitialization" :
        name == "pointerOriginValues" ? "pointerOrigins" :
        name == "lowirValueTypes" ? "types" : spec.name;
    if (!function.contains(producer)) return;
    const auto& stage = function.at(producer);
    const Json* rows = nullptr;
    if (stage.is_array()) {
        if (local_init || name == "reachingDefinitions" || name == "pointerOriginValues" || name == "useDef" || name == "lowirValueTypes") {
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
            ((local_init || name == "reachingDefinitions" || name == "pointerOriginValues" || name == "useDef") && field(stage, "completed") != true)) {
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
        if (row_matches(filters, row, name)) observations.push_back(row);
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
        {"indexRanges", "rows"},
        {"localStoreLiveness", "stores"},
        {"adjacentSlotOverlaps", "pairs"},
        {"localAliasPairs", "rows"},
        {"memoryTransferOverlap", "rows"},
        {"memoryCopies", "rows"},
        {"memoryInitialization", "rows"},
        {"copyLifetimeEffects", "rows"},
        {"returnPointerOrigins", "rows"},
        {"instructionLocations", "rows"},
        {"pointerOrigins", "dereferences"},
        {"pointerOriginValues", "rows"},
        {"localInitializationPartitions", "partitions"},
        {"reachingDefinitions", "loads"},
        {"useDef", "uses"},
        {"lowirValueTypes", "rows"}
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
        // Liveness covers only the producer's stated within-block scope.
        // Retain its unsupported instruction IDs independently of the row
        // filter. An absent member is not an empty unsupported list.
        if (function.contains("localStoreLiveness") && function.at("localStoreLiveness").is_object()) {
            const auto& stage = function.at("localStoreLiveness");
            Json details = Json::object();
            for (const char* key : {"scope", "unsupported", "status", "completed", "truncated"})
                if (stage.contains(key)) details[key] = stage.at(key);
            coverage["localStoreLivenessDetails"] = std::move(details);
        }
        if (function.contains("indexRangeBatch"))
            coverage["indexRangeBatch"] = function.at("indexRangeBatch");
        if (function.contains("useDef") && function.at("useDef").is_object()) {
            const auto& stage = function.at("useDef");
            Json details = Json::object();
            for (const char* key : {"status", "completed", "requested", "device", "attempted", "fallback",
                                    "instructionIds", "parameterIds"})
                if (stage.contains(key)) details[key] = stage.at(key);
            coverage["useDefDetails"] = std::move(details);
        }
        if (function.contains("types") && function.at("types").is_object()) {
            const auto& stage = function.at("types");
            Json details = Json::object();
            for (const char* key : {"status", "device", "cpuOnly", "completed", "message"})
                if (stage.contains(key)) details[key] = stage.at(key);
            coverage["lowirValueTypesDetails"] = std::move(details);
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
