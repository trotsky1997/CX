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
    bool entered = false;
    int fail_count = 0;
    bool fail_flush = false;

    Result<void> write(const Event& event) override {
        std::unique_lock lock(mutex);
        entered = true; changed.notify_all();
        changed.wait(lock, [this] { return !hold; });
        if (fail_count > 0) { --fail_count; return std::unexpected(Error{ErrorCode::io, "pending delivery failure"}); }
        if (fail_next) { fail_next = false; return std::unexpected(Error{ErrorCode::io, "fake failure"}); }
        messages.push_back(event.message);
        changed.notify_all();
        return {};
    }
    Result<void> flush() override {
        std::lock_guard lock(mutex);
        if (fail_flush) return std::unexpected(Error{ErrorCode::io, "fake flush failure"});
        return {};
    }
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
    { std::unique_lock lock(target->mutex); target->changed.wait(lock, [&] { return target->entered; }); }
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
void multiple_failures_and_flush_error() {
    auto target = std::make_shared<RecordingSink>();
    { std::lock_guard lock(target->mutex); target->fail_count = 2; target->fail_flush = true; }
    AsyncSink sink(target);
    assert(sink.submit(event("failure one"))->accepted);
    assert(sink.submit(event("failure two"))->accepted);
    auto flush_error = sink.flush();
    assert(!flush_error && flush_error.error().message == "fake flush failure");
    { std::lock_guard lock(target->mutex); target->fail_flush = false; }
    auto first = sink.flush();
    assert(!first && first.error().message == "pending delivery failure");
    assert(sink.stats().failed == 2);
    auto remaining = sink.close();
    assert(!remaining && remaining.error().message == "pending delivery failure");
}
} // namespace

int main() {
    fifo_and_flush();
    overflow_and_drop_status();
    downstream_error_and_close();
    multiple_failures_and_flush_error();
}
