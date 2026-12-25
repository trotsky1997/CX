// Source example: link the cx-test implementation component.
#include "cx/test/unit.hpp"
#include "cx/test/runner_main.hpp"
#include <iostream>

CX_TEST("arithmetic", "one evaluation") {
    int value = 0;
    CX_REQUIRE(++value == 1);
    CX_CHECK(value == 1);
    std::cout<<"evaluations="<<value;
}

struct CounterFixture : cx::test::Fixture {
    int value = 0;
    void set_up(cx::test::Context& context) override {
        context.check(value==0,"fresh default state");
        std::cout<<"initial="<<value<<";"; value=41;
    }
    void tear_down(cx::test::Context& context) override { context.check(value == 42, "fixture cleanup sees the body result"); std::cout<<"teardown="<<value; }
};

CX_TEST_F(CounterFixture, "state", "fresh counter") {
    CX_REQUIRE(value == 41);
    std::cout<<"setup="<<value<<";";
    ++value;
    std::cout<<"body="<<value<<";";
    CX_CHECK(value == 42);
}

int main(int argc,char** argv) {
    if(argc>1) return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
    cx::test::RunOptions options;
    options.repeat = 2;
    const auto result = cx::test::run(options);
    std::cout << result.passed << " passed, " << result.failed << " failed, " << result.skipped << " skipped\n";
    return result.exit_code();
}
