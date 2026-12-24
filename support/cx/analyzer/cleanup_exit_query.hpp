// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"

namespace cx::analyzer {
// Returns an owning projection of explicitly reported native cleanup exits.
// Selectors are function, symbol, handler, origin, exit and block.
Json cleanup_exit_query(const Json& report, const Json& query);
} // namespace cx::analyzer
