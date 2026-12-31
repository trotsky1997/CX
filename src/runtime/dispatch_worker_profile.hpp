// SPDX-License-Identifier: Apache-2.0
#pragma once
// Explicit compiler/target profile required. Never probe for an ambient
// thread header or silently fall back after selected Native launch errors.
#if defined(__CPPGM__) && defined(__linux__) && defined(__x86_64__) && \
    defined(__STDC_HOSTED__) && __STDC_HOSTED__ == 0
#if defined(CXRT_HOSTED_MAINTENANCE)
#error "Conflicting CX Native and Hosted maintenance profiles"
#endif
#define CXRT_NATIVE_WORKERS 1
#include "dispatch_workers.hpp"
#elif defined(CXRT_HOSTED_MAINTENANCE) && CXRT_HOSTED_MAINTENANCE == 1 && \
      defined(__STDC_HOSTED__) && __STDC_HOSTED__ == 1
#define CXRT_NATIVE_WORKERS 0
// This is the explicit hosted CMake maintenance seed, never a Native
// runtime fallback. No new platform support claim is attached to it.
#include <thread>
#include <vector>
#else
#error "CX dispatch requires the selected Native Linux x64 freestanding worker profile or explicit Hosted maintenance"
#endif

namespace cxrt::detail {
static inline unsigned dispatch_hardware_concurrency() noexcept {
#if CXRT_NATIVE_WORKERS
    return cxcrt_hardware_concurrency();
#else
    return std::thread::hardware_concurrency();
#endif
}
} // namespace cxrt::detail
