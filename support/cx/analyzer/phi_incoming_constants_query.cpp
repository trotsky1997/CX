// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/phi_incoming_constants_query.hpp>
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

bool matches(const Json& filters, const char* key, const Json& value) {
    return !filters.contains(key) || filters.at(key) == value;
}

void validate(const Json& filters) {
    if (!filters.is_object()) throw std::invalid_argument("phi incoming constants query must be an object");
    for (const char* key : {"function", "materialId"})
        if (filters.contains(key) && !filters.at(key).is_string())
            throw std::invalid_argument(std::string(key) + " must be a string");
    for (const char* key : {"symbol", "predecessor", "successor", "destination", "maxRecords"})
        if (filters.contains(key) && !natural(filters.at(key)))
            throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
    if (filters.contains("sourceTemp") && !filters.at("sourceTemp").is_null() &&
        !natural(filters.at("sourceTemp")))
        throw std::invalid_argument("sourceTemp must be a nonnegative integer or null");
}
}

Json phi_incoming_constants_query(const Json& report, const Json& filters, std::size_t limit) {
    validate(filters);
    if (filters.contains("maxRecords")) {
        const auto requested = filters.at("maxRecords").get<std::uint64_t>();
        if (requested < limit) limit = static_cast<std::size_t>(requested);
    }
    Json result{{"format", "cx-analyzer-phi-incoming-constants-query/1"}, {"status", "unknown"},
        {"functions", Json::array()}, {"truncated", false}, {"maxRecords", limit}};
    if (!report.is_object() || field(report, "factsSchema") != "cxc.lowir-facts.v1") {
        result["reason"] = "A single cxc.lowir-facts.v1 Program is required";
        return result;
    }
    result["compilerSchema"] = "cxc.lowir-facts.v1";
    const auto material = field(report, "materialId");
    result["materialId"] = material;
    if (!matches(filters, "materialId", material)) {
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
        if (!matches(filters, "function", name) || !matches(filters, "symbol", symbol)) continue;
        matched = true;
        if (result["functions"].size() >= limit) {
            result["truncated"] = true;
            break;
        }
        Json entry{{"materialId", material}, {"function", name}, {"symbol", symbol},
            {"coverage", {{"status", "absent"}}}, {"phiIncomingConstants", Json::array()},
            {"truncated", false}};
        if (function.contains("phiIncomingConstants")) {
            const auto& rows = function.at("phiIncomingConstants");
            entry["coverage"]["status"] = rows.is_array() ? "reported" : "unsupported";
            if (rows.is_array()) {
                for (const auto& row : rows) {
                    if (!row.is_object()) continue;
                    bool selected = true;
                    for (const char* key : {"predecessor", "successor", "destination", "sourceTemp"}) {
                        if (filters.contains(key) && (!row.contains(key) || !matches(filters, key, row.at(key)))) {
                            selected = false;
                            break;
                        }
                    }
                    if (!selected) continue;
                    if (emitted >= limit) {
                        entry["truncated"] = true;
                        result["truncated"] = true;
                        break;
                    }
                    // Copy the observation as reported, including status, nulls,
                    // optional values and their original integer representation.
                    entry["phiIncomingConstants"].push_back(row);
                    ++emitted;
                }
            }
        }
        result["functions"].push_back(std::move(entry));
    }
    if (emitted) result["status"] = "reported-subset";
    else if (matched) result["reason"] = "No matching phi incoming constant records available";
    else result["reason"] = "No matching function in this Program";
    return result;
}
}
