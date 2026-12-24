#include <cassert>
#include <memory>
#include <string>
#include <utility>

#include "cx/async/async_once.hpp"
#include "cx/async/task.hpp"

namespace {
using namespace cx::async;

Task<void> observe(AsyncOnce<int, std::string>& once,
                   std::shared_ptr<const int>& output,
                   bool& failed) {
    auto result = co_await once.wait();
    if (result) {
        output = *result;
    } else {
        failed = true;
    }
}

Task<void> observe_error(AsyncOnce<int, std::string>& once,
                         std::string& output,
                         bool& failed) {
    auto result = co_await once.wait();
    if (result) {
        failed = true;
    } else if (result.error().has_error()) {
        output = result.error().error();
    } else {
        failed = true;
    }
}

void test_value_shared_by_waiters() {
    AsyncOnce<int, std::string> once;
    auto producer = once.producer();
    std::shared_ptr<const int> first;
    std::shared_ptr<const int> second;
    bool first_failed = false;
    bool second_failed = false;
    auto a = observe(once, first, first_failed);
    auto b = observe(once, second, second_failed);
    a.start();
    b.start();
    assert(!a.done() && !b.done());
    assert(producer.set_value(42));
    assert(a.done() && b.done());
    assert(!first_failed && !second_failed);
    assert(first && second && *first == 42 && *second == 42);
    assert(first == second);
    assert(!producer.set_value(7));
}

void test_error_reaches_waiter() {
    AsyncOnce<int, std::string> once;
    auto producer = once.producer();
    std::string error;
    bool failed = false;
    auto task = observe_error(once, error, failed);
    task.start();
    assert(producer.set_error("producer failed"));
    assert(task.done());
    assert(!failed && error == "producer failed");
}

void test_cancellation_reaches_waiter() {
    AsyncOnce<int, std::string> once;
    auto producer = once.producer();
    std::string error;
    bool failed = false;
    auto task = observe_error(once, error, failed);
    task.start();
    assert(producer.cancel());
    assert(task.done());
    assert(failed);
}

void test_abandoned_producer_settles_waiter() {
    AsyncOnce<int, std::string> once;
    std::string error;
    bool failed = false;
    auto task = observe_error(once, error, failed);
    task.start();
    {
        auto producer = once.producer();
    }
    assert(task.done());
    assert(failed);
}
} // namespace

int main() {
    test_value_shared_by_waiters();
    test_error_reaches_waiter();
    test_cancellation_reaches_waiter();
    test_abandoned_producer_settles_waiter();
}
