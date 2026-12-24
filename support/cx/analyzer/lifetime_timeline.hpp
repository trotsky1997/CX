// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "context.hpp"

namespace cx::analyzer {

// Query a CXC LowIR facts report without modifying it. Selectors are exact
// report-local identities. "function" accepts a reported name or symbol.
// Optional "slot" and "temp" selectors match fields on the event itself.
// Events retain their original payload and location. Array order is preserved
// within each reported flow. No chronological ordering between flows is implied.
Json lifetime_timeline_query(const Json& report, const Json& query);

} // namespace cx::analyzer
