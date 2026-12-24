#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>
#endif

namespace cx::async {

namespace detail {
using BucketClock = std::chrono::steady_clock;
using BucketTime = BucketClock::time_point;
using BucketDuration = BucketClock::duration;
using BucketRep = BucketDuration::rep;
static_assert(std::is_integral_v<BucketRep> && std::is_signed_v<BucketRep>);
using BucketUnsigned = std::make_unsigned_t<BucketRep>;

// Unsigned subtraction also handles times on opposite sides of the epoch.
[[nodiscard]] constexpr BucketUnsigned tick_distance(BucketTime later, BucketTime earlier) noexcept {
    return static_cast<BucketUnsigned>(later.time_since_epoch().count()) -
           static_cast<BucketUnsigned>(earlier.time_since_epoch().count());
}

[[nodiscard]] constexpr std::optional<BucketTime> add_ticks(
    BucketTime at, BucketUnsigned ticks) noexcept {
    if (ticks > tick_distance(BucketTime::max(), at)) return std::nullopt;
    const auto count = static_cast<BucketUnsigned>(at.time_since_epoch().count()) + ticks;
    return BucketTime{BucketDuration{static_cast<BucketRep>(count)}};
}
} // namespace detail

// Discrete refill: one token per interval, up to capacity. Initially full.
// Time must be nondecreasing across calls. Instances require external synchronization.
class TokenBucket {
  public:
    using clock = std::chrono::steady_clock;
    using time_point = clock::time_point;
    using duration = clock::duration;
    using count_type = std::uint64_t;

  private:
    count_type capacity_;
    count_type tokens_;
    duration interval_;
    time_point refill_at_;
    time_point last_time_;

    void refill(time_point now) {
        if (now < last_time_) throw std::invalid_argument("token bucket time moved backwards");
        last_time_ = now;
        if (tokens_ == capacity_) {
            refill_at_ = now;
            return;
        }
        const auto interval = static_cast<detail::BucketUnsigned>(interval_.count());
        const auto elapsed = detail::tick_distance(now, refill_at_);
        const auto earned = elapsed / interval;
        if (earned >= capacity_ - tokens_) {
            tokens_ = capacity_;
            refill_at_ = now;
        } else {
            tokens_ += earned;
            // Preserve the unfinished interval without multiplying durations.
            refill_at_ = *detail::add_ticks(refill_at_, elapsed - elapsed % interval);
        }
    }

  public:
    TokenBucket(count_type capacity, duration interval, time_point start)
        : capacity_(capacity), tokens_(capacity), interval_(interval),
          refill_at_(start), last_time_(start) {
        if (capacity == 0 || interval <= duration::zero())
            throw std::invalid_argument("capacity and interval must be positive");
    }

    [[nodiscard]] count_type available(time_point now) {
        refill(now);
        return tokens_;
    }

    // Zero cost succeeds. A cost above capacity always fails.
    [[nodiscard]] bool try_acquire(time_point now, count_type cost = 1) {
        refill(now);
        if (cost > tokens_) return false;
        tokens_ -= cost;
        return true;
    }

    // Earliest time the cost can be acquired assuming no further acquisitions.
    // Empty means the cost exceeds capacity or the time is unrepresentable.
    [[nodiscard]] std::optional<time_point> next_available(time_point now, count_type cost = 1) {
        refill(now);
        if (cost > capacity_) return std::nullopt;
        if (cost <= tokens_) return now;
        const auto interval = static_cast<detail::BucketUnsigned>(interval_.count());
        const auto needed = cost - tokens_;
        const auto room = detail::tick_distance(time_point::max(), refill_at_);
        if (needed > room / interval) return std::nullopt;
        return detail::add_ticks(refill_at_, static_cast<detail::BucketUnsigned>(needed) * interval);
    }
};

// Schedule at most max_retries after the initial attempt. Delays double up to
// max_delay. Each successful scheduling call consumes one retry. No clock reads.
class RetryBackoff {
  public:
    using time_point = std::chrono::steady_clock::time_point;
    using duration = std::chrono::steady_clock::duration;

  private:
    std::uint64_t max_retries_;
    std::uint64_t retries_ = 0;
    duration initial_;
    duration maximum_;
    duration delay_;

  public:
    RetryBackoff(std::uint64_t max_retries, duration initial, duration maximum)
        : max_retries_(max_retries), initial_(initial), maximum_(maximum), delay_(initial) {
        if (initial <= duration::zero() || maximum < initial)
            throw std::invalid_argument("invalid retry delays");
    }

    void reset() noexcept {
        retries_ = 0;
        delay_ = initial_;
    }

    [[nodiscard]] std::uint64_t scheduled_retries() const noexcept { return retries_; }

    // Empty means exhausted or the requested time is unrepresentable.
    // Failure leaves the retry budget and delay unchanged.
    [[nodiscard]] std::optional<time_point> schedule_retry(time_point failure_time) noexcept {
        if (retries_ == max_retries_) return std::nullopt;
        const auto at = detail::add_ticks(failure_time,
            static_cast<detail::BucketUnsigned>(delay_.count()));
        if (!at) return std::nullopt;
        ++retries_;
        delay_ = delay_ >= maximum_ - delay_ ? maximum_ : delay_ + delay_;
        return at;
    }
};

} // namespace cx::async
