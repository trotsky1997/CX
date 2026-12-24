// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/test/unit.hpp>
#include <string>

namespace cx::test {

// Serialize results in input order as TAP version 13. Registration issues,
// run errors and cancellation produce additional failing test points.
// Each invocation has its own test point, including repeated invocations.
[[nodiscard]] std::string format_tap_report(const RunResult& result);

} // namespace cx::test
