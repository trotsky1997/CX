// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_token_routes.hpp"
#include <string_view>

namespace cx::cli {
inline bool boolean_value(std::string_view text, bool &value) {
    const int parsed=token_boolean(text.data(),text.size());
    if (parsed<0) return false;
    value=parsed!=0;
    return true;
}
} // namespace cx::cli
