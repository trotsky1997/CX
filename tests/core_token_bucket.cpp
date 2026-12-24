// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/async/token_bucket.hpp"
#include <chrono>
#include <cstdlib>
#include <stdexcept>

namespace {
using namespace std::chrono_literals;
using cx::async::RetryBackoff;
using cx::async::TokenBucket;
using Time = TokenBucket::time_point;
using Duration = TokenBucket::duration;

void check(bool condition) {
    if (!condition) std::abort();
}

template <class F>
void check_invalid(F f) {
    try {
        f();
    } catch (const std::invalid_argument&) {
        return;
    }
    std::abort();
}

void test_bucket() {
    const Time start{};
    TokenBucket bucket(3, 10ms, start);
    check(bucket.available(start) == 3);
    check(bucket.try_acquire(start, 3));
    check(!bucket.try_acquire(start));
    check(bucket.try_acquire(start, 0));
    check(bucket.next_available(start, 2) == start + 20ms);
    check(!bucket.next_available(start, 4));
    check(bucket.available(start + 9ms) == 0);
    check(bucket.available(start + 15ms) == 1);
    check(bucket.try_acquire(start + 15ms));
    check(bucket.next_available(start + 15ms) == start + 20ms);
    check(bucket.try_acquire(start + 20ms));
    check(bucket.available(start + 100ms) == 3);
    check(bucket.try_acquire(start + 105ms, 3));
    check(bucket.next_available(start + 105ms) == start + 115ms);
    check_invalid([&] { (void)bucket.available(start + 104ms); });
    check(bucket.available(start + 115ms) == 1);
}

void test_limits() {
    check_invalid([] { TokenBucket bucket(0, 1ms, Time{}); });
    check_invalid([] { TokenBucket bucket(1, Duration::zero(), Time{}); });
    check_invalid([] { TokenBucket bucket(1, -1ms, Time{}); });
    const auto tick = Duration{1};
    TokenBucket bucket(2, tick, Time::min());
    check(bucket.try_acquire(Time::min(), 2));
    check(bucket.next_available(Time::min(), 2) == Time::min() + tick + tick);
    check(bucket.available(Time::max()) == 2);
    check(bucket.try_acquire(Time::max(), 2));
    check(!bucket.next_available(Time::max()));
    TokenBucket slow(2, Duration::max(), Time::min());
    check(slow.try_acquire(Time::min(), 2));
    check(!slow.next_available(Time::min(), 2));
    check(slow.next_available(Time::min()) == Time::min() + Duration::max());
}

void test_backoff() {
    const Time start{};
    RetryBackoff retry(4, 10ms, 25ms);
    check(retry.schedule_retry(start) == start + 10ms);
    check(retry.schedule_retry(start + 10ms) == start + 30ms);
    check(retry.schedule_retry(start + 30ms) == start + 55ms);
    check(retry.schedule_retry(start + 55ms) == start + 80ms);
    check(retry.scheduled_retries() == 4);
    check(!retry.schedule_retry(start));
    retry.reset();
    check(retry.scheduled_retries() == 0);
    check(!retry.schedule_retry(Time::max()));
    check(retry.scheduled_retries() == 0);
    check(retry.schedule_retry(start) == start + 10ms);
    RetryBackoff none(0, 1ms, 1ms);
    check(!none.schedule_retry(start));
    check_invalid([] { RetryBackoff r(1, Duration::zero(), 1ms); });
    check_invalid([] { RetryBackoff r(1, 2ms, 1ms); });
    RetryBackoff large(2, Duration::max(), Duration::max());
    check(large.schedule_retry(Time::min()) == Time::min() + Duration::max());
    check(large.schedule_retry(Time::min()) == Time::min() + Duration::max());
}
} // namespace

int main() {
    test_bucket();
    test_limits();
    test_backoff();
}
