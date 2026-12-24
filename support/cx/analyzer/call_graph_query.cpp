// SPDX-License-Identifier: Apache-2.0
#include "call_graph_query.hpp"
#include <algorithm>
#include <cstdint>
#include <map>
#include <queue>
#include <set>
#include <vector>

namespace cx::analyzer {
namespace {
using Id = std::uint64_t;
bool natural_id(const Json& v) {
    return v.is_number_unsigned() || (v.is_number_integer() && v.get<std::int64_t>() >= 0);
}
bool has_id(const Json& v, const char* key) {
    return v.is_object() && v.contains(key) && natural_id(v.at(key));
}
struct Edge {
    Id caller;
    Id callee;
    Json fact;
};
struct Walk {
    std::map<Id, std::size_t> distance;
    bool truncated = false;
};
using Adj = std::map<Id, std::vector<Id>>;
Walk walk(Id start, const Adj& adjacency, std::size_t depth) {
    Walk result;
    std::queue<Id> pending;
    result.distance.emplace(start, 0);
    pending.push(start);
    while (!pending.empty()) {
        const Id current = pending.front();
        pending.pop();
        const auto distance = result.distance.at(current);
        const auto it = adjacency.find(current);
        if (it == adjacency.end()) continue;
        for (const Id next : it->second) {
            if (result.distance.count(next)) continue;
            if (distance == depth) { result.truncated = true; continue; }
            result.distance.emplace(next, distance + 1);
            pending.push(next);
        }
    }
    // A node skipped at the boundary may subsequently have been reached
    // through another path. Only report a frontier that remains unexplored.
    result.truncated = false;
    for (const auto& item : result.distance) {
        const auto it = adjacency.find(item.first);
        if (it == adjacency.end()) continue;
        for (Id next : it->second)
            if (!result.distance.count(next)) result.truncated = true;
    }
    return result;
}
Json shortest_path(Id root, Id target, std::size_t depth, const std::vector<Edge>& edges,
                   bool unavailable) {
    Json path{{"status", "unknown"}, {"edges", Json::array()}};
    if (root == target) {
        path["status"] = "found";
        return path;
    }
    std::map<Id, std::vector<std::size_t>> outgoing;
    for (std::size_t i = 0; i < edges.size(); ++i)
        outgoing[edges[i].caller].push_back(i);
    std::map<Id, std::size_t> predecessor;
    std::set<Id> visited{root};
    std::queue<std::pair<Id, std::size_t>> pending;
    pending.push({root, 0});
    bool truncated = false;
    while (!pending.empty()) {
        const auto current = pending.front();
        pending.pop();
        const auto it = outgoing.find(current.first);
        if (it == outgoing.end()) continue;
        // Edge indices retain report order, including parallel call sites.
        for (std::size_t index : it->second) {
            const Id next = edges[index].callee;
            if (visited.count(next)) continue;
            if (current.second == depth) { truncated = true; continue; }
            visited.insert(next);
            predecessor.emplace(next, index);
            if (next == target) {
                std::vector<std::size_t> reverse_path;
                for (Id node = target; node != root;) {
                    const auto step = predecessor.at(node);
                    reverse_path.push_back(step);
                    node = edges[step].caller;
                }
                for (auto step = reverse_path.rbegin(); step != reverse_path.rend(); ++step)
                    path["edges"].push_back(edges[*step].fact);
                path["status"] = "found";
                return path;
            }
            pending.push({next, current.second + 1});
        }
    }
    if (!unavailable && !truncated) path["status"] = "not-reachable-in-reported-edges";
    return path;
}
}

Json call_graph_query(const Json& report, const Json& request) {
    if (!request.is_object()) throw Error("invalid_call_graph_query", "Expected an object");
    const bool by_symbol = request.contains("symbol");
    const bool by_name = request.contains("function");
    if (by_symbol == by_name || (by_symbol && !natural_id(request.at("symbol"))) ||
        (by_name && (!request.at("function").is_string() || request.at("function").get<std::string>().empty())))
        throw Error("invalid_call_graph_query", "Select exactly one symbol or exact function name");
    const bool has_target = request.contains("targetSymbol");
    if (has_target && !natural_id(request.at("targetSymbol")))
        throw Error("invalid_call_graph_query", "targetSymbol must be a nonnegative integer");
    std::size_t depth = 8;
    if (request.contains("maxDepth")) {
        const auto& value = request.at("maxDepth");
        if (!natural_id(value) || value.get<Id>() > 64)
            throw Error("invalid_call_graph_query", "maxDepth must be an integer from 0 to 64");
        depth = static_cast<std::size_t>(value.get<Id>());
    }
    Json result{{"format", "cx-analyzer-call-graph-query/1"}, {"status", "unknown"},
        {"matches", Json::array()}, {"incoming", Json::array()}, {"outgoing", Json::array()},
        {"unavailableEdges", Json::array()}, {"reachable", Json::array()},
        {"reaching", Json::array()}, {"recursiveComponent", Json::array()},
        {"maxDepth", depth}};
    if (has_target) result["path"] = {{"status", "unknown"}, {"edges", Json::array()}};
    if (!report.is_object() || !report.contains("factsSchema") || report.at("factsSchema") != "cxc.lowir-facts.v1") {
        result["reason"] = "A single cxc.lowir-facts.v1 Program is required";
        return result;
    }
    if (!report.contains("functions") || !report.at("functions").is_array()) {
        result["reason"] = "Function facts are unavailable";
        return result;
    }
    std::map<Id, Json> functions;
    std::set<Id> duplicate_symbols;
    for (const auto& function : report.at("functions")) {
        if (!has_id(function, "symbol")) continue;
        const Id id = function.at("symbol").get<Id>();
        if (!functions.emplace(id, function).second) duplicate_symbols.insert(id);
        if ((by_symbol && id == request.at("symbol").get<Id>()) ||
            (by_name && function.contains("name") && function.at("name") == request.at("function"))) {
            Json match{{"symbol", id}};
            if (function.contains("name")) match["name"] = function.at("name");
            if (function.contains("objectName")) match["objectName"] = function.at("objectName");
            result["matches"].push_back(std::move(match));
        }
    }
    if (result.at("matches").empty()) {
        result["reason"] = "No matching function in this Program";
        return result;
    }
    if (result.at("matches").size() != 1 ||
        duplicate_symbols.count(result.at("matches").at(0).at("symbol").get<Id>())) {
        result["status"] = "ambiguous";
        result["reason"] = "The selector does not identify a unique function";
        return result;
    }
    const Id root = result.at("matches").at(0).at("symbol").get<Id>();
    result["symbol"] = root;
    if (has_target && request.at("targetSymbol").get<Id>() == root)
        result["path"] = {{"status", "found"}, {"edges", Json::array()}};

    const Json* calls = nullptr;
    const Json* effects = nullptr;
    if (report.contains("interproceduralEffects") && report.at("interproceduralEffects").is_object()) {
        const auto& candidate = report.at("interproceduralEffects");
        if (candidate.contains("scope") && candidate.at("scope") == "program-local-direct-definitions" &&
            candidate.contains("identity") && candidate.at("identity") == "lowir-symbol-id") {
            effects = &candidate;
            if (candidate.contains("calls") && candidate.at("calls").is_array()) calls = &candidate.at("calls");
        }
    }
    // Prefer explicit call graph records when present. Effects calls retain
    // call-site identities and unavailable boundaries when graph facts are absent.
    if (report.contains("callGraph")) {
        const auto& graph = report.at("callGraph");
        if (graph.is_object() && graph.contains("edges") && graph.at("edges").is_array()) {
            calls = &graph.at("edges");
            result["edgeSource"] = "callGraph";
        }
    }
    if (!calls) {
        result["status"] = "edges-unavailable";
        result["reason"] = "No supported call-site edge records are available";
        return result;
    }
    if (!result.contains("edgeSource")) result["edgeSource"] = "interproceduralEffects";
    if (effects && effects->contains("functions") && effects->at("functions").is_array()) {
        Json summaries = Json::array();
        for (const auto& row : effects->at("functions"))
            if (has_id(row, "symbol") && row.at("symbol").get<Id>() == root) summaries.push_back(row);
        result["effects"] = std::move(summaries);
    }
    if (effects) {
        Json coverage = Json::object();
        for (const char* key : {"scope", "identity", "bodyCoverageComplete", "allNonlocalCallsHaveBoundary", "unavailableDefinitions"})
            if (effects->contains(key)) coverage[key] = effects->at(key);
        result["effectsCoverage"] = std::move(coverage);
    }
    Adj forward, reverse;
    std::vector<Edge> edges;
    for (const auto& row : *calls) {
        // A call site is identified by its caller and instruction. Never
        // synthesize an instruction or resolve a textual/indirect target.
        if (!has_id(row, "caller") || !has_id(row, "instruction")) {
            result["unavailableEdges"].push_back({{"reason", "missing-call-site-identity"}, {"record", row}});
            continue;
        }
        const Id caller = row.at("caller").get<Id>();
        bool indirect = row.contains("targetKind") && row.at("targetKind") == "indirect";
        if (indirect || !has_id(row, "callee")) {
            result["unavailableEdges"].push_back({{"reason", "unresolved-target"}, {"record", row}});
            if (caller == root) result["outgoing"].push_back(row);
            continue;
        }
        const Id callee = row.at("callee").get<Id>();
        if (!functions.count(caller) || !functions.count(callee) || duplicate_symbols.count(caller) || duplicate_symbols.count(callee)) {
            result["unavailableEdges"].push_back({{"reason", "endpoint-unavailable-or-ambiguous"}, {"record", row}});
            if (caller == root) result["outgoing"].push_back(row);
            if (callee == root) result["incoming"].push_back(row);
            continue;
        }
        edges.push_back({caller, callee, row});
        forward[caller].push_back(callee);
        reverse[callee].push_back(caller);
        if (caller == root) result["outgoing"].push_back(row);
        if (callee == root) result["incoming"].push_back(row);
    }
    if (has_target) {
        const Id target = request.at("targetSymbol").get<Id>();
        if (functions.count(target) && !duplicate_symbols.count(target)) {
            const bool unavailable = !result.at("unavailableEdges").empty() ||
                (effects && effects->contains("bodyCoverageComplete") &&
                 effects->at("bodyCoverageComplete") == false &&
                 result.at("edgeSource") == "interproceduralEffects");
            result["path"] = shortest_path(root, target, depth, edges, unavailable);
        }
    }
    const Walk out = walk(root, forward, depth);
    const Walk in = walk(root, reverse, depth);
    auto append_distances = [&](const Walk& w, const char* key) {
        for (const auto& item : w.distance) {
            if (item.first == root) continue;
            result[key].push_back({{"symbol", item.first}, {"distance", item.second}});
        }
    };
    append_distances(out, "reachable");
    append_distances(in, "reaching");
    result["truncated"] = out.truncated || in.truncated;
    result["recursiveComponentComplete"] = !out.truncated && !in.truncated && result.at("unavailableEdges").empty();
    // Intersection of forward and reverse reachability gives the reported
    // strongly connected component. A singleton requires a self edge.
    std::set<Id> component;
    for (const auto& item : out.distance)
        if (in.distance.count(item.first)) component.insert(item.first);
    bool recursive = component.size() > 1;
    if (!recursive)
        for (const auto& edge : edges)
            if (edge.caller == root && edge.callee == root) recursive = true;
    result["recursive"] = recursive;
    if (recursive) {
        for (Id id : component) result["recursiveComponent"].push_back(id);
    }
    result["status"] = "reported-subset";
    result["scope"] = "single-program-reported-edges";
    return result;
}
}
