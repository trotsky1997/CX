// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_token_routes.hpp"
#include <string>

namespace cx::cli {
inline bool is_group_command(const std::string& command) {
    return token_is_group(command.data(),command.size());
}
inline bool is_primary_command(const std::string& command) {
    return token_is_primary(command.data(),command.size());
}
} // namespace cx::cli
