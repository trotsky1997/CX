// SPDX-License-Identifier: Apache-2.0
#include <cx/logging.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace {
using namespace cx::logging;

CX_TEST(logging, structured_delivery) {
    Logger logger(Level::info);
    auto sink = std::make_shared<MemorySink>(4);
    CX_REQUIRE(logger.add_sink(sink));

    const std::vector<Field> fields{{"request_id", std::string("req-17")},
                                    {"component", std::string("worker")}};
    auto filtered = logger.log(Level::debug, "jobs", "starting", fields);
    CX_REQUIRE(filtered);
    CX_CHECK(!filtered->accepted);
    CX_CHECK(sink->snapshot().empty());

    auto result = logger.log(Level::info, "jobs", "completed", fields);
    CX_REQUIRE(result);
    CX_CHECK(result->accepted);
    CX_CHECK(result->delivered == 1);
    CX_CHECK(result->failures.empty());
    const auto events = sink->snapshot();
    CX_REQUIRE(events.size() == 1);
    CX_CHECK(events[0].category == "jobs");
    CX_CHECK(events[0].message == "completed");
    CX_REQUIRE(events[0].fields.size() == 2);
    CX_CHECK(events[0].fields[0].name == "request_id");
    const auto* id = std::get_if<std::string>(&events[0].fields[0].value);
    CX_REQUIRE(id != nullptr);
    CX_CHECK(*id == "req-17");
}

CX_TEST(logging, sink_failure_is_reported) {
    Logger logger;
    auto full = std::make_shared<MemorySink>(1);
    auto healthy = std::make_shared<MemorySink>(4);
    CX_REQUIRE(logger.add_sink(full));
    CX_REQUIRE(logger.add_sink(healthy));
    auto first = logger.log(Level::info, "jobs", "first");
    CX_REQUIRE(first);
    CX_CHECK(first->delivered == 2);
    auto second = logger.log(Level::error, "jobs", "failed");
    CX_REQUIRE(second);
    CX_CHECK(second->accepted);
    CX_CHECK(second->delivered == 1);
    CX_CHECK(second->failures.size() == 1);
    CX_CHECK(full->snapshot().size() == 1);
    CX_CHECK(healthy->snapshot().size() == 2);
}

CX_TEST(logging, context_snapshot_owns_and_overlays_fields) {
    ContextSnapshot original("jobs");
    {
        std::vector<Field> fields{{"request_id", std::string("original")},
                                  {"tenant", std::string("alpha")}};
        auto snapshot = original.with_fields(fields);
        CX_REQUIRE(snapshot);
        original = *snapshot;
        fields[0].value = std::string("changed");
    }
    const std::vector<Field> overrides{{"request_id", std::string("replacement")}};
    auto merged = original.with_fields(overrides);
    CX_REQUIRE(merged);
    CX_CHECK(merged->category() == "jobs");
    CX_REQUIRE(merged->fields().size() == 2);
    CX_CHECK(merged->fields()[0].name == "request_id");
    const auto* replacement = std::get_if<std::string>(&merged->fields()[0].value);
    CX_REQUIRE(replacement != nullptr);
    CX_CHECK(*replacement == "replacement");
    const auto* previous = std::get_if<std::string>(&original.fields()[0].value);
    CX_REQUIRE(previous != nullptr);
    CX_CHECK(*previous == "original");
    CX_CHECK(!original.with_fields(overrides, 1));

    Logger logger;
    auto sink = std::make_shared<MemorySink>(2);
    CX_REQUIRE(logger.add_sink(sink));
    auto bound = merged->bind(logger);
    CX_REQUIRE(bound);
    auto delivery = logger.log(Level::info, merged->category(), "snapshot", merged->fields());
    CX_REQUIRE(delivery);
    CX_CHECK(delivery->delivered == 1);
    CX_CHECK(sink->snapshot().size() == 1);
}

CX_TEST(logging, scoped_snapshot_restores_previous_context) {
    CX_CHECK(ScopedContextSnapshot::current() == nullptr);
    std::optional<ContextSnapshot> captured;
    {
        ScopedContextSnapshot outer(ContextSnapshot{"outer"});
        {
            ScopedContextSnapshot inner(ContextSnapshot{"inner"});
            captured = ScopedContextSnapshot::capture();
            CX_REQUIRE(captured);
            CX_CHECK(captured->category() == "inner");
        }
        CX_REQUIRE(ScopedContextSnapshot::current() != nullptr);
        CX_CHECK(ScopedContextSnapshot::current()->category() == "outer");
    }
    CX_CHECK(ScopedContextSnapshot::current() == nullptr);
    CX_REQUIRE(captured);
    CX_CHECK(captured->category() == "inner");
}

CX_TEST(logging, redaction_preserves_original_and_drops_secrets) {
    auto sink = std::make_shared<MemorySink>(4);
    RedactionOptions options;
    options.fields.push_back({"token", std::nullopt});
    options.fields.push_back({"email", FieldValue{std::string("[redacted]")}});
    options.messages.push_back({"auth", "[redacted message]"});
    auto redactor = RedactingSink::create(sink, options);
    CX_REQUIRE(redactor);
    Logger logger;
    CX_REQUIRE(logger.add_sink(*redactor));
    const std::vector<Field> fields{{"token", std::string("secret")},
                                    {"email", std::string("user@example.test")},
                                    {"action", std::string("login")}};
    auto delivery = logger.log(Level::error, "auth", "secret message", fields);
    CX_REQUIRE(delivery);
    CX_CHECK(delivery->delivered == 1);
    const auto events = sink->snapshot();
    CX_REQUIRE(events.size() == 1);
    CX_CHECK(events[0].message == "[redacted message]");
    CX_REQUIRE(events[0].fields.size() == 2);
    CX_CHECK(events[0].fields[0].name == "email");
    const auto* email = std::get_if<std::string>(&events[0].fields[0].value);
    CX_REQUIRE(email != nullptr);
    CX_CHECK(*email == "[redacted]");
    CX_CHECK(events[0].fields[1].name == "action");
    const auto* original = std::get_if<std::string>(&fields[1].value);
    CX_REQUIRE(original != nullptr);
    CX_CHECK(*original == "user@example.test");

    auto other = logger.log(Level::info, "public", "visible");
    CX_REQUIRE(other);
    const auto both = sink->snapshot();
    CX_REQUIRE(both.size() == 2);
    CX_CHECK(both[1].message == "visible");
}

CX_TEST(logging, redaction_rejects_invalid_configuration) {
    CX_CHECK(!RedactingSink::create(nullptr));
    auto sink = std::make_shared<MemorySink>(1);
    RedactionOptions duplicate;
    duplicate.fields.push_back({"token", std::nullopt});
    duplicate.fields.push_back({"token", std::nullopt});
    CX_CHECK(!RedactingSink::create(sink, duplicate));
    RedactionOptions empty;
    empty.messages.push_back({"", "hidden"});
    CX_CHECK(!RedactingSink::create(sink, empty));
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
