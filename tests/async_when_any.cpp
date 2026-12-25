// SPDX-License-Identifier: Apache-2.0


#include <cassert>
#include <chrono>
#include <memory>
#include <stop_token>
#include <stdexcept>
#include <vector>
#include <iostream>
#include <string>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

namespace {
using cx::async::EventLoop;
using cx::async::Task;
using cx::async::WhenAnyResult;
using cx::async::when_any;

Task<int> immediate(int value) {
    co_return value;
}

Task<void> immediate_void() {
    co_return;
}

Task<int> fail() {
    throw std::runtime_error("task failure");
    co_return 0;
}

void test_empty_collection() {
    EventLoop loop;
    std::vector<Task<int>> tasks;
    const auto result = when_any(loop, std::move(tasks));
    assert(!result.has_value());
}

void test_first_completed_and_owns_remaining_tasks() {
    EventLoop loop;
    std::vector<Task<int>> tasks;
    tasks.emplace_back(immediate(17));
    tasks.emplace_back(immediate(29));

    const auto result = when_any(loop, std::move(tasks));
    assert(result.has_value());
    assert(result->index == 0);
    assert(result->value == 17);
}

void test_void_task() {
    EventLoop loop;
    std::vector<Task<void>> tasks;
    tasks.emplace_back(immediate_void());

    const auto result = when_any(loop, std::move(tasks));
    assert(result.has_value());
    assert(result->index == 0);
}

struct Lifetime {
    int& live;
    explicit Lifetime(int& value) : live(value) { ++live; }
    ~Lifetime() { --live; }
};

Task<std::unique_ptr<int>> waiting_value(EventLoop& loop, int& live, bool& resumed) {
    Lifetime guard(live);
    auto ready = co_await loop.sleep_for(std::chrono::hours(1));
    assert(ready);
    resumed = true;
    co_return std::make_unique<int>(11);
}

Task<std::unique_ptr<int>> quick_value(int& started) {
    ++started;
    co_return std::make_unique<int>(29);
}

void test_owned_delayed_loser_and_cancellation() {
    EventLoop loop;
    int live = 0, started = 0;
    bool resumed = false;
    std::vector<Task<std::unique_ptr<int>>> tasks;
    tasks.emplace_back(waiting_value(loop, live, resumed));
    tasks.emplace_back(quick_value(started));
    auto result = when_any(loop, std::move(tasks));
    assert(result && result->index == 1 && result->value && *result->value == 29);
    assert(started == 1 && live == 0 && !resumed);
    assert(loop.stats().pending_timers == 0);

    std::stop_source stop;
    int observed_live = 0;
    std::size_t observed_timers = 0;
    auto request_stop = loop.post([&] {
        observed_live = live;
        observed_timers = loop.stats().pending_timers;
        stop.request_stop();
    });
    assert(request_stop);
    std::vector<Task<std::unique_ptr<int>>> pending;
    pending.emplace_back(waiting_value(loop, live, resumed));
    pending.emplace_back(waiting_value(loop, live, resumed));
    bool cancelled = false;
    try {
        (void)when_any(loop, std::move(pending), stop.get_token());
    } catch (const cx::async::WhenAnyCancelled&) {
        cancelled = true;
    }
    assert(cancelled && live == 0 && !resumed);
    assert(loop.stats().pending_timers == 0);

    assert(observed_live == 2 && observed_timers == 2);
    std::cout << "TRACE when_any cancel observed_frames=" << observed_live
              << " observed_timers=" << observed_timers << " remaining_frames=" << live
              << " remaining_timers=" << loop.stats().pending_timers << '\n';

    // Cancellation abandons only the owned tasks; a subsequent collection
    // still works on this loop.
    std::vector<Task<int>> again;
    again.emplace_back(immediate(44));
    auto next = when_any(loop, std::move(again));
    assert(next && next->index == 0 && next->value == 44);
}

void test_winner_exception_propagates() {
    EventLoop loop;
    std::vector<Task<int>> tasks;
    tasks.emplace_back(fail());

    bool caught = false;
    try {
        (void)when_any(loop, std::move(tasks));
    } catch (const std::runtime_error& error) {
        caught = error.what() == std::string("task failure");
    }
    assert(caught);
}
void test_admission_and_timer_winner() {
    EventLoop loop;
    int live=0, started=0;
    bool resumed=false;
    std::vector<Task<std::unique_ptr<int>>> tasks;
    tasks.emplace_back(quick_value(started));
    tasks.emplace_back(waiting_value(loop, live, resumed));
    tasks.back().start();
    assert(tasks.back().started() && live==1 && loop.stats().pending_timers==1);
    bool rejected=false;
    try { (void)when_any(loop, std::move(tasks)); }
    catch (const std::logic_error&) { rejected=true; }
    assert(rejected && started==0 && live==0 && !resumed && loop.stats().pending_timers==0);
    std::cout << "TRACE when_any rejected earlier_starts=" << started
              << " remaining_frames=" << live << " remaining_timers=" << loop.stats().pending_timers << '\n';

    int observed_live=0;
    std::size_t observed_timers=0;
    auto timed_winner = [&]() -> Task<std::unique_ptr<int>> {
        auto ready = co_await loop.sleep_for(std::chrono::milliseconds(1));
        assert(ready);
        observed_live=live;
        observed_timers=loop.stats().pending_timers;
        co_return std::make_unique<int>(77);
    };
    tasks.clear();
    tasks.emplace_back(waiting_value(loop, live, resumed));
    tasks.emplace_back(timed_winner());
    auto result=when_any(loop, std::move(tasks));
    assert(result && result->index==1 && *result->value==77);
    assert(observed_live==1 && observed_timers==1);
    assert(live==0 && !resumed && loop.stats().pending_timers==0);
    std::cout << "TRACE when_any winner=" << result->index << " value=" << *result->value
              << " observed_loser_frames=" << observed_live << " observed_loser_timers=" << observed_timers
              << " remaining_frames=" << live << " remaining_timers=" << loop.stats().pending_timers << '\n';
}
} // namespace

int main() {
    test_empty_collection();
    test_first_completed_and_owns_remaining_tasks();
    test_void_task();
    test_owned_delayed_loser_and_cancellation();
    test_winner_exception_propagates();
    test_admission_and_timer_winner();
}
