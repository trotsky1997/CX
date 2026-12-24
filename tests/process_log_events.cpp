// SPDX-License-Identifier: Apache-2.0
#include <cx/app/process_log_events.hpp>

#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx;
using namespace cx::app;
using Stream = ProcessLogStream;

struct RecordingSink final : logging::Sink {
    std::vector<logging::Event> events;
    Result<void> write(const logging::Event& event) override {
        events.push_back(event);
        return {};
    }
};

struct ThrowOnceSink final : logging::Sink {
    bool first = true;
    Result<void> write(const logging::Event&) override {
        if (first) {
            first = false;
            throw std::runtime_error("sink failure");
        }
        return {};
    }
};

void split_lines_and_utf8() {
    logging::Logger logger;
    auto sink = std::make_shared<RecordingSink>();
    assert(logger.add_sink(sink));
    ProcessLogEvents events(logger, "build-42");
    assert(events.feed(Stream::stdout_stream, "caf\xc3"));
    assert(events.feed(Stream::stderr_stream, "warning\r"));
    assert(events.feed(Stream::stdout_stream, "\xa9\r"));
    assert(events.feed(Stream::stderr_stream, "\n"));
    assert(events.feed(Stream::stdout_stream, "\nnext\n\nlast"));
    events.finish(Stream::stdout_stream);
    events.finish(Stream::stderr_stream);
    events.finish(Stream::stdout_stream);
    assert(!events.feed(Stream::stdout_stream, "late"));
    assert(sink->events.size() == 5);
    assert(sink->events[0].message == "warning");
    assert(sink->events[1].message == "caf\xc3\xa9");
    assert(sink->events[2].message == "next");
    assert(sink->events[3].message.empty());
    assert(sink->events[4].message == "last");
    bool operation = false, stream = false;
    for (const auto& field : sink->events[0].fields) {
        if (field.name == "operation")
            operation = std::get<std::string>(field.value) == "build-42";
        if (field.name == "stream")
            stream = std::get<std::string>(field.value) == "stderr";
    }
    assert(operation && stream);
}

void bounded_and_malformed() {
    logging::Logger logger;
    auto sink = std::make_shared<RecordingSink>();
    assert(logger.add_sink(sink));
    ProcessLogOptions options;
    options.max_line_bytes = 3;
    ProcessLogEvents events(logger, "bounded", options);
    assert(events.feed(Stream::stdout_stream, "ab\xe2\x82\xac\n"));
    assert(events.feed(Stream::stdout_stream, "\xffx\n"));
    assert(events.feed(Stream::stdout_stream, "a\rb"));
    events.finish(Stream::stdout_stream);
    assert(sink->events.size() == 3);
    assert(sink->events[0].message == "ab");
    assert(sink->events[1].message == "?x");
    assert(sink->events[2].message == "a\rb");
}

void failure_isolation() {
    logging::Logger logger;
    assert(logger.add_sink(std::make_shared<ThrowOnceSink>()));
    ProcessLogEvents events(logger, "failure");
    assert(events.feed(Stream::stdout_stream, "first\nsecond\n"));
    events.finish(Stream::stdout_stream);
    assert(events.stats().accepted + events.stats().failed == 2);
    assert(events.stats().failed + events.stats().sink_failures >= 1);

    logging::Logger redacted_logger;
    auto sink = std::make_shared<RecordingSink>();
    assert(redacted_logger.add_sink(sink));
    ProcessLogOptions options;
    options.redact = [](std::string_view line, bool) -> std::string {
        if (line == "secret") throw std::runtime_error("redaction failed");
        return "[redacted]";
    };
    ProcessLogEvents redacted(redacted_logger, "redaction", options);
    assert(redacted.feed(Stream::stderr_stream, "secret\nother\n"));
    redacted.finish(Stream::stderr_stream);
    assert(redacted.stats().failed == 1);
    assert(sink->events.size() == 1);
    assert(sink->events[0].message == "[redacted]");
}
} // namespace

int main() {
    split_lines_and_utf8();
    bounded_and_malformed();
    failure_isolation();
}
