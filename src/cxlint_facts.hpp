#pragma once

#include "cx.hpp"

#include <string>
#include <vector>

namespace cx::lint {

// Convert a cx check summary into stable lint finding records. The input is
// read-only; findings retain the original diagnostic and do not include edits.
Json compiler_findings(const Json& check_report);
std::vector<std::string> compiler_rule_ids();

} // namespace cx::lint
