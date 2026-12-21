// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <algorithm>

namespace cx {
// Older pinned targets have no condition-variable API. If the compiler or
// either inventory supplies any part, all three files must be verified together.
inline constexpr const char *cxlib_wait_headers[] = {
    "cx/condition_state.hpp", "cx/condition_variable.hpp", "cxlib/condition_variable"};

inline bool require_wait_headers(Strings &components, const Path &root, const Json &files,
                                 const string &include) {
    if (!std::ranges::any_of(cxlib_wait_headers, [&](auto part) {
            auto name = include + part;
            return files.contains(name) || fs::exists(fs::symlink_status(root / path(name)));
        }))
        return false;
    for (auto part : cxlib_wait_headers)
        components.push_back(include + part);
    return true;
}
} // namespace cx
