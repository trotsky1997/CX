// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include "../../support/cx/core/result.hpp"

namespace cxrt {
using Task = int (*)(void *, std::uint64_t);
struct Limits {
    std::uint64_t processors;
    std::uint64_t memory;
    std::uint64_t quota;
    std::uint64_t period;
};

enum class DispatchFailure : std::uint8_t { invalid_action, callback_failed };
struct DispatchError {
    DispatchFailure kind;
    std::uint64_t index;
};
using DispatchResult = cx::Result<std::uint64_t, DispatchError>;
DispatchResult dispatch_result(std::uint64_t count, std::int32_t requested,
                               Task action, void *context);

std::uint64_t automatic_jobs(Limits available) noexcept;
std::uint64_t jobs(std::uint64_t count, std::int32_t requested) noexcept;
// Synchronous: every worker is joined before returning. The caller retains
// context for the full call and permits concurrent callback access. A nonempty
// batch with a null action throws std::invalid_argument before launching work.
std::uint64_t dispatch(std::uint64_t count, std::int32_t requested, Task action, void *context);
} // namespace cxrt
