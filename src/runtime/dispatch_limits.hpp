// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

namespace cxrt {
struct Limits {
    std::uint64_t processors;
    std::uint64_t memory;
    std::uint64_t quota;
    std::uint64_t period;
};
} // namespace cxrt
