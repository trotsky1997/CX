// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <vector>

namespace cx {
inline const std::vector<std::string>& native_selected_runtime_components() {
    static const std::vector<std::string> result={"core","freestanding-errno","freestanding-stdio","freestanding-headers",
        "freestanding-cstdlib","freestanding-output","freestanding-string","freestanding-functional",
        "freestanding-vector","freestanding-platform","freestanding-process","freestanding-memory",
        "freestanding-stdexcept","freestanding-worker","freestanding-system-error","freestanding-fs-paths"};
    return result;
}
inline bool native_selected_runtime_components_match(const std::vector<std::string>& selected) {
    const auto& expected=native_selected_runtime_components();
    if(selected.size()!=expected.size())return false;
    for(std::size_t i=0;i<expected.size();++i)
        if(selected[i]!=expected[i])return false;
    return true;
}
}
