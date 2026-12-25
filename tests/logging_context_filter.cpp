// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/context.hpp>
#include <cx/logging/filter.hpp>
#include <cx/logging/format.hpp>
#include <iostream>
#include <stdexcept>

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
    bool throw_write = false, throw_flush = false;
    unsigned attempts = 0;

    Result<void> write(const Event& event) override {
        ++attempts;
        if (throw_write) throw std::runtime_error("child write exception");
        if (fail) return std::unexpected(Error{ErrorCode::io, "write failed"});
        events.push_back(event);
        return {};
    }
    Result<void> flush() override {
        ++flushes;
        if (throw_flush) throw std::runtime_error("child flush exception");
        return {};
    }
};

static void native_filter_exception_recovery() {
    auto child=std::make_shared<RecordingSink>();
    auto sibling=std::make_shared<RecordingSink>();
    auto filter=FilteredSink::create(child, Level::warn, *cx::TextView::check("service[.]api"));
    assert(filter);
    Logger logger(Level::trace);
    assert(logger.add_sink(*filter) && logger.add_sink(sibling));
    auto context=[](Logger& logger) {
        ContextLogger base(logger,"service.api");
        std::vector<Field> source{{"operation",std::string("recover")},{"count",std::uint64_t(42)}};
        auto owned=base.with_fields(source);
        assert(owned);
        source[0].value=std::string("mutated");
        return std::move(*owned);
    }(logger);
    child->throw_write=true;
    auto first=context.log(Level::warn,"throwing-child");
    assert(first && first->accepted && first->sequence==1 && first->delivered==1);
    assert(first->failures.size()==1 && first->failures[0].code==ErrorCode::io);
    assert(first->failures[0].message=="child write exception");
    assert(child->attempts==1 && child->events.empty() && sibling->events.size()==1);
    auto skip=context.log(Level::info,"filtered-child");
    assert(skip && skip->accepted && skip->sequence==2 && skip->delivered==2 && skip->failures.empty());
    assert(child->attempts==1 && sibling->events.size()==2);
    child->throw_write=false;
    auto recovered=context.log(Level::warn,"recovered-child");
    assert(recovered && recovered->sequence==3 && recovered->delivered==2 && recovered->failures.empty());
    auto counts=(*filter)->counts();
    assert(counts.emitted==1 && counts.filtered==1 && child->attempts==2);
    assert(child->events.size()==1 && child->events[0].sequence==3 && sibling->events.size()==3);
    for(std::size_t i=0;i<3;++i) assert(sibling->events[i].sequence==i+1);
    child->throw_flush=true;
    auto flush=logger.flush();
    assert(flush.accepted && flush.sequence==3 && flush.delivered==1 && flush.failures.size()==1);
    assert(flush.failures[0].code==ErrorCode::io && flush.failures[0].message=="child flush exception");
    assert(child->flushes==1 && sibling->flushes==1);
    child->throw_flush=false;
    auto retry=logger.flush();
    assert(retry.accepted && retry.sequence==3 && retry.delivered==2 && retry.failures.empty());
    assert(child->flushes==2 && sibling->flushes==2);
    auto final_counts=(*filter)->counts();
    assert(final_counts.emitted==1 && final_counts.filtered==1);
    auto json=format_event(child->events[0],Format::json_lines);
    assert(json);
    std::cout << *json;
    std::cout << "{\"kind\":\"filter_recovery_trace\",\"emitted\":" << final_counts.emitted
              << ",\"filtered\":" << final_counts.filtered << ",\"attempts\":" << child->attempts
              << ",\"sibling_records\":" << sibling->events.size()
              << ",\"write_failures\":" << first->failures.size()
              << ",\"flush_failures\":" << flush.failures.size()
              << ",\"retry_delivered\":" << retry.delivered
              << ",\"child_flushes\":" << child->flushes
              << ",\"sibling_flushes\":" << sibling->flushes << "}\n";
}

int main() {
    auto recording = std::make_shared<RecordingSink>();
    auto bad = FilteredSink::create(recording, Level::info, *cx::TextView::check("("));
    assert(!bad && std::holds_alternative<cx::RegexError>(bad.error()));
    auto filter = FilteredSink::create(recording, Level::warn, *cx::TextView::check("service\\..*"));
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
    native_filter_exception_recovery();
}
