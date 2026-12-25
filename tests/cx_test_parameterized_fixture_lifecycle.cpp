// SPDX-License-Identifier: Apache-2.0
#include <cx/test/parameterized.hpp>
#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx::test;
enum class Setup { normal, check_fail, fatal, skip };
enum class Body { normal, skip, throw_error };
struct TracedFixture final : Fixture {
    std::vector<std::string>& trace;
    Setup setup;
    bool throw_cleanup;
    TracedFixture(std::vector<std::string>& trace, Setup setup, bool cleanup)
        : trace(trace), setup(setup), throw_cleanup(cleanup) { trace.push_back("construct"); }
    ~TracedFixture() override { trace.push_back("destroy"); }
    void set_up(Context& ctx) override {
        trace.push_back("setup");
        if (setup == Setup::check_fail) ctx.check(false, "setup failure");
        if (setup == Setup::fatal) ctx.require(false, "fatal setup");
        if (setup == Setup::skip) ctx.skip("skip setup");
    }
    void body(Context&) override { assert(false && "parameter body replaces fixture body"); }
    void tear_down(Context&) override {
        trace.push_back("teardown");
        if (throw_cleanup) throw std::runtime_error("cleanup exception");
    }
};

void run_case(Setup setup, Body action, bool throw_cleanup, Status expected, bool entered_body) {
    Registry registry;
    std::vector<std::string> trace;
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("value", 7);
    assert(add_parameterized<int>(registry, "parameterized", "fixture", std::move(cases),
        [&](Context& ctx, const int& value) {
            assert(value == 7);
            trace.push_back("body");
            if (action == Body::skip) ctx.skip("skip body");
            if (action == Body::throw_error) throw std::runtime_error("body exception");
        }, SourceLocation::current(), {},
        [&] { return std::make_unique<TracedFixture>(trace, setup, throw_cleanup); }));
    assert(trace.empty());
    auto result = Runner{}.run(registry);
    assert(result.tests.size() == 1 && result.tests[0].status == expected);
    std::vector<std::string> wanted{"construct", "setup"};
    if (entered_body) wanted.push_back("body");
    wanted.insert(wanted.end(), {"teardown", "destroy"});
    assert(trace == wanted);
    if (action == Body::throw_error && throw_cleanup) {
        assert(result.tests[0].events.size() == 2);
        assert(result.tests[0].events[0].message.find("body exception") != std::string::npos);
        assert(result.tests[0].events[1].message.find("cleanup exception") != std::string::npos);
    }
}
}
int main() {
    run_case(Setup::normal, Body::normal, false, Status::passed, true);
    run_case(Setup::check_fail, Body::normal, false, Status::failed, false);
    run_case(Setup::fatal, Body::normal, false, Status::failed, false);
    run_case(Setup::skip, Body::normal, false, Status::skipped, false);
    run_case(Setup::normal, Body::skip, false, Status::skipped, true);
    run_case(Setup::normal, Body::throw_error, true, Status::failed, true);
}
