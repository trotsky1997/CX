// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/lock_order_query.hpp>
#include <cx/analyzer/lock_cfg_paths.hpp>
#include <algorithm>
#include <cstdint>
#include <deque>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace cx::analyzer {
namespace {
using Json = nlohmann::json;
constexpr std::size_t record_limit = 4096;

Json field(const Json& obj, const char* key) {
    return obj.is_object() && obj.contains(key) ? obj.at(key) : Json(nullptr);
}
bool natural(const Json& v) {
    return v.is_number_unsigned() ||
        (v.is_number_integer() && v.get<std::int64_t>() >= 0);
}
std::set<std::uint64_t> symbols(const Json& q, const char* key) {
    if (!q.contains(key) || !q.at(key).is_array())
        throw std::invalid_argument(std::string(key) + " must be an array of nonnegative integers");
    std::set<std::uint64_t> out;
    for (const auto& v : q.at(key)) {
        if (!natural(v)) throw std::invalid_argument(std::string(key) + " must contain nonnegative integers");
        if (out.size() >= record_limit) throw std::invalid_argument("Too many explicit lock API symbols");
        out.insert(v.get<std::uint64_t>());
    }
    return out;
}
Json stage_rows(const Json& stage, const char* const* keys) {
    if (stage.is_array()) return stage;
    if (!stage.is_object() || (stage.contains("status") && stage.at("status") != "computed") ||
        (stage.contains("completed") && stage.at("completed") != true)) return Json(nullptr);
    for (auto key = keys; *key; ++key)
        if (stage.contains(*key) && stage.at(*key).is_array()) return stage.at(*key);
    return Json(nullptr);
}
bool single_block(const Json& f) {
    auto cfg = field(f, "feasibleCfg");
    const auto available = [](const Json& value) {
        return value.is_object() && (!value.contains("status") || value.at("status") == "computed") &&
            (!value.contains("completed") || value.at("completed") == true);
    };
    // A structurally single, reachable entry block has no branch to prune.
    // The compiler can still provide raw CFG facts when constant propagation is unavailable.
    if (!available(cfg)) cfg = field(f, "cfg");
    if (!available(cfg)) return false;
    if (cfg.contains("blockIds") && cfg.at("blockIds").is_array())
        return cfg.at("blockIds").size() == 1;
    for (const char* k : {"blockCount", "blocks"})
        if (cfg.contains(k) && natural(cfg.at(k))) return cfg.at(k).get<std::uint64_t>() == 1;
    return false;
}
struct Origin { bool known = false; std::uint64_t id = 0; Json row; };
Origin origin_for(const Json& rows, const Json& edge) {
    Origin result;
    if (!rows.is_array()) return result;
    for (const auto& row : rows) {
        if (!row.is_object() || field(row,"caller") != field(edge,"caller") ||
            field(row,"callee") != field(edge,"callee") ||
            field(row,"instruction") != field(edge,"instruction") || field(row,"ordinal") != 0) continue;
        auto origins = field(row,"origins");
        if (field(row,"unknown") != false || !origins.is_array() || origins.size() != 1) return result;
        const auto& o = origins.at(0);
        if (field(o,"kind") != 1 || !natural(field(o,"id"))) return result;
        result.known = true; result.id = o.at("id").get<std::uint64_t>(); result.row = row;
        return result;
    }
    return result;
}
}

