// SPDX-License-Identifier: Apache-2.0
#include <cx/test/event_listener.hpp>
#include <cx/test/jsonl_report.hpp>

#include <sstream>
#include <string>
#include <vector>

namespace {
using namespace cx::test;

struct Notification {
    enum class Kind { start, failure, end };
    Kind kind;
    std::string id;
    std::size_t repetition;
    std::optional<Event> event;
    std::optional<Status> status;
};

class RecordingListener final : public EventListener {
public:
    std::vector<Notification> notifications;

    void on_start(const TestInfo& info, std::size_t repetition) override {
        notifications.push_back({Notification::Kind::start, info.id, repetition, {}, {}});
    }
    void on_failure(const TestInfo& info, std::size_t repetition, const Event& event) override {
        notifications.push_back({Notification::Kind::failure, info.id, repetition, event, {}});
    }
    void on_end(const TestResult& result) override {
        notifications.push_back({Notification::Kind::end, result.info.id, result.repetition,
                                 {}, result.status});
    }
};

CX_TEST("EventListener", "RealCasesPreserveResults") {
    Registry local;
    local.add_function("listener", "pass", [](Context& context) {
        context.check(true, "true");
    });
    local.add_function("listener", "fail", [](Context& context) {
        context.check(false, "false", SourceLocation::current(), "expected failure");
    });
    local.add_function("listener", "skip", [](Context& context) {
        context.skip("not available");
    });
    local.add_function("listener", "throw", [](Context&) {
        throw std::runtime_error("test exception");
    });
    RunOptions options;
    options.repeat = 2;
    RecordingListener listener;
    const auto result = run_with_listener(local, listener, options);
    CX_REQUIRE(result.tests.size() == 8);
    CX_CHECK(result.passed == 2);
    CX_CHECK(result.failed == 4);
    CX_CHECK(result.skipped == 2);
    CX_CHECK(result.exit_code() == 1);
    std::size_t index = 0;
    for (const auto& test : result.tests) {
        CX_REQUIRE(index < listener.notifications.size());
        const auto& start = listener.notifications[index++];
        CX_CHECK(start.kind == Notification::Kind::start);
        CX_CHECK(start.id == test.info.id);
        CX_CHECK(start.repetition == test.repetition);
        for (const auto& event : test.events) {
            if (event.kind != EventKind::exception &&
                !(event.kind == EventKind::assertion && !event.passed)) continue;
            CX_REQUIRE(index < listener.notifications.size());
            const auto& failure = listener.notifications[index++];
            CX_CHECK(failure.kind == Notification::Kind::failure);
            CX_CHECK(failure.id == test.info.id);
            CX_CHECK(failure.repetition == test.repetition);
            CX_REQUIRE(failure.event.has_value());
            CX_CHECK(failure.event->kind == event.kind);
            CX_CHECK(failure.event->message == event.message);
        }
        CX_REQUIRE(index < listener.notifications.size());
        const auto& end = listener.notifications[index++];
        CX_CHECK(end.kind == Notification::Kind::end);
        CX_CHECK(end.id == test.info.id);
        CX_CHECK(end.repetition == test.repetition);
        CX_CHECK(end.status == test.status);
    }
    CX_CHECK(index == listener.notifications.size());
    std::ostringstream report;
    write_jsonl_report(report, result);
    CX_CHECK(report.str() == format_jsonl_report(result));
}

CX_TEST("EventListener", "EmptyResultsProduceNoCallbacks") {
    RecordingListener listener;
    notify_results(RunResult{}, listener);
    CX_CHECK(listener.notifications.empty());
}

CX_TEST("EventListener", "FilterAndFailFastArePreserved") {
    Registry local;
    local.add_function("listener", "fail", [](Context& context) {
        context.fail("failure");
    });
    local.add_function("listener", "pass", [](Context&) {});
    RunOptions options;
    options.filter = [](const TestInfo& info) { return info.name == "fail"; };
    options.fail_fast = true;
    RecordingListener listener;
    const auto result = run_with_listener(local, listener, options);
    CX_REQUIRE(result.tests.size() == 1);
    CX_CHECK(result.failed == 1);
    CX_REQUIRE(listener.notifications.size() == 3);
    CX_CHECK(listener.notifications[0].kind == Notification::Kind::start);
    CX_CHECK(listener.notifications[1].kind == Notification::Kind::failure);
    CX_CHECK(listener.notifications[2].kind == Notification::Kind::end);
}
} // namespace
