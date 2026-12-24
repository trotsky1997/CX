// SPDX-License-Identifier: Apache-2.0
#include "lock_cfg_paths.hpp"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <unordered_map>
#include <utility>

namespace cx::analyzer {
namespace {

bool read_index(const nlohmann::json& value, std::size_t& out) {
    if (!value.is_number_unsigned() && !value.is_number_integer()) return false;
    if (!value.is_number_unsigned() && value.get<std::int64_t>() < 0) return false;
    const auto n = value.get<std::uint64_t>();
    if (n > static_cast<std::uint64_t>((std::numeric_limits<std::size_t>::max)())) return false;
    out = static_cast<std::size_t>(n);
    return true;
}

bool read_id(const nlohmann::json& value, std::uint64_t& out) {
    if (!value.is_number_unsigned() && !value.is_number_integer()) return false;
    if (!value.is_number_unsigned() && value.get<std::int64_t>() < 0) return false;
    out = value.get<std::uint64_t>();
    return true;
}

lock_cfg_paths_result unavailable(std::size_t limit, const char* why) {
    lock_cfg_paths_result result;
    result.path_limit = limit;
    result.reason = why;
    return result;
}

} // namespace

lock_cfg_paths_result enumerate_lock_cfg_paths(const nlohmann::json& function,
                                                std::size_t pathLimit) {
    if (!function.is_object() || !function.contains("cfg") || !function["cfg"].is_object())
        return unavailable(pathLimit, "missing_cfg");
    const auto& cfg = function["cfg"];
    if (!cfg.contains("status") || cfg["status"] != "computed" ||
        !cfg.contains("completed") || cfg["completed"] != true)
        return unavailable(pathLimit, "cfg_unavailable");

    if (!cfg.contains("entry") || !cfg.contains("blockIds") ||
        !cfg.contains("predecessorOffsets") || !cfg.contains("predecessors") ||
        !cfg.contains("reachable"))
        return unavailable(pathLimit, "malformed_cfg");

    std::size_t entry = 0;
    if (!read_index(cfg["entry"], entry) || !cfg["blockIds"].is_array() ||
        !cfg["predecessorOffsets"].is_array() || !cfg["predecessors"].is_array() ||
        !cfg["reachable"].is_array())
        return unavailable(pathLimit, "malformed_cfg");

    const std::size_t count = cfg["blockIds"].size();
    if (count > 4096) return unavailable(pathLimit, "block_limit");
    if (count == 0 || entry >= count || cfg["predecessorOffsets"].size() != count + 1 ||
        cfg["reachable"].size() != count)
        return unavailable(pathLimit, "malformed_cfg");

    std::vector<std::uint64_t> blockIds(count);
    std::vector<std::size_t> offsets(count + 1), predecessors;
    std::vector<bool> reachable(count);
    for (std::size_t i = 0; i < count; ++i) {
        if (!read_id(cfg["blockIds"][i], blockIds[i]))
            return unavailable(pathLimit, "malformed_cfg");
        const auto& flag = cfg["reachable"][i];
        if (!(flag.is_number_integer() || flag.is_number_unsigned()) ||
            (flag != 0 && flag != 1))
            return unavailable(pathLimit, "malformed_cfg");
        reachable[i] = flag == 1;
    }
    std::map<std::uint64_t, std::size_t> dense;
    for (std::size_t i = 0; i < count; ++i)
        if (!dense.emplace(blockIds[i], i).second) return unavailable(pathLimit, "malformed_cfg");
    for (std::size_t i = 0; i <= count; ++i) {
        if (!read_index(cfg["predecessorOffsets"][i], offsets[i]) ||
            offsets[i] > cfg["predecessors"].size() ||
            (i != 0 && offsets[i] < offsets[i - 1]))
            return unavailable(pathLimit, "malformed_cfg");
    }
    if (offsets.front() != 0 || offsets.back() != cfg["predecessors"].size())
        return unavailable(pathLimit, "malformed_cfg");
    predecessors.resize(cfg["predecessors"].size());
    for (std::size_t i = 0; i < predecessors.size(); ++i) {
        if (!read_index(cfg["predecessors"][i], predecessors[i]) || predecessors[i] >= count)
            return unavailable(pathLimit, "malformed_cfg");
    }
    if (!reachable[entry]) return unavailable(pathLimit, "entry_unreachable");

    if (!function.contains("blockSchedule") || !function["blockSchedule"].is_array())
        return unavailable(pathLimit, "malformed_schedule");
    std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> instructions;
    for (const auto& block : function["blockSchedule"]) {
        if (!block.is_object() || !block.contains("block") || !block.contains("batches") ||
            !block["batches"].is_array())
            return unavailable(pathLimit, "malformed_schedule");
        std::uint64_t originalBlock = 0;
        if (!read_id(block["block"], originalBlock) || instructions.find(originalBlock) != instructions.end())
            return unavailable(pathLimit, "malformed_schedule");
        auto& ids = instructions[originalBlock];
        for (const auto& batch : block["batches"]) {
            if (!batch.is_object() || !batch.contains("barrier") ||
                !batch["barrier"].is_boolean() || !batch.contains("instructions") ||
                !batch["instructions"].is_array())
                return unavailable(pathLimit, "malformed_schedule");
            for (const auto& instruction : batch["instructions"]) {
                std::uint64_t id = 0;
                if (!read_id(instruction, id)) return unavailable(pathLimit, "malformed_schedule");
                ids.push_back(id);
            }
        }
    }

    std::vector<std::vector<std::size_t>> successors(count);
    const auto feasible = function.find("feasibleCfg");
    if (feasible != function.end() && feasible->is_object() &&
        feasible->value("status", std::string{}) == "computed" &&
        feasible->value("completed", false) && feasible->contains("edges") &&
        (*feasible)["edges"].is_array() && feasible->contains("blockIds") &&
        (*feasible)["blockIds"] == cfg["blockIds"] && feasible->contains("reachable") &&
        (*feasible)["reachable"].is_array() && (*feasible)["reachable"].size() == count) {
        for (std::size_t i = 0; i < count; ++i) {
            const auto& flag = (*feasible)["reachable"][i];
            if (flag != 0 && flag != 1) return unavailable(pathLimit, "malformed_feasible_cfg");
            reachable[i] = flag == 1;
        }
        for (const auto& edge : (*feasible)["edges"]) {
            std::uint64_t from = 0, to = 0;
            if (!edge.is_object() || !edge.contains("from") || !edge.contains("to") ||
                !edge.contains("eliminated") || !edge["eliminated"].is_boolean() ||
                !read_id(edge["from"], from) || !read_id(edge["to"], to) ||
                !dense.contains(from) || !dense.contains(to))
                return unavailable(pathLimit, "malformed_feasible_cfg");
            const auto source = dense.at(from), target = dense.at(to);
            if (edge["eliminated"] == false && reachable[source] && reachable[target])
                successors[source].push_back(target);
        }
    } else {
        for (std::size_t target = 0; target < count; ++target) {
            if (!reachable[target]) continue;
            for (std::size_t p = offsets[target]; p < offsets[target + 1]; ++p) {
                const auto source = predecessors[p];
                if (reachable[source]) successors[source].push_back(target);
            }
        }
    }
    if (!reachable[entry]) return unavailable(pathLimit, "entry_unreachable");
    for (std::size_t i = 0; i < count; ++i) {
        if (reachable[i] && instructions.find(blockIds[i]) == instructions.end())
            return unavailable(pathLimit, "malformed_schedule");
    }

    lock_cfg_paths_result result;
    result.available = true;
    result.path_limit = pathLimit;
    if (pathLimit == 0) {
        result.partial = true;
        result.reason = "path_limit";
        return result;
    }

    std::vector<bool> active(count, false);
    std::vector<std::uint64_t> prefix;
    bool stoppedAtLimit = false;
    const auto emit = [&]() {
        if (result.paths.size() == pathLimit) {
            stoppedAtLimit = true;
            return;
        }
        result.paths.push_back(prefix);
    };
    std::function<void(std::size_t, std::size_t)> visit = [&](std::size_t node, std::size_t depth) {
        if (stoppedAtLimit) return;
        const auto oldSize = prefix.size();
        const auto& blockInstructions = instructions.at(blockIds[node]);
        prefix.insert(prefix.end(), blockInstructions.begin(), blockInstructions.end());
        active[node] = true;
        if (depth >= 256) {
            result.partial = true;
            if (result.reason.empty()) result.reason = "depth_limit";
            emit();
        } else if (successors[node].empty()) {
            emit();
        } else {
            for (const auto next : successors[node]) {
                if (active[next]) {
                    result.partial = true;
                    if (result.reason.empty()) result.reason = "cycle";
                    emit();
                } else visit(next, depth + 1);
                if (stoppedAtLimit) break;
            }
        }
        active[node] = false;
        prefix.resize(oldSize);
    };
    visit(entry, 0);
    if (stoppedAtLimit) {
        result.partial = true;
        result.reason = "path_limit";
    }
    return result;
}

} // namespace cx::analyzer
