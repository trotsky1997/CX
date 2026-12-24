// SPDX-License-Identifier: Apache-2.0
#include "cx/analyzer/lock_cfg_paths.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

using cx::analyzer::enumerate_lock_cfg_paths;
using nlohmann::json;

namespace {
json block(std::uint64_t id, std::vector<std::uint64_t> instructions) {
    json ids = json::array();
    for (const auto value : instructions) ids.push_back(value);
    return {{"block", id}, {"batches", json::array({{{"barrier", false}, {"instructions", ids}}})}};
}
json function(json blocks, json offsets, json predecessors, json reachable, json schedule,
              std::size_t entry = 0) {
    return {{"cfg", {{"status", "computed"}, {"completed", true}, {"entry", entry},
                      {"blockIds", blocks}, {"predecessorOffsets", offsets},
                      {"predecessors", predecessors}, {"reachable", reachable}}},
            {"blockSchedule", schedule}};
}
}

int main() {
    // Split then join: retain both branch paths and their stable CSR order.
    auto splitJoin = function({10, 40, 90, 120}, {0, 0, 1, 2, 4}, {0, 0, 1, 2},
                              {1, 1, 1, 1},
                              json::array({block(10, {1}), block(40, {2}), block(90, {3}), block(120, {4})}));
    auto split = enumerate_lock_cfg_paths(splitJoin, 8);
    assert(split.available && !split.partial);
    assert((split.paths == std::vector<std::vector<std::uint64_t>>{{1, 2, 4}, {1, 3, 4}}));

    // Unreachable blocks are ignored; a back edge records the cycle prefix.
    auto loop = function({7, 20, 55}, {0, 1, 2, 3}, {1, 0, 1}, {1, 1, 0},
                         json::array({block(7, {11}), block(20, {22}), block(55, {99})}));
    auto cycle = enumerate_lock_cfg_paths(loop, 5);
    assert(cycle.available && cycle.partial && cycle.reason == "cycle");
    assert((cycle.paths == std::vector<std::vector<std::uint64_t>>{{11, 22}}));

    // A reachable scheduled block must have a valid schedule entry.
    auto malformed = splitJoin;
    malformed["blockSchedule"][1]["batches"][0]["instructions"] = "bad";
    auto bad = enumerate_lock_cfg_paths(malformed, 4);
    assert(!bad.available && bad.reason == "malformed_schedule" && bad.paths.empty());

    auto feasible = splitJoin;
    feasible["feasibleCfg"] = {{"status","computed"},{"completed",true},
        {"blockIds",{10,40,90,120}},{"reachable",{1,1,0,1}},
        {"edges",json::array({{{"from",10},{"to",40},{"eliminated",false}},
            {{"from",10},{"to",90},{"eliminated",true}},
            {{"from",40},{"to",120},{"eliminated",false}},
            {{"from",90},{"to",120},{"eliminated",false}}})}};
    auto pruned = enumerate_lock_cfg_paths(feasible, 8);
    assert(pruned.available && !pruned.partial);
    assert((pruned.paths == std::vector<std::vector<std::uint64_t>>{{1,2,4}}));

    auto bounded = enumerate_lock_cfg_paths(splitJoin, 1);
    assert(bounded.available && bounded.partial && bounded.reason == "path_limit");
    assert(bounded.paths.size() == 1);
}
