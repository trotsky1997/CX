// Source example: link the cx-test implementation component.
#include "cx/test/unit.hpp"
#include <iostream>

CX_TEST("arithmetic", "one evaluation") {
    int value = 0;
    CX_REQUIRE(++value == 1);
    CX_CHECK(value == 1);
}

struct CounterFixture : cx::test::Fixture {
    int value = 0;
    void set_up(cx::test::Context&) override { value = 41; }
    void tear_down(cx::test::Context& context) override { context.check(value == 42, "fixture cleanup sees the body result"); }
};

CX_TEST_F(CounterFixture, "state", "fresh counter") {
    CX_REQUIRE(value == 41);
    ++value;
    CX_CHECK(value == 42);
}

int main() {
    cx::test::RunOptions options;
    options.repeat = 2;
    const auto result = cx::test::run(options);
    std::cout << result.passed << " passed, " << result.failed << " failed, " << result.skipped << " skipped\n";
    return result.exit_code();
}
