// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_token_routes.hpp"
#include <string>

namespace cx::cli {
// Actual command-discovery predicate receives the owned vector element.
inline bool json_argument(const std::string& arg) {
    return token_output_flag(arg.data(),arg.size());
}
} // namespace cx::cli
