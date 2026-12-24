// SPDX-License-Identifier: Apache-2.0
// Source-only deterministic unit test. Build this file with the logging
// implementation and the project's normal test runner or invoke its main.
#include <cx/logging/operation_span.hpp>

#include <cassert>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace cx::logging;

class RecordingSink final : public Sink {
public:
    std::vector<Event> events;

    Result<void> write(const Event& event) override {
        events.push_back(event);
        return {};
    }
};

const Field* find_field(const Event& event, const std::string& name) {
    for (const auto& field : event.fields)
        if (field.name == name) return &field;
    return nullptr;
}

void run_operation_span_test() {
    auto sink = std::make_shared<RecordingSink>();
    auto logger = std::make_shared<Logger>(Level::trace);
    assert(logger->add_sink(sink));
    ContextLogger base(logger, "compiler");
    const Field request{"request_id", std::string("r-17")};
    auto with_request = base.with_fields(std::span<const Field>(&request, 1));
    assert(with_request);

    using Clock = OperationSpan::Clock;
    const auto start = Clock::time_point{};
    auto current = start;
    {
        const Field phase{"phase", std::string("parse")};
        OperationSpan span(std::move(*with_request), "compile unit",
                           std::span<const Field>(&phase, 1), [&] { return current; });
        assert(!span.finished());
        const auto copied_context = span.snapshot();
        assert(copied_context.category() == "compiler");
        assert(copied_context.fields().size() == 1);

        current += std::chrono::milliseconds(7);
        assert(span.finish(ScopeStatus::failed));
        assert(span.finished());
        assert(!span.finish(ScopeStatus::succeeded));
    }

    assert(sink->events.size() == 2);
    const auto& begin = sink->events[0];
    const auto& end = sink->events[1];
    assert(begin.message == "compile unit");
    assert(end.message == "compile unit");
    assert(find_field(begin, "scope_event"));
    assert(std::get<std::string>(find_field(begin, "scope_event")->value) == "start");
    assert(std::get<std::string>(find_field(end, "scope_event")->value) == "finish");
    assert(std::get<std::string>(find_field(end, "status")->value) == "failed");
    assert(std::get<std::uint64_t>(find_field(end, "duration_ns")->value) == 7000000u);
    assert(std::get<std::string>(find_field(end, "request_id")->value) == "r-17");

    // Destruction emits an abandoned finish event and clamps negative elapsed time.
    auto sink2 = std::make_shared<RecordingSink>();
    auto logger2 = std::make_shared<Logger>(Level::trace);
    assert(logger2->add_sink(sink2));
    Clock::time_point backwards{};
    {
        OperationSpan abandoned(ContextLogger(logger2, "application"), "shutdown", {},
                                [&] { return backwards; });
        backwards -= std::chrono::seconds(1);
    }
    assert(sink2->events.size() == 2);
    assert(std::get<std::string>(find_field(sink2->events[1], "status")->value) == "abandoned");
    assert(std::get<std::uint64_t>(find_field(sink2->events[1], "duration_ns")->value) == 0u);
}
} // namespace

int main() {
    run_operation_span_test();
}
