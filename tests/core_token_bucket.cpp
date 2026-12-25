// SPDX-License-Identifier: Apache-2.0
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <iostream>
#include <vector>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

namespace {
using namespace std::chrono_literals;
using cx::async::RetryBackoff;
using cx::async::TokenBucket;
using Time = TokenBucket::time_point;
using Duration = TokenBucket::duration;

void check_impl(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "token bucket failure line " << line << ": " << expression << '\n';
        std::abort();
    }
}
#define check(...) check_impl((__VA_ARGS__), #__VA_ARGS__, __LINE__)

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
    // Across the signed epoch the full time-point domain has room for
    // two max-duration intervals: min + 2*max == max - one tick.
    check(slow.next_available(Time::min(), 2) == Time::max() - tick);
    TokenBucket overflowing(2, Duration::max(), Time::min() + tick + tick);
    check(overflowing.try_acquire(Time::min() + tick + tick, 2));
    check(!overflowing.next_available(Time::min() + tick + tick, 2));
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
void explicit_schedule_probe() {
    const Time start{};
    TokenBucket bucket(2, 10ms, start);
    RetryBackoff retry(3, 5ms, 10ms);
    cx::async::EventLoop loop;
    std::vector<TokenBucket::count_type> token_states;
    unsigned accepted=0, rejected=0, retry_issued=0;
    for (auto at : {start, start+5ms, start+10ms, start+20ms}) {
        auto posted=loop.post([&,at] {
            if (bucket.try_acquire(at,2)) ++accepted;
            else ++rejected;
            token_states.push_back(bucket.available(at));
        });
        check(static_cast<bool>(posted));
    }
    auto dispatched=loop.run_until_idle();
    check(dispatched && *dispatched==4);
    check(accepted==2 && rejected==2);
    check(token_states==std::vector<TokenBucket::count_type>({0,0,1,0}));
    check(!retry.schedule_retry(Time::max()));
    check(retry.scheduled_retries()==0);
    auto at=start;
    for (auto expected : {5ms,15ms,25ms}) {
        auto next=retry.schedule_retry(at);
        check(next && *next==start+expected);
        at=*next; ++retry_issued;
    }
    check(!retry.schedule_retry(at) && retry.scheduled_retries()==3);
    std::cout << "TRACE bucket dispatches=" << *dispatched << " accepted=" << accepted
              << " rejected=" << rejected << " token_states=0,0,1,0 retry_issued=" << retry_issued
              << " overflow_consumed=0 exhausted_remaining=0\n";
}
} // namespace

int main() {
    test_bucket();
    test_limits();
    test_backoff();
    explicit_schedule_probe();
}
