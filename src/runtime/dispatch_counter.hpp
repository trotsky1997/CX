// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

namespace cxrt::detail {
// Exactly the two borrowed frame-owned dispatch counters on Linux x64.
// The owner initializes before workers and joins every worker before
// destruction. No copying/escaping storage; this is not std::atomic or
// a general thread lifetime proof. Each operation below fixes the actual
// ordering required by dispatch_result rather than accepting arbitrary
// memory-order combinations.
class alignas(8) DispatchCounter {
    static_assert(sizeof(std::uint64_t)==8 && alignof(std::uint64_t)==8);
    std::uint64_t value_;
public:
    explicit constexpr DispatchCounter(std::uint64_t value) noexcept:value_(value) {}
    DispatchCounter(const DispatchCounter&)=delete;
    DispatchCounter& operator=(const DispatchCounter&)=delete;
    DispatchCounter(DispatchCounter&&)=delete;
    DispatchCounter& operator=(DispatchCounter&&)=delete;

    std::uint64_t load_relaxed() const noexcept {
        return __atomic_load_n(&value_,__ATOMIC_RELAXED);
    }
    std::uint64_t load_acquire() const noexcept {
        return __atomic_load_n(&value_,__ATOMIC_ACQUIRE);
    }
    bool compare_exchange_weak_relaxed(std::uint64_t& expected,std::uint64_t desired) noexcept {
        return __atomic_compare_exchange_n(&value_,&expected,desired,true,
                                           __ATOMIC_RELAXED,__ATOMIC_RELAXED);
    }
    bool compare_exchange_weak_release(std::uint64_t& expected,std::uint64_t desired) noexcept {
        return __atomic_compare_exchange_n(&value_,&expected,desired,true,
                                           __ATOMIC_RELEASE,__ATOMIC_RELAXED);
    }
};
static_assert(sizeof(DispatchCounter)==8 && alignof(DispatchCounter)==8);

// The existing frame invariant is next<=count; a successful claim
// reserves exactly one index without wrapping, and a failed CAS
// replaces the observed expected value. The caller owns output.
inline bool try_claim(DispatchCounter& next,std::uint64_t count,std::uint64_t& output) noexcept {
    auto i=next.load_relaxed();
    do {
        if (i==count)
            return false;
    } while (!next.compare_exchange_weak_relaxed(i,i+1));
    output=i;
    return true;
}

// Publish only a strictly smaller actual failed index. On CAS failure
// 'first' is replaced by the observed value; the next iteration again
// checks the minimum. Release publication is read with acquire.
inline void record_failure(DispatchCounter& failed,std::uint64_t i) noexcept {
    auto first=failed.load_relaxed();
    while (i<first && !failed.compare_exchange_weak_release(first,i)) {
    }
}
} // namespace cxrt::detail
