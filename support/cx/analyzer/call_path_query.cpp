// SPDX-License-Identifier: Apache-2.0
#include "call_path_query.hpp"
#include "call_target_policy.hpp"
#include <algorithm>
#include <cstdint>
#include <map>
#include <queue>
#include <set>
#include <vector>

namespace cx::analyzer {
namespace {
using Id = std::uint64_t;

bool natural_id(const Json& value) {
    return value.is_number_unsigned() ||
           (value.is_number_integer() && value.get<std::int64_t>() >= 0);
}

bool has_id(const Json& value, const char* key) {
    return value.is_object() && value.contains(key) && natural_id(value.at(key));
}

std::size_t bound(const Json& request, const char* key, std::size_t fallback,
                  Id minimum, Id maximum) {
    if (!request.contains(key)) return fallback;
    const auto& value = request.at(key);
    if (!natural_id(value))
        throw Error("invalid_call_path_query", std::string(key) + " must be a nonnegative integer");
    const Id n = value.get<Id>();
    if (n < minimum || n > maximum)
        throw Error("invalid_call_path_query", std::string(key) + " is outside the supported range");
    return static_cast<std::size_t>(n);
}

struct Edge {
    Id caller, callee, instruction;
    Json fact;
};

struct Visit {
    std::size_t depth;
    std::size_t edge;
};
}

Json call_path_query(const Json& report, const Json& request) {
    if (!has_id(request, "fromSymbol") || !has_id(request, "toSymbol"))
        throw Error("invalid_call_path_query", "fromSymbol and toSymbol must be nonnegative integer symbol IDs");
    const Id from = request.at("fromSymbol").get<Id>();
    const Id to = request.at("toSymbol").get<Id>();
    const auto depth_limit = bound(request, "maxDepth", 8, 0, 64);
    const auto node_limit = bound(request, "maxNodes", 4096, 1, 4096);
    Json result{{"format", "cx-analyzer-call-path-query/1"},
                {"status", "unavailable"}, {"fromSymbol", from}, {"toSymbol", to},
                {"maxDepth", depth_limit}, {"maxNodes", node_limit},
                {"scope", "single-program-reported-edges"},
                {"symbols", Json::array()}, {"edges", Json::array()},
                {"unavailableEdges", Json::array()}, {"visitedNodes", 0},
                {"truncated", false}, {"exact", false}};
    if (!report.is_object() || !report.contains("factsSchema") ||
        report.at("factsSchema") != "cxc.lowir-facts.v1") {
        result["reason"] = "A single cxc.lowir-facts.v1 Program is required";
        return result;
    }
    if (!report.contains("functions") || !report.at("functions").is_array()) {
        result["reason"] = "Function facts are unavailable";
        return result;
    }
    std::set<Id> functions, duplicates;
    bool malformed_functions = false;
    for (const auto& function : report.at("functions")) {
        if (!has_id(function, "symbol")) {
            malformed_functions = true;
            continue;
        }
        const Id id = function.at("symbol").get<Id>();
        if (!functions.insert(id).second) duplicates.insert(id);
    }
    if (!functions.count(from) || !functions.count(to) ||
        duplicates.count(from) || duplicates.count(to)) {
        result["reason"] = "An endpoint is missing or ambiguous in this Program";
        return result;
    }

    const Json* calls = nullptr;
    const Json* effects = nullptr;
    if (report.contains("interproceduralEffects") && report.at("interproceduralEffects").is_object()) {
        const auto& candidate = report.at("interproceduralEffects");
        if (candidate.contains("scope") && candidate.at("scope") == "program-local-direct-definitions" &&
            candidate.contains("identity") && candidate.at("identity") == "lowir-symbol-id") {
            effects = &candidate;
            if (candidate.contains("calls") && candidate.at("calls").is_array())
                calls = &candidate.at("calls");
        }
    }
    if (report.contains("callGraph")) {
        const auto& graph = report.at("callGraph");
        if (graph.is_object() && graph.contains("edges") && graph.at("edges").is_array()) {
            calls = &graph.at("edges");
            result["edgeSource"] = "callGraph";
        }
    }
    if (!calls) {
        result["reason"] = "No supported call-site edge records are available";
        return result;
    }
    if (!result.contains("edgeSource")) result["edgeSource"] = "interproceduralEffects";
    if (effects) {
        Json coverage = Json::object();
        for (const char* key : {"scope", "identity", "bodyCoverageComplete", "allNonlocalCallsHaveBoundary", "unavailableDefinitions"})
            if (effects->contains(key)) coverage[key] = effects->at(key);
        result["effectsCoverage"] = std::move(coverage);
    }

    std::vector<Edge> edges;
    for (const auto& row : *calls) {
        if (!has_id(row, "caller") || !has_id(row, "instruction")) {
            result["unavailableEdges"].push_back({{"reason", "missing-call-site-identity"}, {"record", row}});
            continue;
        }
        if (!detail::reported_defined_target(row) || !has_id(row, "callee")) {
            result["unavailableEdges"].push_back({{"reason", "unresolved-target"}, {"record", row}});
            continue;
        }
        const Id caller = row.at("caller").get<Id>();
        const Id callee = row.at("callee").get<Id>();
        if (!functions.count(caller) || !functions.count(callee) ||
            duplicates.count(caller) || duplicates.count(callee)) {
            result["unavailableEdges"].push_back({{"reason", "endpoint-unavailable-or-ambiguous"}, {"record", row}});
            continue;
        }
        edges.push_back({caller, callee, row.at("instruction").get<Id>(), row});
    }
    // Sort parallel sites as well as destinations so the chosen shortest path
    // is independent of the order of the compiler's edge records.
    std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) {
        if (a.caller != b.caller) return a.caller < b.caller;
        if (a.callee != b.callee) return a.callee < b.callee;
        if (a.instruction != b.instruction) return a.instruction < b.instruction;
        return a.fact.dump() < b.fact.dump();
    });
    std::map<Id, std::vector<std::size_t>> adjacency;
    for (std::size_t i = 0; i < edges.size(); ++i) adjacency[edges[i].caller].push_back(i);

    std::map<Id, Visit> visited;
    std::queue<Id> pending;
    visited.emplace(from, Visit{0, 0});
    pending.push(from);
    bool found = from == to;
    bool depth_truncated = false, node_truncated = false;
    while (!pending.empty() && !found && !node_truncated) {
        const Id current = pending.front();
        pending.pop();
        const auto depth = visited.at(current).depth;
        const auto it = adjacency.find(current);
        if (it == adjacency.end()) continue;
        for (const auto index : it->second) {
            const Id next = edges[index].callee;
            if (visited.count(next)) continue;
            if (depth == depth_limit) {
                depth_truncated = true;
                continue;
            }
            // Stop at the first omitted node so a later path cannot be
            // presented as the deterministic shortest path after budget loss.
            if (visited.size() == node_limit) {
                node_truncated = true;
                break;
            }
            visited.emplace(next, Visit{depth + 1, index});
            pending.push(next);
            if (next == to) {
                found = true;
                break;
            }
        }
    }
    result["visitedNodes"] = visited.size();
    result["truncated"] = depth_truncated || node_truncated;
    result["depthTruncated"] = depth_truncated;
    result["nodeTruncated"] = node_truncated;
    result["exact"] = !malformed_functions && duplicates.empty() &&
                      result.at("unavailableEdges").empty() && !depth_truncated && !node_truncated &&
                      effects && effects->contains("bodyCoverageComplete") &&
                      effects->at("bodyCoverageComplete") == true &&
                      effects->contains("allNonlocalCallsHaveBoundary") &&
                      effects->at("allNonlocalCallsHaveBoundary") == true;
    if (found) {
        std::vector<Id> symbols;
        std::vector<std::size_t> path;
        Id current = to;
        symbols.push_back(current);
        while (current != from) {
            const auto index = visited.at(current).edge;
            path.push_back(index);
            current = edges[index].caller;
            symbols.push_back(current);
        }
        std::reverse(symbols.begin(), symbols.end());
        std::reverse(path.begin(), path.end());
        for (Id id : symbols) result["symbols"].push_back(id);
        for (const auto index : path) result["edges"].push_back(edges[index].fact);
        result["status"] = "reachable";
        result["distance"] = path.size();
    } else if (depth_truncated || node_truncated) {
        result["reason"] = "Search bounds prevented a complete walk of the known graph";
    } else {
        result["status"] = "unreachable-in-known-graph";
    }
    return result;
}
}
