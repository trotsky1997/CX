// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/sinks.hpp>
#include <cx/logging/reconfigurable_sink.hpp>
#include <cassert>
#include <ostream>
#include <sstream>
#include <streambuf>
#include <stdexcept>

namespace {
using namespace cx::logging;
struct RejectingBuffer final : std::streambuf {
    std::streamsize xsputn(const char*, std::streamsize) override { return 0; }
    int sync() override { return -1; }
};
struct CallbackSink final : Sink {
    unsigned writes = 0, flushes = 0;
    bool throw_write = false, throw_flush = false, return_error = false;
    Result<void> write(const Event&) override {
        ++writes;
        if (throw_write) throw std::runtime_error("child write");
        if (return_error) return std::unexpected(Error{ErrorCode::limit, "child limit"});
        return {};
    }
    Result<void> flush() override {
        ++flushes;
        if (throw_flush) throw 23;
        return {};
    }
};
void reconfigurable_child_errors() {
    auto old = std::make_shared<CallbackSink>();
    auto next = std::make_shared<CallbackSink>();
    std::weak_ptr<CallbackSink> retired = old;
    ReconfigurableSink wrapper(old, Level::info);
    Event input;
    input.level = Level::debug;
    old->throw_write = true;
    auto ignored = wrapper.write_selected(input);
    assert(!ignored.selected && ignored.result && old->writes == 0);
    input.level = Level::info;
    auto thrown = wrapper.write_selected(input);
    assert(thrown.selected && !thrown.result && thrown.result.error().code == ErrorCode::io);
    assert(thrown.result.error().message == "child write" && old->writes == 1);
    old->throw_write = false;
    old->return_error = true;
    auto typed = wrapper.write(input);
    assert(!typed && typed.error().code == ErrorCode::limit && typed.error().message == "child limit");
    old->return_error = false;
    old->throw_flush = true;
    auto failed_switch = wrapper.reconfigure(next, Level::error);
    assert(!failed_switch && failed_switch.error().code == ErrorCode::io);
    assert(wrapper.minimum() == Level::info && old->flushes == 1);
    assert(wrapper.write(input) && old->writes == 3 && next->writes == 0);
    auto failed_flush = wrapper.flush();
    assert(!failed_flush && failed_flush.error().code == ErrorCode::io && old->flushes == 2);
    old->throw_flush = false;
    old.reset();
    assert(!retired.expired());
    assert(wrapper.reconfigure(next, Level::error) && retired.expired());
    input.level = Level::error;
    assert(wrapper.write(input) && next->writes == 1 && wrapper.flush() && next->flushes == 1);
}
// The disabled threshold is a control sentinel, not a valid event level.
void reconfigurable_level_threshold_contract() {
    auto memory = std::make_shared<MemorySink>(64);
    ReconfigurableSink sink(memory, Level::trace);
    const Level levels[] = {Level::trace, Level::debug, Level::info, Level::warn,
                            Level::error, Level::fatal, Level::off, static_cast<Level>(255)};
    std::size_t delivered = 0;
    for (Level minimum : levels) {
        assert(sink.reconfigure(memory, minimum));
        for (Level level : levels) {
            Event event;
            event.level = level;
            event.message = "threshold boundary";
            const bool expected = level < Level::off && minimum < Level::off && level >= minimum;
            assert(sink.enabled(level) == expected);
            auto sent = sink.write_selected(event);
            assert(sent.selected == expected && sent.result);
            if (expected) ++delivered;
            assert(memory->snapshot().size() == delivered);
        }
    }
    // Direct Sink::write follows the same contract while logging is disabled.
    assert(sink.reconfigure(memory, Level::off));
    Event disabled;
    disabled.level = Level::fatal;
    assert(sink.write(disabled) && memory->snapshot().size() == delivered);
    assert(sink.reconfigure(memory, Level::info));
    disabled.level = Level::off;
    assert(sink.write(disabled) && memory->snapshot().size() == delivered);
    for (const auto& event : memory->snapshot()) assert(event.level < Level::off);
}
struct ThrowingBuffer final : std::streambuf {
    std::streamsize xsputn(const char*, std::streamsize) override {
        throw std::runtime_error("streambuf write");
    }
    int sync() override { throw 19; }
};
}
int main() {
    reconfigurable_level_threshold_contract();
    reconfigurable_child_errors();
    RejectingBuffer buffer;
    std::ostream stream(&buffer);
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    StreamSink sink(stream, Format::text);
    Event event;
    event.message = "expected stream error";
    auto write = sink.write(event);
    assert(!write && write.error().code == ErrorCode::io);
    stream.clear();
    auto flush = sink.flush();
    assert(!flush && flush.error().code == ErrorCode::io);
    // A streambuf can rethrow the original exception instead of ios_base::failure.
    ThrowingBuffer throwing_buffer;
    std::ostream throwing(&throwing_buffer);
    throwing.exceptions(std::ios::badbit | std::ios::failbit);
    StreamSink throwing_sink(throwing, Format::text);
    const auto thrown_write = throwing_sink.write(event);
    assert(!thrown_write && thrown_write.error().code == ErrorCode::io);
    throwing.clear();
    const auto thrown_flush = throwing_sink.flush();
    assert(!thrown_flush && thrown_flush.error().code == ErrorCode::io);
    // A working stream still accepts the same event with the same mask.
    std::ostringstream good;
    good.exceptions(std::ios::badbit | std::ios::failbit);
    StreamSink success(good, Format::text);
    assert(success.write(event) && success.flush());
    assert(good.str().find(event.message) != std::string::npos);
}
