// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_paths.hpp"

namespace cx::cli {
inline std::string owned_group_usage(const std::string& group) {
    return group_usage(std::string_view(group.data(),group.size()));
}
} // namespace cx::cli
