// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

namespace cxrt {
using Task = int (*)(void *, std::uint64_t);
struct Limits {
    std::uint64_t processors;
    std::uint64_t memory;
    std::uint64_t quota;
    std::uint64_t period;
};

std::uint64_t automatic_jobs(Limits available) noexcept;
std::uint64_t jobs(std::uint64_t count, std::int32_t requested) noexcept;
std::uint64_t dispatch(std::uint64_t count, std::int32_t requested, Task action, void *context);
} // namespace cxrt
