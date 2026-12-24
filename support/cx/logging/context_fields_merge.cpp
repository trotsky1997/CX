// SPDX-License-Identifier: Apache-2.0

#include "context_fields_merge.hpp"

#include <algorithm>
#include <utility>

namespace cx::logging {
namespace {

Result<void> apply_layer(std::span<const Field> layer_fields,
                         FieldLayer layer,
                         const ContextFieldMergePolicy& policy,
                         std::size_t max_fields,
                         MergedContextFields& out) {
    for (const auto& incoming : layer_fields) {
        auto it = std::find_if(out.fields.begin(), out.fields.end(),
            [&](const Field& existing) { return existing.name == incoming.name; });

        if (it == out.fields.end()) {
            if (out.fields.size() >= max_fields) {
                return std::unexpected(Error{ErrorCode::limit, "too many fields"});
            }
            out.fields.push_back(incoming);
            out.origins.push_back(MergedFieldOrigin{incoming.name, layer, 0});
            continue;
        }

        if (policy.precedence == FieldPrecedence::reject_collision) {
            return std::unexpected(
                Error{ErrorCode::invalid_event, "duplicate context field: " + incoming.name});
        }

        const auto idx = static_cast<std::size_t>(it - out.fields.begin());
        if (policy.type_conflict == TypedConflictPolicy::reject_type_mismatch &&
            out.fields[idx].value.index() != incoming.value.index()) {
            return std::unexpected(
                Error{ErrorCode::invalid_event, "conflicting field value type for: " + incoming.name});
        }

        ++out.origins[idx].collision_count;
        ++out.collision_count;

        if (policy.precedence == FieldPrecedence::explicit_wins) {
            if (policy.position == FieldPositionPolicy::winner_order &&
                idx + 1 < out.fields.size()) {
                const auto field_pos = out.fields.begin() +
                    static_cast<std::ptrdiff_t>(idx);
                std::rotate(field_pos, field_pos + 1, out.fields.end());
                out.fields.back().value = incoming.value;

                const auto origin_pos = out.origins.begin() +
                    static_cast<std::ptrdiff_t>(idx);
                std::rotate(origin_pos, origin_pos + 1, out.origins.end());
                out.origins.back().winning_layer = layer;
            } else {
                out.fields[idx].value = incoming.value;
                out.origins[idx].winning_layer = layer;
            }
        }
    }
    return {};
}

} // namespace

const Field* MergedContextFields::find(std::string_view name) const noexcept {
    for (const auto& field : fields) {
        if (field.name == name) {
            return &field;
        }
    }
    return nullptr;
}

const MergedFieldOrigin* MergedContextFields::find_origin(std::string_view name) const noexcept {
    for (const auto& origin : origins) {
        if (origin.name == name) {
            return &origin;
        }
    }
    return nullptr;
}

Result<ContextSnapshot> MergedContextFields::to_snapshot(std::string category,
                                                           std::size_t limit) const {
    return ContextSnapshot(std::move(category)).with_fields(fields, limit);
}

ContextFieldLayers make_context_field_layers(const ContextLogger& outer,
                                             const ContextSnapshot* scoped,
                                             std::span<const Field> explicit_event) noexcept {
    return ContextFieldLayers{
        outer.fields(),
        scoped ? scoped->fields() : std::span<const Field>{},
        explicit_event,
    };
}

ContextFieldLayers make_context_field_layers(const ContextSnapshot& outer,
                                             const ContextSnapshot* scoped,
                                             std::span<const Field> explicit_event) noexcept {
    return ContextFieldLayers{
        outer.fields(),
        scoped ? scoped->fields() : std::span<const Field>{},
        explicit_event,
    };
}

ContextFieldLayers capture_scoped_field_layers(std::span<const Field> outer_default,
                                               std::span<const Field> explicit_event) noexcept {
    const auto* active = ScopedContextSnapshot::current();
    return ContextFieldLayers{
        outer_default,
        active ? active->fields() : std::span<const Field>{},
        explicit_event,
    };
}

ContextFieldLayers capture_scoped_field_layers(const ContextLogger& outer,
                                               std::span<const Field> explicit_event) noexcept {
    return make_context_field_layers(outer, ScopedContextSnapshot::current(), explicit_event);
}

ContextFieldLayers capture_scoped_field_layers(const ContextSnapshot& outer,
                                               std::span<const Field> explicit_event) noexcept {
    return make_context_field_layers(outer, ScopedContextSnapshot::current(), explicit_event);
}

Result<MergedContextFields> merge_context_fields(const ContextFieldLayers& layers,
                                                   const ContextFieldMergePolicy& policy,
                                                   const Limits& limits) {
    MergedContextFields result;
    if (auto r = apply_layer(layers.outer_default, FieldLayer::outer_default,
                             policy, limits.max_fields, result);
        !r) {
        return std::unexpected(r.error());
    }
    if (auto r = apply_layer(layers.scoped, FieldLayer::scoped,
                             policy, limits.max_fields, result);
        !r) {
        return std::unexpected(r.error());
    }
    if (auto r = apply_layer(layers.explicit_event, FieldLayer::explicit_event,
                             policy, limits.max_fields, result);
        !r) {
        return std::unexpected(r.error());
    }

    Event probe;
    probe.fields = std::move(result.fields);
    if (auto valid = event_limits(probe, limits); !valid) {
        return std::unexpected(valid.error());
    }
    result.fields = std::move(probe.fields);
    return result;
}

Result<ContextSnapshot> merge_context_snapshot(std::string category,
                                               const ContextFieldLayers& layers,
                                               const ContextFieldMergePolicy& policy,
                                               const Limits& limits) {
    auto merged = merge_context_fields(layers, policy, limits);
    if (!merged) {
        return std::unexpected(merged.error());
    }
    Event probe;
    probe.category = category;
    probe.fields = merged->fields;
    if (auto valid = event_limits(probe, limits); !valid) {
        return std::unexpected(valid.error());
    }
    return merged->to_snapshot(std::move(category), limits.max_fields);
}

Result<Event> make_layered_event(Level level,
                                 std::string_view category,
                                 std::string_view message,
                                 const ContextFieldLayers& layers,
                                 const ContextFieldMergePolicy& policy,
                                 const Limits& limits,
                                 std::source_location source) {
    auto merged = merge_context_fields(layers, policy, limits);
    if (!merged) {
        return std::unexpected(merged.error());
    }
    return make_event(level, category, message, merged->fields, limits, source);
}

Result<Event> merge_event_context_fields(Event event,
                                           std::span<const Field> outer_default,
                                           std::span<const Field> scoped,
                                           const ContextFieldMergePolicy& policy,
                                           const Limits& limits) {
    const ContextFieldLayers layers{outer_default, scoped, event.fields};
    auto merged = merge_context_fields(layers, policy, limits);
    if (!merged) {
        return std::unexpected(merged.error());
    }
    event.fields = std::move(merged->fields);
    if (auto valid = event_limits(event, limits); !valid) {
        return std::unexpected(valid.error());
    }
    return event;
}

Result<Delivery> log_with_context_fields(Logger& logger,
                                         Level level,
                                         std::string_view category,
                                         std::string_view message,
                                         const ContextFieldLayers& layers,
                                         const ContextFieldMergePolicy& policy,
                                         std::source_location source) {
    auto merged = merge_context_fields(layers, policy, logger.limits());
    if (!merged) {
        return std::unexpected(merged.error());
    }
    return logger.log(level, category, message, merged->fields, source);
}

Result<Delivery> log_with_context_fields(Logger& logger,
                                         const ContextLogger& outer,
                                         Level level,
                                         std::string_view message,
                                         const ContextSnapshot* scoped,
                                         std::span<const Field> explicit_event,
                                         const ContextFieldMergePolicy& policy,
                                         std::source_location source) {
    const auto layers = make_context_field_layers(outer, scoped, explicit_event);
    return log_with_context_fields(
        logger, level, outer.category(), message, layers, policy, source);
}

Result<Delivery> emit_layered_event(Logger& logger,
                                      Event event,
                                      std::span<const Field> outer_default,
                                      std::span<const Field> scoped,
                                      const ContextFieldMergePolicy& policy) {
    auto merged_event = merge_event_context_fields(
        std::move(event), outer_default, scoped, policy, logger.limits());
    if (!merged_event) {
        return std::unexpected(merged_event.error());
    }
    return logger.emit(std::move(*merged_event));
}

Result<ContextLogger> bind_layered_context(Logger& logger,
                                             std::string category,
                                             const ContextFieldLayers& layers,
                                             const ContextFieldMergePolicy& policy) {
    auto merged = merge_context_fields(layers, policy, logger.limits());
    if (!merged) {
        return std::unexpected(merged.error());
    }
    return ContextLogger(logger, std::move(category)).with_fields(merged->fields);
}

Result<ContextLogger> bind_layered_context(std::shared_ptr<Logger> logger,
                                             std::string category,
                                             const ContextFieldLayers& layers,
                                             const ContextFieldMergePolicy& policy) {
    if (!logger) {
        return std::unexpected(Error{ErrorCode::invalid_event, "null logger"});
    }
    auto merged = merge_context_fields(layers, policy, logger->limits());
    if (!merged) {
        return std::unexpected(merged.error());
    }
    return ContextLogger(std::move(logger), std::move(category)).with_fields(merged->fields);
}

} // namespace cx::logging
