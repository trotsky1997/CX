// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/contextual_error_events.hpp>
#include <cassert>
#include <string>
#include <variant>

int main() {
    using namespace cx;
    using namespace cx::logging;

    // Error is the Core structured error type; context frames remain numeric
    // FieldValue values and redaction is applied before event construction.
    Error error{/* code */ "cx.test.failure", /* message */ "sensitive detail"};
    auto contextual = with_context(error, ContextEntry{ContextKey::byte_offset, 17});
    Logger logger(Level::trace);
    ContextLogger context(logger, "test");
    const Field user{"token", std::string("secret")};
    auto enriched = context.with_fields(std::span<const Field>(&user, 1));
    assert(enriched);

    ErrorRedactionPolicy policy;
    policy.field_names.emplace_back("TOKEN");
    policy.redact_error_message = true;
    auto event = make_error_event(Level::error, "test", "failure", contextual,
                                  *enriched, policy);
    assert(event);
    assert(event->message == "[REDACTED]");
    auto token = std::find_if(event->fields.begin(), event->fields.end(),
                              [](const Field& field) { return field.name == "token"; });
    assert(token != event->fields.end());
    assert(std::get<std::string>(token->value) == "[REDACTED]");
    auto offset = std::find_if(event->fields.begin(), event->fields.end(),
                               [](const Field& field) {
                                   return field.name == "error.context.0.byte_offset";
                               });
    assert(offset != event->fields.end());
    assert(std::get<std::uint64_t>(offset->value) == 17);

    ErrorAccumulator accumulated;
    assert(accumulated.add("z", contextual));
    assert(accumulated.add("a", contextual));
    auto events = make_error_events(Level::warn, "test", accumulated, *enriched, policy);
    assert(events && events->size() == 2);
    assert(std::get<std::string>(events->front().fields.back().value) == "[REDACTED]" ||
           events->front().category == "test");
    return 0;
}
