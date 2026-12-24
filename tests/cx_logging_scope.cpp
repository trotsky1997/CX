#include <cx/logging/scope.hpp>
#include <cx/logging/sinks.hpp>

#include <cassert>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace cx::logging;

int main() {
    auto logger = std::make_shared<Logger>(Level::trace);
    auto sink = std::make_shared<MemorySink>(32);
    assert(logger->add_sink(sink));
    ContextLogger context(logger, "test");
    auto now = ScopedOperation::Clock::time_point{};
    auto clock = [&now] { return now; };

    {
        ScopedOperation scope(context, "move", {}, clock);
        now += std::chrono::nanoseconds(42);
        ScopedOperation moved(std::move(scope));
        Field detail{"detail", std::string("ok")};
        assert(moved.finish(ScopeStatus::succeeded, std::span<const Field>(&detail, 1)));
        assert(moved.finished());
        assert(!moved.finish(ScopeStatus::failed));
    }
    auto events = sink->snapshot();
    assert(events.size() == 2);
    assert(events[0].message == "move");
    assert(events[0].fields[0].name == "scope_event");
    assert(std::get<std::string>(events[0].fields[0].value) == "start");
    assert(std::get<std::string>(events[1].fields[1].value) == "succeeded");
    assert(std::get<std::uint64_t>(events[1].fields[2].value) == 42);

    sink->clear();
    { ScopedOperation abandoned(context, "abandoned", {}, clock); }
    events = sink->snapshot();
    assert(events.size() == 2);
    assert(std::get<std::string>(events[1].fields[1].value) == "abandoned");

    auto full_logger = std::make_shared<Logger>(Level::trace);
    auto full_sink = std::make_shared<MemorySink>(1);
    assert(full_logger->add_sink(full_sink));
    ContextLogger full_context(full_logger, "test");
    { ScopedOperation best_effort(full_context, "full", {}, clock); }
    assert(full_sink->snapshot().size() == 1);

    bool threw = false;
    try {
        auto null_logger = std::shared_ptr<Logger>{};
        ContextLogger invalid(null_logger, "test");
    } catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
}
