// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "unit.hpp"

namespace cx::test {

// Selection uses a snapshot; caller-thread filter registrations affect only
// subsequent runs. The caller must synchronize concurrent registry access.
// Tests and their factories must synchronize any shared mutable state outside
// their individual fixtures. Live event listeners and global stream capture
// are serial-only; notify_results can replay completed parallel test results.
// Completed records preserve their worker Runner elapsed_ns; the run total
// is the caller-side steady-clock interval through worker joins/aggregation.
class ParallelRunner {
    std::size_t workers_;
public:
    explicit ParallelRunner(std::size_t workers) noexcept : workers_(workers) {}
    [[nodiscard]] RunResult run(const Registry&, const RunOptions& = {}) const;
};

} // namespace cx::test
