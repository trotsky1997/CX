// SPDX-License-Identifier: Apache-2.0

#include "cx/async/when_any.hpp"

#include <cassert>
#include <stdexcept>
#include <vector>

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
} // namespace

int main() {
    test_empty_collection();
    test_first_completed_and_owns_remaining_tasks();
    test_void_task();
    test_winner_exception_propagates();
}
