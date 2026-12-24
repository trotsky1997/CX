#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "context.hpp"
#include "context_snapshot.hpp"
#include "event.hpp"
#include "logger.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::logging {

// Identifies which context layer produced the winning value for a field.
enum class FieldLayer : std::uint8_t {
    outer_default,
    scoped,
    explicit_event,
};

// Precedence rule applied when the same field name appears multiple times
// within a layer or across layers (outer_default -> scoped -> explicit_event).
enum class FieldPrecedence : std::uint8_t {
    explicit_wins,
    outer_wins,
    reject_collision,
};

// Ordering rule for a field whose value is replaced on collision.
enum class FieldPositionPolicy : std::uint8_t {
    retain_first,
    winner_order,
};

// Type-compatibility rule applied when colliding entries have the same name.
enum class TypedConflictPolicy : std::uint8_t {
    replace_value,
    reject_type_mismatch,
};

struct ContextFieldMergePolicy {
    FieldPrecedence precedence = FieldPrecedence::explicit_wins;
    FieldPositionPolicy position = FieldPositionPolicy::retain_first;
    TypedConflictPolicy type_conflict = TypedConflictPolicy::replace_value;
};

// Explicit non-owning inputs for the three deterministic context layers.
struct ContextFieldLayers {
    std::span<const Field> outer_default{};
    std::span<const Field> scoped{};
    std::span<const Field> explicit_event{};
};

struct MergedFieldOrigin {
    std::string name;
    FieldLayer winning_layer = FieldLayer::outer_default;
    std::size_t collision_count = 0;
};

// Owning result of merging explicit context layers.
struct MergedContextFields {
    std::vector<Field> fields;
    std::vector<MergedFieldOrigin> origins;
    std::size_t collision_count = 0;

    [[nodiscard]] std::span<const Field> span() const & noexcept { return fields; }
    std::span<const Field> span() const && = delete;
    [[nodiscard]] const Field* find(std::string_view name) const noexcept;
    [[nodiscard]] const MergedFieldOrigin* find_origin(std::string_view name) const noexcept;
    [[nodiscard]] Result<ContextSnapshot> to_snapshot(
        std::string category = {},
        std::size_t limit = Limits{}.max_fields) const;
};

[[nodiscard]] ContextFieldLayers make_context_field_layers(
    const ContextLogger& outer,
    const ContextSnapshot* scoped = nullptr,
    std::span<const Field> explicit_event = {}) noexcept;

[[nodiscard]] ContextFieldLayers make_context_field_layers(
    const ContextSnapshot& outer,
    const ContextSnapshot* scoped = nullptr,
    std::span<const Field> explicit_event = {}) noexcept;

// Explicitly reads ScopedContextSnapshot::current() when requested by caller.
[[nodiscard]] ContextFieldLayers capture_scoped_field_layers(
    std::span<const Field> outer_default,
    std::span<const Field> explicit_event = {}) noexcept;

[[nodiscard]] ContextFieldLayers capture_scoped_field_layers(
    const ContextLogger& outer,
    std::span<const Field> explicit_event = {}) noexcept;

[[nodiscard]] ContextFieldLayers capture_scoped_field_layers(
    const ContextSnapshot& outer,
    std::span<const Field> explicit_event = {}) noexcept;

// Merges outer_default, scoped, and explicit_event into an owning result,
// enforcing limits.max_fields and existing event_limits validation.
[[nodiscard]] Result<MergedContextFields> merge_context_fields(
    const ContextFieldLayers& layers,
    const ContextFieldMergePolicy& policy = {},
    const Limits& limits = {});

// Merges layers into a bounded ContextSnapshot.
[[nodiscard]] Result<ContextSnapshot> merge_context_snapshot(
    std::string category,
    const ContextFieldLayers& layers,
    const ContextFieldMergePolicy& policy = {},
    const Limits& limits = {});

// Builds and validates a new Event with layered context fields via make_event.
[[nodiscard]] Result<Event> make_layered_event(
    Level level,
    std::string_view category,
    std::string_view message,
    const ContextFieldLayers& layers,
    const ContextFieldMergePolicy& policy = {},
    const Limits& limits = {},
    std::source_location source = std::source_location::current());

// Applies outer_default and scoped context fields beneath event.fields as the
// explicit_event layer, then validates the resulting Event against limits.
[[nodiscard]] Result<Event> merge_event_context_fields(
    Event event,
    std::span<const Field> outer_default,
    std::span<const Field> scoped = {},
    const ContextFieldMergePolicy& policy = {},
    const Limits& limits = {});

// Logger integration helpers.
Result<Delivery> log_with_context_fields(
    Logger& logger,
    Level level,
    std::string_view category,
    std::string_view message,
    const ContextFieldLayers& layers,
    const ContextFieldMergePolicy& policy = {},
    std::source_location source = std::source_location::current());

Result<Delivery> log_with_context_fields(
    Logger& logger,
    const ContextLogger& outer,
    Level level,
    std::string_view message,
    const ContextSnapshot* scoped = nullptr,
    std::span<const Field> explicit_event = {},
    const ContextFieldMergePolicy& policy = {},
    std::source_location source = std::source_location::current());

Result<Delivery> emit_layered_event(
    Logger& logger,
    Event event,
    std::span<const Field> outer_default,
    std::span<const Field> scoped = {},
    const ContextFieldMergePolicy& policy = {});

[[nodiscard]] Result<ContextLogger> bind_layered_context(
    Logger& logger,
    std::string category,
    const ContextFieldLayers& layers,
    const ContextFieldMergePolicy& policy = {});

[[nodiscard]] Result<ContextLogger> bind_layered_context(
    std::shared_ptr<Logger> logger,
    std::string category,
    const ContextFieldLayers& layers,
    const ContextFieldMergePolicy& policy = {});

} // namespace cx::logging
