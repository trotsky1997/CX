// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"

namespace cx::analyzer {
// Returns an owning projection of explicitly reported top-level unwind calls.
// Selectors are caller, callee, instruction and boundary.
Json unwind_call_query(const Json& report, const Json& query);
} // namespace cx::analyzer
