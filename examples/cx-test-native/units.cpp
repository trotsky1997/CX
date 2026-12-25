// SPDX-License-Identifier: Apache-2.0
#include "cx/test/runner_main.hpp"
#include "cx/test/unit.hpp"
#include <iostream>
#include <string>

namespace {
struct FreshAnswer : cx::test::Fixture {
    int answer = 0;
    void set_up(cx::test::Context&) override { CX_REQUIRE(answer == 0); answer = 6 * 7; std::cout << "setup;"; }
    void body(cx::test::Context&) override { CX_REQUIRE(answer == 42); std::cout << "body;"; answer = 0; }
    void tear_down(cx::test::Context&) override { CX_CHECK(answer == 0); std::cout << "teardown;"; }
};
const cx::test::Registrar passes("arithmetic", "passes", cx::test::FixtureFactory([] { return std::make_unique<FreshAnswer>(); }),
    cx::test::SourceLocation::current(), {"fast"});
const cx::test::Registrar fails("arithmetic", "fails", cx::test::TestFunction([](cx::test::Context&) {
    CX_CHECK(6 * 7 == 41);
    std::cout << "after-check;";
    CX_REQUIRE(false);
    std::cout << "unreachable;";
}), cx::test::SourceLocation::current(), {"failure-example"});
const cx::test::Registrar skips("arithmetic", "skips", cx::test::TestFunction([](cx::test::Context&) {
    CX_SKIP("optional local fixture was not configured");
}), cx::test::SourceLocation::current(), {"optional"});
}
int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
