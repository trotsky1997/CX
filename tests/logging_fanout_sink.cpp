// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/fanout_sink.hpp>

#include <cassert>
#include <memory>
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
        if (fail_write) return Error{ErrorCode::io, name + " write failed"};
        return {};
    }
    Result<void> flush() override {
        calls.push_back("flush:" + name);
        if (fail_flush) return Error{ErrorCode::io, name + " flush failed"};
        return {};
    }
};

Event event() {
    Event e;
    e.category = "test";
    e.message = "message";
    return e;
}
}

int main() {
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
