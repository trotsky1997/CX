// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cassert>
using namespace cx::test;

struct Trace {
    int setup = 0, body = 0, teardown = 0;
};

class Probe final : public Fixture {
    Trace& trace_;
    bool setup_failure_, teardown_failure_;
public:
    Probe(Trace& trace, bool setup_failure, bool teardown_failure)
        : trace_(trace), setup_failure_(setup_failure), teardown_failure_(teardown_failure) {}
    void set_up(Context& context) override {
        ++trace_.setup;
        context.check(!setup_failure_, "setup resource acquired");
        // Nonfatal assertion deliberately returns control to this method.
        assert(context.failed() == setup_failure_);
    }
    void body(Context&) override { ++trace_.body; }
    void tear_down(Context& context) override {
        ++trace_.teardown;
        if (teardown_failure_) context.fail("cleanup error");
    }
};

int main() {
    auto run = [](Trace& trace, bool setup_failure, bool teardown_failure) {
        Registry registry;
        assert(registry.add({{"fixture", "probe", stable_id("fixture", "probe"),
                              SourceLocation::current(), {}},
                             [&] { return std::make_unique<Probe>(trace, setup_failure, teardown_failure); }}));
        auto result = cx::test::run(registry);
        assert(result.tests.size() == 1);
        return result;
    };
    Trace failed;
    auto report = run(failed, true, true);
    const auto& test = report.tests.front();
    assert(failed.setup == 1 && failed.body == 0 && failed.teardown == 1);
    assert(report.exit_code() == 1 && test.status == Status::failed);
    assert(test.setup_started && test.setup_completed && !test.body_started && !test.body_completed);
    assert(test.teardown_started && test.teardown_completed);
    assert(test.events.size() == 2);
    assert(test.events[0].phase == Phase::setup && !test.events[0].passed);
    assert(test.events[1].phase == Phase::teardown && !test.events[1].passed);

    Trace passing;
    auto passed = run(passing, false, false);
    assert(passed.ok() && passed.passed == 1);
    assert(passing.setup == 1 && passing.body == 1 && passing.teardown == 1);
    assert(passed.tests.front().body_completed);

    Trace teardown_only;
    auto final = run(teardown_only, false, true);
    assert(final.exit_code() == 1 && teardown_only.body == 1 && teardown_only.teardown == 1);
}
