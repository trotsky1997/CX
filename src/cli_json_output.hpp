// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_boolean_value.hpp"
#include <string>
#include <vector>

namespace cx::cli {
struct JsonOutput {
    bool enabled = false;
    bool invalid = false;
};
inline JsonOutput json_output(const std::vector<std::string>& args) {
    JsonOutput result;
    for (auto it = args.begin() + 1; it != args.end() && *it != "--"; ++it) {
        if (*it == "--json")
            result.enabled = true;
        else if (it->starts_with("--json=")) {
            if (!boolean_value(std::string_view(it->data(),it->size()).substr(7), result.enabled))
                result.invalid = true;
        }
    }
    // An invalid output request still needs a machine-readable argument error.
    if (result.invalid)
        result.enabled = true;
    return result;
}
} // namespace cx::cli
