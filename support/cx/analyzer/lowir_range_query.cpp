// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/lowir_range_query.hpp>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::analyzer {
namespace {
using Json = nlohmann::json;

bool natural(const Json& v) {
    return v.is_number_unsigned() ||
        (v.is_number_integer() && v.get<std::int64_t>() >= 0);
}

Json field(const Json& v, const char* key) {
    return v.is_object() && v.contains(key) ? v.at(key) : Json(nullptr);
}

bool matches(const Json& request, const char* key, const Json& value) {
    return !request.contains(key) || request.at(key) == value;
}

void validate(const Json& request) {
    if (!request.is_object()) throw std::invalid_argument("range query must be an object");
    for (const char* key : {"function", "materialId"})
        if (request.contains(key) && !request.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"symbol", "temp", "maxRecords"})
        if (request.contains(key) && !natural(request.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
}

struct Stage {
    const Json* rows = nullptr;
    const char* coverage = "absent";
};

// Preserve the reported records verbatim. A stage that explicitly reports
// incomplete computation may still contain useful partial observations.
Stage stage(const Json& function, const char* key) {
    if (!function.contains(key)) return {};
    const auto& value = function.at(key);
    if (std::string(key) == "pointerNullness") {
        // A completed value-state stage is distinct from null branch edges
        // and from dereference observations. No fallback to alternate arrays.
        if (!value.is_object()) return {nullptr, "unsupported"};
        if (field(value, "status") != "computed" || field(value, "completed") != true)
            return {nullptr, "unavailable"};
        if (value.contains("rows") && value.at("rows").is_array())
            return {&value.at("rows"), "computed"};
        return {nullptr, "unsupported"};
    }
    if (value.is_array()) return {&value, "reported"};
    if (!value.is_object()) return {nullptr, "unsupported"};
    const auto status = field(value, "status");
    const bool computed = status == "computed";
    const bool incomplete = value.contains("completed") && value.at("completed") != true;
    const Json* rows = nullptr;
    for (const char* name : {"rows", "observations", "ranges", "bounds"}) {
        if (value.contains(name) && value.at(name).is_array()) {
            rows = &value.at(name);
            break;
        }
    }
    if (std::string(key)=="knownBits" && rows) return {rows, value.value("converged",false)?"computed":"partial"};
    if (computed && rows && !incomplete) return {rows, "computed"};
    if (rows && (computed || status == "partial")) return {rows, "partial"};
    return {nullptr, "unavailable"};
}

constexpr const char* categories[] = {
    "signedRanges", "valueIntervals", "knownBits", "unsignedBranchRanges", "signedBranchRanges", "nullBranchEdges", "affineLoopBounds", "pointerNullness"
};
}

Json lowir_range_query(const Json& report, const Json& request, std::size_t record_limit) {
    validate(request);
    std::size_t limit = record_limit;
    if (request.contains("maxRecords")) {
        const auto requested = request.at("maxRecords").get<std::uint64_t>();
        if (requested < limit) limit = static_cast<std::size_t>(requested);
    }
    Json result{{"format", "cx-analyzer-lowir-range-query/1"}, {"status", "unknown"},
        {"functions", Json::array()}, {"truncated", false},
        {"typeCompatibilityInferred", false}, {"maxRecords", limit}};
    if (!report.is_object() || field(report, "factsSchema") != "cxc.lowir-facts.v1") {
        result["reason"] = "A single cxc.lowir-facts.v1 Program is required";
        return result;
    }
    result["compilerSchema"] = "cxc.lowir-facts.v1";
    const Json material = field(report, "materialId");
    result["materialId"] = material;
    if (!matches(request, "materialId", material)) {
        result["reason"] = "Material selector does not match this report";
        return result;
    }
    if (!report.contains("functions") || !report.at("functions").is_array()) {
        result["reason"] = "Function facts are unavailable";
        return result;
    }
    std::size_t emitted = 0;
    bool any_match = false;
    bool any_rows = false;
    for (const auto& function : report.at("functions")) {
        if (!function.is_object()) continue;
        const auto name = field(function, "name");
        const auto symbol = field(function, "symbol");
        if (!matches(request, "function", name) || !matches(request, "symbol", symbol)) continue;
        any_match = true;
        if (result["functions"].size() >= limit) {
            result["truncated"] = true;
            break;
        }
        Json entry{{"materialId", material}, {"function", name}, {"symbol", symbol},
            {"coverage", Json::object()}};
        for (const char* key : categories) {
            const auto data = stage(function, key);
            auto& coverage = entry["coverage"][key];
            coverage = {{"status", data.coverage}, {"truncated", false}};
            entry[key] = Json::array();
            if (!data.rows) continue;
            for (const auto& row : *data.rows) {
                if (!row.is_object()) continue;
                // Only an explicitly reported temp identifies a temp. In
                // particular, instruction and symbol IDs are not temp IDs.
                if (request.contains("temp")) {
                    const bool nullness = std::string(key) == "pointerNullness";
                    const auto temp=field(row,nullness || row.contains("temporary")?"temporary":"temp");
                    if(!natural(temp)||temp!=request.at("temp")||
                       (nullness && temp>=std::numeric_limits<std::uint32_t>::max()))continue;
                }
                if (emitted >= limit) {
                    coverage["truncated"] = true;
                    result["truncated"] = true;
                    break;
                }
                entry[key].push_back(row);
                ++emitted;
                any_rows = true;
            }
        }
        result["functions"].push_back(std::move(entry));
    }
    if (any_rows) result["status"] = "reported-subset";
    else if (any_match) result["reason"] = "No matching range records available";
    else result["reason"] = "No matching function in this Program";
    return result;
}
}
