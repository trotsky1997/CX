// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/context_snapshot.hpp>

#include <array>
#include <cstdlib>
#include <future>
#include <iostream>
#include <string>
#include <thread>
#include <variant>
#include <vector>

using namespace cx::logging;

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::abort();
    }
}

void check_field(std::span<const Field> fields, std::size_t index,
                 const std::string& name, const std::string& value) {
    check(index < fields.size(), "missing field");
    check(fields[index].name == name, "unexpected field name or order");
    const auto* text = std::get_if<std::string>(&fields[index].value);
    check(text && *text == value, "unexpected field value");
}

void test_ownership_and_merge() {
    ContextSnapshot snapshot("worker");
    {
        std::vector<Field> input{
            {"request", std::string("original")},
            {"phase", std::string("start")},
            {"request", std::string("updated")}
        };
        auto result = snapshot.with_fields(input, 2);
        check(result.has_value(), "initial merge failed");
        snapshot = std::move(*result);
        input[0].name = "changed";
        input[1].value = std::string("changed");
    }
    check(snapshot.category() == "worker", "category changed");
    check(snapshot.fields().size() == 2, "duplicate field retained");
    check_field(snapshot.fields(), 0, "request", "updated");
    check_field(snapshot.fields(), 1, "phase", "start");

    const std::array<Field, 3> extra{{
        {"phase", std::string("finish")},
        {"task", std::string("42")},
        {"request", std::string("final")}
    }};
    auto merged = snapshot.with_fields(extra, 3);
    check(merged.has_value(), "overlay failed");
    check(merged->fields().size() == 3, "wrong merged field count");
    check_field(merged->fields(), 0, "request", "final");
    check_field(merged->fields(), 1, "phase", "finish");
    check_field(merged->fields(), 2, "task", "42");
    check_field(snapshot.fields(), 1, "phase", "start");

    auto rejected = snapshot.with_fields(extra, 2);
    check(!rejected && rejected.error().code == ErrorCode::limit, "limit not enforced");
    check_field(snapshot.fields(), 0, "request", "updated");

    ContextSnapshot other("other");
    auto overlay = other.with_fields(extra, 3);
    check(overlay.has_value(), "overlay creation failed");
    auto combined = snapshot.merge(*overlay, 3);
    check(combined.has_value(), "snapshot merge failed");
    check(combined->category() == "worker", "merge changed base category");
    check_field(combined->fields(), 2, "task", "42");
}

void test_scopes_and_transfer() {
    check(!ScopedContextSnapshot::capture(), "unexpected initial context");
    ContextSnapshot base("parent");
    const std::array<Field, 1> fields{{{"request", std::string("abc")}}};
    auto prepared = base.with_fields(fields);
    check(prepared.has_value(), "context creation failed");
    {
        ScopedContextSnapshot outer(*prepared);
        auto captured = ScopedContextSnapshot::capture();
        check(captured.has_value(), "capture failed");
        {
            ScopedContextSnapshot inner(ContextSnapshot("inner"));
            check(ScopedContextSnapshot::current()->category() == "inner", "inner scope missing");
        }
        check(ScopedContextSnapshot::current()->category() == "parent", "outer scope not restored");

        auto worker = std::async(std::launch::async, [snapshot = *captured] {
            check(!ScopedContextSnapshot::current(), "context leaked across threads");
            {
                ScopedContextSnapshot scope(snapshot);
                const auto* current = ScopedContextSnapshot::current();
                check(current && current->category() == "parent", "worker context missing");
                check_field(current->fields(), 0, "request", "abc");
                try {
                    ScopedContextSnapshot nested(ContextSnapshot("temporary"));
                    throw 1;
                } catch (int) {
                }
                check(ScopedContextSnapshot::current()->category() == "parent", "exception restoration failed");
            }
            check(!ScopedContextSnapshot::current(), "worker context not cleared");
        });
        worker.get();
        check(ScopedContextSnapshot::current()->category() == "parent", "worker changed parent context");
    }
    check(!ScopedContextSnapshot::current(), "outer context not cleared");
}

class RecordingSink final : public Sink {
public:
    std::vector<Event> events;
    Result<void> write(const Event& event) override {
        events.push_back(event);
        return {};
    }
};

void test_logger_binding() {
    Logger logger;
    auto sink = std::make_shared<RecordingSink>();
    check(logger.add_sink(sink).has_value(), "sink registration failed");
    ContextLogger context(logger, "jobs");
    const std::array<Field, 1> fields{{{"job", std::string("build")}};
    auto child = context.with_fields(fields);
    check(child.has_value(), "context creation failed");
    ContextSnapshot snapshot(*child);
    auto bound = snapshot.bind(logger);
    check(bound.has_value(), "logger binding failed");
    auto delivery = bound->log(Level::info, "started");
    check(delivery.has_value() && delivery->delivered == 1, "log delivery failed");
    check(sink->events.size() == 1, "unexpected event count");
    check(sink->events[0].category == "jobs", "bound category missing");
    check_field(sink->events[0].fields, 0, "job", "build");
    auto null_binding = snapshot.bind(std::shared_ptr<Logger>{});
    check(!null_binding && null_binding.error().code == ErrorCode::invalid_event,
          "null logger accepted");
}

} // namespace

int main() {
    test_ownership_and_merge();
    test_scopes_and_transfer();
    test_logger_binding();
}
