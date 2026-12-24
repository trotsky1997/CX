// Source fixture for the explicit native.test-runner configuration.
// A consuming workspace links the real cx-test component; no fake runner lives here.
#include "cx/test/runner_main.hpp"
#include <iostream>
namespace {
const cx::test::Registrar passes("fixture", "passes", cx::test::TestFunction([](cx::test::Context&) { CX_CHECK(6 * 7 == 42); }),
    cx::test::SourceLocation::current(), {"fast"});
}
int main(int argc, char** argv) { return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr); }
