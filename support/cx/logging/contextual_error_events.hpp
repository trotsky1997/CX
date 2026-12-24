#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "context.hpp"
#include <cx/core/error_accumulation.hpp>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::logging {

// Field names are matched case-insensitively. A matching field is retained
// with the configured replacement string; its original value is never copied.
struct ErrorRedactionPolicy {
    std::vector<std::string> field_names;
    std::string replacement = "[REDACTED]";
    bool redact_error_message = false;
    bool redact_error_code = false;
};

// Creates one event for a structured error, retaining native FieldValue kinds
// for context metadata. ErrorContext's bounded structured context is emitted
// as typed fields rather than being serialized into the event message.
Result<Event> make_error_event(
    Level level,
    std::string_view category,
    std::string_view message,
    const cx::ErrorContext<cx::Error>& error,
    const ContextLogger& context,
    const ErrorRedactionPolicy& redaction = {},
    const Limits& limits = {},
    std::source_location source = std::source_location::current());

// Creates one event per accumulated error in deterministic path order. Each
// event carries the supplied ContextLogger fields plus its path and structured
// error context. The accumulator is read through its sorting accessor.
Result<std::vector<Event>> make_error_events(
    Level level,
    std::string_view category,
    const cx::ErrorAccumulator& errors,
    const ContextLogger& context,
    const ErrorRedactionPolicy& redaction = {},
    const Limits& limits = {},
    std::source_location source = std::source_location::current());

} // namespace cx::logging
