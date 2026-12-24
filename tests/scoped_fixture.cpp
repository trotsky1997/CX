// SPDX-License-Identifier: Apache-2.0
#include "cx/test/scoped_fixture.hpp"

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx::test;

struct TraceFixture final : Fixture {
    std::vector<std::string>* trace;
    std::string name;
    bool fail_teardown = false;

    TraceFixture(std::vector<std::string>& output, std::string label, bool fail = false)
        : trace(&output), name(std::move(label)), fail_teardown(fail) {}
    void set_up(Context&) override { trace->push_back("setup:" + name); }
    void body(Context&) override {}
    void tear_down(Context&) override {
        trace->push_back("teardown:" + name);
        if (fail_teardown) throw std::runtime_error(name);
    }
};

FixtureFactory trace_factory(std::vector<std::string>& trace, std::string name, bool fail = false) {
    return [&trace, name = std::move(name), fail] {
        return std::make_unique<TraceFixture>(trace, name, fail);
    };
}
} // namespace

CX_TEST("ScopedFixture", "runner runs hooks and cleans up in reverse setup order") {
    std::vector<std::string> trace;
    Registry local;
    const auto wrapper = scoped_fixture({trace_factory(trace, "first"), trace_factory(trace, "second")});
    local.add(TestCase{TestInfo{"ScopedFixture", "nested", stable_id("ScopedFixture", "nested"),
                                SourceLocation::current(), {}}, wrapper});

    const auto result = Runner{}.run(local);
    CX_CHECK(result.ok());
    CX_CHECK(trace == std::vector<std::string>({"setup:first", "setup:second",
                                                "teardown:second", "teardown:first"}));
}

CX_TEST("ScopedFixture", "records each cleanup error and continues reverse cleanup") {
    std::vector<std::string> trace;
    Registry local;
    const auto wrapper = scoped_fixture({trace_factory(trace, "first", true),
                                         trace_factory(trace, "second", true)});
    local.add(TestCase{TestInfo{"ScopedFixture", "errors", stable_id("ScopedFixture", "errors"),
                                SourceLocation::current(), {}}, wrapper});

    const auto result = Runner{}.run(local);
    CX_CHECK(result.failed == 1);
    CX_CHECK(trace == std::vector<std::string>({"setup:first", "setup:second",
                                                "teardown:second", "teardown:first"}));
    CX_CHECK(result.tests.size() == 1);
    if (!result.tests.empty()) CX_CHECK(result.tests.front().events.size() == 2);
}
