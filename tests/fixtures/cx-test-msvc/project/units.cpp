// Real cx-test API source; a future standalone build supplies actual compatible
// cx-test headers/library through explicit native or installed materials.
#include <cx/test/runner_main.hpp>
#include <iostream>
CX_TEST("local", "passes") { CX_REQUIRE(6 * 7 == 42); }
CX_TEST("local", "fails") { CX_REQUIRE(false); }
CX_TEST("local", "skips") { CX_SKIP("local fixture absent"); }
int main(int argc, char** argv) {
    std::cerr << "cx-test fixture stderr\n";
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
