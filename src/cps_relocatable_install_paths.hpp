// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_values.hpp"

namespace cx::cps {

// Convert an installed path to a CPS @prefix@ spelling. The path must be
// lexically contained by prefix; no filesystem access is performed.
Result<string> prefix_relative_path(const Path& prefix, const Path& installed,
                                   const Path& source = {});

// Convert path-valued entries in an existing Usage to @prefix@ spellings.
// Relative entries are kept relative. Absolute entries outside prefix fail.
Result<Usage> relocatable_usage(const Path& prefix, const Usage& usage,
                                const Path& source = {});

} // namespace cx::cps
