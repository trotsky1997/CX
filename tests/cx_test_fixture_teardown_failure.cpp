// SPDX-License-Identifier: Apache-2.0
#include "cx/test/scoped_fixture.hpp"
#include <cx/test/runner_main.hpp>
#include <iostream>

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace cx::test;

struct MemoryFixture : Fixture {
    std::vector<std::string>& calls;
    std::string name;
    bool fail_setup;
    bool fail_cleanup;

    MemoryFixture(std::vector<std::string>& calls, std::string name,
                  bool fail_setup, bool fail_cleanup)
        : calls(calls), name(std::move(name)), fail_setup(fail_setup),
          fail_cleanup(fail_cleanup) {}

    void set_up(Context&) override {
        calls.push_back("setup " + name);
        if (fail_setup) throw std::runtime_error("setup " + name);
    }
    void body(Context&) override {}
    void tear_down(Context&) override {
        calls.push_back("cleanup " + name);
        if (fail_cleanup) throw std::runtime_error("cleanup " + name);
    }
};

FixtureFactory memory_resource(std::vector<std::string>& calls, std::string name,
                               bool fail_setup, bool fail_cleanup) {
    return [&calls, name = std::move(name), fail_setup, fail_cleanup]() {
        return std::make_unique<MemoryFixture>(calls, name, fail_setup, fail_cleanup);
    };
}

std::string exception_message(const std::exception_ptr& exception) {
    if (!exception) return {};
    try {
        std::rethrow_exception(exception);
    } catch (const std::exception& error) {
        return error.what();
    } catch (...) {
        return "non-standard exception";
    }
}

Registrar setup_failure_test("scoped_fixture", "setup_and_cleanup_failures",
    TestFunction([](Context& context) {
        std::vector<std::string> calls;
        ScopedFixture scope;
        scope.add(memory_resource(calls, "first", false, true));
        scope.add(memory_resource(calls, "second", true, true));
        scope.add(memory_resource(calls, "third", false, false));
        auto result = scope.run(context, [&](Context&) { calls.push_back("body"); });
        scope.tear_down(context);
        const std::vector<std::string> expected{
            "setup first", "setup second", "cleanup second", "cleanup first"};
        context.check(calls == expected, "partial setup cleans up once in reverse order");
        context.check(result.failure_phase == Phase::setup, "setup phase retained");
        context.check(exception_message(result.exception) == "setup second", "setup exception retained");
        context.require(result.cleanup_failures.size() == 2, "two cleanup exceptions retained");
        context.check(result.cleanup_failures[0].resource_index == 1 &&
                      exception_message(result.cleanup_failures[0].exception) == "cleanup second",
                      "second resource cleanup failure first");
        context.check(result.cleanup_failures[1].resource_index == 0 &&
                      exception_message(result.cleanup_failures[1].exception) == "cleanup first",
                      "first resource cleanup failure last");
    }));

Registrar body_failure_test("scoped_fixture", "body_and_cleanup_failures",
    TestFunction([](Context& context) {
        std::vector<std::string> calls;
        ScopedFixture scope;
        scope.add(memory_resource(calls, "first", false, false));
        scope.add(memory_resource(calls, "second", false, true));
        auto result = scope.run(context, [&](Context&) {
            calls.push_back("body");
            throw std::runtime_error("body failure");
        });
        scope.tear_down(context);
        const std::vector<std::string> expected{
            "setup first", "setup second", "body", "cleanup second", "cleanup first"};
        context.check(calls == expected, "body failure cleans up once in reverse order");
        context.check(result.failure_phase == Phase::body, "body phase retained");
        context.check(exception_message(result.exception) == "body failure", "body exception retained");
        context.require(result.cleanup_failures.size() == 1, "one cleanup exception retained");
        context.check(result.cleanup_failures[0].resource_index == 1 &&
                      exception_message(result.cleanup_failures[0].exception) == "cleanup second",
                      "cleanup exception retained");
    }));

Registrar cleanup_only_test("scoped_fixture", "cleanup_failure_after_success",
    TestFunction([](Context& context) {
        std::vector<std::string> calls;
        ScopedFixture scope;
        scope.add(memory_resource(calls, "only", false, true));
        auto result = scope.run(context, [&](Context&) { calls.push_back("body"); });
        scope.tear_down(context);
        const std::vector<std::string> expected{"setup only", "body", "cleanup only"};
        context.check(calls == expected, "successful body cleans up once");
        context.check(!result.exception, "no setup or body exception");
        context.require(result.cleanup_failures.size() == 1, "cleanup failure retained");
        context.check(exception_message(result.cleanup_failures[0].exception) == "cleanup only",
                      "cleanup exception message retained");
    }));

Registrar reuse_test("scoped_fixture", "run_again_after_thrown_body",
    TestFunction([](Context& context) {
        std::vector<std::string> calls;
        unsigned constructions = 0;
        ScopedFixture scope;
        scope.add([&]() {
            ++constructions;
            return std::make_unique<MemoryFixture>(calls, "only", false, false);
        });
        const auto first = scope.run(context, [&](Context&) {
            calls.push_back("body first");
            throw std::runtime_error("first failed");
        });
        const auto second = scope.run(context, [&](Context&) {
            calls.push_back("body second");
        });
        scope.tear_down(context);
        const std::vector<std::string> expected{
            "setup only", "body first", "cleanup only",
            "setup only", "body second", "cleanup only"};
        context.check(calls == expected && constructions == 2,
            "two fresh resource instances, exactly one cleanup each");
        context.check(first.failure_phase == Phase::body &&
                      exception_message(first.exception) == "first failed" &&
                      first.cleanup_failures.empty(),
            "first returned exception remains owned after rerun");
        context.check(!second.exception && second.cleanup_failures.empty(),
            "second run succeeds independently");
    }));

} // namespace

int main(int argc, char** argv) { return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr); }
