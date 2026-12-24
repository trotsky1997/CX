// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/context.hpp>
#include <cx/logging/filter.hpp>

#include <cassert>
#include <memory>
#include <utility>
#include <variant>

using namespace cx::logging;

class RecordingSink final : public Sink {
public:
    std::vector<Event> events;
    unsigned flushes = 0;
    bool fail = false;

    Result<void> write(const Event& event) override {
        if (fail) return std::unexpected(Error{ErrorCode::io, "write failed"});
        events.push_back(event);
        return {};
    }
    Result<void> flush() override { ++flushes; return {}; }
};

int main() {
    auto recording = std::make_shared<RecordingSink>();
    auto bad = FilteredSink::create(recording, Level::info, *cx::TextView::check("("));
    assert(!bad && std::holds_alternative<cx::RegexError>(bad.error()));
    auto filter = FilteredSink::create(recording, Level::warn, cx::TextView{"service\\..*"});
    assert(filter);
    auto logger = std::make_shared<Logger>(Level::trace, Limits{1024, 128, 2, 128, 4096});
    auto added = logger->add_sink(*filter);
    assert(added);
    std::weak_ptr<Logger> lifetime = logger;
    {
        ContextLogger root(logger, "service.api");
        const Field base[] = {{"request", std::string("original")}, {"user", std::string("alice")}};
        auto parent = root.with_fields(base);
        assert(parent);
        const Field changes[] = {{"request", std::string("nested")}};
        auto child = parent->with_fields(changes);
        assert(child);
        logger.reset();
        assert(!lifetime.expired());
        const Field event_fields[] = {{"user", std::string("bob")}};
        auto delivered = child->log(Level::warn, "message", event_fields);
        assert(delivered && delivered->delivered == 1);
        assert(recording->events.size() == 1);
        const auto& event = recording->events.front();
        assert(event.category == "service.api" && event.level == Level::warn);
        assert(event.source.line != 0 && event.fields.size() == 2);
        assert(std::get<std::string>(event.fields[0].value) == "nested");
        assert(std::get<std::string>(event.fields[1].value) == "bob");
        assert(std::get<std::string>(parent->fields()[0].value) == "original");
        const Field overflow[] = {{"third", true}};
        auto rejected = child->log(Level::warn, "too many", overflow);
        assert(!rejected && rejected.error().code == ErrorCode::limit);
        auto quiet = root.log(Level::info, "below threshold");
        assert(quiet);
    }
    assert(lifetime.expired());

    Logger borrowed(Level::trace);
    auto added_borrowed = borrowed.add_sink(*filter);
    assert(added_borrowed);
    ContextLogger other(borrowed, "other");
    auto skipped = other.log(Level::error, "category mismatch");
    assert(skipped);
    auto counts = (*filter)->counts();
    assert(counts.emitted == 1 && counts.filtered == 2);
    recording->fail = true;
    ContextLogger matching(borrowed, "service.worker");
    auto failed = matching.log(Level::error, "sink failure");
    assert(failed && failed->failures.size() == 1);
    counts = (*filter)->counts();
    assert(counts.emitted == 1 && counts.filtered == 2);
    auto flushed = (*filter)->flush();
    assert(flushed && recording->flushes == 1);
}
