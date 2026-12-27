// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_paths.hpp"

namespace cx::cli {
inline std::vector<std::string> cli_manifest_command_path(const std::string& name) {
    return canonical_path(std::string_view(name.data(),name.size()));
}
inline std::string cli_manifest_version_text(std::string_view version) {
    return version.empty()?std::string{}:std::string(version.data(),version.size());
}
} // namespace cx::cli
