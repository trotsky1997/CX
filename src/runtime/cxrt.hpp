// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include "dispatch_error.hpp"
#include "dispatch_limits.hpp"
// DispatchResult is the actual nonvoid selected expected type. Choose
// the existing explicit Native Linux x64 freestanding profile, never
// infer a toolchain route from header availability.
#if defined(__CPPGM__) && defined(__linux__) && defined(__x86_64__) && \
    defined(__STDC_HOSTED__) && __STDC_HOSTED__ == 0
#if defined(CXRT_HOSTED_MAINTENANCE)
#error "Conflicting CX Native and Hosted maintenance profiles"
#endif
#include <cx/native_expected_primary.hpp>
#elif defined(__STDC_HOSTED__) && __STDC_HOSTED__ == 1
// Existing Hosted maintenance build and its hosted consumers/tests keep
// the standard public expected header, not a Native fallback.
#include <expected>
#else
#error "CX dispatch result requires selected Native Linux x64 freestanding or Hosted standard headers"
#endif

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
