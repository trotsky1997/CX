// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/logging/redacting_sink.hpp"
#include "../support/cx/logging/sinks.hpp"

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <utility>

namespace {
using namespace cx::logging;

int failures = 0;
void check(bool condition, const char* description) {
    if (!condition) {
        std::cerr << description << '\n';
        ++failures;
    }
}

bool same_event(const Event& a, const Event& b) {
    if (a.time != b.time || a.sequence != b.sequence || a.level != b.level ||
        a.category != b.category || a.message != b.message ||
        a.source.file != b.source.file || a.source.function != b.source.function ||
        a.source.line != b.source.line || a.source.column != b.source.column ||
        a.fields.size() != b.fields.size()) return false;
    for (std::size_t i = 0; i < a.fields.size(); ++i) {
        if (a.fields[i].name != b.fields[i].name || a.fields[i].value != b.fields[i].value)
            return false;
    }
    return true;
}

class FlushProbe final : public Sink {
public:
    int writes = 0;
    int flushes = 0;
    Result<void> write(const Event&) override {
        ++writes;
        return std::unexpected(Error{ErrorCode::full, "write rejected"});
    }
    Result<void> flush() override {
        ++flushes;
        return std::unexpected(Error{ErrorCode::io, "flush rejected"});
    }
};

void test_redaction() {
    auto memory = std::make_shared<MemorySink>(16);
    RedactionOptions options;
    options.fields.push_back({"token", std::nullopt});
    options.fields.push_back({"email", FieldValue{std::string("hidden")}});
    options.fields.push_back({"count", FieldValue{std::uint64_t{0}}});
    options.messages.push_back({"auth", "redacted message"});
    auto created = RedactingSink::create(memory, options);
    check(static_cast<bool>(created), "create redacting sink");
    if (!created) return;
    auto sink = *created;
    options.fields.clear();
    options.messages.clear();

    Event original;
    original.time = std::chrono::system_clock::now();
    original.sequence = 42;
    original.level = Level::warn;
    original.category = "auth";
    original.message = "original message";
    original.source = {"file.cpp", "function", 12, 3};
    original.fields = {
        {"active", true}, {"token", std::string("secret")},
        {"email", std::string("private")}, {"count", std::int64_t{7}},
        {"ratio", 1.5}, {"Token", std::string("case sensitive")},
        {"token", std::string("another")}, {"empty", std::monostate{}}
    };
    const Event saved = original;
    auto written = sink->write(original);
    check(static_cast<bool>(written), "direct write succeeds");
    check(same_event(original, saved), "original event remains unchanged");
    auto events = memory->snapshot();
    check(events.size() == 1, "one redacted event stored");
    if (events.size() == 1) {
        Event expected = saved;
        expected.message = "redacted message";
        expected.fields = {
            {"active", true}, {"email", std::string("hidden")},
            {"count", std::uint64_t{0}}, {"ratio", 1.5},
            {"Token", std::string("case sensitive")}, {"empty", std::monostate{}}
        };
        check(same_event(events[0], expected), "redaction preserves metadata, order and types");
    }

    Logger logger;
    auto plain = std::make_shared<MemorySink>(16);
    check(static_cast<bool>(logger.add_sink(sink)), "register redacting sink");
    check(static_cast<bool>(logger.add_sink(plain)), "register plain sink");
    const Field fields[] = {{"token", std::string("value")}, {"ok", true}};
    auto first = logger.log(Level::info, "auth", "private message", fields);
    auto second = logger.log(Level::info, "Auth", "visible message", fields);
    check(first && first->failures.empty() && first->delivered == 2, "first delivery");
    check(second && second->failures.empty() && second->delivered == 2, "second delivery");
    events = memory->snapshot();
    const auto unredacted = plain->snapshot();
    check(events.size() == 3 && unredacted.size() == 2, "logger delivered both events");
    if (events.size() == 3 && unredacted.size() == 2) {
        check(events[1].sequence == unredacted[0].sequence &&
              events[2].sequence == unredacted[1].sequence &&
              events[1].sequence < events[2].sequence, "sequence and order preserved");
        check(events[1].message == "redacted message" && events[2].message == "visible message",
              "category match is exact");
        check(events[1].fields.size() == 1 && events[2].fields.size() == 1,
              "fields dropped on both categories");
        check(unredacted[0].message == "private message" && unredacted[0].fields.size() == 2,
              "other sink receives original event");
    }
    const auto flushed = logger.flush();
    check(flushed.failures.empty(), "logger flush succeeds");
}

void test_options_and_propagation() {
    auto memory = std::make_shared<MemorySink>(4);
    auto null_sink = RedactingSink::create(nullptr);
    check(!null_sink && null_sink.error().code == ErrorCode::invalid_event, "reject null sink");
    RedactionOptions options;
    options.fields = {{"", std::nullopt}};
    check(!RedactingSink::create(memory, options), "reject empty field name");
    options.fields = {{"a", std::nullopt}, {"a", FieldValue{true}}};
    check(!RedactingSink::create(memory, options), "reject duplicate field name");
    options.fields.clear();
    options.messages = {{"", "x"}};
    check(!RedactingSink::create(memory, options), "reject empty category");
    options.messages = {{"a", ""}, {"a", "x"}};
    check(!RedactingSink::create(memory, options), "reject duplicate category");
    options.messages = {{"a", ""}};
    options.fields = {{"null", FieldValue{std::monostate{}}}};
    auto empty = RedactingSink::create(memory, options);
    check(static_cast<bool>(empty), "allow empty message and monostate replacement");
    if (empty) {
        Event event;
        event.category = "a";
        event.message = "before";
        event.fields = {{"null", true}};
        check(static_cast<bool>((*empty)->write(event)), "write empty replacements");
        const auto stored = memory->snapshot();
        check(stored.size() == 1 && stored[0].message.empty() && stored[0].fields.size() == 1 &&
              std::holds_alternative<std::monostate>(stored[0].fields[0].value),
              "monostate replaces without dropping");
    }

    auto probe = std::make_shared<FlushProbe>();
    auto wrapped = RedactingSink::create(probe, options);
    check(static_cast<bool>(wrapped), "create wrapper around probe");
    if (wrapped) {
        const auto written = (*wrapped)->write(Event{});
        check(!written && written.error().code == ErrorCode::full && probe->writes == 1,
              "downstream write error propagated");
        const auto flushed = (*wrapped)->flush();
        check(!flushed && flushed.error().code == ErrorCode::io && probe->flushes == 1,
              "downstream flush error propagated");
    }
    auto passthrough = RedactingSink::create(memory);
    check(static_cast<bool>(passthrough), "allow empty configuration");
    if (passthrough) {
        Event event;
        event.sequence = 99;
        event.message = "unchanged";
        check(static_cast<bool>((*passthrough)->write(event)), "pass through event");
        const auto stored = memory->snapshot();
        check(stored.size() == 2 && same_event(stored.back(), event), "empty rules preserve event");
    }
}
} // namespace

int main() {
    test_redaction();
    test_options_and_propagation();
    return failures == 0 ? 0 : 1;
}
