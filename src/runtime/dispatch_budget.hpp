// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxrt.hpp"

namespace cxrt::detail {
// Only the actual dispatch policy's unsigned 64-bit scalar values.
// By-value parameters evaluate each operand exactly once; no generic
// algorithm, references into initializer lists, or unchecked conversion.
static inline std::uint64_t dispatch_min_u64(std::uint64_t a,std::uint64_t b) noexcept {
    return a<b?a:b;
}
static inline std::uint64_t dispatch_floor_one(std::uint64_t value) noexcept {
    return value?value:1;
}
static constexpr std::uint64_t dispatch_memory_per_job=896ull*1024ull*1024ull;

// Existing automatic policy: ceil(quota/period) only when both positive,
// cap by processors, available memory / per-job allowance and 32, floor1.
// quota>0 ensures quota-1; quotient<=UINT64_MAX-1 so final +1 cannot wrap.
// Both divisors are nonzero on their actual evaluated paths.
static inline std::uint64_t dispatch_automatic_budget(Limits limits) noexcept {
    if(limits.period && limits.quota) {
        const auto cores=1+(limits.quota-1)/limits.period;
        limits.processors=dispatch_min_u64(limits.processors,cores);
    }
    const auto memory_jobs=limits.memory/dispatch_memory_per_job;
    return dispatch_floor_one(dispatch_min_u64(dispatch_min_u64(
        limits.processors,memory_jobs),32));
}

// Same current nested and zero-count policy, factored from the actual
// TLS caller so bounded scalar tests can exercise both state values.
static inline bool dispatch_serial_budget(std::uint64_t count,std::int32_t requested,
        bool active,std::uint64_t& result) noexcept {
    if(count<2 || (active && requested<=0)) {
        result=count?1:0;
        return true;
    }
    return false;
}
// The public request is int32. On the positive branch, every value is
// exactly representable in uint64_t; never convert a nonpositive request.
// No fallible generic conversion is needed for this one real caller.
static inline bool dispatch_requested_budget(std::uint64_t count,std::int32_t requested,
        std::uint64_t& result) noexcept {
    if(requested<=0)return false;
    result=dispatch_min_u64(count,static_cast<std::uint64_t>(requested));
    return true;
}
} // namespace cxrt::detail
