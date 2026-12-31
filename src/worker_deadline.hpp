// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "service_clock.hpp"
#include <utility>

namespace cx::api {
// Compare elapsed time rather than adding an arbitrary budget to the
// starting tick. Zero and negative values preserve unlimited execution.
template<services::MonotonicClock Clock>
[[nodiscard]] std::expected<bool, services::ClockError>
worker_deadline_reached(Clock &clock, std::chrono::steady_clock::time_point start,
                        std::chrono::milliseconds budget) {
    if (budget <= std::chrono::milliseconds::zero())
        return false;
    auto now = clock.monotonic_now();
    if (!now)
        return std::unexpected(std::move(now.error()));
    auto elapsed = services::elapsed(start, *now);
    if (!elapsed)
        return std::unexpected(std::move(elapsed.error()));
    return std::chrono::duration_cast<std::chrono::milliseconds>(*elapsed) >= budget;
}
} // namespace cx::api
