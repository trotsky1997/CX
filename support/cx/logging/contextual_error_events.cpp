// SPDX-License-Identifier: Apache-2.0
#include "contextual_error_events.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cx::logging {
namespace {

bool equal_folded(std::string_view left, std::string_view right) noexcept {
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        const auto a = static_cast<unsigned char>(left[i]);
        const auto b = static_cast<unsigned char>(right[i]);
        if (std::tolower(a) != std::tolower(b)) return false;
    }
    return true;
}

bool is_redacted(std::string_view name, const ErrorRedactionPolicy& policy) noexcept {
    return std::any_of(policy.field_names.begin(), policy.field_names.end(),
                       [&](const std::string& candidate) {
                           return equal_folded(name, candidate);
                       });
}

Field copied_field(const Field& field, const ErrorRedactionPolicy& policy) {
    if (!is_redacted(field.name, policy)) return field;
    return Field{field.name, policy.replacement};
}

std::string error_code_name(const cx::Error& error) {
    return std::string(error.code());
}

Result<Event> build(
    Level level, std::string_view category, std::string_view message,
    const cx::ErrorContext<cx::Error>& error, std::span<const Field> base_fields,
    std::string_view path, const ErrorRedactionPolicy& redaction,
    const Limits& limits, std::source_location source) {
    std::vector<Field> fields;
    fields.reserve(base_fields.size() + error.frames().size() + (path.empty() ? 2 : 3));

    for (const auto& field : base_fields) fields.push_back(copied_field(field, redaction));
    if (!path.empty()) {
        fields.push_back(Field{"error.path", is_redacted("error.path", redaction)
                                              ? FieldValue{redaction.replacement}
                                              : FieldValue{std::string(path)}});
    }

    const auto code = error_code_name(error.cause());
    fields.push_back(Field{"error.code", redaction.redact_error_code||is_redacted("error.code",redaction)
                                               ? FieldValue{redaction.replacement}
                                               : FieldValue{code}});
    fields.push_back(Field{"error.context.truncated", error.truncated()});
    for (std::size_t i = 0; i < error.frames().size(); ++i) {
        const auto& frame = error.frames()[i];
        // Context keys use the same stable names as ErrorContext::format_into.
        static constexpr std::array<std::string_view, 6> key_names{
            "operation", "stage", "byte_offset", "item_index", "limit", "attempt"};
        const auto key_index = static_cast<std::size_t>(frame.key);
        const auto key = key_index < key_names.size() ? key_names[key_index] : "unknown";
        const auto field_name = "error.context." + std::to_string(i) + "." + std::string(key);
        fields.push_back(copied_field(Field{field_name,frame.value},redaction));
    }

    const auto event_message = redaction.redact_error_message
                                   ? redaction.replacement
                                   : std::string(message);
    return make_event(level, category, event_message, fields, limits, source);
}

} // namespace

Result<Event> make_error_event(
    Level level, std::string_view category, std::string_view message,
    const cx::ErrorContext<cx::Error>& error, const ContextLogger& context,
    const ErrorRedactionPolicy& redaction, const Limits& limits,
    std::source_location source) {
    return build(level, category, message, error, context.fields(), {}, redaction, limits, source);
}

Result<std::vector<Event>> make_error_events(
    Level level, std::string_view category, const cx::ErrorAccumulator& errors,
    const ContextLogger& context, const ErrorRedactionPolicy& redaction,
    const Limits& limits, std::source_location source) {
    auto snapshot=errors;
    const auto& entries=snapshot.errors();
    std::vector<Event> events;
    events.reserve(entries.size());
    for (const auto& entry : entries) {
        auto event = build(level, category, entry.error.cause().code(), entry.error,
                           context.fields(), entry.path, redaction, limits, source);
        if (!event) return std::unexpected(event.error());
        events.push_back(std::move(*event));
    }
    return events;
}

} // namespace cx::logging
