// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"
#include <cstddef>

namespace cx::analyzer {

// Executes a bounded, material-local owning query for explicit CXC
// template/concept constraintContext and overload resolution facts within one
// compiler report. Filters by report entity/type and source range, preserves
// reported parameters and statuses, and never infers satisfiability beyond
// what the report explicitly provides.
Json constraint_query(
    const Json& report,
    const Json& request = Json::object(),
    std::size_t max_records = Limits{}.records);

} // namespace cx::analyzer