nlohmann::json lock_order_query(const nlohmann::json& report,
                                const nlohmann::json& query) {
    if (!query.is_object()) throw std::invalid_argument("lock order query must be an object");
    const auto acquire = symbols(query, "acquireSymbols");
    const auto release = symbols(query, "releaseSymbols");
    const Json limit = query.value("pathLimit", Json(64));
    if (!natural(limit) || limit.get<std::uint64_t>() == 0 || limit.get<std::uint64_t>() > 256)
        throw std::invalid_argument("Lock query pathLimit must be between 1 and 256");
    const auto path_limit = limit.get<std::size_t>();
    for (auto callee : release) if (acquire.contains(callee))
        throw std::invalid_argument("Acquire and release symbols must be distinct");
    Json out{{"status","unknown"},{"compilerSchema","cxc.lowir-facts.v1"},
             {"orders",Json::array()},{"cycles",Json::array()},{"coverage",Json::array()},
             {"balanceCandidates",Json::array()},
             {"provesDeadlock",false},{"provesRace",false}};
    if (field(report,"factsSchema") != "cxc.lowir-facts.v1" &&
        !(field(report,"factsSchema").is_null() && field(report,"schema") == "cxc.lowir-facts.v1")) return out;
    out["materialId"] = field(report,"materialId");
    const auto graph = field(report,"callGraph");
    const auto edges = field(graph,"edges");
    if (field(report,"ok") == false || !edges.is_array() || !report.contains("functions") || !report.at("functions").is_array()) return out;
    const char* origin_keys[] = {"arguments", "rows", nullptr};
    const Json all_origins = stage_rows(field(report, "callArgumentOrigins"), origin_keys);

    struct Held { std::uint64_t symbol; Json instruction; Json line; Json caller; };
    std::vector<Json> candidates;
    // Deduplicate evidence across paths while retaining distinct prior instructions.
    using BalanceKey = std::tuple<std::uint64_t, std::uint64_t, std::uint64_t,
                                  bool, std::uint64_t>;
    std::set<BalanceKey> balance_seen;
    bool any = false, partial = field(report,"complete") == false, truncated = false;
    auto balance_candidate = [&](const char* classification, std::uint64_t caller,
                                 const Json& name, std::uint64_t symbol,
                                 std::uint64_t instruction, const Json& line,
                                 const Held* prior) {
        const BalanceKey key{caller, symbol, instruction, prior != nullptr,
                             prior ? prior->instruction.get<std::uint64_t>() : 0};
        if (balance_seen.contains(key)) return;
        if (balance_seen.size() >= record_limit) { truncated = true; return; }
        balance_seen.insert(key);
        out["balanceCandidates"].push_back({
            {"classification", classification}, {"caller", caller}, {"function", name},
            {"symbol", symbol}, {"instruction", instruction}, {"line", line},
            {"priorInstruction", prior ? prior->instruction : Json(nullptr)},
            {"priorLine", prior ? prior->line : Json(nullptr)}
        });
    };
    for (const auto& fn : report.at("functions")) {
        if (!fn.is_object() || !natural(field(fn,"symbol"))) continue;
        const auto fsym = field(fn,"symbol");
        Json cov{{"function",field(fn,"name")},{"symbol",fsym},{"status","excluded"}};
        std::multimap<std::uint64_t, const Json*> calls;
        bool has_lock = false, missing_id = false;
        for (const auto& edge : edges) {
            if (!edge.is_object() || field(edge,"caller") != fsym) continue;
            const auto callee = field(edge,"callee");
            if (natural(callee) && (acquire.contains(callee.get<std::uint64_t>()) ||
                                    release.contains(callee.get<std::uint64_t>()))) has_lock = true;
            const auto instruction = field(edge,"instruction");
            if (natural(instruction)) calls.emplace(instruction.get<std::uint64_t>(), &edge);
            else missing_id = true;
        }
        auto paths = enumerate_lock_cfg_paths(fn, path_limit);
        if (!paths.available) {
            if (!single_block(fn)) {
                if (has_lock) partial = true;
                cov["reason"] = paths.reason;
                out["coverage"].push_back(std::move(cov));
                continue;
            }
            paths.paths.emplace_back();
            for (auto it = calls.begin(); it != calls.end(); it = calls.upper_bound(it->first))
                paths.paths.back().push_back(it->first);
        }
        any = true;
        cov["paths"] = paths.paths.size();
        if (!paths.reason.empty() && paths.available) cov["reason"] = paths.reason;
        const char* keys[] = {"arguments", "rows", nullptr};
        const Json legacy_origins = all_origins.is_null() ? stage_rows(field(fn,"callArgumentOrigins"), keys) : Json(nullptr);
        const Json& origins = all_origins.is_null() ? legacy_origins : all_origins;
        const auto function_name = field(fn,"name");
        bool function_partial = paths.partial || missing_id;
        if (paths.reason == "path_limit" || paths.reason == "depth_limit") truncated = true;
        for (const auto& path : paths.paths) {
            std::vector<Held> held;
            // An opaque boundary may have acquired any lock. Absence from held
            // is then insufficient evidence for an unmatched release.
            bool balance_known = !missing_id;
            for (const auto instruction : path) {
                const auto [first,last] = calls.equal_range(instruction);
                if (first == last) continue;
                if (std::next(first) != last) {
                    function_partial = true;
                    held.clear();
                    balance_known = false;
                    continue;
                }
                const auto& edge = *first->second;
                const auto callee = field(edge,"callee");
                const auto target_kind = field(edge,"targetKind");
                const bool direct = target_kind == 0 || target_kind == 2 || target_kind == "direct" ||
                    target_kind == "defined-function" || target_kind == "external-function";
                const bool lock_call = natural(callee) &&
                    (acquire.count(callee.get<std::uint64_t>()) || release.count(callee.get<std::uint64_t>()));
                if (!direct || !lock_call) {
                    if (!held.empty()) { function_partial = true; held.clear(); }
                    balance_known = false;
                    continue;
                }
                const auto origin = origin_for(origins, edge);
                if (!origin.known) {
                    function_partial = true;
                    held.clear();
                    balance_known = false;
                    continue;
                }
                const bool is_acquire = acquire.count(callee.get<std::uint64_t>()) != 0;
                const auto inst = field(edge,"instruction");
                const auto line = field(origin.row,"line");
                if (is_acquire) {
                    const auto same = std::find_if(held.rbegin(), held.rend(),
                        [&](const Held& h) { return h.symbol == origin.id; });
                    if (same != held.rend())
                        balance_candidate("candidate-repeat-acquisition", fsym.get<std::uint64_t>(),
                                          function_name, origin.id, instruction, line, &*same);
                    for (const auto& prior : held) {
                        if (prior.symbol == origin.id) continue;
                        if (candidates.size() >= record_limit) { truncated = true; break; }
                        candidates.push_back(Json{{"fromSymbol",prior.symbol},{"toSymbol",origin.id},
                            {"caller",fsym},{"function",function_name},
                            {"fromInstruction",prior.instruction},{"toInstruction",inst},
                            {"line",line},{"fromLine",prior.line}});
                    }
                    if (held.size() >= record_limit) {
                        truncated = function_partial = true;
                        held.clear();
                        balance_known = false;
                    } else held.push_back({origin.id,inst,line,fsym});
                } else {
                    auto it = std::find_if(held.rbegin(),held.rend(),[&](const Held& h){return h.symbol==origin.id;});
                    if (it != held.rend()) held.erase(std::prev(it.base()));
                    else {
                        if (balance_known)
                            balance_candidate("candidate-release-without-observed-acquisition",
                                              fsym.get<std::uint64_t>(), function_name, origin.id,
                                              instruction, line, nullptr);
                        function_partial = true;
                    }
                }
            }
        }
        cov["status"] = function_partial ? "partial" : "computed";
        if (function_partial) partial = true;
        out["coverage"].push_back(std::move(cov));
    }
    // Deduplicate repeated observations while preserving first report layout order.
    Json unique = Json::array();
    for (const auto& row : candidates) {
        bool found = false;
        for (const auto& prior : unique)
            if (field(prior,"fromSymbol")==field(row,"fromSymbol") && field(prior,"toSymbol")==field(row,"toSymbol")) { found=true; break; }
        if (!found) unique.push_back(row);
    }
    // Recover one actual directed cycle per canonical minimum lock identity.
    // Each reported edge carries the concrete compiler call observations.
    std::map<std::uint64_t, std::vector<std::size_t>> adjacency;
    for (std::size_t i = 0; i < unique.size(); ++i)
        adjacency[unique[i].at("fromSymbol").get<std::uint64_t>()].push_back(i);
    for (const auto& [start, outgoing] : adjacency) {
        if (out.at("cycles").size() >= 256) { truncated = true; break; }
        std::deque<std::uint64_t> pending{start};
        std::map<std::uint64_t, std::size_t> incoming;
        std::set<std::uint64_t> visited{start};
        bool found = false;
        while (!pending.empty() && !found) {
            auto current = pending.front();
            pending.pop_front();
            const auto next_edges = adjacency.find(current);
            if (next_edges == adjacency.end()) continue;
            for (const auto index : next_edges->second) {
                const auto next = unique[index].at("toSymbol").get<std::uint64_t>();
                if (next == start && current != start) {
                    std::vector<std::size_t> path{index};
                    for (auto node = current; node != start;) {
                        const auto previous = incoming.at(node);
                        path.push_back(previous);
                        node = unique[previous].at("fromSymbol").get<std::uint64_t>();
                    }
                    std::reverse(path.begin(), path.end());
                    Json locks = Json::array({start}), evidence = Json::array();
                    for (auto edge_index : path) {
                        evidence.push_back(unique[edge_index]);
                        locks.push_back(unique[edge_index].at("toSymbol"));
                    }
                    out["cycles"].push_back({{"locks", std::move(locks)}, {"edges", std::move(evidence)},
                                             {"classification", "candidate-lock-order-cycle"}});
                    found = true;
                    break;
                }
                if (next < start || !visited.insert(next).second) continue;
                incoming.emplace(next, index);
                pending.push_back(next);
            }
        }
    }
    out["orders"] = std::move(unique);
    out["truncated"] = truncated;
    out["status"] = !any ? "unknown" : (partial || truncated) ? "partial" : "reported-subset";
    return out;
}
}
