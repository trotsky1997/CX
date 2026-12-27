// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include "dispatch_error.hpp"
#include "dispatch_limits.hpp"
#include <expected>

namespace cxrt {
using Task = int (*)(void *, std::uint64_t);

using DispatchResult = std::expected<std::uint64_t, DispatchError>;
DispatchResult dispatch_result(std::uint64_t count, std::int32_t requested,
                               Task action, void *context);

std::uint64_t automatic_jobs(Limits available) noexcept;
std::uint64_t jobs(std::uint64_t count, std::int32_t requested) noexcept;
// Synchronous: every worker is joined before returning. The caller retains
// context for the full call and permits concurrent callback access. A nonempty
// batch with a null action throws std::invalid_argument before launching work.
std::uint64_t dispatch(std::uint64_t count, std::int32_t requested, Task action, void *context);
} // namespace cxrt
