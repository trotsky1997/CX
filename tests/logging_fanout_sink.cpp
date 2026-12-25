// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/fanout_sink.hpp>

#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx::logging;

class RecordingSink final : public Sink {
public:
    std::vector<std::string>& calls;
    std::string name;
    bool fail_write = false;
    bool fail_flush = false;
    RecordingSink(std::vector<std::string>& c, std::string n) : calls(c), name(std::move(n)) {}
    Result<void> write(const Event&) override {
        calls.push_back("write:" + name);
        if (fail_write) return std::unexpected(Error{ErrorCode::io, name + " write failed"});
        return {};
    }
    Result<void> flush() override {
        calls.push_back("flush:" + name);
        if (fail_flush) return std::unexpected(Error{ErrorCode::io, name + " flush failed"});
        return {};
    }
};

class ThrowingSink final : public Sink {
public:
    Result<void> write(const Event&) override { throw std::runtime_error("throwing write"); }
    Result<void> flush() override { throw 42; }
};

Event event() {
    Event e;
    e.category = "test";
    e.message = "message";
    return e;
}
}

void throwing_children() {
    using namespace cx::logging;
    std::vector<std::string> calls;
    FanoutSink fanout(3);
    auto failing = std::make_shared<RecordingSink>(calls, "failing");
    failing->fail_write = true;
    failing->fail_flush = true;
    assert(fanout.add(failing));
    assert(fanout.add(std::make_shared<ThrowingSink>()));
    assert(fanout.add(std::make_shared<RecordingSink>(calls, "healthy")));
    auto write = fanout.write_all(event());
    assert(write.delivered == 1 && write.failures.size() == 2);
    assert(write.failures[0].message == "failing write failed");
    assert(write.failures[1].code == ErrorCode::io && write.failures[1].message == "throwing write");
    assert((calls == std::vector<std::string>{"write:failing", "write:healthy"}));
    calls.clear();
    auto flush = fanout.flush_all();
    assert(flush.flushed == 1 && flush.failures.size() == 2);
    assert(flush.failures[0].message == "failing flush failed");
    assert(flush.failures[1].code == ErrorCode::io);
    assert((calls == std::vector<std::string>{"flush:failing", "flush:healthy"}));
}

int main() {
    throwing_children();
    using namespace cx::logging;
    std::vector<std::string> calls;
    FanoutSink fanout(2);
    auto first = std::make_shared<RecordingSink>(calls, "first");
    auto second = std::make_shared<RecordingSink>(calls, "second");
    second->fail_write = true;
    second->fail_flush = true;

    auto id1 = fanout.add(first);
    auto id2 = fanout.add(second);
    assert(id1 && id2 && fanout.size() == 2);
    auto full = fanout.add(std::make_shared<RecordingSink>(calls, "third"));
    assert(!full && full.error().code == ErrorCode::full);

    auto written = fanout.write_all(event());
    assert(written.delivered == 1 && written.failures.size() == 1);
    assert(calls.size() == 2 && calls[0] == "write:first" && calls[1] == "write:second");
    calls.clear();
    auto flushed = fanout.flush_all();
    assert(flushed.flushed == 1 && flushed.failures.size() == 1);
    assert(calls.size() == 2 && calls[0] == "flush:first" && calls[1] == "flush:second");

    assert(fanout.remove(id1.value()));
    assert(!fanout.remove(id1.value()));
    calls.clear();
    auto remaining = fanout.write_all(event());
    assert(remaining.delivered == 0 && remaining.failures.size() == 1);
    assert(calls.size() == 1 && calls[0] == "write:second");
}
