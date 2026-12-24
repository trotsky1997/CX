// SPDX-License-Identifier: Apache-2.0

#include <cx/logging.hpp>
#include <cx/logging/context.hpp>
#include <cx/logging/context_snapshot.hpp>
#include <cx/logging/event.hpp>
#include <cx/logging/logger.hpp>

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

using namespace cx::logging;

int g_failures = 0;

void fail(const char* expr, int line) {
    std::cerr << "Test assertion failed at line " << line << ": " << expr << '\n';
    ++g_failures;
}

#define CHECK(expr)         \
    do {                    \
        if (!(expr)) {      \
            fail(#expr, __LINE__); \
            return;         \
        }                   \
    } while (false)

class MemorySink final : public Sink {
public:
    std::vector<Event> events;

    Result<void> write(const Event& event) override {
        events.push_back(event);
        return {};
    }
};

void test_default_explicit_wins_layering_and_typed_values() {
    const std::vector<Field> outer{
        {"service", std::string{"auth"}},
        {"attempt", std::int64_t{1}},
        {"dry_run", true},
        {"marker", std::monostate{}},
    };
    const std::vector<Field> scoped{
        {"attempt", std::int64_t{2}},
        {"tenant_id", std::uint64_t{9001}},
        {"latency_ms", 12.5},
    };
    const std::vector<Field> explicit_event{
        {"attempt", std::int64_t{3}},
        {"dry_run", false},
        {"reason", std::string{"timeout"}},
    };

    const auto merged = merge_context_fields(
        ContextFieldLayers{outer, scoped, explicit_event});
    CHECK(merged.has_value());
    CHECK(merged->collision_count == 3);
    CHECK(merged->fields.size() == 7);

    // First-seen field positions are retained.
    CHECK(merged->fields[0].name == "service");
    CHECK(merged->fields[1].name == "attempt");
    CHECK(merged->fields[2].name == "dry_run");
    CHECK(merged->fields[3].name == "marker");
    CHECK(merged->fields[4].name == "tenant_id");
    CHECK(merged->fields[5].name == "latency_ms");
    CHECK(merged->fields[6].name == "reason");

    // Typed FieldValue alternatives are preserved accurately.
    CHECK(std::get<std::string>(merged->fields[0].value) == "auth");
    CHECK(std::get<std::int64_t>(merged->fields[1].value) == 3);
    CHECK(std::get<bool>(merged->fields[2].value) == false);
    CHECK(std::holds_alternative<std::monostate>(merged->fields[3].value));
    CHECK(std::get<std::uint64_t>(merged->fields[4].value) == 9001u);
    CHECK(std::get<double>(merged->fields[5].value) == 12.5);
    CHECK(std::get<std::string>(merged->fields[6].value) == "timeout");

    const auto* attempt_origin = merged->find_origin("attempt");
    CHECK(attempt_origin != nullptr);
    CHECK(attempt_origin->winning_layer == FieldLayer::explicit_event);
    CHECK(attempt_origin->collision_count == 2);

    const auto* dry_run_origin = merged->find_origin("dry_run");
    CHECK(dry_run_origin != nullptr);
    CHECK(dry_run_origin->winning_layer == FieldLayer::explicit_event);
    CHECK(dry_run_origin->collision_count == 1);

    const auto* tenant_origin = merged->find_origin("tenant_id");
    CHECK(tenant_origin != nullptr);
    CHECK(tenant_origin->winning_layer == FieldLayer::scoped);
    CHECK(tenant_origin->collision_count == 0);
}

void test_outer_wins_precedence_and_within_layer_duplicates() {
    const std::vector<Field> outer{
        {"k", std::string{"outer_first"}},
        {"k", std::string{"outer_second"}},
        {"keep", std::int64_t{10}},
    };
    const std::vector<Field> scoped{
        {"k", std::string{"scoped"}},
        {"scoped_only", std::string{"first_scoped"}},
    };
    const std::vector<Field> explicit_event{
        {"keep", std::int64_t{99}},
        {"scoped_only", std::string{"event_override"}},
        {"event_only", true},
    };

    const ContextFieldMergePolicy outer_policy{
        FieldPrecedence::outer_wins,
        FieldPositionPolicy::retain_first,
        TypedConflictPolicy::replace_value,
    };
    const auto merged = merge_context_fields(
        ContextFieldLayers{outer, scoped, explicit_event}, outer_policy);
    CHECK(merged.has_value());
    CHECK(merged->fields.size() == 4);
    CHECK(merged->collision_count == 4);

    CHECK(std::get<std::string>(merged->find("k")->value) == "outer_first");
    CHECK(std::get<std::int64_t>(merged->find("keep")->value) == 10);
    CHECK(std::get<std::string>(merged->find("scoped_only")->value) == "first_scoped");
    CHECK(std::get<bool>(merged->find("event_only")->value) == true);

    CHECK(merged->find_origin("k")->winning_layer == FieldLayer::outer_default);
    CHECK(merged->find_origin("k")->collision_count == 2);
    CHECK(merged->find_origin("scoped_only")->winning_layer == FieldLayer::scoped);
    CHECK(merged->find_origin("event_only")->winning_layer == FieldLayer::explicit_event);
}

void test_winner_order_position_policy() {
    const std::vector<Field> outer{
        {"a", std::int64_t{1}},
        {"b", std::int64_t{2}},
    };
    const std::vector<Field> scoped{
        {"b", std::int64_t{20}},
        {"c", std::int64_t{30}},
    };
    const std::vector<Field> explicit_event{
        {"a", std::int64_t{100}},
        {"d", std::int64_t{40}},
    };

    const ContextFieldMergePolicy policy{
        FieldPrecedence::explicit_wins,
        FieldPositionPolicy::winner_order,
        TypedConflictPolicy::replace_value,
    };
    const auto merged = merge_context_fields(
        ContextFieldLayers{outer, scoped, explicit_event}, policy);
    CHECK(merged.has_value());
    CHECK(merged->fields.size() == 4);
    CHECK(merged->origins.size() == 4);

    CHECK(merged->fields[0].name == "b");
    CHECK(std::get<std::int64_t>(merged->fields[0].value) == 20);
    CHECK(merged->origins[0].name == "b");
    CHECK(merged->origins[0].winning_layer == FieldLayer::scoped);
    CHECK(merged->origins[0].collision_count == 1);

    CHECK(merged->fields[1].name == "c");
    CHECK(merged->fields[2].name == "a");
    CHECK(std::get<std::int64_t>(merged->fields[2].value) == 100);
    CHECK(merged->origins[2].name == "a");
    CHECK(merged->origins[2].winning_layer == FieldLayer::explicit_event);
    CHECK(merged->origins[2].collision_count == 1);
    CHECK(merged->fields[3].name == "d");
}

void test_reject_collision_and_type_mismatch_policies() {
    const std::vector<Field> outer{{"id", std::int64_t{7}}};
    const std::vector<Field> scoped{{"id", std::int64_t{8}}};
    const std::vector<Field> distinct{{"other", std::string{"ok"}}};

    const ContextFieldMergePolicy reject_dup{
        FieldPrecedence::reject_collision,
        FieldPositionPolicy::retain_first,
        TypedConflictPolicy::replace_value,
    };
    const auto dup_cross = merge_context_fields(
        ContextFieldLayers{outer, scoped, {}}, reject_dup);
    CHECK(!dup_cross.has_value());
    CHECK(dup_cross.error().code == ErrorCode::invalid_event);

    const std::vector<Field> within_dup{
        {"x", true},
        {"x", false},
    };
    const auto dup_within = merge_context_fields(
        ContextFieldLayers{within_dup, {}, {}}, reject_dup);
    CHECK(!dup_within.has_value());
    CHECK(dup_within.error().code == ErrorCode::invalid_event);

    const auto non_colliding = merge_context_fields(
        ContextFieldLayers{outer, distinct, {}}, reject_dup);
    CHECK(non_colliding.has_value());
    CHECK(non_colliding->collision_count == 0);

    const std::vector<Field> typed_conflict{{"id", std::string{"seven"}}};
    const ContextFieldMergePolicy reject_type{
        FieldPrecedence::explicit_wins,
        FieldPositionPolicy::retain_first,
        TypedConflictPolicy::reject_type_mismatch,
    };
    const auto type_err = merge_context_fields(
        ContextFieldLayers{outer, {}, typed_conflict}, reject_type);
    CHECK(!type_err.has_value());
    CHECK(type_err.error().code == ErrorCode::invalid_event);

    // Matching variant type succeeds even with reject_type_mismatch.
    const auto type_ok = merge_context_fields(
        ContextFieldLayers{outer, scoped, {}}, reject_type);
    CHECK(type_ok.has_value());
    CHECK(std::get<std::int64_t>(type_ok->find("id")->value) == 8);
}

void test_bounded_limits_and_event_validation() {
    Limits tight;
    tight.max_fields = 2;
    tight.max_field_bytes = 32;
    tight.max_category_bytes = 16;
    tight.max_message_bytes = 32;

    const std::vector<Field> outer{{"a", std::int64_t{1}}, {"b", std::int64_t{2}}};
    const std::vector<Field> colliding{{"a", std::int64_t{9}}};
    const std::vector<Field> extra{{"c", std::int64_t{3}}};

    // Collision does not increase distinct field count past max_fields.
    const auto within_limit = merge_context_fields(
        ContextFieldLayers{outer, colliding, {}}, {}, tight);
    CHECK(within_limit.has_value());
    CHECK(within_limit->fields.size() == 2);

    // Adding a third distinct field hits max_fields.
    const auto too_many = merge_context_fields(
        ContextFieldLayers{outer, extra, {}}, {}, tight);
    CHECK(!too_many.has_value());
    CHECK(too_many.error().code == ErrorCode::limit);

    // Exceeding max_field_bytes is rejected by event_limits.
    const std::vector<Field> oversized{{"payload", std::string(64, 'z')}};
    const auto too_large = merge_context_fields(
        ContextFieldLayers{oversized, {}, {}}, {}, tight);
    CHECK(!too_large.has_value());
    CHECK(too_large.error().code == ErrorCode::limit);

    // make_layered_event validates message/category limits via make_event.
    const auto bad_category = make_layered_event(
        Level::info, std::string(32, 'c'), "ok",
        ContextFieldLayers{outer, {}, {}}, {}, tight);
    CHECK(!bad_category.has_value());
    CHECK(bad_category.error().code == ErrorCode::limit);
}

void test_owning_result_and_scoped_context_snapshot() {
    MergedContextFields owned;
    {
        std::vector<Field> outer{{"origin", std::string{"outer-owned"}}};
        std::vector<Field> ev{{"request", std::string{"req-123"}}};
        ContextSnapshot scoped_snap("http");
        auto updated = scoped_snap.with_fields(
            std::vector<Field>{{"trace", std::string{"t-9"}}});
        CHECK(updated.has_value());
        ScopedContextSnapshot active(*updated);

        auto merged = merge_context_fields(
            capture_scoped_field_layers(outer, ev));
        CHECK(merged.has_value());
        owned = std::move(*merged);
    }
    // Source vectors and ScopedContextSnapshot are destroyed; result still owns data.
    CHECK(ScopedContextSnapshot::current() == nullptr);
    CHECK(owned.fields.size() == 3);
    CHECK(std::get<std::string>(owned.find("origin")->value) == "outer-owned");
    CHECK(std::get<std::string>(owned.find("trace")->value) == "t-9");
    CHECK(std::get<std::string>(owned.find("request")->value) == "req-123");

    const auto snap = owned.to_snapshot("worker");
    CHECK(snap.has_value());
    CHECK(snap->category() == "worker");
    CHECK(snap->fields().size() == 3);
}

void test_logger_and_event_integration() {
    auto sink = std::make_shared<MemorySink>();
    Logger logger(Level::info);
    CHECK(logger.add_sink(sink).has_value());

    const std::vector<Field> outer{
        {"env", std::string{"prod"}},
        {"component", std::string{"api"}},
    };
    ContextSnapshot scoped_snap("api");
    auto scoped = scoped_snap.with_fields(std::vector<Field>{
        {"component", std::string{"auth"}},
        {"user_id", std::uint64_t{42}},
    });
    CHECK(scoped.has_value());
    ScopedContextSnapshot scope(*scoped);

    const std::vector<Field> explicit_event{
        {"user_id", std::uint64_t{77}},
        {"ok", true},
    };

    const auto delivery = log_with_context_fields(
        logger, Level::warn, "auth.login", "token verified",
        capture_scoped_field_layers(outer, explicit_event));
    CHECK(delivery.has_value());
    CHECK(delivery->accepted);
    CHECK(delivery->delivered == 1);
    CHECK(sink->events.size() == 1);
    CHECK(sink->events[0].level == Level::warn);
    CHECK(sink->events[0].category == "auth.login");
    CHECK(sink->events[0].message == "token verified");
    CHECK(sink->events[0].fields.size() == 4);
    CHECK(std::get<std::string>(sink->events[0].fields[0].value) == "prod");
    CHECK(std::get<std::string>(sink->events[0].fields[1].value) == "auth");
    CHECK(std::get<std::uint64_t>(sink->events[0].fields[2].value) == 77u);
    CHECK(std::get<bool>(sink->events[0].fields[3].value) == true);

    // Disabled level respects Logger's minimum level filtering.
    const auto filtered = log_with_context_fields(
        logger, Level::debug, "auth.login", "suppressed",
        capture_scoped_field_layers(outer, explicit_event));
    CHECK(filtered.has_value());
    CHECK(!filtered->accepted);
    CHECK(sink->events.size() == 1);

    // Existing Event emits with outer/scoped layers beneath event.fields.
    auto base_event = make_event(
        Level::error, "auth.login", "bad signature",
        std::vector<Field>{{"component", std::string{"verifier"}}}, logger.limits());
    CHECK(base_event.has_value());
    const auto emit_res = emit_layered_event(
        logger, std::move(*base_event), outer, scoped->fields());
    CHECK(emit_res.has_value());
    CHECK(emit_res->accepted);
    CHECK(sink->events.size() == 2);
    CHECK(sink->events[1].fields.size() == 3);
    CHECK(std::get<std::string>(sink->events[1].fields[0].value) == "prod");
    CHECK(std::get<std::string>(sink->events[1].fields[1].value) == "verifier");
    CHECK(std::get<std::uint64_t>(sink->events[1].fields[2].value) == 42u);

    // bind_layered_context produces a usable ContextLogger and rejects null shared_ptr.
    auto bound = bind_layered_context(
        logger, "bound.cat", ContextFieldLayers{outer, scoped->fields(), {}});
    CHECK(bound.has_value());
    CHECK(bound->category() == "bound.cat");
    CHECK(bound->fields().size() == 3);
    CHECK(std::get<std::string>(bound->fields()[1].value) == "auth");

    std::shared_ptr<Logger> null_logger;
    auto null_bound = bind_layered_context(
        null_logger, "bound.cat", ContextFieldLayers{outer, {}, {}});
    CHECK(!null_bound.has_value());
    CHECK(null_bound.error().code == ErrorCode::invalid_event);
}

} // namespace

int main() {
    test_default_explicit_wins_layering_and_typed_values();
    test_outer_wins_precedence_and_within_layer_duplicates();
    test_winner_order_position_policy();
    test_reject_collision_and_type_mismatch_policies();
    test_bounded_limits_and_event_validation();
    test_owning_result_and_scoped_context_snapshot();
    test_logger_and_event_integration();

    if (g_failures != 0) {
        std::cerr << g_failures << " test assertion(s) failed.\n";
        return 1;
    }
    return 0;
}
