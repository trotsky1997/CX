// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "unit.hpp"

namespace cx::test {

// The registry must remain unchanged until run returns. Tests and their factories
// must synchronize any shared mutable state outside their individual fixtures.
class ParallelRunner {
    std::size_t workers_;
public:
    explicit ParallelRunner(std::size_t workers) noexcept : workers_(workers) {}
    [[nodiscard]] RunResult run(const Registry&, const RunOptions& = {}) const;
};

} // namespace cx::test
