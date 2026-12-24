// SPDX-License-Identifier: Apache-2.0
#include "redacting_sink.hpp"

#include <algorithm>
#include <new>
#include <utility>

namespace cx::logging {

RedactingSink::RedactingSink(std::shared_ptr<Sink> sink, RedactionOptions options)
    : sink_(std::move(sink)), options_(std::move(options)) {}

Result<std::shared_ptr<RedactingSink>> RedactingSink::create(
    std::shared_ptr<Sink> sink, RedactionOptions options) {
    if (!sink)
        return std::unexpected(Error{ErrorCode::invalid_event, "redacting sink requires a downstream sink"});

    for (std::size_t i = 0; i < options.fields.size(); ++i) {
        const auto& rule = options.fields[i];
        if (rule.name.empty())
            return std::unexpected(Error{ErrorCode::invalid_event, "empty field redaction name"});
        if (rule.replacement && rule.replacement->valueless_by_exception())
            return std::unexpected(Error{ErrorCode::invalid_event, "valueless field redaction replacement"});
        for (std::size_t j = 0; j < i; ++j) {
            if (options.fields[j].name == rule.name)
                return std::unexpected(Error{ErrorCode::invalid_event, "duplicate field redaction name"});
        }
    }
    for (std::size_t i = 0; i < options.messages.size(); ++i) {
        const auto& rule = options.messages[i];
        if (rule.category.empty())
            return std::unexpected(Error{ErrorCode::invalid_event, "empty message redaction category"});
        for (std::size_t j = 0; j < i; ++j) {
            if (options.messages[j].category == rule.category)
                return std::unexpected(Error{ErrorCode::invalid_event, "duplicate message redaction category"});
        }
    }

    try {
        return std::shared_ptr<RedactingSink>(new RedactingSink(std::move(sink), std::move(options)));
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "could not allocate redacting sink"});
    }
}

Result<void> RedactingSink::write(const Event& event) {
    if (options_.fields.empty() && options_.messages.empty())
        return sink_->write(event);

    Event redacted;
    try {
        redacted.time = event.time;
        redacted.sequence = event.sequence;
        redacted.level = event.level;
        redacted.category = event.category;
        redacted.source = event.source;

        const auto message = std::find_if(options_.messages.begin(), options_.messages.end(),
            [&](const MessageRedaction& rule) { return rule.category == event.category; });
        if (message == options_.messages.end())
            redacted.message = event.message;
        else
            redacted.message = message->replacement;

        redacted.fields.reserve(event.fields.size());
        for (const auto& field : event.fields) {
            const auto rule = std::find_if(options_.fields.begin(), options_.fields.end(),
                [&](const FieldRedaction& candidate) { return candidate.name == field.name; });
            if (rule == options_.fields.end())
                redacted.fields.push_back(field);
            else if (rule->replacement)
                redacted.fields.push_back(Field{field.name, *rule->replacement});
        }
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "could not allocate redacted event"});
    }
    return sink_->write(redacted);
}

Result<void> RedactingSink::flush() {
    return sink_->flush();
}

} // namespace cx::logging
