// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/logging/reconfigurable_sink.hpp"
#include "../support/cx/logging/ring_sink.hpp"

#include <atomic>
#include <cassert>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace cx::logging;

namespace {

Event make_event(Level level) {
    Event event{};
    event.level = level;
    return event;
}

// Counts flushes while retaining real events in a RingSink.
class ObservedRing final : public Sink {
public:
    RingSink ring{1024};
    unsigned flushes = 0;
    bool reject_flush = false;

    Result<void> write(const Event& event) override {
        return ring.write(event);
    }
    Result<void> flush() override {
        ++flushes;
        if (reject_flush) return std::unexpected(Error{ErrorCode::io, "flush refused"});
        return {};
    }
};

void test_switch_and_filter() {
    auto first = std::make_shared<ObservedRing>();
    auto second = std::make_shared<ObservedRing>();
    ReconfigurableSink sink(first, Level::info);

    auto filtered = sink.write_selected(make_event(Level::debug));
    assert(!filtered.selected && static_cast<bool>(filtered.result));
    auto accepted = sink.write_selected(make_event(Level::info));
    assert(accepted.selected && static_cast<bool>(accepted.result));
    assert(first->ring.snapshot().size() == 1);

    auto changed = sink.reconfigure(second, Level::error);
    assert(static_cast<bool>(changed));
    assert(first->flushes == 1);
    assert(!sink.enabled(Level::info));
    assert(sink.enabled(Level::error));
    auto ignored = sink.write(make_event(Level::info));
    assert(static_cast<bool>(ignored));
    auto written = sink.write(make_event(Level::error));
    assert(static_cast<bool>(written));
    assert(second->ring.snapshot().size() == 1);
    auto flushed = sink.flush();
    assert(static_cast<bool>(flushed));
    assert(second->flushes == 1);

    auto same = sink.reconfigure(second, Level::debug);
    assert(static_cast<bool>(same));
    assert(second->flushes == 1);
    assert(sink.enabled(Level::debug));
}

void test_ownership_and_null() {
    bool rejected = false;
    try {
        ReconfigurableSink invalid(nullptr);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    auto first = std::make_shared<ObservedRing>();
    std::weak_ptr<Sink> previous = first;
    ReconfigurableSink sink(first);
    first.reset();
    assert(!previous.expired());
    rejected = false;
    try {
        auto result = sink.reconfigure(nullptr, Level::error);
        (void)result;
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected && !previous.expired());
    auto result = sink.reconfigure(std::make_shared<ObservedRing>(), Level::info);
    assert(static_cast<bool>(result));
    assert(previous.expired());
}

void test_failed_switch_keeps_configuration_and_owner() {
    auto old = std::make_shared<ObservedRing>();
    auto next = std::make_shared<ObservedRing>();
    std::weak_ptr<ObservedRing> retired = old;
    ReconfigurableSink sink(old, Level::info);
    old->reject_flush = true;
    auto rejected = sink.reconfigure(next, Level::error);
    assert(!rejected && rejected.error().code == ErrorCode::io);
    assert(rejected.error().message == "flush refused");
    assert(old->flushes == 1 && sink.minimum() == Level::info);
    auto remains = sink.write_selected(make_event(Level::info));
    assert(remains.selected && remains.result);
    assert(old->ring.snapshot().size() == 1 && next->ring.snapshot().empty());

    old->reject_flush = false;
    old.reset();
    assert(!retired.expired());
    auto accepted = sink.reconfigure(next, Level::error);
    assert(accepted && retired.expired());
    assert(sink.minimum() == Level::error);
    auto filtered = sink.write_selected(make_event(Level::info));
    assert(!filtered.selected && filtered.result);
    auto delivered = sink.write_selected(make_event(Level::error));
    assert(delivered.selected && delivered.result);
    assert(next->ring.snapshot().size() == 1);
}
void test_concurrent_switches() {
    auto first = std::make_shared<RingSink>(4096);
    auto second = std::make_shared<RingSink>(4096);
    ReconfigurableSink sink(first, Level::info);
    constexpr unsigned writers = 4;
    constexpr unsigned per_writer = 500;
    std::atomic<bool> start{false};
    std::atomic<unsigned> failures{0};
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < writers; ++i) {
        threads.emplace_back([&] {
            while (!start.load()) {
                std::this_thread::yield();
            }
            for (unsigned j = 0; j < per_writer; ++j) {
                auto result = sink.write_selected(make_event(Level::info));
                if (!result.selected || !result.result) {
                    ++failures;
                }
            }
        });
    }
    threads.emplace_back([&] {
        start.store(true);
        for (unsigned i = 0; i < 200; ++i) {
            std::shared_ptr<Sink> next = (i % 2 == 0) ? second : first;
            if (!sink.reconfigure(next, Level::info)) {
                ++failures;
            }
        }
    });
    for (auto& thread : threads) {
        thread.join();
    }
    assert(failures.load() == 0);
    assert(first->snapshot().size() + second->snapshot().size() ==
           writers * per_writer);
}

} // namespace

int main() {
    test_switch_and_filter();
    test_ownership_and_null();
    test_concurrent_switches();
    test_failed_switch_keeps_configuration_and_owner();
}
