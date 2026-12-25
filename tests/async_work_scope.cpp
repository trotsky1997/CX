// SPDX-License-Identifier: Apache-2.0


#include <atomic>
#include <cassert>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <string>
#include <vector>

#include <latch>
#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

using namespace std::chrono_literals;

namespace {

void test_ordered_success_and_recoverable_failure() {
    auto executor = cx::async::Executor::create(2, 8);
    assert(executor);
    auto scope = cx::async::WorkScope::create(**executor, 4);
    assert(scope);

    std::atomic<int> completed{0};
    auto first = (*scope)->submit([&](std::stop_token) { completed.fetch_add(1); });
    auto second = (*scope)->submit([](std::stop_token) {
        throw std::runtime_error("expected job failure");
    });
    auto third = (*scope)->submit([&](std::stop_token) { completed.fetch_add(1); });
    assert(first && *first == 0);
    assert(second && *second == 1);
    assert(third && *third == 2);

    auto outcomes = (*scope)->drain();
    assert(outcomes && outcomes->size() == 3);
    assert((*outcomes)[0].index == 0 && (*outcomes)[0].succeeded());
    assert((*outcomes)[1].index == 1 && !(*outcomes)[1].succeeded());
    assert((*outcomes)[2].index == 2 && (*outcomes)[2].succeeded());
    assert(completed.load() == 2);
}

void test_capacity_and_cancellation() {
    auto executor = cx::async::Executor::create(1, 4);
    assert(executor);
    auto scope = cx::async::WorkScope::create(**executor, 1);
    assert(scope);

    std::atomic<bool> entered{false};
    std::atomic<bool> observed_stop{false};
    auto accepted = (*scope)->submit([&](std::stop_token token) {
        entered.store(true);
        while (!token.stop_requested()) std::this_thread::sleep_for(1ms);
        observed_stop.store(true);
    });
    assert(accepted);
    while (!entered.load()) std::this_thread::yield();
    auto full = (*scope)->submit([](std::stop_token) {});
    assert(!full && full.error() == cx::async::WorkScopeError::full);

    (*scope)->request_stop();
    auto outcomes = (*scope)->drain();
    assert(outcomes && outcomes->size() == 1);
    assert(observed_stop.load());
}

void test_drained_scope_reports_ownership_and_executor_reuse() {
    auto executor = cx::async::Executor::create(1, 4);
    assert(executor);
    std::vector<cx::async::WorkOutcome> owned;
    std::atomic<int> completed{0};
    {
        auto scope = cx::async::WorkScope::create(**executor, 4);
        assert(scope);
        // Rejected callback does not consume a submission index.
        auto invalid = (*scope)->submit({});
        assert(!invalid && invalid.error() == cx::async::WorkScopeError::submission_failure);
        auto first = (*scope)->submit([&](std::stop_token) { ++completed; });
        auto second = (*scope)->submit([](std::stop_token) {
            throw std::runtime_error("owned failure");
        });
        assert(first && *first == 0 && second && *second == 1);
        auto drained = (*scope)->drain();
        assert(drained && drained->size() == 2);
        owned = std::move(*drained);
        assert(completed.load() == 1);
        auto repeated = (*scope)->drain();
        assert(repeated && repeated->empty());
        auto rejected = (*scope)->submit([&](std::stop_token) { ++completed; });
        assert(!rejected && rejected.error() == cx::async::WorkScopeError::closed);
    }
    assert(owned[0].index == 0 && owned[0].succeeded());
    assert(owned[1].index == 1 && !owned[1].succeeded());
    bool failure_preserved = false;
    try {
        std::rethrow_exception(owned[1].failure);
    } catch (const std::runtime_error& e) {
        failure_preserved = std::string(e.what()) == "owned failure";
    }
    assert(failure_preserved);
    // Destroyed scope borrowed its executor: another scope can still use it.
    auto again = cx::async::WorkScope::create(**executor, 1);
    assert(again);
    auto accepted = (*again)->submit([&](std::stop_token) { ++completed; });
    assert(accepted && *accepted == 0);
    auto outcomes = (*again)->drain();
    assert(outcomes && outcomes->size() == 1 && outcomes->front().succeeded());
    assert(completed.load() == 2);
}

void test_scope_destruction_joins_callbacks() {
    auto executor = cx::async::Executor::create(1, 4);
    assert(executor);
    std::atomic<bool> exited{false};
    {
        auto scope = cx::async::WorkScope::create(**executor, 1);
        assert(scope);
        auto accepted = (*scope)->submit([&](std::stop_token token) {
            while (!token.stop_requested()) std::this_thread::sleep_for(1ms);
            exited.store(true);
        });
        assert(accepted);
    }
    assert(exited.load());
}

void test_self_drain_does_not_close_admission() {
    auto executor = cx::async::Executor::create(1, 4);
    assert(executor);
    auto scope = cx::async::WorkScope::create(**executor, 2);
    assert(scope);
    std::latch completed(1);
    auto first = (*scope)->submit([&](std::stop_token) {
        auto self = (*scope)->drain();
        assert(!self && self.error() == cx::async::WorkScopeError::self_join);
        completed.count_down();
    });
    assert(first && *first == 0);
    completed.wait();
    auto second = (*scope)->submit([](std::stop_token) {});
    assert(second && *second == 1);
    auto result = (*scope)->drain();
    assert(result && result->size() == 2);
    assert((*result)[0].index == 0 && (*result)[0].succeeded());
    assert((*result)[1].index == 1 && (*result)[1].succeeded());
}

void test_drain_does_not_hold_mutex_over_callback_reentry() {
    auto executor = cx::async::Executor::create(1, 4);
    assert(executor);
    auto scope = cx::async::WorkScope::create(**executor, 2);
    assert(scope);
    std::latch entered(1), release(1), drain_started(1);
    std::atomic<unsigned> callbacks{0}, rejected_submit{0}, rejected_self{0}, completed{0};
    auto accepted = (*scope)->submit([&](std::stop_token) {
        ++callbacks;
        entered.count_down();
        release.wait();
        auto submit = (*scope)->submit([&](std::stop_token) { ++callbacks; });
        assert(!submit && submit.error() == cx::async::WorkScopeError::closed);
        ++rejected_submit;
        auto self = (*scope)->drain();
        assert(!self && self.error() == cx::async::WorkScopeError::self_join);
        ++rejected_self;
        ++completed;
    });
    assert(accepted && *accepted == 0);
    entered.wait();
    std::vector<cx::async::WorkOutcome> outcome;
    std::jthread joiner([&] {
        drain_started.count_down();
        auto result = (*scope)->drain();
        assert(result && result->size() == 1);
        outcome = std::move(*result);
    });
    drain_started.wait();
    // Poll only an invalid callback (never admits new work). Its change from
    // submission_failure to closed observes actual admission closure under
    // the outside joiner, before releasing the pending original callback.
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    for (;;) {
        auto probe = (*scope)->submit({});
        assert(!probe);
        if (probe.error() == cx::async::WorkScopeError::closed) break;
        assert(probe.error() == cx::async::WorkScopeError::submission_failure);
        assert(std::chrono::steady_clock::now() < deadline);
        std::this_thread::yield();
    }
    auto competing = (*scope)->drain();
    assert(!competing && competing.error() == cx::async::WorkScopeError::closed);
    release.count_down();
    joiner.join();
    assert(outcome.size() == 1 && outcome.front().index == 0 && outcome.front().succeeded());
    assert(callbacks == 1 && rejected_submit == 1 && rejected_self == 1 && completed == 1);
    auto repeat = (*scope)->drain();
    assert(repeat && repeat->empty());
    std::cout << "TRACE WorkScope callbacks=" << callbacks.load()
              << " nested_submit_closed=" << rejected_submit.load()
              << " self_join=" << rejected_self.load()
              << " joined_outcomes=" << outcome.size() << '\n';
}

void test_destruction_waits_for_scope_owned_stop() {
    auto executor = cx::async::Executor::create(1, 4);
    assert(executor);
    std::latch entered(1);
    std::atomic<unsigned> stops{0}, finished{0};
    {
        auto scope = cx::async::WorkScope::create(**executor, 1);
        assert(scope);
        auto accepted = (*scope)->submit([&](std::stop_token token) {
            std::stop_callback stop(token,[&] { ++stops; });
            entered.count_down();
            while (!token.stop_requested()) std::this_thread::yield();
            ++finished;
        });
        assert(accepted);
        entered.wait();
    }
    assert(stops == 1 && finished == 1);
    std::cout << "TRACE destructor owner stop_callbacks=" << stops.load()
              << " completed_before_release=" << finished.load() << '\n';
}
} // namespace

int main() {
    test_ordered_success_and_recoverable_failure();
    test_capacity_and_cancellation();
    test_drained_scope_reports_ownership_and_executor_reuse();
    test_scope_destruction_joins_callbacks();
    test_self_drain_does_not_close_admission();
    test_drain_does_not_hold_mutex_over_callback_reentry();
    test_destruction_waits_for_scope_owned_stop();
}
