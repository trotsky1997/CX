// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <cx/json_profile.hpp>

namespace cx::analyzer {

// Enumerates instruction-ID prefixes along paths from a computed LowIR CFG's
// entry to a terminal block. A cycle contributes its acyclic prefix and marks
// the result partial. Enumeration stops after pathLimit records.
struct lock_cfg_paths_result {
    std::vector<std::vector<std::uint64_t>> paths;
    bool available = false;
    bool partial = false;
    std::string reason;
    std::size_t path_limit = 0;
};

lock_cfg_paths_result enumerate_lock_cfg_paths(
    const nlohmann::json& function, std::size_t pathLimit);

} // namespace cx::analyzer
