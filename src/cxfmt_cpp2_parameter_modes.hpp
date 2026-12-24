// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {

struct Cpp2ParameterModesResult {
    // True when the complete declaration was recognized and is safe to format.
    bool supported = false;
    // True when edits contain at least one change.
    bool changed = false;
    std::vector<Edit> edits;
};

// Plans edits for a supported single-line Cpp2 function declaration whose
// parameters use in, inout, out, move, copy, or forward modes. Unsupported or
// protected declarations return supported=false and no edits.
Cpp2ParameterModesResult plan_cpp2_parameter_modes(
    std::string_view source, const Style& style = {});

} // namespace cx::fmt::detail
