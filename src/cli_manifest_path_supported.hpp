// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>

namespace cx::cli {
inline bool manifest_path_supported(const std::string& handler) {
    // Opt in to handlers that construct Project from the explicit directory.
    // Project run/check/test are explicit; standalone source run/check is rejected
    // by dispatch instead of silently changing its meaning.
    return handler == "config" || handler == "metadata" || handler == "plan" || handler == "build" ||
           handler == "run" || handler == "check" || handler == "test" || handler == "lock" || handler == "sync" ||
           handler == "add" || handler == "remove" || handler == "tree" || handler == "update" || handler == "why";
}
} // namespace cx::cli
