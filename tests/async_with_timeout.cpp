// SPDX-License-Identifier: Apache-2.0


#include <chrono>
#include <coroutine>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <utility>
#include <iostream>
#include <string>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

namespace {

using namespace cx::async;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Task<int> integer_task() {
    co_return 42;
}

Task<std::unique_ptr<int>> move_only_task() {
    co_return std::make_unique<int>(17);
}

Task<void> void_task(bool& completed) {
    completed = true;
    co_return;
}

struct Lifetime {
    int& count;
    explicit Lifetime(int& count_) : count(count_) { ++count; }
    ~Lifetime() { --count; }
};

Task<void> suspended_task(int& live, bool& started) {
    Lifetime lifetime(live);
    started = true;
    co_await std::suspend_always{};
}

Task<void> throwing_task() {
    throw std::runtime_error("task failure");
    co_return;
}

void test_values() {
    EventLoop loop;
    auto integer = with_timeout(loop, integer_task(), 10s);
    require(integer.has_value() && *integer == 42, "integer result");

    auto pointer = with_deadline(loop, move_only_task(),
                                std::chrono::steady_clock::now() + 10s);
    require(pointer.has_value() && *pointer && **pointer == 17, "move-only result");

    bool completed = false;
    auto empty = with_timeout(loop, void_task(completed), 10s);
    require(empty.has_value() && completed, "void result");
}

void test_expired_deadline() {
    EventLoop loop;
    int live = 0;
    bool started = false;
    auto result = with_deadline(loop, suspended_task(live, started),
                                std::chrono::steady_clock::now() - 1s);
    require(!result && result.error() == TimeoutError::timed_out, "expired deadline");
    require(!started && live == 0, "expired task must not start");
}

void test_timeout_destroys_suspended_frame() {
    EventLoop loop;
    int live = 0;
    bool started = false;
    auto result = with_timeout(loop, suspended_task(live, started), 5ms);
    require(!result && result.error() == TimeoutError::timed_out, "timeout result");
    require(started && live == 0, "suspended frame must be destroyed");
}

void test_stop_before_start() {
    EventLoop loop;
    std::stop_source stop;
    stop.request_stop();
    int live = 0;
    bool started = false;
    auto result = with_timeout(loop, suspended_task(live, started), 10s, stop.get_token());
    require(!result && result.error() == TimeoutError::cancelled, "stop result");
    require(!started && live == 0, "cancelled task must not start");
}

void test_stop_during_loop_step() {
    EventLoop loop;
    std::stop_source stop;
    int live = 0;
    bool started = false;
    auto callback = loop.post([&stop] { stop.request_stop(); });
    require(static_cast<bool>(callback), "post cancellation callback");
    auto result = with_timeout(loop, suspended_task(live, started), 10s, stop.get_token());
    require(!result && result.error() == TimeoutError::cancelled, "stop during join");
    require(started && live == 0, "cancelled frame must be destroyed");
}

Task<void> timer_task(EventLoop& loop, int& live, bool& started, bool& completed,
                      std::chrono::steady_clock::duration delay) {
    Lifetime lifetime(live);
    started = true;
    auto ready = co_await loop.sleep_for(delay);
    require(static_cast<bool>(ready), "timer must complete normally if resumed");
    completed = true;
}

void test_timer_abandonment_and_loop_reuse() {
    EventLoop loop;
    int live = 0;
    bool started = false, completed = false;
    std::stop_source stop;
    auto callback = loop.post([&] {
        require(started && live == 1 && loop.stats().pending_timers == 1,
                "one actual timer suspended the owned frame");
        stop.request_stop();
    });
    require(static_cast<bool>(callback), "post stop");
    auto cancelled = with_timeout(loop, timer_task(loop, live, started, completed, 1h),
                                  10s, stop.get_token());
    require(!cancelled && cancelled.error() == TimeoutError::cancelled, "cancel result");
    require(started && !completed && live == 0, "cancelled frame released");
    require(loop.stats().pending_timers == 0, "cancelled timer removed");
    std::cout << "TRACE timeout cancellation observed_frames=1 observed_timers=1 remaining_frames="
              << live << " remaining_timers=" << loop.stats().pending_timers << '\n';

    started = false;
    auto expired = with_deadline(loop, timer_task(loop, live, started, completed, 1h),
                                 std::chrono::steady_clock::now() - 1s, stop.get_token());
    require(!expired && expired.error() == TimeoutError::cancelled,
            "preexisting stop precedes an expired deadline");
    require(!started && !completed && live == 0 && loop.stats().pending_timers == 0,
            "neither callback nor timer was started");
    auto success = with_timeout(loop, timer_task(loop, live, started, completed, 1ms),
                                10s);
    require(success.has_value() && started && completed && live == 0,
            "same loop completes a fresh timer task");
    require(loop.stats().pending_timers == 0, "completed timer removed");
}

void test_deadline_owner_instrumentation() {
    EventLoop loop;
    int live = 0, observed_live = 0;
    std::size_t observed_timers = 0;
    bool started = false, completed = false;
    auto probe = loop.post([&] {
        observed_live=live;
        observed_timers=loop.stats().pending_timers;
    });
    require(static_cast<bool>(probe), "post actual deadline observer");
    auto deadline = EventLoop::clock::now() + 1s;
    auto expired = with_deadline(loop, timer_task(loop, live, started, completed, 1h), deadline);
    require(!expired && expired.error()==TimeoutError::timed_out, "deadline expires with real pending timer");
    require(observed_live==1 && observed_timers==1, "actual frame/timer observed before expiry");
    require(EventLoop::clock::now()>=deadline && started && !completed && live==0 &&
        loop.stats().pending_timers==0, "expired owner releases frame and timer");
    std::cout << "TRACE timeout deadline observed_frames=" << observed_live
              << " observed_timers=" << observed_timers << " remaining_frames=" << live
              << " remaining_timers=" << loop.stats().pending_timers << '\n';

    auto already=timer_task(loop, live, started, completed, 1h);
    already.start();
    require(already.started() && live==1 && loop.stats().pending_timers==1, "started owner suspended");
    bool rejected=false;
    try {
        (void)with_deadline(loop, std::move(already), EventLoop::clock::now()-1s);
    } catch (const std::logic_error&) { rejected=true; }
    require(rejected && live==0 && loop.stats().pending_timers==0,
        "invalid started input is rejected before timeout and owner unwinds");
    std::cout << "TRACE timeout invalid_started rejected=" << rejected
              << " remaining_frames=" << live << " remaining_timers=" << loop.stats().pending_timers << '\n';
}

void test_exception() {
    EventLoop loop;
    bool caught = false;
    try {
        (void)with_timeout(loop, throwing_task(), 10s);
    } catch (const std::runtime_error& error) {
        caught = std::string(error.what()) == "task failure";
    }
    require(caught, "task exception must propagate");
}

void test_empty_task() {
    EventLoop loop;
    bool caught = false;
    try {
        (void)with_timeout(loop, Task<int>{}, 10s);
    } catch (const std::logic_error&) {
        caught = true;
    }
    require(caught, "empty task must be rejected");
}

} // namespace

int main() {
    test_values();
    test_expired_deadline();
    test_timeout_destroys_suspended_frame();
    test_stop_before_start();
    test_stop_during_loop_step();
    test_timer_abandonment_and_loop_reuse();
    test_deadline_owner_instrumentation();
    test_exception();
    test_empty_task();
}
