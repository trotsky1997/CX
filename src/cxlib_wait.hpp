// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <algorithm>

namespace cx {
// The condition-variable profile predates latch/barrier. Verify older pins
// unchanged. A partial newer profile must fail even when only one file remains.
inline constexpr const char *cxlib_wait_headers[] = {
    "cx/condition_state.hpp", "cx/condition_variable.hpp", "cxlib/condition_variable"};

inline constexpr const char *cxlib_coordination_headers[] = {
    "cx/latch.hpp", "cx/barrier.hpp", "cxlib/latch", "cxlib/barrier"};

inline bool require_wait_headers(Strings &components, const Path &root, const Json &files,
                                 const string &include) {
    auto installed = [&](auto part) {
        const auto name = include + part;
        return files.contains(name) || fs::exists(fs::symlink_status(root / path(name)));
    };
    const bool coordination = std::ranges::any_of(cxlib_coordination_headers, installed);
    if (!coordination && !std::ranges::any_of(cxlib_wait_headers, installed))
        return false;
    // The barrier implementation uses the condition-variable ABI.
    for (auto part : cxlib_wait_headers)
        components.push_back(include + part);
    if (coordination)
        for (auto part : cxlib_coordination_headers)
            components.push_back(include + part);
    return true;
}
} // namespace cx
