// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/logging/async_sink.hpp"

#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace cx::logging;

class RecordingSink final : public Sink {
public:
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<std::string> messages;
    bool fail_next = false;
    bool hold = false;

    Result<void> write(const Event& event) override {
        std::unique_lock lock(mutex);
        changed.wait(lock, [this] { return !hold; });
        if (fail_next) { fail_next = false; return std::unexpected(Error{ErrorCode::io, "fake failure"}); }
        messages.push_back(event.message);
        changed.notify_all();
        return {};
    }
    Result<void> flush() override { return {}; }
};

Event event(std::string message) {
    Event e;
    e.message = std::move(message);
    return e;
}

void fifo_and_flush() {
    auto target = std::make_shared<RecordingSink>();
    AsyncSink sink(target, AsyncOptions{8, AsyncOverflow::reject});
    for (int i = 0; i != 4; ++i) assert(sink.submit(event(std::to_string(i)))->accepted);
    assert(sink.flush());
    std::lock_guard lock(target->mutex);
    assert((target->messages == std::vector<std::string>{"0", "1", "2", "3"}));
}

void overflow_and_drop_status() {
    auto target = std::make_shared<RecordingSink>();
    { std::lock_guard lock(target->mutex); target->hold = true; }
    AsyncSink sink(target, AsyncOptions{1, AsyncOverflow::drop_newest});
    assert(sink.submit(event("first"))->accepted);
    // Wait until the worker has removed the first item; it is now in flight.
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(sink.submit(event("second"))->accepted);
    auto dropped = sink.submit(event("third"));
    assert(dropped && dropped->dropped && !dropped->accepted);
    { std::lock_guard lock(target->mutex); target->hold = false; }
    target->changed.notify_all();
    assert(sink.close());
    assert(sink.stats().dropped == 1);
}

void downstream_error_and_close() {
    auto target = std::make_shared<RecordingSink>();
    { std::lock_guard lock(target->mutex); target->fail_next = true; }
    AsyncSink sink(target);
    assert(sink.submit(event("fails"))->accepted);
    assert(sink.submit(event("succeeds"))->accepted);
    assert(!sink.flush());
    const auto stats = sink.stats();
    assert(stats.failed == 1 && stats.delivered == 1);
    assert(sink.close(AsyncCloseMode::drain));
    assert(!sink.submit(event("late")));
}
} // namespace

int main() {
    fifo_and_flush();
    overflow_and_drop_status();
    downstream_error_and_close();
}
