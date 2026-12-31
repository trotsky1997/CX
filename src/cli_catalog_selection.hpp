// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <string_view>

namespace cx::cli {
// A declaration catalog retains the requested command/group after the
// caller's view goes away. Copy exactly its counted bytes once; default
// empty views may have no storage and must not be dereferenced.
inline std::string catalog_selection_copy(std::string_view text) {
    return text.empty()?std::string{}:std::string(text.data(),text.size());
}
}
