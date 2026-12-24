// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxfmt.hpp"

namespace cx::fmt::detail {

// Formats a bounded subset of Cap'n Proto schema syntax. On unsupported or
// malformed lexical structure, returns the original source with diagnostics.
Result format_capnp_annotations(std::string_view source, const Style& style = {});

} // namespace cx::fmt::detail
