// SPDX-License-Identifier: Apache-2.0
#include <cx/logging.hpp>
#include <cx/logging/context.hpp>
#include <cx/logging/operation_span.hpp>
#include <cx/logging/ring_sink.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace {
using namespace cx::logging;

static_assert(std::is_same_v<OperationSpan, ScopedOperation>);

void check_string_field(const Field& field, std::string_view expected_name,
                        std::string_view expected_value) {
    CX_CHECK(field.name == expected_name);
    const auto* value = std::get_if<std::string>(&field.value);
    CX_REQUIRE(value != nullptr);
    CX_CHECK(*value == expected_value);
}

CX_TEST("logging_scoped", "operation_span_alias") {
    CX_CHECK((std::is_same_v<OperationSpan, ScopedOperation>));
}

CX_TEST("logging_scoped", "scope_restoration") {
    CX_CHECK(ScopedContextSnapshot::current() == nullptr);

    const std::vector<Field> outer_fields{{"request_id", std::string("req-1")},
                                          {"stage", std::string("outer")}};
    auto outer_snapshot = ContextSnapshot("jobs").with_fields(outer_fields);
    CX_REQUIRE(outer_snapshot);

    const std::vector<Field> inner_fields{{"stage", std::string("inner")},
                                          {"step", std::string("parse")}};
    auto inner_snapshot = outer_snapshot->with_fields(inner_fields);
    CX_REQUIRE(inner_snapshot);

    std::optional<ContextSnapshot> captured;
    {
        ScopedContextSnapshot outer(*outer_snapshot);
        CX_REQUIRE(ScopedContextSnapshot::current() != nullptr);
        CX_CHECK(ScopedContextSnapshot::current()->category() == "jobs");
        CX_REQUIRE(ScopedContextSnapshot::current()->fields().size() == 2);
        check_string_field(ScopedContextSnapshot::current()->fields()[0], "request_id", "req-1");
        check_string_field(ScopedContextSnapshot::current()->fields()[1], "stage", "outer");

        {
            ScopedContextSnapshot inner(*inner_snapshot);
            captured = ScopedContextSnapshot::capture();
            CX_REQUIRE(ScopedContextSnapshot::current() != nullptr);
            CX_CHECK(ScopedContextSnapshot::current()->category() == "jobs");
            CX_REQUIRE(ScopedContextSnapshot::current()->fields().size() == 3);
            check_string_field(ScopedContextSnapshot::current()->fields()[0], "request_id", "req-1");
            check_string_field(ScopedContextSnapshot::current()->fields()[1], "stage", "inner");
            check_string_field(ScopedContextSnapshot::current()->fields()[2], "step", "parse");
        }

        CX_REQUIRE(ScopedContextSnapshot::current() != nullptr);
        CX_CHECK(ScopedContextSnapshot::current()->category() == "jobs");
        CX_REQUIRE(ScopedContextSnapshot::current()->fields().size() == 2);
        check_string_field(ScopedContextSnapshot::current()->fields()[0], "request_id", "req-1");
        check_string_field(ScopedContextSnapshot::current()->fields()[1], "stage", "outer");
    }

    CX_CHECK(ScopedContextSnapshot::current() == nullptr);
    CX_REQUIRE(captured);
    CX_CHECK(captured->category() == "jobs");
    CX_REQUIRE(captured->fields().size() == 3);
    check_string_field(captured->fields()[1], "stage", "inner");
    check_string_field(captured->fields()[2], "step", "parse");

    Logger logger(Level::info);
    auto sink = std::make_shared<RingSink>(2);
    CX_REQUIRE(logger.add_sink(sink));
    auto bound = captured->bind(logger);
    CX_REQUIRE(bound);
    auto delivery = logger.log(Level::info, captured->category(), "captured", captured->fields());
    CX_REQUIRE(delivery);
    CX_CHECK(delivery->accepted);
    CX_CHECK(delivery->delivered == 1);
    const auto events = sink->snapshot();
    CX_REQUIRE(events.size() == 1);
    CX_CHECK(events[0].category == "jobs");
    CX_CHECK(events[0].message == "captured");
    CX_REQUIRE(events[0].fields.size() == 3);
    check_string_field(events[0].fields[1], "stage", "inner");
}

