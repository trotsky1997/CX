// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>

namespace cx::cli {
// Handlers that construct Project from an explicit directory. Keep this
// order for cx-cli/2. Dispatch also rejects standalone source run/check.
inline constexpr const char* manifest_path_handlers[] = {
    "config", "metadata", "plan", "build", "run", "check", "test",
    "lock", "sync", "add", "remove", "tree", "update", "why"
};
inline bool manifest_path_supported(const std::string& handler) {
    for (const char* name : manifest_path_handlers)
        if (handler == name) return true;
    return false;
}
} // namespace cx::cli
