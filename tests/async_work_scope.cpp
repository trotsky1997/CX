// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/async/work_scope.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <stdexcept>
#include <thread>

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

} // namespace

int main() {
    test_ordered_success_and_recoverable_failure();
    test_capacity_and_cancellation();
    test_scope_destruction_joins_callbacks();
}