CX_TEST("logging_scoped", "context_logger_propagation") {
    bool threw = false;
    try {
        ContextLogger invalid(std::shared_ptr<Logger>{}, "worker");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CX_CHECK(threw);

    auto logger = std::make_shared<Logger>(Level::info);
    auto sink = std::make_shared<RingSink>(8);
    CX_REQUIRE(logger->add_sink(sink));

    ContextLogger root(logger, "worker");
    CX_CHECK(root.category() == "worker");
    CX_CHECK(root.fields().empty());
    CX_CHECK(root.enabled(Level::info));
    CX_CHECK(!root.enabled(Level::debug));

    const std::vector<Field> base_fields{{"request_id", std::string("req-10")},
                                         {"tenant", std::string("acme")}};
    auto with_base = root.with_fields(base_fields);
    CX_REQUIRE(with_base);

    const std::vector<Field> child_fields{{"tenant", std::string("beta")},
                                          {"attempt", std::string("2")}};
    auto child = with_base->with_fields(child_fields);
    CX_REQUIRE(child);
    CX_REQUIRE(with_base->fields().size() == 2);
    check_string_field(with_base->fields()[1], "tenant", "acme");
    CX_REQUIRE(child->fields().size() == 3);
    check_string_field(child->fields()[0], "request_id", "req-10");
    check_string_field(child->fields()[1], "tenant", "beta");
    check_string_field(child->fields()[2], "attempt", "2");

    const std::vector<Field> call_fields{{"attempt", std::string("3")},
                                         {"unit", std::string("u1")}};
    auto delivery = child->log(Level::info, "running", call_fields);
    CX_REQUIRE(delivery);
    CX_CHECK(delivery->accepted);
    CX_CHECK(delivery->delivered == 1);
    CX_CHECK(delivery->failures.empty());

    ContextLogger borrowed(*logger, "borrowed");
    auto borrowed_delivery = borrowed.log(Level::info, "ping");
    CX_REQUIRE(borrowed_delivery);
    CX_CHECK(borrowed_delivery->delivered == 1);

    const auto events = sink->snapshot();
    CX_REQUIRE(events.size() == 2);
    CX_CHECK(events[0].category == "worker");
    CX_CHECK(events[0].message == "running");
    CX_REQUIRE(events[0].fields.size() == 4);
    check_string_field(events[0].fields[0], "request_id", "req-10");
    check_string_field(events[0].fields[1], "tenant", "beta");
    check_string_field(events[0].fields[2], "attempt", "3");
    check_string_field(events[0].fields[3], "unit", "u1");
    CX_CHECK(events[1].category == "borrowed");
    CX_CHECK(events[1].message == "ping");
}

CX_TEST("logging_scoped", "caller_owned_ring_sink") {
    auto ring = std::make_shared<RingSink>(2);
    CX_CHECK(ring->capacity() == 2);
    CX_CHECK(ring->overwritten() == 0);
    CX_CHECK(ring->snapshot().empty());

    Logger logger(Level::info);
    CX_REQUIRE(logger.add_sink(ring));

    CX_REQUIRE(logger.log(Level::info, "ring", "first"));
    CX_REQUIRE(logger.log(Level::info, "ring", "second"));
    CX_REQUIRE(logger.log(Level::info, "ring", "third"));

    CX_CHECK(ring->overwritten() == 1);
    const auto retained = ring->snapshot();
    CX_REQUIRE(retained.size() == 2);
    CX_CHECK(retained[0].message == "second");
    CX_CHECK(retained[1].message == "third");

    const auto drained = ring->drain();
    CX_REQUIRE(drained.size() == 2);
    CX_CHECK(drained[0].message == "second");
    CX_CHECK(drained[1].message == "third");
    CX_CHECK(ring->snapshot().empty());

    CX_REQUIRE(logger.log(Level::info, "ring", "fourth"));
    CX_CHECK(ring->snapshot().size() == 1);
    ring->clear();
    CX_CHECK(ring->snapshot().empty());
}

} // namespace

CX_TEST("logging_scoped", "layered_fields_and_real_ring_cursor") {
    using namespace cx::logging;
    Logger logger(Level::info);
    auto ring = std::make_shared<RingSink>(3);
    CX_REQUIRE(logger.add_sink(ring));
    const std::vector<Field> outer{{"request", std::string("req-42")}, {"stage", std::string("outer")}};
    const std::vector<Field> scoped{{"stage", std::string("scoped")}};
    const std::vector<Field> explicit_fields{{"stage", std::string("event")}};
    auto delivered = log_with_context_fields(logger, Level::info, "native.scoped", "ready",
        ContextFieldLayers{outer, scoped, explicit_fields});
    CX_REQUIRE(delivered);
    RingCursor cursor;
    auto batch = cursor.poll(*ring, 2);
    CX_REQUIRE(batch.events.size() == 1);
    CX_CHECK(batch.dropped_known && !batch.gap);
    CX_REQUIRE(batch.events[0].fields.size() == 2);
    CX_CHECK(std::get<std::string>(batch.events[0].fields[1].value) == "event");
    CX_CHECK(cursor.poll(*ring, 2).events.empty());
}

CX_TEST("logging_scoped", "owning_event_level_projection") {
    using namespace cx::logging;
    auto ring = std::make_shared<RingSink>(3);
    Logger first(Level::trace), second(Level::trace);
    CX_REQUIRE(first.add_sink(ring));
    CX_REQUIRE(second.add_sink(ring));
    EventLevelProjection projection(2);
    CX_REQUIRE(first.log(Level::info, "native.worker", "started"));
    CX_REQUIRE(second.log(Level::error, "native.worker", "failed"));
    auto initial = projection.poll(*ring);
    CX_CHECK(initial.ingested == 2 && !initial.gap);
    CX_CHECK(projection.count(Level::info, "native.worker") == 1);
    CX_CHECK(projection.count(Level::error, "native.worker") == 1);
    auto owned = projection.snapshot();
    ring->clear();
    CX_CHECK(owned.recent_rows.size() == 2);
    CX_CHECK(owned.recent_rows[1].message == "failed");
    CX_CHECK(projection.poll(*ring).ingested == 0);
    CX_REQUIRE(first.log(Level::warn, "native.worker", "retry"));
    CX_CHECK(projection.poll(*ring).ingested == 1);
    CX_CHECK(projection.counts().retained_rows == 2);
    CX_CHECK(projection.counts().evicted_rows == 1);
}

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
