// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/logger.hpp>
#include <cx/logging/ring_sink.hpp>

#include <cassert>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace cx::logging;

void logger_rollover_and_drain() {
    auto sink = std::make_shared<RingSink>(3);
    Logger logger;
    assert(logger.add_sink(sink));
    for (int i = 0; i != 5; ++i) {
        auto result = logger.log(Level::info, "ring-test", std::to_string(i));
        assert(result && result->accepted);
    }
    auto events = sink->snapshot();
    assert(events.size() == 3);
    assert(events[0].message == "2");
    assert(events[1].message == "3");
    assert(events[2].message == "4");
    assert(sink->overwritten() == 2);

    auto drained = sink->drain();
    assert(drained.size() == 3);
    assert(drained.front().message == "2");
    assert(sink->snapshot().empty());
    assert(sink->overwritten() == 2);
}

void direct_sink_and_zero_capacity() {
    RingSink sink(2);
    Event event;
    event.message = "owned";
    assert(sink.write(event));
    event.message = "changed";
    auto saved = sink.snapshot();
    assert(saved.size() == 1 && saved[0].message == "owned");

    RingSink zero(0);
    auto rejected = zero.write(event);
    assert(!rejected && rejected.error().code == ErrorCode::limit);
    assert(zero.snapshot().empty());
}

void concurrent_writers() {
    constexpr int thread_count = 4;
    constexpr int writes_per_thread = 250;
    constexpr std::size_t capacity = 64;
    RingSink sink(capacity);
    std::vector<std::thread> writers;
    for (int t = 0; t != thread_count; ++t) {
        writers.emplace_back([&, t] {
            for (int i = 0; i != writes_per_thread; ++i) {
                Event event;
                event.sequence = static_cast<std::uint64_t>(t * writes_per_thread + i);
                event.message = std::to_string(event.sequence);
                assert(sink.write(event));
            }
        });
    }
    for (auto& writer : writers) writer.join();

    const auto events = sink.snapshot();
    assert(events.size() == capacity);
    assert(sink.overwritten() == thread_count * writes_per_thread - capacity);
}
} // namespace
