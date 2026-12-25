// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/async_sink.hpp>
#include <cassert>
#include <array>
#include <latch>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace {
using namespace cx::logging;
class GatedSink final : public Sink {
public:
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false, released = false;
    int writes = 0, flushes = 0;
    Result<void> write(const Event&) override {
        std::unique_lock lock(mutex);
        entered = true;
        changed.notify_all();
        changed.wait(lock, [&] { return released; });
        ++writes;
        return {};
    }
    Result<void> flush() override {
        std::lock_guard lock(mutex);
        ++flushes;
        return {};
    }
};

class GatedFlushSink final : public Sink {
public:
    std::mutex mutex;
    std::condition_variable changed;
    bool flushing = false, release = false;
    unsigned writes = 0, flushes = 0, overlaps = 0;
    Result<void> write(const Event&) override {
        std::lock_guard lock(mutex);
        if (flushing) ++overlaps;
        ++writes;
        return {};
    }
    Result<void> flush() override {
        std::unique_lock lock(mutex);
        if (flushing) ++overlaps;
        flushing = true;
        ++flushes;
        changed.notify_all();
        changed.wait(lock, [&] { return release; });
        flushing = false;
        return {};
    }
};

void downstream_callbacks_serialized() {
    auto child = std::make_shared<GatedFlushSink>();
    AsyncSink sink(child, {1, AsyncOverflow::block});
    assert(sink.submit(Event{})->accepted);
    bool flushed = false;
    std::thread barrier([&] { flushed = sink.flush().has_value(); });
    {
        std::unique_lock lock(child->mutex);
        child->changed.wait(lock, [&] { return child->flushing; });
        assert(child->writes == 1); // original captured barrier is complete
    }
    assert(sink.submit(Event{})->accepted);
    // With capacity one this admission completes only after the worker
    // removes the second item from the queue. While the first downstream
    // flush is gated, that later write must not enter the same child.
    assert(sink.submit(Event{})->accepted);
    {
        std::lock_guard lock(child->mutex);
        assert(child->writes == 1 && child->overlaps == 0);
        child->release = true;
    }
    child->changed.notify_all();
    barrier.join();
    assert(flushed);
    assert(sink.flush() && sink.close());
    assert(child->writes == 3 && child->flushes == 2 && child->overlaps == 0);
    const auto stats = sink.stats();
    assert(stats.accepted == 3 && stats.delivered == 3 && stats.failed == 0 && stats.dropped == 0);
}

void multiple_close_callers(AsyncCloseMode first_mode) {
    auto downstream = std::make_shared<GatedSink>();
    AsyncSink sink(downstream, {1, AsyncOverflow::block});
    assert(sink.submit(Event{})->accepted);
    {
        std::unique_lock lock(downstream->mutex);
        downstream->changed.wait(lock, [&] { return downstream->entered; });
    }
    assert(sink.submit(Event{})->accepted);
    std::array<bool,4> completed{};
    std::thread first([&] { completed[0] = sink.close(first_mode).has_value(); });
    // The blocked admission observes the first close's publication before
    // the worker is released or another caller requests the opposite mode.
    const auto refused = sink.submit(Event{});
    assert(!refused && refused.error().code == ErrorCode::closed);
    const auto later_mode = first_mode == AsyncCloseMode::drain
        ? AsyncCloseMode::cancel : AsyncCloseMode::drain;
    std::latch start(3);
    std::array<std::thread,3> others;
    for (std::size_t i=0; i<others.size(); ++i) {
        others[i] = std::thread([&,i] {
            start.count_down();
            start.wait();
            completed[i+1] = sink.close(later_mode).has_value();
        });
    }
    start.wait();
    {
        std::lock_guard lock(downstream->mutex);
        assert(downstream->writes == 0);
        downstream->released = true;
    }
    downstream->changed.notify_all();
    first.join();
    for (auto& caller : others) caller.join();
    for (bool result : completed) assert(result);
    const auto stats = sink.stats();
    const bool drain = first_mode == AsyncCloseMode::drain;
    assert(stats.accepted == 2 && stats.failed == 0);
    assert(stats.delivered == (drain ? 2u : 1u));
    assert(stats.dropped == (drain ? 0u : 1u));
    assert(downstream->writes == (drain ? 2 : 1));
    assert(sink.close(later_mode)); // already joined; mode remains fixed
}

}
int main() {
    downstream_callbacks_serialized();
    multiple_close_callers(AsyncCloseMode::drain);
    multiple_close_callers(AsyncCloseMode::cancel);
    auto downstream = std::make_shared<GatedSink>();
    AsyncSink sink(downstream, {1, AsyncOverflow::block});
    assert(sink.submit(Event{})->accepted);
    {
        std::unique_lock lock(downstream->mutex);
        downstream->changed.wait(lock, [&] { return downstream->entered; });
    }
    assert(sink.submit(Event{})->accepted); // exactly one pending item
    bool closed = false;
    std::thread closer([&] { closed = sink.close(AsyncCloseMode::cancel).has_value(); });
    const auto refused = sink.submit(Event{}); // can't enter until closing
    assert(!refused && refused.error().code == ErrorCode::closed);
    auto before_completion = sink.flush();
    assert(!before_completion && before_completion.error().code == ErrorCode::cancelled);
    {
        std::lock_guard lock(downstream->mutex);
        assert(downstream->writes == 0 && downstream->flushes == 0);
        downstream->released = true;
    }
    downstream->changed.notify_all();
    closer.join();
    assert(closed);
    const auto stats = sink.stats();
    assert(stats.accepted == 2 && stats.delivered == 1 && stats.dropped == 1 && stats.failed == 0);
    auto after_close = sink.flush();
    assert(!after_close && after_close.error().code == ErrorCode::cancelled);
    assert(downstream->writes == 1 && downstream->flushes == 0);

    // Closing after an already complete write drops nothing; its barrier
    // still reports success instead of falsely labelling all cancel closes.
    auto done = std::make_shared<GatedSink>();
    done->released = true;
    AsyncSink completed(done);
    assert(completed.submit(Event{})->accepted);
    assert(completed.flush());
    assert(completed.close(AsyncCloseMode::cancel));
    assert(completed.flush());
    assert(completed.stats().dropped == 0 && done->writes == 1 && done->flushes == 2);
}
