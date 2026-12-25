// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/phi_edge_query.hpp>
#include <cstdint>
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

Json field(const Json& value, const char* key) {
    return value.is_object() && value.contains(key) ? value.at(key) : Json(nullptr);
}

bool matches(const Json& request, const char* key, const Json& value) {
    return !request.contains(key) || request.at(key) == value;
}

void validate(const Json& request) {
    if (!request.is_object()) throw std::invalid_argument("phi edge query must be an object");
    for (const char* key : {"function", "materialId"})
        if (request.contains(key) && !request.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"symbol", "phi", "predecessor", "destination", "maxRecords"})
        if (request.contains(key) && !natural(request.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
    if (request.contains("sourceTemp") && !request.at("sourceTemp").is_null() &&
        !natural(request.at("sourceTemp")))
        throw std::invalid_argument("sourceTemp must be a nonnegative integer or null");
}

struct Stage {
    const Json* rows = nullptr;
    Json metadata = {{"status", "absent"}};
};

Stage stage(const Json& function) {
    if (!function.contains("phiEdgeRanges")) return {};
    const auto& value = function.at("phiEdgeRanges");
    if (value.is_array()) return {&value, {{"status", "reported"}}};
    if (!value.is_object()) return {nullptr, {{"status", "unsupported"}}};
    Json metadata = value;
    const Json* rows = nullptr;
    for (const char* key : {"rows", "observations", "ranges", "bounds"}) {
        if (value.contains(key) && value.at(key).is_array()) {
            rows = &value.at(key);
            metadata.erase(key);
            break;
        }
    }
    if (!metadata.contains("status")) metadata["status"] = rows ? "reported" : "unavailable";
    return {rows, std::move(metadata)};
}
}

Json phi_edge_query(const Json& report, const Json& request, std::size_t record_limit) {
    validate(request);
    std::size_t limit = record_limit;
    if (request.contains("maxRecords")) {
        const auto requested = request.at("maxRecords").get<std::uint64_t>();
        if (requested < limit) limit = static_cast<std::size_t>(requested);
    }
    Json result{{"format", "cx-analyzer-phi-edge-query/1"}, {"status", "unknown"},
        {"functions", Json::array()}, {"truncated", false}, {"maxRecords", limit}};
    if (!report.is_object() || field(report, "factsSchema") != "cxc.lowir-facts.v1") {
        result["reason"] = "A single cxc.lowir-facts.v1 Program is required";
        return result;
    }
    result["compilerSchema"] = "cxc.lowir-facts.v1";
    const auto material = field(report, "materialId");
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
    bool matched = false;
    for (const auto& function : report.at("functions")) {
        if (!function.is_object()) continue;
        const auto name = field(function, "name");
        const auto symbol = field(function, "symbol");
        if (!matches(request, "function", name) || !matches(request, "symbol", symbol)) continue;
        matched = true;
        if (result["functions"].size() >= limit) {
            result["truncated"] = true;
            break;
        }
        const auto data = stage(function);
        Json entry{{"materialId", material}, {"function", name}, {"symbol", symbol},
            {"coverage", data.metadata}, {"phiEdgeRanges", Json::array()}, {"truncated", false}};
        if (data.rows) {
            for (const auto& row : *data.rows) {
                if (!row.is_object()) continue;
                bool selected = true;
                for (const char* key : {"phi", "predecessor", "destination", "sourceTemp"})
                    if (request.contains(key) &&
                        (!row.contains(key) || !matches(request, key, row.at(key)))) selected = false;
                if (!selected) continue;
                if (emitted >= limit) {
                    entry["truncated"] = true;
                    result["truncated"] = true;
                    break;
                }
                entry["phiEdgeRanges"].push_back(row);
                ++emitted;
            }
        }
        result["functions"].push_back(std::move(entry));
    }
    if (emitted) result["status"] = "reported-subset";
    else if (matched) result["reason"] = "No matching phi edge records available";
    else result["reason"] = "No matching function in this Program";
    return result;
}
}
