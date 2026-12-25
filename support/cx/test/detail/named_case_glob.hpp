// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <string_view>

namespace cx::test::detail {

inline bool named_case_glob_matches(std::string_view pattern, std::string_view value) noexcept {
    std::size_t p = 0, v = 0;
    std::size_t star = std::string_view::npos, retry = 0;
    while (v < value.size()) {
        // A star always selects a wildcard, even if the value byte is '*'.
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            retry = v;
        } else if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == value[v])) {
            ++p;
            ++v;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            v = ++retry;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

} // namespace cx::test::detail
